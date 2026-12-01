#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Tabs UIA line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) REQUIRE(SUCCEEDED(c))
#define OK(c) REQUIRE((c) == XUI_OK)
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "Tabs UIA line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

enum { AUDIT_LAYOUT = WM_APP + 1, AUDIT_REMOVE, AUDIT_SHRINK, AUDIT_GROW,
	AUDIT_ARM_FOCUS, AUDIT_FOCUS_PAGE, AUDIT_SELECTED, AUDIT_ENABLE, AUDIT_ARM_SCROLL, AUDIT_DESTROY };
static xui_context context;
static xui_widget tabs, external, content[5];
static int checks, failures, remove_on_focus = -1;

static int sync_ime(xui_proxy proxy, int enabled)
{
	(void)proxy;
	(void)enabled;
	if (remove_on_focus >= 0 && xuiGetFocusWidget(context) == tabs) {
		int index = remove_on_focus;
		remove_on_focus = -1;
		OK(xuiTabsRemovePage(tabs, index));
	}
	return XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	static const char* items[] = {"Bravo", "Charlie"};
	static const int disabled[] = {1, 1, 0, 1, 1};
	switch (message) {
	case AUDIT_LAYOUT:
		OK(xuiLayout(context));
		if (wp) {
			xui_rect_t tab = xuiTabsGetTabRect(tabs, 4), bar = xuiTabsGetTabBarRect(tabs);
			printf("Tabs UIA scroll: offset %.0f, max %.0f, bar (%d,%d %dx%d), Echo (%d,%d %dx%d)\n",
				(double)xuiTabsGetScroll(tabs), (double)xuiTabsGetMaxScroll(tabs),
				bar.fX, bar.fY, bar.fW, bar.fH, tab.fX, tab.fY, tab.fW, tab.fH);
		}
		return 0;
	case AUDIT_REMOVE: OK(xuiTabsRemovePage(tabs, (int)wp)); return 0;
	case AUDIT_SHRINK: OK(xuiTabsSetItems(tabs, items, 2)); return 0;
	case AUDIT_GROW: OK(xuiTabsAddPage(tabs, "Replacement", NULL)); return 0;
	case AUDIT_ARM_FOCUS:
		OK(xuiSetFocusWidget(context, external));
		remove_on_focus = (int)wp;
		return 0;
	case AUDIT_FOCUS_PAGE: OK(xuiSetFocusWidget(context, content[wp])); return 0;
	case AUDIT_SELECTED: return xuiTabsGetSelected(tabs);
	case AUDIT_ENABLE: OK(xuiTabsSetEnabledItems(tabs, wp ? NULL : disabled, 5)); return 0;
	case AUDIT_ARM_SCROLL: OK(xuiTabsSetSelected(tabs, 0)); return 0;
	case AUDIT_DESTROY: xuiWidgetDestroy(tabs); tabs = NULL; return 0;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* root, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {0};
	value.vt = VT_BSTR;
	value.bstrVal = SysAllocString(name);
	REQUIRE(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(root, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	return element;
}

static void check_content(IUIAutomation* client, IUIAutomationElement* tree, const wchar_t* title, BOOL visible)
{
	IUIAutomationElement* element = find_named(client, tree, title);
	CHECK((element != NULL) == visible);
	if (element) IUIAutomationElement_Release(element);
}

static IUIAutomationSelectionItemPattern* selection_item(IUIAutomationElement* element)
{
	IUIAutomationSelectionItemPattern* pattern = NULL;
	REQUIRE(element != NULL);
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_SelectionItemPatternId, (IUnknown**)&pattern));
	REQUIRE(pattern != NULL);
	return pattern;
}

static void check_name(IUIAutomationElement* element, const wchar_t* name)
{
	BSTR result = NULL;
	HRESULT hr = IUIAutomationElement_get_CurrentName(element, &result);
	if (name) CHECK(SUCCEEDED(hr) && result && wcscmp(result, name) == 0);
	else CHECK(hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	SysFreeString(result);
}

static void check_selection(IUIAutomation* client, IUIAutomationSelectionPattern* selection, IUIAutomationElement* expected)
{
	IUIAutomationElementArray* array = NULL;
	IUIAutomationElement* actual = NULL;
	BOOL same = FALSE;
	int length = 0;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	REQUIRE(array != NULL);
	HR(IUIAutomationElementArray_get_Length(array, &length));
	CHECK(length == 1);
	if (length == 1) {
		HR(IUIAutomationElementArray_GetElement(array, 0, &actual));
		HR(IUIAutomation_CompareElements(client, actual, expected, &same));
		CHECK(same);
		IUIAutomationElement_Release(actual);
	}
	IUIAutomationElementArray_Release(array);
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	const wchar_t* names[] = {L"Alpha", L"Bravo", L"Charlie", L"Delta", L"Echo"};
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *control, *page[5], *focused = NULL, *replacement, *retired;
	IUIAutomationSelectionPattern* selection = NULL;
	IUIAutomationSelectionItemPattern *item[5], *replacement_item, *retired_item;
	IUIAutomationScrollItemPattern* scroll_item = NULL;
	BOOL flag = FALSE;
	HRESULT result;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	REQUIRE(host != NULL);
	control = find_named(client, host, L"Audit Tabs");
	REQUIRE(control != NULL);
	HR(IUIAutomationElement_GetCurrentPattern(control, UIA_SelectionPatternId, (IUnknown**)&selection));
	REQUIRE(selection != NULL);
	HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection, &flag));
	CHECK(flag);
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &flag));
	CHECK(!flag);
	for (int i = 0; i < 5; ++i) {
		page[i] = find_named(client, control, names[i]);
		item[i] = selection_item(page[i]);
	}
	check_selection(client, selection, page[0]);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(page[4], &flag));
	CHECK(flag);
	HR(IUIAutomationElement_GetCurrentPattern(page[4], UIA_ScrollItemPatternId, (IUnknown**)&scroll_item));
	REQUIRE(scroll_item != NULL);
	SendMessageW(window, AUDIT_ARM_SCROLL, 0, 0);
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll_item));
	IUIAutomationScrollItemPattern_Release(scroll_item);
	SendMessageW(window, AUDIT_LAYOUT, 1, 0);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(page[4], &flag));
	CHECK(!flag);
	check_selection(client, selection, page[0]);
	check_content(client, control, L"Alpha content", TRUE);
	check_content(client, control, L"Bravo content", FALSE);
	HR(IUIAutomationSelectionItemPattern_Select(item[1]));
	SendMessageW(window, AUDIT_LAYOUT, 0, 0);
	check_selection(client, selection, page[1]);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(page[1], &flag));
	CHECK(flag);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(control, &flag));
	CHECK(!flag);
	SendMessageW(window, AUDIT_ENABLE, 0, 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(item[2]) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	check_selection(client, selection, page[1]);
	SendMessageW(window, AUDIT_ENABLE, 1, 0);
	check_content(client, control, L"Alpha content", FALSE);
	check_content(client, control, L"Bravo content", TRUE);
	SendMessageW(window, AUDIT_FOCUS_PAGE, 1, 0);
	focused = find_named(client, control, L"Bravo content");
	CHECK(focused != NULL);
	if (focused) {
		HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(focused, &flag));
		CHECK(flag);
		IUIAutomationElement_Release(focused);
	}

	SendMessageW(window, AUDIT_REMOVE, 0, 0);
	SendMessageW(window, AUDIT_LAYOUT, 0, 0);
	check_name(page[0], NULL);
	check_name(page[1], L"Bravo");
	CHECK(IUIAutomationSelectionItemPattern_Select(item[0]) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	replacement = find_named(client, control, L"Bravo");
	REQUIRE(replacement != NULL);
	check_selection(client, selection, replacement);
	HR(IUIAutomation_CompareElements(client, replacement, page[1], &flag));
	CHECK(flag);
	IUIAutomationElement_Release(replacement);

	retired = find_named(client, control, L"Delta");
	retired_item = selection_item(retired);
	SendMessageW(window, AUDIT_SHRINK, 0, 0);
	check_name(retired, NULL);
	SendMessageW(window, AUDIT_GROW, 0, 0);
	SendMessageW(window, AUDIT_LAYOUT, 0, 0);
	check_name(retired, NULL);
	CHECK(IUIAutomationSelectionItemPattern_Select(retired_item) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	IUIAutomationSelectionItemPattern_Release(retired_item);
	IUIAutomationElement_Release(retired);

	replacement = find_named(client, control, L"Replacement");
	replacement_item = selection_item(replacement);
	SendMessageW(window, AUDIT_ARM_FOCUS, 0, 0);
	result = IUIAutomationSelectionItemPattern_Select(replacement_item);
	CHECK(SUCCEEDED(result));
	CHECK(SendMessageW(window, AUDIT_SELECTED, 0, 0) == 1);
	SendMessageW(window, AUDIT_LAYOUT, 0, 0);
	check_name(replacement, L"Replacement");
	check_selection(client, selection, replacement);
	SendMessageW(window, AUDIT_ARM_FOCUS, 1, 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(replacement_item) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(SendMessageW(window, AUDIT_SELECTED, 0, 0) == 0);
	SendMessageW(window, AUDIT_DESTROY, 0, 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(replacement_item) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);

	IUIAutomationSelectionItemPattern_Release(replacement_item);
	IUIAutomationElement_Release(replacement);
	for (int i = 0; i < 5; ++i) {
		IUIAutomationSelectionItemPattern_Release(item[i]);
		IUIAutomationElement_Release(page[i]);
	}
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationElement_Release(control);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(void)
{
	static const char* titles[] = {"Alpha", "Bravo", "Charlie", "Delta", "Echo"};
	static const char* markers[] = {"Alpha content", "Bravo content", "Charlie content", "Delta content", "Echo content"};
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.Tabs.UIA.Probe"};
	xui_tabs_desc_t desc = {.iSize = sizeof(desc), .arrItems = titles, .iItemCount = 5, .iSelected = 0,
		.bScrollable = 1, .fTabWidth = 105};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	HWND window;
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	WCHAR desktop_name[64];
	HANDLE thread;
	MSG message;
	DWORD started, result;

	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-Tabs-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop != NULL && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"Tabs accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 520, 300, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window != NULL);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	xuiTestProxyInit(&proxy);
	proxy.tProxy.imeSetEnabled = sync_ime;
	OK(xuiCreate(&context)); OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, 480, 245)); OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root)); OK(xuiTabsCreate(context, &tabs, &desc));
	OK(xuiWidgetAddChild(root, tabs)); OK(xuiWidgetSetRect(tabs, (xui_rect_t){14, 18, 380, 164}));
	OK(xuiWidgetSetAccessibleName(tabs, "Audit Tabs"));
	OK(xuiButtonCreate(context, &external, NULL)); OK(xuiWidgetAddChild(root, external));
	OK(xuiWidgetSetRect(external, (xui_rect_t){14, 196, 140, 30}));
	for (int i = 0; i < 5; ++i) {
		OK(xuiButtonCreate(context, &content[i], NULL));
		OK(xuiWidgetSetAccessibleName(content[i], markers[i]));
		OK(xuiWidgetSetRect(content[i], (xui_rect_t){8, 8, 140, 28}));
		OK(xuiTabsAddPageChild(tabs, i, content[i]));
	}
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 480, 245}));
	started = GetTickCount();
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	REQUIRE(thread != NULL);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		REQUIRE(GetTickCount() - started < 20000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeThread(thread, &result) && result == 0);
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Tabs UIA: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
