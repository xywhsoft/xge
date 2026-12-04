#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "ComboBox UIA line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { \
	fprintf(stderr, "ComboBox UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)
#define RELEASE(p) IUnknown_Release((IUnknown*)(p))

enum { WIDTH = 400, HEIGHT = 240 };
enum { DESKTOP_FAILURE = 3, CLIENT_TIMEOUT = 124 };
enum { FIRST, DIVIDER, DISABLED, SECOND, LAST };
enum { AUDIT_HOVER = WM_APP + 1, AUDIT_REPLACE, AUDIT_STATE, AUDIT_PUMP, AUDIT_SCROLL_TOP, AUDIT_ROW_POINT,
	AUDIT_REFLOW, AUDIT_MEASURE_COUNT, AUDIT_FOCUS_COUNT };
static const xui_combobox_item_t options[] = {
	{.sText="First choice", .iValue=10, .bEnabled=1},
	{.bSeparator=1},
	{.sText="Disabled choice", .iValue=20},
	{.sText="Second choice", .iValue=30, .bEnabled=1},
	{.sText="Last choice", .iValue=40, .bEnabled=1},
};
static const xui_combobox_item_t replacement[] = {
	{.sText="Replacement choice", .iValue=99, .bEnabled=1}
};
static xui_context context;
static xui_widget root, combo, menu;
static xui_test_proxy_state_t* host_proxy;
static int commits, list_events, reopen_on_select, menu_focus_events, owner_value_events;

static void on_select(xui_widget widget, int index, int value, void* user)
{
	(void)user;
	CHECK(widget == combo && xuiComboBoxGetSelected(combo) == index);
	CHECK(xuiComboBoxGetSelectedValue(combo) == value);
	++commits;
	if (reopen_on_select) {
		OK(xuiComboBoxClose(combo));
		OK(xuiComboBoxOpen(combo));
	}
}

static void on_event(xui_context ctx, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	(void)ctx;
	(void)user;
	if (widget == menu && event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED) ++list_events;
	if (widget == menu && event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED) ++menu_focus_events;
	if (widget == combo && event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED) ++owner_value_events;
}

static void setup(xui_test_proxy_state_t* proxy)
{
	const xui_combobox_desc_t desc = {.iSize=sizeof(desc), .arrItemData=options,
		.iItemCount=sizeof(options)/sizeof(*options), .iSelected=FIRST,
		.sPlaceholder="Choose a value", .fItemHeight=25, .fPopupMaxHeight=160};
	xuiTestProxyInit(proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy->tProxy));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiComboBoxCreate(context, &combo, &desc));
	OK(xuiWidgetAddChild(root, combo));
	OK(xuiWidgetSetRect(combo, (xui_rect_t){24, 20, 176, 30}));
	OK(xuiComboBoxSetSelect(combo, on_select, NULL));
	menu = xuiComboBoxGetMenuWidget(combo);
	CHECK(menu != NULL);
	OK(xuiWidgetSetAccessibleName(xuiComboBoxGetPopupWidget(combo), "Popup chrome"));
	OK(xuiSetFocusWidget(context, combo));
	OK(xuiLayout(context));
}

static xui_accessible_node_t node(xui_widget widget, int index)
{
	xui_accessible_node_t value = {.iSize=sizeof(value)};
	OK(xuiWidgetGetAccessibleNode(widget, index, &value));
	return value;
}

