/* Audit retained UIA identities, focus versus selection, and retirement during reentry. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <psapi.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { printf("ERROR line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { printf("ERROR line %d: %08lx %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { PARENT = 0, TARGET = INT_MAX, SIBLING = 87, REPLACEMENT = 125,
	REFRESH = WM_APP + 1, CHECKED, DIRECT_ACTION, SEED_FOCUS, SET_SELECTION, QUERY_SELECTION,
	QUERY_SELECT_COUNT, REUSE, QUERY_TARGET_ID, PREPARE_DRAG, QUERY_DRAG_RESULT,
	PUBLISH_DURING_DRAG, CHURN_REFRESH };
enum { IDENTITY, FOCUS, RETIREMENT, PUBLICATION_REENTRY, CHURN_STABLE, CHURN_REPLACE };
enum { CHURN_ROWS = 64, CHURN_ROUNDS = 128, CALLBACK_ROW = 1000 };

typedef struct fixture_t {
	xui_context context;
	xui_widget tree;
	xui_data_object drag;
	int phase;
	int mode;
	int leaves;
	int callback_count, callback_outer_id;
	uint64_t target_id, parent_id;
} fixture_t;

static int adapter_count(xui_widget tree, void* user)
{
	(void)tree;
	(void)user;
	return ((fixture_t*)user)->mode >= CHURN_STABLE ? CHURN_ROWS : 3;
}

static int adapter_node(xui_widget tree, int index, xui_tree_view_node_t* node, void* user)
{
	const int order[][3] = {{PARENT, TARGET, SIBLING}, {SIBLING, PARENT, TARGET},
		{SIBLING, PARENT, REPLACEMENT}};
	fixture_t* f = user;
	if (f->mode >= CHURN_STABLE) {
		*node = (xui_tree_view_node_t){.iId = index + 100 + CHURN_ROWS * f->phase,
			.iParent = -1, .sText = "Churn row", .bEnabled = 1, .bCheckReserved = 1};
		/* Retain half the identities, interleaved with the replaced rows. */
		if (index % 2 == 0) node->iId = index;
		return XUI_OK;
	}
	int id = order[f->phase][index];
	(void)tree;
	*node = (xui_tree_view_node_t){.iId = id,
		.iParent = (id == TARGET || id == REPLACEMENT) ? PARENT : -1,
		.sText = id == PARENT ? "Parent" : id == TARGET ? "Target" :
			id == SIBLING ? "Sibling" : "Replacement",
		.bExpanded = id == PARENT && f->mode != FOCUS, .bEnabled = 1, .bCheckReserved = id != SIBLING};
	return XUI_OK;
}

static xui_accessible_node_t read_node(xui_widget tree, int index)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	OK(xuiWidgetGetAccessibleNode(tree, index, &node));
	return node;
}

static int tree_drag_source(xui_widget widget, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	return event->iType == XUI_EVENT_DRAG_BEGIN ?
		xuiDragBegin(f->context, widget, f->drag, XUI_DRAG_EFFECT_COPY, XUI_DRAG_EFFECT_COPY) : XUI_OK;
}

