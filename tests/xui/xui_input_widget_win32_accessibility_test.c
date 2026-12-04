#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <imm.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Input UIA setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) REQUIRE(SUCCEEDED(c))
#define OK(c) REQUIRE((c) == XUI_OK)
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "Input UIA line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

enum { AUDIT_READONLY = WM_APP + 1, AUDIT_READONLY_ROUND_TRIP, AUDIT_PASSWORD,
	AUDIT_PASSWORD_ROUND_TRIP, AUDIT_PROTECTED_TEXT, AUDIT_SET_SELECTION, AUDIT_GET_SELECTION,
	AUDIT_CLIP, AUDIT_DESTROY_FIELD, AUDIT_TICK, AUDIT_SCROLL_FOCUS, AUDIT_SCROLL_PAINT,
	AUDIT_SCROLL_SELECTION, AUDIT_RANGE_ASSIGN, AUDIT_RANGE_INSERT, AUDIT_RANGE_DELETE,
	AUDIT_RANGE_HISTORY, AUDIT_RANGE_DRAG, AUDIT_RANGE_GRAPHEME, AUDIT_MULTILINE_READONLY,
	AUDIT_DESTROY_MULTILINE, AUDIT_CODE_DOCUMENT_INSERT, AUDIT_CODE_WIDTH,
	AUDIT_CODE_BUDGET_START, AUDIT_CODE_BUDGET_STOP, AUDIT_CODE_BUDGET_EDIT, AUDIT_CODE_VALUE_SHORT,
	AUDIT_CODE_VALUE_CUSTOM };
enum { EVENT_READONLY, EVENT_PASSWORD, EVENT_VALUE, EVENT_TEXT_AVAILABLE, EVENT_COUNT };
enum { SCROLL_VIEWPORT_WIDTH = 300, SCROLL_VIEWPORT_HEIGHT = 160 };

static PROPERTYID properties[EVENT_COUNT] = {
	UIA_ValueIsReadOnlyPropertyId, UIA_IsPasswordPropertyId, UIA_ValueValuePropertyId,
	UIA_IsTextPatternAvailablePropertyId
};
static xui_context context;
static xui_widget field, clip, long_field;
static xui_widget multiline;
static xui_surface target;
static const char long_text[] = "Head-marker "
	"0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 Tail-marker";
static int checks, failures, require_password_events, require_text_pattern, audit_code_edit, audit_code_wrap;
static int audit_code_bounded, audit_code_remote;
static xallocationbudget* range_budget;
static xallocationscope range_budget_scope;
static const char wrap_sample[] = "first\nalpha beta gamma delta epsilon zeta eta theta\nend";
static const wchar_t wrap_paragraph[] = L"alpha beta gamma delta epsilon zeta eta theta\n";

static int multiline_readonly(int readonly)
{
	return audit_code_edit ? xuiCodeEditSetReadonly(multiline, readonly) :
		xuiTextEditSetReadonly(multiline, readonly);
}

typedef struct {
	LONG count, boolean, bad_payload;
} probe_result;

typedef struct {
	IUIAutomationPropertyChangedEventHandler iface;
	LONG refs;
	SRWLOCK lock;
	probe_result events[EVENT_COUNT];
	const wchar_t* value_prefix;
	UINT value_length;
} property_probe;

static int custom_code_count(xui_widget widget, void* user)
{
	(void)widget; (void)user;
	return 1;
}

static int custom_code_node(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
	(void)user;
	if (index != 0) return XUI_ERROR_INVALID_ARGUMENT;
	*node = (xui_accessible_node_t){.iSize = sizeof(*node), .iId = 1, .iRole = XUI_ACCESSIBLE_ROLE_TEXTBOX,
		.sName = "Audit multiline edit", .sValue = "projected value", .tBounds = xuiWidgetGetWorldRect(widget)};
	return XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_READONLY:
		OK(xuiInputSetReadonly(field, wp != 0));
		OK(xuiUpdate(context, 0));
		return 0;
	case AUDIT_READONLY_ROUND_TRIP: {
		xui_call_scope_t scope = {0};
		OK(xuiCallScopeBegin(context, &scope));
		OK(xuiInputSetReadonly(field, 1));
		OK(xuiInputSetReadonly(field, 0));
		OK(xuiCallScopeEnd(&scope));
		OK(xuiUpdate(context, 0));
		return 0;
	}
	case AUDIT_MULTILINE_READONLY: {
		if (lp) {
			xui_call_scope_t scope = {0};
			OK(xuiCallScopeBegin(context, &scope));
			OK(multiline_readonly(wp == 0));
			OK(multiline_readonly(wp != 0));
			OK(xuiCallScopeEnd(&scope));
		} else {
			OK(multiline_readonly(wp != 0));
		}
		OK(xuiUpdate(context, 0));
		return 0;
	}
	case AUDIT_DESTROY_MULTILINE:
		xuiWidgetDestroy(multiline);
		multiline = NULL;
		OK(xuiUpdate(context, 0));
		return 0;
	case AUDIT_CODE_DOCUMENT_INSERT:
		REQUIRE(audit_code_edit);
		OK(xuiCodeDocumentInsert(xuiCodeEditGetDocument(multiline), 0, "?"));
		OK(xuiUpdate(context, 0));
		return 0;
	case AUDIT_CODE_WIDTH:
		REQUIRE(audit_code_wrap);
		OK(xuiWidgetSetRect(multiline, (xui_rect_t){16, 8, (float)wp, 90}));
		OK(xuiLayout(context));
		return 0;
	case AUDIT_CODE_BUDGET_START: {
		enum { payload = 8 * 1024 * 1024 };
		static const char first[] = "A\xf0\x9f\x99\x82\xe4\xb8\xad" "B\xf0\x9f\x98\x80\n";
		static const char row[] = "ordinary code row and some more bytes\n";
		char* document = malloc(payload + 1u);
		REQUIRE(audit_code_bounded && document && !range_budget);
		int bytes = (int)sizeof(first) - 1;
		memcpy(document, first, (size_t)bytes);
		for ( ; bytes + (int)sizeof(row) < payload; bytes += (int)sizeof(row) - 1 )
			memcpy(document + bytes, row, sizeof(row) - 1);
		document[bytes] = '\0';
		OK(xuiCodeDocumentSetTextLength(xuiCodeEditGetDocument(multiline), document, bytes));
		free(document);
		OK(xuiCodeDocumentInsert(xuiCodeEditGetDocument(multiline), 8, "!"));
		OK(xuiLayout(context));
		REQUIRE(xrtAllocationBudgetCreate(128 * 1024, &range_budget) &&
			xrtAllocationBudgetEnter(range_budget, &range_budget_scope));
		return bytes + 1;
	}
	case AUDIT_CODE_BUDGET_STOP: {
		xallocationbudgetinfo info = {.Size = sizeof(info)};
		REQUIRE(range_budget && xrtAllocationBudgetLeave(&range_budget_scope) && xrtAllocationBudgetInfo(range_budget, &info));
		xrtAllocationBudgetFree(range_budget);
		range_budget = NULL;
		printf("UIA CodeEdit read budget: refusals=%llu peak=%llu\n",
			(unsigned long long)info.Rejections, (unsigned long long)info.PeakBytes);
		return (LRESULT)info.Rejections;
	}
	case AUDIT_CODE_BUDGET_EDIT:
		REQUIRE(audit_code_remote && range_budget);
		OK(xuiCodeDocumentReplace(xuiCodeEditGetDocument(multiline), 8, 9, "?"));
		OK(xuiUpdate(context, 0));
		return 1;
	case AUDIT_CODE_VALUE_SHORT: {
		static const char sample[] = "left\0right";
		REQUIRE(audit_code_remote && !range_budget);
		OK(xuiCodeDocumentSetTextLength(xuiCodeEditGetDocument(multiline), sample, wp ? (int)sizeof(sample) - 1 : 0));
		return 1;
	}
	case AUDIT_CODE_VALUE_CUSTOM:
		REQUIRE(audit_code_remote && !range_budget);
		OK(xuiCodeDocumentSetText(xuiCodeEditGetDocument(multiline), "unprojected text"));
		OK(xuiWidgetSetAccessibilityProvider(multiline, custom_code_count, custom_code_node, NULL, NULL));
		return 1;
	case AUDIT_PASSWORD:
		OK(xuiInputSetPassword(field, wp != 0));
		OK(xuiUpdate(context, 0));
		return 0;
	case AUDIT_PASSWORD_ROUND_TRIP: {
		xui_call_scope_t scope = {0};
		OK(xuiCallScopeBegin(context, &scope));
		OK(xuiInputSetPassword(field, 1));
		OK(xuiInputSetPassword(field, 0));
		OK(xuiCallScopeEnd(&scope));
		OK(xuiUpdate(context, 0));
		return 0;
	}
	case AUDIT_PROTECTED_TEXT:
		OK(xuiInputSetText(field, "private sample"));
		OK(xuiUpdate(context, 0));
		return 0;
	case AUDIT_SET_SELECTION:
		OK(xuiInputSetSelection(field, (int)wp, (int)lp));
		OK(xuiUpdate(context, 0));
		return 0;
	case AUDIT_GET_SELECTION: {
		int a, b;
		OK(xuiInputGetSelection(field, &a, &b));
		return a == (int)wp && b == (int)lp;
	}
	case AUDIT_CLIP:
		OK(xuiWidgetSetRect(clip, (xui_rect_t){0, 0, (float)wp, 120}));
		OK(xuiLayout(context));
		return 0;
	case AUDIT_DESTROY_FIELD:
		xuiWidgetDestroy(field);
		field = NULL;
		OK(xuiUpdate(context, 0));
		return 0;
	case AUDIT_TICK:
		OK(xuiUpdate(context, 0));
		return 0;
	case AUDIT_SCROLL_FOCUS:
		OK(xuiSetFocusWidget(context, wp ? long_field : field));
		OK(xuiDispatchPendingEvents(context));
		return 0;
	case AUDIT_SCROLL_PAINT: {
		xui_rect_i_t damage = {0, 0, SCROLL_VIEWPORT_WIDTH, SCROLL_VIEWPORT_HEIGHT};
		OK(xuiUpdate(context, 0));
		OK(xuiRender(context, target, &damage, 1));
		return xuiInputGetCursorRect(long_field).fH > 0;
	}
	case AUDIT_SCROLL_SELECTION: {
		int a, b;
		if (wp) OK(xuiInputSetSelection(long_field, 0, 0));
		OK(xuiInputGetSelection(long_field, &a, &b));
		return (a == 0 && b == 0) && xuiGetFocusWidget(context) == (lp ? long_field : field);
	}
	case AUDIT_RANGE_ASSIGN:
		OK(xuiInputSetText(long_field, wp ? "L++tagR" : "LtagR"));
		return 0;
	case AUDIT_RANGE_INSERT:
		OK(xuiInputSetSelection(long_field, (int)wp, (int)wp));
		OK(xuiInputText(context, (uint32_t)lp));
		OK(xuiDispatchPendingEvents(context));
		return 0;
	case AUDIT_RANGE_DELETE:
		OK(xuiInputSetSelection(long_field, (int)wp, (int)lp));
		OK(xuiInputKeyDown(context, XUI_KEY_DELETE, 0));
		OK(xuiInputKeyUp(context, XUI_KEY_DELETE, 0));
		OK(xuiDispatchPendingEvents(context));
		return 0;
	case AUDIT_RANGE_HISTORY:
		OK(wp ? xuiInputRedo(long_field) : xuiInputUndo(long_field));
		return 0;
	case AUDIT_RANGE_GRAPHEME:
		OK(xuiInputSetText(long_field, "LeR"));
		return 0;
	case AUDIT_RANGE_DRAG: {
		xui_rect_t r = xuiWidgetGetWorldRect(long_field);
		int y = r.fY + r.fH / 2, end = r.fX + r.fW - 6;
		OK(xuiInputSetSelection(long_field, 1, 4));
		OK(xuiInputPointerDown(context, (int)wp, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiInputPointerMove(context, end, y, XUI_POINTER_BUTTON_LEFT));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiInputPointerUp(context, end, y, XUI_POINTER_BUTTON_LEFT, 0));
		OK(xuiDispatchPendingEvents(context));
		return strcmp(xuiInputGetText(long_field), "LRtag") == 0;
	}
	}
	return DefWindowProcW(window, message, wp, lp);
}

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
	for (int i = 0; i < EVENT_COUNT; ++i) {
		if (properties[i] != property) continue;
		AcquireSRWLockExclusive(&probe->lock);
		++probe->events[i].count;
		if (i == EVENT_VALUE) {
			if (value.vt != VT_BSTR || !value.bstrVal || (probe->value_prefix ?
				SysStringLen(value.bstrVal) != probe->value_length ||
				wcsncmp(value.bstrVal, probe->value_prefix, wcslen(probe->value_prefix)) :
				wcscmp(value.bstrVal, L"public change")))
				++probe->events[i].bad_payload;
		} else if (value.vt == VT_BOOL) {
			probe->events[i].boolean = value.boolVal != VARIANT_FALSE;
		} else {
			++probe->events[i].bad_payload;
		}
		ReleaseSRWLockExclusive(&probe->lock);
		break;
	}
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl probe_vtbl = {
	probe_query, probe_addref, probe_release, probe_event
};
static property_probe probe = {.iface = {&probe_vtbl}, .refs = 1, .lock = SRWLOCK_INIT};