static int run_model(void)
{
	xui_test_proxy_state_t proxy;
	setup(&proxy);
	OK(xuiComboBoxOpen(combo));
	OK(xuiLayout(context));
	CHECK(node(menu, 0).iRole == XUI_ACCESSIBLE_ROLE_LIST);
	CHECK(xuiWidgetGetAccessibleNodeCount(menu) == 6);
	CHECK(node(menu, DIVIDER+1).iRole == XUI_ACCESSIBLE_ROLE_SEPARATOR);
	CHECK(node(menu, FIRST+1).iState & XUI_ACCESSIBLE_STATE_SELECTED);
	OK(xuiSetAccessibilityEventCallback(context, on_event, NULL));
	OK(xuiMenuSetHoverIndex(menu, SECOND));
	OK(xuiUpdate(context, 0));
	xui_accessible_node_t second = node(menu, SECOND+1), disabled = node(menu, DISABLED+1);
	CHECK(second.iRole == XUI_ACCESSIBLE_ROLE_LIST_ITEM &&
		(second.iState & XUI_ACCESSIBLE_STATE_FOCUSED) && !(second.iState & XUI_ACCESSIBLE_STATE_SELECTED));
	CHECK(list_events == 0);
	CHECK(xuiWidgetPerformAccessibleAction(menu, disabled.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) != XUI_OK);
	CHECK(xuiWidgetPerformAccessibleAction(menu, second.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) != XUI_OK);
	OK(xuiWidgetPerformAccessibleAction(menu, second.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
	OK(xuiUpdate(context, 0));
	printf("model list selection events after one commit: %d\n", list_events);
	CHECK((node(menu, SECOND+1).iState & XUI_ACCESSIBLE_STATE_SELECTED) && list_events == 1);
	CHECK(xuiComboBoxIsOpen(combo) && commits == 1 && !strcmp(xuiComboBoxGetText(combo), "Second choice"));
	OK(xuiWidgetPerformAccessibleAction(menu, second.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
	OK(xuiUpdate(context, 0));
	CHECK(commits == 1 && list_events == 1);
	int enabled[] = {1, 1, 0, 0, 1};
	OK(xuiComboBoxSetEnabledItems(combo, enabled, 5));
	OK(xuiUpdate(context, 0));
	CHECK(xuiComboBoxGetSelected(combo) == -1 && list_events == 2);
	CHECK(node(menu, SECOND+1).iId == second.iId && !(node(menu, SECOND+1).iState & XUI_ACCESSIBLE_STATE_SELECTED));
	OK(xuiComboBoxSetItemData(combo, options, 5));
	OK(xuiComboBoxClose(combo));
	CHECK(xuiWidgetGetAccessibleNodeCount(menu) == 0);
	OK(xuiComboBoxOpen(combo));
	CHECK(xuiWidgetPerformAccessibleAction(menu, second.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_ERROR_NOT_FOUND);
	second = node(menu, SECOND+1);
	reopen_on_select = 1;
	OK(xuiWidgetPerformAccessibleAction(menu, second.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
	CHECK(commits == 2 && xuiComboBoxIsOpen(combo) && node(menu, SECOND+1).iId != second.iId);
	reopen_on_select = 0;
	OK(xuiComboBoxClose(combo));
	OK(xuiComboBoxSetMode(combo, XUI_COMBOBOX_MODE_EDIT));
	OK(xuiComboBoxOpen(combo));
	OK(xuiComboBoxSetText(combo, "Typed text"));
	CHECK(xuiComboBoxGetSelected(combo) == -1 && !(node(menu, SECOND+1).iState & XUI_ACCESSIBLE_STATE_SELECTED));
	int start, end;
	xui_widget input = xuiComboBoxGetInputWidget(combo);
	OK(xuiInputSetSelection(input, 2, 5));
	OK(xuiUpdate(context, 0));
	const int changes = xuiComboBoxGetChangeCount(combo), value_events = owner_value_events;
	OK(xuiWidgetSetAccessibleTextValue(combo, node(combo, 0).iId, "Typed text"));
	OK(xuiUpdate(context, 0));
	OK(xuiInputGetSelection(input, &start, &end));
	CHECK(start == 2 && end == 5);
	CHECK(xuiComboBoxGetChangeCount(combo) == changes && owner_value_events == value_events);
	OK(xuiWidgetPerformAccessibleAction(menu, node(menu, FIRST+1).iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
	CHECK(commits == 3 && !strcmp(xuiComboBoxGetText(combo), "First choice"));
	uint64_t before = node(menu, FIRST+1).iId;
	OK(xuiComboBoxSetItemData(combo, replacement, 1));
	CHECK(node(menu, FIRST+1).iId != before);
	CHECK(xuiWidgetPerformAccessibleAction(menu, before, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_ERROR_NOT_FOUND);
	xuiDestroy(context);
	puts("PASS: provider roles, commit vs hover, disabled/activation guards, events, reentry, editable and replacement");
	return 0;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_HOVER:
		OK(xuiMenuSetHoverIndex(menu, (int)wp));
		OK(xuiLayout(context));
		return 1;
	case AUDIT_REPLACE:
		OK(xuiComboBoxSetItemData(combo, replacement, 1));
		OK(xuiLayout(context));
		return 1;
	case AUDIT_STATE:
		CHECK(xuiComboBoxGetSelected(combo) == (int)wp && commits == (int)lp && xuiComboBoxIsOpen(combo));
		return 1;
	case AUDIT_PUMP:
		OK(xuiLayout(context));
		OK(xuiUpdate(context, 0));
		return 1;
	case AUDIT_SCROLL_TOP:
		OK(xuiPopupSetScroll(xuiComboBoxGetPopupWidget(combo), 0, 0));
		OK(xuiLayout(context));
		OK(xuiUpdate(context, 0));
		return 1;
	case AUDIT_ROW_POINT: {
		xui_rect_t world = xuiWidgetGetWorldRect(menu);
		xui_rect_t row = xuiMenuGetItemRect(menu, (int)wp);
		POINT point = {(LONG)(world.fX + row.fX + row.fW * .5f),
			(LONG)(world.fY + row.fY + row.fH * .5f)};
		CHECK(row.fW > 0 && row.fH > 0 && ClientToScreen(window, &point));
		return MAKELRESULT((short)point.x, (short)point.y);
	}
	case AUDIT_REFLOW: {
		const xui_style_property_t style = {.iSize=sizeof(style), .sName="font.name",
			.tValue={.iSize=sizeof(xui_style_value_t), .iType=XUI_STYLE_VALUE_STRING, .sText="audit-large"}};
		if (wp) {
			OK(xuiWidgetSetInlineStyle(root, &style, 1));
			OK(xuiStyleRefresh(context));
		} else {
			OK(xuiComboBoxSetPopupMaxHeight(combo, 56));
			OK(xuiComboBoxSetMetrics(combo, 30, 1));
		}
		return 1;
	}
	case AUDIT_MEASURE_COUNT:
		return host_proxy->iTextMeasureCount;
	case AUDIT_FOCUS_COUNT:
		return menu_focus_events;
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* parent,
	enum TreeScope scope, const wchar_t* name, int count)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElementArray* elements = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT value = {.vt=VT_BSTR, .bstrVal=SysAllocString(name)};
	int actual;
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindAll(parent, scope, condition, &elements));
	HR(IUIAutomationElementArray_get_Length(elements, &actual));
	if (actual != count) fwprintf(stderr, L"Name '%ls': got %d, expected %d\n", name, actual, count);
	CHECK(actual == count);
	if (actual) HR(IUIAutomationElementArray_GetElement(elements, 0, &result));
	RELEASE(elements);
	RELEASE(condition);
	return result;
}

static void* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	return result;
}

static void same_element(IUIAutomation* client, IUIAutomationElement* a, IUIAutomationElement* b, BOOL expected)
{
	BOOL same = FALSE;
	CHECK(a != NULL && b != NULL);
	HR(IUIAutomation_CompareElements(client, a, b, &same));
	CHECK(!!same == !!expected);
}

typedef struct { size_t count; LONG data[16]; } runtime_id;

static runtime_id identity(IUIAutomationElement* element)
{
	runtime_id id = {0};
	SAFEARRAY* array = NULL;
	LONG low, high, *data;
	HR(IUIAutomationElement_GetRuntimeId(element, &array));
	CHECK(array && SafeArrayGetDim(array) == 1);
	HR(SafeArrayGetLBound(array, 1, &low));
	HR(SafeArrayGetUBound(array, 1, &high));
	CHECK(high >= low && (LONGLONG)high - low < (LONGLONG)(sizeof(id.data)/sizeof(*id.data)));
	id.count = (size_t)((LONGLONG)high - low + 1);
	HR(SafeArrayAccessData(array, (void**)&data));
	memcpy(id.data, data, id.count * sizeof(*data));
	HR(SafeArrayUnaccessData(array));
	HR(SafeArrayDestroy(array));
	return id;
}

static void expect_selection(IUIAutomation* client, IUIAutomationSelectionPattern* selection, IUIAutomationElement* expected)
{
	IUIAutomationElementArray* items = NULL;
	int count;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &items));
	HR(IUIAutomationElementArray_get_Length(items, &count));
	CHECK(count == !!expected);
	if (expected) {
		IUIAutomationElement* item = NULL;
		HR(IUIAutomationElementArray_GetElement(items, 0, &item));
		same_element(client, item, expected, TRUE);
		RELEASE(item);
	}
	RELEASE(items);
}

static LONG count_now(LONG volatile* count)
{
	return InterlockedCompareExchange(count, 0, 0);
}

static LONG geometry_refs = 1, event_refs = 1;
static LONG into_view, out_of_view, bounds_changes, bad_properties, selected_events, list_invalidations;
static LONG draft_values, changed_values;
static ULONG STDMETHODCALLTYPE geometry_add(IUIAutomationPropertyChangedEventHandler* handler)
{ (void)handler; return (ULONG)InterlockedIncrement(&geometry_refs); }
static ULONG STDMETHODCALLTYPE geometry_release(IUIAutomationPropertyChangedEventHandler* handler)
{ (void)handler; return (ULONG)InterlockedDecrement(&geometry_refs); }
static HRESULT STDMETHODCALLTYPE geometry_query(IUIAutomationPropertyChangedEventHandler* handler, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationPropertyChangedEventHandler))
		return E_NOINTERFACE;
	*out = handler;
	geometry_add(handler);
	return S_OK;
}
static HRESULT STDMETHODCALLTYPE geometry_change(IUIAutomationPropertyChangedEventHandler* handler,
	IUIAutomationElement* sender, PROPERTYID property, VARIANT value)
{
	(void)handler;
	(void)sender;
	if (property == UIA_IsOffscreenPropertyId && value.vt == VT_BOOL) {
		InterlockedIncrement(value.boolVal ? &out_of_view : &into_view);
	} else if (property == UIA_BoundingRectanglePropertyId && value.vt == (VT_ARRAY | VT_R8) && value.parray) {
		InterlockedIncrement(&bounds_changes);
	} else if (property == UIA_ValueValuePropertyId && value.vt == VT_BSTR && value.bstrVal) {
		if (!wcscmp(value.bstrVal, L"Last choice")) InterlockedIncrement(&draft_values);
		else if (!wcscmp(value.bstrVal, L"First choice")) InterlockedIncrement(&changed_values);
		else InterlockedIncrement(&bad_properties);
	} else {
		InterlockedIncrement(&bad_properties);
	}
	return S_OK;
}
static IUIAutomationPropertyChangedEventHandlerVtbl geometry_vtbl =
	{geometry_query, geometry_add, geometry_release, geometry_change};
static IUIAutomationPropertyChangedEventHandler geometry_events = {&geometry_vtbl};

static ULONG STDMETHODCALLTYPE event_add(IUIAutomationEventHandler* handler)
{ (void)handler; return (ULONG)InterlockedIncrement(&event_refs); }
static ULONG STDMETHODCALLTYPE event_release(IUIAutomationEventHandler* handler)
{ (void)handler; return (ULONG)InterlockedDecrement(&event_refs); }
static HRESULT STDMETHODCALLTYPE event_query(IUIAutomationEventHandler* handler, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationEventHandler)) return E_NOINTERFACE;
	*out = handler;
	event_add(handler);
	return S_OK;
}
static HRESULT STDMETHODCALLTYPE event_change(IUIAutomationEventHandler* handler, IUIAutomationElement* sender, EVENTID id)
{
	(void)handler;
	(void)sender;
	if (id == UIA_SelectionItem_ElementSelectedEventId) InterlockedIncrement(&selected_events);
	if (id == UIA_Selection_InvalidatedEventId) InterlockedIncrement(&list_invalidations);
	return S_OK;
}
static IUIAutomationEventHandlerVtbl event_vtbl = {event_query, event_add, event_release, event_change};
static IUIAutomationEventHandler selection_events = {&event_vtbl};

static void wait_events(HWND window, LONG* a, LONG want_a, LONG* b, LONG want_b)
{
	CHECK(SendMessageW(window, AUDIT_PUMP, 0, 0));
	DWORD began = GetTickCount();
	while ((count_now(a) < want_a || count_now(b) < want_b) && GetTickCount() - began < 1300) Sleep(10);
	Sleep(120);
}

static int hit_matches(IUIAutomation* client, POINT point, IUIAutomationElement* expected)
{
	IUIAutomationElement* hit = NULL;
	BOOL same = FALSE;
	HR(IUIAutomation_ElementFromPoint(client, point, &hit));
	if (hit) {
		HR(IUIAutomation_CompareElements(client, hit, expected, &same));
		RELEASE(hit);
	}
	return same != FALSE;
}

static void trace(const char* format, ...)
{
	char line[1200];
	int prefix = snprintf(line, sizeof(line), "ComboBox UIA [%llu ms %lu/%lu] ",
		(unsigned long long)GetTickCount64(), GetCurrentProcessId(), GetCurrentThreadId());
	if (prefix < 0 || (size_t)prefix >= sizeof(line)) return;
	va_list args;
	va_start(args, format);
	int length = vsnprintf(line + prefix, sizeof(line) - prefix, format, args);
	va_end(args);
	if (length < 0 || (size_t)length >= sizeof(line) - prefix) return;
	line[prefix + length] = '\n';
	DWORD written;
	/* The host and remote client share stderr. Write each stage in one call. */
	(void)WriteFile(GetStdHandle(STD_ERROR_HANDLE), line, (DWORD)(prefix + length + 1), &written, NULL);
}

static void attach_desktop(HDESK desktop)
{
	if (!SetThreadDesktop(desktop)) {
		trace("fixture: SetThreadDesktop failed (%lu)", GetLastError());
		ExitProcess(DESKTOP_FAILURE);
	}
}

static void desktop_name(wchar_t name[64], DWORD process)
{
	CHECK(swprintf(name, 64, L"XUI-ComboBox-%lu", process) > 0);
}

static void verify_desktop(const char* phase, const wchar_t* expected)
{
	wchar_t actual[256];
	DWORD needed;
	HDESK desktop = GetThreadDesktop(GetCurrentThreadId());
	if (!desktop || !GetUserObjectInformationW(desktop, UOI_NAME, actual, sizeof(actual), &needed)) {
		trace("fixture: %s: desktop query failed (%lu)", phase, GetLastError());
		ExitProcess(DESKTOP_FAILURE);
	}
	int matches = wcscmp(expected, actual) == 0;
	char actual_utf8[1024];
	int encoded = WideCharToMultiByte(CP_UTF8, 0, actual, -1, actual_utf8, sizeof(actual_utf8), NULL, NULL);
	trace("fixture: %s: expected=%ls actual=%s (%s)", phase, expected,
		encoded ? actual_utf8 : "<unprintable>", matches ? "match" : "desktop mismatch");
	if (!matches) ExitProcess(DESKTOP_FAILURE);
}

static int reflow_checks, reflow_failures;
#define REFLOW_CHECK(c) do { ++reflow_checks; if (!(c)) { ++reflow_failures; \
	fprintf(stderr, "ComboBox reflow line %d: %s\n", __LINE__, #c); } } while (0)

static void expect_focus(IUIAutomationElement* element, BOOL expected)
{
	BOOL focused;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	REFLOW_CHECK(!!focused == !!expected);
}

static void expect_value(IUIAutomationValuePattern* value, const wchar_t* expected)
{
	BSTR text = NULL;
	HR(IUIAutomationValuePattern_get_CurrentValue(value, &text));
	REFLOW_CHECK(text && !wcscmp(text, expected));
	SysFreeString(text);
}

static int check_remote_reflow(HWND window, IUIAutomation* client, IUIAutomationElement* owner,
	IUIAutomationExpandCollapsePattern* expand, IUIAutomationElement* list, IUIAutomationElement* first,
	IUIAutomationElement* last, IUIAutomationSelectionPattern* selection, IUIAutomationSelectionItemPattern* select_last)
{
	IUIAutomationElement* second = find_named(client, list, TreeScope_Children, L"Second choice", 1);
	IUIAutomationElement* input = find_named(client, owner, TreeScope_Descendants, L"Choose a value", 1);
	IUIAutomationSelectionItemPattern* select_first = pattern(first, UIA_SelectionItemPatternId);
	IUIAutomationValuePattern* value = pattern(owner, UIA_ValuePatternId);
	PROPERTYID value_id = UIA_ValueValuePropertyId;
	CHECK(select_first && value);
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, owner, TreeScope_Element, NULL,
		&geometry_events, &value_id, 1));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_SelectionItem_ElementSelectedEventId, list,
		TreeScope_Descendants, NULL, &selection_events));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Selection_InvalidatedEventId, list,
		TreeScope_Element, NULL, &selection_events));

	expect_focus(first, TRUE);
	expect_focus(list, FALSE);
	LRESULT focus_count = SendMessageW(window, AUDIT_FOCUS_COUNT, 0, 0);
	CHECK(SendMessageW(window, AUDIT_HOVER, SECOND, 0) && SendMessageW(window, AUDIT_PUMP, 0, 0));
	expect_focus(first, FALSE);
	expect_focus(second, TRUE);
	REFLOW_CHECK(SendMessageW(window, AUDIT_FOCUS_COUNT, 0, 0) == focus_count + 1);
	CHECK(SendMessageW(window, AUDIT_HOVER, LAST, 0) && SendMessageW(window, AUDIT_PUMP, 0, 0));
	expect_focus(second, FALSE);
	expect_focus(last, TRUE);
	REFLOW_CHECK(SendMessageW(window, AUDIT_FOCUS_COUNT, 0, 0) == focus_count + 2);
	RECT before, font, geometry;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(last, &before));
	REFLOW_CHECK(before.right > before.left && before.bottom - before.top == 25);
	CHECK(SendMessageW(window, AUDIT_REFLOW, 1, 0) && SendMessageW(window, AUDIT_PUMP, 0, 0));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(last, &font));
	REFLOW_CHECK(font.right - font.left > before.right - before.left && font.bottom - font.top == 25);
	expect_focus(last, TRUE);
	CHECK(SendMessageW(window, AUDIT_REFLOW, 0, 0) && SendMessageW(window, AUDIT_PUMP, 0, 0));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(last, &geometry));
	REFLOW_CHECK(geometry.bottom - geometry.top == 30);
	expect_focus(last, TRUE);
	BOOL offscreen;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(last, &offscreen));
	REFLOW_CHECK(!offscreen);
	LRESULT point = SendMessageW(window, AUDIT_ROW_POINT, LAST, 0);
	REFLOW_CHECK(hit_matches(client, (POINT){(short)LOWORD(point), (short)HIWORD(point)}, last));

	const LRESULT measures = SendMessageW(window, AUDIT_MEASURE_COUNT, 0, 0);
	REFLOW_CHECK(measures > 0);
	for (int i = 0; i < 8; ++i) {
		CHECK(SendMessageW(window, AUDIT_HOVER, LAST, 0) && SendMessageW(window, AUDIT_PUMP, 0, 0));
		expect_focus(last, TRUE);
	}
	REFLOW_CHECK(SendMessageW(window, AUDIT_MEASURE_COUNT, 0, 0) == measures);
	const LRESULT focus_delta = SendMessageW(window, AUDIT_FOCUS_COUNT, 0, 0) - focus_count;
	REFLOW_CHECK(focus_delta == 2);
	expect_value(value, L"Last choice");
	expect_selection(client, selection, NULL);
	HR(IUIAutomationValuePattern_SetValue(value, L"Last choice"));
	wait_events(window, &draft_values, 0, &changed_values, 0);
	const LONG draft_after_value = count_now(&draft_values);
	REFLOW_CHECK(!draft_after_value && !count_now(&changed_values));
	REFLOW_CHECK(!count_now(&selected_events) && !count_now(&list_invalidations));
	CHECK(SendMessageW(window, AUDIT_STATE, (WPARAM)-1, 0));

	HR(IUIAutomationSelectionItemPattern_Select(select_last));
	wait_events(window, &selected_events, 1, &list_invalidations, 1);
	expect_selection(client, selection, last);
	expect_value(value, L"Last choice");
	const LONG draft_after_select = count_now(&draft_values);
	REFLOW_CHECK(draft_after_select == draft_after_value && !count_now(&changed_values));
	REFLOW_CHECK(count_now(&selected_events) == 1 && count_now(&list_invalidations) == 1);
	CHECK(SendMessageW(window, AUDIT_STATE, LAST, 1));
	HR(IUIAutomationSelectionItemPattern_Select(select_last));
	wait_events(window, &selected_events, 1, &list_invalidations, 1);
	REFLOW_CHECK(count_now(&draft_values) == draft_after_select && !count_now(&changed_values));
	REFLOW_CHECK(count_now(&selected_events) == 1 && count_now(&list_invalidations) == 1);
	CHECK(SendMessageW(window, AUDIT_STATE, LAST, 1));

	HR(IUIAutomationSelectionItemPattern_Select(select_first));
	wait_events(window, &changed_values, 1, &selected_events, 2);
	expect_selection(client, selection, first);
	expect_value(value, L"First choice");
	REFLOW_CHECK(count_now(&changed_values) == 1 && !count_now(&bad_properties));
	REFLOW_CHECK(count_now(&selected_events) == 2 && count_now(&list_invalidations) == 2);
	CHECK(SendMessageW(window, AUDIT_STATE, FIRST, 2));
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, owner, &geometry_events));
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_SelectionItem_ElementSelectedEventId, list, &selection_events));
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_Selection_InvalidatedEventId, list, &selection_events));
	HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
	CHECK(SendMessageW(window, AUDIT_PUMP, 0, 0));
	expect_focus(input, TRUE);
	CHECK(IUIAutomationSelectionItemPattern_Select(select_last) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	printf("ComboBox remote reflow: %d named checks, %d failures; menu focus=%lld, warm measures=%lld, same/changed value=%ld/%ld, selected/list=%ld/%ld\n",
		reflow_checks, reflow_failures, (long long)focus_delta,
		(long long)(SendMessageW(window, AUDIT_MEASURE_COUNT, 0, 0) - measures),
		(long)count_now(&draft_values), (long)count_now(&changed_values), (long)count_now(&selected_events),
		(long)count_now(&list_invalidations));
	RELEASE(value);
	RELEASE(select_first);
	RELEASE(input);
	RELEASE(second);
	return reflow_failures != 0;
}

