#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "ColorPicker UIA line %d: %s\n", __LINE__, #expr); ExitProcess(1); } } while (0)
#define HR(expr) do { HRESULT hr = (expr); if (FAILED(hr)) { fprintf(stderr, "ColorPicker UIA line %d: %08lx (%s)\n", __LINE__, (unsigned long)hr, #expr); ExitProcess(1); } } while (0)

enum { AUDIT_SYNC = WM_APP + 1, AUDIT_COLOR, AUDIT_KEY, AUDIT_NO_ALPHA, AUDIT_PALETTE, AUDIT_DRAFT,
	AUDIT_SET_COLOR, AUDIT_TYPE, AUDIT_CALLBACK, AUDIT_ENABLE_ALPHA, AUDIT_PUMP, AUDIT_COLOR_ENABLED,
	AUDIT_EDIT_READONLY, AUDIT_EDIT_FOCUS, AUDIT_EDIT_PROTECTED, AUDIT_EDIT_MODE, AUDIT_ROUND_TRIP,
	AUDIT_LAYOUT_GENERATION, AUDIT_COMBO_ENABLED, AUDIT_COMBO_ROUND_TRIP };
enum { AUDIT_CORE, PALETTE_DIRECT, PALETTE_CALLBACK, VALUE_EVENTS, OWNER_VALUES, COMBO_EXPANSION };
static xui_context context;
static xui_widget picker, editable_combo;
static const uint32_t initial_palette[] = {0x11223344u, 0x88776655u};
static const uint32_t replacement_palette[] = {0xaabbccddu, 0x88776655u};

static void replace_palette_on_change(xui_widget widget, uint32_t color, void* user)
{
	(void)color;
	(void)user;
	CHECK(xuiColorPickerSetPalette(widget, replacement_palette, 2) == XUI_OK);
}

static void retire_on_change(xui_widget widget, uint32_t color, void* user)
{
	(void)color;
	if (user) {
		CHECK(xuiColorPickerClose(widget) == XUI_OK && xuiColorPickerOpen(widget) == XUI_OK);
	} else {
		CHECK(xuiColorPickerSetAlphaEnabled(widget, 0) == XUI_OK);
	}
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_SYNC:
		CHECK(xuiLayout(context) == XUI_OK);
		return 0;
	case AUDIT_COLOR:
		CHECK(xuiColorPickerGetColor(picker) == (uint32_t)wp && xuiColorPickerGetChangeCount(picker) == (int)lp);
		return 0;
	case AUDIT_KEY:
		CHECK(xuiInputKeyDown(context, (int)wp, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	case AUDIT_NO_ALPHA:
		CHECK(xuiColorPickerSetAlphaEnabled(picker, 0) == XUI_OK && xuiLayout(context) == XUI_OK);
		return 0;
	case AUDIT_PALETTE:
		CHECK(xuiColorPickerSetPalette(picker, wp ? replacement_palette : initial_palette, 2) == XUI_OK);
		return 0;
	case AUDIT_DRAFT:
		for (const char* text = "456789AB"; *text; ++text)
			CHECK(xuiInputText(context, (uint32_t)*text) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
		CHECK(xuiColorPickerSetChange(picker, replace_palette_on_change, NULL) == XUI_OK);
		return 0;
	case AUDIT_SET_COLOR:
		CHECK(xuiColorPickerSetColor(picker, (uint32_t)wp) == XUI_OK);
		return 0;
	case AUDIT_TYPE:
		CHECK(xuiInputText(context, (uint32_t)wp) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	case AUDIT_CALLBACK:
		CHECK(xuiColorPickerSetChange(picker, wp ? retire_on_change : NULL, lp ? picker : NULL) == XUI_OK);
		return 0;
	case AUDIT_ENABLE_ALPHA:
		CHECK(xuiColorPickerSetAlphaEnabled(picker, 1) == XUI_OK && xuiLayout(context) == XUI_OK);
		return 0;
	case AUDIT_PUMP:
		CHECK(xuiUpdate(context, 0.0f) == XUI_OK);
		return 0;
	case AUDIT_LAYOUT_GENERATION: {
		xui_layout_stats_t stats = {.iSize = sizeof(stats)};
		CHECK(xuiRenderPrepare(context) == XUI_OK && xuiGetLayoutStats(context, &stats) == XUI_OK);
		CHECK(stats.bStabilized);
		return (LRESULT)stats.iGeneration;
	}
	case AUDIT_COLOR_ENABLED:
		CHECK(xuiWidgetSetEnabled(picker, wp != 0) == XUI_OK);
		return 0;
	case AUDIT_EDIT_READONLY:
		CHECK(xuiEditSetReadonly(editable_combo, wp != 0) == XUI_OK);
		return 0;
	case AUDIT_COMBO_ENABLED:
		CHECK(xuiWidgetSetEnabled(editable_combo, wp != 0) == XUI_OK);
		return xuiComboBoxIsOpen(editable_combo);
	case AUDIT_COMBO_ROUND_TRIP: {
		xui_call_scope_t scope = {0};
		CHECK(xuiCallScopeBegin(context, &scope) == XUI_OK);
		CHECK(xuiComboBoxOpen(editable_combo) == XUI_OK && xuiComboBoxIsOpen(editable_combo));
		CHECK(xuiComboBoxClose(editable_combo) == XUI_OK && !xuiComboBoxIsOpen(editable_combo));
		CHECK(xuiCallScopeEnd(&scope) == XUI_OK);
		return 0;
	}
	case AUDIT_EDIT_FOCUS:
		CHECK(xuiSetFocusWidget(context, xuiComboBoxGetInputWidget(editable_combo)) == XUI_OK);
		return 0;
	case AUDIT_EDIT_PROTECTED:
		CHECK(xuiInputSetPassword(xuiComboBoxGetInputWidget(editable_combo), wp != 0) == XUI_OK);
		return 0;
	case AUDIT_EDIT_MODE:
		CHECK(xuiComboBoxSetMode(editable_combo, (int)wp) == XUI_OK);
		return 0;
	case AUDIT_ROUND_TRIP: {
		xui_call_scope_t scope = {0};
		uint32_t old = xuiColorPickerGetColor(picker);
		CHECK(xuiCallScopeBegin(context, &scope) == XUI_OK);
		CHECK(xuiColorPickerSetColor(picker, 0x000100ffu) == XUI_OK);
		CHECK(xuiColorPickerSetColor(picker, old) == XUI_OK);
		CHECK(xuiCallScopeEnd(&scope) == XUI_OK);
		return 0;
	}
	}
	return DefWindowProcW(hwnd, message, wp, lp);
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	VARIANT value;
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VariantInit(&value);
	value.vt = VT_BSTR;
	value.bstrVal = SysAllocString(name);
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	VariantClear(&value);
	return element;
}

static IUnknown* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	CHECK(element != NULL);
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	CHECK(result != NULL);
	return result;
}

static void check_value(IUIAutomationValuePattern* value, const wchar_t* expected)
{
	BSTR text = NULL;
	BOOL read_only = TRUE;
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &read_only));
	HR(IUIAutomationValuePattern_get_CurrentValue(value, &text));
	CHECK(!read_only && text && wcscmp(text, expected) == 0);
	SysFreeString(text);
}