typedef struct {
	IUIAutomationEventHandler iface;
	LONG refs, selection, text;
} text_event_probe;

static ULONG STDMETHODCALLTYPE text_event_addref(IUIAutomationEventHandler* iface)
{ return (ULONG)InterlockedIncrement(&((text_event_probe*)iface)->refs); }
static ULONG STDMETHODCALLTYPE text_event_release(IUIAutomationEventHandler* iface)
{ return (ULONG)InterlockedDecrement(&((text_event_probe*)iface)->refs); }
static HRESULT STDMETHODCALLTYPE text_event_query(IUIAutomationEventHandler* iface, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationEventHandler))
		return E_NOINTERFACE;
	*out = iface;
	text_event_addref(iface);
	return S_OK;
}
static HRESULT STDMETHODCALLTYPE text_event(IUIAutomationEventHandler* iface,
	IUIAutomationElement* sender, EVENTID event)
{
	text_event_probe* p = (text_event_probe*)iface;
	(void)sender;
	if (event == UIA_Text_TextSelectionChangedEventId) InterlockedIncrement(&p->selection);
	if (event == UIA_Text_TextChangedEventId) InterlockedIncrement(&p->text);
	return S_OK;
}
static IUIAutomationEventHandlerVtbl text_event_vtbl = {
	text_event_query, text_event_addref, text_event_release, text_event
};
static text_event_probe text_probe = {.iface = {&text_event_vtbl}, .refs = 1};

static LONG wait_text_count(LONG* counter, LONG count, DWORD timeout)
{
	DWORD start = GetTickCount();
	LONG actual;
	while ((actual = InterlockedCompareExchange(counter, 0, 0)) < count &&
		GetTickCount() - start < timeout) Sleep(10);
	return actual;
}

static probe_result read_events(int kind)
{
	probe_result result;
	AcquireSRWLockShared(&probe.lock);
	result = probe.events[kind];
	ReleaseSRWLockShared(&probe.lock);
	return result;
}

static probe_result wait_events(int kind, LONG count, DWORD timeout)
{
	const DWORD start = GetTickCount();
	probe_result result = read_events(kind);
	while (result.count < count && GetTickCount() - start < timeout) {
		Sleep(10);
		result = read_events(kind);
	}
	return result;
}

static IUIAutomationElement* find_input(IUIAutomation* client, IUIAutomationElement* host, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &result));
	IUIAutomationCondition_Release(condition);
	REQUIRE(result);
	return result;
}

static void check_edit_role(IUIAutomationElement* element, BOOL password)
{
	CONTROLTYPEID type;
	BOOL flag;
	HR(IUIAutomationElement_get_CurrentControlType(element, &type));
	CHECK(type == UIA_EditControlTypeId);
	HR(IUIAutomationElement_get_CurrentIsPassword(element, &flag));
	CHECK(flag == password);
}

static void check_value(IUIAutomationValuePattern* value, const wchar_t* expected)
{
	BSTR text = NULL;
	HR(IUIAutomationValuePattern_get_CurrentValue(value, &text));
	CHECK(text && !wcscmp(text, expected));
	SysFreeString(text);
}

static IUIAutomationTextPattern* check_text_pattern(IUIAutomationElement* element, BOOL expected)
{
	IUIAutomationTextPattern* pattern = NULL;
	VARIANT available;
	VariantInit(&available);
	HR(IUIAutomationElement_GetCurrentPropertyValue(element, UIA_IsTextPatternAvailablePropertyId, &available));
	if (!expected || require_text_pattern)
		CHECK(available.vt == VT_BOOL && (available.boolVal != VARIANT_FALSE) == expected);
	VariantClear(&available);
	(void)IUIAutomationElement_GetCurrentPatternAs(element, UIA_TextPatternId,
		&IID_IUIAutomationTextPattern, (void**)&pattern);
	if (!expected || require_text_pattern) CHECK((pattern != NULL) == expected);
	return pattern;
}

