/* Hold real UIA elements and patterns across MenuBar edits. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "MenuBar UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "MenuBar UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)

enum { READY = WM_APP + 1, MUTATE, READ_STATE };
enum { UNCHANGED, DISABLE, APPEND, REPLACE, CLEAR_REPOPULATE, INSTALL_POPUP, RETARGET_POPUP };
enum { CALLS, VALUE, INDEX, HOVER, ORIGINAL_OPEN, REPLACEMENT_OPEN };

static xui_context context;
static xui_widget bar, original_menu, replacement_menu;
static int calls, value, index;
static const xui_menubar_item_t initial[] = {
	{.sText = "&Export", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 10},
	{.sText = "&Help", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 20}
};
static const xui_menubar_item_t revised[] = {
	{.sText = "&Delete draft", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 30},
	{.sText = "&Help", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 20},
	{.sText = "&About", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 40}
};

static void on_select(xui_widget widget, int item, int selected, void* user)
{
	CHECK(widget == bar && user == NULL);
	++calls;
	index = item;
	value = selected;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == READY) return 1;
	if (message == MUTATE) {
		switch (wp) {
		case UNCHANGED: CHECK(xuiMenuBarSetItems(bar, initial, 2) == XUI_OK); break;
		case DISABLE: {
			xui_menubar_item_t titles[] = {initial[0], initial[1]};
			titles[0].iState = 0;
			titles[0].iMnemonic = 'X';
			CHECK(xuiMenuBarSetItems(bar, titles, 2) == XUI_OK);
			break;
		}
		case APPEND: CHECK(xuiMenuBarAddItem(bar, "&About", NULL, 40) == XUI_OK); break;
		case CLEAR_REPOPULATE: CHECK(xuiMenuBarClear(bar) == XUI_OK); /* fall through */
		case REPLACE: CHECK(xuiMenuBarSetItems(bar, revised, 3) == XUI_OK); break;
		case INSTALL_POPUP: {
			const xui_menubar_item_t title = {.sText = "&Options", .pMenu = original_menu,
				.iState = XUI_MENUBAR_ITEM_ENABLED};
			CHECK(xuiMenuBarSetItems(bar, &title, 1) == XUI_OK);
			break;
		}
		case RETARGET_POPUP: CHECK(xuiMenuBarSetItemMenu(bar, 0, replacement_menu) == XUI_OK); break;
		default: CHECK(0);
		}
		CHECK(xuiLayout(context) == XUI_OK);
		return 1;
	}
	if (message == READ_STATE) {
		switch (wp) {
		case CALLS: return calls;
		case VALUE: return value;
		case INDEX: return index;
		case HOVER: return xuiMenuBarGetHoverIndex(bar);
		case ORIGINAL_OPEN: return xuiMenuIsOpen(original_menu);
		case REPLACEMENT_OPEN: return xuiMenuIsOpen(replacement_menu);
		}
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* parent,
	const wchar_t* name, enum TreeScope scope)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT property = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	CHECK(property.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, property, &condition));
	VariantClear(&property);
	HR(IUIAutomationElement_FindFirst(parent, scope, condition, &result));
	IUIAutomationCondition_Release(condition);
	CHECK(result != NULL);
	return result;
}

static IUIAutomationElement* connect_host(IUIAutomation* client, HWND window)
{
	for (int attempt = 1; ; ++attempt) {
		DWORD_PTR ready = 0;
		IUIAutomationElement* host = NULL;
		CHECK(SendMessageTimeoutW(window, READY, 0, 0, SMTO_ABORTIFHUNG, 5000, &ready) && ready == 1);
		HRESULT hr = IUIAutomation_ElementFromHandle(client, window, &host);
		if (SUCCEEDED(hr)) {
			CHECK(host != NULL);
			return host;
		}
		if (host) IUIAutomationElement_Release(host);
		fprintf(stderr, "MenuBar UIA: ElementFromHandle attempt %d: HRESULT %08lx\n", attempt, (unsigned long)hr);
		if (hr != E_FAIL || attempt == 3) ExitProcess(1);
		Sleep(50);
	}
}

static IUIAutomationInvokePattern* invoke_pattern(IUIAutomationElement* element)
{
	IUIAutomationInvokePattern* pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_InvokePatternId, (IUnknown**)&pattern));
	CHECK(pattern != NULL);
	return pattern;
}

