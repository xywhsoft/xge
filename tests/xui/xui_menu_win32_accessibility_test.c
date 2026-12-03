/* Run a real UIA client against a Menu opened by an owned Toolbar overflow callback. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Menu UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "Menu UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)

enum { EXPORT, PIN, RADIO_A, RADIO_B, DISABLED, BRANCH, ROWS };
enum { SUBMENU_TOPOLOGY_MISMATCH = 8, ITEM_STATE_MISMATCH = 16 };
enum { READ_STATE = WM_APP + 1, PROBE_READY, MUTATE_ROWS, MUTATE_ITEM_STATE };
enum { CHANGE_ONE, REPEAT_ONE, CHANGE_BATCH, REPEAT_BATCH };
enum { OPENS, COMMITS, LAST_INDEX, LAST_VALUE, MENU_OPEN, SUBMENU_OPEN, CHECK_FLAGS, REFS };

static xui_context context;
static xui_widget toolbar, menu, submenu;
static int item_state_only;
static struct menu_probe {
	size_t refs;
	int opens, commits, index, value, checks;
} probe = {.refs = 1};

static const xui_toolbar_item_t tools[] = {
	{.sText = "Visible", .iType = XUI_TOOLBAR_ITEM_BUTTON, .iState = XUI_TOOLBAR_ITEM_ENABLED},
	{.sText = "Export", .iType = XUI_TOOLBAR_ITEM_BUTTON, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 30},
	{.sText = "Pin", .iType = XUI_TOOLBAR_ITEM_TOGGLE, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 31},
	{.sText = "Radio A", .iType = XUI_TOOLBAR_ITEM_TOGGLE, .iState = XUI_TOOLBAR_ITEM_ENABLED | XUI_TOOLBAR_ITEM_CHECKED, .iValue = 32},
	{.sText = "Radio B", .iType = XUI_TOOLBAR_ITEM_TOGGLE, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 33},
	{.sText = "Unavailable", .iType = XUI_TOOLBAR_ITEM_BUTTON, .iValue = 34},
	{.sText = "Settings", .iType = XUI_TOOLBAR_ITEM_BUTTON, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 35},
};

static bool ref_count(const void* ref, size_t* count) { *count = ((const struct menu_probe*)ref)->refs; return true; }
static bool ref_trace(const void* ref, xrtownershipvisitor visit, void* user)
{ (void)ref; (void)visit; (void)user; return true; }
static bool ref_hold(const void* ref) { ++((struct menu_probe*)ref)->refs; return true; }
static bool ref_drop(const void* ref) { --((struct menu_probe*)ref)->refs; return true; }

static void select_row(xui_widget widget, int index, int value, void* user)
{
	struct menu_probe* p = user;
	CHECK(p == &probe && p->refs > 3 && widget == menu && !xuiMenuIsOpen(widget));
	++p->commits;
	p->index = index;
	p->value = value;
	p->checks = 0;
	for (int i = PIN; i <= RADIO_B; ++i) {
		const xui_menu_item_t* item = xuiMenuGetItem(widget, i);
		CHECK(item != NULL);
		if (item->iState & XUI_MENU_ITEM_CHECKED) p->checks |= 1 << i;
	}
}

static void populate_overflow_rows(xui_widget widget, int first, int count, int revised, int append)
{
	static const int types[ROWS] = {XUI_MENU_ITEM_NORMAL, XUI_MENU_ITEM_CHECK, XUI_MENU_ITEM_RADIO,
		XUI_MENU_ITEM_RADIO, XUI_MENU_ITEM_NORMAL, XUI_MENU_ITEM_SUBMENU};
	xui_menu_item_t rows[ROWS + 1] = {0};
	for (int i = 0; i < count; ++i) {
		const xui_toolbar_item_t* entry = xuiToolbarGetItem(widget, first + i);
		CHECK(entry != NULL);
		rows[i].sText = entry->sText;
		rows[i].iValue = entry->iValue;
		rows[i].iType = types[i];
		if (entry->iState & XUI_TOOLBAR_ITEM_ENABLED) rows[i].iState |= XUI_MENU_ITEM_ENABLED;
		if (entry->iState & XUI_TOOLBAR_ITEM_CHECKED) rows[i].iState |= XUI_MENU_ITEM_CHECKED;
	}
	rows[BRANCH].pSubmenu = submenu;
	rows[count++] = (xui_menu_item_t){.sText = "Alternate settings", .iType = XUI_MENU_ITEM_SUBMENU,
		.iState = XUI_MENU_ITEM_ENABLED, .pSubmenu = submenu};
	if (revised) {
		rows[EXPORT].sText = "Delete draft";
		rows[EXPORT].iValue = 130;
	}
	if (append) {
		for (int i = 0; i < count; ++i) CHECK(xuiMenuAddItem(menu, &rows[i]) == XUI_OK);
	} else {
		CHECK(xuiMenuSetItems(menu, rows, count) == XUI_OK);
	}
}

static void open_overflow(xui_widget widget, int first, int count, void* user)
{
	struct menu_probe* p = user;
	const xui_rect_t world = xuiWidgetGetWorldRect(widget), more = xuiToolbarGetOverflowRect(widget);
	CHECK(p == &probe && p->refs > 3 && widget == toolbar && first == 1 && count == ROWS);
	populate_overflow_rows(widget, first, count, ++p->opens >= 4, 0);
	CHECK(xuiMenuOpenAt(menu, widget, world.fX + more.fX, world.fY + more.fY + more.fH) == XUI_OK);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == PROBE_READY) return 1;
	if (message == MUTATE_ITEM_STATE) {
		if (wp == CHANGE_ONE || wp == REPEAT_ONE) {
			CHECK(xuiMenuSetItemState(menu, EXPORT, XUI_MENU_ITEM_ENABLED, 0) == XUI_OK);
			CHECK(xuiMenuSetItemState(menu, PIN, XUI_MENU_ITEM_CHECKED, XUI_MENU_ITEM_CHECKED) == XUI_OK);
		} else {
			xui_menu_item_t rows[ROWS + 1];
			CHECK(xuiMenuGetItemCount(menu) == ROWS + 1);
			for (int i = 0; i <= ROWS; ++i) rows[i] = *xuiMenuGetItem(menu, i);
			rows[EXPORT].iState |= XUI_MENU_ITEM_ENABLED;
			rows[PIN].iState &= ~XUI_MENU_ITEM_CHECKED;
			CHECK(xuiMenuSetItems(menu, rows, ROWS + 1) == XUI_OK);
		}
		CHECK(xuiUpdate(context, 0.0f) == XUI_OK && xuiMenuIsOpen(menu));
		return 1;
	}
	if (message == MUTATE_ROWS) {
		const xui_menu_item_t appended = {.sText = "Appended command", .iType = XUI_MENU_ITEM_NORMAL,
			.iState = XUI_MENU_ITEM_ENABLED};
		if (wp) {
			CHECK(xuiMenuClear(menu) == XUI_OK);
			populate_overflow_rows(toolbar, 1, ROWS, 1, 1);
		} else {
			CHECK(xuiMenuAddItem(menu, &appended) == XUI_OK);
		}
		return 1;
	}
	if (message == READ_STATE) {
		switch (wp) {
		case OPENS: return probe.opens;
		case COMMITS: return probe.commits;
		case LAST_INDEX: return probe.index;
		case LAST_VALUE: return probe.value;
		case MENU_OPEN: return xuiMenuIsOpen(menu);
		case SUBMENU_OPEN:
			CHECK(xuiLayout(context) == XUI_OK);
			return xuiMenuIsOpen(submenu);
		case CHECK_FLAGS: return probe.checks;
		case REFS: return (LRESULT)probe.refs;
		}
	}
	return DefWindowProcW(window, message, wp, lp);
}

static int state(HWND window, WPARAM property) { return (int)SendMessageW(window, READ_STATE, property, 0); }

static IUIAutomationElement* find_optional(IUIAutomation* client, IUIAutomationElement* parent,
	const wchar_t* name, enum TreeScope scope)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, scope, condition, &result));
	IUIAutomationCondition_Release(condition);
	return result;
}

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* parent,
	const wchar_t* name, enum TreeScope scope)
{
	IUIAutomationElement* result = find_optional(client, parent, name, scope);
	CHECK(result != NULL);
	return result;
}

static void* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	HRESULT hr = IUIAutomationElement_GetCurrentPattern(element, id, &result);
	if (hr == (HRESULT)UIA_E_NOTSUPPORTED) return NULL;
	HR(hr);
	return result;
}

static int same_element(IUIAutomation* client, IUIAutomationElement* left, IUIAutomationElement* right)
{
	BOOL same = FALSE;
	if (left && right) HR(IUIAutomation_CompareElements(client, left, right, &same));
	return same != FALSE;
}

static int check_submenu_tree(IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* branch, IUIAutomationElement* other, const char* step, RECT* bounds)
{
	IUIAutomationElement* sub = find(client, host, L"Audit nested menu", TreeScope_Descendants);
	IUIAutomationElement* command = find(client, sub, L"Child", TreeScope_Children);
	IUIAutomationElement *parent = NULL, *first = NULL, *last = NULL, *next = NULL, *previous = NULL, *other_child = NULL;
	IUIAutomationTreeWalker* walker = NULL;
	CONTROLTYPEID role = 0;
	HR(IUIAutomationElement_get_CurrentControlType(sub, &role));
	CHECK(role == UIA_MenuControlTypeId);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(sub, bounds));
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	HR(IUIAutomationTreeWalker_GetParentElement(walker, sub, &parent));
	HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, branch, &first));
	HR(IUIAutomationTreeWalker_GetLastChildElement(walker, branch, &last));
	HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, sub, &previous));
	HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, sub, &next));
	HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, other, &other_child));
	int matches = same_element(client, parent, branch) && same_element(client, first, sub) &&
		same_element(client, last, sub) && !previous && !next && !other_child;
	printf("Menu UIA nested tree: %s only opening row owns submenu=%d\n", step, matches);
	if (other_child) IUIAutomationElement_Release(other_child);
	if (previous) IUIAutomationElement_Release(previous);
	if (next) IUIAutomationElement_Release(next);
	if (last) IUIAutomationElement_Release(last);
	if (first) IUIAutomationElement_Release(first);
	if (parent) IUIAutomationElement_Release(parent);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomationElement_Release(command);
	IUIAutomationElement_Release(sub);
	return matches;
}

static enum ExpandCollapseState expansion(IUIAutomationExpandCollapsePattern* expandable)
{
	enum ExpandCollapseState state;
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expandable, &state));
	return state;
}

static void verify_commit(HWND window, IUIAutomationElement* more, int calls, int index, int value, int checks)
{
	BOOL focused;
	CHECK(!state(window, MENU_OPEN) && !state(window, SUBMENU_OPEN) && state(window, COMMITS) == calls);
	CHECK(state(window, LAST_INDEX) == index && state(window, LAST_VALUE) == value && state(window, CHECK_FLAGS) == checks);
	CHECK(state(window, REFS) == 3);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(more, &focused));
	CHECK(focused);
}

static int verify_revisited_menu(HWND window, IUIAutomation* client, IUIAutomationElement* popup,
	IUIAutomationElement* more, IUIAutomationInvokePattern* open, IUIAutomationInvokePattern* old_export)
{
	IUIAutomationElement *replacement, *appended;
	IUIAutomationInvokePattern* invoke;
	HRESULT hr;

	HR(IUIAutomationInvokePattern_Invoke(open));
	CHECK(state(window, OPENS) == 4 && state(window, MENU_OPEN));
	replacement = find(client, popup, L"Delete draft", TreeScope_Children);
	hr = IUIAutomationInvokePattern_Invoke(old_export);
	if (hr == S_OK) {
		verify_commit(window, more, 4, EXPORT, 130, 1 << RADIO_A);
		puts("Menu UIA: stale Export Invoke ran Delete draft (value=130)");
		IUIAutomationElement_Release(replacement);
		return 2;
	}
	CHECK(hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(state(window, COMMITS) == 3 && state(window, MENU_OPEN));

	/* Appending must not retire an existing row, but clearing and repopulating must. */
	CHECK(SendMessageW(window, MUTATE_ROWS, 0, 0) == 1);
	appended = find(client, popup, L"Appended command", TreeScope_Children);
	IUIAutomationElement_Release(appended);
	HR(IUIAutomationElement_SetFocus(replacement));
	invoke = pattern(replacement, UIA_InvokePatternId);
	CHECK(invoke != NULL);
	CHECK(SendMessageW(window, MUTATE_ROWS, 1, 0) == 1);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(state(window, COMMITS) == 3 && state(window, MENU_OPEN));
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationElement_Release(replacement);

	replacement = find(client, popup, L"Delete draft", TreeScope_Children);
	invoke = pattern(replacement, UIA_InvokePatternId);
	CHECK(invoke != NULL);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	verify_commit(window, more, 4, EXPORT, 130, 1 << RADIO_A);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationElement_Release(replacement);
	puts("Menu UIA: replacement and clear retired old Invoke patterns; append preserved the row; fresh Invoke ran value=130");
	return 0;
}

