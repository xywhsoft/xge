/* Exercise the registered provider through a Windows UI Automation client. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "StatusBar UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "StatusBar UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr, #c); ExitProcess(1); } } while (0)

enum { STATUSBAR_SELECTED = WM_APP + 1 };
static int iSelectedIndex = -1;
static int iSelectedValue;

static void select_item(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	(void)pWidget;
	(void)pUser;
	iSelectedIndex = iIndex;
	iSelectedValue = iValue;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if ( message == STATUSBAR_SELECTED ) return wp ? iSelectedIndex : iSelectedValue;
	return DefWindowProcW(window, message, wp, lp);
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	const wchar_t* expected[] = {L"Left", L"Left second", L"Center", L"Right"};
	IUIAutomation* client = NULL;
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement *host = NULL, *bar = NULL, *edge = NULL, *extra = NULL;
	IUIAutomationElement* items[4] = {0};
	IUIAutomationInvokePattern* invoke = NULL;
	BSTR names[4] = {0};
	RECT bounds[4] = {0};
	VARIANT name;
	BOOL same;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	VariantInit(&name);
	name.vt = VT_BSTR;
	name.bstrVal = SysAllocString(L"Audit StatusBar");
	CHECK(name.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, name, &condition));
	VariantClear(&name);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &bar));
	CHECK(bar != NULL);
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, bar, &items[0]));
	for ( int i = 0; i < 4; i++ ) {
		CHECK(items[i] != NULL);
		HR(IUIAutomationElement_get_CurrentName(items[i], &names[i]));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(items[i], &bounds[i]));
		CHECK(names[i] != NULL && bounds[i].right > bounds[i].left);
		if ( i < 3 ) HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, items[i], &items[i + 1]));
	}
	printf("StatusBar UIA child order: %ls, %ls, %ls, %ls\n", names[0], names[1], names[2], names[3]);
	for ( int i = 0; i < 4; i++ ) {
		CHECK(wcscmp(names[i], expected[i]) == 0);
		CHECK(i == 0 || bounds[i - 1].right <= bounds[i].left);
		SysFreeString(names[i]);
	}
	HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, items[3], &extra));
	CHECK(extra == NULL);
	HR(IUIAutomationTreeWalker_GetLastChildElement(walker, bar, &edge));
	CHECK(edge != NULL);
	HR(IUIAutomation_CompareElements(client, edge, items[3], &same));
	CHECK(same);
	IUIAutomationElement_Release(edge);
	edge = NULL;
	HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, items[3], &edge));
	CHECK(edge != NULL);
	HR(IUIAutomation_CompareElements(client, edge, items[2], &same));
	CHECK(same);
	IUIAutomationElement_Release(edge);
	HR(IUIAutomationElement_GetCurrentPattern(items[1], UIA_InvokePatternId, (IUnknown**)&invoke));
	CHECK(invoke != NULL);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	CHECK(SendMessageW(window, STATUSBAR_SELECTED, 1, 0) == 4 &&
		SendMessageW(window, STATUSBAR_SELECTED, 0, 0) == 40);

	IUIAutomationInvokePattern_Release(invoke);
	for ( int i = 0; i < 4; i++ ) IUIAutomationElement_Release(items[i]);
	IUIAutomationElement_Release(bar);
	IUIAutomationCondition_Release(condition);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(void)
{
	WNDCLASSW wc = {0};
	HWND window;
	HANDLE thread;
	DWORD started, result;
	MSG message;
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	xui_widget root = NULL, bar = NULL;

	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	wc.lpfnWndProc = window_proc;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"XUI.StatusBar.UIA.Probe";
	CHECK(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"StatusBar accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 400, 245, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(context, 360, 180) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK && xuiStatusBarCreate(context, &bar, NULL) == XUI_OK &&
		xuiWidgetAddChild(root, bar) == XUI_OK && xuiWidgetSetRect(bar, (xui_rect_t){20, 80, 300, 28}) == XUI_OK &&
		xuiWidgetSetAccessibleName(bar, "Audit StatusBar") == XUI_OK && xuiStatusBarSetSelect(bar, select_item, NULL) == XUI_OK);
	CHECK(xuiStatusBarAddText(bar, XUI_STATUSBAR_SECTION_RIGHT, "Right", 54, 1, 30) == 0 &&
		xuiStatusBarAddText(bar, XUI_STATUSBAR_SECTION_LEFT, "Left", 44, 1, 10) == 1 &&
		xuiStatusBarAddText(bar, XUI_STATUSBAR_SECTION_CENTER, "Center", 70, 1, 20) == 2 &&
		xuiStatusBarAddSpacer(bar, XUI_STATUSBAR_SECTION_LEFT, 8) == 3 &&
		xuiStatusBarAddText(bar, XUI_STATUSBAR_SECTION_LEFT, "Left second", 60, 1, 40) == 4 && xuiLayout(context) == XUI_OK);
	CHECK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 360, 180}) == XUI_OK);
	started = GetTickCount();
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	CHECK(thread != NULL);
	while ( WaitForSingleObject(thread, 0) == WAIT_TIMEOUT ) {
		CHECK(GetTickCount() - started < 20000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while ( PeekMessageW(&message, NULL, 0, 0, PM_REMOVE) ) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result) && result == 0);
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	puts("StatusBar UIA sibling order and Invoke passed");
	return 0;
}