static void check_protected(IUIAutomationElement* element)
{
	IUnknown* fresh = NULL;
	IUIAutomationTextPattern* text;
	VARIANT value;
	check_edit_role(element, TRUE);
	(void)IUIAutomationElement_GetCurrentPattern(element, UIA_ValuePatternId, &fresh);
	CHECK(!fresh);
	if (fresh) IUnknown_Release(fresh);
	text = check_text_pattern(element, FALSE);
	if (text) IUIAutomationTextPattern_Release(text);
	VariantInit(&value);
	(void)IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_ValueValuePropertyId, TRUE, &value);
	CHECK(value.vt != VT_BSTR || !SysStringLen(value.bstrVal));
	VariantClear(&value);
}

static void check_readonly(HWND window, IUIAutomationValuePattern* value, BOOL expected)
{
	LONG before = read_events(EVENT_READONLY).count;
	BOOL actual;
	SendMessageW(window, AUDIT_READONLY, (WPARAM)expected, 0);
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &actual));
	CHECK(actual == expected);
	probe_result result = wait_events(EVENT_READONLY, before + 1, 1200);
	CHECK(result.count == before + 1 && result.boolean == expected && !result.bad_payload);
}

static void check_multiline_readonly(HWND window, IUIAutomation* client, IUIAutomationElement* host)
{
	IUIAutomationElement* edit = find_input(client, host, L"Audit multiline edit");
	IUIAutomationValuePattern* value = NULL;
	PROPERTYID property = UIA_ValueIsReadOnlyPropertyId;
	BOOL readonly = TRUE;
	LONG before = read_events(EVENT_READONLY).count;
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_ValuePatternId, (IUnknown**)&value));
	REQUIRE(value);
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &readonly));
	CHECK(!readonly);
	check_value(value, L"first\nsecond \x4e8c");
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, edit, TreeScope_Element,
		NULL, &probe.iface, &property, 1));

	for (int expected = 1; expected >= 0; --expected) {
		SendMessageW(window, AUDIT_MULTILINE_READONLY, (WPARAM)expected, 0);
		HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &readonly));
		CHECK(readonly == expected);
		probe_result result = wait_events(EVENT_READONLY, before + 1, 1200);
		CHECK(result.count == before + 1 && result.boolean == expected && !result.bad_payload);
		before = result.count;
		if (expected) {
			CHECK(FAILED(IUIAutomationValuePattern_SetValue(value, L"rejected")));
			check_value(value, L"first\nsecond \x4e8c");
		}
		SendMessageW(window, AUDIT_MULTILINE_READONLY, (WPARAM)expected, 0);
		SendMessageW(window, AUDIT_MULTILINE_READONLY, (WPARAM)expected, 1);
		CHECK(wait_events(EVENT_READONLY, before + 1, 250).count == before);
	}
	HR(IUIAutomationValuePattern_SetValue(value, L"new\nvalue"));
	check_value(value, L"new\nvalue");
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, edit, &probe.iface));
	IUIAutomationValuePattern_Release(value);
	IUIAutomationElement_Release(edit);
}

static void check_password_transition(HWND window, IUIAutomationElement* element, BOOL password)
{
	LONG before = read_events(EVENT_PASSWORD).count;
	LONG text_before = read_events(EVENT_TEXT_AVAILABLE).count;
	SendMessageW(window, AUDIT_PASSWORD, (WPARAM)password, 0);
	check_edit_role(element, password);
	probe_result result = wait_events(EVENT_PASSWORD, before + 1, 700);
	int delivered = result.count == before + 1 && result.boolean == password && !result.bad_payload;
	printf("IsPassword notification (%s): %s\n", password ? "normal to protected" : "protected to normal",
		delivered ? "delivered" : "missing or incorrect");
	if (require_password_events) CHECK(delivered);
	if (require_text_pattern) {
		result = wait_events(EVENT_TEXT_AVAILABLE, text_before + 1, 700);
		CHECK(result.count == text_before + 1 && result.boolean == !password && !result.bad_payload);
	}
}

static void check_range_text(IUIAutomationTextRange* range, const wchar_t* expected)
{
	BSTR text = NULL;
	HR(IUIAutomationTextRange_GetText(range, -1, &text));
	if (audit_code_wrap && (!text || wcscmp(text, expected)))
		fprintf(stderr, "Wrapped UIA expected [%ls], got [%ls]\n", expected, text ? text : L"(null)");
	CHECK(text && !wcscmp(text, expected));
	SysFreeString(text);
}

static IUIAutomationTextRange* only_range(IUIAutomationTextRangeArray* array)
{
	IUIAutomationTextRange* range = NULL;
	int count = 0;
	REQUIRE(array);
	HR(IUIAutomationTextRangeArray_get_Length(array, &count));
	CHECK(count == 1);
	if (count == 1) HR(IUIAutomationTextRangeArray_GetElement(array, 0, &range));
	IUIAutomationTextRangeArray_Release(array);
	REQUIRE(range);
	return range;
}

static void check_selection_text(IUIAutomationTextPattern* pattern, const wchar_t* expected)
{
	IUIAutomationTextRangeArray* array = NULL;
	HR(IUIAutomationTextPattern_GetSelection(pattern, &array));
	IUIAutomationTextRange* selected = only_range(array);
	check_range_text(selected, expected);
	IUIAutomationTextRange_Release(selected);
}

static void check_visible_text(IUIAutomationTextPattern* pattern, const wchar_t* expected)
{
	IUIAutomationTextRangeArray* array = NULL;
	HR(IUIAutomationTextPattern_GetVisibleRanges(pattern, &array));
	IUIAutomationTextRange* visible = only_range(array);
	check_range_text(visible, expected);
	IUIAutomationTextRange_Release(visible);
}

static void check_native_text(HWND window, IUIAutomationElement* element, IUIAutomationTextPattern* pattern)
{
	IUIAutomationTextRange *document = NULL, *glyph = NULL, *point = NULL;
	SAFEARRAY* rects = NULL;
	RECT bounds;
	double box[4] = {0};
	int step;
	LONG lo, hi;
	enum SupportedTextSelection supported;

	HR(IUIAutomationTextPattern_get_SupportedTextSelection(pattern, &supported));
	CHECK(supported == SupportedTextSelection_Single);
	HR(IUIAutomationTextPattern_get_DocumentRange(pattern, &document));
	REQUIRE(document);
	check_range_text(document, L"A\xd83d\xde00W");
	check_visible_text(pattern, L"A\xd83d\xde00W");

	LONG before = InterlockedCompareExchange(&text_probe.selection, 0, 0);
	SendMessageW(window, AUDIT_SET_SELECTION, 5, 1); /* right-to-left selection of the emoji */
	check_selection_text(pattern, L"\xd83d\xde00");
	CHECK(wait_text_count(&text_probe.selection, before + 1, 1200) == before + 1);

	BSTR needle = SysAllocString(L"w");
	REQUIRE(needle);
	HR(IUIAutomationTextRange_FindText(document, needle, FALSE, TRUE, &glyph));
	SysFreeString(needle);
	REQUIRE(glyph);
	check_range_text(glyph, L"W");
	HR(IUIAutomationTextRange_MoveEndpointByUnit(glyph, TextPatternRangeEndpoint_Start,
		TextUnit_Character, -1, &step));
	CHECK(step == -1);
	check_range_text(glyph, L"\xd83d\xde00W");
	HR(IUIAutomationTextRange_MoveEndpointByUnit(glyph, TextPatternRangeEndpoint_Start,
		TextUnit_Character, 1, &step));
	CHECK(step == 1);
	check_range_text(glyph, L"W");

	CHECK(SUCCEEDED(IUIAutomationTextRange_ScrollIntoView(glyph, TRUE)));
	CHECK(SendMessageW(window, AUDIT_GET_SELECTION, 1, 5));
	before = InterlockedCompareExchange(&text_probe.selection, 0, 0);
	HR(IUIAutomationTextRange_Select(glyph));
	SendMessageW(window, AUDIT_TICK, 0, 0);
	CHECK(SendMessageW(window, AUDIT_GET_SELECTION, 5, 6));
	check_selection_text(pattern, L"W");
	CHECK(wait_text_count(&text_probe.selection, before + 1, 1200) == before + 1);

	HR(IUIAutomationTextRange_GetBoundingRectangles(glyph, &rects));
	REQUIRE(rects);
	HR(SafeArrayGetLBound(rects, 1, &lo));
	HR(SafeArrayGetUBound(rects, 1, &hi));
	REQUIRE(hi - lo == 3);
	for (LONG i = lo; i <= hi; i++) HR(SafeArrayGetElement(rects, &i, &box[i - lo]));
	SafeArrayDestroy(rects);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, &bounds));
	CHECK(box[2] > 0 && box[3] > 0 && box[0] >= bounds.left && box[1] >= bounds.top &&
		box[0] + box[2] <= bounds.right && box[1] + box[3] <= bounds.bottom);
	POINT hit = {(LONG)(box[0] + box[2] * 0.25), (LONG)(box[1] + box[3] * 0.5)};
	HR(IUIAutomationTextPattern_RangeFromPoint(pattern, hit, &point));
	REQUIRE(point);
	check_range_text(point, L"");
	HR(IUIAutomationTextRange_Select(point));
	CHECK(SendMessageW(window, AUDIT_GET_SELECTION, 5, 5));
	check_selection_text(pattern, L"");
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(point, TextUnit_Character));
	check_range_text(point, L"W");
	IUIAutomationTextRange_Release(point);

	POINT origin = {0};
	REQUIRE(ClientToScreen(window, &origin));
	int edge = (int)(box[0] - origin.x);
	SendMessageW(window, AUDIT_CLIP, (WPARAM)(edge + 2), 0);
	check_visible_text(pattern, L"A\xd83d\xde00W"); /* glyph still partly visible */
	rects = NULL;
	HR(IUIAutomationTextRange_GetBoundingRectangles(glyph, &rects));
	REQUIRE(rects);
	double clipped_width = 0;
	LONG width_index = 2;
	HR(SafeArrayGetElement(rects, &width_index, &clipped_width));
	CHECK(clipped_width > 0 && clipped_width < box[2]);
	SafeArrayDestroy(rects);
	SendMessageW(window, AUDIT_CLIP, (WPARAM)edge, 0);
	check_visible_text(pattern, L"A\xd83d\xde00");
	SendMessageW(window, AUDIT_CLIP, 12, 0);
	check_visible_text(pattern, L"");
	SendMessageW(window, AUDIT_CLIP, 300, 0);
	IUIAutomationTextRange_Release(glyph);
	IUIAutomationTextRange_Release(document);
	puts("Native Input selection, text and glyph scenario ran");
}