static int run_remote(HWND window, int reflow)
{
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *owner, *list, *first, *last;
	IUIAutomationExpandCollapsePattern* expand;
	IUIAutomationSelectionPattern* selection;
	IUIAutomationSelectionItemPattern* select;
	IUIAutomationScrollItemPattern* scroll;
	PROPERTYID interested[] = {UIA_BoundingRectanglePropertyId, UIA_IsOffscreenPropertyId};
	RECT row;
	BOOL offscreen;
	DWORD provider_process = 0;
	CHECK(GetWindowThreadProcessId(window, &provider_process) && provider_process != GetCurrentProcessId());
	wchar_t name[64];
	desktop_name(name, provider_process);
	verify_desktop("remote before COM", name);
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	trace("remote creating UIAutomation client");
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	verify_desktop("remote before UIA exercises", name);
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host);
	trace("remote expanding and querying options");
	owner = find_named(client, host, TreeScope_Descendants, reflow ? L"Audit editable ComboBox" : L"Choose a value", 1);
	expand = pattern(owner, UIA_ExpandCollapsePatternId);
	CHECK(expand);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	CHECK(SendMessageW(window, AUDIT_PUMP, 0, 0));
	list = find_named(client, owner, TreeScope_Children, L"ComboBox options", 1);
	first = find_named(client, list, TreeScope_Children, L"First choice", 1);
	last = find_named(client, list, TreeScope_Children, L"Last choice", 1);
	selection = pattern(list, UIA_SelectionPatternId);
	select = pattern(last, UIA_SelectionItemPatternId);
	scroll = pattern(last, UIA_ScrollItemPatternId);
	CHECK(selection && select && scroll);
	if (reflow) {
		int result = check_remote_reflow(window, client, owner, expand, list, first, last, selection, select);
		void* refs[] = {scroll, select, selection, last, first, list, expand, owner, host, client};
		for (size_t i = 0; i < sizeof(refs)/sizeof(*refs); ++i) RELEASE(refs[i]);
		CoUninitialize();
		return result;
	}
	expect_selection(client, selection, first);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(last, &offscreen));
	CHECK(offscreen);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(last, &row));
	CHECK(row.left == row.right && row.top == row.bottom);
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, last, TreeScope_Element, NULL,
		&geometry_events, interested, 2));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_SelectionItem_ElementSelectedEventId, last,
		TreeScope_Element, NULL, &selection_events));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Selection_InvalidatedEventId, list,
		TreeScope_Element, NULL, &selection_events));

	trace("remote exercising geometry and selection callbacks");
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	wait_events(window, &into_view, 1, &bounds_changes, 1);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(last, &offscreen));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(last, &row));
	LRESULT point = SendMessageW(window, AUDIT_ROW_POINT, LAST, 0);
	POINT origin = {(short)LOWORD(point), (short)HIWORD(point)};
	int shown_by_query = !offscreen && row.left <= origin.x && origin.x < row.right &&
		row.top <= origin.y && origin.y < row.bottom;
	int hit_before_hide = hit_matches(client, origin, last);
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	CHECK(SendMessageW(window, AUDIT_HOVER, LAST, 0));
	wait_events(window, &into_view, 1, &bounds_changes, 1);
	int no_op = count_now(&into_view) == 1 && count_now(&bounds_changes) == 1 &&
		!count_now(&selected_events) && !count_now(&list_invalidations);
	expect_selection(client, selection, first);
	HR(IUIAutomationSelectionItemPattern_Select(select));
	wait_events(window, &selected_events, 1, &list_invalidations, 1);
	CHECK(SendMessageW(window, AUDIT_STATE, LAST, 1));
	expect_selection(client, selection, last);

	CHECK(SendMessageW(window, AUDIT_SCROLL_TOP, 0, 0));
	wait_events(window, &out_of_view, 1, &bounds_changes, 2);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(last, &offscreen));
	CHECK(offscreen);
	int misses_after_hide = !hit_matches(client, origin, last);
	const LONG shown = count_now(&into_view), hidden = count_now(&out_of_view), geometry = count_now(&bounds_changes);
	const LONG selected = count_now(&selected_events), invalidated = count_now(&list_invalidations);
	printf("ComboBox remote UIA: query=%d hits=%d/%d geometry=%ld shown=%ld hidden=%ld select=%ld list=%ld no-op=%d invalid=%ld\n",
		shown_by_query, hit_before_hide, misses_after_hide, (long)geometry, (long)shown, (long)hidden, (long)selected,
		(long)invalidated, no_op, (long)count_now(&bad_properties));
	int passed = shown_by_query && hit_before_hide && misses_after_hide && geometry == 2 && shown == 1 && hidden == 1 &&
		selected == 1 && invalidated == 1 && no_op && !count_now(&bad_properties);
	trace("remote removing handlers and releasing COM");
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, last, &geometry_events));
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_SelectionItem_ElementSelectedEventId, last, &selection_events));
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_Selection_InvalidatedEventId, list, &selection_events));
	void* refs[] = {scroll, select, selection, last, first, list, expand, owner, host, client};
	for (size_t i = 0; i < sizeof(refs)/sizeof(*refs); ++i) RELEASE(refs[i]);
	CoUninitialize();
	return !passed;
}

