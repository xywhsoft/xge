/* A Windows UIA client exercising a live, adapter-backed TableView. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "TableView UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "TableView UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { ROWS = 32, COLS = 3, FAR_ROW = 24, TARGET_COL = 1, WORK_ROWS = 20000, WORK_TARGET = WORK_ROWS - 5 };
enum { MERGE_OFF, MERGE_SHORT, MERGE_LONG, WORK_EARLY_ANCHOR = 128 };
enum { MUTATE = WM_APP + 1, READ_STATE };
enum { RESET, HIDE, REVEAL, DISABLE_PARENT, ENABLE_PARENT, REMOVE_TAIL, RESTORE_TAIL, TRY_OLD_ID,
	REMEMBER_CELL, SET_ROW_COUNT, SET_ROW_STYLE, ARM_HANDOFF, SET_TABLE_FOCUSABLE,
	GRID_F2, GRID_ENTER, GRID_ESCAPE, GRID_HIDE_AND_ENTER, REMEMBER_MERGE_CELL, SET_MERGE,
	SET_MERGE_WITHOUT_LAYOUT, ENTER_SELECTED, SELECT_WORK_ROW, REFRESH_MERGE };
enum { ROW, COLUMN, CALLS, AT_ORIGIN, HANDOFFS, GRID_WRITES, GRID_CANCELS, GRID_EDITING,
	CALLBACK_ROW, CALLBACK_COLUMN, CELL_READS, SHALLOW_NODE_STATE };
enum { FULL_AUDIT, COLUMN_IDENTITY, EXPLICIT_ROW_IDENTITY, VIRTUAL_ROW_IDENTITY, OWNED_ROW_IDENTITY,
	ACTION_REENTRY, GRID_EDIT, MERGE_IDENTITY, OWNED_MERGE_IDENTITY, MERGE_SELECTION, SELECTION_WORK,
	MERGE_REFRESH, INLINE_MERGE_REFRESH, MERGE_REFRESH_WORK };
enum { REBIND_ADAPTER = 1, HIDE_TARGET, MOVE_SELECTION };

static xui_context context;
static xui_widget parent, table;
static xui_table_view_column_t columns[COLS] = {
	{.sTitle = "Anchor", .fWidth = 72},
	{.sTitle = "Target", .fWidth = 85, .bVisible = 1, .bVisibleSet = 1},
	{.sTitle = "Tail", .fWidth = 85},
};
static char names[ROWS][COLS][24];
static char replacement_names[ROWS][COLS][24];
static int callbacks, callback_row, callback_column;
static int audit_mode, virtual_rows = ROWS;
static int handoff, handoffs;
static unsigned cell_reads, merge_reads;
static int refresh_merge;
static struct { size_t refs; bool reject; } merge_owner = {.refs = 1};
#if XUI_ENABLE_TABLE_GRID
static xui_widget edit_grid;
static int edit_writes;
#endif
static xui_ime_set_enabled_proc proxy_set_ime;
static uint64_t removed_id;

static int row_count(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return virtual_rows;
}

static int get_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	(void)widget;
	const bool large = audit_mode == SELECTION_WORK || audit_mode == MERGE_REFRESH_WORK;
	CHECK(row >= 0 && row < (large ? WORK_ROWS : ROWS) && column >= 0 && column < COLS);
	++cell_reads;
	cell->sText = large ? "Virtual selection work" :
		user ? replacement_names[row][column] : names[row][column];
	cell->bDisabled = row == 1 && column == 0;
	if (audit_mode == INLINE_MERGE_REFRESH && refresh_merge && row == FAR_ROW - 1 && column == TARGET_COL)
		cell->iRowSpan = 2;
	if (audit_mode == MERGE_REFRESH_WORK && refresh_merge) {
		if (column == TARGET_COL && row == 0) cell->iRowSpan = 2;
		if (column == TARGET_COL && row == WORK_TARGET - 1)
			cell->iRowSpan = refresh_merge == MERGE_LONG ? 4 : 2;
		if (refresh_merge == MERGE_LONG && row == WORK_EARLY_ANCHOR && column == 0) {
			cell->iRowSpan = WORK_TARGET + 1 - row;
			cell->iColSpan = TARGET_COL + 1;
		}
	}
	return XUI_OK;
}

static int merge_target(xui_widget widget, int row, int column, int* rows, int* cols, void* user)
{
	(void)widget;
	(void)cols;
	CHECK(!user || (user == &merge_owner && merge_owner.refs >= 2));
	++merge_reads;
	if (audit_mode == MERGE_REFRESH && !refresh_merge) return 0;
	if (row != FAR_ROW - 1 || column != TARGET_COL) return 0;
	*rows = 2;
	return 1;
}

static bool merge_owner_count(const void* owner, size_t* refs)
{
	CHECK(owner == &merge_owner);
	*refs = merge_owner.refs;
	return true;
}

static bool merge_owner_children(const void* owner, xrtownershipvisitor visit, void* user)
{
	return true;
}

static bool merge_owner_hold(const void* owner)
{
	CHECK(owner == &merge_owner);
	if (merge_owner.reject) return false;
	++merge_owner.refs;
	return true;
}

static bool merge_owner_drop(const void* owner)
{
	CHECK(owner == &merge_owner && merge_owner.refs > 1);
	--merge_owner.refs;
	return true;
}

/* The input proxy runs synchronously after the widget focus changes. */
static int set_ime(xui_proxy proxy, int enabled)
{
	if (handoff && xuiGetFocusWidget(context) == table) {
		int action = handoff;
		handoff = 0;
		++handoffs;
		if (action == REBIND_ADAPTER) {
			OK(xuiTableViewSetAdapter(table, row_count, get_cell, replacement_names));
		} else if (action == HIDE_TARGET) {
			columns[TARGET_COL].bVisible = 0;
			OK(xuiTableViewSetColumns(table, columns, COLS));
		} else {
			OK(xuiTableViewSetSelectedCell(table, 0, 2));
		}
	}
	return proxy_set_ime(proxy, enabled);
}

static int get_owned_cell(xui_widget widget, int row, int column, xui_table_view_cell_output_t* cell, void* user)
{
	(void)widget;
	(void)user;
	CHECK(row >= 0 && row < ROWS && column >= 0 && column < COLS);
	return xuiTableViewCellOutputSetText(cell, (xstrview){names[row][column], strlen(names[row][column])});
}

static void on_select(xui_widget widget, int row, int column, int mode, void* user)
{
	(void)user;
	CHECK(widget == table && mode == XUI_TABLE_VIEW_SELECTION_CELL);
	++callbacks;
	callback_row = row;
	callback_column = column;
}

#if XUI_ENABLE_TABLE_GRID
static void write_grid_cell(xui_widget widget, int row, int column, const char* text, int type, void* user)
{
	(void)user;
	CHECK(widget == edit_grid && row == 0 && column == TARGET_COL && type == XUI_TABLE_CELL_TYPE_TEXT);
	CHECK(strlen(text) < sizeof(names[row][column]));
	snprintf(names[row][column], sizeof(names[row][column]), "%s", text);
	++edit_writes;
}

