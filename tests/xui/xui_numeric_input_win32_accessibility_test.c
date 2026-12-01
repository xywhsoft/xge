#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <imm.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "NumericInput UIA setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) REQUIRE(SUCCEEDED(c))
#define OK(c) REQUIRE((c) == XUI_OK)
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "NumericInput UIA line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

enum { AUDIT_KEY = WM_APP + 1, AUDIT_TEXT, AUDIT_SPINNER, AUDIT_FOCUS, AUDIT_READONLY, AUDIT_ENABLE,
	AUDIT_SET, AUDIT_REENTER, AUDIT_REENTER_FORMAT, AUDIT_DESTROY_ON_CHANGE, AUDIT_CHANGES, AUDIT_TICK, AUDIT_PUMP_INPUT,
	AUDIT_FORMAT, AUDIT_DRAFT, AUDIT_BATCH, AUDIT_PASSWORD, AUDIT_RANGE_PROPERTIES };

enum { PROPS_CHANGE, PROPS_NOOP, PROPS_REENTER, PROPS_ROUND_TRIP, PROPS_INTEGER_OFF, PROPS_RESET,
	PROPS_READONLY_ON, PROPS_READONLY_OFF, PROPS_CLAMP };

typedef struct change_state {
	int calls, count, mismatches;
	float last;
} change_state;

static xui_context context;
static xui_widget numeric, editor, other, container;
static change_state changes;
static int checks, failures, replace_on_clear, replace_on_format, change_props_on_format, destroy_on_change;
static char fixed_text[2][6] = {"fixed", "fixed"};
static float value_seen_in_formatter;

static int format_units(float value, char* text, int capacity, void* user)
{
	if (user && change_props_on_format) {
		change_props_on_format = 0;
		OK(xuiNumericInputSetRange(numeric, 2.5f, 8.5f));
		OK(xuiNumericInputSetStep(numeric, 6));
	}
	if (user && replace_on_format) {
		int keep_current = replace_on_format == 2;
		replace_on_format = 0;
		value_seen_in_formatter = xuiNumericInputGetValue(numeric);
		OK(xuiNumericInputSetText(numeric, keep_current ? "5" : "7"));
		OK(xuiNumericInputCommit(numeric));
	}
	return snprintf(text, (size_t)capacity, "%.0f units", (double)value);
}

static int format_constant(float value, char* text, int capacity, void* user)
{
	(void)value;
	return snprintf(text, (size_t)capacity, "%s", (const char*)user);
}

static void changed(xui_widget widget, float value, void* user)
{
	char expected[32];
	(void)user;
	++changes.calls;
	changes.last = value;
	format_units(value, expected, sizeof(expected), NULL);
	if (xuiNumericInputGetValue(widget) != value || strcmp(xuiNumericInputGetText(widget), expected) != 0)
		++changes.mismatches;
	if (destroy_on_change) {
		xuiWidgetDestroy(widget);
		numeric = NULL;
	}
}

