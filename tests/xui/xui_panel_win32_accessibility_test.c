#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <imm.h>
#include <oleauto.h>
#include <uiautomation.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Panel UIA line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "Panel UIA line %d: %#lx: %s\n", __LINE__, (unsigned long)hr, #c); exit(1); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { AUDIT_COLLAPSE = WM_APP + 1 };

typedef struct panel_fixture_t {
	xui_context context;
	xui_widget panel;
	xui_widget headerButton;
	xui_widget contentButton;
	int blurCount;
} panel_fixture_t;

static int onBlur(xui_widget widget, const xui_event_t* event, void* raw)
{
	panel_fixture_t* fixture = raw;
	CHECK(widget == fixture->headerButton && event->pTarget == widget);
	CHECK(!xuiWidgetGetEffectiveVisible(widget) && xuiGetFocusWidget(fixture->context) == NULL);
	++fixture->blurCount;
	return xuiSetFocusWidget(fixture->context, fixture->contentButton);
}

static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if ( message == AUDIT_COLLAPSE ) {
		panel_fixture_t* fixture = (panel_fixture_t*)GetWindowLongPtrW(window, GWLP_USERDATA);
		const xui_style_property_t style = {.iSize = sizeof(style), .sName = "panel.header.height",
			.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 0}};
		CHECK(GetFocus() == window);
		OK(xuiWidgetSetInlineStyle(fixture->panel, wp ? &style : NULL, wp ? 1 : 0));
		OK(xuiLayout(fixture->context));
		OK(xuiDispatchPendingEvents(fixture->context));
		CHECK(GetFocus() == window && xuiGetFocusWidget(fixture->context) == fixture->contentButton);
		CHECK(xuiPanelGetClientRect(fixture->panel).fY == (wp ? 0 : 28) && fixture->blurCount == 1);
		return 1;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* findNamed(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT value;
	VariantInit(&value);
	value.vt = VT_BSTR;
	value.bstrVal = SysAllocString(name);
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &result));
	IUIAutomationCondition_Release(condition);
	return result;
}

static DWORD WINAPI clientThread(void* raw)
{
	HWND window = raw;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *panel, *header, *content, *restoredHeader;
	CONTROLTYPEID role;
	BOOL focused, offscreen;
	RECT before, collapsed, restored;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	panel = findNamed(client, host, L"Panel focus audit");
	CHECK(panel != NULL);
	HR(IUIAutomationElement_get_CurrentControlType(panel, &role));
	CHECK(role == UIA_GroupControlTypeId);
	header = findNamed(client, panel, L"Header action");
	content = findNamed(client, panel, L"Content action");
	CHECK(header != NULL && content != NULL);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(header, &focused));
	CHECK(focused);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(header, &offscreen));
	CHECK(!offscreen);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(content, &before));
	CHECK(before.bottom > before.top);

	CHECK(SendMessageW(window, AUDIT_COLLAPSE, 1, 0));
	CHECK(findNamed(client, panel, L"Header action") == NULL);
	CHECK(IUIAutomationElement_get_CurrentIsOffscreen(header, &offscreen) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationElement_get_CurrentIsKeyboardFocusable(header, &focused) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationElement_SetFocus(header) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(content, &focused));
	CHECK(focused);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(content, &collapsed));
	CHECK(collapsed.top < before.top && collapsed.bottom - collapsed.top == before.bottom - before.top);

	CHECK(SendMessageW(window, AUDIT_COLLAPSE, 0, 0));
	restoredHeader = findNamed(client, panel, L"Header action");
	CHECK(restoredHeader != NULL);
	HR(IUIAutomation_CompareElements(client, restoredHeader, header, &focused));
	CHECK(focused);
	IUIAutomationElement_Release(restoredHeader);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(header, &offscreen));
	CHECK(!offscreen);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(header, &focused));
	CHECK(!focused);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(content, &focused));
	CHECK(focused);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(content, &restored));
	CHECK(EqualRect(&restored, &before));
	printf("PASS HWND/UIA: header focus -> content focus, hidden header unavailable until restored, content top=%ld/%ld/%ld\n",
		before.top, collapsed.top, restored.top);
	IUIAutomationElement_Release(header);
	IUIAutomationElement_Release(content);
	IUIAutomationElement_Release(panel);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(void)
{
	panel_fixture_t fixture = {0};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	const xui_panel_desc_t panelDesc = {.iSize = sizeof(panelDesc), .sTitle = "Panel focus audit", .bClipClient = 1};
	const xui_button_desc_t headerDesc = {.iSize = sizeof(headerDesc), .sText = "Header action"};
	const xui_button_desc_t contentDesc = {.iSize = sizeof(contentDesc), .sText = "Content action"};
	WNDCLASSW wc = {.lpfnWndProc = windowProc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.Panel.UIA.Probe"};
	wchar_t desktopName[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(desktopName, sizeof(desktopName) / sizeof(desktopName[0]), L"XUI-Panel-UIA-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(desktopName, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop != NULL && SetThreadDesktop(desktop));
	setvbuf(stdout, NULL, _IONBF, 0);
	/* Avoid starting text services on the private desktop for this non-IME fixture. */
	CHECK(ImmDisableIME(0));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"Panel accessibility audit", WS_OVERLAPPEDWINDOW,
		0, 0, 400, 250, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)&fixture);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	SetFocus(window);
	CHECK(GetFocus() == window);

	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&fixture.context));
	OK(xuiSetProxy(fixture.context, &proxy.tProxy));
	OK(xuiSetViewportSize(fixture.context, 360, 180));
	OK(xuiWidgetCreate(fixture.context, &root));
	OK(xuiSetRootWidget(fixture.context, root));
	OK(xuiPanelCreate(fixture.context, &fixture.panel, &panelDesc));
	OK(xuiWidgetAddChild(root, fixture.panel));
	OK(xuiWidgetSetRect(fixture.panel, (xui_rect_t){20, 20, 300, 140}));
	OK(xuiButtonCreate(fixture.context, &fixture.headerButton, &headerDesc));
	OK(xuiWidgetSetPreferredSize(fixture.headerButton, (xui_vec2_t){95, 24}));
	OK(xuiWidgetAddChild(xuiPanelGetHeaderWidget(fixture.panel), fixture.headerButton));
	OK(xuiButtonCreate(fixture.context, &fixture.contentButton, &contentDesc));
	OK(xuiWidgetSetPreferredSize(fixture.contentButton, (xui_vec2_t){95, 24}));
	OK(xuiPanelAddChild(fixture.panel, fixture.contentButton));
	OK(xuiLayout(fixture.context));
	OK(xuiInternalNativeAccessibilityBind(fixture.context, window, (xui_rect_t){0, 0, 360, 180}));
	OK(xuiWidgetSetEventHandler(fixture.headerButton, XUI_EVENT_BLUR, onBlur, &fixture));
	OK(xuiSetFocusWidget(fixture.context, fixture.headerButton));
	OK(xuiDispatchPendingEvents(fixture.context));

	DWORD started = GetTickCount(), result;
	HANDLE thread = CreateThread(NULL, 0, clientThread, window, 0, NULL);
	MSG message;
	CHECK(thread != NULL);
	while ( WaitForSingleObject(thread, 0) == WAIT_TIMEOUT ) {
		CHECK(GetTickCount() - started < 20000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while ( PeekMessageW(&message, NULL, 0, 0, PM_REMOVE) ) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result) && result == 0);
	CloseHandle(thread);
	OK(xuiDestroyChecked(fixture.context));
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	return 0;
}