static int key_grid_cell(WPARAM command)
{
	if (command == GRID_HIDE_AND_ENTER) {
		columns[TARGET_COL].bVisible = 0;
		OK(xuiTableViewSetColumnsCopy(table, columns, COLS));
	}
	int key = command == GRID_F2 ? XUI_KEY_F2 : command == GRID_ESCAPE ? XUI_KEY_ESCAPE : XUI_KEY_ENTER;
	OK(xuiInputKeyDown(context, key, 0));
	OK(xuiInputKeyUp(context, key, 0));
	OK(xuiDispatchPendingEvents(context));
	return xuiLayout(context);
}
#endif

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == READ_STATE) {
		int row, column;
		float x, y;
		switch (wp) {
		case ROW: case COLUMN:
			OK(xuiTableViewGetSelectedCell(table, &row, &column));
			return wp == ROW ? row : column;
		case CALLS:
			CHECK(callbacks == xuiTableViewGetSelectCount(table));
			if (callbacks && audit_mode == FULL_AUDIT)
				CHECK(callback_row == FAR_ROW && callback_column == TARGET_COL);
			return callbacks;
		case AT_ORIGIN:
			OK(xuiTableViewGetOffset(table, &x, &y));
			return x == 0.0f && y == 0.0f;
		case HANDOFFS:
			return handoffs;
		case CALLBACK_ROW: return callback_row;
		case CALLBACK_COLUMN: return callback_column;
		case CELL_READS: return cell_reads;
		case SHALLOW_NODE_STATE: {
			xui_accessible_node_t node = {.iSize = sizeof(node)};
			OK(xuiWidgetGetAccessibleNode(table, 1 + TARGET_COL, &node));
			return node.iState;
		}
#if XUI_ENABLE_TABLE_GRID
		case GRID_WRITES: return edit_writes;
		case GRID_CANCELS: return xuiTableGridGetCancelCount(edit_grid);
		case GRID_EDITING: return xuiTableGridIsEditing(edit_grid);
#endif
		}
	}
	if (message == MUTATE) {
		switch (wp) {
		case RESET:
			OK(xuiTableViewSetSelectedCell(table, 0, 0));
			OK(xuiTableViewSetOffset(table, 0, 0));
			OK(xuiSetFocusWidget(context, table));
			break;
		case HIDE: case REVEAL:
			columns[TARGET_COL].bVisible = wp == REVEAL;
			OK(xuiTableViewSetColumns(table, columns, COLS));
			break;
		case DISABLE_PARENT: case ENABLE_PARENT:
			OK(xuiWidgetSetEnabled(parent, wp == ENABLE_PARENT));
			break;
		case REMOVE_TAIL: {
			xui_accessible_node_t node = {.iSize = sizeof(node)};
			OK(xuiWidgetGetAccessibleNode(table, 1 + 5 * COLS + 2, &node));
			removed_id = node.iId;
			OK(xuiTableViewSetColumns(table, columns, COLS - 1));
			break;
		}
		case RESTORE_TAIL:
			OK(xuiTableViewSetColumns(table, columns, COLS));
			break;
		case REMEMBER_CELL: {
			xui_accessible_node_t node = {.iSize = sizeof(node)};
			OK(xuiWidgetGetAccessibleNode(table, 1 + 5 * COLS + 2, &node));
			removed_id = node.iId;
			break;
		}
		case SET_ROW_COUNT:
			if (audit_mode == EXPLICIT_ROW_IDENTITY) {
				OK(xuiTableViewSetRows(table, NULL, (int)lp));
			} else {
				virtual_rows = (int)lp;
				OK(xuiTableViewRefreshAdapter(table));
			}
			break;
		case SET_ROW_STYLE: {
			xui_table_view_row_t custom = {.fHeight = 30};
			OK(xuiTableViewSetRows(table, &custom, 1));
			return XUI_OK;
		}
		case ARM_HANDOFF:
			CHECK(!handoff);
			columns[TARGET_COL].bVisible = 1;
			OK(xuiTableViewSetColumns(table, columns, COLS));
			OK(xuiTableViewSetAdapter(table, row_count, get_cell, NULL));
			OK(xuiTableViewSetSelectedCell(table, 0, 0));
			OK(xuiTableViewSetOffset(table, 0, 0));
			OK(xuiSetFocusWidget(context, NULL));
			OK(xuiLayout(context));
			handoff = (int)lp;
			return XUI_OK;
		case TRY_OLD_ID:
			return xuiWidgetPerformAccessibleAction(table, removed_id, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL);
		case SET_TABLE_FOCUSABLE:
			return xuiWidgetSetFocusable(table, lp != 0);
		case REMEMBER_MERGE_CELL: {
			xui_accessible_node_t node = {.iSize = sizeof(node)};
			OK(xuiWidgetGetAccessibleNode(table, 1 + FAR_ROW * COLS + TARGET_COL, &node));
			removed_id = node.iId;
			return XUI_OK;
		}
		case SET_MERGE_WITHOUT_LAYOUT:
			OK(xuiTableViewSetOffset(table, 0, 0));
			return xuiTableViewSetMergeProvider(table, merge_target, NULL);
		case REFRESH_MERGE: {
			const unsigned previous_cells = cell_reads, previous_merges = merge_reads;
			OK(xuiTableViewSetOffset(table, 0, 0));
			refresh_merge = (int)lp;
			OK(audit_mode == MERGE_REFRESH ? xuiTableViewRefresh(table) : xuiTableViewRefreshAdapter(table));
			CHECK(cell_reads == previous_cells && merge_reads == previous_merges);
			printf("merge refresh (%lld): cell reads=0, merge calls=0\n", (long long)lp);
			break;
		}
		case ENTER_SELECTED:
			OK(xuiInputKeyDown(context, XUI_KEY_ENTER, 0));
			return xuiDispatchPendingEvents(context);
		case SELECT_WORK_ROW:
			return xuiTableViewSetSelectedRow(table, (int)lp);
		case SET_MERGE: {
			const unsigned previous_cells = cell_reads, previous_merges = merge_reads;
			if (audit_mode == OWNED_MERGE_IDENTITY) {
				static const xrtownershipops ops = {merge_owner_count, merge_owner_children};
				const xui_callback_owner_t owner = {{&merge_owner, &ops}, merge_owner_hold, merge_owner_drop};
				merge_owner.reject = lp < 0;
				int status = xuiTableViewSetMergeProviderOwned(table, lp ? merge_target : NULL,
					lp ? &merge_owner : NULL, lp ? &owner : NULL);
				CHECK(status == (lp < 0 ? XUI_ERROR_CALLBACK_FAILED : XUI_OK));
				CHECK(merge_owner.refs == (lp > 0 ? 2u : 1u));
				merge_owner.reject = false;
			} else {
				OK(xuiTableViewSetMergeProvider(table, lp ? merge_target : NULL, NULL));
			}
			CHECK(cell_reads == previous_cells && merge_reads == previous_merges);
			printf("merge publication (%lld): cell reads=0, merge calls=0\n", (long long)lp);
			break;
		}
#if XUI_ENABLE_TABLE_GRID
		case GRID_F2: case GRID_ENTER: case GRID_ESCAPE: case GRID_HIDE_AND_ENTER:
			return key_grid_cell(wp);
#endif
		}
		return xuiLayout(context);
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* find_table(IUIAutomation* client, IUIAutomationElement* host)
{
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"Virtual TableView audit")};
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	CHECK(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	CHECK(element);
	return element;
}

static void* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	HRESULT hr = IUIAutomationElement_GetCurrentPattern(element, id, &result);
	if (hr == (HRESULT)UIA_E_NOTSUPPORTED) return NULL;
	HR(hr);
	return result;
}

static int has_pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = pattern(element, id);
	if (!result) return 0;
	IUnknown_Release(result);
	return 1;
}

static IUIAutomationElement* grid_cell(IUIAutomationGridPattern* grid, int row, int column)
{
	IUIAutomationElement* element = NULL;
	IUIAutomationGridItemPattern* item;
	BSTR name = NULL;
	wchar_t expected[24];
	int index;
	HR(IUIAutomationGridPattern_GetItem(grid, row, column, &element));
	CHECK(element);
	HR(IUIAutomationElement_get_CurrentName(element, &name));
	swprintf(expected, ARRAYSIZE(expected), L"Adapter cell %d:%d", row, column);
	CHECK(name && !wcscmp(name, expected));
	SysFreeString(name);
	item = pattern(element, UIA_GridItemPatternId);
	CHECK(item);
	HR(IUIAutomationGridItemPattern_get_CurrentRow(item, &index));
	CHECK(index == row);
	HR(IUIAutomationGridItemPattern_get_CurrentColumn(item, &index));
	CHECK(index == column);
	IUIAutomationGridItemPattern_Release(item);
	return element;
}

static int state(HWND window, WPARAM field)
{
	return (int)SendMessageW(window, READ_STATE, field, 0);
}

static int unchanged(HWND window, int calls)
{
	return state(window, ROW) == 0 && state(window, COLUMN) == 0 &&
		state(window, AT_ORIGIN) && state(window, CALLS) == calls;
}

static BOOL selection_matches(IUIAutomation* client, IUIAutomationSelectionPattern* selection,
	IUIAutomationElement* expected)
{
	IUIAutomationElementArray* array = NULL;
	IUIAutomationElement* selected = NULL;
	BOOL same;
	int length;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	CHECK(array);
	HR(IUIAutomationElementArray_get_Length(array, &length));
	same = FALSE;
	if (length == 1) {
		HR(IUIAutomationElementArray_GetElement(array, 0, &selected));
		HR(IUIAutomation_CompareElements(client, selected, expected, &same));
		IUIAutomationElement_Release(selected);
	}
	IUIAutomationElementArray_Release(array);
	return same;
}

static void check_selection(IUIAutomation* client, IUIAutomationSelectionPattern* selection,
	IUIAutomationElement* expected)
{
	CHECK(selection_matches(client, selection, expected));
}

static void check_disabled(IUIAutomationElement* element, IUIAutomationSelectionItemPattern* item)
{
	BOOL enabled, selected;
	HR(IUIAutomationElement_get_CurrentIsEnabled(element, &enabled));
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(item, &selected));
	CHECK(!enabled && !selected);
	CHECK(!has_pattern(element, UIA_InvokePatternId) && !has_pattern(element, UIA_ScrollItemPatternId));
	CHECK(IUIAutomationSelectionItemPattern_Select(item) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	CHECK(IUIAutomationElement_SetFocus(element) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
}

static unsigned focus_checks, focus_failures;
static void check_focusable(IUIAutomationElement* element, BOOL expected, const char* label)
{
	BOOL actual;
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(element, &actual));
	++focus_checks;
	if (!!actual != !!expected) {
		++focus_failures;
		fprintf(stderr, "%s: IsKeyboardFocusable=%d, expected %d\n", label, !!actual, !!expected);
	}
}

static int hidden_action(HWND window, IUIAutomationElement* anchor, IUIAutomationElement* target,
	const char* label, HRESULT hr, int calls)
{
	BOOL anchor_focused, target_focused;
	int kept = unchanged(window, calls);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(anchor, &anchor_focused));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(target, &target_focused));
	printf("hidden %s: hr=%08lx selected=%d,%d focus(anchor/target)=%d/%d origin=%d callback-delta=%d\n",
		label, (unsigned long)hr, state(window, ROW), state(window, COLUMN),
		!!anchor_focused, !!target_focused, state(window, AT_ORIGIN),
		state(window, CALLS) - calls);
	OK(SendMessageW(window, MUTATE, RESET, 0));
	return FAILED(hr) && kept && anchor_focused && !target_focused;
}

