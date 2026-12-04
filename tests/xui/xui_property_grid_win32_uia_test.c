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
static int values_mode;
enum { P_BEFORE, P_TEXT, P_INT, P_FLOAT, P_BOOL, P_ENUM, P_ENUM_ID, P_LOCKED, P_FILE, P_ENUM_EMPTY, P_COUNT };
enum { V_QUERY, V_DISABLE, V_READONLY, V_HIDE_CATEGORY, V_MOVE, V_ARM, V_DRAFT, V_CANCEL, V_UPDATE, V_PROGRAM,
	V_ENUM_CONFIG, V_FOCUSABLE, V_FOCUS_CONTROL };
enum { REJECT = 1, REENTER, PROTECT, REPLACE };
enum { V_VALIDATES, V_CHANGES, V_SELECTED, V_EDITING, V_REENTRY, V_READBACK, V_CONTROL_FOCUSED };
static int validates, changes, validate_mode, reentry_result;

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

static int add_value(int category, const char* id, const char* value, int type, int flags)
{
	const xui_property_desc_t desc = {.sId = id, .sName = id, .sValue = value, .iType = type, .iFlags = flags};
	return xuiPropertyGridAddProperty(property_grid, category, &desc);
}

static int validate_value(xui_widget widget, int property, const char* id, const char* value, int type, void* user)
{
	(void)value; (void)user;
	++validates;
	REQUIRE(id && property > P_BEFORE);
	if (validate_mode) {
		int mode = validate_mode;
		validate_mode = 0;
		REQUIRE(property == P_TEXT && type == XUI_TABLE_CELL_TYPE_TEXT && !strcmp(id, "Text"));
		if (mode == REJECT) return 0;
		if (mode == PROTECT) OK(xuiPropertyGridSetPropertyFlags(widget, P_TEXT, XUI_PROPERTY_FLAG_READONLY));
		if (mode == REENTER) {
			xui_accessible_node_t node = {.iSize = sizeof(node)};
			int found = 0;
			for (int i = 0; i < xuiWidgetGetAccessibleNodeCount(view); ++i) {
				if (xuiWidgetGetAccessibleNode(view, i, &node) == XUI_OK && node.iRow >= 0 &&
					node.iColumn == 1 && node.sValue && !strcmp(node.sValue, "0")) {
					found = 1;
					break;
				}
			}
			REQUIRE(found);
			reentry_result = xuiWidgetSetAccessibleTextValue(view, node.iId, "5");
		}
		if (mode == REPLACE) {
			OK(xuiPropertyGridClear(widget));
			REQUIRE(xuiPropertyGridAddCategory(widget, "after", "Replacement", 1) == 0);
			REQUIRE(add(0, "Before", "unused") == P_BEFORE);
			REQUIRE(add(0, "Text", "replacement") == P_TEXT);
		}
	}
	return 1;
}

static void value_changed(xui_widget widget, int property, const char* id, const char* value, int type, void* user)
{
	(void)type; (void)user;
	REQUIRE(!strcmp(xuiPropertyGridGetValue(widget, property), value));
	REQUIRE(id && !xuiPropertyGridIsEditing(widget));
	++changes;
}

static void configure_enums(BOOL writable)
{
	const char* names[] = {"Red", "Green", "Blocked"};
	int enabled[] = {writable, writable, 0};
	xui_combobox_item_t ids[] = {{.sText = "Low", .iValue = 10, .bEnabled = writable},
		{.sText = "High", .iValue = 42, .bEnabled = writable}, {.sText = "Hidden", .iValue = 19, .bEnabled = 0}};
	xui_table_grid_editor_config_t config = {.iEnumSelected = -1,
		.iEnumItemCount = COUNT(names), .arrEnumItems = names, .arrEnumEnabled = enabled};
	OK(xuiPropertyGridSetEditorConfig(property_grid, P_ENUM, &config));
	config = (xui_table_grid_editor_config_t){.bEnumUseValue = 1,
		.iEnumItemCount = COUNT(ids), .arrEnumItemData = ids};
	OK(xuiPropertyGridSetEditorConfig(property_grid, P_ENUM_ID, &config));
}

