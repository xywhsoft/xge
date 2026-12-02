#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "icon-events line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "icon-events line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

enum { AUDIT_UPDATE = WM_APP + 1, AUDIT_KEY, AUDIT_REMOVE, AUDIT_STATE, AUDIT_CONNECTION, AUDIT_CONTROL,
	AUDIT_KNOWN_SELECTION, AUDIT_DIRECT_SELECT, AUDIT_SELECTION_BATCH, ITEM_COUNT = 12, CONTROL_PROPERTY = -1 };
static xui_context context;
static xui_widget picker, control;
static xui_icon_category category;
static xui_icon_id ids[ITEM_COUNT];
static int changes;
static BOOL (WINAPI *uia_listening)(void);

static void changed(xui_widget widget, xui_icon_id old_id, xui_icon_id new_id, void* user)
{
	(void)user;
	CHECK(widget == picker && old_id != new_id && new_id == xuiIconPickerGetSelectedId(picker));
	++changes;
}

static void semantic_event(xui_context ctx, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	(void)ctx;
	(void)user;
	if (event->iType != XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED && event->iType != XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED)
		return;
	printf("  provider %s on %s node=%llu\n", event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED ? "focus" : "selection",
		widget == picker ? "combo" : widget == control ? "control" :
		widget == xuiIconPickerGetViewportWidget(picker) ? "grid" : "other", (unsigned long long)event->iNodeId);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_UPDATE:
		if (wp) CHECK(xuiLayout(context) == XUI_OK);
		return xuiUpdate(context, 0);
	case AUDIT_KEY:
		CHECK(xuiInputKeyDown(context, (int)wp, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
		CHECK(xuiInputKeyUp(context, (int)wp, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
		return xuiUpdate(context, 0);
	case AUDIT_REMOVE:
		CHECK(xuiIconRemoveById(category, ids[ITEM_COUNT - 1]) == XUI_OK);
		CHECK(xuiLayout(context) == XUI_OK);
		return xuiUpdate(context, 0);
	case AUDIT_STATE:
		return xuiIconPickerIsOpen(picker) == (lp & 1) && changes == lp / 2 &&
			xuiIconPickerGetChangeCount(picker) == changes &&
			xuiIconPickerGetSelectedId(picker) == (wp ? ids[wp - 1] : XUI_ICON_ID_INVALID);
	case AUDIT_CONNECTION: {
		BOOL listening = uia_listening();
		printf("provider control %llu: listening=%d HWND-focus=%d active=%d foreground=%d visible=%d\n",
			(unsigned long long)wp, listening, GetFocus() == window, GetActiveWindow() == window,
			GetForegroundWindow() == window, IsWindowVisible(window));
		return listening;
	}
	case AUDIT_CONTROL:
		if (wp == 2) return xuiWidgetSetAccessibleName(control, "Audit renamed button");
		CHECK(xuiSetFocusWidget(context, wp ? control : picker) == XUI_OK);
		return xuiUpdate(context, 0);
	case AUDIT_KNOWN_SELECTION: {
		xui_widget viewport = xuiIconPickerGetViewportWidget(picker);
		CHECK(viewport);
		return xuiWidgetNotifyAccessibility(viewport, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED, 1);
	}
	case AUDIT_DIRECT_SELECT:
		CHECK(wp <= ITEM_COUNT && xuiIconPickerSetSelectedId(picker, wp ? ids[wp - 1] : XUI_ICON_ID_INVALID) == XUI_OK);
		return xuiUpdate(context, 0);
	case AUDIT_SELECTION_BATCH: {
		xui_call_scope_t scope = {0};
		xui_icon_id selected = xuiIconPickerGetSelectedId(picker);
		CHECK(xuiCallScopeBegin(context, &scope) == XUI_OK);
		if (wp == 1) {
			CHECK(xuiIconPickerSetSelectedId(picker, ids[3]) == XUI_OK);
			CHECK(xuiIconPickerClose(picker) == XUI_OK);
		} else if (wp == 2) {
			CHECK(xuiIconPickerSetSelectedId(picker, ids[2]) == XUI_OK);
			CHECK(xuiIconRemoveById(category, ids[0]) == XUI_OK);
		} else {
			CHECK(xuiIconPickerClearSelection(picker) == XUI_OK);
			CHECK(xuiIconPickerSetSelectedId(picker, selected) == XUI_OK);
		}
		CHECK(xuiCallScopeEnd(&scope) == XUI_OK);
		return xuiUpdate(context, 0);
	}
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
}

typedef struct identity {
	WCHAR name[80];
	CONTROLTYPEID role;
	LONG runtime[32];
	size_t length;
} identity;

typedef struct event_record {
	EVENTID id;
	identity sender;
	int native_window;
} event_record;

static const EVENTID selection_events[] = {
	UIA_Selection_InvalidatedEventId, UIA_SelectionItem_ElementSelectedEventId,
	UIA_SelectionItem_ElementAddedToSelectionEventId, UIA_SelectionItem_ElementRemovedFromSelectionEventId
};
static SRWLOCK event_lock = SRWLOCK_INIT;
static event_record journal[192];
static size_t journal_count;
static int journal_overflow;
static DWORD provider_pid;
static HWND provider_window;
static identity combo_sender;
static int focus_observable;
static unsigned focus_failures, selection_failures, stale_failures, connection_failures;

static void runtime_id(identity* target, SAFEARRAY* array)
{
	LONG low, high, *values;
	if (!array || SafeArrayGetDim(array) != 1 || FAILED(SafeArrayGetLBound(array, 1, &low)) ||
		FAILED(SafeArrayGetUBound(array, 1, &high)) || high < low ||
		(unsigned long long)((long long)high - low) >= COUNT(target->runtime) ||
		FAILED(SafeArrayAccessData(array, (void**)&values))) return;
	target->length = (size_t)(high - low + 1);
	memcpy(target->runtime, values, target->length * sizeof(*values));
	SafeArrayUnaccessData(array);
}

static void identity_name(identity* target, BSTR name)
{
	if (name && SysStringLen(name) < COUNT(target->name)) wcscpy(target->name, name);
}

static identity current_identity(IUIAutomationElement* element)
{
	identity value = {0};
	BSTR name = NULL;
	SAFEARRAY* runtime = NULL;
	HR(IUIAutomationElement_get_CurrentName(element, &name));
	identity_name(&value, name);
	SysFreeString(name);
	HR(IUIAutomationElement_get_CurrentControlType(element, &value.role));
	HR(IUIAutomationElement_GetRuntimeId(element, &runtime));
	runtime_id(&value, runtime);
	SafeArrayDestroy(runtime);
	CHECK(value.name[0] && value.length);
	return value;
}

static int same_runtime(const identity* a, const identity* b)
{
	return a->length && a->length == b->length && !memcmp(a->runtime, b->runtime, a->length * sizeof(*a->runtime));
}

static int same_sender(const identity* a, const identity* b)
{
	return a->role == b->role && !wcscmp(a->name, b->name) && same_runtime(a, b);
}

static HRESULT record_event(IUIAutomationElement* sender, EVENTID id)
{
	event_record record = {.id = id};
	int pid = 0;
	BSTR name = NULL;
	VARIANT runtime;
	if (!sender) return S_OK;
	(void)IUIAutomationElement_get_CachedProcessId(sender, &pid);
	/* Focus is desktop-wide. A missing cache on a scoped selection event is still evidence. */
	if ((DWORD)pid != provider_pid && (pid || id == UIA_AutomationFocusChangedEventId)) return S_OK;
	(void)IUIAutomationElement_get_CachedName(sender, &name);
	identity_name(&record.sender, name);
	SysFreeString(name);
	(void)IUIAutomationElement_get_CachedControlType(sender, &record.sender.role);
	if (id == UIA_AutomationFocusChangedEventId) {
		UIA_HWND hwnd = NULL;
		if (SUCCEEDED(IUIAutomationElement_get_CachedNativeWindowHandle(sender, &hwnd)))
			record.native_window = (HWND)hwnd == provider_window && record.sender.role == UIA_PaneControlTypeId && !record.sender.name[0];
	}
	VariantInit(&runtime);
	if (SUCCEEDED(IUIAutomationElement_GetCachedPropertyValue(sender, UIA_RuntimeIdPropertyId, &runtime)) &&
		runtime.vt == (VT_ARRAY | VT_I4)) runtime_id(&record.sender, runtime.parray);
	VariantClear(&runtime);
	AcquireSRWLockExclusive(&event_lock);
	if (journal_count < COUNT(journal)) journal[journal_count++] = record;
	else journal_overflow = 1;
	ReleaseSRWLockExclusive(&event_lock);
	return S_OK;
}

typedef struct focus_sink { IUIAutomationFocusChangedEventHandler iface; LONG refs; } focus_sink;
typedef struct selection_sink { IUIAutomationEventHandler iface; LONG refs; } selection_sink;
typedef struct property_sink { IUIAutomationPropertyChangedEventHandler iface; LONG refs; } property_sink;

/* The sinks live until process exit, including any queued callbacks during removal. */
#define SINK(name, iface_type) \
	static ULONG STDMETHODCALLTYPE name##_addref(iface_type* p) \
	{ return (ULONG)InterlockedIncrement(&((name##_sink*)p)->refs); } \
	static ULONG STDMETHODCALLTYPE name##_release(iface_type* p) \
	{ return (ULONG)InterlockedDecrement(&((name##_sink*)p)->refs); } \
	static HRESULT STDMETHODCALLTYPE name##_query(iface_type* p, REFIID iid, void** out) \
	{ \
		if (!out) return E_POINTER; \
		*out = NULL; \
		if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_##iface_type)) return E_NOINTERFACE; \
		*out = p; \
		name##_addref(p); \
		return S_OK; \
	}
SINK(focus, IUIAutomationFocusChangedEventHandler)
SINK(selection, IUIAutomationEventHandler)
SINK(property, IUIAutomationPropertyChangedEventHandler)
#undef SINK

static HRESULT STDMETHODCALLTYPE focus_changed(IUIAutomationFocusChangedEventHandler* p, IUIAutomationElement* sender)
{
	(void)p;
	return record_event(sender, UIA_AutomationFocusChangedEventId);
}

static HRESULT STDMETHODCALLTYPE selection_changed(IUIAutomationEventHandler* p, IUIAutomationElement* sender, EVENTID id)
{
	(void)p;
	return record_event(sender, id);
}

static HRESULT STDMETHODCALLTYPE property_changed(IUIAutomationPropertyChangedEventHandler* p,
	IUIAutomationElement* sender, PROPERTYID id, VARIANT value)
{
	(void)p;
	if (id == UIA_NamePropertyId && value.vt == VT_BSTR && value.bstrVal && !wcscmp(value.bstrVal, L"Audit renamed button"))
		return record_event(sender, CONTROL_PROPERTY);
	return S_OK;
}

static IUIAutomationFocusChangedEventHandlerVtbl focus_vtbl = {focus_query, focus_addref, focus_release, focus_changed};
static IUIAutomationEventHandlerVtbl selection_vtbl = {selection_query, selection_addref, selection_release, selection_changed};
static IUIAutomationPropertyChangedEventHandlerVtbl property_vtbl = {property_query, property_addref, property_release, property_changed};
static focus_sink focus_handler = {{&focus_vtbl}, 1};
static selection_sink selection_handler = {{&selection_vtbl}, 1};
static property_sink property_handler = {{&property_vtbl}, 1};

static void print_identity(const identity* value)
{
	printf("\"%ls\" role=%d runtime=", value->name, value->role);
	for (size_t i = 0; i < value->length; ++i) printf("%s%ld", i ? "." : "", value->runtime[i]);
	if (!value->length) printf("<missing>");
}

static size_t event_cursor(void)
{
	size_t count;
	AcquireSRWLockShared(&event_lock);
	count = journal_count;
	CHECK(!journal_overflow);
	ReleaseSRWLockShared(&event_lock);
	return count;
}

static const char* event_name(EVENTID id)
{
	switch (id) {
	case UIA_AutomationFocusChangedEventId: return "FocusChanged";
	case UIA_Selection_InvalidatedEventId: return "SelectionInvalidated";
	case UIA_SelectionItem_ElementSelectedEventId: return "ElementSelected";
	case UIA_SelectionItem_ElementAddedToSelectionEventId: return "ElementAdded";
	case UIA_SelectionItem_ElementRemovedFromSelectionEventId: return "ElementRemoved";
	case CONTROL_PROPERTY: return "NameChanged";
	default: return "Unknown";
	}
}

static size_t check_item_events(const char* step, size_t first, const identity* focus,
	const identity* selected, EVENTID item_event, const identity* list, int stale, int check_focus)
{
	const ULONGLONG start = GetTickCount64();
	ULONGLONG quiet_since = start;
	size_t count = first;
	unsigned focus_count = 0, selected_count = 0, invalidated_count = 0, bad_focus = 0, bad_selection = 0;
	unsigned combo_invalidated = 0;
	int observe_focus = focus_observable && check_focus;
	int positive = (observe_focus && focus) || list || selected;
	/* Give required senders time to arrive, then leave a bounded duplicate/negative window. */
	for (;;) {
		size_t next = event_cursor();
		ULONGLONG now = GetTickCount64();
		if (next != count) { count = next; quiet_since = now; }
		for (size_t i = first; i < count; ++i) {
			const event_record* e = &journal[i];
			if (e->id == UIA_AutomationFocusChangedEventId && focus && same_sender(&e->sender, focus)) focus_count = 1;
			if (e->id == UIA_Selection_InvalidatedEventId && list && same_sender(&e->sender, list)) invalidated_count = 1;
			if (e->id == item_event && selected && same_sender(&e->sender, selected)) selected_count = 1;
		}
		if (now - start >= 2200 || (now - quiet_since >= (positive ? 180u : 350u) &&
			(!observe_focus || !focus || focus_count) && (!list || invalidated_count) &&
			(!selected || selected_count))) break;
		Sleep(10);
	}
	focus_count = selected_count = invalidated_count = 0;
	printf("%s: %zu event(s)\n", step, count - first);
	for (size_t i = first; i < count; ++i) {
		const event_record* e = &journal[i];
		printf("  %s ", event_name(e->id)); print_identity(&e->sender);
		if (e->native_window) printf(" (Win32 wrapper, excluded from XUI focus counts)");
		putchar('\n');
		if (e->native_window || e->id == CONTROL_PROPERTY) continue;
		if (e->id == UIA_AutomationFocusChangedEventId) {
			if (focus && same_sender(&e->sender, focus)) ++focus_count;
			else ++bad_focus;
		} else if (e->id == item_event && selected && same_sender(&e->sender, selected)) {
			++selected_count;
		} else if (e->id == UIA_Selection_InvalidatedEventId && list && same_sender(&e->sender, list)) {
			++invalidated_count;
		} else if (e->id == UIA_Selection_InvalidatedEventId && list && same_sender(&e->sender, &combo_sender)) {
			++combo_invalidated;
		} else ++bad_selection;
	}
	if (observe_focus && (bad_focus || focus_count != (unsigned)(focus != NULL))) {
		printf("  FAIL focus: expected %s, matching=%u unexpected=%u\n", focus ? "one target sender" : "silence", focus_count, bad_focus);
		if (focus) { printf("  target "); print_identity(focus); putchar('\n'); }
		if (stale) ++stale_failures; else ++focus_failures;
	}
	if (combo_invalidated) printf("  NOTE %u additional combo invalidation(s), not counted as grid events\n", combo_invalidated);
	if (bad_selection || selected_count != (unsigned)(selected != NULL) || invalidated_count != (unsigned)(list != NULL)) {
		printf("  FAIL selection: %s matching=%u required=%d; list invalidations=%u required=%d; unexpected=%u\n",
			event_name(item_event), selected_count, selected != NULL, invalidated_count, list != NULL, bad_selection);
		if (selected) { printf("  target "); print_identity(selected); putchar('\n'); }
		if (stale) ++stale_failures; else ++selection_failures;
	}
	return count;
}

static size_t check_events(const char* step, size_t first, const identity* focus,
	const identity* selected, const identity* list, int stale)
{
	return check_item_events(step, first, focus, selected, UIA_SelectionItem_ElementSelectedEventId, list, stale, 1);
}

static int selection_hresult(const char* step, HRESULT actual, HRESULT expected)
{
	if (actual == expected) return 1;
	printf("  FAIL %s: HRESULT=%08lx expected=%08lx\n", step, (unsigned long)actual, (unsigned long)expected);
	++selection_failures;
	return 0;
}

static int connection_check(const char* step, size_t* cursor, EVENTID id, const identity* target)
{
	const ULONGLONG start = GetTickCount64();
	for (;;) {
		size_t count = event_cursor();
		for (size_t i = *cursor; i < count; ++i) {
			if (journal[i].id != id || !same_runtime(&journal[i].sender, target)) continue;
			printf("positive control %s: %s ", step, event_name(id)); print_identity(&journal[i].sender); putchar('\n');
			Sleep(180);
			*cursor = event_cursor();
			return 1;
		}
		if (GetTickCount64() - start >= 2200) {
			printf("positive control %s: NO %s\n", step, event_name(id));
			*cursor = count;
			return 0;
		}
		Sleep(10);
	}
}

static IUIAutomationElement* named(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR};
	value.bstrVal = SysAllocString(name);
	CHECK(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	return element;
}

static void* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	CHECK(element);
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	CHECK(result);
	return result;
}

static void focus_is(IUIAutomationElement* old, IUIAutomationElement* target)
{
	BOOL focused = FALSE;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(target, &focused));
	CHECK(focused);
	if (!old) return;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(old, &focused));
	CHECK(!focused);
}

static void selection_is(IUIAutomationSelectionPattern* selection, const identity* expected)
{
	IUIAutomationElementArray* array = NULL;
	int count = 0;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	CHECK(array);
	HR(IUIAutomationElementArray_get_Length(array, &count));
	CHECK(count == (expected != NULL));
	if (expected) {
		IUIAutomationElement* item = NULL;
		HR(IUIAutomationElementArray_GetElement(array, 0, &item));
		CHECK(item);
		identity actual = current_identity(item);
		CHECK(same_sender(&actual, expected));
		IUIAutomationElement_Release(item);
	}
	IUIAutomationElementArray_Release(array);
}

typedef struct stale_item {
	IUIAutomationElement* element;
	IUIAutomationSelectionItemPattern* select;
	IUIAutomationInvokePattern* invoke;
	IUIAutomationScrollItemPattern* scroll;
} stale_item;

static stale_item hold_item(IUIAutomationElement* element)
{
	return (stale_item){element, pattern(element, UIA_SelectionItemPatternId),
		pattern(element, UIA_InvokePatternId), pattern(element, UIA_ScrollItemPatternId)};
}

static void release_item(stale_item* item)
{
	IUIAutomationSelectionItemPattern_Release(item->select);
	IUIAutomationInvokePattern_Release(item->invoke);
	IUIAutomationScrollItemPattern_Release(item->scroll);
}

static void update(HWND window, int layout)
{
	/* xuiUpdate, not input dispatch or layout, publishes queued native events. */
	CHECK(SendMessageW(window, AUDIT_UPDATE, layout, 0) == XUI_OK);
}

static void try_stale(HWND window, const char* label, const stale_item* item)
{
	const char* names[] = {"SetFocus", "Select", "ScrollIntoView", "Invoke", "AddToSelection", "RemoveFromSelection"};
	for (size_t i = 0; i < COUNT(names); ++i) {
		HRESULT result = i == 0 ? IUIAutomationElement_SetFocus(item->element) :
			i == 1 ? IUIAutomationSelectionItemPattern_Select(item->select) :
			i == 2 ? IUIAutomationScrollItemPattern_ScrollIntoView(item->scroll) :
			i == 3 ? IUIAutomationInvokePattern_Invoke(item->invoke) :
			i == 4 ? IUIAutomationSelectionItemPattern_AddToSelection(item->select) :
			IUIAutomationSelectionItemPattern_RemoveFromSelection(item->select);
		int rejected = FAILED(result);
		printf("%s stale %s: 0x%08lx%s\n", label, names[i], (unsigned long)result, rejected ? "" : " FAIL");
		if (!rejected) ++stale_failures;
		update(window, 0);
	}
}

static int client_run(HWND window)
{
	IUIAutomation* client = NULL;
	IUIAutomationCacheRequest* cache = NULL;
	IUIAutomationElement *host = NULL, *combo, *grid, *first, *second, *last, *reopened, *control_button, *radio_group, *radio;
	IUIAutomationExpandCollapsePattern* expand;
	IUIAutomationSelectionPattern* selection;
	IUIAutomationSelectionItemPattern *select_second, *select_radio;
	identity combo_id, grid_id, first_id, second_id, last_id, reopened_id, control_id, radio_id;
	PROPERTYID control_property = UIA_NamePropertyId;
	VARIANT combo_selection;
	BOOL offscreen, radio_selected, multiple, required;
	size_t at;
	provider_window = window;
	CHECK(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
	printf("icon-events: provider pid=%lu client pid=%lu\n", provider_pid, GetCurrentProcessId());
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host);
	combo = named(client, host, L"Audit IconPicker");
	control_button = named(client, host, L"Audit control button");
	radio_group = named(client, host, L"Audit radio group");
	CHECK(combo && control_button && radio_group);
	radio = named(client, radio_group, L"Audit next radio");
	CHECK(radio);
	radio_id = current_identity(radio);
	select_radio = pattern(radio, UIA_SelectionItemPatternId);
	control_id = current_identity(control_button);
	expand = pattern(combo, UIA_ExpandCollapsePatternId);
	combo_id = current_identity(combo);
	combo_sender = combo_id;
	VariantInit(&combo_selection);
	HR(IUIAutomationElement_GetCurrentPropertyValue(combo, UIA_IsSelectionPatternAvailablePropertyId, &combo_selection));
	CHECK(combo_selection.vt == VT_BOOL);
	printf("combo advertises Selection pattern: %d\n", combo_selection.boolVal == VARIANT_TRUE);
	VariantClear(&combo_selection);
	HR(IUIAutomation_CreateCacheRequest(client, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ControlTypePropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_RuntimeIdPropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NativeWindowHandlePropertyId));
	HR(IUIAutomation_AddFocusChangedEventHandler(client, cache, &focus_handler.iface));
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, control_button, TreeScope_Element,
		cache, &property_handler.iface, &control_property, 1));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Selection_InvalidatedEventId,
		combo, TreeScope_Element, cache, &selection_handler.iface));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_SelectionItem_ElementSelectedEventId,
		radio_group, TreeScope_Subtree, cache, &selection_handler.iface));
	Sleep(250);
	at = event_cursor();
	if (!SendMessageW(window, AUDIT_CONNECTION, 1, 0)) ++connection_failures;
	CHECK(SendMessageW(window, AUDIT_CONTROL, 2, 0) == XUI_OK);
	if (!connection_check("sibling property", &at, CONTROL_PROPERTY, &control_id)) ++connection_failures;
	HR(IUIAutomationSelectionItemPattern_Select(select_radio));
	update(window, 0);
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(select_radio, &radio_selected)); CHECK(radio_selected);
	if (!connection_check("radio selection", &at, UIA_SelectionItem_ElementSelectedEventId, &radio_id)) ++connection_failures;
	CHECK(SendMessageW(window, AUDIT_CONTROL, 1, 0) == XUI_OK);
	focus_is(combo, control_button);
	(void)connection_check("sibling focus", &at, UIA_AutomationFocusChangedEventId, &control_id);
	CHECK(SendMessageW(window, AUDIT_CONTROL, 0, 0) == XUI_OK);
	focus_is(control_button, combo);
	focus_observable = connection_check("combo focus", &at, UIA_AutomationFocusChangedEventId, &combo_id);
	if (!focus_observable) puts("Global focus notifications inconclusive; current UIA focus checks remain required");

	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	update(window, 1);
	grid = named(client, host, L"Icons");
	selection = pattern(grid, UIA_SelectionPatternId);
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &multiple));
	HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection, &required));
	CHECK(!multiple && !required);
	grid_id = current_identity(grid);
	first = named(client, grid, L"Audit icon 01");
	second = named(client, grid, L"Audit icon 02");
	last = named(client, grid, L"Audit icon 12");
	CHECK(first && second && last);
	first_id = current_identity(first); second_id = current_identity(second); last_id = current_identity(last);
	CHECK(grid_id.role == UIA_ListControlTypeId && first_id.role == UIA_ListItemControlTypeId);
	select_second = pattern(second, UIA_SelectionItemPatternId);
	stale_item removed = hold_item(last), prior_session = hold_item(first);
	focus_is(grid, first);
	selection_is(selection, NULL);
	at = check_events("open", at, &first_id, NULL, NULL, 0);
	for (size_t i = 0; i < COUNT(selection_events); ++i)
		HR(IUIAutomation_AddAutomationEventHandler(client, selection_events[i], grid, TreeScope_Subtree, cache, &selection_handler.iface));
	if (!SendMessageW(window, AUDIT_CONNECTION, 2, 0)) ++connection_failures;
	CHECK(SendMessageW(window, AUDIT_KNOWN_SELECTION, 0, 0) == XUI_OK);
	if (!connection_check("explicit list invalidation", &at, UIA_Selection_InvalidatedEventId, &grid_id)) ++connection_failures;

	CHECK(SendMessageW(window, AUDIT_KEY, XUI_KEY_RIGHT, 0) == XUI_OK);
	focus_is(first, second);
	at = check_events("keyboard Right", at, &second_id, NULL, NULL, 0);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(last, &offscreen)); CHECK(offscreen);
	HR(IUIAutomationElement_SetFocus(last));
	update(window, 0);
	focus_is(second, last);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(last, &offscreen)); CHECK(!offscreen);
	at = check_events("native SetFocus offscreen item", at, &last_id, NULL, NULL, 0);
	HR(IUIAutomationElement_SetFocus(last));
	update(window, 0);
	at = check_events("repeat native SetFocus", at, NULL, NULL, NULL, 0);

	HR(IUIAutomationSelectionItemPattern_Select(select_second));
	update(window, 0);
	focus_is(last, second);
	selection_is(selection, &second_id);
	CHECK(SendMessageW(window, AUDIT_STATE, 2, 3));
	at = check_events("Select second", at, &second_id, &second_id, &grid_id, 0);
	HR(IUIAutomationSelectionItemPattern_Select(select_second));
	update(window, 0);
	CHECK(SendMessageW(window, AUDIT_STATE, 2, 3));
	at = check_events("repeat Select second", at, NULL, NULL, NULL, 0);
	CHECK(SendMessageW(window, AUDIT_SELECTION_BATCH, 0, 0) == XUI_OK);
	selection_is(selection, &second_id);
	at = check_events("batched clear and restore", at, NULL, NULL, &grid_id, 0);
	CHECK(SendMessageW(window, AUDIT_DIRECT_SELECT, 1, 0) == XUI_OK);
	focus_is(second, first);
	selection_is(selection, &first_id);
	CHECK(SendMessageW(window, AUDIT_STATE, 1, 3));
	at = check_events("programmatic selection", at, &first_id, &first_id, &grid_id, 0);
	HR(IUIAutomationSelectionItemPattern_Select(removed.select));
	update(window, 0);
	focus_is(first, last);
	selection_is(selection, &last_id);
	CHECK(SendMessageW(window, AUDIT_STATE, ITEM_COUNT, 5));
	at = check_events("replace selection with last", at, &last_id, &last_id, &grid_id, 0);

	CHECK(SendMessageW(window, AUDIT_REMOVE, 0, 0) == XUI_OK);
	CHECK(SendMessageW(window, AUDIT_STATE, 0, 5));
	focus_is(grid, first);
	selection_is(selection, NULL);
	at = check_events("remove selected and focused item", at, &first_id, NULL, &grid_id, 0);
	try_stale(window, "removed item", &removed);
	CHECK(SendMessageW(window, AUDIT_STATE, 0, 5));
	focus_is(grid, first);
	selection_is(selection, NULL);
	at = check_events("removed item operations", at, NULL, NULL, NULL, 1);

	HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
	update(window, 0);
	focus_is(NULL, combo);
	at = check_events("close", at, &combo_id, NULL, NULL, 0);
	try_stale(window, "closed session", &prior_session);
	CHECK(SendMessageW(window, AUDIT_STATE, 0, 4));
	at = check_events("closed session operations", at, NULL, NULL, NULL, 1);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	update(window, 1);
	reopened = named(client, grid, L"Audit icon 01");
	CHECK(reopened);
	reopened_id = current_identity(reopened);
	CHECK(!same_runtime(&reopened_id, &first_id));
	BOOL same_element = FALSE;
	HRESULT comparison = IUIAutomation_CompareElements(client, first, reopened, &same_element);
	printf("superseded session CompareElements: 0x%08lx equal=%d\n", (unsigned long)comparison, same_element);
	if (SUCCEEDED(comparison) && same_element) ++stale_failures;
	focus_is(grid, reopened);
	at = check_events("reopen", at, &reopened_id, NULL, NULL, 0);
	try_stale(window, "superseded session", &prior_session);
	CHECK(SendMessageW(window, AUDIT_STATE, 0, 5));
	focus_is(grid, reopened);
	selection_is(selection, NULL);
	at = check_events("superseded session operations", at, NULL, NULL, NULL, 1);
	if (!SendMessageW(window, AUDIT_CONNECTION, 3, 0)) ++connection_failures;
	CHECK(SendMessageW(window, AUDIT_KNOWN_SELECTION, 0, 0) == XUI_OK);
	if (!connection_check("list invalidation after reopen", &at, UIA_Selection_InvalidatedEventId, &grid_id)) ++connection_failures;
	IUIAutomationElement* moved = named(client, grid, L"Audit icon 03");
	CHECK(moved);
	identity moved_id = current_identity(moved);
	CHECK(SendMessageW(window, AUDIT_SELECTION_BATCH, 2, 0) == XUI_OK);
	CHECK(SendMessageW(window, AUDIT_STATE, 3, 5));
	selection_is(selection, &moved_id);
	at = check_events("selected item moves before delivery", at, &moved_id, &moved_id, &grid_id, 0);
	IUIAutomationElement* other = named(client, grid, L"Audit icon 02");
	CHECK(other);
	identity other_id = current_identity(other);
	IUIAutomationSelectionItemPattern* moved_select = pattern(moved, UIA_SelectionItemPatternId);
	IUIAutomationSelectionItemPattern* other_select = pattern(other, UIA_SelectionItemPatternId);
	selection_hresult("Add already selected",
		IUIAutomationSelectionItemPattern_AddToSelection(moved_select), S_OK);
	selection_hresult("Add a second item",
		IUIAutomationSelectionItemPattern_AddToSelection(other_select), (HRESULT)UIA_E_INVALIDOPERATION);
	selection_hresult("Remove an unselected item",
		IUIAutomationSelectionItemPattern_RemoveFromSelection(other_select), S_OK);
	update(window, 0);
	CHECK(SendMessageW(window, AUDIT_STATE, 3, 5));
	/* These commands refresh grid geometry after the row move. The membership
	 * contract here is about selection notifications, not global focus timing. */
	at = check_item_events("Add conflict and membership no-ops", at, NULL, NULL,
		UIA_SelectionItem_ElementSelectedEventId, NULL, 0, 0);
	int current_changes = 2;
	HRESULT remove_result = IUIAutomationSelectionItemPattern_RemoveFromSelection(moved_select);
	update(window, 0);
	if (selection_hresult("Remove selected item", remove_result, S_OK)) {
		++current_changes;
		selection_is(selection, NULL);
		CHECK(SendMessageW(window, AUDIT_STATE, 0, current_changes * 2 + 1));
		focus_is(NULL, moved);
		at = check_item_events("Remove selected item", at, NULL, &moved_id,
			UIA_SelectionItem_ElementRemovedFromSelectionEventId, &grid_id, 0, 0);
		selection_hresult("Repeat Remove", IUIAutomationSelectionItemPattern_RemoveFromSelection(moved_select), S_OK);
		update(window, 0);
		at = check_item_events("repeat Remove", at, NULL, NULL, UIA_SelectionItem_ElementSelectedEventId, NULL, 0, 0);
	}
	/* Establish an empty set on the old DLL as well, so Add has its own negative proof. */
	if (FAILED(remove_result)) {
		CHECK(SendMessageW(window, AUDIT_DIRECT_SELECT, 0, 0) == XUI_OK);
		selection_is(selection, NULL);
		at = event_cursor();
	}
	HRESULT add_result = IUIAutomationSelectionItemPattern_AddToSelection(other_select);
	update(window, 0);
	if (selection_hresult("Add to an empty list", add_result, S_OK)) {
		++current_changes;
		selection_is(selection, &other_id);
		CHECK(SendMessageW(window, AUDIT_STATE, 2, current_changes * 2 + 1));
		at = check_events("Add to an empty list", at, &other_id, &other_id, &grid_id, 0);
	}
	IUIAutomationSelectionItemPattern_Release(other_select);
	IUIAutomationSelectionItemPattern_Release(moved_select);
	IUIAutomationElement_Release(other);
	IUIAutomationElement_Release(moved);
	CHECK(SendMessageW(window, AUDIT_SELECTION_BATCH, 1, 0) == XUI_OK);
	CHECK(SendMessageW(window, AUDIT_STATE, 4, current_changes * 2));
	Sleep(350);
	for (size_t i = at, end = event_cursor(); i < end; ++i) {
		if (journal[i].id == UIA_SelectionItem_ElementSelectedEventId ||
		    journal[i].id == UIA_SelectionItem_ElementRemovedFromSelectionEventId) {
			puts("  FAIL selection: item notification from a retired popup");
			++selection_failures;
		}
	}

	HR(IUIAutomation_RemoveAllEventHandlers(client));
	release_item(&removed); release_item(&prior_session);
	IUIAutomationElement_Release(reopened);
	IUIAutomationSelectionItemPattern_Release(select_second);
	IUIAutomationElement_Release(last); IUIAutomationElement_Release(second); IUIAutomationElement_Release(first);
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationElement_Release(grid);
	IUIAutomationExpandCollapsePattern_Release(expand);
	IUIAutomationElement_Release(control_button);
	IUIAutomationSelectionItemPattern_Release(select_radio);
	IUIAutomationElement_Release(radio); IUIAutomationElement_Release(radio_group);
	IUIAutomationElement_Release(combo); IUIAutomationElement_Release(host);
	IUIAutomationCacheRequest_Release(cache);
	IUIAutomation_Release(client);
	CoUninitialize();
	printf("icon-events results: focus-callbacks=%s focus=%u selection=%u stale=%u connection=%u failures\n",
		focus_observable ? "checked" : "inconclusive", focus_failures, selection_failures, stale_failures, connection_failures);
	return connection_failures ? 3 : focus_failures || selection_failures || stale_failures;
}

