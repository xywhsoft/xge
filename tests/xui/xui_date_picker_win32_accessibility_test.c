#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "DatePicker UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "DatePicker UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr, #c); ExitProcess(1); } } while (0)

enum { AUDIT_STATE = WM_APP + 1, AUDIT_RANGE_STATE, AUDIT_REFLOW, AUDIT_BROWSE_LEFT, AUDIT_REOPEN,
	AUDIT_TOOLBAR_STATE, AUDIT_TODAY, AUDIT_NULLABLE, AUDIT_SECONDS, AUDIT_TEXT, AUDIT_CLOCK_STATE,
	AUDIT_REPLACE_DRAFT, AUDIT_NOW, AUDIT_CLICK_TODAY, AUDIT_CLOSE, AUDIT_TIME_KEY, AUDIT_TIME_WHEEL };
enum { SINGLE, DATE_RANGE, DATETIME_RANGE, TOOLBAR, CLOCK, CLOCK_RANGE, TODAY_POINTER, SELECTORS, TIME_EVENTS };
static xui_context context;
static xui_widget picker;
static xtime committed, minimum;
static xtime range_end, selected_start, selected_end, draft_start, draft_end;
static int replace_draft;

typedef struct clock_state_t {
	int open, changing, commits, cancels;
	xtime value, end, draft, draft_end;
} clock_state_t;

static xtime clock_time(int hour, int minute, int second)
{
	return hour * XRT_TIME_HOUR + minute * XRT_TIME_MINUTE + second * XRT_TIME_SECOND;
}