static void check_palette_identity(HWND window, IUIAutomation* client, IUIAutomationElement* host, int scenario)
{
	IUIAutomationElement* owner = find_named(client, host, L"Color picker");
	IUIAutomationExpandCollapsePattern* expand = (IUIAutomationExpandCollapsePattern*)pattern(owner, UIA_ExpandCollapsePatternId);
	IUIAutomationElement *panel, *hex, *red, *palette, *fresh;
	IUIAutomationValuePattern *hex_value, *red_value;
	IUIAutomationInvokePattern *old_invoke, *new_invoke;
	HRESULT result;
	BSTR name = NULL;
	int callback = scenario == PALETTE_CALLBACK;

	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	SendMessageW(window, AUDIT_SYNC, 0, 0);
	panel = find_named(client, host, L"Color picker panel");
	CHECK(panel != NULL);
	hex = find_named(client, panel, L"Hex color");
	red = find_named(client, panel, L"Red");
	palette = find_named(client, panel, L"Palette color #11223344");
	hex_value = (IUIAutomationValuePattern*)pattern(hex, UIA_ValuePatternId);
	red_value = (IUIAutomationValuePattern*)pattern(red, UIA_ValuePatternId);
	old_invoke = (IUIAutomationInvokePattern*)pattern(palette, UIA_InvokePatternId);
	SendMessageW(window, AUDIT_PALETTE, 0, 0);
	HR(IUIAutomationElement_get_CurrentName(palette, &name));
	CHECK(name != NULL && wcscmp(name, L"Palette color #11223344") == 0);
	SysFreeString(name);
	if (callback) {
		HR(IUIAutomationElement_SetFocus(hex));
		SendMessageW(window, AUDIT_KEY, XUI_KEY_ENTER, 0);
		SendMessageW(window, AUDIT_DRAFT, 0, 0);
		check_value(hex_value, L"456789AB");
	} else {
		SendMessageW(window, AUDIT_PALETTE, 1, 0);
	}
	result = IUIAutomationInvokePattern_Invoke(old_invoke);
	if (SUCCEEDED(result)) fprintf(stderr, "stale palette Invoke accepted (%s)\n", callback ? "edit callback" : "direct");
	CHECK(FAILED(result));
	SendMessageW(window, AUDIT_COLOR, callback ? 0x456789abu : 0xff000080u, callback);
	CHECK(FAILED(IUIAutomationInvokePattern_Invoke(old_invoke)));
	fresh = find_named(client, panel, L"Palette color #AABBCCDD");
	new_invoke = (IUIAutomationInvokePattern*)pattern(fresh, UIA_InvokePatternId);
	HR(IUIAutomationInvokePattern_Invoke(new_invoke));
	SendMessageW(window, AUDIT_COLOR, 0xaabbccddu, 1 + callback);
	check_value(hex_value, L"#AABBCCDD");
	check_value(red_value, L"170");
	IUIAutomationInvokePattern_Release(new_invoke);
	IUIAutomationInvokePattern_Release(old_invoke);
	IUIAutomationValuePattern_Release(red_value);
	IUIAutomationValuePattern_Release(hex_value);
	IUIAutomationExpandCollapsePattern_Release(expand);
	IUIAutomationElement_Release(fresh);
	IUIAutomationElement_Release(palette);
	IUIAutomationElement_Release(red);
	IUIAutomationElement_Release(hex);
	IUIAutomationElement_Release(panel);
	IUIAutomationElement_Release(owner);
}

typedef struct client_args_t {
	HWND window;
	int scenario;
} client_args_t;

enum { HEX, RED, GREEN, BLUE, ALPHA, HUE, FIELD_COUNT, EXPANSION };
static const wchar_t* const field_names[] = {L"Hex color", L"Red", L"Green", L"Blue", L"Alpha", L"Hue"};

typedef struct value_probe_t {
	IUIAutomationPropertyChangedEventHandler handler;
	SRWLOCK lock;
	LONG refs;
	int field, count, invalid;
	wchar_t text[16];
	double number;
} value_probe_t;

static ULONG STDMETHODCALLTYPE probe_addref(IUIAutomationPropertyChangedEventHandler* handler)
{
	return (ULONG)InterlockedIncrement(&((value_probe_t*)handler)->refs);
}