static IUIAutomationElement* connect_host(IUIAutomation* client, HWND window)
{
	for (int attempt = 1; ; ++attempt) {
		DWORD_PTR ready = 0;
		IUIAutomationElement* host = NULL;
		/* Complete a sent-message round trip on the bound window before UIA
		 * asks its STA for WM_GETOBJECT. */
		CHECK(SendMessageTimeoutW(window, PROBE_READY, 0, 0, SMTO_ABORTIFHUNG, 5000, &ready) && ready == 1);
		HRESULT hr = IUIAutomation_ElementFromHandle(client, window, &host);
		if (SUCCEEDED(hr)) {
			CHECK(host != NULL);
			return host;
		}
		if (host) IUIAutomationElement_Release(host);
		fprintf(stderr, "Menu UIA: ElementFromHandle startup attempt %d: HRESULT %08lx\n",
			attempt, (unsigned long)hr);
		if (hr != E_FAIL || attempt == 3) ExitProcess(1);
		Sleep(50);
	}
}

typedef struct item_state_sink_t {
	IUIAutomationPropertyChangedEventHandler handler;
	LONG refs, count, last, bad;
	PROPERTYID property;
} item_state_sink_t;

static ULONG STDMETHODCALLTYPE item_state_addref(IUIAutomationPropertyChangedEventHandler* handler)
{ return (ULONG)InterlockedIncrement(&((item_state_sink_t*)handler)->refs); }