static void error_changed(xui_widget widget, int error, void* user)
{
	(void)user;
	if (!error && replace_on_clear) {
		replace_on_clear = 0;
		OK(xuiNumericInputSetText(widget, "7"));
		OK(xuiNumericInputCommit(widget));
	}
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_KEY:
		OK(xuiInputKeyDown(context, (int)wp, (uint32_t)lp));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiInputKeyUp(context, (int)wp, 0));
		OK(xuiDispatchPendingEvents(context));
		return 0;
	case AUDIT_TEXT:
		OK(xuiInputText(context, (uint32_t)wp));
		OK(xuiDispatchPendingEvents(context));
		return 0;
	case AUDIT_SPINNER: {
		xui_rect_t button = xuiNumericInputGetButtonRect(numeric, (int)wp);
		xui_rect_t bounds = xuiWidgetGetWorldRect(numeric);
		int x = (int)(bounds.fX + button.fX + button.fW * 0.5f);
		int y = (int)(bounds.fY + button.fY + button.fH * 0.5f);
		REQUIRE(button.fW > 0 && button.fH > 0);
		OK(xuiInputPointerMove(context, x, y, 0));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0));
		OK(xuiDispatchPendingEvents(context));
		return 0;
	}
	case AUDIT_FOCUS: return xuiGetFocusWidget(context) == editor;
	case AUDIT_READONLY: OK(xuiNumericInputSetReadonly(numeric, wp != 0)); return 0;
	case AUDIT_ENABLE: OK(xuiWidgetSetEnabled(container, wp != 0)); return 0;
	case AUDIT_SET: OK(xuiNumericInputSetValue(numeric, (float)wp)); return 0;
	case AUDIT_FORMAT:
		if (wp) OK(xuiNumericInputSetFormatter(numeric, format_constant, fixed_text[wp == 1 ? 0 : 1]));
		else OK(xuiNumericInputSetFormatter(numeric, format_units, numeric));
		return 0;
	case AUDIT_DRAFT: OK(xuiNumericInputSetText(numeric, "05")); return 0;
	case AUDIT_PASSWORD:
		OK(xuiInputSetPassword(editor, wp != 0));
		if (wp) OK(xuiNumericInputSetText(numeric, "private"));
		return 0;
	case AUDIT_RANGE_PROPERTIES: {
		xui_call_scope_t scope = {0};
		OK(xuiCallScopeBegin(context, &scope));
		switch (wp) {
		case PROPS_CHANGE:
			OK(xuiWidgetSetAccessibleDescription(numeric, "Range audit"));
			OK(xuiNumericInputSetRange(numeric, 2.25f, 8.75f));
			OK(xuiNumericInputSetStep(numeric, 3));
			OK(xuiNumericInputSetStep(numeric, 4));
			break;
		case PROPS_NOOP:
			OK(xuiNumericInputSetRange(numeric, 8.5f, 2.5f));
			OK(xuiNumericInputSetStep(numeric, 4));
			OK(xuiNumericInputSetInteger(numeric, 1));
			OK(xuiNumericInputSetReadonly(numeric, 0));
			REQUIRE(xuiNumericInputSetRange(numeric, 3.25f, 3.75f) == XUI_ERROR_INVALID_ARGUMENT);
			REQUIRE(xuiNumericInputSetStep(numeric, -1) == XUI_ERROR_INVALID_ARGUMENT);
			break;
		case PROPS_REENTER:
			change_props_on_format = 1;
			OK(xuiNumericInputSetRange(numeric, 1, 10));
			REQUIRE(!change_props_on_format);
			break;
		case PROPS_ROUND_TRIP:
			OK(xuiNumericInputSetRange(numeric, 1, 10));
			OK(xuiNumericInputSetStep(numeric, 2));
			OK(xuiNumericInputSetReadonly(numeric, 1));
			OK(xuiNumericInputSetRange(numeric, 2.5f, 8.5f));
			OK(xuiNumericInputSetStep(numeric, 6));
			OK(xuiNumericInputSetReadonly(numeric, 0));
			break;
		case PROPS_INTEGER_OFF: OK(xuiNumericInputSetInteger(numeric, 0)); break;
		case PROPS_RESET:
			OK(xuiNumericInputSetInteger(numeric, 1));
			OK(xuiNumericInputSetRange(numeric, 1.25f, 9.75f));
			OK(xuiNumericInputSetStep(numeric, 2));
			break;
		case PROPS_READONLY_ON: OK(xuiNumericInputSetReadonly(numeric, 1)); break;
		case PROPS_READONLY_OFF: OK(xuiNumericInputSetReadonly(numeric, 0)); break;
		case PROPS_CLAMP: OK(xuiNumericInputSetRange(numeric, 2, 4)); break;
		default: REQUIRE(0);
		}
		OK(xuiCallScopeEnd(&scope));
		return 0;
	}
	case AUDIT_BATCH: {
		xui_call_scope_t scope = {0};
		OK(xuiCallScopeBegin(context, &scope));
		OK(xuiNumericInputSetValue(numeric, 8));
		OK(xuiNumericInputSetValue(numeric, (float)wp));
		OK(xuiCallScopeEnd(&scope));
		return 0;
	}
	case AUDIT_REENTER:
		OK(xuiNumericInputSetText(numeric, "bad"));
		OK(xuiNumericInputCommit(numeric));
		REQUIRE(xuiNumericInputGetError(numeric));
		replace_on_clear = 1;
		return 0;
	case AUDIT_REENTER_FORMAT: replace_on_format = wp ? (int)wp : 1; return 0;
	case AUDIT_DESTROY_ON_CHANGE: destroy_on_change = 1; return 0;
	case AUDIT_CHANGES:
		*(change_state*)lp = changes;
		((change_state*)lp)->count = numeric ? xuiNumericInputGetChangeCount(numeric) : -1;
		if (wp) return (LRESULT)value_seen_in_formatter;
		return 0;
	case AUDIT_TICK: OK(xuiUpdate(context, 0.0f)); return 0;
	case AUDIT_PUMP_INPUT: OK(xuiDispatchPendingEvents(context)); return 0;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &result));
	IUIAutomationCondition_Release(condition);
	return result;
}