static int provider_only;
typedef struct {
	HWND window;
	HDESK desktop;
	const wchar_t* desktop_name;
} client_fixture;

static DWORD WINAPI run_client(void* user)
{
	const client_fixture* fixture = user;
	HWND window = fixture->window;
	IUIAutomation *client = NULL;
	IUIAutomationElement *host = NULL, *owner, *list, *first, *second, *disabled, *parent = NULL, *fresh, *fresh_list, *new_row;
	IUIAutomationTreeWalker *raw = NULL;
	IUIAutomationExpandCollapsePattern* expand;
	IUIAutomationSelectionPattern* selection;
	IUIAutomationSelectionItemPattern *select, *blocked, *fresh_select;
	CONTROLTYPEID role;
	BOOL flag;
	if (fixture->desktop) {
		trace("local attaching worker to private desktop");
		attach_desktop(fixture->desktop);
	}
	verify_desktop("local before COM", fixture->desktop_name);
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	trace("local creating UIAutomation client");
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	verify_desktop("local before UIA exercises", fixture->desktop_name);
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	trace("local expanding and querying options");
	owner = find_named(client, host, TreeScope_Descendants, L"Choose a value", 1);
	find_named(client, host, TreeScope_Descendants, L"ComboBox options", 0);
	expand = pattern(owner, UIA_ExpandCollapsePatternId);
	CHECK(expand != NULL);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	/* Assert the old exposed role as well, so the A-side failure identifies the topology gap. */
	first = find_named(client, host, TreeScope_Descendants, L"First choice", 1);
	HR(IUIAutomationElement_get_CurrentControlType(first, &role));
	printf("open first row control type=%d (ListItem=%d)\n", role, UIA_ListItemControlTypeId);
	CHECK(role == UIA_ListItemControlTypeId);
	list = find_named(client, host, TreeScope_Descendants, L"ComboBox options", 1);
	HR(IUIAutomationElement_get_CurrentControlType(list, &role));
	CHECK(role == UIA_ListControlTypeId);
	second = find_named(client, list, TreeScope_Children, L"Second choice", 1);
	disabled = find_named(client, list, TreeScope_Children, L"Disabled choice", 1);
	selection = pattern(list, UIA_SelectionPatternId);
	select = pattern(second, UIA_SelectionItemPatternId);
	blocked = pattern(disabled, UIA_SelectionItemPatternId);
	CHECK(selection != NULL && select != NULL && blocked != NULL && pattern(second, UIA_InvokePatternId) == NULL);
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &flag));
	CHECK(!flag);
	HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection, &flag));
	CHECK(!flag);
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(select, &parent));
	same_element(client, parent, list, TRUE);
	RELEASE(parent);
	parent = NULL;
	if (!provider_only) {
		HR(IUIAutomation_get_RawViewWalker(client, &raw));
		HR(IUIAutomationTreeWalker_GetParentElement(raw, list, &parent));
		same_element(client, parent, owner, TRUE);
		RELEASE(parent);
		parent = find_named(client, owner, TreeScope_Children, L"ComboBox options", 1);
		same_element(client, parent, list, TRUE);
		RELEASE(parent);
		parent = NULL;
		HR(IUIAutomationTreeWalker_GetLastChildElement(raw, owner, &parent));
		same_element(client, parent, list, TRUE);
		RELEASE(parent);
		find_named(client, host, TreeScope_Descendants, L"Popup chrome", 0);
	}
	trace("local exercising focus and selection");
	expect_selection(client, selection, first);
	CHECK(SendMessageW(window, AUDIT_HOVER, SECOND, 0));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(second, &flag));
	CHECK(flag);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(list, &flag));
	CHECK(!flag);
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(select, &flag));
	CHECK(!flag);
	expect_selection(client, selection, first);
	CHECK(IUIAutomationSelectionItemPattern_Select(blocked) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	if (!provider_only)
		CHECK(IUIAutomationSelectionItemPattern_AddToSelection(select) == (HRESULT)UIA_E_INVALIDOPERATION);
	HR(IUIAutomationSelectionItemPattern_Select(select));
	CHECK(SendMessageW(window, AUDIT_STATE, SECOND, 1));
	expect_selection(client, selection, second);
	if (!provider_only) {
		HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(select));
		CHECK(SendMessageW(window, AUDIT_STATE, (WPARAM)-1, 1));
		expect_selection(client, selection, NULL);
		HR(IUIAutomationSelectionItemPattern_AddToSelection(select));
		CHECK(SendMessageW(window, AUDIT_STATE, SECOND, 2));
		expect_selection(client, selection, second);
	}
	trace("local checking retired and replacement rows");
	runtime_id before = identity(second);
	HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
	find_named(client, host, TreeScope_Descendants, L"ComboBox options", 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(select) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	fresh_list = find_named(client, host, TreeScope_Descendants, L"ComboBox options", 1);
	fresh = find_named(client, fresh_list, TreeScope_Children, L"Second choice", 1);
	runtime_id after = identity(fresh);
	CHECK(before.count != after.count || memcmp(before.data, after.data, before.count * sizeof(*before.data)) != 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(select) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	fresh_select = pattern(fresh, UIA_SelectionItemPatternId);
	CHECK(fresh_select != NULL && SendMessageW(window, AUDIT_REPLACE, 0, 0));
	CHECK(IUIAutomationSelectionItemPattern_Select(fresh_select) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	new_row = find_named(client, fresh_list, TreeScope_Children, L"Replacement choice", 1);
	CHECK(new_row != NULL);
	trace("local releasing COM");
	IUnknown* refs[] = {(IUnknown*)new_row, (IUnknown*)fresh_select, (IUnknown*)fresh, (IUnknown*)fresh_list,
		(IUnknown*)raw, (IUnknown*)blocked, (IUnknown*)select, (IUnknown*)selection, (IUnknown*)disabled,
		(IUnknown*)second, (IUnknown*)first, (IUnknown*)list, (IUnknown*)expand, (IUnknown*)owner, (IUnknown*)host, (IUnknown*)client};
	for (size_t i = 0; i < sizeof(refs)/sizeof(*refs); ++i) if (refs[i]) RELEASE(refs[i]);
	CoUninitialize();
	puts(provider_only ? "PASS: Win32 list provider, focus, selection, disabled, and retired rows" :
		"PASS: Win32 ComboBox-owned list, unique exposure, focus, single-choice Add/Remove/Select, and retired rows");
	return 0;
}

typedef struct {
	HDESK desktop;
	wchar_t* name;
	int remote, reflow, inherited_desktop;
} host_fixture;

static DWORD WINAPI run_host(void* user)
{
	const host_fixture* fixture = user;
	wchar_t* name = fixture->name;
	const int remote = fixture->remote, inherited_desktop = fixture->inherited_desktop;
	HDESK desktop = fixture->desktop;
	attach_desktop(desktop);
	verify_desktop("host before COM", name);
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	trace("host creating provider window");
	WNDCLASSW wc = {.lpfnWndProc=window_proc, .hInstance=GetModuleHandleW(NULL), .lpszClassName=L"XUI.ComboBox.Audit"};
	CHECK(RegisterClassW(&wc));
	RECT size = {0, 0, WIDTH, HEIGHT};
	CHECK(AdjustWindowRect(&size, WS_OVERLAPPEDWINDOW, FALSE));
	HWND window = CreateWindowW(wc.lpszClassName, L"ComboBox audit", WS_OVERLAPPEDWINDOW, 0, 0,
		size.right-size.left, size.bottom-size.top, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	trace("host setting up fixture and binding native accessibility");
	xui_test_proxy_state_t proxy;
	setup(&proxy);
	if (remote) OK(xuiComboBoxSetPopupMaxHeight(combo, 72));
	if (fixture->reflow) {
		xui_font small = NULL, large = NULL;
		host_proxy = &proxy;
		OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &small, "small.ttf", 12, 0));
		OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &large, "large.ttf", 32, 0));
		OK(xuiSetDefaultFont(context, small));
		OK(xuiRegisterFont(context, "audit-large", large));
		OK(xuiComboBoxSetMode(combo, XUI_COMBOBOX_MODE_EDIT));
		OK(xuiWidgetSetAccessibleName(combo, "Audit editable ComboBox"));
		OK(xuiComboBoxSetText(combo, "Last choice"));
		OK(xuiSetAccessibilityEventCallback(context, on_event, NULL));
		OK(xuiUpdate(context, 0));
	}
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	ShowWindow(window, SW_SHOWNOACTIVATE);
	verify_desktop("host before UIA exercises", name);
	client_fixture local = {window, inherited_desktop ? NULL : desktop, name};
	HANDLE thread;
	if (remote) {
		trace("host launching remote client");
		wchar_t executable[MAX_PATH], command[MAX_PATH + 80];
		DWORD length = GetModuleFileNameW(NULL, executable, sizeof(executable)/sizeof(*executable));
		CHECK(length && length < sizeof(executable)/sizeof(*executable));
		CHECK(swprintf(command, sizeof(command)/sizeof(*command), L"\"%ls\" %ls %llu",
			executable, fixture->reflow ? L"--remote-reflow-client" : L"--remote-client",
			(unsigned long long)(UINT_PTR)window) > 0);
		STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = name};
		PROCESS_INFORMATION child;
		CHECK(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
		CloseHandle(child.hThread);
		thread = child.hProcess;
	} else {
		trace(inherited_desktop ? "host launching inherited-desktop probe" : "host launching attached worker");
		thread = CreateThread(NULL, 0, run_client, &local, 0, NULL);
	}
	CHECK(thread != NULL);
	trace("host entering provider message pump");
	DWORD start = GetTickCount(), result;
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		MSG message;
		if (GetTickCount() - start >= 20000) {
			trace("fixture client timeout in host message pump");
			if (remote) (void)TerminateProcess(thread, CLIENT_TIMEOUT);
			ExitProcess(CLIENT_TIMEOUT);
		}
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
		OK(xuiLayout(context));
	}
	if (remote) CHECK(GetExitCodeProcess(thread, &result));
	else CHECK(GetExitCodeThread(thread, &result) && result == 0);
	trace("host tearing down provider");
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return result;
}