static ULONG STDMETHODCALLTYPE probe_release(IUIAutomationPropertyChangedEventHandler* handler)
{
	return (ULONG)InterlockedDecrement(&((value_probe_t*)handler)->refs);
}

static HRESULT STDMETHODCALLTYPE probe_query(IUIAutomationPropertyChangedEventHandler* handler, REFIID id, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(id, &IID_IUnknown) && !IsEqualIID(id, &IID_IUIAutomationPropertyChangedEventHandler)) return E_NOINTERFACE;
	*out = handler;
	probe_addref(handler);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE probe_changed(IUIAutomationPropertyChangedEventHandler* handler,
	IUIAutomationElement* sender, PROPERTYID id, VARIANT value)
{
	value_probe_t* probe = (value_probe_t*)handler;
	(void)sender;
	AcquireSRWLockExclusive(&probe->lock);
	if (probe->field == EXPANSION && id == UIA_ExpandCollapseExpandCollapseStatePropertyId && value.vt == VT_I4) {
		probe->number = value.lVal;
	} else if (probe->field == HUE && id == UIA_RangeValueValuePropertyId && value.vt == VT_R8) {
		probe->number = value.dblVal;
	} else if (probe->field != HUE && id == UIA_ValueValuePropertyId && value.vt == VT_BSTR &&
		value.bstrVal && SysStringLen(value.bstrVal) < sizeof(probe->text) / sizeof(probe->text[0])) {
		wcscpy(probe->text, value.bstrVal);
	} else {
		++probe->invalid;
	}
	++probe->count;
	ReleaseSRWLockExclusive(&probe->lock);
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl probe_vtbl = {probe_query, probe_addref, probe_release, probe_changed};

/* UIA delivers property notifications asynchronously to the other process. */
static int expect_event_counts(const char* step, value_probe_t* probes, const wchar_t* const expected[HUE],
	int hex_count, int hue_count, double hue)
{
	DWORD start = GetTickCount();
	int ready, passed = 1;
	do {
		ready = 1;
		for (int i = 0; i < FIELD_COUNT; ++i) {
			AcquireSRWLockShared(&probes[i].lock);
			ready &= probes[i].count >= (i == HUE ? hue_count : i == HEX ? hex_count : !!expected[i]);
			ReleaseSRWLockShared(&probes[i].lock);
		}
		if (!ready) Sleep(10);
	} while (!ready && GetTickCount() - start < 800);
	Sleep(100);
	fprintf(stderr, "ColorPicker UIA %s [Hex,R,G,B,A,Hue]:", step);
	for (int i = 0; i < FIELD_COUNT; ++i) {
		value_probe_t* probe = &probes[i];
		int count = i == HUE ? hue_count : i == HEX ? hex_count : !!expected[i];
		AcquireSRWLockExclusive(&probe->lock);
		fprintf(stderr, " %d/%d", probe->count, count);
		if (probe->count) {
			if (i == HUE) fprintf(stderr, "(%.3f)", probe->number);
			else fprintf(stderr, "(%ls)", probe->text);
		}
		passed &= probe->count == count && !probe->invalid && (!count ||
			(i == HUE ? fabs(probe->number - hue) < 0.001 : wcscmp(probe->text, expected[i]) == 0));
		probe->count = probe->invalid = 0;
		ReleaseSRWLockExclusive(&probe->lock);
	}
	fprintf(stderr, "%s\n", passed ? "" : " FAILED");
	return passed;
}

static int expect_events(const char* step, value_probe_t* probes, const wchar_t* const expected[HUE],
	int hue_count, double hue)
{
	return expect_event_counts(step, probes, expected, !!expected[HEX], hue_count, hue);
}

static void check_value_events(HWND window, IUIAutomation* client, IUIAutomationElement* host)
{
	IUIAutomationElement* owner = find_named(client, host, L"Color picker");
	IUIAutomationExpandCollapsePattern* expand = (IUIAutomationExpandCollapsePattern*)pattern(owner, UIA_ExpandCollapsePatternId);
	IUIAutomationElement *panel, *fields[FIELD_COUNT], *palette, *fresh;
	IUIAutomationValuePattern *hex, *red, *alpha;
	IUIAutomationRangeValuePattern* hue;
	IUIAutomationInvokePattern* invoke;
	/* Keep handlers valid until process exit, including any in-flight COM callbacks at unsubscribe. */
	static value_probe_t probes[FIELD_COUNT];
	int passed = 1;
	double number;

	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	SendMessageW(window, AUDIT_SYNC, 0, 0);
	panel = find_named(client, host, L"Color picker panel");
	CHECK(panel);
	for (int i = 0; i < FIELD_COUNT; ++i) {
		PROPERTYID property = i == HUE ? UIA_RangeValueValuePropertyId : UIA_ValueValuePropertyId;
		fields[i] = find_named(client, panel, field_names[i]);
		CHECK(fields[i]);
		probes[i].handler.lpVtbl = &probe_vtbl;
		probes[i].refs = 1;
		probes[i].field = i;
		HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, fields[i], TreeScope_Element, NULL,
			&probes[i].handler, &property, 1));
	}
	hex = (IUIAutomationValuePattern*)pattern(fields[HEX], UIA_ValuePatternId);
	red = (IUIAutomationValuePattern*)pattern(fields[RED], UIA_ValuePatternId);
	alpha = (IUIAutomationValuePattern*)pattern(fields[ALPHA], UIA_ValuePatternId);
	hue = (IUIAutomationRangeValuePattern*)pattern(fields[HUE], UIA_RangeValuePatternId);
	palette = find_named(client, panel, L"Palette color #11223344");
	invoke = (IUIAutomationInvokePattern*)pattern(palette, UIA_InvokePatternId);
	SendMessageW(window, AUDIT_SET_COLOR, 0x80808080u, 0);
	passed &= expect_events("SetColor", probes, (const wchar_t*[]){L"#80808080", L"128", L"128", L"128", NULL}, 0, 0);
	HR(IUIAutomationRangeValuePattern_SetValue(hue, 120));
	SendMessageW(window, AUDIT_COLOR, 0x80808080u, 0);
	passed &= expect_events("gray Hue", probes, (const wchar_t*[]){0, 0, 0, 0, 0}, 1, 120);
	HR(IUIAutomationRangeValuePattern_SetValue(hue, 120));
	CHECK(FAILED(IUIAutomationValuePattern_SetValue(red, L"256")));
	HR(IUIAutomationValuePattern_SetValue(red, L"128"));
	passed &= expect_events("no-op/invalid", probes, (const wchar_t*[]){0, 0, 0, 0, 0}, 0, 0);
	HR(IUIAutomationValuePattern_SetValue(red, L"129"));
	passed &= expect_events("UIA Red", probes, (const wchar_t*[]){L"#81808080", L"129", 0, 0, 0}, 1, 0);
	HR(IUIAutomationValuePattern_SetValue(hex, L"#7F809040"));
	HR(IUIAutomationRangeValuePattern_get_CurrentValue(hue, &number));
	passed &= expect_events("UIA Hex", probes, (const wchar_t*[]){L"#7F809040", L"127", 0, L"144", L"64"}, 1, number);
	/* Establish the notification regression before exercising retired providers. */
	CHECK(passed);
	HR(IUIAutomationElement_SetFocus(fields[GREEN]));
	SendMessageW(window, AUDIT_KEY, XUI_KEY_RIGHT, 0);
	HR(IUIAutomationRangeValuePattern_get_CurrentValue(hue, &number));
	passed &= expect_events("keyboard Green", probes, (const wchar_t*[]){L"#7F819040", 0, L"129", 0, 0}, 1, number);
	HR(IUIAutomationElement_SetFocus(fields[HEX]));
	SendMessageW(window, AUDIT_KEY, XUI_KEY_ENTER, 0);
	passed &= expect_events("begin Hex draft", probes, (const wchar_t*[]){L"7F819040", 0, 0, 0, 0}, 0, 0);
	SendMessageW(window, AUDIT_TYPE, '1', 0);
	passed &= expect_events("type Hex draft", probes, (const wchar_t*[]){L"1", 0, 0, 0, 0}, 0, 0);
	SendMessageW(window, AUDIT_KEY, XUI_KEY_ESCAPE, 0);
	passed &= expect_events("cancel Hex draft", probes, (const wchar_t*[]){L"#7F819040", 0, 0, 0, 0}, 0, 0);
	SendMessageW(window, AUDIT_KEY, XUI_KEY_ENTER, 0);
	passed &= expect_events("begin palette-triggered edit", probes, (const wchar_t*[]){L"7F819040", 0, 0, 0, 0}, 0, 0);
	SendMessageW(window, AUDIT_DRAFT, 0, 0);
	passed &= expect_event_counts("complete draft text", probes, (const wchar_t*[]){L"456789AB", 0, 0, 0, 0}, 8, 0, 0);
	CHECK(FAILED(IUIAutomationInvokePattern_Invoke(invoke)));
	HR(IUIAutomationRangeValuePattern_get_CurrentValue(hue, &number));
	passed &= expect_events("commit before stale palette Invoke", probes,
		(const wchar_t*[]){L"#456789AB", L"69", L"103", L"137", L"171"}, 1, number);
	SendMessageW(window, AUDIT_CALLBACK, 1, 0);
	HR(IUIAutomationValuePattern_SetValue(alpha, L"64"));
	CHECK(find_named(client, panel, L"Alpha") == NULL);
	passed &= expect_events("callback removes Alpha", probes, (const wchar_t*[]){L"#456789", 0, 0, 0, 0}, 0, 0);
	SendMessageW(window, AUDIT_ENABLE_ALPHA, 0, 0);
	passed &= expect_events("restore Alpha field", probes, (const wchar_t*[]){L"#456789FF", 0, 0, 0, 0}, 0, 0);
	{
		IUIAutomationElement* fresh_alpha = find_named(client, panel, L"Alpha");
		IUIAutomationValuePattern* fresh_value = (IUIAutomationValuePattern*)pattern(fresh_alpha, UIA_ValuePatternId);
		BOOL same = TRUE;
		HRESULT comparison = IUIAutomation_CompareElements(client, fields[ALPHA], fresh_alpha, &same);
		SendMessageW(window, AUDIT_CALLBACK, 0, 0);
		HRESULT stale = IUIAutomationValuePattern_SetValue(alpha, L"254");
		fprintf(stderr, "ColorPicker UIA retired Alpha: SetValue=%08lx CompareElements=%08lx equal=%d\n",
			(unsigned long)stale, (unsigned long)comparison, (int)same);
		CHECK(FAILED(comparison) || !same);
		check_value(fresh_value, L"255");
		IUIAutomationValuePattern_Release(fresh_value);
		IUIAutomationElement_Release(fresh_alpha);
	}
	SendMessageW(window, AUDIT_CALLBACK, 1, 1);
	HR(IUIAutomationValuePattern_SetValue(hex, L"#01020340"));
	passed &= expect_events("callback replaces popup", probes, (const wchar_t*[]){0, 0, 0, 0, 0}, 0, 0);
	SendMessageW(window, AUDIT_SYNC, 0, 0);
	CHECK(FAILED(IUIAutomationValuePattern_SetValue(hex, L"#04050640")));
	fresh = find_named(client, panel, L"Hex color");
	CHECK(fresh);
	IUIAutomationValuePattern_Release(hex);
	hex = (IUIAutomationValuePattern*)pattern(fresh, UIA_ValuePatternId);
	check_value(hex, L"#01020340");
	IUIAutomationValuePattern_Release(hex);
	IUIAutomationElement_Release(fresh);
	IUIAutomationValuePattern_Release(red);
	IUIAutomationValuePattern_Release(alpha);
	IUIAutomationRangeValuePattern_Release(hue);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationElement_Release(palette);
	for (int i = 0; i < FIELD_COUNT; ++i) {
		HR(IUIAutomation_RemovePropertyChangedEventHandler(client, fields[i], &probes[i].handler));
		IUIAutomationElement_Release(fields[i]);
	}
	IUIAutomationElement_Release(panel);
	IUIAutomationExpandCollapsePattern_Release(expand);
	IUIAutomationElement_Release(owner);
	CHECK(passed);
}