static void on_changing(xui_widget widget, xtime start, xtime end, int mode, void* user)
{
	(void)user;
	CHECK(widget == picker && mode == xuiDatePickerGetMode(picker));
	draft_start = start;
	draft_end = end;
	if (replace_draft) {
		replace_draft = 0;
		CHECK(xuiDatePickerClose(picker) == XUI_OK && xuiDatePickerOpen(picker) == XUI_OK &&
			xuiLayout(context) == XUI_OK);
	}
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
		CHECK(xuiDatePickerIsOpen(picker) == (wp == 0 || wp == 3));
		CHECK(start == (wp ? selected_start : committed) && end == (wp ? selected_end : range_end));
		CHECK(xuiDatePickerGetChangingCount(picker) == lp);
		CHECK(xuiDatePickerGetChangeCount(picker) == (wp > 0));
		CHECK(xuiDatePickerGetCommitCount(picker) == (wp > 0));
		CHECK(xuiDatePickerGetCancelCount(picker) == (wp >= 2));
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
	if (message == AUDIT_BROWSE_LEFT || message == AUDIT_CLICK_TODAY) {
		xui_rect_t panel = xuiWidgetGetWorldRect(xuiDatePickerGetPanelWidget(picker));
		xui_rect_t button = message == AUDIT_BROWSE_LEFT ? xuiDatePickerGetPrevRect(picker, 0) :
			xuiDatePickerGetFooterRect(picker, XUI_DATE_PICKER_FOOTER_TODAY);
		int x = (int)(panel.fX + button.fX + button.fW / 2);
		int y = (int)(panel.fY + button.fY + button.fH / 2);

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
	if (message == AUDIT_CLOSE) {
		CHECK(xuiDatePickerClose(picker) == XUI_OK && xuiLayout(context) == XUI_OK);
		return 0;
	}
	if (message == AUDIT_TOOLBAR_STATE) {
		CHECK(xuiDatePickerIsOpen(picker) == (wp != 2));
		CHECK(xuiDatePickerHasValue(picker) == (wp != 2) && xuiDatePickerGetClearCount(picker) == (wp == 2));
		if (wp != 2) CHECK(xuiDatePickerGetValue(picker) == committed);
		CHECK(xuiDatePickerGetCommitCount(picker) == 0 && xuiDatePickerGetChangingCount(picker) == (int)lp);
		return 0;
	}
	if (message == AUDIT_TODAY) {
		xdatetime parts;
		CHECK(xrtTimeSplit(draft_start, &parts));
		swprintf((wchar_t*)lp, 32, L"%04lld-%02d-%02d", (long long)parts.Year, parts.Month, parts.Day);
		return 0;
	}
	if (message == AUDIT_NULLABLE) {
		CHECK(xuiDatePickerSetNullable(picker, (int)wp) == XUI_OK && xuiLayout(context) == XUI_OK);
		return 0;
	}
	if (message == AUDIT_SECONDS) {
		CHECK(xuiDatePickerSetShowSecond(picker, (int)wp) == XUI_OK && xuiLayout(context) == XUI_OK);
		return 0;
	}
	if (message == AUDIT_TEXT) {
		CHECK(xuiInputText(context, (uint32_t)wp) == XUI_OK && (!lp || xuiInputText(context, (uint32_t)lp) == XUI_OK) &&
			xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	}
	if (message == AUDIT_TIME_KEY) {
		CHECK(xuiInputKeyDown(context, (int)wp, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK &&
			xuiInputKeyUp(context, (int)wp, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	}
	if (message == AUDIT_TIME_WHEEL) {
		xui_rect_t panel = xuiWidgetGetWorldRect(xuiDatePickerGetPanelWidget(picker));
		xui_rect_t field = xuiDatePickerGetTimeRect(picker, (int)wp, (int)lp);
		CHECK(field.fW > 0 && field.fH > 0 && xuiInputPointerWheel(context,
			panel.fX + field.fX + field.fW / 2, panel.fY + field.fY + field.fH / 2, 0, 1, 0) == XUI_OK &&
			xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	}
	if (message == AUDIT_REPLACE_DRAFT) {
		replace_draft = 1;
		return 0;
	}
	if (message == AUDIT_NOW) {
		CHECK(xuiDatePickerIsOpen(picker) && xuiDatePickerGetCommitCount(picker) == 1 &&
			xuiDatePickerGetChangingCount(picker) == 4 && xuiDatePickerGetValue(picker) == clock_time(12, 45, 0));
		CHECK(draft_start >= minimum && draft_start < XRT_TIME_DAY && draft_start % XRT_TIME_SECOND == 0);
		return 0;
	}
	if (message == AUDIT_CLOCK_STATE) {
		const clock_state_t* state = (const clock_state_t*)lp;
		int changing = xuiDatePickerGetChangingCount(picker);
		int commits = xuiDatePickerGetCommitCount(picker);
		int cancels = xuiDatePickerGetCancelCount(picker);
		CHECK(xuiDatePickerIsOpen(picker) == state->open && xuiDatePickerGetValue(picker) == state->value);
		if (changing != state->changing || commits != state->commits || cancels != state->cancels)
			fprintf(stderr, "Clock counts changing/commit/cancel: %d/%d/%d, expected %d/%d/%d (step %llu, draft %lld)\n",
				changing, commits, cancels, state->changing, state->commits, state->cancels,
				(unsigned long long)wp, (long long)draft_start);
		CHECK(changing == state->changing && commits == state->commits && cancels == state->cancels);
		if (state->changing) CHECK(draft_start == state->draft && draft_end == state->draft_end);
		if (state->end) {
			xtime start, end;
			CHECK(xuiDatePickerGetRangeValue(picker, &start, &end) == XUI_OK && start == state->value && end == state->end);
		}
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

static IUIAutomationInvokePattern* button(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationElement* element = find_named(client, parent, name);
	IUIAutomationInvokePattern* pattern;
	CONTROLTYPEID role;
	if (!element) fprintf(stderr, "Missing UIA button: %ls\n", name);
	CHECK(element != NULL);
	HR(IUIAutomationElement_get_CurrentControlType(element, &role));
	CHECK(role == UIA_ButtonControlTypeId);
	(void)visible_bounds(element);
	pattern = invoke_pattern(element);
	CHECK(pattern != NULL);
	IUIAutomationElement_Release(element);
	return pattern;
}

static IUIAutomationValuePattern* edit(IUIAutomation* client, IUIAutomationElement* parent,
	const wchar_t* name, IUIAutomationElement** out)
{
	IUIAutomationElement* element = find_named(client, parent, name);
	IUIAutomationValuePattern* pattern = NULL;
	CONTROLTYPEID role;
	BOOL flag;
	if (!element) fprintf(stderr, "Missing UIA time edit: %ls\n", name);
	CHECK(element != NULL);
	HR(IUIAutomationElement_get_CurrentControlType(element, &role));
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(element, &flag));
	CHECK(role == UIA_EditControlTypeId && flag);
	(void)visible_bounds(element);
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_ValuePatternId, (IUnknown**)&pattern));
	CHECK(pattern != NULL);
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(pattern, &flag));
	CHECK(!flag);
	if (out) *out = element;
	else IUIAutomationElement_Release(element);
	return pattern;
}

static void check_value(IUIAutomationValuePattern* pattern, const wchar_t* expected)
{
	BSTR value = NULL;
	HR(IUIAutomationValuePattern_get_CurrentValue(pattern, &value));
	CHECK(value && wcscmp(value, expected) == 0);
	SysFreeString(value);
}

static void check_stale_value(IUIAutomationElement* element, IUIAutomationValuePattern* pattern)
{
	RECT rect;
	HRESULT state = IUIAutomationElement_get_CurrentBoundingRectangle(element, &rect);
	HRESULT write = IUIAutomationValuePattern_SetValue(pattern, L"12");
	printf("Stale UIA time field: bounds %08lx, write %08lx\n", (unsigned long)state, (unsigned long)write);
	CHECK(state == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && FAILED(write));
}

static void check_today_choice(HWND window, IUIAutomation* client, IUIAutomationElement* calendar)
{
	IUIAutomationElement* day;
	wchar_t today_name[32];
	SendMessageW(window, AUDIT_TOOLBAR_STATE, 0, 1);
	SendMessageW(window, AUDIT_TODAY, 0, (LPARAM)today_name);
	day = find_named(client, calendar, today_name);
	if (!day) fprintf(stderr, "Today draft %ls is not shown in the calendar\n", today_name);
	CHECK(day != NULL);
	check_focused(day, TRUE);
	IUIAutomationElement_Release(day);
}

static void check_toolbar(HWND window, IUIAutomation* client, IUIAutomationElement* calendar)
{
	IUIAutomationInvokePattern* next = button(client, calendar, L"Next month");
	IUIAutomationInvokePattern* prev = button(client, calendar, L"Previous month");
	IUIAutomationInvokePattern* today = button(client, calendar, L"Today");
	IUIAutomationInvokePattern* clear = button(client, calendar, L"Clear");
	IUIAutomationElement* day = find_named(client, calendar, L"2026-05-20");
	IUIAutomationInvokePattern* old_day = invoke_pattern(day);

	CHECK(old_day != NULL);
	HR(IUIAutomationInvokePattern_Invoke(next));
	CHECK(IUIAutomationInvokePattern_Invoke(old_day) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	HR(IUIAutomationInvokePattern_Invoke(next));
	CHECK(find_named(client, calendar, L"2026-06-12") == NULL);
	HR(IUIAutomationInvokePattern_Invoke(prev));
	HR(IUIAutomationInvokePattern_Invoke(prev));
	IUIAutomationElement_Release(day);
	day = find_named(client, calendar, L"2026-05-20");
	CHECK(day != NULL);
	IUIAutomationElement_Release(day);
	SendMessageW(window, AUDIT_TOOLBAR_STATE, 0, 0);

	HR(IUIAutomationInvokePattern_Invoke(today));
	check_today_choice(window, client, calendar);

	SendMessageW(window, AUDIT_NULLABLE, 0, 0);
	CHECK(find_named(client, calendar, L"Clear") == NULL);
	CHECK(IUIAutomationInvokePattern_Invoke(clear) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	SendMessageW(window, AUDIT_NULLABLE, 1, 0);
	CHECK(IUIAutomationInvokePattern_Invoke(clear) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	IUIAutomationInvokePattern_Release(clear);
	clear = button(client, calendar, L"Clear");
	HR(IUIAutomationInvokePattern_Invoke(clear));
	SendMessageW(window, AUDIT_TOOLBAR_STATE, 2, 1);
	CHECK(IUIAutomationInvokePattern_Invoke(clear) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	IUIAutomationInvokePattern_Release(clear);
	IUIAutomationInvokePattern_Release(today);
	IUIAutomationInvokePattern_Release(prev);
	IUIAutomationInvokePattern_Release(next);
	IUIAutomationInvokePattern_Release(old_day);
}

static void check_clock(HWND window, IUIAutomation* client, IUIAutomationElement* panel)
{
	IUIAutomationElement* second_element;
	IUIAutomationValuePattern* hour = edit(client, panel, L"Hour", NULL);
	IUIAutomationValuePattern* minute = edit(client, panel, L"Minute", NULL);
	IUIAutomationValuePattern* second = edit(client, panel, L"Second", &second_element);
	IUIAutomationInvokePattern* cancel = button(client, panel, L"Cancel");
	IUIAutomationInvokePattern* now = button(client, panel, L"Now");
	IUIAutomationInvokePattern* ok;

	CHECK(find_named(client, panel, L"Previous month") == NULL && find_named(client, panel, L"Clear") == NULL);
	check_value(hour, L"12");
	check_value(minute, L"15");
	check_value(second, L"30");
	SendMessageW(window, AUDIT_CLOCK_STATE, 1, (LPARAM)&(clock_state_t){.open = 1, .value = committed});
	CHECK(IUIAutomationValuePattern_SetValue(hour, L"24") == E_INVALIDARG);
	SendMessageW(window, AUDIT_CLOCK_STATE, 2, (LPARAM)&(clock_state_t){.open = 1, .value = committed});
	CHECK(IUIAutomationValuePattern_SetValue(minute, L"-1") == E_INVALIDARG);
	SendMessageW(window, AUDIT_CLOCK_STATE, 3, (LPARAM)&(clock_state_t){.open = 1, .value = committed});
	CHECK(IUIAutomationValuePattern_SetValue(minute, L"600") == E_INVALIDARG);
	SendMessageW(window, AUDIT_CLOCK_STATE, 4, (LPARAM)&(clock_state_t){.open = 1, .value = committed});
	CHECK(IUIAutomationValuePattern_SetValue(second, L"") == E_INVALIDARG);
	SendMessageW(window, AUDIT_CLOCK_STATE, 5, (LPARAM)&(clock_state_t){.open = 1, .value = committed});
	HR(IUIAutomationValuePattern_SetValue(hour, L"1"));
	check_value(hour, L"12");
	check_value(minute, L"10");
	check_value(second, L"05");
	SendMessageW(window, AUDIT_CLOCK_STATE, 0, (LPARAM)&(clock_state_t){.open = 1, .value = committed,
		.changing = 1, .draft = minimum});

	HR(IUIAutomationElement_SetFocus(second_element));
	check_focused(second_element, TRUE);
	SendMessageW(window, AUDIT_TEXT, '3', '7');
	HR(IUIAutomationElement_SetFocus(second_element));
	check_value(second, L"37");
	HR(IUIAutomationInvokePattern_Invoke(cancel));
	SendMessageW(window, AUDIT_CLOCK_STATE, 0, (LPARAM)&(clock_state_t){.cancels = 1, .value = committed,
		.changing = 1, .draft = minimum});
	check_stale_value(second_element, second);
	SendMessageW(window, AUDIT_REOPEN, 0, 0);
	CHECK(IUIAutomationInvokePattern_Invoke(cancel) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationInvokePattern_Invoke(now) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	check_stale_value(second_element, second);
	IUIAutomationElement_Release(second_element);
	IUIAutomationValuePattern_Release(second);
	second = edit(client, panel, L"Second", &second_element);
	SendMessageW(window, AUDIT_SECONDS, 0, 0);
	CHECK(find_named(client, panel, L"Second") == NULL);
	check_stale_value(second_element, second);
	SendMessageW(window, AUDIT_SECONDS, 1, 0);
	check_stale_value(second_element, second);
	IUIAutomationElement_Release(second_element);
	IUIAutomationValuePattern_Release(second);
	second = edit(client, panel, L"Second", &second_element);
	check_value(second, L"00");

	HR(IUIAutomationElement_SetFocus(second_element));
	SendMessageW(window, AUDIT_TEXT, '3', '7');
	SendMessageW(window, AUDIT_REPLACE_DRAFT, 0, 0);
	ok = button(client, panel, L"OK");
	HR(IUIAutomationInvokePattern_Invoke(ok));
	SendMessageW(window, AUDIT_CLOCK_STATE, 0, (LPARAM)&(clock_state_t){.open = 1, .cancels = 1,
		.value = clock_time(12, 15, 0), .changing = 2, .draft = clock_time(12, 15, 37)});
	CHECK(IUIAutomationInvokePattern_Invoke(ok) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	IUIAutomationInvokePattern_Release(ok);
	IUIAutomationValuePattern_Release(minute);
	minute = edit(client, panel, L"Minute", NULL);
	HR(IUIAutomationValuePattern_SetValue(minute, L"45"));
	ok = button(client, panel, L"OK");
	HR(IUIAutomationInvokePattern_Invoke(ok));
	SendMessageW(window, AUDIT_CLOCK_STATE, 0, (LPARAM)&(clock_state_t){.commits = 1, .cancels = 1,
		.value = clock_time(12, 45, 0), .changing = 3, .draft = clock_time(12, 45, 0)});
	IUIAutomationInvokePattern_Release(ok);
	IUIAutomationInvokePattern_Release(now);
	SendMessageW(window, AUDIT_REOPEN, 0, 0);
	now = button(client, panel, L"Now");
	HR(IUIAutomationInvokePattern_Invoke(now));
	SendMessageW(window, AUDIT_NOW, 0, 0);
	IUIAutomationInvokePattern_Release(now);
	IUIAutomationInvokePattern_Release(cancel);
	IUIAutomationElement_Release(second_element);
	IUIAutomationValuePattern_Release(second);
	IUIAutomationValuePattern_Release(minute);
	IUIAutomationValuePattern_Release(hour);
}

static void check_clock_range(HWND window, IUIAutomation* client, IUIAutomationElement* panel)
{
	IUIAutomationElement *start_element, *end_element;
	IUIAutomationValuePattern* start = edit(client, panel, L"Start hour", &start_element);
	IUIAutomationValuePattern* end = edit(client, panel, L"End hour", &end_element);
	IUIAutomationValuePattern* minute = edit(client, panel, L"End minute", NULL);
	IUIAutomationInvokePattern* ok = button(client, panel, L"OK");
	clock_state_t state = {.open = 1, .value = committed, .end = range_end, .changing = 2,
		.draft = clock_time(9, 0, 0), .draft_end = clock_time(18, 25, 0)};

	compare(client, start_element, end_element, FALSE);
	CHECK(find_named(client, panel, L"Start second") == NULL && find_named(client, panel, L"End second") == NULL);
	check_value(start, L"08");
	check_value(end, L"18");
	HR(IUIAutomationValuePattern_SetValue(minute, L"25"));
	HR(IUIAutomationValuePattern_SetValue(start, L"9"));
	SendMessageW(window, AUDIT_CLOCK_STATE, 0, (LPARAM)&state);
	HR(IUIAutomationInvokePattern_Invoke(ok));
	state.open = 0;
	state.commits = 1;
	state.value = state.draft;
	state.end = state.draft_end;
	SendMessageW(window, AUDIT_CLOCK_STATE, 0, (LPARAM)&state);
	IUIAutomationInvokePattern_Release(ok);
	IUIAutomationValuePattern_Release(minute);
	IUIAutomationValuePattern_Release(end);
	IUIAutomationValuePattern_Release(start);
	IUIAutomationElement_Release(end_element);
	IUIAutomationElement_Release(start_element);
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

static void check_datetime_field(HWND window, IUIAutomation* client, IUIAutomationElement* calendar)
{
	IUIAutomationValuePattern* minute;
	IUIAutomationInvokePattern* cancel;
	clock_state_t state = {.open = 1, .changing = 2, .commits = 1, .value = minimum,
		.draft = minimum + 30 * XRT_TIME_MINUTE};

	SendMessageW(window, AUDIT_REOPEN, 0, 0);
	minute = edit(client, calendar, L"Minute", NULL);
	check_value(minute, L"15");
	CHECK(find_named(client, calendar, L"Second") == NULL);
	HR(IUIAutomationValuePattern_SetValue(minute, L"45"));
	SendMessageW(window, AUDIT_CLOCK_STATE, 0, (LPARAM)&state);
	cancel = button(client, calendar, L"Cancel");
	HR(IUIAutomationInvokePattern_Invoke(cancel));
	state.open = 0;
	state.cancels = 1;
	SendMessageW(window, AUDIT_CLOCK_STATE, 0, (LPARAM)&state);
	IUIAutomationInvokePattern_Release(cancel);
	IUIAutomationValuePattern_Release(minute);
}

static void check_dual_toolbar(HWND window, IUIAutomation* client, IUIAutomationElement* calendar, int datetime)
{
	IUIAutomationInvokePattern *next, *prev, *start_next, *start_prev;
	IUIAutomationElement* day;

	SendMessageW(window, AUDIT_REOPEN, 0, 0);
	next = button(client, calendar, L"Next end month");
	prev = button(client, calendar, L"Previous end month");
	start_next = button(client, calendar, L"Next start month");
	start_prev = button(client, calendar, L"Previous start month");
	HR(IUIAutomationInvokePattern_Invoke(next));
	CHECK(find_named(client, calendar, L"2026-07-20") == NULL);
	day = find_named(client, calendar, L"2026-08-20");
	CHECK(day != NULL);
	IUIAutomationElement_Release(day);
	HR(IUIAutomationInvokePattern_Invoke(prev));
	HR(IUIAutomationInvokePattern_Invoke(start_prev));
	day = find_named(client, calendar, L"2026-05-20");
	CHECK(day != NULL);
	IUIAutomationElement_Release(day);
	HR(IUIAutomationInvokePattern_Invoke(start_next));
	SendMessageW(window, AUDIT_RANGE_STATE, 3, 4);
	if (datetime) {
		IUIAutomationValuePattern* start = edit(client, calendar, L"Start hour", NULL);
		IUIAutomationValuePattern* end = edit(client, calendar, L"End hour", NULL);
		check_value(start, L"09");
		check_value(end, L"16");
		IUIAutomationValuePattern_Release(start);
		IUIAutomationValuePattern_Release(end);
	}
	IUIAutomationInvokePattern_Release(start_prev);
	IUIAutomationInvokePattern_Release(start_next);
	IUIAutomationInvokePattern_Release(prev);
	IUIAutomationInvokePattern_Release(next);
}

static void check_header_selectors(HWND window, IUIAutomation* client, IUIAutomationElement* calendar)
{
	IUIAutomationElement* year = find_named(client, calendar, L"Choose year");
	IUIAutomationElement* month = find_named(client, calendar, L"Choose month");
	IUIAutomationInvokePattern *year_invoke, *month_invoke, *option;
	RECT year_bounds, month_bounds;
	CHECK(year != NULL && month != NULL);
	year_invoke = invoke_pattern(year);
	month_invoke = invoke_pattern(month);
	year_bounds = visible_bounds(year);
	month_bounds = visible_bounds(month);
	CHECK(year_invoke != NULL && month_invoke != NULL && year_bounds.right <= month_bounds.left &&
		year_bounds.top == month_bounds.top && year_bounds.bottom == month_bounds.bottom);
	HR(IUIAutomationElement_SetFocus(year));
	check_focused(year, TRUE);
	HR(IUIAutomationInvokePattern_Invoke(year_invoke));
	option = button(client, calendar, L"2028");
	HR(IUIAutomationInvokePattern_Invoke(option));
	IUIAutomationInvokePattern_Release(option);
	IUIAutomationInvokePattern_Release(month_invoke);
	IUIAutomationElement_Release(month);
	month = find_named(client, calendar, L"Choose month");
	month_invoke = invoke_pattern(month);
	CHECK(month_invoke != NULL);
	HR(IUIAutomationInvokePattern_Invoke(month_invoke));
	option = button(client, calendar, L"2028-11");
	HR(IUIAutomationInvokePattern_Invoke(option));
	IUIAutomationInvokePattern_Release(option);
	{
		IUIAutomationElement* day = find_named(client, calendar, L"2028-11-20");
		CHECK(day != NULL);
		IUIAutomationElement_Release(day);
	}
	SendMessageW(window, AUDIT_STATE, 0, 0);
	SendMessageW(window, AUDIT_CLOSE, 0, 0);
	SendMessageW(window, AUDIT_REOPEN, 0, 0);
	CHECK(IUIAutomationInvokePattern_Invoke(year_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE &&
		IUIAutomationInvokePattern_Invoke(month_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	SendMessageW(window, AUDIT_STATE, 0, 0);
	IUIAutomationInvokePattern_Release(year_invoke);
	IUIAutomationInvokePattern_Release(month_invoke);
	IUIAutomationElement_Release(year);
	IUIAutomationElement_Release(month);
}

typedef struct client_args_t {
	HWND window;
	int scenario;
} client_args_t;

typedef struct time_probe_t {
	IUIAutomationPropertyChangedEventHandler handler;
	LONG refs, count, value, unexpected;
} time_probe_t;

static ULONG STDMETHODCALLTYPE time_probe_addref(IUIAutomationPropertyChangedEventHandler* handler)
{
	return (ULONG)InterlockedIncrement(&((time_probe_t*)handler)->refs);
}

static ULONG STDMETHODCALLTYPE time_probe_release(IUIAutomationPropertyChangedEventHandler* handler)
{
	return (ULONG)InterlockedDecrement(&((time_probe_t*)handler)->refs);
}

static HRESULT STDMETHODCALLTYPE time_probe_query(IUIAutomationPropertyChangedEventHandler* handler, REFIID id, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(id, &IID_IUnknown) && !IsEqualIID(id, &IID_IUIAutomationPropertyChangedEventHandler)) return E_NOINTERFACE;
	*out = handler;
	time_probe_addref(handler);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE time_probe_changed(IUIAutomationPropertyChangedEventHandler* handler,
	IUIAutomationElement* sender, PROPERTYID id, VARIANT value)
{
	(void)sender;
	time_probe_t* probe = (time_probe_t*)handler;
	if (id != UIA_ValueValuePropertyId || value.vt != VT_BSTR || !value.bstrVal || SysStringLen(value.bstrVal) > 2) {
		InterlockedIncrement(&probe->unexpected);
		return S_OK;
	}
	InterlockedExchange(&probe->value, value.bstrVal[0] | (value.bstrVal[0] ? value.bstrVal[1] << 16 : 0));
	InterlockedIncrement(&probe->count);
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl time_probe_vtbl = {
	time_probe_query, time_probe_addref, time_probe_release, time_probe_changed,
};

static void expect_time_events(time_probe_t* probes, const int expected[6])
{
	DWORD start = GetTickCount();
	int found;
	do {
		found = 1;
		for (int i = 0; i < 6; ++i) found &= InterlockedCompareExchange(&probes[i].count, 0, 0) >= expected[i];
		if (!found) Sleep(10);
	} while (!found && GetTickCount() - start < 2000);
	Sleep(100);
	for (int i = 0; i < 6; ++i) {
		LONG count = InterlockedCompareExchange(&probes[i].count, 0, 0);
		if (count != expected[i]) fprintf(stderr, "DatePicker time field %d: received %ld value events, expected %d\n", i, count, expected[i]);
		CHECK(count == expected[i] && InterlockedCompareExchange(&probes[i].unexpected, 0, 0) == 0);
	}
}

static void expect_time_payload(time_probe_t* probe, const wchar_t* text)
{
	LONG packed = text[0] | (text[0] ? text[1] << 16 : 0);
	CHECK(InterlockedCompareExchange(&probe->value, 0, 0) == packed);
}

static void check_time_events(HWND window, IUIAutomation* client, IUIAutomationElement* panel)
{
	static const wchar_t* const names[] = {L"Start hour", L"Start minute", L"Start second", L"End hour", L"End minute", L"End second"};
	static time_probe_t probes[6];
	IUIAutomationElement* fields[6];
	IUIAutomationValuePattern* patterns[6];
	PROPERTYID property = UIA_ValueValuePropertyId;

	for (int i = 0; i < 6; ++i) {
		patterns[i] = edit(client, panel, names[i], &fields[i]);
		probes[i].handler.lpVtbl = &time_probe_vtbl;
		probes[i].refs = 1;
		HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, fields[i], TreeScope_Element, NULL,
			&probes[i].handler, &property, 1));
	}
	HR(IUIAutomationElement_SetFocus(fields[0]));
	expect_time_events(probes, (int[6]){0});
	SendMessageW(window, AUDIT_TEXT, '1', 0);
	expect_time_events(probes, (int[6]){1});
	expect_time_payload(&probes[0], L"1");
	SendMessageW(window, AUDIT_TEXT, '2', 0);
	expect_time_events(probes, (int[6]){2});
	expect_time_payload(&probes[0], L"12");
	SendMessageW(window, AUDIT_TIME_KEY, XUI_KEY_ENTER, 0);
	expect_time_events(probes, (int[6]){2});
	HR(IUIAutomationElement_SetFocus(fields[0]));
	SendMessageW(window, AUDIT_TEXT, '1', 0);
	expect_time_events(probes, (int[6]){3});
	SendMessageW(window, AUDIT_TIME_KEY, XUI_KEY_ESCAPE, 0);
	expect_time_events(probes, (int[6]){4});
	expect_time_payload(&probes[0], L"12");

	SendMessageW(window, AUDIT_TIME_WHEEL, 1, 1);
	expect_time_events(probes, (int[6]){4, 0, 0, 0, 1});
	expect_time_payload(&probes[4], L"01");
	HR(IUIAutomationValuePattern_SetValue(patterns[4], L"25"));
	HR(IUIAutomationValuePattern_SetValue(patterns[5], L"07"));
	expect_time_events(probes, (int[6]){4, 0, 0, 0, 2, 1});
	expect_time_payload(&probes[4], L"25");
	expect_time_payload(&probes[5], L"07");
	HR(IUIAutomationValuePattern_SetValue(patterns[4], L"25"));
	expect_time_events(probes, (int[6]){4, 0, 0, 0, 2, 1});
	HR(IUIAutomationValuePattern_SetValue(patterns[0], L"23"));
	expect_time_events(probes, (int[6]){5, 1, 1, 1, 3, 2});
	const wchar_t* const promoted[] = {L"18", L"25", L"07", L"23", L"00", L"00"};
	for (int i = 0; i < 6; ++i) {
		expect_time_payload(&probes[i], promoted[i]);
		check_value(patterns[i], promoted[i]);
	}

	SendMessageW(window, AUDIT_REPLACE_DRAFT, 0, 0);
	HR(IUIAutomationValuePattern_SetValue(patterns[4], L"09"));
	expect_time_events(probes, (int[6]){5, 1, 1, 1, 3, 2});
	check_stale_value(fields[4], patterns[4]);
	for (int i = 0; i < 6; ++i) {
		HR(IUIAutomation_RemovePropertyChangedEventHandler(client, fields[i], &probes[i].handler));
		IUIAutomationValuePattern_Release(patterns[i]);
		IUIAutomationElement_Release(fields[i]);
	}
	IUIAutomationValuePattern* fresh = edit(client, panel, L"Start hour", NULL);
	check_value(fresh, L"08");
	IUIAutomationValuePattern_Release(fresh);
	puts("DatePicker time events: keyboard, wheel, UIA, range normalization and retired draft passed");
}

static DWORD WINAPI client_thread(void* argument)
{
	const client_args_t* args = (const client_args_t*)argument;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *calendar;
	int clock = args->scenario == CLOCK || args->scenario == CLOCK_RANGE || args->scenario == TIME_EVENTS;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, args->window, &host));
	CHECK(host != NULL);
	calendar = find_named(client, host, clock ? L"Time picker panel" : L"Calendar");
	if (!calendar && clock) calendar = find_named(client, host, L"Date picker panel");
	CHECK(calendar != NULL);
	switch (args->scenario) {
	case SINGLE:
		check_single(args->window, client, calendar);
		check_datetime_field(args->window, client, calendar);
		break;
	case DATE_RANGE:
	case DATETIME_RANGE:
		check_range(args->window, client, host, calendar);
		check_dual_toolbar(args->window, client, calendar, args->scenario == DATETIME_RANGE);
		break;
	case TOOLBAR:
		check_toolbar(args->window, client, calendar);
		break;
	case CLOCK:
		check_clock(args->window, client, calendar);
		break;
	case CLOCK_RANGE:
		check_clock_range(args->window, client, calendar);
		break;
	case TODAY_POINTER:
		SendMessageW(args->window, AUDIT_CLICK_TODAY, 0, 0);
		check_today_choice(args->window, client, calendar);
		break;
	case SELECTORS:
		check_header_selectors(args->window, client, calendar);
		break;
	case TIME_EVENTS:
		check_time_events(args->window, client, calendar);
		break;
	}
	IUIAutomationElement_Release(calendar);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

static HANDLE start_remote_client(HWND window, wchar_t* desktop_name)
{
	wchar_t executable[MAX_PATH], command[MAX_PATH + 80];
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
	PROCESS_INFORMATION child;
	DWORD length = GetModuleFileNameW(NULL, executable, MAX_PATH);
	CHECK(length > 0 && length < MAX_PATH);
	CHECK(swprintf(command, sizeof(command) / sizeof(command[0]), L"\"%ls\" --time-event-client %llu",
		executable, (unsigned long long)(UINT_PTR)window) > 0);
	CHECK(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	return child.hProcess;
}

int main(int argc, char** argv)
{
	if (argc == 3 && strcmp(argv[1], "--time-event-client") == 0) {
		client_args_t args = {.window = (HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), .scenario = TIME_EVENTS};
		return (int)client_thread(&args);
	}
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.DatePicker.UIA.Probe"};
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
		XUI_DATE_PICKER_MODE_DATETIME_RANGE, XUI_DATE_PICKER_MODE_DATE, XUI_DATE_PICKER_MODE_TIME,
		XUI_DATE_PICKER_MODE_TIME_RANGE, XUI_DATE_PICKER_MODE_DATE, XUI_DATE_PICKER_MODE_DATE, XUI_DATE_PICKER_MODE_TIME_RANGE};
	const char* names[] = {"datetime", "date-range", "datetime-range", "toolbar", "clock", "clock-range", "today-pointer", "selectors",
		"time-events"};
	unsigned int i;
	int ran = 0;

	CHECK(argc <= 2);
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-DatePicker-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop != NULL && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	for (i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
		xui_date_picker_desc_t desc = {.iSize = sizeof(desc), .iMode = modes[i], .bHasValue = 1};
		int date_only = i == DATE_RANGE || i == TOOLBAR || i == SELECTORS;
		/* Run the cross-process subscriber in a fresh UIA/COM session. */
		if (argc == 1 && i == TIME_EVENTS) continue;
		if (argc == 2 && strcmp(argv[1], names[i]) != 0) continue;
		++ran;
		if (i == CLOCK || i == CLOCK_RANGE || i == TIME_EVENTS) {
			committed = i == CLOCK ? clock_time(12, 15, 30) : clock_time(8, 0, 0);
			minimum = clock_time(12, 10, 5);
			desc.bHasMin = i == CLOCK;
			desc.bShowSecond = i == CLOCK || i == TIME_EVENTS;
			if (i != CLOCK) {
				desc.tStart = committed;
				desc.tEnd = range_end = clock_time(18, 0, 0);
				desc.bHasRangeValue = 1;
			}
		} else if (i == TODAY_POINTER) {
			CHECK(xrtTimeAdd(xrtDatePart(xrtNow()), -6, XTIME_UNIT_MONTH, &committed));
		} else {
			CHECK(xrtDateTime(2026, 5, 20, date_only ? 0 : 9, 0, 0, 0, &committed));
			CHECK(xrtDateTime(2026, 5, 12, 12, 15, 0, 0, &minimum));
			desc.bHasMin = i != TOOLBAR;
			desc.bNullable = i == TOOLBAR;
		}
		desc.tValue = committed;
		desc.tMin = minimum;
		if (i == DATE_RANGE || i == DATETIME_RANGE) {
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
		args = (client_args_t){.window = window, .scenario = i};
		started = GetTickCount();
		if (i == TIME_EVENTS) ShowWindow(window, SW_SHOWNOACTIVATE);
		thread = i == TIME_EVENTS ? start_remote_client(window, desktop_name) : CreateThread(NULL, 0, client_thread, &args, 0, NULL);
		CHECK(thread != NULL);
		while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
			if (GetTickCount() - started >= 20000) {
				if (i == TIME_EVENTS) (void)TerminateProcess(thread, 1);
				CHECK(0 && "UIA client timed out");
			}
			(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
			while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
		}
		CHECK((i == TIME_EVENTS ? GetExitCodeProcess(thread, &result) : GetExitCodeThread(thread, &result)) && result == 0);
		CloseHandle(thread);
		xuiDestroy(context);
		DestroyWindow(window);
		printf("DatePicker UIA %s (mode %d) passed\n", names[i], modes[i]);
	}
	CHECK(ran != 0);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("DatePicker UIA: %d scenario(s) passed\n", ran);
	return 0;
}