static void value_fixture(void)
{
	xui_table_grid_editor_config_t config = {.fMin = -8, .fMax = 8, .iPrecision = 2};
	REQUIRE(xuiPropertyGridAddCategory(property_grid, "before", "Before category", 1) == 0);
	REQUIRE(xuiPropertyGridAddCategory(property_grid, "target", "Value category", 1) == 1);
	REQUIRE(add(0, "Before", "unused") == P_BEFORE);
	REQUIRE(add(1, "Text", "") == P_TEXT);
	REQUIRE(add_value(1, "Integer", "4", XUI_TABLE_CELL_TYPE_INT, 0) == P_INT);
	REQUIRE(add_value(1, "Float", "1.00", XUI_TABLE_CELL_TYPE_FLOAT, 0) == P_FLOAT);
	REQUIRE(add_value(1, "Bool", "enabled", XUI_TABLE_CELL_TYPE_BOOL, 0) == P_BOOL);
	REQUIRE(add_value(1, "EnumLabel", "Red", XUI_TABLE_CELL_TYPE_ENUM, 0) == P_ENUM);
	REQUIRE(add_value(1, "EnumId", "10", XUI_TABLE_CELL_TYPE_ENUM, 0) == P_ENUM_ID);
	REQUIRE(add_value(1, "Locked", "caption", XUI_TABLE_CELL_TYPE_TEXT, XUI_PROPERTY_FLAG_READONLY) == P_LOCKED);
	REQUIRE(add_value(1, "File", "example.txt", XUI_TABLE_CELL_TYPE_FILE, 0) == P_FILE);
	REQUIRE(add_value(1, "EnumEmpty", "legacy", XUI_TABLE_CELL_TYPE_ENUM, 0) == P_ENUM_EMPTY);
	OK(xuiPropertyGridSetEditorConfig(property_grid, P_INT, &config));
	OK(xuiPropertyGridSetEditorConfig(property_grid, P_FLOAT, &config));
	configure_enums(TRUE);
	OK(xuiPropertyGridSetValidate(property_grid, validate_value, NULL));
	OK(xuiPropertyGridSetChange(property_grid, value_changed, NULL));
}