static IUIAutomationTextRange* query_text_range(IUIAutomationTextRange* container, const wchar_t* text, BOOL backward)
{
	IUIAutomationTextRange* result = NULL;
	BSTR needle = SysAllocString(text);
	REQUIRE(needle);
	HR(IUIAutomationTextRange_FindText(container, needle, backward, FALSE, &result));
	SysFreeString(needle);
	return result;
}

static IUIAutomationTextRange* find_text_range(IUIAutomationTextRange* container, const wchar_t* text)
{
	IUIAutomationTextRange* result = query_text_range(container, text, FALSE);
	REQUIRE(result);
	return result;
}

static int visible_box_count(IUIAutomationTextRange* range)
{
	SAFEARRAY* rects = NULL;
	HR(IUIAutomationTextRange_GetBoundingRectangles(range, &rects));
	int count = rects ? (int)rects->rgsabound[0].cElements : 0;
	if (rects) SafeArrayDestroy(rects);
	return count;
}

static void check_text_scroll(HWND window, IUIAutomationElement* element)
{
	IUIAutomationTextPattern* pattern = check_text_pattern(element, TRUE);
	IUIAutomationTextRange* document = NULL;
	if (!pattern) return;
	SendMessageW(window, AUDIT_SCROLL_FOCUS, TRUE, 0);
	CHECK(SendMessageW(window, AUDIT_SCROLL_SELECTION, TRUE, TRUE));
	CHECK(SendMessageW(window, AUDIT_SCROLL_PAINT, 0, 0));
	HR(IUIAutomationTextPattern_get_DocumentRange(pattern, &document));
	REQUIRE(document);
	IUIAutomationTextRange* head = find_text_range(document, L"Head-marker");
	IUIAutomationTextRange* tail = find_text_range(document, L"Tail-marker");
	CHECK(visible_box_count(head) == 4 && visible_box_count(tail) == 0);
	CHECK(SUCCEEDED(IUIAutomationTextRange_ScrollIntoView(tail, FALSE)));
	CHECK(!SendMessageW(window, AUDIT_SCROLL_PAINT, 0, 0));
	CHECK(visible_box_count(head) == 0 && visible_box_count(tail) == 4);
	CHECK(SendMessageW(window, AUDIT_SCROLL_SELECTION, FALSE, TRUE));
	CHECK(SUCCEEDED(IUIAutomationTextRange_ScrollIntoView(document, TRUE)));
	SendMessageW(window, AUDIT_SCROLL_PAINT, 0, 0);
	CHECK(visible_box_count(head) == 4 && visible_box_count(tail) == 0);
	SendMessageW(window, AUDIT_SCROLL_FOCUS, FALSE, 0);
	CHECK(SUCCEEDED(IUIAutomationTextRange_ScrollIntoView(document, FALSE)));
	SendMessageW(window, AUDIT_SCROLL_PAINT, 0, 0);
	CHECK(visible_box_count(head) == 0 && visible_box_count(tail) == 4);
	CHECK(SendMessageW(window, AUDIT_SCROLL_SELECTION, FALSE, FALSE));
	CHECK(SendMessageW(window, AUDIT_SCROLL_SELECTION, TRUE, FALSE));
	SendMessageW(window, AUDIT_SCROLL_PAINT, 0, 0);
	CHECK(visible_box_count(head) == 4 && visible_box_count(tail) == 0);
	IUIAutomationTextRange_Release(tail);
	IUIAutomationTextRange_Release(head);
	IUIAutomationTextRange_Release(document);
	IUIAutomationTextPattern_Release(pattern);
	puts("Native Input horizontal range scroll scenario ran");
}

static void check_range_edits(HWND window, IUIAutomationElement* element)
{
	IUIAutomationTextPattern* pattern = check_text_pattern(element, TRUE);
	IUIAutomationTextRange *document = NULL, *clone = NULL, *prefix = NULL;
	if (!pattern) return;
	SendMessageW(window, AUDIT_SCROLL_FOCUS, TRUE, 0);
	SendMessageW(window, AUDIT_RANGE_ASSIGN, 0, 0);
	HR(IUIAutomationTextPattern_get_DocumentRange(pattern, &document));
	REQUIRE(document);
	HR(IUIAutomationTextRange_Clone(document, &prefix));
	REQUIRE(prefix);
	int moved_endpoint = 0;
	HR(IUIAutomationTextRange_MoveEndpointByUnit(prefix, TextPatternRangeEndpoint_End,
		TextUnit_Character, -1, &moved_endpoint));
	CHECK(moved_endpoint == -1);
	IUIAutomationTextRange* word = find_text_range(document, L"tag");
	HR(IUIAutomationTextRange_Clone(word, &clone));
	REQUIRE(clone);
	SendMessageW(window, AUDIT_RANGE_INSERT, 1, 0x1f600);
	check_range_text(document, L"L\xd83d\xde00tagR");
	check_range_text(prefix, L"L\xd83d\xde00tag");
	check_range_text(word, L"tag");
	check_range_text(clone, L"tag");
	SendMessageW(window, AUDIT_RANGE_INSERT, 8, '!');
	check_range_text(word, L"tag");
	SendMessageW(window, AUDIT_RANGE_INSERT, 6, 'X');
	check_range_text(word, L"tXag");
	SendMessageW(window, AUDIT_RANGE_HISTORY, 0, 0);
	check_range_text(clone, L"tag");
	SendMessageW(window, AUDIT_RANGE_HISTORY, 1, 0);
	check_range_text(word, L"tXag");
	SendMessageW(window, AUDIT_RANGE_DELETE, 5, 9);
	check_range_text(word, L"");
	int compare = 1;
	HR(IUIAutomationTextRange_CompareEndpoints(word, TextPatternRangeEndpoint_Start, clone,
		TextPatternRangeEndpoint_End, &compare));
	CHECK(compare == 0);
	IUIAutomationTextRange_Release(clone);
	IUIAutomationTextRange_Release(word);

	SendMessageW(window, AUDIT_RANGE_ASSIGN, 0, 0);
	word = find_text_range(document, L"tag");
	SendMessageW(window, AUDIT_RANGE_ASSIGN, 1, 0);
	check_range_text(word, L"tag");
	check_range_text(document, L"L++tagR");
	IUIAutomationTextRange_Release(word);

	SendMessageW(window, AUDIT_RANGE_ASSIGN, 0, 0);
	SendMessageW(window, AUDIT_SCROLL_PAINT, 0, 0);
	word = find_text_range(document, L"tag");
	SAFEARRAY* rects = NULL;
	HR(IUIAutomationTextRange_GetBoundingRectangles(word, &rects));
	REQUIRE(rects && rects->rgsabound[0].cElements == 4);
	double x, width;
	LONG pos = 0, size = 2;
	HR(SafeArrayGetElement(rects, &pos, &x));
	HR(SafeArrayGetElement(rects, &size, &width));
	SafeArrayDestroy(rects);
	POINT origin = {0};
	REQUIRE(ClientToScreen(window, &origin));
	int moved = SendMessageW(window, AUDIT_RANGE_DRAG, (WPARAM)(x + width / 2 - origin.x), 0) != 0;
	CHECK(moved);
	if (moved) {
		check_range_text(word, L"tag");
		SendMessageW(window, AUDIT_RANGE_HISTORY, 0, 0);
		check_range_text(word, L"tag");
		check_range_text(document, L"LtagR");
		SendMessageW(window, AUDIT_RANGE_HISTORY, 1, 0);
		check_range_text(word, L"tag");
		check_range_text(document, L"LRtag");
	}
	IUIAutomationTextRange_Release(word);
	IUIAutomationTextRange_Release(prefix);
	IUIAutomationTextRange_Release(document);
	IUIAutomationTextPattern_Release(pattern);
	puts("Native Input retained ranges followed edits, history and drag");
}