static int tree_drag_target(xui_widget widget, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	(void)widget;
	if (event->iType == XUI_EVENT_DRAG_LEAVE) {
		if (f->mode == PUBLICATION_REENTRY) {
			xui_tree_view_node_t rows[32];
			CHECK(++f->leaves == 1);
			f->callback_count = xuiTreeViewGetNodeCount(f->tree);
			f->callback_outer_id = xuiTreeViewFindNode(f->tree, REPLACEMENT);
			for (int i = 0; i < (int)ARRAYSIZE(rows); ++i)
				rows[i] = (xui_tree_view_node_t){.iId = CALLBACK_ROW + i, .iParent = -1,
					.sText = "Nested model", .bEnabled = 1};
			OK(xuiTreeViewSetNodes(f->tree, rows, ARRAYSIZE(rows)));
			OK(xuiTreeViewSetSelected(f->tree, CALLBACK_ROW));
			OK(xuiTreeViewSetScroll(f->tree, 72.0f));
			CHECK(xuiTreeViewGetScroll(f->tree) == 72.0f);
			return XUI_OK;
		}
		const xui_tree_view_node_t nodes[] = {
			{.iId = PARENT, .iParent = -1, .sText = "Parent", .bExpanded = 1, .bEnabled = 1},
			{.iId = TARGET, .iParent = PARENT, .sText = "During reveal", .bEnabled = 1, .bCheckReserved = 1}
		};
		CHECK(++f->leaves == 1 && xuiTreeViewGetVisibleIndexOfId(f->tree, TARGET) >= 0);
		OK(xuiTreeViewSetNodes(f->tree, nodes, 1));
		OK(xuiTreeViewSetNodes(f->tree, nodes, 2));
	} else if (event->iType == XUI_EVENT_DRAG_ENTER || event->iType == XUI_EVENT_DRAG_OVER) {
		return xuiDragAccept(f->context, XUI_DRAG_EFFECT_COPY);
	}
	return XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	fixture_t* f = (fixture_t*)GetWindowLongPtrW(window, GWLP_USERDATA);
	if (message == REFRESH) {
		f->phase = (int)wp;
		OK(xuiTreeViewRefreshAdapter(f->tree));
		OK(xuiLayout(f->context));
		int child = f->phase == 1 ? TARGET : REPLACEMENT;
		int pos = xuiTreeViewFindNode(f->tree, child);
		CHECK(pos == 2);
		xui_accessible_node_t node = read_node(f->tree, pos + 1);
		float bounds_y = node.tBounds.fY;
		xui_accessible_node_t parent = read_node(f->tree, 2);
		CHECK(parent.iRole == XUI_ACCESSIBLE_ROLE_TREE_ITEM &&
			node.iRole == XUI_ACCESSIBLE_ROLE_TREE_ITEM && node.iParentId == parent.iId &&
			(parent.iState & XUI_ACCESSIBLE_STATE_EXPANDED) && node.tBounds.fH > 0);
		int snapshot_ok = parent.iId == f->parent_id &&
			(f->phase == 1 ? node.iId == f->target_id : node.iId != f->target_id);
		printf("snapshot phase=%d parent=%llu child=%llu y=%.1f\n", f->phase,
			(unsigned long long)parent.iId, (unsigned long long)node.iId, bounds_y);
		return snapshot_ok;
	}
	if (message == CHECKED) return xuiTreeViewGetNodeChecked(f->tree, (int)wp);
	if (message == DIRECT_ACTION)
		return xuiWidgetPerformAccessibleAction(f->tree, lp ? *(const uint64_t*)lp : f->target_id,
			XUI_ACCESSIBLE_ACTION_TOGGLE, NULL);
	if (message == SEED_FOCUS) {
		OK(xuiTreeViewSetSelected(f->tree, TARGET));
		OK(xuiSetFocusWidget(f->context, f->tree));
		return 0;
	}
	if (message == SET_SELECTION) return xuiTreeViewSetSelected(f->tree, (int)wp);
	if (message == QUERY_SELECTION) return xuiTreeViewGetSelected(f->tree);
	if (message == QUERY_SELECT_COUNT) return xuiTreeViewGetSelectCount(f->tree);
	if (message == QUERY_TARGET_ID) {
		int pos = xuiTreeViewFindNode(f->tree, TARGET);
		CHECK(lp);
		*(uint64_t*)lp = pos < 0 ? 0 : read_node(f->tree, pos + 1).iId;
		return 0;
	}
	if (message == REUSE) {
		if (wp == 0) {
			f->phase = 1;
			OK(xuiTreeViewRefreshAdapter(f->tree));
		} else if (wp == 1) {
			const xui_tree_view_node_t duplicates[] = {
				{.iId = TARGET, .iParent = -1, .sText = "Duplicate", .bEnabled = 1},
				{.iId = TARGET, .iParent = -1, .sText = "Duplicate", .bEnabled = 1}
			};
			return xuiTreeViewSetNodes(f->tree, duplicates, 2);
		} else {
			OK(xuiTreeViewClear(f->tree));
			OK(xuiTreeViewAddNode(f->tree, TARGET, -1, "Added after clear"));
			OK(xuiTreeViewSetNodeDecorations(f->tree, TARGET, 0, 1));
		}
		OK(xuiLayout(f->context));
		return XUI_OK;
	}
	if (message == PREPARE_DRAG) {
		const xui_tree_view_node_t nodes[] = {
			{.iId = PARENT, .iParent = -1, .sText = "Parent", .bEnabled = 1},
			{.iId = TARGET, .iParent = PARENT, .sText = "Before reveal", .bEnabled = 1, .bCheckReserved = 1}
		};
		f->leaves = 0;
		OK(xuiInputPointerUp(f->context, 340, 25, XUI_POINTER_BUTTON_LEFT, 0));
		OK(xuiDispatchPendingEvents(f->context));
		OK(xuiTreeViewClear(f->tree));
		OK(xuiTreeViewSetNodes(f->tree, nodes, 2));
		OK(xuiLayout(f->context));
		const int left = XUI_POINTER_BUTTON_LEFT;
		OK(xuiInputPointerDown(f->context, 85, 22, left, left));
		OK(xuiDispatchPendingEvents(f->context));
		CHECK(xuiGetPointerCapture(f->context) == f->tree);
		OK(xuiInputPointerMove(f->context, 340, 25, left));
		OK(xuiDispatchPendingEvents(f->context));
		CHECK(xuiDragIsActive(f->context) && xuiTreeViewGetVisibleIndexOfId(f->tree, TARGET) < 0);
		return 0;
	}
	if (message == QUERY_DRAG_RESULT) {
		OK(xuiLayout(f->context));
		CHECK(f->leaves == 1 && !xuiDragIsActive(f->context) && xuiGetPointerCapture(f->context) == NULL &&
			xuiTreeViewGetVisibleIndexOfId(f->tree, TARGET) == 1);
		return xuiTreeViewGetFocusIndex(f->tree);
	}
	if (message == CHURN_REFRESH) {
		f->phase = (int)wp;
		OK(xuiTreeViewRefreshAdapter(f->tree));
		return 0;
	}
	if (message == PUBLISH_DURING_DRAG) {
		const xui_tree_view_node_t row = {.iId = REPLACEMENT, .iParent = -1,
			.sText = "Outer model", .bEnabled = 1};
		CHECK(SendMessageW(window, PREPARE_DRAG, 0, 0) == 0);
		f->phase = 2;
		int status = wp == 0 ? xuiTreeViewSetNodes(f->tree, &row, 1) :
			wp == 1 ? xuiTreeViewRefreshAdapter(f->tree) : xuiTreeViewClear(f->tree);
		int count = xuiTreeViewGetNodeCount(f->tree);
		int selected = xuiTreeViewGetSelected(f->tree);
		int visible = xuiTreeViewGetVisibleCount(f->tree);
		float scroll = xuiTreeViewGetScroll(f->tree);
		int released = !xuiDragIsActive(f->context) && xuiGetPointerCapture(f->context) == NULL;
		int passed = status == XUI_OK && f->leaves == 1 && released &&
			f->callback_count == (wp == 0 ? 1 : wp == 1 ? 3 : 0) &&
			(f->callback_outer_id >= 0) == (wp != 2) &&
			count == 32 && visible == count && selected == CALLBACK_ROW && scroll == 72.0f;
		printf("%s %s: status=%d leaves=%d released=%d callback-count=%d callback-outer-index=%d final-count=%d visible=%d selection=%d scroll=%.1f\n",
			passed ? "PASS" : "FAIL", wp == 0 ? "SetNodes" : wp == 1 ? "RefreshAdapter" : "Clear",
			status, f->leaves, released, f->callback_count, f->callback_outer_id, count, visible, selected, scroll);
		return !passed;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* named(IUIAutomation* client, IUIAutomationElement* root, const wchar_t* name)
{
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	CHECK(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(root, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	CHECK(element);
	return element;
}

typedef struct client_args_t {
	HWND window;
	HDESK desktop;
	int mode;
} client_args_t;

static int focus_case(HWND window, IUIAutomationElement* element, const char* label,
	int expected_selection, int target, int select)
{
	IUIAutomationSelectionItemPattern* selection = NULL;
	BOOL focused = FALSE, selected = FALSE, offscreen = TRUE;
	const int before = (int)SendMessageW(window, QUERY_SELECTION, 0, 0);
	const int notices = (int)SendMessageW(window, QUERY_SELECT_COUNT, 0, 0);
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_SelectionItemPatternId, (IUnknown**)&selection));
	CHECK(selection);
	if (select) HR(IUIAutomationSelectionItemPattern_Select(selection));
	else HR(IUIAutomationElement_SetFocus(element));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &offscreen));
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(selection, &selected));
	IUIAutomationSelectionItemPattern_Release(selection);
	const int after = (int)SendMessageW(window, QUERY_SELECTION, 0, 0);
	const int delta = (int)SendMessageW(window, QUERY_SELECT_COUNT, 0, 0) - notices;
	const int passed = focused && !offscreen && after == expected_selection &&
		!!selected == (target == expected_selection) && delta == select;
	printf("%s %s: selected=%d->%d expected=%d native-selected=%d focused=%d offscreen=%d notices=%d\n",
		passed ? "PASS" : "FAIL", label, before, after, expected_selection,
		(int)selected, (int)focused, (int)offscreen, delta);
	return !passed;
}