int main(int argc, char** argv)
{
	(void)setvbuf(stdout, NULL, _IONBF, 0);
	(void)setvbuf(stderr, NULL, _IONBF, 0);
	if (argc == 3 && (!strcmp(argv[1], "--remote-client") || !strcmp(argv[1], "--remote-reflow-client")))
		return run_remote((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), !strcmp(argv[1], "--remote-reflow-client"));
	if (argc == 2 && !strcmp(argv[1], "--model")) return run_model();
	provider_only = argc == 2 && !strcmp(argv[1], "--provider");
	const int reflow = argc == 2 && !strcmp(argv[1], "--remote-reflow");
	const int remote = reflow || (argc == 2 && !strcmp(argv[1], "--remote"));
	const int inherited_desktop = argc == 2 && !strcmp(argv[1], "--check-inherited-desktop");
	CHECK(argc == 1 || provider_only || remote || inherited_desktop);
	wchar_t name[64];
	desktop_name(name, GetCurrentProcessId());
	trace("fixture creating private desktop");
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(original && desktop);
	/* Leave the private desktop before any COM windows or hooks can exist. */
	attach_desktop(original);
	host_fixture fixture = {desktop, name, remote, reflow, inherited_desktop};
	HANDLE host = CreateThread(NULL, 0, run_host, &fixture, 0, NULL);
	CHECK(host != NULL);
	CHECK(WaitForSingleObject(host, 30000) == WAIT_OBJECT_0);
	DWORD result;
	CHECK(GetExitCodeThread(host, &result));
	CloseHandle(host);
	trace("fixture closing private desktop after host exit");
	CHECK(CloseDesktop(desktop));
	return (int)result;
}
