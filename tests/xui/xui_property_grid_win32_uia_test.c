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

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "line %d: %08lx %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

enum { COMMAND = WM_APP + 1, STATE };
enum { START_EDIT, CANCEL_EDIT, COMMIT_EDIT, TARGET_CLOSE, TARGET_OPEN, ARM_REENTRY, REUSE, FOCUS_CONTROL, FLUSH, ARM_COMMIT };
enum { SELECTED, CALLS, EDITING, REENTRY_READS, TOGGLES, SELECTION_ROW, TARGET_EXPANDED, FOCUS_EVENTS, COMMIT_REENTRIES };
enum { BUTTON_FOCUS, CELL_FOCUS, EDITOR_FOCUS, OTHER_FOCUS, FOCUS_TARGETS };
enum { COLLAPSE_ON_COMMIT = 1, REPLACE_ON_COMMIT };
static xui_context context;
static xui_widget property_grid, view, control;
static int checks, failures, calls, reentry, reentry_reads, xui_focus_events;
static int commit_mode, commit_seen, commit_reentries;
static xui_ime_set_enabled_proc proxy_ime;
static DWORD provider_pid;
static LONG focus_events[FOCUS_TARGETS], expansion_events[3]; /* collapsed, expanded, unexpected */

static void observed_focus(xui_context ctx, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	(void)user;
	if (event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED && widget == xuiGetFocusWidget(ctx)) ++xui_focus_events;
}

static int add(int category, const char* name, const char* value)
{
	const xui_property_desc_t desc = {.sId = name, .sName = name, .sValue = value, .iType = XUI_TABLE_CELL_TYPE_TEXT};
	return xuiPropertyGridAddProperty(property_grid, category, &desc);
}

static void replace_model(const char* category_name)
{
	OK(xuiPropertyGridClear(property_grid));
	REQUIRE(xuiPropertyGridAddCategory(property_grid, "before", "Replacement category", 1) == 0);
	REQUIRE(xuiPropertyGridAddCategory(property_grid, "target", category_name, 1) == 1);
	REQUIRE(add(0, "Replacement one", "new one") == 0 && add(1, "Replacement two", "new two") == 1);
}

static void changed(xui_widget widget, int property, const char* id, const char* value, int type, void* user)
{
	(void)widget; (void)type; (void)user;
	if (!commit_mode) return;
	REQUIRE(property == 1 && !strcmp(id, "Replacement two") && !strcmp(value, "reentrant draft"));
	commit_seen = 1;
}

static int ime_during_commit(xui_proxy proxy, int enabled)
{
	// onChange runs under the commit guard; IME sync can reenter after editing is cleared.
	if (commit_seen && !xuiPropertyGridIsEditing(property_grid)) {
		int mode = commit_mode;
		commit_mode = commit_seen = 0;
		++commit_reentries;
		REQUIRE(!strcmp(xuiPropertyGridGetValue(property_grid, 1), "reentrant draft"));
		if (mode == REPLACE_ON_COMMIT) replace_model("Reentrant replacement");
		else OK(xuiPropertyGridSetCategoryExpanded(property_grid, 1, 0));
	}
	return proxy_ime(proxy, enabled);
}