static LRESULT value_command(WPARAM wp, LPARAM lp)
{
	switch (wp) {
	case V_QUERY:
		switch (lp) {
		case V_VALIDATES: return validates;
		case V_CHANGES: return changes;
		case V_SELECTED: return xuiPropertyGridGetSelected(property_grid);
		case V_EDITING: return xuiPropertyGridIsEditing(property_grid);
		case V_REENTRY: return reentry_result;
		case V_READBACK: return !strcmp(xuiPropertyGridGetValue(property_grid, P_TEXT), "replacement");
		case V_CONTROL_FOCUSED: return xuiGetFocusWidget(context) == control;
		}
		break;
	case V_DISABLE: OK(xuiWidgetSetEnabled(property_grid, !lp)); break;
	case V_READONLY: OK(xuiPropertyGridSetPropertyFlags(property_grid, (int)(lp >> 1),
		lp & 1 ? XUI_PROPERTY_FLAG_READONLY : 0)); break;
	case V_HIDE_CATEGORY: OK(xuiPropertyGridSetCategoryExpanded(property_grid, 1, !lp)); break;
	case V_MOVE: OK(xuiPropertyGridSetCategoryExpanded(property_grid, 0, 0)); break;
	case V_ARM: validate_mode = (int)lp; break;
	case V_DRAFT: REQUIRE(xuiPropertyGridBeginEdit(property_grid, P_TEXT)); break;
	case V_CANCEL: REQUIRE(xuiPropertyGridEndEdit(property_grid, 0)); break;
	case V_UPDATE: break;
	case V_PROGRAM: OK(xuiPropertyGridSetValue(property_grid, P_BOOL, lp ? "true" : "yes")); break;
	case V_ENUM_CONFIG: configure_enums(lp != 0); break;
	case V_FOCUSABLE: OK(xuiWidgetSetFocusable(view, lp != 0)); break;
	case V_FOCUS_CONTROL: OK(xuiSetFocusWidget(context, control)); break;
	default: REQUIRE(0); break;
	}
	OK(xuiLayout(context));
	OK(xuiUpdate(context, 0.01f));
	return 0;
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
	if (values_mode && message == COMMAND) return value_command(wp, lp);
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

HANDLER(IUIAutomationPropertyChangedEventHandler, edit_event)
HANDLER(IUIAutomationEventHandler, text_event)

enum { EV_VALUE, EV_TOGGLE, EV_TEXT, EV_OTHER, EV_COUNT };
static LONG edit_events[EV_COUNT];
static LONG expected_value, expected_toggle;
static const wchar_t* const event_values[] = {L"", L"Edit \x03a9 \xd83d\xde00", L"0", L"2.25", L"Green", L"42", L"guarded", L"moved"};

static HRESULT STDMETHODCALLTYPE edit_event_changed(IUIAutomationPropertyChangedEventHandler* self,
	IUIAutomationElement* sender, PROPERTYID id, VARIANT value)
{
	(void)self;
	CONTROLTYPEID type = 0;
	if (!from_provider(sender)) return S_OK;
	(void)IUIAutomationElement_get_CachedControlType(sender, &type);
	int event = EV_OTHER;
	if (type == UIA_DataItemControlTypeId) {
		if (id == UIA_ValueValuePropertyId && value.vt == VT_BSTR && value.bstrVal &&
			!wcscmp(value.bstrVal, event_values[count(&expected_value)])) event = EV_VALUE;
		if (id == UIA_ToggleToggleStatePropertyId && value.vt == VT_I4 &&
			value.lVal == count(&expected_toggle)) event = EV_TOGGLE;
	}
	InterlockedIncrement(&edit_events[event]);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE text_event_changed(IUIAutomationEventHandler* self, IUIAutomationElement* sender, EVENTID id)
{
	(void)self; (void)id;
	if (from_provider(sender)) InterlockedIncrement(&edit_events[EV_TEXT]);
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl edit_event_vtbl = {
	edit_event_query, edit_event_ref, edit_event_ref, edit_event_changed
};
static IUIAutomationEventHandlerVtbl text_event_vtbl = {
	text_event_query, text_event_ref, text_event_ref, text_event_changed
};
static IUIAutomationPropertyChangedEventHandler edit_event_sink = {&edit_event_vtbl};
static IUIAutomationEventHandler text_event_sink = {&text_event_vtbl};

static LRESULT value_state(HWND window, int state)
{
	return SendMessageW(window, COMMAND, V_QUERY, state);
}

static BOOL current_value(IUIAutomationValuePattern* value, const wchar_t* expected, BOOL readonly)
{
	BOOL actual_readonly = !readonly;
	BSTR actual = NULL;
	BOOL match = IUIAutomationValuePattern_get_CurrentValue(value, &actual) == S_OK &&
		actual && !wcscmp(actual, expected) &&
		IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &actual_readonly) == S_OK &&
		actual_readonly == readonly;
	SysFreeString(actual);
	return match;
}

static HRESULT set_client_value(IUIAutomationValuePattern* value, const wchar_t* text)
{
	BSTR input = SysAllocString(text);
	REQUIRE(input);
	HRESULT status = IUIAutomationValuePattern_SetValue(value, input);
	SysFreeString(input);
	return status;
}

static enum ToggleState current_toggle(IUIAutomationTogglePattern* toggle)
{
	enum ToggleState state;
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle, &state));
	return state;
}

static void check_edit_events(HWND window, int values, int toggles)
{
	SendMessageW(window, COMMAND, V_UPDATE, 0);
	ULONGLONG until = GetTickCount64() + 950;
	while ((count(&edit_events[EV_VALUE]) < values || count(&edit_events[EV_TOGGLE]) < toggles) &&
		GetTickCount64() < until) Sleep(10);
	Sleep(80);
	CHECK(count(&edit_events[EV_VALUE]) == values && count(&edit_events[EV_TOGGLE]) == toggles &&
		count(&edit_events[EV_TEXT]) == 0 && count(&edit_events[EV_OTHER]) == 0);
}

static void check_root_eligibility(HWND window, IUIAutomationElement* table, IUIAutomationElement* value_cell)
{
	BOOL table_focusable, cell_focusable, enabled;
	for (int phase = 0; phase < 4; ++phase) {
		if (phase == 1) SendMessageW(window, COMMAND, V_FOCUSABLE, 0);
		if (phase == 2) {
			SendMessageW(window, COMMAND, V_FOCUSABLE, 1);
			SendMessageW(window, COMMAND, V_DISABLE, 1);
		}
		if (phase == 3) SendMessageW(window, COMMAND, V_DISABLE, 0);
		BOOL expected = phase == 0 || phase == 3;
		HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(table, &table_focusable));
		HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(value_cell, &cell_focusable));
		HR(IUIAutomationElement_get_CurrentIsEnabled(table, &enabled));
		CHECK(table_focusable == expected && cell_focusable == expected && enabled == (phase != 2));
		if (phase == 1) {
			HRESULT result = IUIAutomationElement_SetFocus(table);
			printf("nonfocusable PropertyGrid root SetFocus: %08lx\n", (unsigned long)result);
			CHECK(FAILED(result) && value_state(window, V_CONTROL_FOCUSED));
		}
	}
}

