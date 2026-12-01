#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "DatePicker UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "DatePicker UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr, #c); ExitProcess(1); } } while (0)

enum { AUDIT_STATE = WM_APP + 1 };
static xui_context context;
static xui_widget picker;
static xtime committed, minimum;

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == AUDIT_STATE) {
		CHECK(xuiDatePickerIsOpen(picker) == !wp);
		CHECK(xuiDatePickerGetValue(picker) == (wp ? minimum : committed));
		CHECK(xuiDatePickerGetChangingCount(picker) == (int)lp);
		CHECK(xuiDatePickerGetCommitCount(picker) == (int)wp);
		return 0;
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

static DWORD WINAPI client_thread(void* argument)
{
	HWND window = (HWND)argument;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *calendar, *day, *disabled, *ok;
	IUIAutomationInvokePattern *day_invoke = NULL, *ok_invoke = NULL;
	IUnknown* disabled_invoke = NULL;
	BOOL flag;
	RECT bounds;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	calendar = find_named(client, host, L"Calendar");
	CHECK(calendar != NULL);
	day = find_named(client, calendar, L"2026-05-12");
	disabled = find_named(client, calendar, L"2026-05-11");
	ok = find_named(client, calendar, L"OK");
	CHECK(day && disabled && ok);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(day, &bounds));
	CHECK(bounds.right > bounds.left && bounds.bottom > bounds.top);
	HR(IUIAutomationElement_get_CurrentIsEnabled(disabled, &flag));
	CHECK(!flag);
	HR(IUIAutomationElement_GetCurrentPattern(disabled, UIA_InvokePatternId, &disabled_invoke));
	CHECK(disabled_invoke == NULL);
	HR(IUIAutomationElement_GetCurrentPattern(day, UIA_InvokePatternId, (IUnknown**)&day_invoke));
	CHECK(day_invoke != NULL);
	HR(IUIAutomationInvokePattern_Invoke(day_invoke));
	SendMessageW(window, AUDIT_STATE, 0, 1);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(day, &flag));
	CHECK(flag);
	HR(IUIAutomationElement_GetCurrentPattern(ok, UIA_InvokePatternId, (IUnknown**)&ok_invoke));
	CHECK(ok_invoke != NULL);
	HR(IUIAutomationInvokePattern_Invoke(ok_invoke));
	SendMessageW(window, AUDIT_STATE, 1, 1);
	CHECK(FAILED(IUIAutomationInvokePattern_Invoke(day_invoke)));

	IUIAutomationInvokePattern_Release(ok_invoke);
	IUIAutomationInvokePattern_Release(day_invoke);
	IUIAutomationElement_Release(ok);
	IUIAutomationElement_Release(disabled);
	IUIAutomationElement_Release(day);
	IUIAutomationElement_Release(calendar);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(void)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.DatePicker.UIA.Probe"};
	xui_date_picker_desc_t desc = {.iSize = sizeof(desc), .iMode = XUI_DATE_PICKER_MODE_DATETIME,
		.bHasMin = 1, .bHasValue = 1};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	HWND window;
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	WCHAR desktop_name[64];
	HANDLE thread;
	MSG message;
	DWORD started, result;

	CHECK(xrtDateTime(2026, 5, 20, 9, 0, 0, 0, &committed));
	CHECK(xrtDateTime(2026, 5, 12, 12, 15, 0, 0, &minimum));
	desc.tValue = committed;
	desc.tMin = minimum;
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-DatePicker-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop != NULL && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"DatePicker accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 780, 550, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(context, 740, 470) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK && xuiDatePickerCreate(context, &picker, &desc) == XUI_OK &&
		xuiWidgetAddChild(root, picker) == XUI_OK && xuiWidgetSetRect(picker, (xui_rect_t){20, 20, 200, 30}) == XUI_OK &&
		xuiLayout(context) == XUI_OK && xuiDatePickerOpen(picker) == XUI_OK && xuiLayout(context) == XUI_OK &&
		xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 740, 470}) == XUI_OK);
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
	puts("DatePicker UIA: named day, disabled day, focused day, draft activation, confirmation, and stale provider passed");
	return 0;
}