static void check_value(IUIAutomationValuePattern* value, IUIAutomationRangeValuePattern* range,
	const wchar_t* expected_text, double expected_number)
{
	BSTR text = NULL;
	double number;
	HR(IUIAutomationValuePattern_get_CurrentValue(value, &text));
	if (!text || wcscmp(text, expected_text) != 0)
		fprintf(stderr, "  Value: expected '%ls', got '%ls'\n", expected_text, text ? text : L"(null)");
	CHECK(text && wcscmp(text, expected_text) == 0);
	SysFreeString(text);
	HR(IUIAutomationRangeValuePattern_get_CurrentValue(range, &number));
	if (number != expected_number) fprintf(stderr, "  RangeValue: expected %g, got %g\n", expected_number, number);
	CHECK(number == expected_number);
}

enum { PROP_MIN, PROP_MAX, PROP_SMALL, PROP_LARGE, PROP_RANGE_READONLY, PROP_VALUE_READONLY, PROP_COUNT };
static const PROPERTYID setting_ids[PROP_COUNT] = {UIA_RangeValueMinimumPropertyId, UIA_RangeValueMaximumPropertyId,
	UIA_RangeValueSmallChangePropertyId, UIA_RangeValueLargeChangePropertyId,
	UIA_RangeValueIsReadOnlyPropertyId, UIA_ValueIsReadOnlyPropertyId};

typedef struct property_probe {
	IUIAutomationPropertyChangedEventHandler iface;
	LONG64 range_bits;
	LONG refs, range_events, text_events, bad_payload;
	wchar_t text[32];
	struct { int count; double value; } settings[PROP_COUNT];
} property_probe;

static SRWLOCK payload_lock = SRWLOCK_INIT;

static ULONG STDMETHODCALLTYPE probe_addref(IUIAutomationPropertyChangedEventHandler* iface)
{ return (ULONG)InterlockedIncrement(&((property_probe*)iface)->refs); }
static ULONG STDMETHODCALLTYPE probe_release(IUIAutomationPropertyChangedEventHandler* iface)
{ return (ULONG)InterlockedDecrement(&((property_probe*)iface)->refs); }