static void selected(xui_widget widget, int property, const char* id, void* user)
{
	(void)user;
	++calls;
	if (!reentry) return;
	reentry = 0;
	REQUIRE(property == 1 && !strcmp(id, "Target"));
	OK(xuiPropertyGridSetCategoryExpanded(widget, 0, 0));
	for (int i = 0; i < 32; ++i) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		REQUIRE(xuiPropertyGridGetVisibleProperty(widget, 2) == property);
		OK(xuiWidgetGetAccessibleNode(view, 6, &node));
		REQUIRE(!strcmp(node.sName, "committed") && node.iRow == 2 && node.iColumn == 1);
		++reentry_reads;
	}
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == STATE) {
		switch (wp) {
		case SELECTED: return xuiPropertyGridGetSelected(property_grid);
		case CALLS: return calls;
		case EDITING: return xuiPropertyGridIsEditing(property_grid);
		case REENTRY_READS: return reentry_reads;
		case TOGGLES: return xuiPropertyGridGetToggleCount(property_grid);
		case TARGET_EXPANDED: return xuiPropertyGridGetCategoryExpanded(property_grid, 1);
		case FOCUS_EVENTS: return xui_focus_events;
		case COMMIT_REENTRIES: return commit_reentries;
		case SELECTION_ROW: {
			int row;
			OK(xuiTableViewGetSelectedCell(view, &row, NULL));
			return row;
		}
		}
	}
	if (message == COMMAND) {
		switch (wp) {
		case START_EDIT:
			REQUIRE(xuiPropertyGridBeginEdit(property_grid, 1));
			break;
		case CANCEL_EDIT: case COMMIT_EDIT:
			REQUIRE(xuiPropertyGridEndEdit(property_grid, wp == COMMIT_EDIT));
			break;
		case TARGET_CLOSE: case TARGET_OPEN:
			OK(xuiPropertyGridSetCategoryExpanded(property_grid, 1, wp == TARGET_OPEN));
			break;
		case FOCUS_CONTROL: OK(xuiSetFocusWidget(context, control)); break;
		case FLUSH: break;
		case ARM_REENTRY: reentry = 1; break;
		case REUSE: replace_model("Replacement target"); break;
		case ARM_COMMIT:
			REQUIRE(lp == COLLAPSE_ON_COMMIT || lp == REPLACE_ON_COMMIT);
			commit_mode = (int)lp;
			break;
		}
		OK(xuiLayout(context));
		OK(xuiUpdate(context, 0.01f));
		return 0;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* cell(IUIAutomationGridPattern* grid, int row, int column)
{
	IUIAutomationElement* result = NULL;
	HR(IUIAutomationGridPattern_GetItem(grid, row, column, &result));
	REQUIRE(result);
	return result;
}

static UINT read_name(IUIAutomationElement* element, const wchar_t* expected)
{
	BSTR name = NULL;
	HRESULT status = IUIAutomationElement_get_CurrentName(element, &name);
	UINT match = status == S_OK && name && !wcscmp(name, expected);
	SysFreeString(name);
	return match;
}

static int focused(IUIAutomationElement* element)
{
	BOOL result = FALSE;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &result));
	return result;
}

static void* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	return result;
}

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* host, PROPERTYID property, VARIANT value)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	HR(IUIAutomation_CreatePropertyCondition(client, property, value, &condition));
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	REQUIRE(element);
	return element;
}

#define HANDLER(Type, label) \
static ULONG STDMETHODCALLTYPE label##_ref(Type* self) { (void)self; return 1; } \
static HRESULT STDMETHODCALLTYPE label##_query(Type* self, REFIID iid, void** out) \
{ \
	if (!out) return E_POINTER; \
	*out = NULL; \
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_##Type)) return E_NOINTERFACE; \
	*out = self; \
	return S_OK; \
}
HANDLER(IUIAutomationFocusChangedEventHandler, focus)
HANDLER(IUIAutomationPropertyChangedEventHandler, disclosure)

static int from_provider(IUIAutomationElement* sender)
{
	int pid = 0;
	return sender && SUCCEEDED(IUIAutomationElement_get_CachedProcessId(sender, &pid)) && (DWORD)pid == provider_pid;
}