static HANDLE start_client(HWND window, wchar_t* desktop)
{
	wchar_t executable[MAX_PATH], command[MAX_PATH + 80];
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop};
	PROCESS_INFORMATION child;
	DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
	CHECK(length && length < COUNT(executable));
	CHECK(swprintf(command, COUNT(command), L"\"%ls\" --client %llu", executable, (unsigned long long)(UINT_PTR)window) > 0);
	CHECK(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	return child.hProcess;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc == 3 && !strcmp(argv[1], "--client")) return client_run((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
	int input_desktop = argc == 2 && !strcmp(argv[1], "--input-desktop");
	CHECK(argc == 1 || input_desktop);
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.IconPicker.Events"};
	wchar_t desktop_name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	HDESK desktop;
	if (input_desktop) {
		desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS | DESKTOP_CREATEWINDOW);
		CHECK(desktop && GetUserObjectInformationW(desktop, UOI_NAME, desktop_name, sizeof(desktop_name), NULL));
	} else {
		CHECK(swprintf(desktop_name, COUNT(desktop_name), L"XUI-IconPicker-Events-%lu", GetCurrentProcessId()) > 0);
		desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	}
	CHECK(desktop && SetThreadDesktop(desktop));
	HWND previous_foreground = input_desktop ? GetForegroundWindow() : NULL;
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"IconPicker event provider", WS_OVERLAPPEDWINDOW,
		0, 0, 650, 450, NULL, NULL, wc.hInstance, NULL);
	RECT bounds;
	CHECK(window && GetClientRect(window, &bounds));
	xui_test_proxy_state_t proxy;
	xui_widget root;
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	CHECK(xuiSetViewportSize(context, bounds.right, bounds.bottom) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	CHECK(xuiIconCategoryCreate(context, "event-icons", NULL, &category) == XUI_OK);
	for (size_t i = 0; i < ITEM_COUNT; ++i) {
		char name[32], display[32];
		xui_icon icon = NULL;
		snprintf(name, sizeof(name), "audit-icon-%02u", (unsigned)i + 1);
		snprintf(display, sizeof(display), "Audit icon %02u", (unsigned)i + 1);
		xui_icon_desc_t desc = {.iSize = sizeof(desc), .sDisplayName = display};
		CHECK(xuiIconAddSvgPath(category, name, "M0 0 L12 0 L12 12 Z",
			(xui_rect_t){0, 0, 12, 12}, NULL, &desc, &icon) == XUI_OK);
		ids[i] = xuiIconGetId(icon);
	}
	xui_icon_picker_desc_t desc = {.iSize = sizeof(desc), .pCategory = category, .sPlaceholder = "Audit IconPicker",
		.iVisibleRows = 2, .iVisibleColumns = 3};
	CHECK(xuiIconPickerCreate(context, &picker, &desc) == XUI_OK && xuiWidgetAddChild(root, picker) == XUI_OK);
	CHECK(xuiWidgetSetRect(picker, (xui_rect_t){20, 20, 190, 32}) == XUI_OK);
	xui_button_desc_t button = {.iSize = sizeof(button), .sText = "Audit control button"};
	CHECK(xuiButtonCreate(context, &control, &button) == XUI_OK && xuiWidgetAddChild(root, control) == XUI_OK);
	CHECK(xuiWidgetSetRect(control, (xui_rect_t){350, 20, 190, 32}) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(control, "Audit control button") == XUI_OK);
	xui_widget radio_group, radio;
	CHECK(xuiRadioGroupCreate(context, &radio_group, NULL) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(radio_group, "Audit radio group") == XUI_OK);
	CHECK(xuiWidgetAddChild(root, radio_group) == XUI_OK);
	CHECK(xuiWidgetSetRect(radio_group, (xui_rect_t){350, 65, 190, 120}) == XUI_OK);
	xui_radio_desc_t option = {.iSize = sizeof(option), .sText = "Audit initial radio", .bChecked = 1};
	CHECK(xuiRadioGroupAddOption(radio_group, &radio, &option) == XUI_OK);
	option.sText = "Audit next radio"; option.bChecked = 0;
	CHECK(xuiRadioGroupAddOption(radio_group, &radio, &option) == XUI_OK);
	CHECK(xuiIconPickerSetChange(picker, changed, NULL) == XUI_OK && xuiLayout(context) == XUI_OK);
	CHECK(xuiSetFocusWidget(context, picker) == XUI_OK);
	CHECK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, bounds.right, bounds.bottom}) == XUI_OK);
	FARPROC address = GetProcAddress(GetModuleHandleW(L"UIAutomationCore.dll"), "UiaClientsAreListening");
	CHECK(address && sizeof(address) == sizeof(uia_listening));
	memcpy(&uia_listening, &address, sizeof(address));
	CHECK(xuiSetAccessibilityEventCallback(context, semantic_event, NULL) == XUI_OK);
	ShowWindow(window, SW_SHOW);
	if (input_desktop) SetForegroundWindow(window);
	SetActiveWindow(window);
	SetFocus(window);
	CHECK(xuiUpdate(context, 0) == XUI_OK);
	HANDLE child = start_client(window, desktop_name);
	ULONGLONG started = GetTickCount64();
	DWORD wait, code;
	MSG message;
	while ((wait = MsgWaitForMultipleObjects(1, &child, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
		CHECK(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
		if (GetTickCount64() - started >= 60000) {
			(void)TerminateProcess(child, 2);
			CHECK(0 && "cross-process UIA client timed out");
		}
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeProcess(child, &code));
	CloseHandle(child);
	xuiDestroy(context);
	if (previous_foreground && GetForegroundWindow() == window) SetForegroundWindow(previous_foreground);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	return (int)code;
}
