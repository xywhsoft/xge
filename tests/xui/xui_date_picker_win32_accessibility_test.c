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

enum { AUDIT_STATE = WM_APP + 1, AUDIT_RANGE_STATE, AUDIT_REFLOW, AUDIT_BROWSE_LEFT, AUDIT_REOPEN };
static xui_context context;
static xui_widget picker;
static xtime committed, minimum;
static xtime range_end, selected_start, selected_end, draft_start, draft_end;

static void on_changing(xui_widget widget, xtime start, xtime end, int mode, void* user)
{
	(void)user;
	CHECK(widget == picker && mode == xuiDatePickerGetMode(picker));
	draft_start = start;
	draft_end = end;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == AUDIT_STATE) {
		CHECK(xuiDatePickerIsOpen(picker) == !wp);
		CHECK(xuiDatePickerGetValue(picker) == (wp ? minimum : committed));
		CHECK(xuiDatePickerGetChangingCount(picker) == (int)lp);
		CHECK(xuiDatePickerGetCommitCount(picker) == (int)wp);
		return 0;
	}
	if (message == AUDIT_RANGE_STATE) {
		xtime start, end;
		CHECK(xuiDatePickerGetRangeValue(picker, &start, &end) == XUI_OK);
		CHECK(xuiDatePickerIsOpen(picker) == (wp == 0));
		CHECK(start == (wp ? selected_start : committed) && end == (wp ? selected_end : range_end));
		CHECK(xuiDatePickerGetChangingCount(picker) == lp);
		CHECK(xuiDatePickerGetChangeCount(picker) == (wp > 0));
		CHECK(xuiDatePickerGetCommitCount(picker) == (wp > 0));
		CHECK(xuiDatePickerGetCancelCount(picker) == (wp == 2));
		if (lp >= 1 && lp <= 3) {
			CHECK(draft_start == selected_start && draft_end == (lp == 1 ? range_end : selected_end));
		} else if (lp == 4) {
			CHECK(draft_start != selected_start || draft_end != selected_end);
		}
		return 0;
	}
	if (message == AUDIT_REFLOW) {
		CHECK(xuiDatePickerSetFirstDayOfWeek(picker, 1) == XUI_OK && xuiLayout(context) == XUI_OK);
		return 0;
	}
	if (message == AUDIT_BROWSE_LEFT) {
		xui_rect_t panel = xuiWidgetGetWorldRect(xuiDatePickerGetPanelWidget(picker));
		xui_rect_t prev = xuiDatePickerGetPrevRect(picker, 0);
		int x = (int)(panel.fX + prev.fX + prev.fW / 2);
		int y = (int)(panel.fY + prev.fY + prev.fH / 2);

		CHECK(xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(context) == XUI_OK &&
			xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiDispatchPendingEvents(context) == XUI_OK && xuiLayout(context) == XUI_OK);
		return 0;
	}
	if (message == AUDIT_REOPEN) {
		CHECK(xuiDatePickerOpen(picker) == XUI_OK && xuiLayout(context) == XUI_OK);
		return 0;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationCondition* name_condition(IUIAutomation* client, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	VARIANT value;

	VariantInit(&value);
	value.vt = VT_BSTR;
	value.bstrVal = SysAllocString(name);
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	return condition;
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = name_condition(client, name);
	IUIAutomationElement* element = NULL;

	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	return element;
}

static IUIAutomationInvokePattern* invoke_pattern(IUIAutomationElement* element)
{
	IUIAutomationInvokePattern* pattern = NULL;
	CHECK(element != NULL);
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_InvokePatternId, (IUnknown**)&pattern));
	return pattern;
}

static RECT visible_bounds(IUIAutomationElement* element)
{
	RECT bounds;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, &bounds));
	CHECK(bounds.right > bounds.left && bounds.bottom > bounds.top);
	return bounds;
}

static void check_disabled(IUIAutomationElement* element)
{
	BOOL flag;
	CHECK(element != NULL);
	HR(IUIAutomationElement_get_CurrentIsEnabled(element, &flag));
	CHECK(!flag && invoke_pattern(element) == NULL);
}

static void check_focused(IUIAutomationElement* element, BOOL focused)
{
	BOOL flag;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &flag));
	CHECK(flag == focused);
}