static HRESULT STDMETHODCALLTYPE focus_changed(IUIAutomationFocusChangedEventHandler* self,
	IUIAutomationElement* sender)
{
	(void)self;
	if (from_provider(sender)) {
		CONTROLTYPEID type = 0;
		BSTR name = NULL;
		int target = OTHER_FOCUS;
		if (SUCCEEDED(IUIAutomationElement_get_CachedControlType(sender, &type)) && type == UIA_EditControlTypeId)
			target = EDITOR_FOCUS;
		else if (SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name) {
			if (!wcscmp(name, L"PropertyGrid focus control")) target = BUTTON_FOCUS;
			else if (!wcscmp(name, L"draft source") || !wcscmp(name, L"committed")) target = CELL_FOCUS;
		}
		SysFreeString(name);
		InterlockedIncrement(&focus_events[target]);
	}
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE disclosure_changed(IUIAutomationPropertyChangedEventHandler* self,
	IUIAutomationElement* sender, PROPERTYID id, VARIANT value)
{
	(void)self;
	BSTR name = NULL;
	int event = 2;
	if (id == UIA_ExpandCollapseExpandCollapseStatePropertyId && value.vt == VT_I4 && from_provider(sender) &&
		SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name &&
		(!wcscmp(name, L"Target category") || !wcscmp(name, L"Replacement target"))) {
		if (value.lVal == ExpandCollapseState_Collapsed) event = 0;
		if (value.lVal == ExpandCollapseState_Expanded) event = 1;
	}
	SysFreeString(name);
	InterlockedIncrement(&expansion_events[event]);
	return S_OK;
}

static IUIAutomationFocusChangedEventHandlerVtbl focus_vtbl = {focus_query, focus_ref, focus_ref, focus_changed};
static IUIAutomationPropertyChangedEventHandlerVtbl disclosure_vtbl = {
	disclosure_query, disclosure_ref, disclosure_ref, disclosure_changed
};
static IUIAutomationFocusChangedEventHandler focus_sink = {&focus_vtbl};
static IUIAutomationPropertyChangedEventHandler disclosure_sink = {&disclosure_vtbl};

static LONG count(LONG* counter)
{
	return InterlockedCompareExchange(counter, 0, 0);
}

typedef struct focus_sample {
	LONG events[FOCUS_TARGETS];
	LRESULT xui_events;
} focus_sample;

static focus_sample sample_focus(HWND window)
{
	focus_sample before;
	before.xui_events = SendMessageW(window, STATE, FOCUS_EVENTS, 0);
	for (int i = 0; i < FOCUS_TARGETS; ++i) before.events[i] = count(&focus_events[i]);
	return before;
}

static void trace_focus(HWND window, const char* phase, int target, focus_sample before)
{
	SendMessageW(window, COMMAND, FLUSH, 0);
	ULONGLONG until = GetTickCount64() + 700;
	while (count(&focus_events[target]) == before.events[target] && GetTickCount64() < until) Sleep(10);
	Sleep(70);
	focus_sample after = sample_focus(window);
	printf("focus %-12s XUI current-target=%lld; UIA button/cell/editor/other=%ld/%ld/%ld/%ld\n", phase,
		(long long)(after.xui_events - before.xui_events),
		(long)(after.events[0] - before.events[0]), (long)(after.events[1] - before.events[1]),
		(long)(after.events[2] - before.events[2]), (long)(after.events[3] - before.events[3]));
}

static void check_disclosure(HWND window, IUIAutomationExpandCollapsePattern* expand, BOOL open, BOOL changed)
{
	LRESULT toggles = SendMessageW(window, STATE, TOGGLES, 0);
	LONG previous[] = {count(&expansion_events[0]), count(&expansion_events[1])};
	if (open) HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	else HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
	SendMessageW(window, COMMAND, FLUSH, 0);
	enum ExpandCollapseState state;
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expand, &state));
	CHECK(state == (open ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed));
	CHECK(SendMessageW(window, STATE, TARGET_EXPANDED, 0) == open);
	CHECK(SendMessageW(window, STATE, TOGGLES, 0) == toggles + changed);
	ULONGLONG until = GetTickCount64() + 1500;
	while (changed && count(&expansion_events[open]) == previous[open] && GetTickCount64() < until) Sleep(10);
	Sleep(120);
	LONG collapsed = count(&expansion_events[0]) - previous[0];
	LONG expanded = count(&expansion_events[1]) - previous[1];
	printf("disclosure %s changed=%d: UIA collapsed=%ld expanded=%ld unexpected=%ld\n",
		open ? "expand" : "collapse", changed, (long)collapsed, (long)expanded, (long)count(&expansion_events[2]));
	CHECK(collapsed == (!open && changed) && expanded == (open && changed) && !count(&expansion_events[2]));
}