static void check_selection(HWND window, int expected_calls, int expected_index, int expected_value)
{
	CHECK(SendMessageW(window, READ_STATE, CALLS, 0) == expected_calls);
	CHECK(SendMessageW(window, READ_STATE, INDEX, 0) == expected_index);
	CHECK(SendMessageW(window, READ_STATE, VALUE, 0) == expected_value);
}

static int check_popup_retarget(HWND window, IUIAutomation* client, IUIAutomationElement* menubar)
{
	IUIAutomationElement* title;
	IUIAutomationExpandCollapsePattern* pattern = NULL;
	CHECK(SendMessageW(window, MUTATE, INSTALL_POPUP, 0) == 1);
	title = find(client, menubar, L"Options", TreeScope_Children);
	HR(IUIAutomationElement_GetCurrentPattern(title, UIA_ExpandCollapsePatternId, (IUnknown**)&pattern));
	CHECK(pattern != NULL);
	HR(IUIAutomationExpandCollapsePattern_Expand(pattern));
	CHECK(SendMessageW(window, READ_STATE, ORIGINAL_OPEN, 0));
	HR(IUIAutomationExpandCollapsePattern_Collapse(pattern));
	CHECK(!SendMessageW(window, READ_STATE, ORIGINAL_OPEN, 0));
	CHECK(SendMessageW(window, MUTATE, RETARGET_POPUP, 0) == 1);
	HRESULT hr = IUIAutomationExpandCollapsePattern_Expand(pattern);
	IUIAutomationExpandCollapsePattern_Release(pattern);
	IUIAutomationElement_Release(title);
	if (hr == S_OK) {
		CHECK(SendMessageW(window, READ_STATE, REPLACEMENT_OPEN, 0));
		puts("MenuBar UIA: retained Options Expand opened its replacement submenu");
		return 2;
	}
	CHECK(hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(!SendMessageW(window, READ_STATE, REPLACEMENT_OPEN, 0));
	title = find(client, menubar, L"Options", TreeScope_Children);
	pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(title, UIA_ExpandCollapsePatternId, (IUnknown**)&pattern));
	CHECK(pattern != NULL);
	HR(IUIAutomationExpandCollapsePattern_Expand(pattern));
	CHECK(SendMessageW(window, READ_STATE, REPLACEMENT_OPEN, 0));
	HR(IUIAutomationExpandCollapsePattern_Collapse(pattern));
	CHECK(!SendMessageW(window, READ_STATE, REPLACEMENT_OPEN, 0));
	IUIAutomationExpandCollapsePattern_Release(pattern);
	IUIAutomationElement_Release(title);
	puts("MenuBar UIA: submenu retarget retired old Expand; fresh Expand and Collapse work");
	return 0;
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host, *menubar, *old, *help, *other, *replacement;
	IUIAutomationInvokePattern *old_invoke, *help_invoke, *new_invoke;
	BSTR name = NULL;
	BOOL enabled, same = FALSE;
	DWORD result = 0;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	host = connect_host(client, window);
	menubar = find(client, host, L"MenuBar identity probe", TreeScope_Descendants);
	old = find(client, menubar, L"Export", TreeScope_Children);
	help = find(client, menubar, L"Help", TreeScope_Children);
	old_invoke = invoke_pattern(old);
	help_invoke = invoke_pattern(help);

	CHECK(SendMessageW(window, MUTATE, UNCHANGED, 0) == 1);
	HR(IUIAutomationInvokePattern_Invoke(old_invoke));
	check_selection(window, 1, 0, 10);
	CHECK(SendMessageW(window, MUTATE, DISABLE, 0) == 1);
	HR(IUIAutomationElement_get_CurrentIsEnabled(old, &enabled));
	CHECK(!enabled);
	CHECK(SendMessageW(window, MUTATE, UNCHANGED, 0) == 1);
	HR(IUIAutomationElement_get_CurrentIsEnabled(old, &enabled));
	CHECK(enabled);
	CHECK(SendMessageW(window, MUTATE, APPEND, 0) == 1);
	other = find(client, menubar, L"About", TreeScope_Children);
	IUIAutomationElement_Release(other);
	HR(IUIAutomationInvokePattern_Invoke(old_invoke));
	check_selection(window, 2, 0, 10);

	CHECK(SendMessageW(window, MUTATE, REPLACE, 0) == 1);
	replacement = find(client, menubar, L"Delete draft", TreeScope_Children);
	HRESULT name_hr = IUIAutomationElement_get_CurrentName(old, &name);
	HRESULT stale_hr = IUIAutomationInvokePattern_Invoke(old_invoke);
	if (stale_hr == S_OK) {
		check_selection(window, 3, 0, 30);
		CHECK(name_hr == S_OK && name != NULL && wcscmp(name, L"Delete draft") == 0);
		puts("MenuBar UIA: retained Export element read Delete draft and its retained Invoke ran value=30");
		result = 2;
	} else {
		CHECK(name_hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && stale_hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		CHECK(IUIAutomationElement_SetFocus(old) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		CHECK(SendMessageW(window, READ_STATE, HOVER, 0) == -1);
		check_selection(window, 2, 0, 10);
		other = find(client, menubar, L"Help", TreeScope_Children);
		HR(IUIAutomation_CompareElements(client, help, other, &same));
		CHECK(same);
		IUIAutomationElement_Release(other);
		HR(IUIAutomationInvokePattern_Invoke(help_invoke));
		check_selection(window, 3, 1, 20);
		new_invoke = invoke_pattern(replacement);
		HR(IUIAutomationInvokePattern_Invoke(new_invoke));
		check_selection(window, 4, 0, 30);
		CHECK(SendMessageW(window, MUTATE, CLEAR_REPOPULATE, 0) == 1);
		CHECK(IUIAutomationInvokePattern_Invoke(new_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		CHECK(IUIAutomationInvokePattern_Invoke(help_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		check_selection(window, 4, 0, 30);
		IUIAutomationInvokePattern_Release(new_invoke);
		other = find(client, menubar, L"Delete draft", TreeScope_Children);
		new_invoke = invoke_pattern(other);
		HR(IUIAutomationInvokePattern_Invoke(new_invoke));
		check_selection(window, 5, 0, 30);
		IUIAutomationInvokePattern_Release(new_invoke);
		IUIAutomationElement_Release(other);
		puts("MenuBar UIA: no-op, state/mnemonic edit, append and unchanged sibling kept identity");
		puts("MenuBar UIA: replacement and clear retired old elements; fresh Invoke works");
	}
	SysFreeString(name);
	IUIAutomationElement_Release(replacement);
	IUIAutomationInvokePattern_Release(help_invoke);
	IUIAutomationInvokePattern_Release(old_invoke);
	IUIAutomationElement_Release(help);
	IUIAutomationElement_Release(old);
	result |= (DWORD)check_popup_retarget(window, client, menubar);
	IUIAutomationElement_Release(menubar);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return result;
}

int main(void)
{
	const xui_menu_item_t menu_item = {.sText = "Example command", .iType = XUI_MENU_ITEM_NORMAL,
		.iState = XUI_MENU_ITEM_ENABLED};
	WNDCLASSW wc = {0};
	HWND window;
	HANDLE thread;
	DWORD started, result;
	MSG message;
	xui_test_proxy_state_t proxy;
	xui_widget root = NULL;
	int offscreen = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 32;

	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	wc.lpfnWndProc = window_proc;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"XUI.MenuBar.UIA.Probe";
	CHECK(RegisterClassW(&wc));
	window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"MenuBar UIA probe",
		WS_POPUP, offscreen, 0, 420, 240, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	CHECK(xuiSetViewportSize(context, 420, 240) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK);
	CHECK(xuiSetRootWidget(context, root) == XUI_OK && xuiMenuBarCreate(context, &bar, NULL) == XUI_OK);
	CHECK(xuiWidgetAddChild(root, bar) == XUI_OK && xuiWidgetSetAccessibleName(bar, "MenuBar identity probe") == XUI_OK);
	CHECK(xuiWidgetSetRect(bar, (xui_rect_t){0, 0, 420, 28}) == XUI_OK);
	CHECK(xuiMenuBarSetItems(bar, initial, 2) == XUI_OK && xuiMenuBarSetSelect(bar, on_select, NULL) == XUI_OK);
	CHECK(xuiMenuCreate(context, &original_menu, NULL) == XUI_OK && xuiMenuSetItems(original_menu, &menu_item, 1) == XUI_OK);
	CHECK(xuiMenuCreate(context, &replacement_menu, NULL) == XUI_OK && xuiMenuSetItems(replacement_menu, &menu_item, 1) == XUI_OK);
	CHECK(xuiLayout(context) == XUI_OK);
	CHECK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 420, 240}) == XUI_OK);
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
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return (int)result;
}