static void expect_owner_event(HWND window, value_probe_t* probe, const wchar_t* expected)
{
	DWORD start = GetTickCount();
	int count;
	SendMessageW(window, AUDIT_PUMP, 0, 0);
	do {
		AcquireSRWLockShared(&probe->lock);
		count = probe->count;
		ReleaseSRWLockShared(&probe->lock);
		if (!expected || count) break;
		Sleep(10);
	} while (GetTickCount() - start < 800);
	Sleep(100);
	AcquireSRWLockExclusive(&probe->lock);
	CHECK(probe->count == (expected != NULL) && !probe->invalid &&
		(!expected || wcscmp(probe->text, expected) == 0));
	probe->count = probe->invalid = 0;
	ReleaseSRWLockExclusive(&probe->lock);
}

static void owner_text_is(IUIAutomationValuePattern* pattern, const wchar_t* expected)
{
	BSTR text = NULL;
	HR(IUIAutomationValuePattern_get_CurrentValue(pattern, &text));
	CHECK(text && wcscmp(text, expected) == 0);
	SysFreeString(text);
}

static void expect_no_value_pattern(IUIAutomationElement* element)
{
	IUnknown* unavailable = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_ValuePatternId, &unavailable));
	CHECK(unavailable == NULL);
}

static void check_owner_values(HWND window, IUIAutomation* client, IUIAutomationElement* host)
{
	static value_probe_t picker_probe = {.handler = {&probe_vtbl}, .refs = 1};
	static value_probe_t combo_probe = {.handler = {&probe_vtbl}, .refs = 1};
	PROPERTYID changed = UIA_ValueValuePropertyId;
	IUIAutomationElement* color = find_named(client, host, L"Color picker");
	IUIAutomationElement* combo = find_named(client, host, L"Audit editable combo");
	IUIAutomationElement* select = find_named(client, host, L"Audit selection combo");
	CHECK(color && combo && select);
	IUIAutomationValuePattern* owner = (IUIAutomationValuePattern*)pattern(color, UIA_ValuePatternId);
	IUIAutomationValuePattern* text = (IUIAutomationValuePattern*)pattern(combo, UIA_ValuePatternId);
	BOOL readonly;

	expect_no_value_pattern(select);
	owner_text_is(owner, L"#FF000080");
	owner_text_is(text, L"old text");
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(owner, &readonly));
	CHECK(!readonly);
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, color, TreeScope_Element,
		NULL, &picker_probe.handler, &changed, 1));
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, combo, TreeScope_Element,
		NULL, &combo_probe.handler, &changed, 1));

	CHECK(FAILED(IUIAutomationValuePattern_SetValue(owner, L"malformed")));
	HR(IUIAutomationValuePattern_SetValue(owner, L"#FF000080"));
	expect_owner_event(window, &picker_probe, NULL);
	SendMessageW(window, AUDIT_COLOR, 0xff000080u, 0);
	HR(IUIAutomationValuePattern_SetValue(owner, L"#18ABCFFF"));
	expect_owner_event(window, &picker_probe, L"#18ABCFFF");
	SendMessageW(window, AUDIT_COLOR, 0x18abcfffu, 1);
	CHECK(find_named(client, host, L"Hex color") == NULL);
	SendMessageW(window, AUDIT_NO_ALPHA, 0, 0);
	expect_owner_event(window, &picker_probe, L"#18ABCF");
	SendMessageW(window, AUDIT_ROUND_TRIP, 0, 0);
	expect_owner_event(window, &picker_probe, NULL);
	SendMessageW(window, AUDIT_COLOR_ENABLED, 0, 0);
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(owner, &readonly));
	CHECK(readonly && FAILED(IUIAutomationValuePattern_SetValue(owner, L"#000000")));
	owner_text_is(owner, L"#18ABCF");
	SendMessageW(window, AUDIT_COLOR_ENABLED, 1, 0);

	HR(IUIAutomationValuePattern_SetValue(text, L"new text"));
	expect_owner_event(window, &combo_probe, L"new text");
	owner_text_is(text, L"new text");
	SendMessageW(window, AUDIT_EDIT_FOCUS, 0, 0);
	SendMessageW(window, AUDIT_KEY, XUI_KEY_END, 0);
	SendMessageW(window, AUDIT_TYPE, '!', 0);
	expect_owner_event(window, &combo_probe, L"new text!");
	SendMessageW(window, AUDIT_EDIT_READONLY, 1, 0);
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(text, &readonly));
	CHECK(readonly && FAILED(IUIAutomationValuePattern_SetValue(text, L"rejected")));
	owner_text_is(text, L"new text!");
	SendMessageW(window, AUDIT_EDIT_READONLY, 0, 0);
	SendMessageW(window, AUDIT_EDIT_PROTECTED, 1, 0);
	expect_no_value_pattern(combo);
	CHECK(FAILED(IUIAutomationValuePattern_SetValue(text, L"rejected")));
	expect_owner_event(window, &combo_probe, NULL);
	SendMessageW(window, AUDIT_EDIT_PROTECTED, 0, 0);
	SendMessageW(window, AUDIT_EDIT_MODE, XUI_COMBOBOX_MODE_SELECT, 0);
	expect_no_value_pattern(combo);

	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, color, &picker_probe.handler));
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, combo, &combo_probe.handler));
	IUIAutomationValuePattern_Release(text);
	IUIAutomationValuePattern_Release(owner);
	IUIAutomationElement_Release(select);
	IUIAutomationElement_Release(combo);
	IUIAutomationElement_Release(color);
	puts("ColorPicker and editable ComboBox owner ValuePattern passed");
}