static void check_commit_reentry(HWND window, IUIAutomation* automation, IUIAutomationElement* host,
	IUIAutomationElement* table, IUIAutomationGridPattern* grid, IUIAutomationCacheRequest* cache)
{
	for (int mode = COLLAPSE_ON_COMMIT; mode <= REPLACE_ON_COMMIT; ++mode) {
		IUIAutomationElement* category = cell(grid, 2, 0);
		REQUIRE(read_name(category, L"Replacement target"));
		IUIAutomationExpandCollapsePattern* expand = pattern(category, UIA_ExpandCollapsePatternId);
		REQUIRE(expand);
		PROPERTYID property = UIA_ExpandCollapseExpandCollapseStatePropertyId;
		HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(automation, table, TreeScope_Subtree,
			cache, &disclosure_sink, &property, 1));
		SendMessageW(window, COMMAND, START_EDIT, 0);
		IUIAutomationElement* editor = find(automation, host, UIA_ControlTypePropertyId,
			(VARIANT){.vt = VT_I4, .lVal = UIA_EditControlTypeId});
		IUIAutomationValuePattern* edit = pattern(editor, UIA_ValuePatternId);
		BSTR draft = SysAllocString(L"reentrant draft");
		REQUIRE(edit && draft && focused(editor));
		HR(IUIAutomationValuePattern_SetValue(edit, draft));
		SysFreeString(draft);
		LRESULT toggles = SendMessageW(window, STATE, TOGGLES, 0);
		LRESULT calls = SendMessageW(window, STATE, COMMIT_REENTRIES, 0);
		LONG events = count(&expansion_events[0]);
		LONG other = count(&expansion_events[1]) + count(&expansion_events[2]);
		SendMessageW(window, COMMAND, ARM_COMMIT, mode);
		HRESULT status = IUIAutomationExpandCollapsePattern_Collapse(expand);
		SendMessageW(window, COMMAND, FLUSH, 0);
		int replace = mode == REPLACE_ON_COMMIT;
		ULONGLONG until = GetTickCount64() + 1500;
		while (!replace && count(&expansion_events[0]) == events && GetTickCount64() < until) Sleep(10);
		Sleep(120);
		LRESULT delta = SendMessageW(window, STATE, TOGGLES, 0) - toggles;
		LONG callbacks = count(&expansion_events[0]) - events;
		LRESULT open = SendMessageW(window, STATE, TARGET_EXPANDED, 0);
		printf("commit reentry (%s): hr=%08lx expanded=%lld toggles=%lld callbacks=%ld\n",
			replace ? "replace slot" : "already collapsed", (unsigned long)status,
			(long long)open, (long long)delta, (long)callbacks);
		CHECK(SendMessageW(window, STATE, COMMIT_REENTRIES, 0) == calls + 1 &&
			!SendMessageW(window, STATE, EDITING, 0));
		CHECK(status == (replace ? (HRESULT)UIA_E_ELEMENTNOTAVAILABLE : S_OK));
		CHECK(open == replace && delta == !replace);
		CHECK(callbacks == !replace && other == count(&expansion_events[1]) + count(&expansion_events[2]));
		IUIAutomationElement* current = cell(grid, 2, 0);
		BOOL same = FALSE;
		HRESULT identity = IUIAutomation_CompareElements(automation, category, current, &same);
		CHECK((replace ? (identity == S_OK && !same) || identity == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE :
			identity == S_OK && same) && read_name(current, replace ? L"Reentrant replacement" : L"Replacement target"));
		IUIAutomationElement_Release(current);
		HR(IUIAutomation_RemovePropertyChangedEventHandler(automation, table, &disclosure_sink));
		IUIAutomationValuePattern_Release(edit);
		IUIAutomationElement_Release(editor);
		IUIAutomationExpandCollapsePattern_Release(expand);
		IUIAutomationElement_Release(category);
		if (!replace) SendMessageW(window, COMMAND, REUSE, 0);
	}
}