static HRESULT STDMETHODCALLTYPE probe_query(IUIAutomationPropertyChangedEventHandler* iface, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationPropertyChangedEventHandler))
		return E_NOINTERFACE;
	*out = iface;
	probe_addref(iface);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE probe_event(IUIAutomationPropertyChangedEventHandler* iface,
	IUIAutomationElement* sender, PROPERTYID property, VARIANT value)
{
	property_probe* probe = (property_probe*)iface;
	(void)sender;
	if (property == UIA_RangeValueValuePropertyId) {
		if (value.vt == VT_R8) {
			LONG64 bits;
			memcpy(&bits, &value.dblVal, sizeof(bits));
			InterlockedExchange64(&probe->range_bits, bits);
		} else InterlockedIncrement(&probe->bad_payload);
		InterlockedIncrement(&probe->range_events);
	}
	if (property == UIA_ValueValuePropertyId) {
		if (value.vt == VT_BSTR && value.bstrVal && SysStringLen(value.bstrVal) < 32) {
			AcquireSRWLockExclusive(&payload_lock);
			wcscpy(probe->text, value.bstrVal);
			ReleaseSRWLockExclusive(&payload_lock);
		} else InterlockedIncrement(&probe->bad_payload);
		InterlockedIncrement(&probe->text_events);
	}
	for (int i = 0; i < PROP_COUNT; ++i) {
		if (property != setting_ids[i]) continue;
		AcquireSRWLockExclusive(&payload_lock);
		if (i < PROP_RANGE_READONLY && value.vt == VT_R8)
			probe->settings[i].value = value.dblVal;
		else if (i >= PROP_RANGE_READONLY && value.vt == VT_BOOL)
			probe->settings[i].value = value.boolVal != VARIANT_FALSE;
		else InterlockedIncrement(&probe->bad_payload);
		++probe->settings[i].count;
		ReleaseSRWLockExclusive(&payload_lock);
		break;
	}
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl probe_vtbl = {
	probe_query, probe_addref, probe_release, probe_event
};
static property_probe events = {.iface = {&probe_vtbl}, .refs = 1};

static void check_value_events(HWND window, int expected, double number, const wchar_t* text)
{
	DWORD started = GetTickCount();
	SendMessageW(window, AUDIT_TICK, 0, 0);
	while (((expected && !InterlockedCompareExchange(&events.range_events, 0, 0)) ||
	        (text && !InterlockedCompareExchange(&events.text_events, 0, 0))) && GetTickCount() - started < 600)
		Sleep(10);
	Sleep(100);
	CHECK(InterlockedExchange(&events.range_events, 0) == expected);
	if (expected) {
		LONG64 bits = InterlockedCompareExchange64(&events.range_bits, 0, 0);
		double actual;
		memcpy(&actual, &bits, sizeof(actual));
		CHECK(actual == number);
	}
	CHECK(InterlockedExchange(&events.text_events, 0) == (text != NULL));
	if (text) {
		AcquireSRWLockShared(&payload_lock);
		if (wcscmp(events.text, text) != 0)
			fprintf(stderr, "  Value event: expected '%ls', got '%ls'\n", text, events.text);
		CHECK(wcscmp(events.text, text) == 0);
		ReleaseSRWLockShared(&payload_lock);
	}
	CHECK(!InterlockedCompareExchange(&events.bad_payload, 0, 0));
}

static void check_setting_events(HWND window, const char* label, unsigned mask, const double* expected)
{
	DWORD started = GetTickCount();
	unsigned seen;
	SendMessageW(window, AUDIT_TICK, 0, 0);
	do {
		seen = 0;
		AcquireSRWLockShared(&payload_lock);
		for (int i = 0; i < PROP_COUNT; ++i)
			if (events.settings[i].count) seen |= 1u << i;
		ReleaseSRWLockShared(&payload_lock);
		if ((seen & mask) == mask) break;
		Sleep(10);
	} while (GetTickCount() - started < 600);
	Sleep(100);
	AcquireSRWLockExclusive(&payload_lock);
	for (int i = 0; i < PROP_COUNT; ++i) {
		int wanted = (mask >> i) & 1u;
		int correct = events.settings[i].count == wanted && (!wanted || events.settings[i].value == expected[i]);
		if (!correct)
			fprintf(stderr, "  %s property %d: expected %d event(s), value %g; got %d, value %g\n",
				label, (int)setting_ids[i], wanted, expected[i], events.settings[i].count, events.settings[i].value);
		CHECK(correct);
	}
	memset(events.settings, 0, sizeof(events.settings));
	ReleaseSRWLockExclusive(&payload_lock);
	CHECK(!InterlockedCompareExchange(&events.bad_payload, 0, 0));
}

static void check_range_properties(HWND window, IUIAutomationValuePattern* value, IUIAutomationRangeValuePattern* range)
{
	const unsigned bounds = (1u << PROP_MIN) | (1u << PROP_MAX);
	const unsigned steps = (1u << PROP_SMALL) | (1u << PROP_LARGE);
	const unsigned readonly = (1u << PROP_RANGE_READONLY) | (1u << PROP_VALUE_READONLY);
	const struct {
		WPARAM command;
		const char* label;
		unsigned mask;
		double expected[PROP_COUNT];
	} cases[] = {
		{PROPS_CHANGE, "range/step coalesced", bounds | steps, {3, 8, 4, 4, 0, 0}},
		{PROPS_NOOP, "effective no-op/rejected", 0, {3, 8, 4, 4, 0, 0}},
		{PROPS_REENTER, "formatter reentry", steps, {3, 8, 6, 6, 0, 0}},
		{PROPS_ROUND_TRIP, "round trip", 0, {3, 8, 6, 6, 0, 0}},
		{PROPS_INTEGER_OFF, "fractional bounds", bounds, {2.5, 8.5, 6, 6, 0, 0}},
		{PROPS_RESET, "restore original range/step", bounds | steps, {2, 9, 2, 2, 0, 0}},
		{PROPS_READONLY_ON, "readonly on", readonly, {2, 9, 2, 2, 1, 1}},
		{PROPS_READONLY_OFF, "readonly off", readonly, {2, 9, 2, 2, 0, 0}},
		{PROPS_CLAMP, "clamp maximum", 1u << PROP_MAX, {2, 4, 2, 2, 0, 0}},
		{PROPS_RESET, "restore bounds", 1u << PROP_MAX, {2, 9, 2, 2, 0, 0}},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
		double number;
		BOOL flag;
		const double* expected = cases[i].expected;
		SendMessageW(window, AUDIT_RANGE_PROPERTIES, cases[i].command, 0);
		HR(IUIAutomationRangeValuePattern_get_CurrentMinimum(range, &number)); CHECK(number == expected[PROP_MIN]);
		HR(IUIAutomationRangeValuePattern_get_CurrentMaximum(range, &number)); CHECK(number == expected[PROP_MAX]);
		HR(IUIAutomationRangeValuePattern_get_CurrentSmallChange(range, &number)); CHECK(number == expected[PROP_SMALL]);
		HR(IUIAutomationRangeValuePattern_get_CurrentLargeChange(range, &number)); CHECK(number == expected[PROP_LARGE]);
		HR(IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(range, &flag)); CHECK(!!flag == expected[PROP_RANGE_READONLY]);
		HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &flag)); CHECK(!!flag == expected[PROP_VALUE_READONLY]);
		check_setting_events(window, cases[i].label, cases[i].mask, expected);
		if (cases[i].command == PROPS_CLAMP) {
			check_value(value, range, L"4 units", 4);
			check_value_events(window, 1, 4, L"4 units");
		} else {
			check_value_events(window, 0, 0, NULL);
		}
	}
	SendMessageW(window, AUDIT_SET, 5, 0);
	check_value_events(window, 1, 5, L"5 units");
}