static int run_eligibility_client(HWND window)
{
	IUIAutomation* automation = NULL;
	IUIAutomationElement* host = NULL;
	VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"PropertyGrid audit table")};
	REQUIRE(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
	printf("cross-process UIA eligibility audit: provider=%lu client=%lu\n",
		(unsigned long)provider_pid, (unsigned long)GetCurrentProcessId());
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&automation));
	HR(IUIAutomation_ElementFromHandle(automation, window, &host));
	IUIAutomationElement* table = find(automation, host, UIA_NamePropertyId, name);
	VariantClear(&name);
	IUIAutomationGridPattern* grid = pattern(table, UIA_GridPatternId);
	REQUIRE(grid);
	IUIAutomationElement* labels = cell(grid, P_ENUM + 2, 1);
	IUIAutomationElement* ids = cell(grid, P_ENUM_ID + 2, 1);
	IUIAutomationGridItemPattern* item = pattern(labels, UIA_GridItemPatternId);
	IUIAutomationValuePattern* label_value = pattern(labels, UIA_ValuePatternId);
	IUIAutomationValuePattern* id_value = pattern(ids, UIA_ValuePatternId);
	REQUIRE(item && label_value && id_value);
	IUIAutomationElement* container = NULL;
	BOOL same;
	HR(IUIAutomationGridItemPattern_get_CurrentContainingGrid(item, &container));
	REQUIRE(container);
	HR(IUIAutomation_CompareElements(automation, table, container, &same));
	CHECK(same);
	IUIAutomationElement_Release(container);
	SendMessageW(window, COMMAND, V_FOCUS_CONTROL, 0);
	check_root_eligibility(window, table, labels);
	printf("PropertyGrid Win32 UIA root: %d checks, %d regressions\n", checks, failures);

	CHECK(current_value(label_value, L"Red", FALSE));
	CHECK(current_value(id_value, L"10", FALSE));
	LRESULT selected_property = value_state(window, V_SELECTED);
	SendMessageW(window, COMMAND, V_ENUM_CONFIG, 0);
	CHECK(current_value(label_value, L"Red", TRUE));
	CHECK(current_value(id_value, L"10", TRUE));
	HRESULT label_write = set_client_value(label_value, L"Green");
	HRESULT id_write = set_client_value(id_value, L"42");
	printf("retained Value.SetValue with all options disabled: label=%08lx id=%08lx\n",
		(unsigned long)label_write, (unsigned long)id_write);
	CHECK(label_write == (HRESULT)UIA_E_INVALIDOPERATION);
	CHECK(id_write == (HRESULT)UIA_E_INVALIDOPERATION);
	CHECK(!value_state(window, V_VALIDATES) && !value_state(window, V_CHANGES));
	CHECK(value_state(window, V_SELECTED) == selected_property && !value_state(window, V_EDITING) &&
		value_state(window, V_CONTROL_FOCUSED));
	SendMessageW(window, COMMAND, V_ENUM_CONFIG, 1);
	IUIAutomationElement* current = cell(grid, P_ENUM + 2, 1);
	HR(IUIAutomation_CompareElements(automation, labels, current, &same));
	CHECK(same);
	IUIAutomationElement_Release(current);
	current = cell(grid, P_ENUM_ID + 2, 1);
	HR(IUIAutomation_CompareElements(automation, ids, current, &same));
	CHECK(same);
	IUIAutomationElement_Release(current);
	CHECK(current_value(label_value, L"Red", FALSE));
	CHECK(current_value(id_value, L"10", FALSE));
	HR(set_client_value(label_value, L"Green"));
	HR(set_client_value(id_value, L"42"));
	CHECK(current_value(label_value, L"Green", FALSE));
	CHECK(current_value(id_value, L"42", FALSE));
	CHECK(value_state(window, V_VALIDATES) == 2 && value_state(window, V_CHANGES) == 2);
	CHECK(value_state(window, V_SELECTED) == selected_property && !value_state(window, V_EDITING) &&
		value_state(window, V_CONTROL_FOCUSED));

	IUIAutomationValuePattern_Release(id_value);
	IUIAutomationValuePattern_Release(label_value);
	IUIAutomationGridItemPattern_Release(item);
	IUIAutomationElement_Release(ids);
	IUIAutomationElement_Release(labels);
	IUIAutomationGridPattern_Release(grid);
	IUIAutomationElement_Release(table);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(automation);
	CoUninitialize();
	printf("PropertyGrid Win32 UIA eligibility: %d checks, %d regressions\n", checks, failures);
	return failures ? 2 : 0;
}