static int run_client(HWND window)
{
	IUIAutomation* automation = NULL;
	IUIAutomationElement* host = NULL;
	IUIAutomationCacheRequest* cache = NULL;
	REQUIRE(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
	printf("cross-process UIA: provider=%lu client=%lu\n", (unsigned long)provider_pid, (unsigned long)GetCurrentProcessId());
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&automation));
	HR(IUIAutomation_ElementFromHandle(automation, window, &host));
	HR(IUIAutomation_CreateCacheRequest(automation, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ControlTypePropertyId));
	HR(IUIAutomation_AddFocusChangedEventHandler(automation, cache, &focus_sink));
	VARIANT button_name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"PropertyGrid focus control")};
	IUIAutomationElement* button = find(automation, host, UIA_NamePropertyId, button_name);
	VariantClear(&button_name);
	VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"PropertyGrid audit table")};
	IUIAutomationElement* table = find(automation, host, UIA_NamePropertyId, name);
	VariantClear(&name);
	IUIAutomationGridPattern* grid = pattern(table, UIA_GridPatternId);
	REQUIRE(grid);
	IUIAutomationElement* category = cell(grid, 2, 0);
	IUIAutomationElement* label = cell(grid, 3, 0);
	IUIAutomationElement* value = cell(grid, 3, 1);
	IUIAutomationGridItemPattern* item = pattern(value, UIA_GridItemPatternId);
	IUIAutomationSelectionItemPattern* select = pattern(value, UIA_SelectionItemPatternId);
	IUIAutomationInvokePattern* invoke = pattern(value, UIA_InvokePatternId);
	IUIAutomationScrollItemPattern* scroll = pattern(value, UIA_ScrollItemPatternId);
	IUIAutomationInvokePattern* category_invoke = pattern(category, UIA_InvokePatternId);
	REQUIRE(item && select && invoke && scroll && category_invoke &&
		read_name(label, L"Target") && read_name(value, L"draft source"));
	IUIAutomationExpandCollapsePattern* expand = pattern(category, UIA_ExpandCollapsePatternId);
	printf("category ExpandCollapse available: %d\n", expand != NULL);
	CHECK(expand != NULL);
	IUIAutomationElement* covered = cell(grid, 2, 1);
	BOOL same = FALSE;
	HR(IUIAutomation_CompareElements(automation, category, covered, &same));
	CHECK(same && !pattern(label, UIA_ExpandCollapsePatternId) && !pattern(value, UIA_ExpandCollapsePatternId));
	IUIAutomationElement_Release(covered);
	PROPERTYID disclosure_property = UIA_ExpandCollapseExpandCollapseStatePropertyId;
	if (expand) HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(automation, category, TreeScope_Element,
		cache, &disclosure_sink, &disclosure_property, 1));
	IUIAutomationSelectionItemPattern* label_select = pattern(label, UIA_SelectionItemPatternId);
	REQUIRE(label_select && !pattern(label, UIA_InvokePatternId));
	CHECK(IUIAutomationSelectionItemPattern_Select(label_select) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	IUIAutomationSelectionItemPattern_Release(label_select);
	focus_sample before = sample_focus(window);
	SendMessageW(window, COMMAND, FOCUS_CONTROL, 0);
	CHECK(focused(button));
	trace_focus(window, "control", BUTTON_FOCUS, before);
	before = sample_focus(window);
	HR(IUIAutomationElement_SetFocus(value));
	CHECK(focused(value));
	trace_focus(window, "cell", CELL_FOCUS, before);
	for (int commit = 0; commit <= 1; ++commit) {
		before = sample_focus(window);
		SendMessageW(window, COMMAND, START_EDIT, 0);
		IUIAutomationElement* editor = find(automation, host, UIA_ControlTypePropertyId,
			(VARIANT){.vt = VT_I4, .lVal = UIA_EditControlTypeId});
		IUIAutomationValuePattern* edit_value = pattern(editor, UIA_ValuePatternId);
		REQUIRE(edit_value);
		CHECK(focused(editor) && !focused(value) && SendMessageW(window, STATE, EDITING, 0));
		trace_focus(window, commit ? "begin commit" : "begin cancel", EDITOR_FOCUS, before);
		const wchar_t* draft = commit ? L"committed" : L"discard";
		BSTR input = SysAllocString(draft);
		REQUIRE(input);
		HR(IUIAutomationValuePattern_SetValue(edit_value, input));
		SysFreeString(input);
		BSTR current = NULL;
		HR(IUIAutomationValuePattern_get_CurrentValue(edit_value, &current));
		CHECK(current && !wcscmp(current, draft));
		SysFreeString(current);
		before = sample_focus(window);
		SendMessageW(window, COMMAND, commit ? COMMIT_EDIT : CANCEL_EDIT, 0);
		CHECK(focused(value) && !SendMessageW(window, STATE, EDITING, 0) &&
			read_name(value, commit ? L"committed" : L"draft source"));
		trace_focus(window, commit ? "commit" : "cancel", CELL_FOCUS, before);
		IUIAutomationValuePattern_Release(edit_value);
		IUIAutomationElement_Release(editor);
	}
	printf("editor: SetFocus -> editor Value -> cancel/commit -> value focus\n");
	SendMessageW(window, COMMAND, ARM_REENTRY, 0);
	HR(IUIAutomationSelectionItemPattern_Select(select));
	REQUIRE(SendMessageW(window, STATE, REENTRY_READS, 0) == 32);
	LRESULT calls_before_warm = SendMessageW(window, STATE, CALLS, 0);
	int row, warm = 1;
	ULONGLONG start = GetTickCount64();
	for (int i = 0; i < 128; ++i) {
		HR(IUIAutomationGridItemPattern_get_CurrentRow(item, &row));
		UINT named = read_name(value, L"committed");
		warm &= row == 2 && named;
	}
	printf("retained target after reentrant collapse: row=%d, 128 warm read pairs=%llu ms\n",
		row, (unsigned long long)(GetTickCount64() - start));
	CHECK(warm && read_name(label, L"Target") && read_name(category, L"Target category"));
	CHECK(SendMessageW(window, STATE, CALLS, 0) == calls_before_warm);
	IUIAutomationElement* moved = cell(grid, 2, 1);
	HR(IUIAutomation_CompareElements(automation, value, moved, &same));
	CHECK(same && focused(moved));
	IUIAutomationElement_Release(moved);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	LRESULT selected_property = SendMessageW(window, STATE, SELECTED, 0);
	printf("retained Invoke after row move: selected property=%lld (target=1)\n", (long long)selected_property);
	CHECK(selected_property == 1);
	IUIAutomationElement* moved_category = cell(grid, 1, 0);
	HR(IUIAutomation_CompareElements(automation, category, moved_category, &same));
	CHECK(same);
	IUIAutomationElement_Release(moved_category);
	if (expand) {
		check_disclosure(window, expand, TRUE, FALSE);
		check_disclosure(window, expand, FALSE, TRUE);
		check_disclosure(window, expand, FALSE, FALSE);
	} else SendMessageW(window, COMMAND, TARGET_CLOSE, 0);
	LRESULT calls_at_close = SendMessageW(window, STATE, CALLS, 0);
	LRESULT toggles_at_close = SendMessageW(window, STATE, TOGGLES, 0);
	HRESULT h = IUIAutomationInvokePattern_Invoke(invoke);
	printf("retained Invoke under collapsed category: %08lx\n", (unsigned long)h);
	CHECK(h == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationSelectionItemPattern_Select(select) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationElement_SetFocus(value) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationScrollItemPattern_ScrollIntoView(scroll) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(SendMessageW(window, STATE, CALLS, 0) == calls_at_close &&
		SendMessageW(window, STATE, TOGGLES, 0) == toggles_at_close);
	h = IUIAutomationInvokePattern_Invoke(category_invoke);
	LRESULT category_row = SendMessageW(window, STATE, SELECTION_ROW, 0);
	printf("retained collapsed category Invoke: %08lx, row=%lld (target=1), toggled=%d\n",
		(unsigned long)h, (long long)category_row, SendMessageW(window, STATE, TOGGLES, 0) != toggles_at_close);
	CHECK(h == S_OK && category_row == 1 && SendMessageW(window, STATE, TOGGLES, 0) == toggles_at_close);
	if (expand) {
		check_disclosure(window, expand, TRUE, TRUE);
		HR(IUIAutomation_RemovePropertyChangedEventHandler(automation, category, &disclosure_sink));
	} else SendMessageW(window, COMMAND, TARGET_OPEN, 0);
	CHECK(read_name(value, L"committed"));
	SendMessageW(window, COMMAND, REUSE, 0);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(!read_name(category, L"Replacement target"));
	if (expand) {
		LRESULT toggles = SendMessageW(window, STATE, TOGGLES, 0);
		CHECK(IUIAutomationExpandCollapsePattern_Collapse(expand) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		CHECK(SendMessageW(window, STATE, TOGGLES, 0) == toggles && SendMessageW(window, STATE, TARGET_EXPANDED, 0));
		IUIAutomationExpandCollapsePattern_Release(expand);
		check_commit_reentry(window, automation, host, table, grid, cache);
	}
	HR(IUIAutomation_RemoveFocusChangedEventHandler(automation, &focus_sink));
	IUIAutomationCacheRequest_Release(cache);
	IUIAutomationElement_Release(button);
	IUIAutomationInvokePattern_Release(category_invoke);
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationSelectionItemPattern_Release(select);
	IUIAutomationGridItemPattern_Release(item);
	IUIAutomationElement_Release(value);
	IUIAutomationElement_Release(label);
	IUIAutomationElement_Release(category);
	IUIAutomationGridPattern_Release(grid);
	IUIAutomationElement_Release(table);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(automation);
	CoUninitialize();
	printf("PropertyGrid Win32 UIA: %d checks, %d regressions\n", checks, failures);
	return failures ? 2 : 0;
}

int main(int argc, char** argv)
{
	const WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.PropertyGrid.UIA.Audit"};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	const xui_property_grid_desc_t desc = {.iSize = sizeof(desc), .iEditMode = XUI_TABLE_GRID_EDIT_DISPLAY};
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc == 3 && !strcmp(argv[1], "--client"))
		return run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
	REQUIRE(argc == 1);
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	int x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
	int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
	HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"PropertyGrid UIA audit",
		WS_POPUP, x, y, 420, 320, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	xuiTestProxyInit(&proxy);
	proxy_ime = proxy.tProxy.imeSetEnabled;
	proxy.tProxy.imeSetEnabled = ime_during_commit;
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, 420, 320));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiPropertyGridCreate(context, &property_grid, &desc));
	OK(xuiWidgetAddChild(root, property_grid));
	OK(xuiWidgetSetRect(property_grid, (xui_rect_t){12, 12, 380, 260}));
	const xui_button_desc_t button_desc = {.iSize = sizeof(button_desc), .sText = "PropertyGrid focus control"};
	OK(xuiButtonCreate(context, &control, &button_desc));
	OK(xuiWidgetAddChild(root, control));
	OK(xuiWidgetSetRect(control, (xui_rect_t){12, 280, 250, 25}));
	view = xuiPropertyGridGetTableView(property_grid);
	REQUIRE(view);
	OK(xuiWidgetSetAccessibleName(view, "PropertyGrid audit table"));
	REQUIRE(xuiPropertyGridAddCategory(property_grid, "before", "Before category", 1) == 0);
	REQUIRE(xuiPropertyGridAddCategory(property_grid, "target", "Target category", 1) == 1);
	REQUIRE(xuiPropertyGridAddCategory(property_grid, "after", "After category", 1) == 2);
	REQUIRE(add(0, "Before", "before source") == 0 && add(1, "Target", "draft source") == 1 &&
		add(1, "Other", "other source") == 2 && add(2, "After", "after source") == 3);
	OK(xuiPropertyGridSetSelect(property_grid, selected, NULL));
	OK(xuiPropertyGridSetChange(property_grid, changed, NULL));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 420, 320}));
	OK(xuiSetAccessibilityEventCallback(context, observed_focus, NULL));
	ShowWindow(window, SW_SHOWNOACTIVATE);
	REQUIRE(GetForegroundWindow() != window);
	wchar_t exe[MAX_PATH], command[MAX_PATH + 80];
	DWORD length = GetModuleFileNameW(NULL, exe, COUNT(exe));
	REQUIRE(length > 0 && length < COUNT(exe));
	REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu", exe, (unsigned long long)(UINT_PTR)window) > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup)};
	PROCESS_INFORMATION child;
	REQUIRE(CreateProcessW(exe, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	ULONGLONG start = GetTickCount64();
	DWORD wait;
	while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
		MSG message;
		REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
		if (GetTickCount64() - start >= 30000) {
			TerminateProcess(child.hProcess, 1);
			REQUIRE(0 && "remote UIA client timed out");
		}
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	DWORD result;
	REQUIRE(GetExitCodeProcess(child.hProcess, &result));
	CloseHandle(child.hProcess);
	REQUIRE(GetForegroundWindow() != window);
	xuiDestroy(context);
	DestroyWindow(window);
	CoUninitialize();
	return (int)result;
}