static void check_same_glyph_box(IUIAutomationTextRange* component, IUIAutomationTextRange* whole)
{
	SAFEARRAY *a = NULL, *b = NULL;
	HR(IUIAutomationTextRange_GetBoundingRectangles(component, &a));
	HR(IUIAutomationTextRange_GetBoundingRectangles(whole, &b));
	int rectangles = a && b && a->rgsabound[0].cElements == 4 && b->rgsabound[0].cElements == 4;
	CHECK(rectangles);
	if (rectangles) {
		int same = 1;
		for (LONG i = 0; i < 4; ++i) {
			double x, y;
			HR(SafeArrayGetElement(a, &i, &x));
			HR(SafeArrayGetElement(b, &i, &y));
			same = same && x == y;
		}
		CHECK(same);
	}
	if (a) SafeArrayDestroy(a);
	if (b) SafeArrayDestroy(b);
}

static void check_grapheme_ranges(HWND window, IUIAutomationElement* element)
{
	IUIAutomationTextPattern* pattern = check_text_pattern(element, TRUE);
	IUIAutomationTextRange *document = NULL, *clone = NULL;
	int order = 1, moved = 0;
	if (!pattern) return;
	SendMessageW(window, AUDIT_SCROLL_FOCUS, TRUE, 0);
	SendMessageW(window, AUDIT_RANGE_GRAPHEME, 0, 0);
	HR(IUIAutomationTextPattern_get_DocumentRange(pattern, &document));
	REQUIRE(document);
	IUIAutomationTextRange* retained = find_text_range(document, L"e");
	SendMessageW(window, AUDIT_RANGE_INSERT, 2, 0x301);
	check_range_text(document, L"Le\x0301R");
	check_range_text(retained, L"e");
	IUIAutomationTextRange* base = query_text_range(document, L"e", FALSE);
	IUIAutomationTextRange* mark = query_text_range(document, L"\x0301", FALSE);
	IUIAutomationTextRange* glyph = find_text_range(document, L"e\x0301");
	CHECK(base != NULL);
	CHECK(mark != NULL);
	if (!base) HR(IUIAutomationTextRange_Clone(retained, &base));
	check_range_text(base, L"e");
	check_same_glyph_box(base, glyph);
	if (mark) {
		check_range_text(mark, L"\x0301");
		HR(IUIAutomationTextRange_CompareEndpoints(base, TextPatternRangeEndpoint_End,
			mark, TextPatternRangeEndpoint_Start, &order));
		CHECK(order == 0);
		check_same_glyph_box(mark, glyph);
		HR(IUIAutomationTextRange_ExpandToEnclosingUnit(mark, TextUnit_Character));
		check_range_text(mark, L"e\x0301");
		IUIAutomationTextRange_Release(mark);
	}
	HR(IUIAutomationTextRange_Clone(base, &clone));
	HR(IUIAutomationTextRange_MoveEndpointByUnit(clone, TextPatternRangeEndpoint_End,
		TextUnit_Character, 1, &moved));
	CHECK(moved == 1);
	check_range_text(clone, L"e\x0301");
	HR(IUIAutomationTextRange_Select(base));
	check_selection_text(pattern, L"e\x0301");
	check_range_text(base, L"e"); /* Visual selection does not rewrite the UIA range. */
	SendMessageW(window, AUDIT_RANGE_HISTORY, 0, 0);
	check_range_text(retained, L"e");
	SendMessageW(window, AUDIT_RANGE_HISTORY, 1, 0);
	check_range_text(retained, L"e");
	SendMessageW(window, AUDIT_RANGE_INSERT, 4, 0x301);
	IUIAutomationTextRange* first = query_text_range(document, L"\x0301", FALSE);
	IUIAutomationTextRange* last = query_text_range(document, L"\x0301", TRUE);
	CHECK(first && last);
	if (first && last) {
		HR(IUIAutomationTextRange_CompareEndpoints(first, TextPatternRangeEndpoint_End,
			last, TextPatternRangeEndpoint_Start, &order));
		CHECK(order == 0);
	}
	if (first) IUIAutomationTextRange_Release(first);
	if (last) IUIAutomationTextRange_Release(last);
	IUIAutomationTextRange_Release(clone);
	IUIAutomationTextRange_Release(glyph);
	IUIAutomationTextRange_Release(base);
	IUIAutomationTextRange_Release(retained);
	IUIAutomationTextRange_Release(document);
	IUIAutomationTextPattern_Release(pattern);
	puts("Native Input logical text ranges and grapheme geometry scenario ran");
}

static void check_revoked_range(IUIAutomationTextRange* range)
{
	BSTR text = NULL;
	IUIAutomationTextRange* clone = NULL;
	SAFEARRAY* rects = NULL;
	CHECK(FAILED(IUIAutomationTextRange_GetText(range, -1, &text)) && !text);
	CHECK(FAILED(IUIAutomationTextRange_ScrollIntoView(range, TRUE)));
	SysFreeString(text);
	CHECK(FAILED(IUIAutomationTextRange_GetBoundingRectangles(range, &rects)) && !rects);
	if (rects) SafeArrayDestroy(rects);
	CHECK(FAILED(IUIAutomationTextRange_Clone(range, &clone)) && !clone);
	if (clone) IUIAutomationTextRange_Release(clone);
	CHECK(FAILED(IUIAutomationTextRange_Select(range)));
}

static void check_protected_pattern(IUIAutomationTextPattern* pattern)
{
	IUIAutomationTextRange* range = NULL;
	IUIAutomationTextRangeArray* array = NULL;
	enum SupportedTextSelection selection = SupportedTextSelection_None;
	CHECK(FAILED(IUIAutomationTextPattern_get_DocumentRange(pattern, &range)) && !range);
	if (range) IUIAutomationTextRange_Release(range);
	range = NULL;
	CHECK(FAILED(IUIAutomationTextPattern_RangeFromPoint(pattern, ((POINT){0, 0}), &range)) && !range);
	if (range) IUIAutomationTextRange_Release(range);
	CHECK(FAILED(IUIAutomationTextPattern_GetSelection(pattern, &array)) && !array);
	if (array) IUIAutomationTextRangeArray_Release(array);
	array = NULL;
	CHECK(FAILED(IUIAutomationTextPattern_GetVisibleRanges(pattern, &array)) && !array);
	if (array) IUIAutomationTextRangeArray_Release(array);
	CHECK(FAILED(IUIAutomationTextPattern_get_SupportedTextSelection(pattern, &selection)) ||
		selection == SupportedTextSelection_None);
}