static int check_expansion_event(HWND window, value_probe_t* probe, const char* step,
	int expected_count, enum ExpandCollapseState expected_state)
{
	DWORD start = GetTickCount();
	int ready, passed;
	SendMessageW(window, AUDIT_PUMP, 0, 0);
	do {
		AcquireSRWLockShared(&probe->lock);
		ready = probe->count >= expected_count;
		ReleaseSRWLockShared(&probe->lock);
		if (!ready) Sleep(10);
	} while (!ready && GetTickCount() - start < 1000);
	Sleep(150);
	AcquireSRWLockExclusive(&probe->lock);
	passed = probe->count == expected_count && !probe->invalid &&
		(!expected_count || probe->number == expected_state);
	printf("ComboBox UIA expansion %s: count=%d/%d state=%.0f%s\n",
		step, probe->count, expected_count, probe->number, passed ? "" : " FAILED");
	probe->count = probe->invalid = 0;
	ReleaseSRWLockExclusive(&probe->lock);
	return passed;
}

static void check_combo_expansion(HWND window, IUIAutomation* client, IUIAutomationElement* host)
{
	PROPERTYID changed = UIA_ExpandCollapseExpandCollapseStatePropertyId;
	static value_probe_t probe = {.handler = {&probe_vtbl}, .refs = 1, .field = EXPANSION};
	IUIAutomationElement* combo = find_named(client, host, L"Audit editable combo");
	IUIAutomationExpandCollapsePattern* expand =
		(IUIAutomationExpandCollapsePattern*)pattern(combo, UIA_ExpandCollapsePatternId);
	enum ExpandCollapseState state;
	int passed;
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expand, &state));
	CHECK(state == ExpandCollapseState_Collapsed);
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, combo, TreeScope_Element,
		NULL, &probe.handler, &changed, 1));
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expand, &state));
	CHECK(state == ExpandCollapseState_Expanded);
	passed = check_expansion_event(window, &probe, "opened", 1, state);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	passed &= check_expansion_event(window, &probe, "already open", 0, state);
	LRESULT open = SendMessageW(window, AUDIT_COMBO_ENABLED, 0, 0);
	SendMessageW(window, AUDIT_PUMP, 0, 0);
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expand, &state));
	printf("ComboBox UIA expansion disabled query: widget=%lld automation=%d\n", (long long)open, (int)state);
	passed &= !open && state == ExpandCollapseState_Collapsed;
	IUnknown* disabled_pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(combo, UIA_ExpandCollapsePatternId, &disabled_pattern));
	passed &= disabled_pattern != NULL && FAILED(IUIAutomationExpandCollapsePattern_Expand(expand));
	if (disabled_pattern) IUnknown_Release(disabled_pattern);
	passed &= check_expansion_event(window, &probe, "disabled while open", 1, ExpandCollapseState_Collapsed);
	SendMessageW(window, AUDIT_COMBO_ENABLED, 1, 0);
	passed &= check_expansion_event(window, &probe, "enabled while closed", 0, ExpandCollapseState_Collapsed);
	SendMessageW(window, AUDIT_EDIT_READONLY, 1, 0);
	passed &= check_expansion_event(window, &probe, "read-only while closed", 0, state);
	SendMessageW(window, AUDIT_EDIT_READONLY, 0, 0);
	passed &= check_expansion_event(window, &probe, "writable while closed", 0, state);
	SendMessageW(window, AUDIT_COMBO_ROUND_TRIP, 0, 0);
	passed &= check_expansion_event(window, &probe, "coalesced round trip", 0, state);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	passed &= check_expansion_event(window, &probe, "reopened", 1, ExpandCollapseState_Expanded);
	HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
	passed &= check_expansion_event(window, &probe, "explicit collapse", 1, ExpandCollapseState_Collapsed);
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, combo, &probe.handler));
	IUIAutomationExpandCollapsePattern_Release(expand);
	IUIAutomationElement_Release(combo);
	CHECK(passed);
}