static int focus_selection(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	IUIAutomationElement* sibling = named(client, view, L"Sibling");
	IUIAutomationElement* target = named(client, view, L"Target");
	BOOL offscreen = FALSE;
	int failures = 0;
	OK(SendMessageW(window, SET_SELECTION, PARENT, 0));
	failures += focus_case(window, sibling, "visible focus preserves selection", PARENT, SIBLING, 0);
	OK(SendMessageW(window, SET_SELECTION, PARENT, 0));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(target, &offscreen));
	CHECK(offscreen);
	failures += focus_case(window, target, "collapsed child focus reveals without selecting", PARENT, TARGET, 0);
	const int selection = (int)SendMessageW(window, QUERY_SELECTION, 0, 0);
	failures += focus_case(window, target, "repeated focus is idempotent", selection, TARGET, 0);
	OK(SendMessageW(window, SET_SELECTION, (WPARAM)-1, 0));
	failures += focus_case(window, sibling, "focus preserves empty selection", -1, SIBLING, 0);
	failures += focus_case(window, target, "explicit selection still selects and notifies", TARGET, TARGET, 1);
	IUIAutomationElement_Release(target);
	IUIAutomationElement_Release(sibling);
	printf("TreeView UIA focus: %d/5 passed, %d failed\n", 5 - failures, failures);
	return failures ? 1 : 0;
}