static ULONG STDMETHODCALLTYPE item_state_release(IUIAutomationPropertyChangedEventHandler* handler)
{ return (ULONG)InterlockedDecrement(&((item_state_sink_t*)handler)->refs); }

static HRESULT STDMETHODCALLTYPE item_state_query(IUIAutomationPropertyChangedEventHandler* handler, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationPropertyChangedEventHandler))
		return E_NOINTERFACE;
	*out = handler;
	item_state_addref(handler);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_item_state(IUIAutomationPropertyChangedEventHandler* handler,
	IUIAutomationElement* sender, PROPERTYID property, VARIANT value)
{
	item_state_sink_t* sink = (item_state_sink_t*)handler;
	(void)sender;
	if (property == sink->property && property == UIA_IsEnabledPropertyId && value.vt == VT_BOOL)
		InterlockedExchange(&sink->last, value.boolVal == VARIANT_TRUE);
	else if (property == sink->property && property == UIA_ToggleToggleStatePropertyId && value.vt == VT_I4)
		InterlockedExchange(&sink->last, value.lVal);
	else InterlockedIncrement(&sink->bad);
	InterlockedIncrement(&sink->count);
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl item_state_vtbl = {
	item_state_query, item_state_addref, item_state_release, on_item_state
};

static LONG read_count(LONG* value) { return InterlockedCompareExchange(value, 0, 0); }

static int got_item_state(item_state_sink_t* sink, LONG count, LONG value)
{
	const DWORD start = GetTickCount();
	while (read_count(&sink->count) < count && GetTickCount() - start < 300) Sleep(5);
	return read_count(&sink->count) == count && !read_count(&sink->bad) && read_count(&sink->last) == value;
}

static int check_item_state(HWND window, IUIAutomation* client, IUIAutomationElement* popup,
	IUIAutomationElement* const* rows)
{
	static item_state_sink_t enabled = {.handler = {&item_state_vtbl}, .refs = 1, .property = UIA_IsEnabledPropertyId};
	static item_state_sink_t toggle = {.handler = {&item_state_vtbl}, .refs = 1, .property = UIA_ToggleToggleStatePropertyId};
	static item_state_sink_t sibling = {.handler = {&item_state_vtbl}, .refs = 1, .property = UIA_IsEnabledPropertyId};
	item_state_sink_t* sinks[] = {&enabled, &toggle, &sibling};
	const int indices[] = {EXPORT, PIN, DISABLED};
	enum ToggleState checked;
	BOOL active;
	IUIAutomationTogglePattern* pin = pattern(rows[PIN], UIA_TogglePatternId);
	CHECK(pin != NULL);
	for (int i = 0; i < 3; ++i)
		HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, rows[indices[i]], TreeScope_Element,
			NULL, &sinks[i]->handler, &sinks[i]->property, 1));
	CHECK(SendMessageW(window, MUTATE_ITEM_STATE, CHANGE_ONE, 0) == 1);
	HR(IUIAutomationElement_get_CurrentIsEnabled(rows[EXPORT], &active));
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(pin, &checked));
	CHECK(!active && checked == ToggleState_On);
	int direct = got_item_state(&enabled, 1, 0) & got_item_state(&toggle, 1, ToggleState_On);
	CHECK(SendMessageW(window, MUTATE_ITEM_STATE, REPEAT_ONE, 0) == 1);
	Sleep(50);
	int same = read_count(&enabled.count) == 1 && read_count(&toggle.count) == 1;
	CHECK(SendMessageW(window, MUTATE_ITEM_STATE, CHANGE_BATCH, 0) == 1);
	HR(IUIAutomationElement_get_CurrentIsEnabled(rows[EXPORT], &active));
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(pin, &checked));
	CHECK(active && checked == ToggleState_Off);
	int batch = got_item_state(&enabled, 2, 1) & got_item_state(&toggle, 2, ToggleState_Off);
	IUIAutomationElement* fresh = find(client, popup, L"Export", TreeScope_Children);
	int stable = same_element(client, fresh, rows[EXPORT]);
	IUIAutomationElement_Release(fresh);
	CHECK(SendMessageW(window, MUTATE_ITEM_STATE, REPEAT_BATCH, 0) == 1);
	Sleep(50);
	int quiet = !read_count(&sibling.count) && read_count(&enabled.count) == 2 && read_count(&toggle.count) == 2;
	for (int i = 0; i < 3; ++i)
		HR(IUIAutomation_RemovePropertyChangedEventHandler(client, rows[indices[i]], &sinks[i]->handler));
	IUIAutomationTogglePattern_Release(pin);
	printf("Menu UIA live item state: direct=%d batch=%d stable=%d no-op=%d; enabled=%ld toggle=%ld sibling=%ld\n",
		direct, batch, stable, same && quiet, read_count(&enabled.count), read_count(&toggle.count), read_count(&sibling.count));
	return direct && batch && stable && same && quiet ? 0 : ITEM_STATE_MISMATCH;
}

