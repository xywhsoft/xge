/* Read a live MsgTip through the Windows UI Automation client. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "MsgTip UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "MsgTip UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)
#define EXPECT(c) do { ++checks; if (!(c)) { fprintf(stderr, "MsgTip UIA line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

enum { WIDTH = 420, HEIGHT = 240 };
enum { PROBE_READY = WM_APP + 1, PROBE_MUTATE, PROBE_BOUNDS };
enum { SHOW, SET_TEXT, REPLACE, CLICK, SHOW_TIMED, EXPIRE };
static xui_context context;
static xui_widget invoker;
static xui_msgtip tip;
static int checks, failures;

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == PROBE_READY) return 1;
	if (message == PROBE_BOUNDS) {
		xui_rect_t box = xuiWidgetGetWorldRect(xuiMsgTipGetWidget(tip));
		POINT origin = {0};
		CHECK(ClientToScreen(window, &origin));
		*(RECT*)lp = (RECT){origin.x + (LONG)box.fX, origin.y + (LONG)box.fY,
			origin.x + (LONG)(box.fX + box.fW), origin.y + (LONG)(box.fY + box.fH)};
		return 1;
	}
	if (message == PROBE_MUTATE) {
		int status = XUI_ERROR_INVALID_ARGUMENT;
		switch (wp) {
		case SHOW: status = xuiMsgTipShow(tip, XUI_MSGTIP_ICON_INFO, "First notice", 0); break;
		case SET_TEXT: status = xuiMsgTipSetText(tip, "Updated notice with more words"); break;
		case REPLACE: status = xuiMsgTipShow(tip, XUI_MSGTIP_ICON_INFO, "Replacement notice", 0); break;
		case CLICK: {
			xui_rect_t box = xuiWidgetGetWorldRect(xuiMsgTipGetWidget(tip));
			float x = box.fX + box.fW / 2, y = box.fY + box.fH / 2;
			status = xuiInputPointerMove(context, x, y, 0);
			if (status == XUI_OK) status = xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
			if (status == XUI_OK) status = xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0);
			if (status == XUI_OK) status = xuiDispatchPendingEvents(context);
			CHECK(status == XUI_OK && !xuiMsgTipIsOpen(tip) && xuiMsgTipGetCloseCount(tip) == 1);
			break;
		}
		case SHOW_TIMED:
			status = xuiSetFocusWidget(context, invoker);
			if (status == XUI_OK) status = xuiMsgTipShow(tip, XUI_MSGTIP_ICON_INFO, "Timed notice", 0.25f);
			break;
		case EXPIRE:
			status = xuiUpdate(context, 0.5f);
			CHECK(status == XUI_OK && !xuiMsgTipIsOpen(tip) && xuiMsgTipGetExpireCount(tip) == 1 &&
				xuiMsgTipGetCloseCount(tip) == 1);
			break;
		}
		CHECK(status == XUI_OK);
		if (wp == CLICK) {
			printf("MsgTip pointer dismissal: invoker focus retained=%d\n", xuiGetFocusWidget(context) == invoker);
			EXPECT(xuiGetFocusWidget(context) == invoker);
			CHECK(xuiInputText(context, 'x') == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
			const char* text = xuiInputGetText(invoker);
			EXPECT(text && text[0] == 'x' && text[1] == '\0');
		} else {
			CHECK(xuiGetFocusWidget(context) == invoker);
		}
		if (wp != CLICK && wp != EXPIRE) {
			xui_widget widget = xuiMsgTipGetWidget(tip);
			CHECK(xuiMsgTipIsOpen(tip) && xuiRenderPrepare(context) == XUI_OK);
			xui_surface cache = xuiWidgetGetCacheSurface(widget, xuiWidgetGetStateId(widget));
			CHECK(cache && xuiTestSurfaceGetTextDrawCount(cache) > 0);
		}
		return 1;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* connect_host(IUIAutomation* client, HWND window)
{
	for (int attempt = 1; ; ++attempt) {
		DWORD_PTR ready = 0;
		IUIAutomationElement* host = NULL;
		CHECK(SendMessageTimeoutW(window, PROBE_READY, 0, 0, SMTO_ABORTIFHUNG, 5000, &ready) && ready == 1);
		HRESULT hr = IUIAutomation_ElementFromHandle(client, window, &host);
		if (SUCCEEDED(hr)) {
			CHECK(host != NULL);
			return host;
		}
		if (host) IUIAutomationElement_Release(host);
		fprintf(stderr, "MsgTip UIA: ElementFromHandle startup attempt %d: HRESULT %08lx\n", attempt, (unsigned long)hr);
		if (hr != E_FAIL || attempt == 3) ExitProcess(1);
		Sleep(50);
	}
}

static IUIAutomationElement* find_tip(IUIAutomationElement* host, IUIAutomationCondition* marker)
{
	IUIAutomationElement* found = NULL;
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, marker, &found));
	return found;
}

static void check_tip(HWND window, IUIAutomationElement* element, const wchar_t* expected)
{
	BSTR name = NULL;
	CONTROLTYPEID role;
	BOOL focused, focusable, offscreen;
	RECT actual = {0}, wanted = {0};
	IUnknown* invoke = NULL;
	HR(IUIAutomationElement_get_CurrentName(element, &name));
	HR(IUIAutomationElement_get_CurrentControlType(element, &role));
	printf("MsgTip UIA name='%ls' type=%ld (expected '%ls')\n", name ? name : L"", (long)role, expected);
	EXPECT(name && wcscmp(name, expected) == 0);
	EXPECT(role == UIA_TextControlTypeId);
	SysFreeString(name);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(element, &focusable));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &offscreen));
	CHECK(!focused && !focusable && !offscreen);
	HRESULT hr = IUIAutomationElement_GetCurrentPattern(element, UIA_InvokePatternId, &invoke);
	CHECK((SUCCEEDED(hr) || hr == (HRESULT)UIA_E_NOTSUPPORTED) && !invoke);
	CHECK(SendMessageW(window, PROBE_BOUNDS, 0, (LPARAM)&wanted) == 1);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, &actual));
	CHECK(actual.right > actual.left && actual.bottom > actual.top && EqualRect(&actual, &wanted));
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationCondition* marker = NULL;
	IUIAutomationElement *host, *element;
	VARIANT property = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"MsgTip audit marker")};
	CHECK(property.bstrVal != NULL);
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	host = connect_host(client, window);
	/* HelpText locates the same element on the baseline without setting its Name. */
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_HelpTextPropertyId, property, &marker));
	VariantClear(&property);
	CHECK(find_tip(host, marker) == NULL);
	CHECK(SendMessageW(window, PROBE_MUTATE, SHOW, 0) == 1);
	element = find_tip(host, marker);
	CHECK(element != NULL);
	check_tip(window, element, L"First notice");
	CHECK(SendMessageW(window, PROBE_MUTATE, SET_TEXT, 0) == 1);
	check_tip(window, element, L"Updated notice with more words");
	CHECK(SendMessageW(window, PROBE_MUTATE, REPLACE, 0) == 1);
	check_tip(window, element, L"Replacement notice");
	CHECK(SendMessageW(window, PROBE_MUTATE, CLICK, 0) == 1);
	CHECK(find_tip(host, marker) == NULL);
	IUIAutomationElement_Release(element);

	CHECK(SendMessageW(window, PROBE_MUTATE, SHOW_TIMED, 0) == 1);
	element = find_tip(host, marker);
	CHECK(element != NULL);
	check_tip(window, element, L"Timed notice");
	CHECK(SendMessageW(window, PROBE_MUTATE, EXPIRE, 0) == 1);
	CHECK(find_tip(host, marker) == NULL);
	puts("MsgTip geometry, rendering, editing focus, and UIA removal after click/expiry checked");
	IUIAutomationElement_Release(element);
	IUIAutomationCondition_Release(marker);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	printf("MsgTip UIA text semantics: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}

int main(void)
{
	WNDCLASSW wc = {0};
	xui_test_proxy_state_t proxy;
	xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_widget root = NULL;
	xui_font font = NULL;
	DWORD started, result;
	MSG message;

	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	wc.lpfnWndProc = window_proc;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"XUI.MsgTip.UIA.Probe";
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"MsgTip accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, WIDTH + 40, HEIGHT + 70, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreateEx(&desc, &context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	CHECK(xuiInputViewport(context, WIDTH, HEIGHT) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK);
	CHECK(xuiSetRootWidget(context, root) == XUI_OK && xuiInputCreate(context, &invoker, NULL) == XUI_OK);
	CHECK(xuiWidgetAddChild(root, invoker) == XUI_OK && xuiWidgetSetFocusable(invoker, 1) == XUI_OK);
	CHECK(xuiSetFocusWidget(context, invoker) == XUI_OK);
	CHECK(proxy.tProxy.fontLoadMemory(&proxy.tProxy, &font, "tip", 3, 16, XUI_FONT_FORMAT_TTF) == XUI_OK);
	CHECK(xuiSetDefaultFont(context, font) == XUI_OK && xuiMsgTipCreate(context, &tip, NULL) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleDescription(xuiMsgTipGetWidget(tip), "MsgTip audit marker") == XUI_OK);
	CHECK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	CHECK(IsWindowVisible(window));
	started = GetTickCount();
	HANDLE thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	CHECK(thread != NULL);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		CHECK(GetTickCount() - started < 20000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result));
	CloseHandle(thread);
	xuiMsgTipDestroy(tip);
	xuiDestroy(context);
	(void)proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return (int)result;
}