static uint64_t target_id(HWND window)
{
	uint64_t id;
	(void)SendMessageW(window, QUERY_TARGET_ID, 0, (LPARAM)&id);
	return id;
}

static int retirement_case(HWND window, IUIAutomation* client, IUIAutomationElement* view,
	IUIAutomationElement* old, IUIAutomationTogglePattern* toggle, uint64_t old_id,
	const wchar_t* replacement, const char* label)
{
	IUIAutomationElement* fresh = named(client, view, replacement);
	IUIAutomationTogglePattern* fresh_toggle = NULL;
	BOOL same = TRUE;
	BSTR name = NULL;
	HR(IUIAutomation_CompareElements(client, old, fresh, &same));
	HRESULT property = IUIAutomationElement_get_CurrentName(old, &name);
	SysFreeString(name);
	HRESULT action = IUIAutomationTogglePattern_Toggle(toggle);
	int native_checked = (int)SendMessageW(window, CHECKED, TARGET, 0);
	if (native_checked) HR(IUIAutomationTogglePattern_Toggle(toggle));
	int direct = (int)SendMessageW(window, DIRECT_ACTION, 0, (LPARAM)&old_id);
	int direct_checked = (int)SendMessageW(window, CHECKED, TARGET, 0);
	if (direct_checked) OK(SendMessageW(window, DIRECT_ACTION, 0, (LPARAM)&old_id));
	HR(IUIAutomationElement_GetCurrentPattern(fresh, UIA_TogglePatternId, (IUnknown**)&fresh_toggle));
	CHECK(fresh_toggle);
	HR(IUIAutomationTogglePattern_Toggle(fresh_toggle));
	int fresh_checked = (int)SendMessageW(window, CHECKED, TARGET, 0);
	const int passed = !same && target_id(window) != old_id &&
		property == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && action == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE &&
		direct == XUI_ERROR_NOT_FOUND && !native_checked && !direct_checked && fresh_checked;
	printf("%s %s: same=%d name=%08lx toggle=%08lx native-checked=%d direct=%d direct-checked=%d fresh-checked=%d\n",
		passed ? "PASS" : "FAIL", label, (int)same, (unsigned long)property,
		(unsigned long)action, native_checked, direct, direct_checked, fresh_checked);
	IUIAutomationTogglePattern_Release(fresh_toggle);
	IUIAutomationElement_Release(fresh);
	return !passed;
}