static unsigned total_identity_checks, failed_identity_checks;

#define IDENTITY_CHECK(c) do { ++total_identity_checks; if (!(c)) { ++failed_identity_checks; \
	fprintf(stderr, "TableView identity line %d: %s\n", __LINE__, #c); } } while (0)

static void check_retired(HWND window, IUIAutomationElement* cell,
	IUIAutomationInvokePattern* invoke, IUIAutomationSelectionItemPattern* select,
	IUIAutomationScrollItemPattern* scroll, const char* phase)
{
	const int calls = state(window, CALLS);
	BSTR name = NULL;
	HRESULT get = IUIAutomationElement_get_CurrentName(cell, &name);
	printf("%s: previous 5:2 name hr=%08lx value=%ls\n", phase, (unsigned long)get, name ? name : L"");
	SysFreeString(name);
	IDENTITY_CHECK(FAILED(get));
	IDENTITY_CHECK(FAILED(IUIAutomationInvokePattern_Invoke(invoke)));
	IDENTITY_CHECK(FAILED(IUIAutomationSelectionItemPattern_Select(select)));
	IDENTITY_CHECK(FAILED(IUIAutomationScrollItemPattern_ScrollIntoView(scroll)));
	IDENTITY_CHECK(FAILED(IUIAutomationElement_SetFocus(cell)));
	IDENTITY_CHECK((int)SendMessageW(window, MUTATE, TRY_OLD_ID, 0) == XUI_ERROR_NOT_FOUND);
	IDENTITY_CHECK(unchanged(window, calls));
	OK(SendMessageW(window, MUTATE, RESET, 0));
}

static int probe_retired_merge_cell(HWND window, IUIAutomationElement* cell,
	IUIAutomationInvokePattern* invoke, IUIAutomationSelectionItemPattern* select,
	IUIAutomationScrollItemPattern* scroll, const char* phase)
{
	const HRESULT unavailable = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
	BSTR name = NULL;
	HRESULT get = IUIAutomationElement_get_CurrentName(cell, &name);
	int read_rejected = get == unavailable;
	SysFreeString(name);
	int action_rejected = 0, preserved = 0;
	for (int i = 0; i < 5; ++i) {
		OK(SendMessageW(window, MUTATE, RESET, 0));
		int calls = state(window, CALLS);
		switch (i) {
		case 0: action_rejected += IUIAutomationInvokePattern_Invoke(invoke) == unavailable; break;
		case 1: action_rejected += IUIAutomationSelectionItemPattern_Select(select) == unavailable; break;
		case 2: action_rejected += IUIAutomationScrollItemPattern_ScrollIntoView(scroll) == unavailable; break;
		case 3: action_rejected += IUIAutomationElement_SetFocus(cell) == unavailable; break;
		case 4:
			action_rejected += (int)SendMessageW(window, MUTATE, TRY_OLD_ID, 0) == XUI_ERROR_NOT_FOUND;
			break;
		}
		preserved += unchanged(window, calls);
	}
	printf("%s: unavailable read=%d/1 rejected actions=%d/5 unchanged state=%d/5\n",
		phase, read_rejected, action_rejected, preserved);
	return read_rejected && action_rejected == 5 && preserved == 5;
}

static int merge_identity(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* view, IUIAutomationGridPattern* grid, IUIAutomationSelectionPattern* selection)
{
	IUIAutomationElement *old, *anchor, *covered = NULL, *fresh;
	SAFEARRAY *before = NULL, *after = NULL;
	BOOL same, same_id;
	int rows, calls;
	OK(SendMessageW(window, MUTATE, RESET, 0));
	old = grid_cell(grid, FAR_ROW, TARGET_COL);
	HR(IUIAutomationElement_GetRuntimeId(old, &before));
	CHECK(before);
	IUIAutomationInvokePattern* invoke = pattern(old, UIA_InvokePatternId);
	IUIAutomationSelectionItemPattern* select = pattern(old, UIA_SelectionItemPatternId);
	IUIAutomationScrollItemPattern* scroll = pattern(old, UIA_ScrollItemPatternId);
	CHECK(invoke && select && scroll);
	OK(SendMessageW(window, MUTATE, REMEMBER_MERGE_CELL, 0));
	if (audit_mode == OWNED_MERGE_IDENTITY) {
		OK(SendMessageW(window, MUTATE, SET_MERGE, -1));
		fresh = grid_cell(grid, FAR_ROW, TARGET_COL);
		HR(IUIAutomation_CompareElements(client, old, fresh, &same));
		CHECK(same);
		IUIAutomationElement_Release(fresh);
		puts("rejected owned publication: original cell identity preserved");
	}
	OK(SendMessageW(window, MUTATE, SET_MERGE, 1));
	HR(IUIAutomationGridPattern_get_CurrentRowCount(grid, &rows));
	CHECK(rows == ROWS);
	int merged = probe_retired_merge_cell(window, old, invoke, select, scroll, "merged");
	anchor = grid_cell(grid, FAR_ROW - 1, TARGET_COL);
	HR(IUIAutomationGridPattern_GetItem(grid, FAR_ROW, TARGET_COL, &covered));
	CHECK(covered);
	HR(IUIAutomation_CompareElements(client, anchor, covered, &same));
	CHECK(same);
	IUIAutomationSelectionItemPattern* live = pattern(covered, UIA_SelectionItemPatternId);
	CHECK(live);
	calls = state(window, CALLS);
	HR(IUIAutomationSelectionItemPattern_Select(live));
	CHECK(state(window, ROW) == FAR_ROW - 1 && state(window, COLUMN) == TARGET_COL &&
		state(window, CALLS) == calls + 1 && !state(window, AT_ORIGIN));
	check_selection(client, selection, anchor);
	IUIAutomationSelectionItemPattern_Release(live);
	IUIAutomationElement_Release(covered);
	IUIAutomationElement_Release(anchor);

	OK(SendMessageW(window, MUTATE, SET_MERGE, 0));
	int unmerged = probe_retired_merge_cell(window, old, invoke, select, scroll, "unmerged");
	fresh = grid_cell(grid, FAR_ROW, TARGET_COL);
	HR(IUIAutomationElement_GetRuntimeId(fresh, &after));
	CHECK(after);
	HR(IUIAutomation_CompareRuntimeIds(client, before, after, &same_id));
	SafeArrayDestroy(before);
	SafeArrayDestroy(after);
	live = pattern(fresh, UIA_SelectionItemPatternId);
	CHECK(live);
	calls = state(window, CALLS);
	HR(IUIAutomationSelectionItemPattern_Select(live));
	CHECK(state(window, ROW) == FAR_ROW && state(window, COLUMN) == TARGET_COL &&
		state(window, CALLS) == calls + 1 && !state(window, AT_ORIGIN));
	check_selection(client, selection, fresh);
	IUIAutomationElement* root = find_table(client, host);
	HR(IUIAutomation_CompareElements(client, view, root, &same));
	CHECK(same);
	IUIAutomationElement_Release(root);
	printf("unmerged: fresh identity=%d/1, fresh lookups/actions=2/2, stable root=1/1\n", !same_id);
	IUIAutomationSelectionItemPattern_Release(live);
	IUIAutomationElement_Release(fresh);
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationSelectionItemPattern_Release(select);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationElement_Release(old);
	return merged && unmerged && !same_id ? 0 : 2;
}

static int merged_selection(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* view, IUIAutomationGridPattern* grid, IUIAutomationSelectionPattern* selection)
{
	const bool refresh = audit_mode == MERGE_REFRESH || audit_mode == INLINE_MERGE_REFRESH;
	IUIAutomationInvokePattern* invoke = NULL;
	IUIAutomationScrollItemPattern* scroll = NULL;
	SAFEARRAY *before = NULL, *after = NULL;
	OK(SendMessageW(window, MUTATE, RESET, 0));
	IUIAutomationElement* old = grid_cell(grid, FAR_ROW, TARGET_COL);
	IUIAutomationSelectionItemPattern* selected = pattern(old, UIA_SelectionItemPatternId);
	CHECK(selected);
	if (refresh) {
		invoke = pattern(old, UIA_InvokePatternId);
		scroll = pattern(old, UIA_ScrollItemPatternId);
		CHECK(invoke && scroll);
		HR(IUIAutomationElement_GetRuntimeId(old, &before));
		CHECK(before);
		OK(SendMessageW(window, MUTATE, REMEMBER_MERGE_CELL, 0));
	}
	HR(IUIAutomationSelectionItemPattern_Select(selected));
	check_selection(client, selection, old);
	int calls = state(window, CALLS);
	OK(SendMessageW(window, MUTATE, refresh ? REFRESH_MERGE : SET_MERGE_WITHOUT_LAYOUT, 1));
	IUIAutomationElement* anchor = NULL;
	HR(IUIAutomationGridPattern_GetItem(grid, FAR_ROW, TARGET_COL, &anchor));
	CHECK(anchor);
	IUIAutomationSelectionItemPattern* anchor_item = pattern(anchor, UIA_SelectionItemPatternId);
	CHECK(anchor_item);
	BOOL selected_state = FALSE, focused = FALSE;
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(anchor_item, &selected_state));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(anchor, &focused));
	BOOL native_selection = selection_matches(client, selection, anchor);
	int row = state(window, ROW), column = state(window, COLUMN);
	int unchanged = state(window, AT_ORIGIN) && state(window, CALLS) == calls;
	OK(SendMessageW(window, MUTATE, ENTER_SELECTED, 0));
	int enter_row = state(window, CALLBACK_ROW), enter_column = state(window, CALLBACK_COLUMN);
	int enter_once = state(window, CALLS) == calls + 1;
	printf("merged selection: model=(%d,%d), selected=%d focus=%d selection=%d unchanged=%d enter=(%d,%d) once=%d\n",
		row, column, selected_state, focused, native_selection, unchanged, enter_row, enter_column, enter_once);
	int identity = 1;
	if (refresh) {
		identity &= probe_retired_merge_cell(window, old, invoke, selected, scroll, "after refresh to merged");
		OK(SendMessageW(window, MUTATE, REFRESH_MERGE, 0));
		identity &= probe_retired_merge_cell(window, old, invoke, selected, scroll, "after refresh to unmerged");
		IUIAutomationElement *root = find_table(client, host), *fresh = grid_cell(grid, FAR_ROW, TARGET_COL);
		BOOL same_root = FALSE, same_id = TRUE;
		HR(IUIAutomation_CompareElements(client, view, root, &same_root));
		HR(IUIAutomationElement_GetRuntimeId(fresh, &after));
		CHECK(after);
		HR(IUIAutomation_CompareRuntimeIds(client, before, after, &same_id));
		IUIAutomationSelectionItemPattern* fresh_item = pattern(fresh, UIA_SelectionItemPatternId);
		CHECK(fresh_item);
		HR(IUIAutomationSelectionItemPattern_Select(fresh_item));
		BOOL fresh_selected = selection_matches(client, selection, fresh);
		printf("refresh identity: stable root=%d new runtime ID=%d fresh selection=%d\n",
			same_root, !same_id, fresh_selected);
		identity &= same_root && !same_id && fresh_selected;
		IUIAutomationSelectionItemPattern_Release(fresh_item);
		IUIAutomationElement_Release(fresh);
		IUIAutomationElement_Release(root);
		SafeArrayDestroy(after);
		SafeArrayDestroy(before);
		IUIAutomationScrollItemPattern_Release(scroll);
		IUIAutomationInvokePattern_Release(invoke);
	}
	IUIAutomationSelectionItemPattern_Release(anchor_item);
	IUIAutomationElement_Release(anchor);
	IUIAutomationSelectionItemPattern_Release(selected);
	IUIAutomationElement_Release(old);
	return identity && row == FAR_ROW - 1 && column == TARGET_COL && selected_state && focused && native_selection &&
		unchanged && enter_row == FAR_ROW - 1 && enter_column == TARGET_COL && enter_once ? 0 : 2;
}