static change_state read_changes(HWND window)
{
	change_state state = {0};
	SendMessageW(window, AUDIT_CHANGES, 0, (LPARAM)&state);
	return state;
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *edit, *child, *next;
	IUIAutomationValuePattern* value = NULL;
	IUIAutomationRangeValuePattern* range = NULL;
	PROPERTYID properties[2 + PROP_COUNT] = {UIA_RangeValueValuePropertyId, UIA_ValueValuePropertyId};
	CONTROLTYPEID role;
	change_state before, after;
	BOOL flag;
	double number;
	HRESULT result;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	REQUIRE(host != NULL);
	edit = find_named(client, host, L"Audit numeric");
	REQUIRE(edit != NULL);
	child = find_named(client, edit, L"Audit numeric editor");
	next = find_named(client, host, L"Audit next");
	REQUIRE(child && next);
	HR(IUIAutomationElement_get_CurrentControlType(edit, &role)); CHECK(role == UIA_EditControlTypeId);
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_ValuePatternId, (IUnknown**)&value));
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_RangeValuePatternId, (IUnknown**)&range));
	REQUIRE(value && range);
	HR(IUIAutomationRangeValuePattern_get_CurrentMinimum(range, &number)); CHECK(number == 2);
	HR(IUIAutomationRangeValuePattern_get_CurrentMaximum(range, &number)); CHECK(number == 9);
	HR(IUIAutomationRangeValuePattern_get_CurrentSmallChange(range, &number)); CHECK(number == 2);
	HR(IUIAutomationRangeValuePattern_get_CurrentLargeChange(range, &number)); CHECK(number == 2);
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &flag)); CHECK(!flag);
	HR(IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(range, &flag)); CHECK(!flag);
	check_value(value, range, L"4 units", 4);

	HR(IUIAutomationElement_SetFocus(edit));
	CHECK(SendMessageW(window, AUDIT_FOCUS, 0, 0));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(child, &flag)); CHECK(flag);
	SendMessageW(window, AUDIT_KEY, 'A', XUI_MOD_CTRL);
	SendMessageW(window, AUDIT_TEXT, '6', 0);
	check_value(value, range, L"6", 4);
	HR(IUIAutomationElement_SetFocus(next));
	SendMessageW(window, AUDIT_PUMP_INPUT, 0, 0);
	CHECK(!SendMessageW(window, AUDIT_FOCUS, 0, 0));
	check_value(value, range, L"6 units", 6);
	HR(IUIAutomationElement_SetFocus(edit));
	SendMessageW(window, AUDIT_KEY, XUI_KEY_DOWN, 0);
	check_value(value, range, L"4 units", 4);
	SendMessageW(window, AUDIT_SPINNER, XUI_NUMERIC_INPUT_BUTTON_UP, 0);
	check_value(value, range, L"6 units", 6);
	CHECK(SendMessageW(window, AUDIT_FOCUS, 0, 0));

	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, edit, TreeScope_Element,
		NULL, &events.iface, properties, 2));
	before = read_changes(window);
	HR(IUIAutomationValuePattern_SetValue(value, L"5"));
	check_value(value, range, L"5 units", 5);
	check_value_events(window, 1, 5, L"5 units");
	after = read_changes(window);
	CHECK(after.calls == before.calls + 1 && after.count == before.count + 1 && after.last == 5);

	HR(IUIAutomationRangeValuePattern_SetValue(range, 9));
	check_value(value, range, L"9 units", 9);
	check_value_events(window, 1, 9, L"9 units");
	before = read_changes(window);
	HR(IUIAutomationRangeValuePattern_SetValue(range, 9));
	CHECK(IUIAutomationValuePattern_SetValue(value, L"bad") == E_INVALIDARG);
	CHECK(IUIAutomationValuePattern_SetValue(value, L"10") == E_INVALIDARG);
	CHECK(IUIAutomationRangeValuePattern_SetValue(range, NAN) == E_INVALIDARG);
	CHECK(IUIAutomationRangeValuePattern_SetValue(range, nextafter(9.0, INFINITY)) == E_INVALIDARG);
	CHECK(IUIAutomationRangeValuePattern_SetValue(range, nextafter(2.0, -INFINITY)) == E_INVALIDARG);
	check_value(value, range, L"9 units", 9);
	after = read_changes(window);
	CHECK(after.calls == before.calls && after.count == before.count);
	check_value_events(window, 0, 0, NULL);

	SendMessageW(window, AUDIT_FORMAT, 1, 0);
	check_value(value, range, L"fixed", 9);
	check_value_events(window, 0, 0, L"fixed");
	SendMessageW(window, AUDIT_FORMAT, 2, 0);
	check_value_events(window, 0, 0, NULL);
	SendMessageW(window, AUDIT_SET, 5, 0);
	check_value(value, range, L"fixed", 5);
	check_value_events(window, 1, 5, NULL);
	SendMessageW(window, AUDIT_FORMAT, 0, 0);
	check_value_events(window, 0, 0, L"5 units");
	SendMessageW(window, AUDIT_DRAFT, 0, 0);
	check_value(value, range, L"05", 5);
	check_value_events(window, 0, 0, L"05");
	SendMessageW(window, AUDIT_KEY, XUI_KEY_ENTER, 0);
	check_value(value, range, L"5 units", 5);
	check_value_events(window, 0, 0, L"5 units");
	SendMessageW(window, AUDIT_KEY, 'A', XUI_MOD_CTRL);
	SendMessageW(window, AUDIT_TEXT, '6', 0);
	check_value(value, range, L"6", 5);
	check_value_events(window, 0, 0, L"6");
	HR(IUIAutomationElement_SetFocus(next));
	SendMessageW(window, AUDIT_PUMP_INPUT, 0, 0);
	check_value_events(window, 1, 6, L"6 units");
	HR(IUIAutomationElement_SetFocus(edit));
	SendMessageW(window, AUDIT_BATCH, 6, 0);
	check_value_events(window, 0, 0, NULL);
	SendMessageW(window, AUDIT_BATCH, 7, 0);
	check_value_events(window, 1, 7, L"7 units");

	SendMessageW(window, AUDIT_SET, 5, 0);
	check_value_events(window, 1, 5, L"5 units");
	SendMessageW(window, AUDIT_READONLY, 1, 0);
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &flag)); CHECK(flag);
	HR(IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(range, &flag)); CHECK(flag);
	CHECK(FAILED(IUIAutomationValuePattern_SetValue(value, L"2")));
	CHECK(FAILED(IUIAutomationRangeValuePattern_SetValue(range, 2)));
	SendMessageW(window, AUDIT_KEY, XUI_KEY_DOWN, 0);
	SendMessageW(window, AUDIT_SPINNER, XUI_NUMERIC_INPUT_BUTTON_UP, 0);
	check_value(value, range, L"5 units", 5);
	SendMessageW(window, AUDIT_READONLY, 0, 0);
	SendMessageW(window, AUDIT_ENABLE, 0, 0);
	HR(IUIAutomationElement_get_CurrentIsEnabled(edit, &flag)); CHECK(!flag);
	CHECK(!SendMessageW(window, AUDIT_FOCUS, 0, 0));
	CHECK(FAILED(IUIAutomationValuePattern_SetValue(value, L"2")));
	CHECK(FAILED(IUIAutomationRangeValuePattern_SetValue(range, 2)));
	SendMessageW(window, AUDIT_SPINNER, XUI_NUMERIC_INPUT_BUTTON_UP, 0);
	check_value(value, range, L"5 units", 5);
	check_value_events(window, 0, 0, NULL);
	SendMessageW(window, AUDIT_ENABLE, 1, 0);

	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, edit, &events.iface));
	memcpy(properties + 2, setting_ids, sizeof(setting_ids));
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, edit, TreeScope_Element,
		NULL, &events.iface, properties, 2 + PROP_COUNT));
	check_range_properties(window, value, range);

	SendMessageW(window, AUDIT_REENTER, 0, 0);
	check_value_events(window, 0, 0, L"bad");
	before = read_changes(window);
	HR(IUIAutomationRangeValuePattern_SetValue(range, 6));
	check_value(value, range, L"7 units", 7);
	check_value_events(window, 1, 7, L"7 units");
	after = read_changes(window);
	CHECK(after.calls == before.calls + 1 && after.count == before.count + 1);
	CHECK(after.last == 7 && after.mismatches == 0);

	SendMessageW(window, AUDIT_SET, 5, 0);
	check_value_events(window, 1, 5, L"5 units");
	SendMessageW(window, AUDIT_REENTER_FORMAT, 0, 0);
	before = read_changes(window);
	HR(IUIAutomationRangeValuePattern_SetValue(range, 6));
	check_value(value, range, L"7 units", 7);
	check_value_events(window, 1, 7, L"7 units");
	after = read_changes(window);
	CHECK(after.calls == before.calls + 1 && after.count == before.count + 1);
	CHECK(after.last == 7 && after.mismatches == 0);
	CHECK(SendMessageW(window, AUDIT_CHANGES, 1, (LPARAM)&after) == 5);

	SendMessageW(window, AUDIT_SET, 5, 0);
	check_value_events(window, 1, 5, L"5 units");
	SendMessageW(window, AUDIT_REENTER_FORMAT, 2, 0);
	before = read_changes(window);
	HR(IUIAutomationRangeValuePattern_SetValue(range, 6));
	check_value(value, range, L"5 units", 5);
	check_value_events(window, 0, 0, NULL);
	after = read_changes(window);
	CHECK(after.calls == before.calls && after.count == before.count);

	SendMessageW(window, AUDIT_PASSWORD, 1, 0);
	HR(IUIAutomationElement_get_CurrentIsPassword(edit, &flag)); CHECK(flag);
	check_value_events(window, 0, 0, NULL);
	SendMessageW(window, AUDIT_SET, 7, 0);
	HR(IUIAutomationRangeValuePattern_get_CurrentValue(range, &number)); CHECK(number == 7);
	check_value_events(window, 1, 7, NULL);
	SendMessageW(window, AUDIT_PASSWORD, 0, 0);
	check_value(value, range, L"7 units", 7);

	SendMessageW(window, AUDIT_DESTROY_ON_CHANGE, 0, 0);
	result = IUIAutomationRangeValuePattern_SetValue(range, 8);
	CHECK(SUCCEEDED(result) || result == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(FAILED(IUIAutomationRangeValuePattern_SetValue(range, 6)));
	CHECK(FAILED(IUIAutomationValuePattern_SetValue(value, L"6")));
	IUIAutomationElement* removed = find_named(client, host, L"Audit numeric");
	CHECK(removed == NULL);
	if (removed) IUIAutomationElement_Release(removed);
	check_value_events(window, 0, 0, NULL);
	(void)IUIAutomation_RemovePropertyChangedEventHandler(client, edit, &events.iface);

	IUIAutomationRangeValuePattern_Release(range);
	IUIAutomationValuePattern_Release(value);
	IUIAutomationElement_Release(next); IUIAutomationElement_Release(child);
	IUIAutomationElement_Release(edit); IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(void)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.NumericInput.UIA.Probe"};
	xui_numeric_input_desc_t desc = {.iSize = sizeof(desc), .fMin = 1.25f, .fMax = 9.75f,
		.fValue = 4, .fStep = 2, .bInteger = 1, .bSpinnerVisible = 1};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	HWND window;
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	WCHAR desktop_name[64];
	HANDLE thread;
	MSG message;
	DWORD started, result;

	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-NumericInput-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop != NULL && SetThreadDesktop(desktop));
	REQUIRE(ImmDisableIME(0));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"Numeric input accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 530, 245, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window != NULL);
	ShowWindow(window, SW_SHOWNOACTIVATE);

	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context)); OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, 500, 200));
	OK(xuiWidgetCreate(context, &root)); OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetCreate(context, &container)); OK(xuiWidgetAddChild(root, container));
	OK(xuiWidgetSetRect(container, (xui_rect_t){0, 0, 320, 64}));
	OK(xuiNumericInputCreate(context, &numeric, &desc)); OK(xuiWidgetAddChild(container, numeric));
	OK(xuiWidgetSetRect(numeric, (xui_rect_t){14, 18, 190, 36}));
	OK(xuiWidgetSetAccessibleName(numeric, "Audit numeric"));
	editor = xuiNumericInputGetInputWidget(numeric);
	REQUIRE(editor != NULL);
	OK(xuiWidgetSetAccessibleName(editor, "Audit numeric editor"));
	OK(xuiNumericInputSetFormatter(numeric, format_units, numeric));
	OK(xuiNumericInputSetChange(numeric, changed, NULL));
	OK(xuiNumericInputSetErrorChange(numeric, error_changed, NULL));
	OK(xuiButtonCreate(context, &other, NULL)); OK(xuiWidgetAddChild(root, other));
	OK(xuiWidgetSetRect(other, (xui_rect_t){14, 80, 100, 36}));
	OK(xuiWidgetSetAccessibleName(other, "Audit next"));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 500, 200}));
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
	xuiDestroy(context); DestroyWindow(window); UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize(); SetThreadDesktop(original); CloseDesktop(desktop);
	printf("NumericInput UIA: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