static int retirement(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	IUIAutomationElement* target = named(client, view, L"Target");
	IUIAutomationTogglePattern* toggle = NULL;
	uint64_t id = target_id(window);
	HR(IUIAutomationElement_GetCurrentPattern(target, UIA_TogglePatternId, (IUnknown**)&toggle));
	CHECK(toggle && id != 0);
	int invalid = (int)SendMessageW(window, REUSE, 1, 0);
	HRESULT action = IUIAutomationTogglePattern_Toggle(toggle);
	int passed = invalid == XUI_ERROR_INVALID_ARGUMENT && target_id(window) == id && action == S_OK &&
		SendMessageW(window, CHECKED, TARGET, 0) == 1;
	int failures = !passed;
	printf("%s rejected publication keeps current identity: status=%d toggle=%08lx\n",
		passed ? "PASS" : "FAIL", invalid, (unsigned long)action);
	CHECK(SendMessageW(window, REFRESH, 2, 0) && target_id(window) == 0);
	OK(SendMessageW(window, REUSE, 0, 0));
	failures += retirement_case(window, client, view, target, toggle, id, L"Target", "adapter removes and reintroduces ID");
	IUIAutomationTogglePattern_Release(toggle);
	IUIAutomationElement_Release(target);

	target = named(client, view, L"Target");
	id = target_id(window);
	HR(IUIAutomationElement_GetCurrentPattern(target, UIA_TogglePatternId, (IUnknown**)&toggle));
	CHECK(toggle);
	OK(SendMessageW(window, REUSE, 2, 0));
	failures += retirement_case(window, client, view, target, toggle, id, L"Added after clear", "clear then incremental ID reuse");
	IUIAutomationTogglePattern_Release(toggle);
	IUIAutomationElement_Release(target);

	const char* labels[] = {"SetFocus", "Select", "Invoke"};
	for (int i = 0; i < 3; ++i) {
		CHECK(SendMessageW(window, PREPARE_DRAG, 0, 0) == 0);
		target = named(client, view, L"Before reveal");
		BOOL offscreen = FALSE;
		HR(IUIAutomationElement_get_CurrentIsOffscreen(target, &offscreen));
		CHECK(offscreen);
		int notices = (int)SendMessageW(window, QUERY_SELECT_COUNT, 0, 0);
		if (i == 0) {
			action = IUIAutomationElement_SetFocus(target);
		} else if (i == 1) {
			IUIAutomationSelectionItemPattern* selection = NULL;
			HR(IUIAutomationElement_GetCurrentPattern(target, UIA_SelectionItemPatternId, (IUnknown**)&selection));
			CHECK(selection);
			action = IUIAutomationSelectionItemPattern_Select(selection);
			IUIAutomationSelectionItemPattern_Release(selection);
		} else {
			IUIAutomationInvokePattern* invoke = NULL;
			HR(IUIAutomationElement_GetCurrentPattern(target, UIA_InvokePatternId, (IUnknown**)&invoke));
			CHECK(invoke);
			action = IUIAutomationInvokePattern_Invoke(invoke);
			IUIAutomationInvokePattern_Release(invoke);
		}
		int focus = (int)SendMessageW(window, QUERY_DRAG_RESULT, 0, 0);
		int selected = (int)SendMessageW(window, QUERY_SELECTION, 0, 0);
		int delta = (int)SendMessageW(window, QUERY_SELECT_COUNT, 0, 0) - notices;
		passed = action == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && focus == -1 && selected == -1 && delta == 0;
		printf("%s %s during reveal retirement: action=%08lx focus=%d selection=%d notices=%d\n",
			passed ? "PASS" : "FAIL", labels[i], (unsigned long)action, focus, selected, delta);
		failures += !passed;
		IUIAutomationElement_Release(target);
	}
	printf("TreeView UIA retirement: %d/6 passed, %d failed\n", 6 - failures, failures);
	return failures ? 1 : 0;
}

