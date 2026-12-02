/* Exercise the toolbar and its callback-owned menu through a Windows UIA client. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Toolbar UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "Toolbar UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)

enum { MUTATE = WM_APP + 1, READ_STATE };
enum { ITEM_DISABLE, ITEM_ENABLE, WIDE, NARROW, BAR_DISABLE, BAR_ENABLE, NO_HANDLER, RESTORE_HANDLER, REAPPLY, REPLACE };
enum { COMMANDS, COMMAND_INDEX, COMMAND_VALUE, OPENS, FIRST, COUNT, COMMITS, MENU_VALUE, MENU_OPEN };

static xui_context context;
static xui_widget bar, menu;
static int counters[MENU_VALUE + 1];
static const xui_toolbar_item_t items[] = {
	{.sText = "Apply", .iType = XUI_TOOLBAR_ITEM_BUTTON, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 10},
	{.sText = "Pin", .iType = XUI_TOOLBAR_ITEM_TOGGLE, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 20},
	{.sText = "Export", .iType = XUI_TOOLBAR_ITEM_BUTTON, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 30},
	{.sText = "Unavailable", .iType = XUI_TOOLBAR_ITEM_BUTTON, .iValue = 40},
};

static void select_command(xui_widget widget, int index, int value, void* user)
{
	(void)widget;
	(void)user;
	++counters[COMMANDS];
	counters[COMMAND_INDEX] = index;
	counters[COMMAND_VALUE] = value;
}

static void select_menu(xui_widget widget, int index, int value, void* user)
{
	(void)widget;
	(void)index;
	(void)user;
	++counters[COMMITS];
	counters[MENU_VALUE] = value;
}

static void open_more(xui_widget widget, int first, int count, void* user)
{
	const xui_rect_t world = xuiWidgetGetWorldRect(widget), more = xuiToolbarGetOverflowRect(widget);
	xui_menu_item_t rows[XUI_TOOLBAR_ITEM_CAPACITY] = {0};
	(void)user;
	++counters[OPENS];
	counters[FIRST] = first;
	counters[COUNT] = count;
	CHECK(count > 0 && count <= XUI_TOOLBAR_ITEM_CAPACITY);
	for (int i = 0; i < count; ++i) {
		const xui_toolbar_item_t* item = xuiToolbarGetItem(widget, first + i);
		CHECK(item != NULL);
		rows[i].sText = item->sText;
		rows[i].iValue = item->iValue;
		rows[i].iType = XUI_MENU_ITEM_NORMAL;
		if (item->iState & XUI_TOOLBAR_ITEM_ENABLED) rows[i].iState = XUI_MENU_ITEM_ENABLED;
	}
	CHECK(xuiMenuSetItems(menu, rows, count) == XUI_OK);
	CHECK(xuiMenuOpenAt(menu, widget, world.fX + more.fX, world.fY + more.fY + more.fH) == XUI_OK);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == READ_STATE) return wp == MENU_OPEN ? xuiMenuIsOpen(menu) : counters[wp];
	if (message == MUTATE) {
		int status = XUI_ERROR_INVALID_ARGUMENT;
		switch (wp) {
		case ITEM_DISABLE: case ITEM_ENABLE: status = xuiToolbarSetItemEnabled(bar, 0, wp == ITEM_ENABLE); break;
		case WIDE: case NARROW: status = xuiWidgetSetRect(bar, (xui_rect_t){20, 40, wp == WIDE ? 300 : 166, 34}); break;
		case BAR_DISABLE: case BAR_ENABLE: status = xuiWidgetSetEnabled(bar, wp == BAR_ENABLE); break;
		case NO_HANDLER: case RESTORE_HANDLER: status = xuiToolbarSetOverflow(bar, 1, 24, wp == NO_HANDLER ? NULL : open_more, NULL); break;
		case REAPPLY: status = xuiToolbarSetItems(bar, items, sizeof(items) / sizeof(items[0])); break;
		case REPLACE: {
			xui_toolbar_item_t replacement[4] = {items[0], items[1], items[2], items[3]};
			replacement[0].sText = "Delete";
			replacement[0].iValue = 99;
			status = xuiToolbarSetItems(bar, replacement, 4);
			break;
		}
		}
		return status == XUI_OK ? xuiLayout(context) : status;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name, enum TreeScope scope)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT filter;
	VariantInit(&filter);
	filter.vt = VT_BSTR;
	filter.bstrVal = SysAllocString(name);
	CHECK(filter.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, filter, &condition));
	VariantClear(&filter);
	HR(IUIAutomationElement_FindFirst(parent, scope, condition, &result));
	IUIAutomationCondition_Release(condition);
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

static void check_focus(IUIAutomationElement* element, BOOL expected)
{
	BOOL focused;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	CHECK(!!focused == expected);
}

static void check_role(IUIAutomationElement* element, CONTROLTYPEID expected)
{
	CONTROLTYPEID role;
	HR(IUIAutomationElement_get_CurrentControlType(element, &role));
	CHECK(role == expected);
}

static void mutate(HWND window, WPARAM op)
{
	CHECK(SendMessageW(window, MUTATE, op, 0) == XUI_OK);
}

static int read_state(HWND window, WPARAM field)
{
	return (int)SendMessageW(window, READ_STATE, field, 0);
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *toolbar, *command, *pin, *hidden, *more, *popup, *row, *disabled, *replacement;
	IUIAutomationInvokePattern *invoke, *hidden_invoke, *more_invoke, *row_invoke, *disabled_invoke, *replacement_invoke;
	IUIAutomationTogglePattern* toggle;
	IUIAutomationSelectionItemPattern* row_selection;
	enum ToggleState toggle_state;
	BOOL flag, same;
	HRESULT hr, stale_focus, stale_invoke;
	int calls, stale_calls, stale_value;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	toolbar = find(client, host, L"Audit Toolbar", TreeScope_Descendants);
	CHECK(toolbar != NULL);
	command = find(client, toolbar, L"Apply", TreeScope_Children);
	pin = find(client, toolbar, L"Pin", TreeScope_Children);
	hidden = find(client, toolbar, L"Export", TreeScope_Children);
	CHECK(command && pin && hidden);
	check_role(toolbar, UIA_ToolBarControlTypeId);
	check_role(command, UIA_ButtonControlTypeId);
	invoke = pattern(command, UIA_InvokePatternId);
	hidden_invoke = pattern(hidden, UIA_InvokePatternId);
	toggle = pattern(pin, UIA_TogglePatternId);
	CHECK(invoke && hidden_invoke && toggle);
	CHECK(!pattern(toolbar, UIA_SelectionPatternId) && !pattern(command, UIA_SelectionItemPatternId));
	CHECK(!pattern(pin, UIA_InvokePatternId) && !pattern(pin, UIA_SelectionItemPatternId));
	mutate(window, REAPPLY);
	HR(IUIAutomationElement_SetFocus(command));
	check_focus(command, TRUE);
	check_focus(toolbar, FALSE);
	CHECK(read_state(window, COMMANDS) == 0);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	CHECK(read_state(window, COMMANDS) == 1 && read_state(window, COMMAND_INDEX) == 0 && read_state(window, COMMAND_VALUE) == 10);
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle, &toggle_state));
	CHECK(toggle_state == ToggleState_Off);
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle, &toggle_state));
	CHECK(toggle_state == ToggleState_On && read_state(window, COMMANDS) == 2 && read_state(window, COMMAND_VALUE) == 20);
	mutate(window, ITEM_DISABLE);
	HR(IUIAutomationElement_get_CurrentIsEnabled(command, &flag));
	CHECK(!flag && !pattern(command, UIA_InvokePatternId));
	CHECK(IUIAutomationElement_SetFocus(command) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	CHECK(read_state(window, COMMANDS) == 2);
	mutate(window, ITEM_ENABLE);
	puts("Toolbar UIA regular: focus, Invoke, Toggle, no SelectionItem, no-op replacement and disabled actions");

	mutate(window, NARROW);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(hidden, &flag));
	CHECK(flag && !pattern(hidden, UIA_InvokePatternId));
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(hidden, &flag));
	CHECK(!flag);
	CHECK(FAILED(IUIAutomationInvokePattern_Invoke(hidden_invoke)) && FAILED(IUIAutomationElement_SetFocus(hidden)));
	CHECK(read_state(window, COMMANDS) == 2);
	more = find(client, toolbar, L"More commands", TreeScope_Children);
	CHECK(more != NULL);
	check_role(more, UIA_ButtonControlTypeId);
	more_invoke = pattern(more, UIA_InvokePatternId);
	CHECK(more_invoke && !pattern(more, UIA_SelectionItemPatternId));
	HR(IUIAutomationElement_SetFocus(more));
	check_focus(more, TRUE);
	check_focus(command, FALSE);
	CHECK(read_state(window, OPENS) == 0);
	HR(IUIAutomationInvokePattern_Invoke(more_invoke));
	CHECK(read_state(window, OPENS) == 1 && read_state(window, FIRST) == 2 && read_state(window, COUNT) == 2);
	CHECK(read_state(window, MENU_OPEN));
	popup = find(client, host, L"Audit Overflow Menu", TreeScope_Descendants);
	CHECK(popup != NULL);
	row = find(client, popup, L"Export", TreeScope_Children);
	disabled = find(client, popup, L"Unavailable", TreeScope_Children);
	CHECK(row && disabled);
	check_role(row, UIA_MenuItemControlTypeId);
	row_invoke = pattern(row, UIA_InvokePatternId);
	disabled_invoke = pattern(disabled, UIA_InvokePatternId);
	row_selection = pattern(row, UIA_SelectionItemPatternId);
	CHECK(row_invoke && row_selection);
	HR(IUIAutomationElement_get_CurrentIsEnabled(disabled, &flag));
	CHECK(!flag);
	if (disabled_invoke) {
		CHECK(IUIAutomationInvokePattern_Invoke(disabled_invoke) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
		IUIAutomationInvokePattern_Release(disabled_invoke);
	}
	CHECK(IUIAutomationElement_SetFocus(disabled) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	HR(IUIAutomationElement_SetFocus(row));
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(row_selection, &flag));
	CHECK(flag);
	hr = IUIAutomationSelectionItemPattern_Select(row_selection);
	printf("Overflow Menu SelectionItem.Select probe: %08lx (Menu provider)\n", (unsigned long)hr);
	CHECK(read_state(window, COMMITS) == 0 && read_state(window, MENU_OPEN));
	hr = IUIAutomationInvokePattern_Invoke(row_invoke);
	CHECK(read_state(window, COMMITS) == 1 && read_state(window, MENU_VALUE) == 30 && !read_state(window, MENU_OPEN));
	printf("Overflow Menu Invoke probe: %08lx (committed value 30)\n", (unsigned long)hr);
	CHECK(SUCCEEDED(hr) || hr == E_INVALIDARG);
	check_focus(more, TRUE);
	mutate(window, BAR_DISABLE);
	CHECK(IUIAutomationInvokePattern_Invoke(more_invoke) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	CHECK(IUIAutomationElement_SetFocus(more) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	mutate(window, BAR_ENABLE);
	mutate(window, NO_HANDLER);
	CHECK(!pattern(more, UIA_InvokePatternId));
	CHECK(IUIAutomationInvokePattern_Invoke(more_invoke) == (HRESULT)UIA_E_NOTSUPPORTED);
	mutate(window, RESTORE_HANDLER);
	mutate(window, WIDE);
	CHECK(!find(client, toolbar, L"More commands", TreeScope_Children));
	CHECK(IUIAutomationInvokePattern_Invoke(more_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationElement_SetFocus(more) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(read_state(window, OPENS) == 1 && read_state(window, COMMANDS) == 2);
	puts("Toolbar UIA overflow: offscreen command blocked, More Focus/Invoke, menu command Invoke and focus restore, disabled/removed More rejected");

	calls = read_state(window, COMMANDS);
	mutate(window, REPLACE);
	replacement = find(client, toolbar, L"Delete", TreeScope_Children);
	CHECK(replacement != NULL);
	replacement_invoke = pattern(replacement, UIA_InvokePatternId);
	CHECK(replacement_invoke != NULL);
	HR(IUIAutomation_CompareElements(client, command, replacement, &same));
	stale_focus = IUIAutomationElement_SetFocus(command);
	stale_invoke = IUIAutomationInvokePattern_Invoke(invoke);
	stale_calls = read_state(window, COMMANDS) - calls;
	stale_value = read_state(window, COMMAND_VALUE);
	printf("Toolbar UIA replacement: same=%d old-focus=%08lx old-invoke=%08lx callbacks=%d last-value=%d\n",
		!!same, (unsigned long)stale_focus, (unsigned long)stale_invoke, stale_calls, stale_value);
	HR(IUIAutomationElement_SetFocus(replacement));
	check_focus(replacement, TRUE);
	HR(IUIAutomationInvokePattern_Invoke(replacement_invoke));
	CHECK(read_state(window, COMMANDS) == calls + stale_calls + 1 && read_state(window, COMMAND_INDEX) == 0 &&
		read_state(window, COMMAND_VALUE) == 99);

	IUIAutomationInvokePattern_Release(replacement_invoke);
	IUIAutomationSelectionItemPattern_Release(row_selection);
	IUIAutomationInvokePattern_Release(row_invoke);
	IUIAutomationInvokePattern_Release(more_invoke);
	IUIAutomationInvokePattern_Release(hidden_invoke);
	IUIAutomationTogglePattern_Release(toggle);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationElement_Release(replacement);
	IUIAutomationElement_Release(disabled);
	IUIAutomationElement_Release(row);
	IUIAutomationElement_Release(popup);
	IUIAutomationElement_Release(more);
	IUIAutomationElement_Release(hidden);
	IUIAutomationElement_Release(pin);
	IUIAutomationElement_Release(command);
	IUIAutomationElement_Release(toolbar);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	if (!same && stale_focus == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE &&
		stale_invoke == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && !stale_calls) return 0;
	if (same && stale_focus == S_OK && stale_invoke == S_OK && stale_calls == 1 && stale_value == 99) return 2;
	return 1;
}

int main(void)
{
	WNDCLASSW wc = {0};
	HWND window;
	HANDLE thread;
	DWORD started, result;
	MSG message;
	xui_test_proxy_state_t proxy;
	xui_widget root = NULL;

	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	wc.lpfnWndProc = window_proc;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"XUI.Toolbar.UIA.Probe";
	CHECK(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"Toolbar accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 430, 270, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	CHECK(xuiSetViewportSize(context, 390, 200) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK);
	CHECK(xuiSetRootWidget(context, root) == XUI_OK && xuiToolbarCreate(context, &bar, NULL) == XUI_OK);
	CHECK(xuiWidgetAddChild(root, bar) == XUI_OK && xuiWidgetSetAccessibleName(bar, "Audit Toolbar") == XUI_OK);
	CHECK(xuiToolbarSetItems(bar, items, sizeof(items) / sizeof(items[0])) == XUI_OK);
	CHECK(xuiToolbarSetSelect(bar, select_command, NULL) == XUI_OK && xuiToolbarSetOverflow(bar, 1, 24, open_more, NULL) == XUI_OK);
	CHECK(xuiMenuCreate(context, &menu, NULL) == XUI_OK && xuiWidgetSetAccessibleName(menu, "Audit Overflow Menu") == XUI_OK);
	CHECK(xuiMenuSetSelect(menu, select_menu, NULL) == XUI_OK);
	mutate(window, WIDE);
	CHECK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 390, 200}) == XUI_OK);
	ShowWindow(window, SW_SHOWNOACTIVATE);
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
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return (int)result;
}
