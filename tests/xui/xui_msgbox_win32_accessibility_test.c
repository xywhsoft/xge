/* Exercise a modal MsgBox from a real Windows UI Automation client. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "MsgBox UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "MsgBox UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)
#define EXPECT(c) do { ++checks; if (!(c)) { fprintf(stderr, "MsgBox UIA line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

enum { WIDTH = 480, HEIGHT = 300 };
enum { PROBE_READY = WM_APP + 1, PROBE_OPEN, PROBE_SET_MESSAGE, PROBE_SET_TEXT, PROBE_BOUNDS, PROBE_RESULT };
static xui_context context;
static xui_widget invoker;
static xui_msgbox box;
static int results, last_result, checks, failures;

static void on_result(xui_msgbox current, int result, void* user)
{
	(void)user;
	CHECK(current == box && !xuiMsgBoxIsOpen(box) && xuiGetFocusWidget(context) == invoker);
	++results;
	last_result = result;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case PROBE_READY:
		return 1;
	case PROBE_OPEN:
		CHECK(xuiMsgBoxSetOpen(box, 1) == XUI_OK && xuiLayout(context) == XUI_OK);
		return 1;
	case PROBE_SET_MESSAGE:
		CHECK(xuiMsgBoxSetMessage(box, "Updated message via SetMessage.") == XUI_OK && xuiLayout(context) == XUI_OK);
		return 1;
	case PROBE_SET_TEXT:
		CHECK(xuiMsgBoxSetText(box, "Change documents", "Updated message via SetText.") == XUI_OK && xuiLayout(context) == XUI_OK);
		return 1;
	case PROBE_BOUNDS: {
		xui_rect_t content = xuiWidgetGetWorldRect(xuiMsgBoxGetContentWidget(box));
		xui_rect_t body = xuiMsgBoxGetMessageRect(box);
		POINT origin = {0};
		CHECK(ClientToScreen(window, &origin));
		float x = content.fX + body.fX, y = content.fY + body.fY;
		*(RECT*)lp = (RECT){origin.x + (LONG)x, origin.y + (LONG)y,
			origin.x + (LONG)(x + body.fW), origin.y + (LONG)(y + body.fH)};
		return 1;
	}
	case PROBE_RESULT:
		return !xuiMsgBoxIsOpen(box) && results == (int)wp && last_result == (int)lp;
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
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
		fprintf(stderr, "MsgBox UIA: ElementFromHandle startup attempt %d: HRESULT %08lx\n", attempt, (unsigned long)hr);
		if (hr != E_FAIL || attempt == 3) ExitProcess(1);
		Sleep(50);
	}
}

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* parent, PROPERTYID id, const wchar_t* value)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT property = {.vt = VT_BSTR, .bstrVal = SysAllocString(value)};
	CHECK(property.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, id, property, &condition));
	VariantClear(&property);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	return element;
}

static IUIAutomationWindowPattern* window_pattern(IUIAutomationElement* dialog)
{
	CONTROLTYPEID role;
	IUIAutomationWindowPattern* pattern = NULL;
	BOOL modal;
	HR(IUIAutomationElement_get_CurrentControlType(dialog, &role));
	CHECK(role == UIA_WindowControlTypeId);
	HR(IUIAutomationElement_GetCurrentPatternAs(dialog, UIA_WindowPatternId, &IID_IUIAutomationWindowPattern, (void**)&pattern));
	CHECK(pattern != NULL);
	HR(IUIAutomationWindowPattern_get_CurrentIsModal(pattern, &modal));
	CHECK(modal);
	return pattern;
}

static void check_body(HWND window, IUIAutomationElement* body, const wchar_t* expected)
{
	BSTR name = NULL;
	CONTROLTYPEID role;
	BOOL focused, focusable, offscreen;
	RECT actual = {0}, wanted = {0};
	IUnknown* invoke = NULL;
	HR(IUIAutomationElement_get_CurrentName(body, &name));
	HR(IUIAutomationElement_get_CurrentControlType(body, &role));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(body, &actual));
	CHECK(SendMessageW(window, PROBE_BOUNDS, 0, (LPARAM)&wanted) == 1);
	printf("MsgBox UIA body name='%ls' type=%ld bounds match=%d (expected '%ls')\n",
		name ? name : L"", (long)role, EqualRect(&actual, &wanted), expected);
	EXPECT(name && wcscmp(name, expected) == 0);
	EXPECT(role == UIA_TextControlTypeId);
	EXPECT(actual.right > actual.left && actual.bottom > actual.top && EqualRect(&actual, &wanted));
	SysFreeString(name);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(body, &focused));
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(body, &focusable));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(body, &offscreen));
	CHECK(!focused && !focusable && !offscreen);
	HRESULT hr = IUIAutomationElement_GetCurrentPattern(body, UIA_InvokePatternId, &invoke);
	CHECK((SUCCEEDED(hr) || hr == (HRESULT)UIA_E_NOTSUPPORTED) && !invoke);
}

static void check_focus(IUIAutomationElement* element, BOOL expected)
{
	BOOL focused;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	CHECK(!!focused == !!expected);
}

static void invoke_button(IUIAutomationElement* button)
{
	IUIAutomationInvokePattern* pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPatternAs(button, UIA_InvokePatternId, &IID_IUIAutomationInvokePattern, (void**)&pattern));
	CHECK(pattern != NULL);
	HR(IUIAutomationInvokePattern_Invoke(pattern));
	IUIAutomationInvokePattern_Release(pattern);
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	IUIAutomationElement* host = connect_host(client, window);
	IUIAutomationElement* owner = find(client, host, UIA_NamePropertyId, L"MsgBox invoker");
	CHECK(owner != NULL);
	check_focus(owner, TRUE);
	const wchar_t* title = L"Save documents";
	CHECK(find(client, host, UIA_NamePropertyId, title) == NULL);
	const int expected[] = {XUI_MSGBOX_RESULT_OK, XUI_MSGBOX_RESULT_CANCEL, XUI_MSGBOX_RESULT_CLOSE};
	for (int i = 0; i < 3; ++i) {
		CHECK(SendMessageW(window, PROBE_OPEN, 0, 0) == 1);
		IUIAutomationElement* dialog = find(client, host, UIA_NamePropertyId, title);
		CHECK(dialog != NULL);
		IUIAutomationWindowPattern* pattern = window_pattern(dialog);
		IUIAutomationElement* ok = find(client, dialog, UIA_NamePropertyId, L"OK");
		IUIAutomationElement* cancel = find(client, dialog, UIA_NamePropertyId, L"Cancel");
		CHECK(ok != NULL && cancel != NULL);
		check_focus(owner, FALSE);
		check_focus(ok, TRUE);
		check_focus(cancel, FALSE);
		if (i == 0) {
			/* Locate the body even when the DLL does not expose its Name. */
			IUIAutomationElement* body = find(client, dialog, UIA_HelpTextPropertyId, L"MsgBox body audit marker");
			CHECK(body != NULL);
			check_body(window, body, L"Save your pending changes?");
			CHECK(SendMessageW(window, PROBE_SET_MESSAGE, 0, 0) == 1);
			check_body(window, body, L"Updated message via SetMessage.");
			CHECK(SendMessageW(window, PROBE_SET_TEXT, 0, 0) == 1);
			check_body(window, body, L"Updated message via SetText.");
			title = L"Change documents";
			BSTR actual_title = NULL;
			HR(IUIAutomationElement_get_CurrentName(dialog, &actual_title));
			CHECK(actual_title && wcscmp(actual_title, title) == 0);
			SysFreeString(actual_title);
			IUIAutomationElement_Release(body);
		}
		if (i == 2) HR(IUIAutomationWindowPattern_Close(pattern));
		else invoke_button(i == 0 ? ok : cancel);
		CHECK(SendMessageW(window, PROBE_RESULT, (WPARAM)(i + 1), (LPARAM)expected[i]) == 1);
		CHECK(find(client, host, UIA_NamePropertyId, title) == NULL);
		check_focus(owner, TRUE);
		printf("MsgBox UIA modal title, initial default focus, %s dismissal and restored focus passed\n",
			i == 0 ? "OK Invoke" : i == 1 ? "Cancel Invoke" : "Window Close");
		IUIAutomationElement_Release(ok);
		IUIAutomationElement_Release(cancel);
		IUIAutomationWindowPattern_Release(pattern);
		IUIAutomationElement_Release(dialog);
	}
	IUIAutomationElement_Release(owner);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	printf("MsgBox UIA body semantics: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}

int main(void)
{
	WNDCLASSW wc = {0};
	xui_test_proxy_state_t proxy;
	xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_msgbox_desc_t dialog = {.sTitle = "Save documents", .sMessage = "Save your pending changes?",
		.iType = XUI_MSGBOX_ICON_INFO, .iButtons = XUI_MSGBOX_BUTTON_OK_CANCEL, .bHasModal = 1, .bModal = 1};
	xui_widget root = NULL;
	xui_font font = NULL;
	DWORD started, result;
	MSG message;

	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	wc.lpfnWndProc = window_proc;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"XUI.MsgBox.UIA.Probe";
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"MsgBox accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, WIDTH + 40, HEIGHT + 70, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreateEx(&desc, &context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	CHECK(xuiInputViewport(context, WIDTH, HEIGHT) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK);
	CHECK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &invoker) == XUI_OK && xuiWidgetAddChild(root, invoker) == XUI_OK);
	CHECK(xuiWidgetSetRect(invoker, (xui_rect_t){12, 12, 100, 30}) == XUI_OK && xuiWidgetSetFocusable(invoker, 1) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(invoker, "MsgBox invoker") == XUI_OK && xuiSetFocusWidget(context, invoker) == XUI_OK);
	CHECK(proxy.tProxy.fontLoadMemory(&proxy.tProxy, &font, "box", 3, 16, XUI_FONT_FORMAT_TTF) == XUI_OK);
	CHECK(xuiSetDefaultFont(context, font) == XUI_OK && xuiMsgBoxCreate(context, &box, &dialog) == XUI_OK);
	CHECK(xuiMsgBoxSetResult(box, on_result, NULL) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleDescription(xuiMsgBoxGetContentWidget(box), "MsgBox body audit marker") == XUI_OK);
	CHECK(xuiLayout(context) == XUI_OK);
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
	xuiMsgBoxDestroy(box);
	xuiDestroy(context);
	(void)proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return (int)result;
}