static SIZE_T private_bytes(void)
{
	PROCESS_MEMORY_COUNTERS_EX info = {0};
	CHECK(K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&info, sizeof(info)));
	return info.PrivateUsage;
}

static int refresh_churn(HWND window, IUIAutomation* client, IUIAutomationElement* view, int replace)
{
	IUIAutomationCondition* items = NULL;
	IUIAutomationElement* old = NULL;
	IUIAutomationElement* survivor = NULL;
	SIZE_T warm = 0;
	int failures = 0;
	LARGE_INTEGER frequency, start, end;
	CHECK(QueryPerformanceFrequency(&frequency));
	VARIANT type = {.vt = VT_I4, .lVal = UIA_TreeItemControlTypeId};
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_ControlTypePropertyId, type, &items));
	for (int i = 0; i <= CHURN_ROUNDS; ++i) {
		IUIAutomationElementArray* rows = NULL;
		IUIAutomationElement* fresh = NULL;
		IUIAutomationElement* first = NULL;
		int count = 0;
		BOOL same = FALSE;
		BSTR name = NULL;
		if (i) CHECK(SendMessageW(window, CHURN_REFRESH, replace ? i % 2 : 0, 0) == 0);
		HR(IUIAutomationElement_FindAll(view, TreeScope_Children, items, &rows));
		CHECK(rows);
		HR(IUIAutomationElementArray_get_Length(rows, &count));
		CHECK(count == CHURN_ROWS);
		HR(IUIAutomationElementArray_GetElement(rows, 0, &first));
		HR(IUIAutomationElementArray_GetElement(rows, 1, &fresh));
		CHECK(first && fresh);
		if (!i) {
			old = fresh;
			survivor = first;
		} else {
			HR(IUIAutomation_CompareElements(client, survivor, first, &same));
			failures += !same;
			HR(IUIAutomation_CompareElements(client, old, fresh, &same));
			failures += (!!same == replace);
			HRESULT status = IUIAutomationElement_get_CurrentName(old, &name);
			failures += replace ? status != (HRESULT)UIA_E_ELEMENTNOTAVAILABLE :
				FAILED(status) || !name || wcscmp(name, L"Churn row") != 0;
			SysFreeString(name);
			IUIAutomationElement_Release(first);
			IUIAutomationElement_Release(fresh);
		}
		IUIAutomationElementArray_Release(rows);
		if (i == 8) {
			warm = private_bytes();
			CHECK(QueryPerformanceCounter(&start));
		}
		if (i > 8 && i % 32 == 0) {
			SIZE_T now = private_bytes();
			CHECK(QueryPerformanceCounter(&end));
			printf("Churn %s rounds=%d rows=%d retired-incarnations=%d private-growth=%lld bytes elapsed=%.1f ms\n",
				replace ? "replace" : "stable", i, count, replace ? i * count / 2 : 0,
				(long long)now - (long long)warm, 1000.0 * (double)(end.QuadPart - start.QuadPart) / frequency.QuadPart);
		}
	}
	IUIAutomationElement_Release(old);
	IUIAutomationElement_Release(survivor);
	IUIAutomationCondition_Release(items);
	printf("TreeView refresh churn: %d identity errors\n", failures);
	return failures ? 1 : 0;
}

