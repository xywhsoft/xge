#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Carousel UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "Carousel UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr, #c); ExitProcess(1); } } while (0)

enum { AUDIT_STATE = WM_APP + 1, AUDIT_KEY, AUDIT_ENABLED, AUDIT_INDICATORS, AUDIT_COUNT, AUDIT_DESTROY,
	AUDIT_MOUSE, AUDIT_CAPTURE };
static xui_context context;
static xui_widget carousel, markers[3];
static int changes;

static void changed(xui_widget widget, int old, int current, void* user)
{
	(void)widget;
	(void)old;
	(void)current;
	(void)user;
	++changes;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_STATE:
		printf("Carousel UIA: current=%d callbacks=%d (expected %d/%d)\n",
			xuiCarouselGetCurrent(carousel), changes, (int)wp, (int)lp);
		CHECK(xuiCarouselGetCurrent(carousel) == (int)wp && changes == (int)lp);
		for (int i = 0; i < 3; ++i) CHECK(xuiWidgetGetEffectiveVisible(markers[i]) == (i == (int)wp));
		return 0;
	case AUDIT_KEY:
		CHECK(xuiInputKeyDown(context, (int)wp, 0) == XUI_OK &&
			xuiInputKeyUp(context, (int)wp, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	case AUDIT_ENABLED:
		CHECK(xuiWidgetSetEnabled(carousel, (int)wp) == XUI_OK);
		return 0;
	case AUDIT_INDICATORS:
		CHECK(xuiCarouselSetIndicatorsVisible(carousel, (int)wp) == XUI_OK);
		return 0;
	case AUDIT_COUNT:
		CHECK(xuiCarouselSetPageCount(carousel, (int)wp) == XUI_OK);
		return 0;
	case AUDIT_DESTROY:
		xuiWidgetDestroy(carousel);
		carousel = NULL;
		return 0;
	case AUDIT_MOUSE:
		CHECK((wp ? xuiInputPointerDown(context, 284, 90, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
			xuiInputPointerUp(context, 284, 90, XUI_POINTER_BUTTON_LEFT, 0)) == XUI_OK &&
			xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	case AUDIT_CAPTURE:
		return xuiGetPointerCapture(context) == carousel;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value;

	VariantInit(&value);
	value.vt = VT_BSTR;
	value.bstrVal = SysAllocString(name);
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	return element;
}

static void check_selected(IUIAutomation* client, IUIAutomationSelectionPattern* selection,
	IUIAutomationElement** pages, IUIAutomationSelectionItemPattern** items, int current, int count)
{
	IUIAutomationElementArray* array = NULL;
	IUIAutomationElement* selected = NULL;
	BOOL same = FALSE;
	int length = 0;

	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	CHECK(array != NULL);
	HR(IUIAutomationElementArray_get_Length(array, &length));
	CHECK(length == 1);
	HR(IUIAutomationElementArray_GetElement(array, 0, &selected));
	HR(IUIAutomation_CompareElements(client, selected, pages[current], &same));
	CHECK(same);
	IUIAutomationElement_Release(selected);
	IUIAutomationElementArray_Release(array);
	for (int i = 0; i < count; ++i) {
		BOOL state = FALSE;
		HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(items[i], &state));
		CHECK(!!state == (i == current));
	}
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	const wchar_t* names[] = {L"Page 1", L"Page 2", L"Page 3"};
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *control, *container = NULL, *pages[3];
	IUIAutomationSelectionPattern* selection = NULL;
	IUIAutomationSelectionItemPattern* items[3] = {0};
	IUnknown* invoke = NULL;
	CONTROLTYPEID type = 0;
	BOOL flag = FALSE;
	RECT bounds;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	control = find_named(client, host, L"Audit Carousel");
	CHECK(control != NULL);
	HR(IUIAutomationElement_GetCurrentPattern(control, UIA_SelectionPatternId, (IUnknown**)&selection));
	CHECK(selection != NULL);
	HR(IUIAutomationElement_get_CurrentControlType(control, &type));
	CHECK(type == UIA_TabControlTypeId);
	HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection, &flag));
	CHECK(flag);
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &flag));
	CHECK(!flag);
	for (int i = 0; i < 3; ++i) {
		pages[i] = find_named(client, control, names[i]);
		CHECK(pages[i] != NULL);
		HR(IUIAutomationElement_get_CurrentControlType(pages[i], &type));
		CHECK(type == UIA_TabItemControlTypeId);
		HR(IUIAutomationElement_GetCurrentPattern(pages[i], UIA_SelectionItemPatternId, (IUnknown**)&items[i]));
		CHECK(items[i] != NULL);
	}
	HR(IUIAutomationElement_GetCurrentPattern(pages[1], UIA_InvokePatternId, &invoke));
	CHECK(invoke == NULL);
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(items[1], &container));
	CHECK(container != NULL);
	HR(IUIAutomation_CompareElements(client, container, control, &flag));
	CHECK(flag);
	IUIAutomationElement_Release(container);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(pages[1], &bounds));
	CHECK(bounds.right > bounds.left && bounds.bottom > bounds.top);
	check_selected(client, selection, pages, items, 0, 3);
	SendMessageW(window, AUDIT_MOUSE, 1, 0);
	CHECK(SendMessageW(window, AUDIT_CAPTURE, 0, 0));
	HR(IUIAutomationSelectionItemPattern_Select(items[1]));
	CHECK(!SendMessageW(window, AUDIT_CAPTURE, 0, 0));
	SendMessageW(window, AUDIT_MOUSE, 0, 0);
	HR(IUIAutomationSelectionItemPattern_Select(items[1]));
	SendMessageW(window, AUDIT_STATE, 1, 1);
	check_selected(client, selection, pages, items, 1, 3);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(pages[1], &flag));
	CHECK(flag);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(control, &flag));
	CHECK(!flag);
	SendMessageW(window, AUDIT_KEY, XUI_KEY_END, 0);
	SendMessageW(window, AUDIT_STATE, 2, 2);
	check_selected(client, selection, pages, items, 2, 3);
	SendMessageW(window, AUDIT_ENABLED, 0, 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(items[0]) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	SendMessageW(window, AUDIT_STATE, 2, 2);
	SendMessageW(window, AUDIT_ENABLED, 1, 0);
	SendMessageW(window, AUDIT_INDICATORS, 0, 0);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(pages[0], &flag));
	CHECK(flag);
	HR(IUIAutomationSelectionItemPattern_Select(items[0]));
	SendMessageW(window, AUDIT_STATE, 0, 3);
	check_selected(client, selection, pages, items, 0, 3);
	HR(IUIAutomationElement_SetFocus(pages[2]));
	SendMessageW(window, AUDIT_STATE, 2, 4);
	check_selected(client, selection, pages, items, 2, 3);
	SendMessageW(window, AUDIT_COUNT, 1, 0);
	SendMessageW(window, AUDIT_STATE, 0, 4);
	check_selected(client, selection, pages, items, 0, 1);
	CHECK(find_named(client, control, names[2]) == NULL);
	CHECK(IUIAutomationSelectionItemPattern_Select(items[2]) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	SendMessageW(window, AUDIT_DESTROY, 0, 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(items[0]) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);

	for (int i = 0; i < 3; ++i) {
		IUIAutomationSelectionItemPattern_Release(items[i]);
		IUIAutomationElement_Release(pages[i]);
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
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.Carousel.UIA.Probe"};
	xui_carousel_desc_t desc = {.iSize = sizeof(desc), .iPageCount = 3, .bShowIndicators = 1};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	HWND window;
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	WCHAR desktop_name[64];
	HANDLE thread;
	MSG message;
	DWORD started, result;

	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-Carousel-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop != NULL && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"Carousel accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 400, 250, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(context, 360, 180) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK && xuiCarouselCreate(context, &carousel, &desc) == XUI_OK &&
		xuiWidgetAddChild(root, carousel) == XUI_OK && xuiWidgetSetRect(carousel, (xui_rect_t){20, 20, 300, 140}) == XUI_OK &&
		xuiWidgetSetAccessibleName(carousel, "Audit Carousel") == XUI_OK && xuiCarouselSetChange(carousel, changed, NULL) == XUI_OK);
	for (int i = 0; i < 3; ++i)
		CHECK(xuiWidgetCreate(context, &markers[i]) == XUI_OK && xuiCarouselAddPageChild(carousel, i, markers[i]) == XUI_OK);
	CHECK(xuiLayout(context) == XUI_OK &&
		xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 360, 180}) == XUI_OK);
	started = GetTickCount();
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	CHECK(thread != NULL);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		CHECK(GetTickCount() - started < 20000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result) && result == 0);
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	puts("Carousel UIA: required single selection, Select/SetFocus, keyboard, disabled and hidden indicators, stale providers passed");
	return 0;
}