static int selection_work(HWND window, IUIAutomation* client, IUIAutomationGridPattern* grid,
	IUIAutomationSelectionPattern* selection)
{
	int rows, row = WORK_ROWS - 5;
	HR(IUIAutomationGridPattern_get_CurrentRowCount(grid, &rows));
	CHECK(rows == WORK_ROWS);
	IUIAutomationElement* target = NULL;
	HR(IUIAutomationGridPattern_GetItem(grid, row, TARGET_COL, &target));
	CHECK(target);
	IUIAutomationSelectionItemPattern* item = pattern(target, UIA_SelectionItemPatternId);
	CHECK(item);
	HR(IUIAutomationSelectionItemPattern_Select(item));
	int before = state(window, CELL_READS);
	BOOL single = selection_matches(client, selection, target);
	int cell_reads_for_selection = state(window, CELL_READS) - before;
	OK(SendMessageW(window, MUTATE, SELECT_WORK_ROW, row));
	int passed = single && cell_reads_for_selection <= 4;
	printf("selection work: rows=%d cell=%d, %d reads\n", rows, single, cell_reads_for_selection);
	for (int phase = 0; phase < 3; ++phase) {
		if (phase == 1) OK(SendMessageW(window, MUTATE, HIDE, 0));
		if (phase == 2) OK(SendMessageW(window, MUTATE, SELECT_WORK_ROW, -1));
		IUIAutomationElementArray* array = NULL;
		int length;
		before = state(window, CELL_READS);
		HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
		CHECK(array);
		HR(IUIAutomationElementArray_get_Length(array, &length));
		int reads = state(window, CELL_READS) - before;
		int expected = phase == 2 ? 0 : COLS - phase;
		int correct = length == expected && reads <= 2 * expected + 2;
		for (int i = 0; i < length; ++i) {
			IUIAutomationElement* element = NULL;
			int selected_row, selected_column;
			HR(IUIAutomationElementArray_GetElement(array, i, &element));
			IUIAutomationGridItemPattern* cell = pattern(element, UIA_GridItemPatternId);
			CHECK(cell);
			HR(IUIAutomationGridItemPattern_get_CurrentRow(cell, &selected_row));
			HR(IUIAutomationGridItemPattern_get_CurrentColumn(cell, &selected_column));
			correct &= selected_row == row && selected_column == (phase == 1 && i >= TARGET_COL ? i + 1 : i);
			IUIAutomationGridItemPattern_Release(cell);
			IUIAutomationElement_Release(element);
		}
		passed &= correct;
		printf("selection work: phase=%d columns=%d expected=%d, %d reads\n", phase, length, expected, reads);
		IUIAutomationElementArray_Release(array);
	}
	IUIAutomationSelectionItemPattern_Release(item);
	IUIAutomationElement_Release(target);
	return passed ? 0 : 2;
}

static int cold_long_merge_selection(HWND window, IUIAutomation* client, IUIAutomationGridPattern* grid,
	IUIAutomationSelectionPattern* selection)
{
	const int calls = state(window, CALLS);
	OK(SendMessageW(window, MUTATE, REFRESH_MERGE, MERGE_LONG));
	const int before = state(window, CELL_READS);
	IUIAutomationElementArray* array = NULL;
	IUIAutomationElement* selected = NULL;
	int length;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	CHECK(array);
	HR(IUIAutomationElementArray_get_Length(array, &length));
	CHECK(length == 1);
	HR(IUIAutomationElementArray_GetElement(array, 0, &selected));
	CHECK(selected);
	const int reads = state(window, CELL_READS) - before;
	const int budget = (WORK_EARLY_ANCHOR + 1) * COLS + 8;

	IUIAutomationGridItemPattern* item = pattern(selected, UIA_GridItemPatternId);
	CHECK(item);
	int row, column, row_span, column_span;
	BOOL focused;
	HR(IUIAutomationGridItemPattern_get_CurrentRow(item, &row));
	HR(IUIAutomationGridItemPattern_get_CurrentColumn(item, &column));
	HR(IUIAutomationGridItemPattern_get_CurrentRowSpan(item, &row_span));
	HR(IUIAutomationGridItemPattern_get_CurrentColumnSpan(item, &column_span));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(selected, &focused));
	const int same_position = state(window, ROW) == row && state(window, COLUMN) == column;
	const int unchanged = state(window, AT_ORIGIN) && state(window, CALLS) == calls;
	printf("cold long merge selection: anchor=(%d,%d) span=%dx%d focused=%d unchanged=%d reads=%d budget=%d\n",
		row, column, row_span, column_span, focused, unchanged, reads, budget);

	/* Extend the same index: the later overlap owns only the uncovered tail. */
	IUIAutomationElement *covered = NULL, *tail = NULL;
	BOOL same = FALSE;
	HR(IUIAutomationGridPattern_GetItem(grid, WORK_TARGET, TARGET_COL, &covered));
	CHECK(covered);
	HR(IUIAutomation_CompareElements(client, selected, covered, &same));
	HR(IUIAutomationGridPattern_GetItem(grid, WORK_TARGET + 1, TARGET_COL, &tail));
	CHECK(tail);
	IUIAutomationGridItemPattern* tail_item = pattern(tail, UIA_GridItemPatternId);
	CHECK(tail_item);
	int tail_row, tail_column;
	HR(IUIAutomationGridItemPattern_get_CurrentRow(tail_item, &tail_row));
	HR(IUIAutomationGridItemPattern_get_CurrentColumn(tail_item, &tail_column));
	printf("continued merge index: covering anchor unchanged=%d overlap tail=(%d,%d)\n", same, tail_row, tail_column);

	IUIAutomationGridItemPattern_Release(tail_item);
	IUIAutomationElement_Release(tail);
	IUIAutomationElement_Release(covered);
	IUIAutomationGridItemPattern_Release(item);
	IUIAutomationElement_Release(selected);
	IUIAutomationElementArray_Release(array);
	return row == WORK_EARLY_ANCHOR && column == 0 && row_span == WORK_TARGET + 1 - row &&
		column_span == TARGET_COL + 1 && focused && same_position && unchanged && same &&
		tail_row == WORK_TARGET - 1 && tail_column == TARGET_COL && reads <= budget ? 0 : 2;
}