static DWORD WINAPI client_thread(void* user)
{
	static const wchar_t* names[ROWS] = {L"Export", L"Pin", L"Radio A", L"Radio B", L"Unavailable", L"Settings"};
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *bar, *more, *popup, *rows[ROWS];
	IUIAutomationInvokePattern *open, *invoke;
	IUIAutomationTogglePattern *check, *radio;
	IUIAutomationExpandCollapsePattern *branch, *alternate;
	IUIAutomationElement* alternate_row;
	enum ExpandCollapseState expanded;
	enum ToggleState toggle;
	unsigned selection_mask = 0;
	HRESULT invoke_hr, check_hr, radio_hr;
	int result = 1;
	int topology_ok, topology_after, one_open, transfer, reanchor;
	RECT first_bounds, second_bounds, first_row, second_row;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	host = connect_host(client, window);
	bar = find(client, host, L"Menu Audit Toolbar", TreeScope_Descendants);
	more = find(client, bar, L"More commands", TreeScope_Children);
	open = pattern(more, UIA_InvokePatternId);
	CHECK(open != NULL);
	HR(IUIAutomationElement_SetFocus(more));
	HR(IUIAutomationInvokePattern_Invoke(open));
	CHECK(state(window, OPENS) == 1 && state(window, MENU_OPEN));
	popup = find(client, host, L"Audit Overflow Menu", TreeScope_Descendants);
	for (int i = 0; i < ROWS; ++i) {
		IUIAutomationSelectionItemPattern* selection;
		CONTROLTYPEID role;
		rows[i] = find(client, popup, names[i], TreeScope_Children);
		HR(IUIAutomationElement_get_CurrentControlType(rows[i], &role));
		CHECK(role == UIA_MenuItemControlTypeId);
		selection = pattern(rows[i], UIA_SelectionItemPatternId);
		if (selection) {
			selection_mask |= 1u << i;
			CHECK(IUIAutomationSelectionItemPattern_Select(selection) ==
				(HRESULT)(i == DISABLED ? UIA_E_ELEMENTNOTENABLED : UIA_E_NOTSUPPORTED));
			IUIAutomationSelectionItemPattern_Release(selection);
		}
	}
	CHECK(state(window, COMMITS) == 0 && state(window, MENU_OPEN));
	if (item_state_only) {
		result = check_item_state(window, client, popup, rows);
		for (int i = 0; i < ROWS; ++i) IUIAutomationElement_Release(rows[i]);
		goto cleanup;
	}
	invoke = pattern(rows[DISABLED], UIA_InvokePatternId);
	if (invoke) {
		CHECK(IUIAutomationInvokePattern_Invoke(invoke) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
		IUIAutomationInvokePattern_Release(invoke);
	}
	CHECK(IUIAutomationElement_SetFocus(rows[DISABLED]) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	CHECK(state(window, COMMITS) == 0 && state(window, MENU_OPEN));

	branch = pattern(rows[BRANCH], UIA_ExpandCollapsePatternId);
	CHECK(branch && !pattern(rows[BRANCH], UIA_InvokePatternId));
	alternate_row = find(client, popup, L"Alternate settings", TreeScope_Children);
	alternate = pattern(alternate_row, UIA_ExpandCollapsePatternId);
	CHECK(alternate && expansion(alternate) == ExpandCollapseState_Collapsed);
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(branch, &expanded));
	CHECK(expanded == ExpandCollapseState_Collapsed);
	HR(IUIAutomationExpandCollapsePattern_Expand(branch));
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(branch, &expanded));
	CHECK(expanded == ExpandCollapseState_Expanded && state(window, SUBMENU_OPEN));
	topology_ok = check_submenu_tree(client, host, rows[BRANCH], alternate_row, "first", &first_bounds);
	one_open = expansion(alternate) == ExpandCollapseState_Collapsed;
	HR(IUIAutomationExpandCollapsePattern_Expand(alternate));
	CHECK(state(window, SUBMENU_OPEN));
	transfer = expansion(branch) == ExpandCollapseState_Collapsed &&
		expansion(alternate) == ExpandCollapseState_Expanded;
	topology_after = check_submenu_tree(client, host, alternate_row, rows[BRANCH], "alternate", &second_bounds);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(rows[BRANCH], &first_row));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(alternate_row, &second_row));
	reanchor = second_bounds.top > first_bounds.top &&
		second_bounds.top - first_bounds.top == second_row.top - first_row.top;
	HR(IUIAutomationExpandCollapsePattern_Collapse(alternate));
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(branch, &expanded));
	CHECK(expanded == ExpandCollapseState_Collapsed && !state(window, SUBMENU_OPEN) && state(window, MENU_OPEN));
	CHECK(find_optional(client, host, L"Audit nested menu", TreeScope_Descendants) == NULL);
	printf("Menu UIA shared submenu: only first expanded=%d ownership transferred=%d reanchored=%d\n",
		one_open, transfer, reanchor);
	CHECK(state(window, COMMITS) == 0);
	puts("Menu UIA: Expand/Collapse and disabled row passed");

	invoke = pattern(rows[EXPORT], UIA_InvokePatternId);
	CHECK(invoke != NULL);
	invoke_hr = IUIAutomationInvokePattern_Invoke(invoke);
	verify_commit(window, more, 1, EXPORT, 30, 1 << RADIO_A);
	HR(IUIAutomationInvokePattern_Invoke(open));
	CHECK(state(window, OPENS) == 2 && state(window, MENU_OPEN));
	check = pattern(rows[PIN], UIA_TogglePatternId);
	CHECK(check != NULL);
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(check, &toggle));
	CHECK(toggle == ToggleState_Off);
	check_hr = IUIAutomationTogglePattern_Toggle(check);
	verify_commit(window, more, 2, PIN, 31, (1 << PIN) | (1 << RADIO_A));
	HR(IUIAutomationInvokePattern_Invoke(open));
	CHECK(state(window, OPENS) == 3 && state(window, MENU_OPEN));
	radio = pattern(rows[RADIO_B], UIA_TogglePatternId);
	CHECK(radio != NULL);
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(radio, &toggle));
	CHECK(toggle == ToggleState_Off);
	radio_hr = IUIAutomationTogglePattern_Toggle(radio);
	verify_commit(window, more, 3, RADIO_B, 33, 1 << RADIO_B);

	printf("Menu UIA: selection-mask=%02x Invoke=%08lx Check.Toggle=%08lx Radio.Toggle=%08lx; 3 callbacks, More focus restored\n",
		selection_mask, (unsigned long)invoke_hr, (unsigned long)check_hr, (unsigned long)radio_hr);
	if (!selection_mask && invoke_hr == S_OK && check_hr == S_OK && radio_hr == S_OK)
		result = verify_revisited_menu(window, client, popup, more, open, invoke);
	else if (selection_mask == (1u << ROWS) - 1u && invoke_hr == E_INVALIDARG &&
		check_hr == E_INVALIDARG && radio_hr == E_INVALIDARG) result = 2;
	IUIAutomationTogglePattern_Release(radio);
	IUIAutomationTogglePattern_Release(check);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationExpandCollapsePattern_Release(branch);
	IUIAutomationExpandCollapsePattern_Release(alternate);
	IUIAutomationElement_Release(alternate_row);
	for (int i = 0; i < ROWS; ++i) IUIAutomationElement_Release(rows[i]);
	result |= (topology_ok && topology_after && one_open && transfer && reanchor) ? 0 : SUBMENU_TOPOLOGY_MISMATCH;