static void check_multiline_text(HWND window, IUIAutomation* client, IUIAutomationElement* host)
{
	IUIAutomationElement* edit = find_input(client, host, L"Audit multiline edit");
	IUIAutomationTextPattern* pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_TextPatternId, (IUnknown**)&pattern));
	CHECK(pattern != NULL);
	if ( !pattern ) {
		IUIAutomationElement_Release(edit);
		return;
	}
	IUIAutomationTextRange *document = NULL, *match = NULL, *line = NULL, *point = NULL;
	IUIAutomationValuePattern* value = NULL;
	SAFEARRAY* rects = NULL;
	BSTR needle = SysAllocString(L"new");
	REQUIRE(needle);
	HR(IUIAutomationTextPattern_get_DocumentRange(pattern, &document));
	REQUIRE(document);
	check_range_text(document, L"new\nvalue");
	check_visible_text(pattern, L"new\nvalue");
	HR(IUIAutomationTextRange_FindText(document, needle, FALSE, FALSE, &match));
	SysFreeString(needle);
	REQUIRE(match);
	HR(IUIAutomationTextRange_Clone(match, &line));
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(line, TextUnit_Line));
	check_range_text(line, L"new\n");
	HR(IUIAutomationTextRange_GetBoundingRectangles(match, &rects));
	REQUIRE(rects);
	LONG lo, hi;
	double box[4] = {0};
	HR(SafeArrayGetLBound(rects, 1, &lo));
	HR(SafeArrayGetUBound(rects, 1, &hi));
	REQUIRE(hi - lo == 3);
	for (LONG i = lo; i <= hi; i++) HR(SafeArrayGetElement(rects, &i, &box[i - lo]));
	SafeArrayDestroy(rects);
	RECT bounds;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(edit, &bounds));
	CHECK(box[2] > 0 && box[3] > 0 && box[0] >= bounds.left && box[1] >= bounds.top &&
		box[0] + box[2] <= bounds.right && box[1] + box[3] <= bounds.bottom);
	POINT pixel = {(LONG)box[0] + 1, (LONG)(box[1] + box[3] * 0.5)};
	HR(IUIAutomationTextPattern_RangeFromPoint(pattern, pixel, &point));
	REQUIRE(point);
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(point, TextUnit_Character));
	check_range_text(point, L"n");

	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Text_TextSelectionChangedEventId,
		edit, TreeScope_Element, NULL, &text_probe.iface));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Text_TextChangedEventId,
		edit, TreeScope_Element, NULL, &text_probe.iface));
	LONG selected = InterlockedCompareExchange(&text_probe.selection, 0, 0);
	HR(IUIAutomationTextRange_Select(match));
	SendMessageW(window, AUDIT_TICK, 0, 0);
	check_selection_text(pattern, L"new");
	CHECK(wait_text_count(&text_probe.selection, selected + 1, 1200) == selected + 1);
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_ValuePatternId, (IUnknown**)&value));
	REQUIRE(value);
	LONG changed = InterlockedCompareExchange(&text_probe.text, 0, 0);
	HR(IUIAutomationValuePattern_SetValue(value, L"!new\nvalue"));
	SendMessageW(window, AUDIT_TICK, 0, 0);
	check_range_text(match, L"new");
	check_range_text(document, L"!new\nvalue");
	CHECK(wait_text_count(&text_probe.text, changed + 1, 1200) == changed + 1);
	if (audit_code_edit) {
		SendMessageW(window, AUDIT_CODE_DOCUMENT_INSERT, 0, 0);
		check_range_text(document, L"?!new\nvalue");
		check_range_text(match, L"new");
		CHECK(wait_text_count(&text_probe.text, changed + 2, 1200) == changed + 2);
	}
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_Text_TextChangedEventId, edit, &text_probe.iface));
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_Text_TextSelectionChangedEventId, edit, &text_probe.iface));
	SendMessageW(window, AUDIT_DESTROY_MULTILINE, 0, 0);
	check_revoked_range(match);
	IUIAutomationValuePattern_Release(value);
	IUIAutomationTextRange_Release(point);
	IUIAutomationTextRange_Release(line);
	IUIAutomationTextRange_Release(match);
	IUIAutomationTextRange_Release(document);
	IUIAutomationTextPattern_Release(pattern);
	IUIAutomationElement_Release(edit);
}

static void check_code_wrap(HWND window, IUIAutomation* client, IUIAutomationElement* host)
{
	IUIAutomationElement* edit = find_input(client, host, L"Audit multiline edit");
	IUIAutomationTextPattern* pattern = NULL;
	IUIAutomationTextRange *document = NULL, *line, *paragraph;
	int moved = 0;
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_TextPatternId, (IUnknown**)&pattern));
	REQUIRE(pattern);
	HR(IUIAutomationTextPattern_get_DocumentRange(pattern, &document));
	REQUIRE(document);
	line = find_text_range(document, L"alpha");
	HR(IUIAutomationTextRange_Clone(line, &paragraph));
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(line, TextUnit_Line));
	check_range_text(line, L"alpha ");
	HR(IUIAutomationTextRange_Move(line, TextUnit_Line, 1, &moved));
	CHECK(moved == 1);
	check_range_text(line, L"beta ");
	HR(IUIAutomationTextRange_MoveEndpointByUnit(line, TextPatternRangeEndpoint_End, TextUnit_Line, 1, &moved));
	CHECK(moved == 1);
	check_range_text(line, L"beta gamma ");
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(paragraph, TextUnit_Paragraph));
	check_range_text(paragraph, wrap_paragraph);
	IUIAutomationTextRange_Release(line);
	line = find_text_range(document, L"alpha");
	SendMessageW(window, AUDIT_CODE_WIDTH, 180, 0);
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(line, TextUnit_Line));
	check_range_text(line, L"alpha beta gamma ");
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(line, TextUnit_Paragraph));
	check_range_text(line, wrap_paragraph);
	IUIAutomationTextRange_Release(paragraph);
	IUIAutomationTextRange_Release(line);
	IUIAutomationTextRange_Release(document);
	IUIAutomationTextPattern_Release(pattern);
	IUIAutomationElement_Release(edit);
}

static void check_code_bounded(HWND window, IUIAutomation* client, IUIAutomationElement* host)
{
	LRESULT size = audit_code_remote ? SendMessageW(window, AUDIT_CODE_BUDGET_START, 0, 0) : 0;
	IUIAutomationElement* edit = find_input(client, host, L"Audit multiline edit");
	IUIAutomationTextPattern *pattern = NULL, *again = NULL;
	IUIAutomationTextRange* document = NULL;
	IUIAutomationTextRangeArray* visible = NULL;
	BOOL available = FALSE;
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_TextPatternId, (IUnknown**)&pattern));
	REQUIRE(pattern);
	if (!audit_code_remote) size = SendMessageW(window, AUDIT_CODE_BUDGET_START, 0, 0);
	REQUIRE(size > 8 * 1024 * 1024 - 100);
	HR(IUIAutomationTextPattern_get_DocumentRange(pattern, &document));
	REQUIRE(document);
	const wchar_t* wanted[] = {L"", L"A", L"A", L"A\xd83d\xde42", L"A\xd83d\xde42\x4e2d", L"A\xd83d\xde42\x4e2d!"};
	for ( int i = 0; i < (int)(sizeof(wanted) / sizeof(wanted[0])); ++i ) {
		BSTR string = NULL;
		HRESULT hr = IUIAutomationTextRange_GetText(document, i, &string);
		CHECK(SUCCEEDED(hr) && string && !wcscmp(string, wanted[i]));
		SysFreeString(string);
	}
	CHECK(SUCCEEDED(IUIAutomationTextPattern_GetVisibleRanges(pattern, &visible)) && visible != NULL);
	if (visible) IUIAutomationTextRangeArray_Release(visible);
	IUIAutomationTextRange* cloned = NULL;
	CHECK(SUCCEEDED(IUIAutomationTextRange_Clone(document, &cloned)) && cloned != NULL);
	if (cloned) IUIAutomationTextRange_Release(cloned);
	CHECK(SUCCEEDED(IUIAutomationElement_GetCurrentPattern(edit, UIA_TextPatternId, (IUnknown**)&again)) && again);
	if (again) IUIAutomationTextPattern_Release(again);
	VARIANT supported;
	VariantInit(&supported);
	if (SUCCEEDED(IUIAutomationElement_GetCurrentPropertyValue(edit, UIA_IsTextPatternAvailablePropertyId, &supported)))
		available = supported.vt == VT_BOOL && supported.boolVal == VARIANT_TRUE;
	VariantClear(&supported);
	CHECK(available);
	if (audit_code_remote) {
		for (int i = 0; i < 12; ++i) {
			IUIAutomationElement* discovered = find_input(client, host, L"Audit multiline edit");
			RECT bounds;
			BOOL equal = FALSE;
			CHECK(SUCCEEDED(IUIAutomationElement_get_CurrentBoundingRectangle(discovered, &bounds)) &&
				bounds.left < bounds.right && bounds.top < bounds.bottom &&
				SUCCEEDED(IUIAutomation_CompareElements(client, edit, discovered, &equal)) && equal);
			IUIAutomationElement_Release(discovered);
			BSTR prefix = NULL;
			CHECK(SUCCEEDED(IUIAutomationTextRange_GetText(document, 5, &prefix)) &&
				prefix && !wcscmp(prefix, wanted[5]));
			SysFreeString(prefix);
		}
	} else {
		RECT bounds;
		IUIAutomationElement* hit = NULL;
		BOOL equal = FALSE;
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(edit, &bounds));
		POINT point = {bounds.left + (bounds.right - bounds.left) / 2, bounds.top + (bounds.bottom - bounds.top) / 2};
		CHECK(SUCCEEDED(IUIAutomation_ElementFromPoint(client, point, &hit)) && hit &&
			SUCCEEDED(IUIAutomation_CompareElements(client, edit, hit, &equal)) && equal);
		if (hit) IUIAutomationElement_Release(hit);
	}
	IUIAutomationValuePattern* value = NULL;
	BSTR full = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_ValuePatternId, (IUnknown**)&value));
	REQUIRE(value);
	const wchar_t* final_prefix = L"A\xd83d\xde42\x4e2d!B\xd83d\xde00\n";
	const UINT value_length = (UINT)(size - 6);
	if (audit_code_remote) {
		CHECK(SUCCEEDED(IUIAutomationValuePattern_get_CurrentValue(value, &full)) && full &&
			SysStringLen(full) == value_length && !wcsncmp(full, final_prefix, wcslen(final_prefix)));
		SysFreeString(full);
		full = NULL;
		final_prefix = L"A\xd83d\xde42\x4e2d?B\xd83d\xde00\n";
		AcquireSRWLockExclusive(&probe.lock);
		probe.value_prefix = final_prefix;
		probe.value_length = value_length;
		ReleaseSRWLockExclusive(&probe.lock);
		HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, edit, TreeScope_Element,
			NULL, &probe.iface, &properties[EVENT_VALUE], 1));
		HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Text_TextChangedEventId, edit,
			TreeScope_Element, NULL, &text_probe.iface));
		CHECK(SendMessageW(window, AUDIT_CODE_BUDGET_EDIT, 0, 0) == 1);
		(void)wait_events(EVENT_VALUE, 1, 2000);
		(void)wait_text_count(&text_probe.text, 1, 2000);
		Sleep(200);
		probe_result changed = read_events(EVENT_VALUE);
		LONG text_changes = InterlockedCompareExchange(&text_probe.text, 0, 0);
		printf("Large CodeEdit events: value=%ld bad_value=%ld text=%ld\n", changed.count, changed.bad_payload, text_changes);
		CHECK(changed.count == 1 && changed.bad_payload == 0);
		CHECK(text_changes == 1);
		HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_Text_TextChangedEventId, edit, &text_probe.iface));
		HR(IUIAutomation_RemovePropertyChangedEventHandler(client, edit, &probe.iface));
	}
	CHECK(SendMessageW(window, AUDIT_CODE_BUDGET_STOP, 0, 0) == 0);
	HR(IUIAutomationValuePattern_get_CurrentValue(value, &full));
	CHECK(full && SysStringLen(full) == value_length && !wcsncmp(full, final_prefix, wcslen(final_prefix)));
	SysFreeString(full);
	if (audit_code_remote) {
		CHECK(SendMessageW(window, AUDIT_CODE_VALUE_SHORT, 1, 0) == 1);
		check_value(value, L"left");
		CHECK(SendMessageW(window, AUDIT_CODE_VALUE_SHORT, 0, 0) == 1);
		check_value(value, L"");
		CHECK(SendMessageW(window, AUDIT_CODE_VALUE_CUSTOM, 0, 0) == 1);
		IUIAutomationElement* custom = find_input(client, host, L"Audit multiline edit");
		IUIAutomationValuePattern* projected = NULL;
		HR(IUIAutomationElement_GetCurrentPattern(custom, UIA_ValuePatternId, (IUnknown**)&projected));
		REQUIRE(projected);
		check_value(projected, L"projected value");
		IUIAutomationValuePattern_Release(projected);
		IUIAutomationElement_Release(custom);
	}
	IUIAutomationValuePattern_Release(value);
	printf("Native bounded reads from %lld UTF-8 bytes\n", (long long)size);
	IUIAutomationTextRange_Release(document);
	IUIAutomationTextPattern_Release(pattern);
	IUIAutomationElement_Release(edit);
}