static int merge_refresh_work(HWND window, IUIAutomation* client, IUIAutomationGridPattern* grid,
	IUIAutomationSelectionPattern* selection)
{
	int rows;
	HR(IUIAutomationGridPattern_get_CurrentRowCount(grid, &rows));
	CHECK(rows == WORK_ROWS);
	IUIAutomationElement* old = NULL;
	HR(IUIAutomationGridPattern_GetItem(grid, WORK_TARGET, TARGET_COL, &old));
	CHECK(old);
	IUIAutomationSelectionItemPattern* old_item = pattern(old, UIA_SelectionItemPatternId);
	CHECK(old_item);
	HR(IUIAutomationSelectionItemPattern_Select(old_item));
	const int calls = state(window, CALLS);
	OK(SendMessageW(window, MUTATE, REFRESH_MERGE, MERGE_SHORT));

	int before = state(window, CELL_READS);
	/* Same column and a real span, but its two rows cannot contain the selection. */
	IUIAutomationElement* shallow = NULL;
	HR(IUIAutomationGridPattern_GetItem(grid, 1, TARGET_COL, &shallow));
	CHECK(shallow);
	const int grid_reads = state(window, CELL_READS) - before;
	IUIAutomationSelectionItemPattern* near_item = pattern(shallow, UIA_SelectionItemPatternId);
	IUIAutomationGridItemPattern* near_grid_item = pattern(shallow, UIA_GridItemPatternId);
	CHECK(near_item && near_grid_item);
	BOOL near_selected = TRUE, near_focused = TRUE;
	int near_row, near_span;
	HR(IUIAutomationGridItemPattern_get_CurrentRow(near_grid_item, &near_row));
	HR(IUIAutomationGridItemPattern_get_CurrentRowSpan(near_grid_item, &near_span));
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(near_item, &near_selected));
	const int shallow_state = state(window, SHALLOW_NODE_STATE);
	int near_reads = state(window, CELL_READS) - before;
	const int budget = 24;
	printf("post-refresh near UIA target: row=%d span=%d selected=%d Grid.GetItem reads=%d total reads=%d budget=%d\n",
		near_row, near_span, near_selected, grid_reads, near_reads, budget);

	before = state(window, CELL_READS);
	IUIAutomationElementArray* array = NULL;
	IUIAutomationElement* selected = NULL;
	int length;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	CHECK(array);
	HR(IUIAutomationElementArray_get_Length(array, &length));
	CHECK(length == 1);
	HR(IUIAutomationElementArray_GetElement(array, 0, &selected));
	CHECK(selected);
	int selection_reads = state(window, CELL_READS) - before;
	IUIAutomationElement* anchor = NULL;
	HR(IUIAutomationGridPattern_GetItem(grid, WORK_TARGET, TARGET_COL, &anchor));
	CHECK(anchor);
	BOOL same = FALSE, focused = FALSE, selected_state = FALSE;
	HR(IUIAutomation_CompareElements(client, selected, anchor, &same));
	/* Native HasKeyboardFocus resolves the global focus target; check it after Selection. */
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(shallow, &near_focused));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(anchor, &focused));
	IUIAutomationSelectionItemPattern* anchor_item = pattern(anchor, UIA_SelectionItemPatternId);
	CHECK(anchor_item);
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(anchor_item, &selected_state));
	int row = state(window, ROW), column = state(window, COLUMN);
	int unchanged = state(window, AT_ORIGIN) && state(window, CALLS) == calls;
	printf("post-refresh selection: row=%d col=%d same-anchor=%d selected=%d focused=%d unchanged=%d reads=%d\n",
		row, column, same, selected_state, focused, unchanged, selection_reads);

	IUIAutomationSelectionItemPattern_Release(anchor_item);
	IUIAutomationElement_Release(anchor);
	IUIAutomationElement_Release(selected);
	IUIAutomationElementArray_Release(array);
	IUIAutomationGridItemPattern_Release(near_grid_item);
	IUIAutomationSelectionItemPattern_Release(near_item);
	IUIAutomationElement_Release(shallow);
	IUIAutomationSelectionItemPattern_Release(old_item);
	IUIAutomationElement_Release(old);
	if (!(near_row == 0 && near_span == 2 && !near_selected && !near_focused && near_reads <= budget &&
		!(shallow_state & (XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED)) &&
		row == WORK_TARGET - 1 && column == TARGET_COL && same && selected_state && focused && unchanged)) return 2;
	return cold_long_merge_selection(window, client, grid, selection);
}

static int column_identity(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* view, IUIAutomationGridPattern* grid, IUIAutomationSelectionPattern* selection)
{
	OK(SendMessageW(window, MUTATE, RESET, 0));
	IUIAutomationElement* old = grid_cell(grid, 5, 2);
	IUIAutomationInvokePattern* invoke = pattern(old, UIA_InvokePatternId);
	IUIAutomationSelectionItemPattern* select = pattern(old, UIA_SelectionItemPatternId);
	IUIAutomationScrollItemPattern* scroll = pattern(old, UIA_ScrollItemPatternId);
	CHECK(invoke && select && scroll);
	SAFEARRAY *before = NULL, *after = NULL;
	HR(IUIAutomationElement_GetRuntimeId(old, &before));
	CHECK(before);

	OK(SendMessageW(window, MUTATE, REMOVE_TAIL, 0));
	check_retired(window, old, invoke, select, scroll, "after deleting column");
	int count;
	HR(IUIAutomationGridPattern_get_CurrentColumnCount(grid, &count));
	IDENTITY_CHECK(count == COLS - 1);
	IUIAutomationElement *fresh = grid_cell(grid, 8, 1);
	IUIAutomationSelectionItemPattern* fresh_select = pattern(fresh, UIA_SelectionItemPatternId);
	CHECK(fresh_select);
	HR(IUIAutomationSelectionItemPattern_Select(fresh_select));
	IDENTITY_CHECK(state(window, ROW) == 8 && state(window, COLUMN) == 1);
	check_selection(client, selection, fresh);
	IUIAutomationSelectionItemPattern_Release(fresh_select);
	IUIAutomationElement_Release(fresh);
	OK(SendMessageW(window, MUTATE, RESET, 0));

	OK(SendMessageW(window, MUTATE, RESTORE_TAIL, 0));
	check_retired(window, old, invoke, select, scroll, "after reinserting column");
	HR(IUIAutomationGridPattern_get_CurrentColumnCount(grid, &count));
	IDENTITY_CHECK(count == COLS);
	fresh = grid_cell(grid, 5, 2);
	HR(IUIAutomationElement_GetRuntimeId(fresh, &after));
	CHECK(after);
	BOOL same;
	HR(IUIAutomation_CompareRuntimeIds(client, before, after, &same));
	IDENTITY_CHECK(!same);
	IUIAutomationElement* root = find_table(client, host);
	HR(IUIAutomation_CompareElements(client, view, root, &same));
	IDENTITY_CHECK(same);

	IUIAutomationElement_Release(root);
	IUIAutomationElement_Release(fresh);
	SafeArrayDestroy(before);
	SafeArrayDestroy(after);
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationSelectionItemPattern_Release(select);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationElement_Release(old);
	printf("TableView column identity: %u/%u checks passed\n",
		total_identity_checks - failed_identity_checks, total_identity_checks);
	return failed_identity_checks ? 2 : 0;
}

static int row_identity(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* view, IUIAutomationGridPattern* grid, IUIAutomationSelectionPattern* selection)
{
	OK(SendMessageW(window, MUTATE, RESET, 0));
	OK(SendMessageW(window, MUTATE, REMEMBER_CELL, 0));
	IUIAutomationElement* old = grid_cell(grid, 5, 2);
	IUIAutomationInvokePattern* invoke = pattern(old, UIA_InvokePatternId);
	IUIAutomationSelectionItemPattern* select = pattern(old, UIA_SelectionItemPatternId);
	IUIAutomationScrollItemPattern* scroll = pattern(old, UIA_ScrollItemPatternId);
	CHECK(invoke && select && scroll);
	SAFEARRAY *before = NULL, *after = NULL;
	HR(IUIAutomationElement_GetRuntimeId(old, &before));
	CHECK(before);
	int count;
	BOOL same;
	if (audit_mode == OWNED_ROW_IDENTITY) {
		OK(SendMessageW(window, MUTATE, SET_ROW_STYLE, 0));
		HR(IUIAutomationGridPattern_get_CurrentRowCount(grid, &count));
		IDENTITY_CHECK(count == ROWS / 2);
	}
	OK(SendMessageW(window, MUTATE, SET_ROW_COUNT, ROWS));
	HR(IUIAutomationGridPattern_get_CurrentRowCount(grid, &count));
	IDENTITY_CHECK(count == ROWS);
	IUIAutomationElement* fresh = grid_cell(grid, 5, 2);
	HR(IUIAutomationElement_GetRuntimeId(fresh, &after));
	HR(IUIAutomation_CompareRuntimeIds(client, before, after, &same));
	IDENTITY_CHECK(same);
	SafeArrayDestroy(after);
	IUIAutomationElement_Release(fresh);

	/* Do not query the old provider during the gap: a client can miss both updates. */
	OK(SendMessageW(window, MUTATE, SET_ROW_COUNT, 4));
	HR(IUIAutomationGridPattern_get_CurrentRowCount(grid, &count));
	IDENTITY_CHECK(count == 4);
	OK(SendMessageW(window, MUTATE, SET_ROW_COUNT, ROWS));
	check_retired(window, old, invoke, select, scroll, "after reinserting rows");

	fresh = grid_cell(grid, 5, 2);
	HR(IUIAutomationElement_GetRuntimeId(fresh, &after));
	HR(IUIAutomation_CompareRuntimeIds(client, before, after, &same));
	IDENTITY_CHECK(!same);
	IUIAutomationSelectionItemPattern* fresh_select = pattern(fresh, UIA_SelectionItemPatternId);
	CHECK(fresh_select);
	HR(IUIAutomationSelectionItemPattern_Select(fresh_select));
	IDENTITY_CHECK(state(window, ROW) == 5 && state(window, COLUMN) == 2);
	check_selection(client, selection, fresh);
	IUIAutomationElement* root = find_table(client, host);
	HR(IUIAutomation_CompareElements(client, view, root, &same));
	IDENTITY_CHECK(same);
	IUIAutomationElement_Release(root);
	IUIAutomationSelectionItemPattern_Release(fresh_select);
	IUIAutomationElement_Release(fresh);
	SafeArrayDestroy(before);
	SafeArrayDestroy(after);
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationSelectionItemPattern_Release(select);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationElement_Release(old);
	printf("TableView row identity (%d): %u/%u checks passed\n", audit_mode,
		total_identity_checks - failed_identity_checks, total_identity_checks);
	return failed_identity_checks ? 2 : 0;
}