static int run_value_client(HWND window)
{
	IUIAutomation* automation = NULL;
	IUIAutomationElement* host = NULL;
	IUIAutomationCacheRequest* cache = NULL;
	REQUIRE(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
	printf("cross-process UIA value audit: provider=%lu client=%lu\n", (unsigned long)provider_pid, (unsigned long)GetCurrentProcessId());
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&automation));
	HR(IUIAutomation_ElementFromHandle(automation, window, &host));
	VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"PropertyGrid audit table")};
	IUIAutomationElement* table = find(automation, host, UIA_NamePropertyId, name);
	VariantClear(&name);
	IUIAutomationGridPattern* grid = pattern(table, UIA_GridPatternId);
	REQUIRE(grid);
	IUIAutomationElement* el[P_COUNT] = {0};
	IUIAutomationValuePattern* value[P_COUNT] = {0};
	for (int i = P_TEXT; i < P_COUNT; ++i) {
		el[i] = cell(grid, i + 2, 1);
		value[i] = pattern(el[i], UIA_ValuePatternId);
	}
	IUIAutomationElement* label = cell(grid, P_TEXT + 2, 0);
	IUIAutomationElement* category = cell(grid, 2, 0);
	IUIAutomationTogglePattern* toggle = pattern(el[P_BOOL], UIA_TogglePatternId);
	IUIAutomationInvokePattern* invoke = pattern(el[P_TEXT], UIA_InvokePatternId);
	IUIAutomationGridItemPattern* item = pattern(el[P_TEXT], UIA_GridItemPatternId);
	REQUIRE(invoke && item);
	CHECK(!value[P_BOOL] && !value[P_FILE] && !pattern(label, UIA_ValuePatternId) &&
		!pattern(category, UIA_ValuePatternId) && !pattern(table, UIA_ValuePatternId));
	CHECK(value[P_TEXT] && value[P_INT] && value[P_FLOAT] && value[P_LOCKED]);
	CHECK(value[P_ENUM] && value[P_ENUM_ID] && value[P_ENUM_EMPTY]);
	CHECK(toggle != NULL);
	printf("patterns: text/int/float/enum-label/enum-id/readonly/bool-toggle=%d/%d/%d/%d/%d/%d/%d\n",
		!!value[P_TEXT], !!value[P_INT], !!value[P_FLOAT], !!value[P_ENUM], !!value[P_ENUM_ID], !!value[P_LOCKED], !!toggle);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	CHECK(value_state(window, V_SELECTED) == P_TEXT && !value_state(window, V_EDITING) && !value_state(window, V_CHANGES));
	if (!toggle || !value[P_TEXT] || !value[P_INT] || !value[P_FLOAT] || !value[P_ENUM] ||
		!value[P_ENUM_ID] || !value[P_ENUM_EMPTY] || !value[P_LOCKED]) goto cleanup;
	CHECK(current_value(value[P_TEXT], L"", FALSE) && current_value(value[P_LOCKED], L"caption", TRUE) &&
		current_value(value[P_ENUM_EMPTY], L"legacy", TRUE));
	CHECK(current_value(value[P_ENUM_ID], L"10", FALSE) && current_toggle(toggle) == ToggleState_On);
	HR(IUIAutomation_CreateCacheRequest(automation, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ControlTypePropertyId));
	PROPERTYID ids[] = {UIA_ValueValuePropertyId, UIA_ToggleToggleStatePropertyId};
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(automation, table, TreeScope_Subtree,
		cache, &edit_event_sink, ids, COUNT(ids)));
	HR(IUIAutomation_AddAutomationEventHandler(automation, UIA_Text_TextChangedEventId, table,
		TreeScope_Subtree, cache, &text_event_sink));
	InterlockedExchange(&expected_value, 1);
	HR(set_client_value(value[P_TEXT], event_values[1]));
	CHECK(current_value(value[P_TEXT], event_values[1], FALSE) && value_state(window, V_CHANGES) == 1);
	check_edit_events(window, 1, 0);
	HR(set_client_value(value[P_TEXT], event_values[1]));
	CHECK(value_state(window, V_VALIDATES) == 2 && value_state(window, V_CHANGES) == 1);
	wchar_t oversized[XUI_PROPERTY_GRID_VALUE_CAPACITY + 1];
	wmemset(oversized, L'x', COUNT(oversized) - 1);
	oversized[COUNT(oversized) - 1] = L'\0';
	CHECK(set_client_value(value[P_TEXT], oversized) == E_INVALIDARG);
	CHECK(set_client_value(value[P_TEXT], L"x\ny") == E_INVALIDARG);
	CHECK(set_client_value(value[P_INT], L"12") == E_INVALIDARG);
	CHECK(set_client_value(value[P_INT], L"2147483648") == E_INVALIDARG);
	CHECK(set_client_value(value[P_INT], L"1.5") == E_INVALIDARG);
	CHECK(set_client_value(value[P_FLOAT], L"nan") == E_INVALIDARG);
	CHECK(set_client_value(value[P_FLOAT], L"1e99") == E_INVALIDARG);
	CHECK(set_client_value(value[P_FLOAT], L"0x1p2") == E_INVALIDARG);
	CHECK(set_client_value(value[P_FLOAT], L"-8.01") == E_INVALIDARG);
	CHECK(set_client_value(value[P_ENUM], L"Blocked") == E_INVALIDARG);
	CHECK(set_client_value(value[P_ENUM], L"Other") == E_INVALIDARG);
	CHECK(set_client_value(value[P_ENUM_ID], L"High") == E_INVALIDARG);
	CHECK(set_client_value(value[P_ENUM_ID], L"19") == E_INVALIDARG);
	CHECK(set_client_value(value[P_LOCKED], L"no") == (HRESULT)UIA_E_INVALIDOPERATION);
	CHECK(set_client_value(value[P_ENUM_EMPTY], L"no") == (HRESULT)UIA_E_INVALIDOPERATION);
	CHECK(value_state(window, V_VALIDATES) == 2 && value_state(window, V_CHANGES) == 1);
	check_edit_events(window, 1, 0);
	InterlockedExchange(&expected_value, 2);
	HR(set_client_value(value[P_INT], L"+000"));
	CHECK(current_value(value[P_INT], L"0", FALSE));
	check_edit_events(window, 2, 0);
	InterlockedExchange(&expected_value, 3);
	HR(set_client_value(value[P_FLOAT], L"2.254"));
	CHECK(current_value(value[P_FLOAT], L"2.25", FALSE));
	check_edit_events(window, 3, 0);
	InterlockedExchange(&expected_value, 4);
	HR(set_client_value(value[P_ENUM], L"Green"));
	CHECK(current_value(value[P_ENUM], L"Green", FALSE));
	check_edit_events(window, 4, 0);
	InterlockedExchange(&expected_value, 5);
	HR(set_client_value(value[P_ENUM_ID], L"+042"));
	CHECK(current_value(value[P_ENUM_ID], L"42", FALSE));
	check_edit_events(window, 5, 0);
	InterlockedExchange(&expected_toggle, ToggleState_Off);
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	CHECK(current_toggle(toggle) == ToggleState_Off && value_state(window, V_CHANGES) == 6);
	check_edit_events(window, 5, 1);
	InterlockedExchange(&expected_toggle, ToggleState_On);
	SendMessageW(window, COMMAND, V_PROGRAM, 0);
	CHECK(current_toggle(toggle) == ToggleState_On && value_state(window, V_CHANGES) == 6);
	check_edit_events(window, 5, 2);
	SendMessageW(window, COMMAND, V_PROGRAM, 1);
	CHECK(current_toggle(toggle) == ToggleState_On && value_state(window, V_SELECTED) == P_TEXT && focused(el[P_TEXT]));
	check_edit_events(window, 5, 2);
	SendMessageW(window, COMMAND, V_DISABLE, 1);
	CHECK(IUIAutomationTogglePattern_Toggle(toggle) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	HRESULT disabled_value = set_client_value(value[P_TEXT], L"disabled");
	printf("retained disabled Value.SetValue: %08lx\n", (unsigned long)disabled_value);
	BOOL enabled = TRUE;
	HR(IUIAutomationElement_get_CurrentIsEnabled(el[P_TEXT], &enabled));
	/* UIA's Value client can reject the request before calling the provider. */
	CHECK(!enabled && (disabled_value == (HRESULT)UIA_E_ELEMENTNOTENABLED ||
		disabled_value == (HRESULT)UIA_E_INVALIDOPERATION));
	SendMessageW(window, COMMAND, V_DISABLE, 0);
	SendMessageW(window, COMMAND, V_READONLY, P_BOOL * 2 + 1);
	CHECK(IUIAutomationTogglePattern_Toggle(toggle) == (HRESULT)UIA_E_NOTSUPPORTED);
	CHECK(!pattern(el[P_BOOL], UIA_TogglePatternId));
	IUIAutomationValuePattern* locked_bool = pattern(el[P_BOOL], UIA_ValuePatternId);
	CHECK(locked_bool && current_value(locked_bool, L"true", TRUE));
	if (locked_bool) IUIAutomationValuePattern_Release(locked_bool);
	SendMessageW(window, COMMAND, V_READONLY, P_BOOL * 2);
	SendMessageW(window, COMMAND, V_DRAFT, 0);
	CHECK(set_client_value(value[P_TEXT], L"external draft") == E_INVALIDARG &&
		value_state(window, V_EDITING));
	SendMessageW(window, COMMAND, V_CANCEL, 0);
	SendMessageW(window, COMMAND, V_ARM, REJECT);
	CHECK(set_client_value(value[P_TEXT], L"rejected") == E_INVALIDARG);
	SendMessageW(window, COMMAND, V_ARM, PROTECT);
	CHECK(set_client_value(value[P_TEXT], L"protected") == (HRESULT)UIA_E_NOTSUPPORTED);
	CHECK(current_value(value[P_TEXT], event_values[1], TRUE));
	SendMessageW(window, COMMAND, V_READONLY, P_TEXT * 2);
	check_edit_events(window, 5, 2);
	SendMessageW(window, COMMAND, V_ARM, REENTER);
	InterlockedExchange(&expected_value, 6);
	HR(set_client_value(value[P_TEXT], L"guarded"));
	CHECK(value_state(window, V_REENTRY) == XUI_ERROR_INVALID_ARGUMENT && current_value(value[P_INT], L"0", FALSE));
	check_edit_events(window, 6, 2);
	SendMessageW(window, COMMAND, V_MOVE, 0);
	int row = -1;
	HR(IUIAutomationGridItemPattern_get_CurrentRow(item, &row));
	CHECK(row == P_TEXT + 1);
	InterlockedExchange(&expected_value, 7);
	HR(set_client_value(value[P_TEXT], L"moved"));
	CHECK(current_value(value[P_TEXT], L"moved", FALSE));
	check_edit_events(window, 7, 2);
	InterlockedExchange(&expected_value, 0);
	HR(set_client_value(value[P_TEXT], L""));
	CHECK(current_value(value[P_TEXT], L"", FALSE));
	check_edit_events(window, 8, 2);
	SendMessageW(window, COMMAND, V_HIDE_CATEGORY, 1);
	HRESULT hidden_value = set_client_value(value[P_TEXT], L"hidden");
	printf("retained collapsed Value.SetValue: %08lx\n", (unsigned long)hidden_value);
	CHECK(hidden_value == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE || hidden_value == (HRESULT)UIA_E_INVALIDOPERATION);
	CHECK(IUIAutomationTogglePattern_Toggle(toggle) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	SendMessageW(window, COMMAND, V_HIDE_CATEGORY, 0);
	SendMessageW(window, COMMAND, V_ARM, REPLACE);
	CHECK(set_client_value(value[P_TEXT], L"obsolete") == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(value_state(window, V_READBACK) == 1 && value_state(window, V_CHANGES) == 9);
	HRESULT stale_value = set_client_value(value[P_TEXT], L"stale");
	printf("retained retired Value.SetValue: %08lx\n", (unsigned long)stale_value);
	CHECK(stale_value == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE || stale_value == (HRESULT)UIA_E_INVALIDOPERATION);
	check_edit_events(window, 8, 2);
	printf("events: value=%ld toggle=%ld text=%ld unexpected=%ld; committed changes=%lld\n",
		count(&edit_events[EV_VALUE]), count(&edit_events[EV_TOGGLE]), count(&edit_events[EV_TEXT]),
		count(&edit_events[EV_OTHER]), (long long)value_state(window, V_CHANGES));
	HR(IUIAutomation_RemoveAutomationEventHandler(automation, UIA_Text_TextChangedEventId, table, &text_event_sink));
	HR(IUIAutomation_RemovePropertyChangedEventHandler(automation, table, &edit_event_sink));
	IUIAutomationCacheRequest_Release(cache);
cleanup:
	IUIAutomationGridItemPattern_Release(item);
	IUIAutomationInvokePattern_Release(invoke);
	if (toggle) IUIAutomationTogglePattern_Release(toggle);
	for (int i = P_TEXT; i < P_COUNT; ++i) {
		if (value[i]) IUIAutomationValuePattern_Release(value[i]);
		IUIAutomationElement_Release(el[i]);
	}
	IUIAutomationElement_Release(category);
	IUIAutomationElement_Release(label);
	IUIAutomationGridPattern_Release(grid);
	IUIAutomationElement_Release(table);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(automation);
	CoUninitialize();
	printf("PropertyGrid Win32 UIA values: %d checks, %d regressions\n", checks, failures);
	return failures ? 2 : 0;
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
	int moved_focus = focused(moved);
	printf("retained cell after row move: same=%d focused=%d\n", same, moved_focus);
	CHECK(same && moved_focus);
	IUIAutomationElement_Release(moved);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	LRESULT selected_property = SendMessageW(window, STATE, SELECTED, 0);
	printf("retained Invoke after row move: selected property=%lld (target=1)\n", (long long)selected_property);
	CHECK(selected_property == 1 && SendMessageW(window, STATE, CALLS, 0) == calls_before_warm + 1);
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
	if (argc == 3 && !strcmp(argv[1], "--value-client"))
		return run_value_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
	if (argc == 3 && !strcmp(argv[1], "--eligibility-client"))
		return run_eligibility_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
	int eligibility_mode = argc == 2 && !strcmp(argv[1], "--eligibility");
	values_mode = eligibility_mode || (argc == 2 && !strcmp(argv[1], "--values"));
	int private_desktop = values_mode || (argc == 2 && !strcmp(argv[1], "--legacy-private"));
	REQUIRE(argc == 1 || private_desktop);
	/* Share a private desktop with the UIA client without making it the input desktop. */
	wchar_t desktop_name[64];
	HDESK previous = NULL, desktop = NULL;
	if (private_desktop) {
		REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-PropertyGrid-UIA-%lu", GetCurrentProcessId()) > 0);
		previous = GetThreadDesktop(GetCurrentThreadId());
		desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
		REQUIRE(previous && desktop && SetThreadDesktop(desktop));
	}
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
	if (values_mode) value_fixture();
	else {
		REQUIRE(xuiPropertyGridAddCategory(property_grid, "before", "Before category", 1) == 0);
		REQUIRE(xuiPropertyGridAddCategory(property_grid, "target", "Target category", 1) == 1);
		REQUIRE(xuiPropertyGridAddCategory(property_grid, "after", "After category", 1) == 2);
		REQUIRE(add(0, "Before", "before source") == 0 && add(1, "Target", "draft source") == 1 &&
			add(1, "Other", "other source") == 2 && add(2, "After", "after source") == 3);
		OK(xuiPropertyGridSetSelect(property_grid, selected, NULL));
		OK(xuiPropertyGridSetChange(property_grid, changed, NULL));
	}
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 420, 320}));
	OK(xuiSetAccessibilityEventCallback(context, observed_focus, NULL));
	ShowWindow(window, SW_SHOWNOACTIVATE);
	REQUIRE(GetForegroundWindow() != window);
	wchar_t exe[MAX_PATH], command[MAX_PATH + 80];
	DWORD length = GetModuleFileNameW(NULL, exe, COUNT(exe));
	REQUIRE(length > 0 && length < COUNT(exe));
	REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" %ls %llu", exe,
		eligibility_mode ? L"--eligibility-client" : values_mode ? L"--value-client" : L"--client",
		(unsigned long long)(UINT_PTR)window) > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = private_desktop ? desktop_name : NULL};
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
	if (desktop && SetThreadDesktop(previous)) CloseDesktop(desktop);
	return (int)result;
}