cleanup:
	IUIAutomationElement_Release(popup);
	IUIAutomationInvokePattern_Release(open);
	IUIAutomationElement_Release(more);
	IUIAutomationElement_Release(bar);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return (DWORD)result;
}

int main(int argc, char** argv)
{
	static const xrtownershipops owner_ops = {ref_count, ref_trace};
	const xui_callback_owner_t owner = {{&probe, &owner_ops}, ref_hold, ref_drop};
	const xui_menu_item_t subitem = {.sText = "Child", .iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED};
	WNDCLASSW wc = {0};
	HWND window;
	HANDLE thread;
	DWORD started, result;
	MSG message;
	xui_test_proxy_state_t proxy;
	xui_widget root = NULL;
	item_state_only = argc == 2 && strcmp(argv[1], "--item-state") == 0;
	CHECK(argc == 1 || item_state_only);

	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	wc.lpfnWndProc = window_proc;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"XUI.Menu.UIA.Probe";
	CHECK(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"Menu accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 470, 340, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	CHECK(xuiSetViewportSize(context, 430, 270) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK);
	CHECK(xuiSetRootWidget(context, root) == XUI_OK && xuiToolbarCreate(context, &toolbar, NULL) == XUI_OK);
	CHECK(xuiWidgetAddChild(root, toolbar) == XUI_OK && xuiWidgetSetAccessibleName(toolbar, "Menu Audit Toolbar") == XUI_OK);
	CHECK(xuiWidgetSetRect(toolbar, (xui_rect_t){20, 20, 100, 34}) == XUI_OK);
	CHECK(xuiToolbarSetItems(toolbar, tools, sizeof(tools) / sizeof(tools[0])) == XUI_OK);
	CHECK(xuiToolbarSetOverflowOwned(toolbar, 1, 24, open_overflow, &probe, &owner) == XUI_OK);
	CHECK(xuiMenuCreate(context, &menu, NULL) == XUI_OK && xuiWidgetSetAccessibleName(menu, "Audit Overflow Menu") == XUI_OK);
	CHECK(xuiMenuSetSelectOwned(menu, select_row, &probe, &owner) == XUI_OK && probe.refs == 3);
	CHECK(xuiMenuCreate(context, &submenu, NULL) == XUI_OK && xuiMenuSetItems(submenu, &subitem, 1) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(submenu, "Audit nested menu") == XUI_OK);
	CHECK(xuiLayout(context) == XUI_OK);
	CHECK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 430, 270}) == XUI_OK);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	CHECK(IsWindowVisible(window));
	started = GetTickCount();
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	CHECK(thread != NULL);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		CHECK(GetTickCount() - started < 20000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result));
	CloseHandle(thread);
	xuiDestroy(context);
	CHECK(probe.refs == 1);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return (int)result;
}