enum { SELECT_CELL, INVOKE_CELL, FOCUS_CELL };

static HRESULT cell_action(IUIAutomationElement* cell, IUIAutomationSelectionItemPattern* select,
	IUIAutomationInvokePattern* invoke, int action)
{
	if (action == SELECT_CELL) return IUIAutomationSelectionItemPattern_Select(select);
	if (action == INVOKE_CELL) return IUIAutomationInvokePattern_Invoke(invoke);
	return IUIAutomationElement_SetFocus(cell);
}

static int action_reentry(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* view, IUIAutomationGridPattern* grid, IUIAutomationSelectionPattern* selection)
{
	IUIAutomationElement* anchor = grid_cell(grid, 0, 0);
	IUIAutomationElement* alternate = grid_cell(grid, 0, 2);
	IUIAutomationElement* target = grid_cell(grid, FAR_ROW, TARGET_COL);
	IUIAutomationSelectionItemPattern* select = pattern(target, UIA_SelectionItemPatternId);
	IUIAutomationInvokePattern* invoke = pattern(target, UIA_InvokePatternId);
	CHECK(select && invoke);

	const char* changes[] = {"rebind", "hide", "select elsewhere"};
	const char* actions[] = {"Select", "Invoke", "SetFocus"};
	for (int change = REBIND_ADAPTER; change <= MOVE_SELECTION; ++change) {
		for (int action = SELECT_CELL; action <= FOCUS_CELL; ++action) {
			OK(SendMessageW(window, MUTATE, ARM_HANDOFF, change));
			const int calls = state(window, CALLS), handoff_count = state(window, HANDOFFS);
			HRESULT hr = cell_action(target, select, invoke, action);
			const int row = state(window, ROW), column = state(window, COLUMN);
			BOOL expected_focused, target_focused, same;
			const int origin = state(window, AT_ORIGIN), delta = state(window, CALLS) - calls;
			IUIAutomationElement* expected = change == MOVE_SELECTION ? alternate : anchor;
			HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(expected, &expected_focused));
			HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(target, &target_focused));
			printf("%s during %s: hr=%08lx selected=%d,%d origin=%d callback-delta=%d focus=%d/%d\n",
				changes[change - 1], actions[action], (unsigned long)hr, row, column, origin, delta,
				!!expected_focused, !!target_focused);
			CHECK(state(window, HANDOFFS) == handoff_count + 1);
			IDENTITY_CHECK(FAILED(hr));
			IDENTITY_CHECK(row == 0 && column == (change == MOVE_SELECTION ? 2 : 0));
			IDENTITY_CHECK(selection_matches(client, selection, expected));
			IDENTITY_CHECK(expected_focused && !target_focused);
			IDENTITY_CHECK(origin);
			IDENTITY_CHECK(delta == 0);

			IUIAutomationElement *current = NULL, *root = find_table(client, host);
			HR(IUIAutomation_CompareElements(client, view, root, &same));
			IDENTITY_CHECK(same);
			IUIAutomationElement_Release(root);
			HR(IUIAutomationGridPattern_GetItem(grid, FAR_ROW, TARGET_COL, &current));
			CHECK(current);
			HR(IUIAutomation_CompareElements(client, target, current, &same));
			IDENTITY_CHECK(same);
			IUIAutomationElement_Release(current);
			if (change == REBIND_ADAPTER) {
				BSTR name = NULL;
				HR(IUIAutomationElement_get_CurrentName(target, &name));
				IDENTITY_CHECK(name && !wcscmp(name, L"Replacement 24:1"));
				SysFreeString(name);
			} else if (change == HIDE_TARGET) {
				BOOL offscreen;
				HR(IUIAutomationElement_get_CurrentIsOffscreen(target, &offscreen));
				IDENTITY_CHECK(offscreen);
				OK(SendMessageW(window, MUTATE, REVEAL, 0));
			}

			/* Cached providers remain usable once the model and focus are stable. */
			const int retry_calls = state(window, CALLS);
			HR(cell_action(target, select, invoke, action));
			HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(target, &target_focused));
			IDENTITY_CHECK(state(window, ROW) == FAR_ROW && state(window, COLUMN) == TARGET_COL);
			IDENTITY_CHECK(selection_matches(client, selection, target));
			IDENTITY_CHECK(target_focused && !state(window, AT_ORIGIN));
			IDENTITY_CHECK(state(window, CALLS) == retry_calls + (action != FOCUS_CELL));
		}
	}
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationSelectionItemPattern_Release(select);
	IUIAutomationElement_Release(target);
	IUIAutomationElement_Release(alternate);
	IUIAutomationElement_Release(anchor);
	printf("TableView UIA action reentry: %u/%u checks passed\n",
		total_identity_checks - failed_identity_checks, total_identity_checks);
	return failed_identity_checks ? 2 : 0;
}
#undef IDENTITY_CHECK

#if XUI_ENABLE_TABLE_GRID
static IUIAutomationElement* focused_edit(IUIAutomation* client, IUIAutomationElement* host)
{
	IUIAutomationCondition *kind = NULL, *focus = NULL, *both = NULL;
	IUIAutomationElement* editor = NULL;
	VARIANT type = {.vt = VT_I4, .lVal = UIA_EditControlTypeId};
	VARIANT has_focus = {.vt = VT_BOOL, .boolVal = VARIANT_TRUE};
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_ControlTypePropertyId, type, &kind));
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_HasKeyboardFocusPropertyId, has_focus, &focus));
	HR(IUIAutomation_CreateAndCondition(client, kind, focus, &both));
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, both, &editor));
	IUIAutomationCondition_Release(both);
	IUIAutomationCondition_Release(focus);
	IUIAutomationCondition_Release(kind);
	CHECK(editor);
	return editor;
}

static void check_element_name(IUIAutomationElement* element, const wchar_t* expected)
{
	BSTR text = NULL;
	HR(IUIAutomationElement_get_CurrentName(element, &text));
	CHECK(text && !wcscmp(text, expected));
	SysFreeString(text);
}

static void set_edit_value(IUIAutomationValuePattern* value, const wchar_t* text)
{
	BSTR expected = SysAllocString(text), actual = NULL;
	CHECK(expected);
	HR(IUIAutomationValuePattern_SetValue(value, expected));
	HR(IUIAutomationValuePattern_get_CurrentValue(value, &actual));
	CHECK(actual && !wcscmp(actual, expected));
	SysFreeString(actual);
	SysFreeString(expected);
}

static void audit_grid_edit(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* view, IUIAutomationGridPattern* grid)
{
	IUIAutomationElement* target = grid_cell(grid, 0, TARGET_COL);
	IUIAutomationSelectionPattern* selection = pattern(view, UIA_SelectionPatternId);
	CHECK(selection);
	HR(IUIAutomationElement_SetFocus(target));
	CHECK(selection_matches(client, selection, target));
	const WPARAM commands[] = {GRID_ENTER, GRID_ESCAPE, GRID_HIDE_AND_ENTER};
	const wchar_t* drafts[] = {L"committed through UIA", L"cancel through UIA", L"hidden through UIA"};
	for (size_t i = 0; i < ARRAYSIZE(commands); ++i) {
		OK(SendMessageW(window, MUTATE, GRID_F2, 0));
		CHECK(state(window, GRID_EDITING));
		IUIAutomationElement* editor = focused_edit(client, host);
		IUIAutomationValuePattern* value = pattern(editor, UIA_ValuePatternId);
		CHECK(value);
		BSTR initial = NULL;
		HR(IUIAutomationValuePattern_get_CurrentValue(value, &initial));
		CHECK(initial && !wcscmp(initial, i == 0 ? L"Adapter cell 0:1" : drafts[0]));
		SysFreeString(initial);
		set_edit_value(value, drafts[i]);
		OK(SendMessageW(window, MUTATE, commands[i], 0));
		printf("grid edit %zu: writes=%d cancels=%d editing=%d\n", i,
			state(window, GRID_WRITES), state(window, GRID_CANCELS), state(window, GRID_EDITING));
		CHECK(state(window, GRID_WRITES) == 1 && state(window, GRID_CANCELS) == (int)i && !state(window, GRID_EDITING));
		if (i != 2) {
			BOOL focused, same;
			IUIAutomationElement* current = NULL;
			HR(IUIAutomationGridPattern_GetItem(grid, 0, TARGET_COL, &current));
			CHECK(current);
			HR(IUIAutomation_CompareElements(client, target, current, &same));
			HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(target, &focused));
			CHECK(same && focused && selection_matches(client, selection, target));
			check_element_name(target, drafts[0]);
			IUIAutomationElement_Release(current);
		}
		IUIAutomationValuePattern_Release(value);
		IUIAutomationElement_Release(editor);
	}
	OK(SendMessageW(window, MUTATE, REVEAL, 0));
	check_element_name(target, drafts[0]);
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationElement_Release(target);
	puts("TableGrid native edit: selection, commit, cancel, hidden target and cell focus passed");
}
#endif