static DWORD WINAPI client_thread(void* user)
{
	const client_args_t* args = user;
	HWND window = args->window;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *view, *target, *fresh;
	IUIAutomationTogglePattern* toggle = NULL;
	int failures = 0;
	CHECK(SetThreadDesktop(args->desktop));
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host);
	view = named(client, host, L"Round 77 TreeView");
	if (args->mode != IDENTITY) {
		int result;
		if (args->mode == FOCUS) result = focus_selection(window, client, view);
		else if (args->mode == RETIREMENT) result = retirement(window, client, view);
		else if (args->mode == PUBLICATION_REENTRY) {
			int failures = 0;
			for (int i = 0; i < 3; ++i) failures += (int)SendMessageW(window, PUBLISH_DURING_DRAG, i, 0);
			printf("TreeView publication reentry: %d/3 passed\n", 3 - failures);
			result = failures ? 1 : 0;
		} else result = refresh_churn(window, client, view, args->mode == CHURN_REPLACE);
		IUIAutomationElement_Release(view);
		IUIAutomationElement_Release(host);
		IUIAutomation_Release(client);
		CoUninitialize();
		return result;
	}
	target = named(client, view, L"Target");
	HR(IUIAutomationElement_GetCurrentPattern(target, UIA_TogglePatternId, (IUnknown**)&toggle));
	CHECK(toggle);
	RECT before, retained, live;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(target, &before));
	(void)SendMessageW(window, SEED_FOCUS, 0, 0);
	if (!SendMessageW(window, REFRESH, 1, 0)) {
		puts("FAIL reorder: XUI node and parent IDs changed");
		++failures;
	}
	fresh = named(client, view, L"Target");
	BOOL same = FALSE, focused = FALSE;
	BSTR name = NULL;
	HR(IUIAutomation_CompareElements(client, target, fresh, &same));
	HR(IUIAutomationElement_get_CurrentName(target, &name));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(target, &focused));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(target, &retained));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(fresh, &live));
	printf("reorder: same=%d focused=%d top before=%ld retained=%ld live=%ld\n",
		(int)same, (int)focused, before.top, retained.top, live.top);
	if (!same || !name || wcscmp(name, L"Target") != 0 || !focused ||
		live.top <= before.top || !EqualRect(&retained, &live)) {
		puts("FAIL reorder: retained UIA identity, focus or bounds belong to a different row");
		++failures;
	}
	SysFreeString(name);
	IUIAutomationElement_Release(fresh);

	HRESULT action = IUIAutomationTogglePattern_Toggle(toggle);
	int hit_target = (int)SendMessageW(window, CHECKED, TARGET, 0);
	int hit_parent = (int)SendMessageW(window, CHECKED, PARENT, 0);
	printf("reorder: toggle=%08lx target=%d parent=%d\n", (unsigned long)action, hit_target, hit_parent);
	if (action != S_OK || !hit_target || hit_parent) {
		puts("FAIL reorder: retained Toggle did not affect only its target");
		++failures;
	}
	int removed = (int)SendMessageW(window, REFRESH, 2, 0);
	action = IUIAutomationTogglePattern_Toggle(toggle);
	int native_parent = (int)SendMessageW(window, CHECKED, PARENT, 0);
	int native_replacement = (int)SendMessageW(window, CHECKED, REPLACEMENT, 0);
	int direct = (int)SendMessageW(window, DIRECT_ACTION, 0, 0);
	hit_parent = (int)SendMessageW(window, CHECKED, PARENT, 0);
	int hit_replacement = (int)SendMessageW(window, CHECKED, REPLACEMENT, 0);
	printf("remove: toggle=%08lx parent=%d replacement=%d; direct=%d parent=%d replacement=%d\n",
		(unsigned long)action, native_parent, native_replacement, direct, hit_parent, hit_replacement);
	if (!removed || action != (HRESULT)UIA_E_ELEMENTNOTAVAILABLE || direct != XUI_ERROR_NOT_FOUND ||
		native_parent || native_replacement || hit_parent || hit_replacement) {
		puts("FAIL remove: stale actions remained live");
		++failures;
	}
	IUIAutomationTogglePattern_Release(toggle);
	IUIAutomationElement_Release(target);
	IUIAutomationElement_Release(view);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return failures ? 1 : 0;
}

typedef struct owner_args_t {
	HDESK desktop;
	int mode;
} owner_args_t;