static DWORD WINAPI client_thread(void* arg)
{
	HWND window = arg;
	IUIAutomation* client;
	IUIAutomationElement *host, *edit, *password;
	IUIAutomationValuePattern* value = NULL;
	IUIAutomationTextPattern *text_pattern = NULL, *fresh = NULL;
	IUIAutomationTextRange *retained = NULL, *current = NULL;
	BSTR stale_text = NULL;
	BOOL readonly;
	HRESULT hr;
	LONG readonly_count, password_count;

	if (!audit_code_remote) {
		HDESK desktop = GetThreadDesktop(GetWindowThreadProcessId(window, NULL));
		REQUIRE(desktop && SetThreadDesktop(desktop));
	}
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	REQUIRE(host);
	if (audit_code_bounded) check_code_bounded(window, client, host);
	else if (audit_code_wrap) check_code_wrap(window, client, host);
	else {
		check_multiline_readonly(window, client, host);
		check_multiline_text(window, client, host);
	}
	if (audit_code_edit) {
		IUIAutomationElement_Release(host);
		IUIAutomation_Release(client);
		CoUninitialize();
		return 0;
	}
	edit = find_input(client, host, L"Audit input");
	password = find_input(client, host, L"Audit password");
	IUIAutomationElement* long_edit = find_input(client, host, L"Audit long input");
	check_text_scroll(window, long_edit);
	check_range_edits(window, long_edit);
	check_grapheme_ranges(window, long_edit);
	IUIAutomationElement_Release(long_edit);
	check_edit_role(edit, FALSE);
	check_protected(password);
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_ValuePatternId, (IUnknown**)&value));
	REQUIRE(value);
	text_pattern = check_text_pattern(edit, TRUE);
	printf("Normal Input TextPattern: %s\n", text_pattern ? "available" : "unavailable");
	check_value(value, L"A\xd83d\xde00W");
	if (text_pattern) {
		HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Text_TextSelectionChangedEventId,
			edit, TreeScope_Element, NULL, &text_probe.iface));
		HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Text_TextChangedEventId,
			edit, TreeScope_Element, NULL, &text_probe.iface));
		check_native_text(window, edit, text_pattern);
	}
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &readonly));
	CHECK(!readonly);
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, edit, TreeScope_Element,
		NULL, &probe.iface, properties, EVENT_COUNT));
	HR(IUIAutomationValuePattern_SetValue(value, L"public change"));
	SendMessageW(window, AUDIT_TICK, 0, 0);
	check_value(value, L"public change");
	probe_result change = wait_events(EVENT_VALUE, 1, 1200);
	CHECK(change.count == 1 && !change.bad_payload);

	check_readonly(window, value, TRUE);
	fresh = check_text_pattern(edit, TRUE);
	if (fresh) {
		VARIANT attr;
		HR(IUIAutomationTextPattern_get_DocumentRange(fresh, &retained));
		REQUIRE(retained);
		check_range_text(retained, L"public change");
		HR(IUIAutomationTextRange_GetAttributeValue(retained, UIA_IsReadOnlyAttributeId, &attr));
		CHECK(attr.vt == VT_BOOL && attr.boolVal == VARIANT_TRUE);
		VariantClear(&attr);
		HR(IUIAutomationTextRange_Select(retained));
		check_selection_text(fresh, L"public change");
		IUIAutomationTextPattern_Release(fresh);
	}
	CHECK(FAILED(IUIAutomationValuePattern_SetValue(value, L"rejected write")));
	check_value(value, L"public change");
	readonly_count = read_events(EVENT_READONLY).count;
	SendMessageW(window, AUDIT_READONLY, TRUE, 0);
	CHECK(wait_events(EVENT_READONLY, readonly_count + 1, 200).count == readonly_count);
	check_readonly(window, value, FALSE);
	fresh = check_text_pattern(edit, TRUE);
	if (fresh) IUIAutomationTextPattern_Release(fresh);
	readonly_count = read_events(EVENT_READONLY).count;
	SendMessageW(window, AUDIT_READONLY_ROUND_TRIP, 0, 0);
	CHECK(wait_events(EVENT_READONLY, readonly_count + 1, 200).count == readonly_count);

	check_password_transition(window, edit, TRUE);
	check_protected(edit);
	if (text_pattern) check_protected_pattern(text_pattern);
	if (retained) check_revoked_range(retained);
	password_count = read_events(EVENT_PASSWORD).count;
	SendMessageW(window, AUDIT_PASSWORD, TRUE, 0);
	CHECK(wait_events(EVENT_PASSWORD, password_count + 1, 200).count == password_count);
	LONG text_events = InterlockedCompareExchange(&text_probe.text, 0, 0);
	LONG selection_events = InterlockedCompareExchange(&text_probe.selection, 0, 0);
	SendMessageW(window, AUDIT_PROTECTED_TEXT, 0, 0);
	SendMessageW(window, AUDIT_SET_SELECTION, 1, 3);
	if (text_pattern) {
		CHECK(wait_text_count(&text_probe.text, text_events + 1, 200) == text_events);
		CHECK(wait_text_count(&text_probe.selection, selection_events + 1, 200) == selection_events);
		check_protected_pattern(text_pattern);
	}
	hr = IUIAutomationValuePattern_get_CurrentValue(value, &stale_text);
	printf("Retained protected Value: hr=0x%08lx, empty=%d\n", (unsigned long)hr,
		!stale_text || !SysStringLen(stale_text));
	CHECK(!stale_text || !SysStringLen(stale_text));
	SysFreeString(stale_text);
	CHECK(FAILED(IUIAutomationValuePattern_SetValue(value, L"rejected write")));
	change = wait_events(EVENT_VALUE, 2, 200);
	CHECK(change.count == 1 && !change.bad_payload);
	check_password_transition(window, edit, FALSE);
	check_value(value, L"private sample");
	fresh = check_text_pattern(edit, TRUE);
	if (fresh) {
		HR(IUIAutomationTextPattern_get_DocumentRange(fresh, &current));
		REQUIRE(current);
		check_range_text(current, L"private sample");
	}
	if (retained) check_revoked_range(retained);
	password_count = read_events(EVENT_PASSWORD).count;
	LONG availability_count = read_events(EVENT_TEXT_AVAILABLE).count;
	SendMessageW(window, AUDIT_PASSWORD_ROUND_TRIP, 0, 0);
	CHECK(wait_events(EVENT_PASSWORD, password_count + 1, 200).count == password_count);
	CHECK(wait_events(EVENT_TEXT_AVAILABLE, availability_count + 1, 200).count == availability_count);
	if (current) {
		check_revoked_range(current);
		IUIAutomationTextRange_Release(current);
		current = NULL;
	}

	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, edit, &probe.iface));
	if (text_pattern) {
		HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_Text_TextChangedEventId, edit, &text_probe.iface));
		HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_Text_TextSelectionChangedEventId, edit, &text_probe.iface));
		IUIAutomationTextPattern_Release(text_pattern);
	}
	if (retained) IUIAutomationTextRange_Release(retained);
	if (fresh) {
		HR(IUIAutomationTextPattern_get_DocumentRange(fresh, &current));
		REQUIRE(current);
		SendMessageW(window, AUDIT_DESTROY_FIELD, 0, 0);
		check_revoked_range(current);
		check_protected_pattern(fresh);
		IUIAutomationTextRange_Release(current);
		IUIAutomationTextPattern_Release(fresh);
	}
	IUIAutomationValuePattern_Release(value);
	IUIAutomationElement_Release(password);
	IUIAutomationElement_Release(edit);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