static int client_main(HWND window)
{
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *view, *anchor, *target, *disabled_cell, *disabled_row, *container;
	IUIAutomationGridPattern* grid;
	IUIAutomationSelectionPattern* selection;
	IUIAutomationSelectionItemPattern *item, *disabled_item, *disabled_row_item;
	IUIAutomationInvokePattern* invoke;
	IUIAutomationScrollItemPattern* scroll;
	BOOL flag;
	int count, calls, hidden_selection, hidden_invoke, hidden_scroll, fixed;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host);
	view = find_table(client, host);
#if XUI_ENABLE_TABLE_GRID
	if (audit_mode == GRID_EDIT) {
		grid = pattern(view, UIA_GridPatternId);
		CHECK(grid);
		audit_grid_edit(window, client, host, view, grid);
		IUIAutomationGridPattern_Release(grid);
		IUIAutomationElement_Release(view);
		IUIAutomationElement_Release(host);
		IUIAutomation_Release(client);
		CoUninitialize();
		return 0;
	}
#endif
	grid = pattern(view, UIA_GridPatternId);
	selection = pattern(view, UIA_SelectionPatternId);
	CHECK(grid && selection);
	if (audit_mode != FULL_AUDIT) {
		int result = audit_mode == ACTION_REENTRY ? action_reentry(window, client, host, view, grid, selection) :
			audit_mode == COLUMN_IDENTITY ? column_identity(window, client, host, view, grid, selection) :
			(audit_mode == MERGE_IDENTITY || audit_mode == OWNED_MERGE_IDENTITY) ?
				merge_identity(window, client, host, view, grid, selection) :
			(audit_mode == MERGE_SELECTION || audit_mode == MERGE_REFRESH || audit_mode == INLINE_MERGE_REFRESH) ?
				merged_selection(window, client, host, view, grid, selection) :
			audit_mode == SELECTION_WORK ? selection_work(window, client, grid, selection) :
			audit_mode == MERGE_REFRESH_WORK ? merge_refresh_work(window, client, grid, selection) :
			row_identity(window, client, host, view, grid, selection);
		IUIAutomationSelectionPattern_Release(selection);
		IUIAutomationGridPattern_Release(grid);
		IUIAutomationElement_Release(view);
		IUIAutomationElement_Release(host);
		IUIAutomation_Release(client);
		CoUninitialize();
		return result;
	}
	HR(IUIAutomationGridPattern_get_CurrentRowCount(grid, &count));
	CHECK(count == ROWS);
	HR(IUIAutomationGridPattern_get_CurrentColumnCount(grid, &count));
	CHECK(count == COLS);
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &flag));
	CHECK(!flag);
	anchor = grid_cell(grid, 0, 0);
	target = grid_cell(grid, FAR_ROW, TARGET_COL);
	disabled_cell = grid_cell(grid, 1, 0);
	disabled_row = grid_cell(grid, 2, 0);
	item = pattern(target, UIA_SelectionItemPatternId);
	invoke = pattern(target, UIA_InvokePatternId);
	scroll = pattern(target, UIA_ScrollItemPatternId);
	disabled_item = pattern(disabled_cell, UIA_SelectionItemPatternId);
	disabled_row_item = pattern(disabled_row, UIA_SelectionItemPatternId);
	CHECK(item && invoke && scroll && disabled_item && disabled_row_item);
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(item, &container));
	HR(IUIAutomation_CompareElements(client, container, view, &flag));
	CHECK(flag);
	IUIAutomationElement_Release(container);

	OK(SendMessageW(window, MUTATE, RESET, 0));
	check_selection(client, selection, anchor);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(target, &flag));
	CHECK(flag);
	check_focusable(view, TRUE, "enabled table");
	check_focusable(anchor, TRUE, "visible enabled cell");
	check_focusable(target, TRUE, "enabled cell outside the viewport");
	check_focusable(disabled_cell, FALSE, "disabled cell");
	check_focusable(disabled_row, FALSE, "disabled row's cell");
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(target, &flag));
	CHECK(!flag && !state(window, AT_ORIGIN) && state(window, CALLS) == 0);
	check_selection(client, selection, anchor);
	OK(SendMessageW(window, MUTATE, RESET, 0));
	HR(IUIAutomationSelectionItemPattern_Select(item));
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(item, &flag));
	CHECK(flag && state(window, ROW) == FAR_ROW && state(window, COLUMN) == TARGET_COL &&
		state(window, CALLS) == 1 && !state(window, AT_ORIGIN));
	check_selection(client, selection, target);
	puts("visible virtual cell: GridItem, SelectionContainer, ScrollIntoView and Select passed");

	OK(SendMessageW(window, MUTATE, RESET, 0));
	check_disabled(disabled_cell, disabled_item);
	check_disabled(disabled_row, disabled_row_item);
	CHECK(unchanged(window, 1));
	OK(SendMessageW(window, MUTATE, DISABLE_PARENT, 0));
	check_focusable(view, FALSE, "table under a disabled ancestor");
	check_focusable(target, FALSE, "cell under a disabled ancestor");
	check_disabled(target, item);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	CHECK(IUIAutomationScrollItemPattern_ScrollIntoView(scroll) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	CHECK(state(window, ROW) == 0 && state(window, COLUMN) == 0 && state(window, AT_ORIGIN) && state(window, CALLS) == 1);
	OK(SendMessageW(window, MUTATE, ENABLE_PARENT, 0));
	OK(SendMessageW(window, MUTATE, RESET, 0));
	puts("disabled virtual cell, disabled row and disabled ancestor: rejected without selection or scroll side effects");

	OK(SendMessageW(window, MUTATE, HIDE, 0));
	container = grid_cell(grid, FAR_ROW, TARGET_COL);
	HR(IUIAutomation_CompareElements(client, container, target, &flag));
	CHECK(flag);
	IUIAutomationElement_Release(container);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(target, &flag));
	CHECK(flag);
	check_focusable(target, FALSE, "hidden column");
	hidden_selection = has_pattern(target, UIA_SelectionItemPatternId);
	hidden_invoke = has_pattern(target, UIA_InvokePatternId);
	hidden_scroll = has_pattern(target, UIA_ScrollItemPatternId);
	printf("hidden grid coordinate: same identity, offscreen, patterns selection=%d invoke=%d scroll=%d\n",
		hidden_selection, hidden_invoke, hidden_scroll);
	fixed = !hidden_selection && !hidden_invoke && !hidden_scroll;
	calls = state(window, CALLS);
	fixed &= hidden_action(window, anchor, target, "Select", IUIAutomationSelectionItemPattern_Select(item), calls);
	calls = state(window, CALLS);
	fixed &= hidden_action(window, anchor, target, "SetFocus", IUIAutomationElement_SetFocus(target), calls);
	calls = state(window, CALLS);
	fixed &= hidden_action(window, anchor, target, "Invoke", IUIAutomationInvokePattern_Invoke(invoke), calls);
	calls = state(window, CALLS);
	fixed &= hidden_action(window, anchor, target, "ScrollIntoView", IUIAutomationScrollItemPattern_ScrollIntoView(scroll), calls);
	check_selection(client, selection, anchor);
	OK(SendMessageW(window, MUTATE, REVEAL, 0));
	check_focusable(target, TRUE, "re-shown column");
	CHECK(has_pattern(target, UIA_SelectionItemPatternId) && has_pattern(target, UIA_InvokePatternId) &&
		has_pattern(target, UIA_ScrollItemPatternId));
	calls = state(window, CALLS);
	HR(IUIAutomationSelectionItemPattern_Select(item));
	CHECK(state(window, CALLS) == calls + 1);
	check_selection(client, selection, target);
	puts("re-shown column: same grid coordinate and cached SelectionItem restored");
	OK(SendMessageW(window, MUTATE, SET_TABLE_FOCUSABLE, 0));
	check_focusable(view, FALSE, "table configured nonfocusable");
	check_focusable(target, FALSE, "cell in a nonfocusable table");
	CHECK(has_pattern(target, UIA_ScrollItemPatternId));
	OK(SendMessageW(window, MUTATE, SET_TABLE_FOCUSABLE, 1));
	check_focusable(view, TRUE, "table made focusable again");
	check_focusable(target, TRUE, "cell in a focusable table");
	printf("TableView UIA keyboard focusability: %u/%u checks passed\n", focus_checks - focus_failures, focus_checks);

	IUIAutomationSelectionItemPattern_Release(disabled_row_item);
	IUIAutomationSelectionItemPattern_Release(disabled_item);
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationSelectionItemPattern_Release(item);
	IUIAutomationElement_Release(disabled_row);
	IUIAutomationElement_Release(disabled_cell);
	IUIAutomationElement_Release(target);
	IUIAutomationElement_Release(anchor);
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationGridPattern_Release(grid);
	IUIAutomationElement_Release(view);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return fixed && !focus_failures ? 0 : 2;
}