static DWORD WINAPI owner_thread(void* user)
{
	const owner_args_t* owner = user;
	HDESK desktop = owner->desktop;
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.TreeView.Round77"};
	fixture_t f = {.mode = owner->mode};
	xui_test_proxy_state_t proxy;
	CHECK(SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"TreeView accessibility probe", WS_OVERLAPPEDWINDOW,
		20, 20, f.mode == RETIREMENT || f.mode == PUBLICATION_REENTRY ? 540 : 260, 210,
		NULL, NULL, wc.hInstance, NULL);
	RECT rect;
	CHECK(window && GetClientRect(window, &rect));
	SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)&f);
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&f.context));
	OK(xuiSetProxy(f.context, &proxy.tProxy));
	OK(xuiSetViewportSize(f.context, rect.right, rect.bottom));
	OK(xuiTreeViewCreate(f.context, &f.tree, NULL));
	if (f.mode == RETIREMENT || f.mode == PUBLICATION_REENTRY) {
		xui_widget root, drop;
		OK(xuiWidgetCreate(f.context, &root));
		OK(xuiSetRootWidget(f.context, root));
		OK(xuiWidgetAddChild(root, f.tree));
		OK(xuiWidgetSetRect(f.tree, (xui_rect_t){10, 10, 260, 150}));
		OK(xuiWidgetCreate(f.context, &drop));
		OK(xuiWidgetAddChild(root, drop));
		OK(xuiWidgetSetRect(drop, (xui_rect_t){320, 10, 100, 100}));
		OK(xuiWidgetSetHitTestVisible(xuiTreeViewGetFrameWidget(f.tree), 0));
		OK(xuiWidgetSetDragEnabled(f.tree, 1));
		OK(xuiWidgetSetDropEnabled(drop, 1));
		OK(xuiWidgetSetEventCallback(f.tree, tree_drag_source, &f));
		OK(xuiWidgetSetEventCallback(drop, tree_drag_target, &f));
		OK(xuiDataObjectCreate(&f.drag));
	} else {
		OK(xuiSetRootWidget(f.context, f.tree));
		OK(xuiWidgetSetRect(f.tree, (xui_rect_t){0, 0, rect.right, rect.bottom}));
	}
	OK(xuiWidgetSetAccessibleName(f.tree, "Round 77 TreeView"));
	OK(xuiTreeViewSetAdapter(f.tree, adapter_count, adapter_node, &f));
	OK(xuiLayout(f.context));
	xui_accessible_node_t root = read_node(f.tree, 0);
	xui_accessible_node_t parent = read_node(f.tree, 1);
	xui_accessible_node_t child = read_node(f.tree, 2);
	CHECK(root.iRole == XUI_ACCESSIBLE_ROLE_TREE && parent.iParentId == root.iId &&
		child.iParentId == (f.mode >= CHURN_STABLE ? root.iId : parent.iId) &&
		child.iId != root.iId && parent.iId != root.iId);
	f.target_id = child.iId;
	f.parent_id = parent.iId;
	OK(xuiInternalNativeAccessibilityBind(f.context, window, (xui_rect_t){0, 0, rect.right, rect.bottom}));
	ShowWindow(window, SW_SHOWNOACTIVATE);
	client_args_t args = {.window = window, .desktop = desktop, .mode = f.mode};
	HANDLE thread = CreateThread(NULL, 0, client_thread, &args, 0, NULL);
	CHECK(thread);
	DWORD started = GetTickCount(), result;
	MSG message;
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		CHECK(GetTickCount() - started < 60000);
		CHECK(MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result));
	CloseHandle(thread);
	OK(xuiDestroyChecked(f.context));
	if (f.drag) xuiDataObjectRelease(f.drag);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return result;
}

int main(int argc, char** argv)
{
	wchar_t desktop_name[72];
	DWORD result;
	const char* const modes[] = {"", "--focus", "--retirement", "--publication-reentry", "--churn-stable", "--churn-replace"};
	CHECK(argc == 1 || argc == 2);
	int mode = IDENTITY;
	if (argc == 2) {
		for (mode = FOCUS; mode < (int)ARRAYSIZE(modes) && strcmp(argv[1], modes[mode]); ++mode) {}
		CHECK(mode < (int)ARRAYSIZE(modes));
	}
	setvbuf(stdout, NULL, _IONBF, 0);
	swprintf(desktop_name, ARRAYSIZE(desktop_name), L"XUI.TreeView.Round77.%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop);
	owner_args_t args = {.desktop = desktop, .mode = mode};
	HANDLE owner = CreateThread(NULL, 0, owner_thread, &args, 0, NULL);
	CHECK(owner && WaitForSingleObject(owner, 65000) == WAIT_OBJECT_0);
	CHECK(GetExitCodeThread(owner, &result));
	CloseHandle(owner);
	CHECK(CloseDesktop(desktop));
	return (int)result;
}