static DWORD WINAPI client_thread(void* arg)
{
	const client_args_t* args = arg;
	HWND window = args->window;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *owner, *panel, *hex, *red, *alpha, *hue, *old, *palette;
	IUIAutomationExpandCollapsePattern* expand;
	IUIAutomationValuePattern *hex_value, *red_value;
	IUIAutomationRangeValuePattern* hue_value;
	IUIAutomationInvokePattern *old_invoke, *palette_invoke;
	enum ExpandCollapseState state;
	RECT bounds;
	BOOL focused = FALSE;
	double number;
	BSTR edit;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	if (args->scenario == VALUE_EVENTS) {
		check_value_events(window, client, host);
		goto cleanup;
	}
	if (args->scenario == OWNER_VALUES) {
		check_owner_values(window, client, host);
		goto cleanup;
	}
	if (args->scenario == COMBO_EXPANSION) {
		check_combo_expansion(window, client, host);
		goto cleanup;
	}
	if (args->scenario != AUDIT_CORE) {
		check_palette_identity(window, client, host, args->scenario);
		goto cleanup;
	}
	owner = find_named(client, host, L"Color picker");
	expand = (IUIAutomationExpandCollapsePattern*)pattern(owner, UIA_ExpandCollapsePatternId);
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expand, &state));
	CHECK(state == ExpandCollapseState_Collapsed && find_named(client, host, L"Hex color") == NULL);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	SendMessageW(window, AUDIT_SYNC, 0, 0);
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expand, &state));
	CHECK(state == ExpandCollapseState_Expanded);
	panel = find_named(client, host, L"Color picker panel");
	CHECK(panel != NULL);
	hex = find_named(client, panel, L"Hex color");
	red = find_named(client, panel, L"Red");
	alpha = find_named(client, panel, L"Alpha");
	hue = find_named(client, panel, L"Hue");
	old = find_named(client, panel, L"Restore previous color");
	palette = find_named(client, panel, L"Palette color #11223344");
	CHECK(hex && red && alpha && hue && old && palette);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(hex, &bounds));
	CHECK(bounds.right > bounds.left && bounds.bottom > bounds.top);
	hex_value = (IUIAutomationValuePattern*)pattern(hex, UIA_ValuePatternId);
	red_value = (IUIAutomationValuePattern*)pattern(red, UIA_ValuePatternId);
	hue_value = (IUIAutomationRangeValuePattern*)pattern(hue, UIA_RangeValuePatternId);
	old_invoke = (IUIAutomationInvokePattern*)pattern(old, UIA_InvokePatternId);
	palette_invoke = (IUIAutomationInvokePattern*)pattern(palette, UIA_InvokePatternId);
	LRESULT layout = SendMessageW(window, AUDIT_LAYOUT_GENERATION, 0, 0);
	for (int i = 0; i < 32; ++i) {
		check_value(hex_value, L"#FF000080");
		check_value(red_value, L"255");
		HR(IUIAutomationValuePattern_SetValue(red_value, L"255"));
	}
	HR(IUIAutomationRangeValuePattern_SetValue(hue_value, 120));
	HR(IUIAutomationRangeValuePattern_get_CurrentValue(hue_value, &number));
	CHECK(number > 119.9 && number < 120.1);
	SendMessageW(window, AUDIT_COLOR, 0x00ff0080u, 1);
	CHECK(SendMessageW(window, AUDIT_LAYOUT_GENERATION, 0, 0) == layout);

	HR(IUIAutomationElement_SetFocus(red));
	SendMessageW(window, AUDIT_KEY, XUI_KEY_RIGHT, 0);
	SendMessageW(window, AUDIT_COLOR, 0x01ff0080u, 2);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(red, &focused));
	CHECK(focused);
	edit = SysAllocString(L"256");
	CHECK(edit != NULL && FAILED(IUIAutomationValuePattern_SetValue(red_value, edit)));
	SysFreeString(edit);
	SendMessageW(window, AUDIT_COLOR, 0x01ff0080u, 2);
	edit = SysAllocString(L"128");
	CHECK(edit != NULL);
	HR(IUIAutomationValuePattern_SetValue(red_value, edit));
	SysFreeString(edit);
	SendMessageW(window, AUDIT_COLOR, 0x80ff0080u, 3);
	edit = SysAllocString(L"#AB123456");
	CHECK(edit != NULL);
	HR(IUIAutomationValuePattern_SetValue(hex_value, edit));
	HR(IUIAutomationValuePattern_SetValue(hex_value, edit));
	SendMessageW(window, AUDIT_COLOR, 0xab123456u, 4);
	check_value(hex_value, L"#AB123456");
	HR(IUIAutomationInvokePattern_Invoke(palette_invoke));
	SendMessageW(window, AUDIT_COLOR, 0x11223344u, 5);
	HR(IUIAutomationInvokePattern_Invoke(old_invoke));
	SendMessageW(window, AUDIT_COLOR, 0xff000080u, 6);
	SendMessageW(window, AUDIT_NO_ALPHA, 0, 0);
	CHECK(find_named(client, panel, L"Alpha") == NULL);
	HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
	CHECK(find_named(client, host, L"Hex color") == NULL);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	SendMessageW(window, AUDIT_SYNC, 0, 0);
	{
		HRESULT stale_value = IUIAutomationValuePattern_SetValue(hex_value, edit);
		HRESULT stale_invoke = IUIAutomationInvokePattern_Invoke(old_invoke);
		if ( SUCCEEDED(stale_value) || SUCCEEDED(stale_invoke) )
			fprintf(stderr, "stale pattern results: Value=%08lx Invoke=%08lx\n",
				(unsigned long)stale_value, (unsigned long)stale_invoke);
		CHECK(FAILED(stale_value) && FAILED(stale_invoke));
	}
	SendMessageW(window, AUDIT_COLOR, 0xff0000ffu, 6);
	SysFreeString(edit);

	HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
	IUIAutomationValuePattern* owner_value = (IUIAutomationValuePattern*)pattern(owner, UIA_ValuePatternId);
	layout = SendMessageW(window, AUDIT_LAYOUT_GENERATION, 0, 0);
	for (int i = 0; i < 32; ++i) {
		check_value(owner_value, L"#FF0000");
		HR(IUIAutomationValuePattern_SetValue(owner_value, L"#FF0000"));
	}
	HR(IUIAutomationValuePattern_SetValue(owner_value, L"#123456"));
	SendMessageW(window, AUDIT_COLOR, 0x123456ffu, 7);
	CHECK(SendMessageW(window, AUDIT_LAYOUT_GENERATION, 0, 0) == layout);
	IUIAutomationValuePattern_Release(owner_value);

	IUIAutomationInvokePattern_Release(palette_invoke);
	IUIAutomationInvokePattern_Release(old_invoke);
	IUIAutomationRangeValuePattern_Release(hue_value);
	IUIAutomationValuePattern_Release(red_value);
	IUIAutomationValuePattern_Release(hex_value);
	IUIAutomationExpandCollapsePattern_Release(expand);
	IUIAutomationElement_Release(palette);
	IUIAutomationElement_Release(old);
	IUIAutomationElement_Release(hue);
	IUIAutomationElement_Release(alpha);
	IUIAutomationElement_Release(red);
	IUIAutomationElement_Release(hex);
	IUIAutomationElement_Release(panel);
	IUIAutomationElement_Release(owner);