static void check_single(HWND window, IUIAutomation* client, IUIAutomationElement* calendar)
{
	IUIAutomationElement* day = find_named(client, calendar, L"2026-05-12");
	IUIAutomationElement* disabled = find_named(client, calendar, L"2026-05-11");
	IUIAutomationElement* ok = find_named(client, calendar, L"OK");
	IUIAutomationInvokePattern* day_invoke = invoke_pattern(day);
	IUIAutomationInvokePattern* ok_invoke = invoke_pattern(ok);
	CHECK(day_invoke != NULL && ok_invoke != NULL);
	(void)visible_bounds(day);
	check_disabled(disabled);
	HR(IUIAutomationInvokePattern_Invoke(day_invoke));
	SendMessageW(window, AUDIT_STATE, 0, 1);
	check_focused(day, TRUE);
	HR(IUIAutomationInvokePattern_Invoke(ok_invoke));
	SendMessageW(window, AUDIT_STATE, 1, 1);
	CHECK(IUIAutomationInvokePattern_Invoke(day_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);

	IUIAutomationInvokePattern_Release(ok_invoke);
	IUIAutomationInvokePattern_Release(day_invoke);
	IUIAutomationElement_Release(ok);
	IUIAutomationElement_Release(disabled);
	IUIAutomationElement_Release(day);
}

static void find_duplicates(IUIAutomation* client, IUIAutomationElement* calendar, const wchar_t* name,
	IUIAutomationElement** left, IUIAutomationElement** right)
{
	IUIAutomationCondition* condition = name_condition(client, name);
	IUIAutomationElementArray* elements = NULL;
	IUIAutomationElement* swap;
	RECT a, b;
	int count;

	HR(IUIAutomationElement_FindAll(calendar, TreeScope_Descendants, condition, &elements));
	CHECK(elements != NULL);
	HR(IUIAutomationElementArray_get_Length(elements, &count));
	CHECK(count == 2);
	HR(IUIAutomationElementArray_GetElement(elements, 0, left));
	HR(IUIAutomationElementArray_GetElement(elements, 1, right));
	a = visible_bounds(*left);
	b = visible_bounds(*right);
	CHECK(a.right <= b.left || b.right <= a.left);
	if (b.left < a.left) {
		swap = *left;
		*left = *right;
		*right = swap;
	}
	IUIAutomationElementArray_Release(elements);
	IUIAutomationCondition_Release(condition);
}

static void compare(IUIAutomation* client, IUIAutomationElement* a, IUIAutomationElement* b, BOOL same)
{
	BOOL flag;
	CHECK(a != NULL && b != NULL);
	HR(IUIAutomation_CompareElements(client, a, b, &flag));
	CHECK(flag == same);
}

static void check_range(HWND window, IUIAutomation* client, IUIAutomationElement* host, IUIAutomationElement* calendar)
{
	IUIAutomationElement *left, *right, *new_left, *new_right, *ok, *cancel, *other;
	IUIAutomationInvokePattern *left_invoke, *right_invoke, *ok_invoke, *cancel_invoke, *other_invoke;
	RECT old_bounds, new_bounds;

	find_duplicates(client, calendar, L"2026-06-06", &left, &right);
	check_disabled(left);
	check_disabled(right);
	IUIAutomationElement_Release(left);
	IUIAutomationElement_Release(right);
	find_duplicates(client, calendar, L"2026-06-02", &left, &right);
	compare(client, left, right, FALSE);
	old_bounds = visible_bounds(left);
	left_invoke = invoke_pattern(left);
	right_invoke = invoke_pattern(right);
	CHECK(left_invoke && right_invoke);

	SendMessageW(window, AUDIT_REFLOW, 0, 0);
	find_duplicates(client, calendar, L"2026-06-02", &new_left, &new_right);
	compare(client, left, new_left, TRUE);
	compare(client, right, new_right, TRUE);
	new_bounds = visible_bounds(left);
	CHECK(!EqualRect(&old_bounds, &new_bounds));
	IUIAutomationElement_Release(new_left);
	IUIAutomationElement_Release(new_right);

	HR(IUIAutomationInvokePattern_Invoke(left_invoke));
	SendMessageW(window, AUDIT_RANGE_STATE, 0, 1);
	HR(IUIAutomationInvokePattern_Invoke(right_invoke));
	SendMessageW(window, AUDIT_RANGE_STATE, 0, 2);
	/* Completing the right endpoint moves keyboard focus back to the left copy. */
	check_focused(left, TRUE);
	check_focused(right, FALSE);

	SendMessageW(window, AUDIT_BROWSE_LEFT, 0, 0);
	other = find_named(client, calendar, L"2026-06-02");
	compare(client, right, other, TRUE);
	IUIAutomationElement_Release(other);
	CHECK(IUIAutomationElement_get_CurrentBoundingRectangle(left, &new_bounds) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationInvokePattern_Invoke(left_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	SendMessageW(window, AUDIT_RANGE_STATE, 0, 2);
	HR(IUIAutomationInvokePattern_Invoke(right_invoke));
	SendMessageW(window, AUDIT_RANGE_STATE, 0, 3);
	ok = find_named(client, calendar, L"OK");
	ok_invoke = invoke_pattern(ok);
	CHECK(ok_invoke != NULL);
	HR(IUIAutomationInvokePattern_Invoke(ok_invoke));
	SendMessageW(window, AUDIT_RANGE_STATE, 1, 3);
	CHECK(IUIAutomationInvokePattern_Invoke(right_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationInvokePattern_Invoke(ok_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	IUIAutomationInvokePattern_Release(ok_invoke);
	IUIAutomationInvokePattern_Release(left_invoke);
	IUIAutomationInvokePattern_Release(right_invoke);
	IUIAutomationElement_Release(ok);
	IUIAutomationElement_Release(left);
	IUIAutomationElement_Release(right);

	SendMessageW(window, AUDIT_REOPEN, 0, 0);
	calendar = find_named(client, host, L"Calendar");
	CHECK(calendar != NULL);
	other = find_named(client, calendar, L"2026-06-03");
	cancel = find_named(client, calendar, L"Cancel");
	other_invoke = invoke_pattern(other);
	cancel_invoke = invoke_pattern(cancel);
	CHECK(other_invoke != NULL && cancel_invoke != NULL);
	HR(IUIAutomationInvokePattern_Invoke(other_invoke));
	HR(IUIAutomationInvokePattern_Invoke(cancel_invoke));
	SendMessageW(window, AUDIT_RANGE_STATE, 2, 4);
	CHECK(IUIAutomationInvokePattern_Invoke(other_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	IUIAutomationInvokePattern_Release(other_invoke);
	IUIAutomationInvokePattern_Release(cancel_invoke);
	IUIAutomationElement_Release(other);
	IUIAutomationElement_Release(cancel);
	IUIAutomationElement_Release(calendar);
}

typedef struct client_args_t {
	HWND window;
	int range;
} client_args_t;

static DWORD WINAPI client_thread(void* argument)
{
	const client_args_t* args = (const client_args_t*)argument;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *calendar;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, args->window, &host));
	CHECK(host != NULL);
	calendar = find_named(client, host, L"Calendar");
	CHECK(calendar != NULL);
	if (args->range) check_range(args->window, client, host, calendar);
	else check_single(args->window, client, calendar);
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
	client_args_t args;
	const int modes[] = {XUI_DATE_PICKER_MODE_DATETIME, XUI_DATE_PICKER_MODE_DATE_RANGE,
		XUI_DATE_PICKER_MODE_DATETIME_RANGE};
	unsigned int i;

	CHECK(xrtDateTime(2026, 5, 20, 9, 0, 0, 0, &committed));
	CHECK(xrtDateTime(2026, 5, 12, 12, 15, 0, 0, &minimum));
	desc.tValue = committed;
	desc.tMin = minimum;
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-DatePicker-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop != NULL && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	for (i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
		int date_only = modes[i] == XUI_DATE_PICKER_MODE_DATE_RANGE;
		desc.iMode = modes[i];
		if (i != 0) {
			CHECK(xrtDateTime(2026, 5, 20, date_only ? 0 : 9, 0, 0, 0, &committed));
			CHECK(xrtDateTime(2026, 6, 4, date_only ? 0 : 16, 0, 0, 0, &range_end));
			CHECK(xrtDateTime(2026, 6, 2, date_only ? 0 : 9, 0, 0, 0, &selected_start));
			CHECK(xrtDateTime(2026, 6, 2, date_only ? 0 : 16, 0, 0, 0, &selected_end));
			CHECK(xrtDateTime(2026, 6, 5, 18, 59, 30, 0, &desc.tMax));
			desc.tStart = committed;
			desc.tEnd = range_end;
			desc.bHasMax = 1;
			desc.bHasRangeValue = 1;
		}
		window = CreateWindowW(wc.lpszClassName, L"DatePicker accessibility probe", WS_OVERLAPPEDWINDOW,
			0, 0, 780, 550, NULL, NULL, wc.hInstance, NULL);
		CHECK(window != NULL);
		xuiTestProxyInit(&proxy);
		CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK &&
			xuiSetViewportSize(context, 740, 470) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK &&
			xuiSetRootWidget(context, root) == XUI_OK && xuiDatePickerCreate(context, &picker, &desc) == XUI_OK &&
			xuiWidgetAddChild(root, picker) == XUI_OK && xuiWidgetSetRect(picker, (xui_rect_t){20, 20, 200, 30}) == XUI_OK &&
			xuiDatePickerSetFirstDayOfWeek(picker, 0) == XUI_OK &&
			xuiDatePickerSetChanging(picker, on_changing, NULL) == XUI_OK && xuiLayout(context) == XUI_OK &&
			xuiDatePickerOpen(picker) == XUI_OK && xuiLayout(context) == XUI_OK &&
			xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 740, 470}) == XUI_OK);
		args = (client_args_t){.window = window, .range = i != 0};
		started = GetTickCount();
		thread = CreateThread(NULL, 0, client_thread, &args, 0, NULL);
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
		printf("DatePicker UIA mode %d passed\n", modes[i]);
	}
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	puts("DatePicker UIA: single calendar and both dual-panel range modes; duplicate identities, reflow, draft/commit/cancel, and stale providers passed");
	return 0;
}