static HANDLE start_client(HWND window, wchar_t* desktop_name)
{
	wchar_t executable[1024], command[1152];
	DWORD length = GetModuleFileNameW(NULL, executable, ARRAYSIZE(executable));
	CHECK(length > 0 && length < ARRAYSIZE(executable));
	CHECK(swprintf(command, ARRAYSIZE(command), L"\"%ls\" --client %d %llu",
		executable, audit_mode, (unsigned long long)(UINT_PTR)window) > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
	PROCESS_INFORMATION client = {0};
	CHECK(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &client));
	CloseHandle(client.hThread);
	return client.hProcess;
}

int main(int argc, char** argv)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.TableView.UIA.Probe"};
	RECT client;
	MSG message;
	HANDLE client_handle;
	HWND window;
	DWORD started, result;
	wchar_t desktop_name[64];
	HDESK previous = NULL, desktop = NULL;
	xui_test_proxy_state_t proxy;
	xui_widget root;
	xui_table_view_row_t rows[3] = {[2] = {.bDisabled = 1}};
	xui_table_view_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns, .iColumnCount = COLS,
		.fDefaultRowHeight = 24, .fHeaderHeight = 24, .iSelectionMode = XUI_TABLE_VIEW_SELECTION_CELL};

	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc == 4 && !strcmp(argv[1], "--client")) {
		DWORD host_process;
		audit_mode = atoi(argv[2]);
		window = (HWND)(UINT_PTR)strtoull(argv[3], NULL, 10);
		CHECK(audit_mode >= FULL_AUDIT && audit_mode <= MERGE_REFRESH_WORK);
		CHECK(GetWindowThreadProcessId(window, &host_process) && host_process != GetCurrentProcessId());
		return client_main(window);
	}
	if (argc == 2 && !strcmp(argv[1], "--column-identity")) audit_mode = COLUMN_IDENTITY;
	else if (argc == 2 && !strcmp(argv[1], "--row-identity")) audit_mode = EXPLICIT_ROW_IDENTITY;
	else if (argc == 2 && !strcmp(argv[1], "--virtual-row-identity")) audit_mode = VIRTUAL_ROW_IDENTITY;
	else if (argc == 2 && !strcmp(argv[1], "--owned-row-identity")) audit_mode = OWNED_ROW_IDENTITY;
	else if (argc == 2 && !strcmp(argv[1], "--action-reentry")) audit_mode = ACTION_REENTRY;
	else if (argc == 2 && !strcmp(argv[1], "--merge-identity")) audit_mode = MERGE_IDENTITY;
	else if (argc == 2 && !strcmp(argv[1], "--owned-merge-identity")) audit_mode = OWNED_MERGE_IDENTITY;
	else if (argc == 2 && !strcmp(argv[1], "--merge-selection")) audit_mode = MERGE_SELECTION;
	else if (argc == 2 && !strcmp(argv[1], "--selection-work")) audit_mode = SELECTION_WORK;
	else if (argc == 2 && !strcmp(argv[1], "--merge-refresh")) audit_mode = MERGE_REFRESH;
	else if (argc == 2 && !strcmp(argv[1], "--inline-merge-refresh")) audit_mode = INLINE_MERGE_REFRESH;
	else if (argc == 2 && !strcmp(argv[1], "--merge-refresh-work")) audit_mode = MERGE_REFRESH_WORK;
	else if (argc == 2 && !strcmp(argv[1], "--grid-edit")) {
#if XUI_ENABLE_TABLE_GRID
		audit_mode = GRID_EDIT;
#else
		puts("TableGrid disabled; skipping native edit probe");
		return 0;
#endif
	}
	else if (argc != 1) return 1;
	/* All modes use a private desktop and a separate client process. */
	CHECK(swprintf(desktop_name, ARRAYSIZE(desktop_name), L"XUI-TableView-UIA-%lu", GetCurrentProcessId()) > 0);
	previous = GetThreadDesktop(GetCurrentThreadId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	window = CreateWindowExW(WS_EX_NOACTIVATE,
		wc.lpszClassName, L"TableView accessibility probe", WS_OVERLAPPEDWINDOW,
		20, 20,
		390, 240, NULL, NULL, wc.hInstance, NULL);
	CHECK(window && GetClientRect(window, &client));
	for (int row = 0; row < ROWS; ++row)
		for (int col = 0; col < COLS; ++col) {
			snprintf(names[row][col], sizeof(names[row][col]), "Adapter cell %d:%d", row, col);
			snprintf(replacement_names[row][col], sizeof(replacement_names[row][col]), "Replacement %d:%d", row, col);
		}
	xuiTestProxyInit(&proxy);
	if (audit_mode == ACTION_REENTRY) {
		proxy_set_ime = proxy.tProxy.imeSetEnabled;
		proxy.tProxy.imeSetEnabled = set_ime;
	}
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, client.right, client.bottom));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetCreate(context, &parent));
	OK(xuiWidgetAddChild(root, parent));
	OK(xuiWidgetSetRect(parent, (xui_rect_t){10, 10, 310, 180}));
#if XUI_ENABLE_TABLE_GRID
	if (audit_mode == GRID_EDIT) {
		const xui_table_grid_desc_t edit_desc = {.iSize = sizeof(edit_desc), .arrColumns = columns, .iColumnCount = COLS,
			.iEditMode = XUI_TABLE_GRID_EDIT_DISPLAY, .iSelectionMode = XUI_TABLE_VIEW_SELECTION_CELL,
			.onCount = row_count, .onCell = get_cell, .onSet = write_grid_cell,
			.fDefaultRowHeight = 24, .fHeaderHeight = 24};
		OK(xuiTableGridCreate(context, &edit_grid, &edit_desc));
		OK(xuiWidgetAddChild(parent, edit_grid));
		OK(xuiWidgetSetRect(edit_grid, (xui_rect_t){10, 10, 260, 145}));
		table = xuiTableGridGetTableView(edit_grid);
		CHECK(table);
	} else
#endif
	{
		OK(xuiTableViewCreate(context, &table, &desc));
		OK(xuiWidgetAddChild(parent, table));
		OK(xuiWidgetSetRect(table, (xui_rect_t){10, 10, 260, 145}));
	}
	OK(xuiWidgetSetAccessibleName(table, "Virtual TableView audit"));
	if (audit_mode == EXPLICIT_ROW_IDENTITY) {
		OK(xuiTableViewSetRows(table, NULL, ROWS / 2));
		OK(xuiTableViewSetAdapter(table, NULL, get_cell, NULL));
	} else if (audit_mode == OWNED_ROW_IDENTITY) {
		virtual_rows = ROWS / 2;
		OK(xuiTableViewSetAdapterOwned(table, row_count, NULL, NULL, get_owned_cell, NULL, NULL));
	} else if (audit_mode != GRID_EDIT) {
		if (audit_mode == VIRTUAL_ROW_IDENTITY) virtual_rows = ROWS / 2;
		if (audit_mode == SELECTION_WORK || audit_mode == MERGE_REFRESH_WORK) virtual_rows = WORK_ROWS;
		OK(xuiTableViewSetRows(table, rows, ARRAYSIZE(rows)));
		OK(xuiTableViewSetAdapter(table, row_count, get_cell, NULL));
	}
	OK(xuiTableViewSetSelect(table, on_select, NULL));
	if (audit_mode == MERGE_REFRESH) OK(xuiTableViewSetMergeProvider(table, merge_target, NULL));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, client.right, client.bottom}));
	ShowWindow(window, SW_SHOWNOACTIVATE);
	started = GetTickCount();
	if (audit_mode == ACTION_REENTRY || audit_mode == GRID_EDIT ||
		audit_mode == MERGE_IDENTITY || audit_mode == OWNED_MERGE_IDENTITY) {
		SetFocus(window);
		CHECK(GetFocus() == window);
	}
	client_handle = start_client(window, desktop_name);
	CHECK(client_handle);
	while (WaitForSingleObject(client_handle, 0) == WAIT_TIMEOUT) {
		if (GetTickCount() - started >= (audit_mode == ACTION_REENTRY ? 40000u : 20000u)) {
			TerminateProcess(client_handle, 1);
			CHECK(!"UIA client timeout");
		}
		CHECK(MsgWaitForMultipleObjects(1, &client_handle, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeProcess(client_handle, &result));
	CloseHandle(client_handle);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	if (desktop && SetThreadDesktop(previous)) CloseDesktop(desktop);
	return (int)result;
}