cleanup:
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

static HANDLE start_remote_client(HWND window, wchar_t* desktop_name, int scenario)
{
	wchar_t executable[MAX_PATH], command[MAX_PATH + 80];
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
	PROCESS_INFORMATION child;
	DWORD length = GetModuleFileNameW(NULL, executable, MAX_PATH);
	CHECK(length > 0 && length < MAX_PATH);
	CHECK(swprintf(command, sizeof(command) / sizeof(command[0]), L"\"%ls\" --value-event-client %llu %d",
		executable, (unsigned long long)(UINT_PTR)window, scenario) > 0);
	CHECK(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	return child.hProcess;
}

static void run_scenario(const WNDCLASSW* wc, int scenario, wchar_t* desktop_name)
{
	xui_color_picker_desc_t desc = {.iSize = sizeof(desc), .iColor = 0xff000080u,
		.arrPalette = initial_palette, .iPaletteCount = 2, .bAlphaEnabled = 1};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	HWND window;
	HANDLE thread;
	MSG message;
	DWORD started, result;
	client_args_t args;
	int remote = scenario == VALUE_EVENTS || scenario == OWNER_VALUES || scenario == COMBO_EXPANSION;

	window = CreateWindowW(wc->lpszClassName, L"ColorPicker accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 780, 550, NULL, NULL, wc->hInstance, NULL);
	CHECK(window != NULL);
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(context, 740, 470) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK && xuiColorPickerCreate(context, &picker, &desc) == XUI_OK &&
		xuiWidgetAddChild(root, picker) == XUI_OK && xuiWidgetSetRect(picker, (xui_rect_t){20, 20, 200, 30}) == XUI_OK &&
		xuiSetFocusWidget(context, picker) == XUI_OK && xuiLayout(context) == XUI_OK &&
		xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 740, 470}) == XUI_OK);
	if (scenario == OWNER_VALUES || scenario == COMBO_EXPANSION) {
		xui_widget select;
		const char* items[] = {"only choice"};
		xui_combobox_desc_t combo = {.iSize = sizeof(combo), .iMode = XUI_COMBOBOX_MODE_EDIT, .iSelected = -1,
			.sText = "old text", .sPlaceholder = "Audit editable combo"};
		if (scenario == COMBO_EXPANSION) {
			combo.arrItems = items;
			combo.iItemCount = 1;
		}
		CHECK(xuiComboBoxCreate(context, &editable_combo, &combo) == XUI_OK);
		CHECK(xuiWidgetAddChild(root, editable_combo) == XUI_OK);
		CHECK(xuiWidgetSetRect(editable_combo, (xui_rect_t){20, 54, 200, 30}) == XUI_OK);
		combo = (xui_combobox_desc_t){.iSize = sizeof(combo), .iMode = XUI_COMBOBOX_MODE_SELECT,
			.arrItems = items, .iItemCount = 1, .iSelected = 0, .sPlaceholder = "Audit selection combo"};
		CHECK(xuiComboBoxCreate(context, &select, &combo) == XUI_OK);
		CHECK(xuiWidgetAddChild(root, select) == XUI_OK);
		CHECK(xuiWidgetSetRect(select, (xui_rect_t){20, 88, 200, 30}) == XUI_OK);
		CHECK(xuiLayout(context) == XUI_OK);
	}
	started = GetTickCount();
	args = (client_args_t){.window = window, .scenario = scenario};
	if (remote) ShowWindow(window, SW_SHOWNOACTIVATE);
	thread = remote ? start_remote_client(window, desktop_name, scenario) :
		CreateThread(NULL, 0, client_thread, &args, 0, NULL);
	CHECK(thread != NULL);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		if (GetTickCount() - started >= (remote ? 60000u : 20000u)) {
			if (remote) (void)TerminateProcess(thread, 1);
			CHECK(0 && "UIA client timed out");
		}
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	if (remote) CHECK(GetExitCodeProcess(thread, &result) && result == 0);
	else CHECK(GetExitCodeThread(thread, &result) && result == 0);
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
}