static xui_widget add_field(xui_widget root, const char* name, const char* value, int password, float y)
{
	xui_widget widget;
	xui_input_desc_t desc = {.iSize = sizeof(desc), .sText = value, .bPassword = password};
	OK(xuiInputCreate(context, &widget, &desc));
	OK(xuiWidgetAddChild(root, widget));
	OK(xuiWidgetSetRect(widget, (xui_rect_t){16, y, 200, 36}));
	OK(xuiWidgetSetAccessibleName(widget, name));
	return widget;
}

int main(int argc, char** argv)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.Input.UIA.Probe"};
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop = NULL;
	wchar_t desktop_name[64];
	xui_test_proxy_state_t proxy;
	xui_font font = NULL;
	xui_widget root;
	HWND window;
	HANDLE thread;
	DWORD started, result;
	MSG message;

	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc == 3 && !strcmp(argv[1], "--code-edit-bounded-client")) {
		window = (HWND)(UINT_PTR)strtoull(argv[2], NULL, 10);
		DWORD owner;
		REQUIRE(GetWindowThreadProcessId(window, &owner) && owner != GetCurrentProcessId());
		printf("Bounded CodeEdit provider=%lu client=%lu\n", owner, GetCurrentProcessId());
		audit_code_edit = audit_code_bounded = audit_code_remote = 1;
		DWORD client_status = client_thread(window);
		printf("Remote bounded CodeEdit UIA: %d checks, %d failures\n", checks, failures);
		return client_status || failures ? 1 : 0;
	}
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--require-password-events")) require_password_events = 1;
		else if (!strcmp(argv[i], "--require-text-pattern")) require_text_pattern = 1;
		else if (!strcmp(argv[i], "--code-edit")) audit_code_edit = 1;
		else if (!strcmp(argv[i], "--code-edit-wrap")) audit_code_edit = audit_code_wrap = 1;
		else if (!strcmp(argv[i], "--code-edit-bounded")) audit_code_edit = audit_code_bounded = 1;
		else if (!strcmp(argv[i], "--code-edit-bounded-remote")) audit_code_edit = audit_code_bounded = audit_code_remote = 1;
		else REQUIRE(0);
	}
	int x = 0, y = 0;
	if (audit_code_remote) {
		x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
		y = GetSystemMetrics(SM_YVIRTUALSCREEN);
	} else {
		swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-Input-UIA-%lu", GetCurrentProcessId());
		desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
		REQUIRE(desktop && SetThreadDesktop(desktop));
	}
	REQUIRE(ImmDisableIME(0));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	window = CreateWindowExW(audit_code_remote ? WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW : 0,
		wc.lpszClassName, L"Input UIA probe", WS_OVERLAPPEDWINDOW, x, y, 320, 220, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	ShowWindow(window, SW_SHOWNOACTIVATE);

	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "input-test.ttf", 16, 0));
	OK(xuiSetDefaultFont(context, font));
	OK(xuiSetViewportSize(context, SCROLL_VIEWPORT_WIDTH, SCROLL_VIEWPORT_HEIGHT));
	OK(xuiTestSurfaceCreate(&proxy, &target, SCROLL_VIEWPORT_WIDTH, SCROLL_VIEWPORT_HEIGHT,
		XUI_SURFACE_USAGE_TARGET));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetCreate(context, &clip));
	OK(xuiWidgetAddChild(root, clip));
	OK(xuiWidgetSetOverflow(clip, XUI_OVERFLOW_CLIP));
	OK(xuiWidgetSetRect(clip, (xui_rect_t){0, 0, 300, 120}));
	field = add_field(clip, "Audit input", "A\xf0\x9f\x98\x80" "W", 0, 8);
	(void)add_field(root, "Audit password", "private initial", 1, 56);
	long_field = add_field(root, "Audit long input", long_text, 0, 104);
	xui_text_edit_desc_t multiline_desc = {.iSize = sizeof(multiline_desc), .sText = "first\nsecond \xe4\xba\x8c"};
	if (audit_code_edit) {
		xui_code_edit_desc_t code = {.iSize = sizeof(code),
			.sText = audit_code_wrap ? wrap_sample : multiline_desc.sText, .bWordWrap = audit_code_wrap};
		OK(xuiCodeEditCreate(context, &multiline, &code));
	} else OK(xuiTextEditCreate(context, &multiline, &multiline_desc));
	OK(xuiWidgetAddChild(root, multiline));
	OK(xuiWidgetSetRect(multiline, (xui_rect_t){audit_code_wrap ? 16 : 220, 8, 72, 90}));
	OK(xuiWidgetSetAccessibleName(multiline, "Audit multiline edit"));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window,
		(xui_rect_t){0, 0, SCROLL_VIEWPORT_WIDTH, SCROLL_VIEWPORT_HEIGHT}));

	started = GetTickCount();
	if (audit_code_remote) {
		wchar_t executable[MAX_PATH], command[MAX_PATH + 80];
		DWORD length = GetModuleFileNameW(NULL, executable, MAX_PATH);
		REQUIRE(length && length < MAX_PATH);
		REQUIRE(swprintf(command, MAX_PATH + 80, L"\"%ls\" --code-edit-bounded-client %llu", executable,
			(unsigned long long)(UINT_PTR)window) > 0);
		STARTUPINFOW startup = {.cb = sizeof(startup)};
		PROCESS_INFORMATION child;
		REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
		CloseHandle(child.hThread);
		thread = child.hProcess;
	} else {
		thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	}
	REQUIRE(thread);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		if (audit_code_remote && (GetTickCount() - started >= 30000 || GetForegroundWindow() == window)) {
			TerminateProcess(thread, 2);
			REQUIRE(0 && "remote client timed out or the offscreen host activated");
		}
		REQUIRE(audit_code_remote || GetTickCount() - started < 15000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	if (audit_code_remote) {
		REQUIRE(GetExitCodeProcess(thread, &result) && GetForegroundWindow() != window);
	} else REQUIRE(GetExitCodeThread(thread, &result) && !result);
	CloseHandle(thread);
	xuiDestroy(context);
	proxy.tProxy.surfaceDestroy(&proxy.tProxy, target);
	proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	if (desktop) REQUIRE(SetThreadDesktop(original) && CloseDesktop(desktop));
	if (audit_code_remote) return (int)result;
	printf("%s UIA: %d checks, %d failures\n", audit_code_bounded ? "Bounded CodeEdit" : audit_code_wrap ? "Wrapped CodeEdit" :
		audit_code_edit ? "CodeEdit" : "Input", checks, failures);
	return failures != 0;
}