int main(int argc, char** argv)
{
	if (argc == 4 && strcmp(argv[1], "--value-event-client") == 0) {
		client_args_t args = {.window = (HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), .scenario = atoi(argv[3])};
		CHECK(args.scenario == VALUE_EVENTS || args.scenario == OWNER_VALUES || args.scenario == COMBO_EXPANSION);
		return (int)client_thread(&args);
	}
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.ColorPicker.UIA.Probe"};
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	WCHAR name[64];
	int first = AUDIT_CORE, last = PALETTE_CALLBACK;

	CHECK(argc <= 2);
	if (argc == 2) {
		if (strcmp(argv[1], "--palette-direct") == 0) first = last = PALETTE_DIRECT;
		else if (strcmp(argv[1], "--palette-callback") == 0) first = last = PALETTE_CALLBACK;
		else if (strcmp(argv[1], "--value-events") == 0) first = last = VALUE_EVENTS;
		else if (strcmp(argv[1], "--owner-values") == 0) first = last = OWNER_VALUES;
		else if (strcmp(argv[1], "--combo-expansion") == 0) first = last = COMBO_EXPANSION;
		else CHECK(0);
	}
	swprintf(name, 64, L"XUI-ColorPicker-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	for (int scenario = first; scenario <= last; ++scenario) run_scenario(&wc, scenario, name);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	puts("ColorPicker Win32 UIA passed");
	return 0;
}
