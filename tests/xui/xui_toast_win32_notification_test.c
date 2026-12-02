/* Follow the real XGE HWND input pump and UI Automation provider. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Toast Win32 line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "Toast Win32 line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
enum { WIDTH = 640, HEIGHT = 380, DELIVERY_MS = 700, PROBE_TIMEOUT_MS = 45000 };
enum phase { POSITIVE = 1, SHOW, QUEUE, COUNTDOWN, REFLOW, KEYBOARD, PROMOTE, ACTION, STACK, CLEAR,
	SHOW_ACTIONS, HIDE_CLOSE, SHOW_CLOSE, DISABLE_ACTIONS, ENABLE_ACTIONS, FLUSH_ACTIVATION, FLUSH_DISMISSAL,
	REVOKE_INVOKE, CHECK_DIRECT_INVOKES, SHOW_INPUT_ACTION, CANCEL_INPUT_PRESS, INVOKE_INPUT_POINTER, INVOKE_INPUT_KEY,
	SHOW_INPUT_KEY, LOWER_LIMIT, RESTORE_LIMIT, TIP_SHOW, TIP_REPEAT, TIP_UPDATE,
	TIP_CLICK, TIP_SHOW_HIDDEN, TIP_REVEAL, TIP_REFLOW, TIP_REOPEN };

#define FIRST_TITLE "Toast audit first"
#define FIRST_BODY "First notification body"
#define NEXT_TITLE "Toast audit second"
#define NEXT_BODY "Second notification body \xe2\x9c\x93"
#define TIP_FIRST "MsgTip notice first"
#define TIP_UPDATED "MsgTip notice updated"
#define TIP_DELAYED "MsgTip notice delayed"
#define WIDE_(s) L##s
#define WIDE(s) WIDE_(s)
static const wchar_t control_name[] = L"Toast event control changed";

typedef struct events {
	IUIAutomationNotificationEventHandler notification;
	IUIAutomationEventHandler live;
	IUIAutomationPropertyChangedEventHandler property;
	LONG refs, notifications, live_changes, first, second, positive;
	LONG invoked, invoked_button, invoked_activate, invoked_close;
	LONG tip_first, tip_updated, tip_delayed, tip_wrong_policy;
	SRWLOCK sender_lock;
	SAFEARRAY* last_activate_id;
} events;

typedef struct probe_wire {
	HWND hwnd;
	HANDLE ready;
	LONG command;
	xui_rect_t visible;
	int require_announcements;
	int require_actions;
	int require_input_invoked;
	int require_msgtip;
	int toast_pointer_focus_preserved;
	int tip_pointer_focus_preserved;
	int revoked_calls;
} probe_wire;

typedef struct probe {
	probe_wire* wire;
	HANDLE worker, mapping;
	DWORD started;
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_toast toast;
	xui_msgtip tip;
	xui_widget root, before, after, retiring_button;
	int first_id, next_id, cancelled_id, clicks, clicked_id, closes, closed_id, reason;
	int button_clicks, escape_keys, retired_buttons;
	int invoke_revoked;
	float close_size;
} probe;

static LONG read_count(LONG* value) { return InterlockedCompareExchange(value, 0, 0); }

#define SINK(prefix, type, member) \
static ULONG STDMETHODCALLTYPE prefix##_add(type* self) \
{ return (ULONG)InterlockedIncrement(&CONTAINING_RECORD(self, events, member)->refs); } \
static ULONG STDMETHODCALLTYPE prefix##_release(type* self) \
{ return (ULONG)InterlockedDecrement(&CONTAINING_RECORD(self, events, member)->refs); } \
static HRESULT STDMETHODCALLTYPE prefix##_query(type* self, REFIID iid, void** out) \
{ \
	events* sink = CONTAINING_RECORD(self, events, member); \
	if (!out) return E_POINTER; \
	*out = NULL; \
	if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IUIAutomationNotificationEventHandler)) \
		*out = &sink->notification; \
	else if (IsEqualIID(iid, &IID_IUIAutomationEventHandler)) *out = &sink->live; \
	else if (IsEqualIID(iid, &IID_IUIAutomationPropertyChangedEventHandler)) *out = &sink->property; \
	else return E_NOINTERFACE; \
	prefix##_add(self); \
	return S_OK; \
}
SINK(notification, IUIAutomationNotificationEventHandler, notification)
SINK(live, IUIAutomationEventHandler, live)
SINK(property, IUIAutomationPropertyChangedEventHandler, property)
#undef SINK

static void record_text(events* sink, const wchar_t* name, const wchar_t* help)
{
	if (!name) return;
	if (wcsstr(name, WIDE(FIRST_TITLE)) && (wcsstr(name, WIDE(FIRST_BODY)) || (help && wcsstr(help, WIDE(FIRST_BODY)))))
		InterlockedIncrement(&sink->first);
	if (wcsstr(name, WIDE(NEXT_TITLE)) && (wcsstr(name, L"Second notification body \x2713") || (help && wcsstr(help, L"Second notification body \x2713"))))
		InterlockedIncrement(&sink->second);
}

static HRESULT STDMETHODCALLTYPE on_notification(IUIAutomationNotificationEventHandler* self,
	IUIAutomationElement* sender, enum NotificationKind kind, enum NotificationProcessing processing,
	BSTR text, BSTR activity)
{
	(void)sender; (void)kind; (void)activity;
	events* sink = CONTAINING_RECORD(self, events, notification);
	record_text(sink, text, NULL);
	LONG* tip_count = !text ? NULL : !wcscmp(text, WIDE(TIP_FIRST)) ? &sink->tip_first :
		!wcscmp(text, WIDE(TIP_UPDATED)) ? &sink->tip_updated :
		!wcscmp(text, WIDE(TIP_DELAYED)) ? &sink->tip_delayed : NULL;
	if (tip_count) {
		if (processing != NotificationProcessing_MostRecent) InterlockedIncrement(&sink->tip_wrong_policy);
		InterlockedIncrement(tip_count);
	}
	InterlockedIncrement(&sink->notifications);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_automation_event(IUIAutomationEventHandler* self, IUIAutomationElement* sender, EVENTID id)
{
	events* sink = CONTAINING_RECORD(self, events, live);
	if (id == UIA_LiveRegionChangedEventId) {
		BSTR name = NULL, help = NULL;
		(void)IUIAutomationElement_get_CurrentName(sender, &name);
		(void)IUIAutomationElement_get_CurrentHelpText(sender, &help);
		record_text(sink, name, help);
		SysFreeString(name);
		SysFreeString(help);
		InterlockedIncrement(&sink->live_changes);
	} else if (id == UIA_Invoke_InvokedEventId) {
		BSTR name = NULL;
		CONTROLTYPEID role = 0;
		(void)IUIAutomationElement_get_CachedControlType(sender, &role);
		if (SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name && role == UIA_ButtonControlTypeId) {
			if (!wcscmp(name, L"Tab destination")) InterlockedIncrement(&sink->invoked_button);
			if (!wcscmp(name, L"Activate")) {
				VARIANT runtime;
				VariantInit(&runtime);
				if (SUCCEEDED(IUIAutomationElement_GetCachedPropertyValue(sender, UIA_RuntimeIdPropertyId, &runtime)) &&
				    runtime.vt == (VT_ARRAY | VT_I4) && runtime.parray) {
					AcquireSRWLockExclusive(&sink->sender_lock);
					if (sink->last_activate_id) SafeArrayDestroy(sink->last_activate_id);
					sink->last_activate_id = runtime.parray;
					ReleaseSRWLockExclusive(&sink->sender_lock);
					runtime.vt = VT_EMPTY;
				}
				VariantClear(&runtime);
				InterlockedIncrement(&sink->invoked_activate);
			}
			if (!wcscmp(name, L"Close")) InterlockedIncrement(&sink->invoked_close);
		}
		SysFreeString(name);
		InterlockedIncrement(&sink->invoked);
	}
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_property(IUIAutomationPropertyChangedEventHandler* self,
	IUIAutomationElement* sender, PROPERTYID id, VARIANT value)
{
	(void)sender;
	events* sink = CONTAINING_RECORD(self, events, property);
	if (id == UIA_NamePropertyId && value.vt == VT_BSTR && value.bstrVal && !wcscmp(value.bstrVal, control_name))
		InterlockedIncrement(&sink->positive);
	return S_OK;
}

static IUIAutomationNotificationEventHandlerVtbl notification_vtbl = {notification_query, notification_add, notification_release, on_notification};
static IUIAutomationEventHandlerVtbl live_vtbl = {live_query, live_add, live_release, on_automation_event};
static IUIAutomationPropertyChangedEventHandlerVtbl property_vtbl = {property_query, property_add, property_release, on_property};
/* UIA may still hold a handler reference after removal. Keep this sink for the process lifetime. */
static events sink = {.notification = {&notification_vtbl}, .live = {&live_vtbl},
	.property = {&property_vtbl}, .refs = 1};

static void request(probe_wire* p, enum phase step)
{
	CHECK(InterlockedExchange(&p->command, step) == 0);
	CHECK(WaitForSingleObject(p->ready, 10000) == WAIT_OBJECT_0);
}

static IUIAutomationElement* named_optional(IUIAutomation* client, IUIAutomationElement* host, const wchar_t* name)
{
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	IUIAutomationCondition* cond = NULL;
	IUIAutomationElement* element = NULL;
	CHECK(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &cond));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, cond, &element));
	IUIAutomationCondition_Release(cond);
	return element;
}

static IUIAutomationElement* named(IUIAutomation* client, IUIAutomationElement* host, const wchar_t* name)
{
	IUIAutomationElement* element = named_optional(client, host, name);
	CHECK(element);
	return element;
}

static void inspect_toast(probe_wire* p, IUIAutomation* client, IUIAutomationElement* host, const char* phase)
{
	IUIAutomationCondition* cond = NULL;
	IUIAutomationElementArray* all = NULL;
	IUIAutomationTreeWalker* walker = NULL;
	POINT origin = {0};
	int count, matches = 0;
	CHECK(ClientToScreen(p->hwnd, &origin));
	RECT expected = {origin.x + p->visible.fX, origin.y + p->visible.fY,
		origin.x + p->visible.fX + p->visible.fW, origin.y + p->visible.fY + p->visible.fH};
	HR(IUIAutomation_get_RawViewCondition(client, &cond));
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	HR(IUIAutomationElement_FindAll(host, TreeScope_Descendants, cond, &all));
	HR(IUIAutomationElementArray_get_Length(all, &count));
	for (int i = 0; i < count; ++i) {
		IUIAutomationElement* item = NULL;
		RECT rect;
		HR(IUIAutomationElementArray_GetElement(all, i, &item));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(item, &rect));
		if (EqualRect(&rect, &expected)) {
			BSTR name = NULL, help = NULL;
			CONTROLTYPEID type;
			BOOL focusable, offscreen;
			VARIANT setting;
			IUnknown* invoke = NULL;
			IUIAutomationElement* child = NULL;
			HR(IUIAutomationElement_get_CurrentName(item, &name));
			HR(IUIAutomationElement_get_CurrentHelpText(item, &help));
			HR(IUIAutomationElement_get_CurrentControlType(item, &type));
			HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(item, &focusable));
			HR(IUIAutomationElement_get_CurrentIsOffscreen(item, &offscreen));
			HR(IUIAutomationElement_GetCurrentPropertyValue(item, UIA_LiveSettingPropertyId, &setting));
			HR(IUIAutomationElement_GetCurrentPattern(item, UIA_InvokePatternId, &invoke));
			HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, item, &child));
			printf("%s UIA: size=%ldx%ld type=%d name-units=%u help-units=%u focusable=%d offscreen=%d invoke=%d has-child=%d live=%ld\n",
				phase, rect.right - rect.left, rect.bottom - rect.top, type,
				SysStringLen(name), SysStringLen(help), focusable, offscreen, invoke != NULL, child != NULL,
				setting.vt == VT_I4 ? setting.lVal : -1L);
			if (child) IUIAutomationElement_Release(child);
			if (invoke) IUnknown_Release(invoke);
			VariantClear(&setting);
			SysFreeString(name);
			SysFreeString(help);
			++matches;
		}
		IUIAutomationElement_Release(item);
	}
	printf("%s UIA: matching raw nodes=%d\n", phase, matches);
	IUIAutomationElementArray_Release(all);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomationCondition_Release(cond);
}

static int delivery(const char* phase, int first, int second)
{
	static LONG prior[4];
	Sleep(DELIVERY_MS); /* Native UIA callbacks are asynchronous across apartments. */
	LONG now[] = {read_count(&sink.notifications), read_count(&sink.live_changes), read_count(&sink.first), read_count(&sink.second)};
	LONG n = now[0] - prior[0], l = now[1] - prior[1], a = now[2] - prior[2], b = now[3] - prior[3];
	memcpy(prior, now, sizeof(prior));
	printf("%s events: notification=%ld live=%ld first-payload=%ld second-payload=%ld (expected %d announcement%s)\n",
		phase, n, l, a, b, first + second, first + second == 1 ? "" : "s");
	return n + l == first + second && a == first && b == second;
}

static IUIAutomationInvokePattern* invoke_pattern(IUIAutomationElement* button)
{
	CONTROLTYPEID role;
	IUIAutomationInvokePattern* pattern = NULL;
	HR(IUIAutomationElement_get_CurrentControlType(button, &role));
	CHECK(role == UIA_ButtonControlTypeId);
	HR(IUIAutomationElement_GetCurrentPatternAs(button, UIA_InvokePatternId,
		&IID_IUIAutomationInvokePattern, (void**)&pattern));
	CHECK(pattern);
	return pattern;
}

static int invocation_events(const char* phase, LONG button, LONG activate, LONG close)
{
	Sleep(DELIVERY_MS);
	LONG a = read_count(&sink.invoked_button), b = read_count(&sink.invoked_activate);
	LONG c = read_count(&sink.invoked_close), all = read_count(&sink.invoked);
	printf("%s: Invoked events total=%ld button=%ld activate=%ld close=%ld (expected %ld/%ld/%ld)\n",
		phase, all, a, b, c, button, activate, close);
	return a == button && b == activate && c == close && all == button + activate + close;
}

static int activation_sender_matches(IUIAutomation* client, SAFEARRAY* expected)
{
	BOOL same = FALSE;
	AcquireSRWLockShared(&sink.sender_lock);
	HRESULT hr = sink.last_activate_id ?
		IUIAutomation_CompareRuntimeIds(client, expected, sink.last_activate_id, &same) : E_FAIL;
	ReleaseSRWLockShared(&sink.sender_lock);
	return SUCCEEDED(hr) && same;
}

static int sender_disconnected(IUIAutomationElement* sender)
{
	ULONGLONG started = GetTickCount64();
	do {
		BSTR name = NULL;
		HRESULT hr = IUIAutomationElement_get_CurrentName(sender, &name);
		SysFreeString(name);
		if (hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE) return 1;
		if (FAILED(hr)) return 0;
		Sleep(20);
	} while (GetTickCount64() - started < 1600);
	return 0;
}

static int exercise_actions(probe_wire* p, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* destination)
{
	request(p, SHOW_ACTIONS);
	IUIAutomationElement* group = named_optional(client, host, WIDE(FIRST_TITLE));
	if (!group) {
		puts("Toast action contract NOT met: visible item has no named group");
		return 0;
	}
	IUIAutomationCacheRequest* cache = NULL;
	HR(IUIAutomation_CreateCacheRequest(client, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ControlTypePropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_RuntimeIdPropertyId));
	HR(IUIAutomationCacheRequest_AddPattern(cache, UIA_InvokePatternId));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Invoke_InvokedEventId, host, TreeScope_Subtree,
		cache, &sink.live));
	IUIAutomationCacheRequest_Release(cache);
	IUIAutomationElement* retiring = named(client, host, L"Retire on invoke");
	IUIAutomationElement* revocable = named(client, host, L"Revocable command");
	IUIAutomationInvokePattern* direct = invoke_pattern(destination);
	IUIAutomationInvokePattern* retire = invoke_pattern(retiring);
	IUIAutomationInvokePattern* revoked = invoke_pattern(revocable);
	request(p, REVOKE_INVOKE);
	HRESULT revoked_hr = IUIAutomationInvokePattern_Invoke(revoked);
	HR(IUIAutomationInvokePattern_Invoke(direct));
	HR(IUIAutomationInvokePattern_Invoke(retire));
	request(p, CHECK_DIRECT_INVOKES);
	int events_ok = invocation_events("stable and synchronously retired buttons", 1, 0, 0);
	printf("cached Invoke after capability revoked: HRESULT=%08lx callbacks=%d\n",
		(unsigned long)revoked_hr, p->revoked_calls);
	events_ok &= revoked_hr == (HRESULT)UIA_E_NOTSUPPORTED && p->revoked_calls == 0;
	IUIAutomationInvokePattern_Release(revoked);
	IUIAutomationElement_Release(revocable);
	IUIAutomationInvokePattern_Release(retire);
	IUIAutomationInvokePattern_Release(direct);
	IUIAutomationElement_Release(retiring);
	CHECK(named_optional(client, host, L"Retire on invoke") == NULL);
	CONTROLTYPEID role;
	BSTR help = NULL;
	HR(IUIAutomationElement_get_CurrentControlType(group, &role));
	HR(IUIAutomationElement_get_CurrentHelpText(group, &help));
	CHECK(role == UIA_GroupControlTypeId && help && !wcscmp(help, WIDE(FIRST_BODY)));
	SysFreeString(help);
	IUIAutomationElement* body = named(client, group, L"Activate");
	IUIAutomationElement* close = named(client, group, L"Close");
	IUIAutomationInvokePattern* invoke_body = invoke_pattern(body);
	IUIAutomationInvokePattern* invoke_close = invoke_pattern(close);
	RECT body_bounds, close_bounds, overlap;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(body, &body_bounds));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(close, &close_bounds));
	CHECK(!IsRectEmpty(&body_bounds) && !IsRectEmpty(&close_bounds) && !IntersectRect(&overlap, &body_bounds, &close_bounds));
	request(p, HIDE_CLOSE);
	CHECK(named_optional(client, group, L"Close") == NULL);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke_close) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	IUIAutomationInvokePattern_Release(invoke_close);
	IUIAutomationElement_Release(close);
	request(p, SHOW_CLOSE);
	close = named(client, group, L"Close");
	invoke_close = invoke_pattern(close);
	request(p, DISABLE_ACTIONS);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke_body) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	request(p, ENABLE_ACTIONS);
	HR(IUIAutomationInvokePattern_Invoke(invoke_body));
	CHECK(FAILED(IUIAutomationInvokePattern_Invoke(invoke_close)));
	events_ok &= invocation_events("accepted before the deferred activation executes", 1, 1, 0);
	request(p, FLUSH_ACTIVATION);

	IUIAutomationElement* promoted = named(client, host, WIDE(NEXT_TITLE));
	CHECK(named_optional(client, promoted, L"Activate") == NULL);
	IUIAutomationElement* promoted_close = named(client, promoted, L"Close");
	IUIAutomationInvokePattern* invoke_promoted = invoke_pattern(promoted_close);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke_body) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke_close) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	HR(IUIAutomationInvokePattern_Invoke(invoke_promoted));
	events_ok &= invocation_events("one dismissal; no stale, hidden or denied invocations", 1, 1, 1);
	request(p, FLUSH_DISMISSAL);
	BOOL focused;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(destination, &focused));
	CHECK(focused);
	IUIAutomationInvokePattern_Release(invoke_promoted);
	IUIAutomationElement_Release(promoted_close);
	IUIAutomationElement_Release(promoted);
	IUIAutomationInvokePattern_Release(invoke_close);
	IUIAutomationInvokePattern_Release(invoke_body);
	IUIAutomationElement_Release(close);
	IUIAutomationElement_Release(body);
	IUIAutomationElement_Release(group);
	puts("Toast action contract met: hidden, disabled, deferred, stale-slot and passive close");
	if (p->require_input_invoked) {
		request(p, SHOW_INPUT_ACTION);
		IUIAutomationElement* sender = named(client, host, L"Activate");
		IUIAutomationInvokePattern* stale = invoke_pattern(sender);
		SAFEARRAY* sender_id = NULL;
		HR(IUIAutomationElement_GetRuntimeId(sender, &sender_id));
		request(p, CANCEL_INPUT_PRESS);
		events_ok &= invocation_events("cancelled pointer press", 1, 1, 1);
		request(p, INVOKE_INPUT_POINTER);
		CHECK(named_optional(client, host, WIDE(FIRST_TITLE)) == NULL);
		request(p, SHOW_INPUT_KEY);
		CHECK(IUIAutomationInvokePattern_Invoke(stale) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		IUIAutomationInvokePattern_Release(stale);
		events_ok &= invocation_events("mouse action with same-frame dismissal", 1, 2, 1);
		int same_sender = activation_sender_matches(client, sender_id);
		int disconnected = sender_disconnected(sender);
		printf("retired Activate event: original runtime ID=%d, provider disconnected=%d\n", same_sender, disconnected);
		events_ok &= same_sender && disconnected;
		SafeArrayDestroy(sender_id);
		IUIAutomationElement_Release(sender);
		request(p, INVOKE_INPUT_KEY);
		events_ok &= invocation_events("keyboard dismissal of explicitly focused Toast", 1, 2, 2);
	}
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_Invoke_InvokedEventId, host, &sink.live));
	AcquireSRWLockExclusive(&sink.sender_lock);
	if (sink.last_activate_id) SafeArrayDestroy(sink.last_activate_id);
	sink.last_activate_id = NULL;
	ReleaseSRWLockExclusive(&sink.sender_lock);
	return events_ok;
}

static int tip_delivery(const char* phase, LONG first, LONG updated, LONG delayed)
{
	Sleep(DELIVERY_MS);
	LONG a = read_count(&sink.tip_first), b = read_count(&sink.tip_updated);
	LONG c = read_count(&sink.tip_delayed), wrong = read_count(&sink.tip_wrong_policy);
	printf("MsgTip %s: announcements %ld/%ld/%ld (expected %ld/%ld/%ld); policy errors=%ld\n",
		phase, a, b, c, first, updated, delayed, wrong);
	return a == first && b == updated && c == delayed && wrong == 0;
}

static int exercise_msgtip(probe_wire* p)
{
	request(p, TIP_SHOW);
	int ok = tip_delivery("first show", 1, 0, 0);
	request(p, TIP_REPEAT);
	ok &= tip_delivery("unchanged repeat", 1, 0, 0);
	request(p, TIP_UPDATE);
	ok &= tip_delivery("text change", 1, 1, 0);
	request(p, TIP_CLICK);
	printf("passive pointer focus: MsgTip=%d Toast=%d\n", p->tip_pointer_focus_preserved,
		p->toast_pointer_focus_preserved);
	ok &= p->tip_pointer_focus_preserved && p->toast_pointer_focus_preserved;
	request(p, TIP_SHOW_HIDDEN);
	ok &= tip_delivery("no viewport", 1, 1, 0);
	request(p, TIP_REVEAL);
	ok &= tip_delivery("viewport restored", 1, 1, 1);
	request(p, TIP_REFLOW);
	ok &= tip_delivery("geometry only", 1, 1, 1);
	request(p, TIP_REOPEN);
	ok &= tip_delivery("same text in a new session", 1, 1, 2);
	return ok;
}

static int run_client(probe_wire* p)
{
	IUIAutomation* client = NULL;
	IUIAutomation5* client5 = NULL;
	IUIAutomationElement *host = NULL, *control = NULL, *destination = NULL;
	CONTROLTYPEID role;
	PROPERTYID prop = UIA_NamePropertyId;
	BOOL focused;
	int delivered;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_QueryInterface(client, &IID_IUIAutomation5, (void**)&client5));
	HR(IUIAutomation_ElementFromHandle(client, p->hwnd, &host));
	control = named(client, host, L"Toast event control");
	destination = named(client, host, L"Tab destination");
	HR(IUIAutomationElement_get_CurrentControlType(control, &role));
	CHECK(role == UIA_ButtonControlTypeId);
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, control, TreeScope_Element, NULL, &sink.property, &prop, 1));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_LiveRegionChangedEventId, host, TreeScope_Subtree, NULL, &sink.live));
	HR(IUIAutomation5_AddNotificationEventHandler(client5, host, TreeScope_Subtree, NULL, &sink.notification));
	request(p, POSITIVE);
	DWORD started = GetTickCount();
	while (read_count(&sink.positive) == 0 && GetTickCount() - started < 5000) Sleep(10);
	CHECK(read_count(&sink.positive) > 0);
	DWORD provider_pid = 0;
	CHECK(GetWindowThreadProcessId(p->hwnd, &provider_pid) != 0 && provider_pid != GetCurrentProcessId());
	puts("Native UIA: observed XUI button Name change; all event subscriptions registered");

	request(p, SHOW);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(control, &focused));
	CHECK(focused);
	inspect_toast(p, client, host, "first visible");
	delivered = delivery("first visible", 1, 0);
	request(p, QUEUE);
	delivered &= delivery("queued and cancelled before display", 0, 0);
	request(p, COUNTDOWN);
	delivered &= delivery("16 countdown ticks", 0, 0);
	request(p, REFLOW);
	delivered &= delivery("reflow without a new item", 0, 0);
	request(p, KEYBOARD);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(destination, &focused));
	CHECK(focused);
	delivered &= delivery("native keyboard", 0, 0);
	request(p, PROMOTE);
	inspect_toast(p, client, host, "promoted");
	delivered &= delivery("promoted after pointer Close", 0, 1);
	request(p, ACTION);
	inspect_toast(p, client, host, "after dismissal");
	delivered &= delivery("pointer body action and dismissal", 0, 0);
	request(p, STACK);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(destination, &focused));
	CHECK(focused);
	delivered &= delivery("two pending items become visible in one layout", 1, 1);
	IUIAutomationElement* group = named(client, host, WIDE(NEXT_TITLE));
	IUIAutomationElement* close = named(client, group, L"Close");
	IUIAutomationInvokePattern* stale = invoke_pattern(close);
	SAFEARRAY *before = NULL, *after = NULL;
	HR(IUIAutomationElement_GetRuntimeId(group, &before));
	request(p, LOWER_LIMIT);
	IUIAutomationElement* hidden = named_optional(client, host, WIDE(NEXT_TITLE));
	int limit_ok = hidden == NULL;
	if (hidden) IUIAutomationElement_Release(hidden);
	printf("reduced limit: excess Toast absent from UIA tree=%d\n", limit_ok);
	delivered &= delivery("lowering the visible limit", 0, 0);
	request(p, RESTORE_LIMIT);
	IUIAutomationElement* restored = named(client, host, WIDE(NEXT_TITLE));
	BOOL same = FALSE;
	HR(IUIAutomationElement_GetRuntimeId(restored, &after));
	HR(IUIAutomation_CompareRuntimeIds(client, before, after, &same));
	SafeArrayDestroy(after);
	SafeArrayDestroy(before);
	limit_ok &= !same;
	if (!same) limit_ok &= IUIAutomationInvokePattern_Invoke(stale) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
	printf("restored limit: fresh native identity, old action unavailable=%d\n", limit_ok);
	delivered &= delivery("restoring the visible limit without re-announcement", 0, 0);
	IUIAutomationElement_Release(restored);
	IUIAutomationInvokePattern_Release(stale);
	IUIAutomationElement_Release(close);
	IUIAutomationElement_Release(group);
	request(p, CLEAR);
	delivered &= delivery("clearing a visible stack", 0, 0);
	int actions = !p->require_actions || exercise_actions(p, client, host, destination);
	int msgtip = !p->require_msgtip || exercise_msgtip(p);

	HR(IUIAutomation_RemoveAllEventHandlers(client));
	IUIAutomationElement_Release(destination);
	IUIAutomationElement_Release(control);
	IUIAutomationElement_Release(host);
	IUIAutomation5_Release(client5);
	IUIAutomation_Release(client);
	CoUninitialize();
	puts(delivered ? "Toast announcement contract met" : "Toast announcement contract NOT met");
	return (p->require_announcements && !delivered) || !actions || !limit_ok || !msgtip;
}

static void toast_action(xui_toast toast, int id, void* user)
{
	(void)toast;
	probe* p = user;
	p->clicks++;
	p->clicked_id = id;
}

static void toast_close(xui_toast toast, int id, int reason, void* user)
{
	(void)toast;
	probe* p = user;
	p->closes++;
	p->closed_id = id;
	p->reason = reason;
}

static void button_click(xui_widget widget, void* user)
{
	probe* p = user;
	CHECK(widget == p->after);
	p->button_clicks++;
}

static void retire_on_invoke(xui_widget widget, void* user)
{
	probe* p = user;
	CHECK(widget == p->retiring_button);
	p->retiring_button = NULL;
	++p->retired_buttons;
	CHECK(xuiWidgetDestroyChecked(widget) == XUI_OK);
}

static int revocable_count(xui_widget widget, void* user)
{ (void)widget; (void)user; return 1; }

static int revocable_node(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
	if (index != 0) return XUI_ERROR_NOT_FOUND;
	probe* p = user;
	node->iId = 1;
	node->iRole = XUI_ACCESSIBLE_ROLE_BUTTON;
	node->tBounds = xuiWidgetGetWorldRect(widget);
	if (!p->invoke_revoked) node->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
	return XUI_OK;
}

static int revocable_invoke(xui_widget widget, uint64_t id, int action, const void* data, void* user)
{
	(void)widget; (void)data;
	if (id != 1 || action != XUI_ACCESSIBLE_ACTION_ACTIVATE) return XUI_ERROR_UNSUPPORTED;
	probe* p = user;
	++p->wire->revoked_calls;
	return XUI_OK;
}

static int root_key(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)widget;
	probe* p = user;
	if (event->iKey == XUI_KEY_ESCAPE && event->iPhase == XUI_EVENT_PHASE_BUBBLE) p->escape_keys++;
	return XUI_OK;
}

static void setup(probe* p)
{
	xui_toast_metrics_t metrics = {0};
	p->wire->hwnd = (HWND)xgePlatformNativeHandle();
	CHECK(p->wire->hwnd && IsWindow(p->wire->hwnd));
	ShowWindow(p->wire->hwnd, SW_SHOWNOACTIVATE);
	CHECK(IsWindowVisible(p->wire->hwnd));
	xuiTestProxyInit(&p->proxy);
	CHECK(xuiCreate(&p->context) == XUI_OK && xuiSetProxy(p->context, &p->proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(p->context, WIDTH, HEIGHT) == XUI_OK && xuiWidgetCreate(p->context, &p->root) == XUI_OK &&
		xuiSetRootWidget(p->context, p->root) == XUI_OK && xuiWidgetSetLayoutType(p->root, XUI_LAYOUT_MANUAL) == XUI_OK);
	CHECK(xuiButtonCreate(p->context, &p->before, NULL) == XUI_OK && xuiWidgetAddChild(p->root, p->before) == XUI_OK &&
		xuiWidgetSetRect(p->before, (xui_rect_t){16, 16, 130, 30}) == XUI_OK &&
		xuiWidgetSetAccessibleName(p->before, "Toast event control") == XUI_OK);
	CHECK(xuiToastCreate(p->context, &p->toast, NULL) == XUI_OK &&
		xuiToastGetMetrics(p->toast, &metrics) == XUI_OK);
	metrics.iMaxVisible = 1;
	CHECK(xuiToastSetMetrics(p->toast, &metrics) == XUI_OK && xuiToastSetClose(p->toast, toast_close, p) == XUI_OK);
	CHECK(xuiButtonCreate(p->context, &p->after, NULL) == XUI_OK && xuiWidgetAddChild(p->root, p->after) == XUI_OK &&
		xuiWidgetSetRect(p->after, (xui_rect_t){16, 66, 130, 30}) == XUI_OK &&
		xuiWidgetSetAccessibleName(p->after, "Tab destination") == XUI_OK && xuiButtonSetClick(p->after, button_click, p) == XUI_OK &&
		xuiWidgetSetEventHandler(p->root, XUI_EVENT_KEY_DOWN, root_key, p) == XUI_OK);
	CHECK(xuiButtonCreate(p->context, &p->retiring_button, NULL) == XUI_OK &&
		xuiWidgetAddChild(p->root, p->retiring_button) == XUI_OK &&
		xuiWidgetSetRect(p->retiring_button, (xui_rect_t){16, 110, 130, 30}) == XUI_OK &&
		xuiWidgetSetAccessibleName(p->retiring_button, "Retire on invoke") == XUI_OK &&
		xuiButtonSetClick(p->retiring_button, retire_on_invoke, p) == XUI_OK);
	xui_widget revocable = NULL;
	CHECK(xuiWidgetCreate(p->context, &revocable) == XUI_OK && xuiWidgetAddChild(p->root, revocable) == XUI_OK &&
		xuiWidgetSetRect(revocable, (xui_rect_t){16, 154, 130, 30}) == XUI_OK &&
		xuiWidgetSetAccessibleName(revocable, "Revocable command") == XUI_OK &&
		xuiWidgetSetAccessibilityProvider(revocable, revocable_count, revocable_node, revocable_invoke, p) == XUI_OK);
	CHECK(xuiLayout(p->context) == XUI_OK && xuiSetFocusWidget(p->context, p->before) == XUI_OK);
}

static void pump(probe* p)
{
	CHECK(xuiProxyXgePumpInput(p->context) == XUI_OK && xuiDispatchPendingEvents(p->context) == XUI_OK);
}

static void key(probe* p, UINT vk, unsigned scan)
{
	SendMessageW(p->wire->hwnd, WM_KEYDOWN, vk, (LPARAM)((scan << 16) | 1u));
	SendMessageW(p->wire->hwnd, WM_KEYUP, vk, (LPARAM)((scan << 16) | 0xc0000001u));
	pump(p);
}

static void click(probe* p, xui_rect_t rect)
{
	CHECK(rect.fW > 0 && rect.fH > 0);
	LPARAM at = MAKELPARAM(rect.fX + rect.fW / 2, rect.fY + rect.fH / 2);
	SendMessageW(p->wire->hwnd, WM_MOUSEMOVE, 0, at);
	SendMessageW(p->wire->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, at);
	SendMessageW(p->wire->hwnd, WM_LBUTTONUP, 0, at);
	pump(p);
	CHECK(xuiUpdate(p->context, 0) == XUI_OK);
}

static void visible(probe* p)
{
	CHECK(xuiLayout(p->context) == XUI_OK);
	p->wire->visible = xuiToastGetItemRect(p->toast, 0);
	CHECK(xuiWidgetGetVisible(xuiToastGetItemWidget(p->toast, 0)) && p->wire->visible.fW > 0 && p->wire->visible.fH > 0);
}

static void start_client(probe* p)
{
	wchar_t path[MAX_PATH], command[MAX_PATH + 64];
	DWORD length = GetModuleFileNameW(NULL, path, MAX_PATH);
	CHECK(length && length < MAX_PATH);
	CHECK(swprintf(command, sizeof(command) / sizeof(command[0]), L"\"%ls\" --client %llu", path,
		(unsigned long long)(uintptr_t)p->mapping) > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup)};
	PROCESS_INFORMATION child = {0};
	CHECK(CreateProcessW(path, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	p->worker = child.hProcess;
}

static int frame(void* user)
{
	probe* p = user;
	if (p->worker && WaitForSingleObject(p->worker, 0) == WAIT_OBJECT_0) {
		xgeQuit();
		return XGE_OK;
	}
	CHECK(GetTickCount() - p->started < PROBE_TIMEOUT_MS);
	if (!p->context) setup(p);
	xui_size_t viewport = xuiGetViewportSize(p->context);
	if (viewport.iW > 0 && viewport.iH > 0) pump(p);
	LONG command = InterlockedExchange(&p->wire->command, 0);
	switch (command) {
	case POSITIVE:
		CHECK(xuiWidgetSetAccessibleName(p->before, "Toast event control changed") == XUI_OK);
		break;
	case SHOW:
		p->first_id = xuiToastShow(p->toast, XUI_TOAST_TYPE_INFO, FIRST_TITLE, FIRST_BODY, 8, toast_action, p);
		CHECK(p->first_id > 0 && xuiToastGetActiveCount(p->toast) == 1);
		visible(p);
		CHECK(xuiGetFocusWidget(p->context) == p->before);
		puts("Showing Toast preserves existing keyboard focus");
		break;
	case QUEUE:
		p->next_id = xuiToastShow(p->toast, XUI_TOAST_TYPE_SUCCESS, NEXT_TITLE, NEXT_BODY, 0, toast_action, p);
		p->cancelled_id = xuiToastShow(p->toast, XUI_TOAST_TYPE_WARNING, "Never visible", "Cancelled while queued", 0, NULL, NULL);
		CHECK(p->next_id > 0 && p->cancelled_id > 0 && xuiToastGetPendingCount(p->toast) == 2);
		CHECK(xuiToastClose(p->toast, p->cancelled_id) == XUI_OK && xuiToastGetPendingCount(p->toast) == 1 &&
			p->closes == 1 && p->closed_id == p->cancelled_id && p->reason == XUI_TOAST_CLOSE_API);
		break;
	case COUNTDOWN:
		SendMessageW(p->wire->hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(0, 0));
		pump(p);
		for (int i = 0; i < 16; ++i) CHECK(xuiUpdate(p->context, 0.1f) == XUI_OK);
		CHECK(xuiToastGetActiveCount(p->toast) == 1 && xuiToastGetPendingCount(p->toast) == 1 && p->closes == 1);
		break;
	case REFLOW: {
		xui_rect_t before = p->wire->visible;
		CHECK(xuiToastSetPlacement(p->toast, XUI_TOAST_PLACEMENT_TOP_LEFT) == XUI_OK);
		visible(p);
		CHECK(p->wire->visible.fX != before.fX || p->wire->visible.fY != before.fY);
		CHECK(xuiToastGetActiveCount(p->toast) == 1 && xuiToastGetPendingCount(p->toast) == 1);
		break;
	}
	case KEYBOARD: {
		CHECK(xuiGetFocusWidget(p->context) == p->before);
		key(p, VK_TAB, 0x0f);
		xui_widget landed = xuiGetFocusWidget(p->context);
		CHECK(landed == p->after || landed == xuiToastGetItemWidget(p->toast, 0));
		printf("Native Tab: landed on %s\n", landed == p->after ? "next XUI button, skipping Toast" : "Toast");
		/* Verify the native key route independently of any future Toast focus policy. */
		CHECK(xuiSetFocusWidget(p->context, p->after) == XUI_OK);
		key(p, VK_RETURN, 0x1c);
		int enter_clicks = p->button_clicks;
		key(p, VK_SPACE, 0x39);
		int space_clicks = p->button_clicks - enter_clicks;
		key(p, VK_ESCAPE, 0x01);
		CHECK(enter_clicks == 1 && space_clicks == 1 && p->escape_keys == 1);
		printf("Native Enter/Space/Escape: control-enter=%d control-space=%d escape-bubbles=%d toast-clicks=%d toast-closes=%d\n",
			enter_clicks, space_clicks, p->escape_keys, p->clicks, p->closes - 1);
		break;
	}
	case PROMOTE:
		click(p, xuiToastGetCloseRect(p->toast, 0));
		CHECK(p->closes == 2 && p->closed_id == p->first_id && p->reason == XUI_TOAST_CLOSE_BUTTON && p->clicks == 0);
		CHECK(xuiToastGetActiveCount(p->toast) == 1 && xuiToastGetPendingCount(p->toast) == 0);
		visible(p);
		break;
	case ACTION:
		click(p, (xui_rect_t){p->wire->visible.fX + 4, p->wire->visible.fY + 4, 4, 4});
		CHECK(p->clicks == 1 && p->clicked_id == p->next_id && p->closes == 3 &&
			p->closed_id == p->next_id && p->reason == XUI_TOAST_CLOSE_CLICK && xuiToastGetActiveCount(p->toast) == 0);
		puts("Native pointer: Close promoted the queued toast; body click invoked its action and dismissed it");
		break;
	case STACK: {
		xui_toast_metrics_t metrics = {0};
		CHECK(xuiSetFocusWidget(p->context, p->after) == XUI_OK);
		CHECK(xuiToastShow(p->toast, XUI_TOAST_TYPE_INFO, "", "", 0, NULL, NULL) > 0);
		CHECK(xuiToastShow(p->toast, XUI_TOAST_TYPE_INFO, FIRST_TITLE, FIRST_BODY, 0, NULL, NULL) > 0);
		CHECK(xuiToastShow(p->toast, XUI_TOAST_TYPE_INFO, NEXT_TITLE, NEXT_BODY, 0, NULL, NULL) > 0);
		CHECK(xuiToastGetActiveCount(p->toast) == 1 && xuiToastGetPendingCount(p->toast) == 2);
		CHECK(xuiToastGetMetrics(p->toast, &metrics) == XUI_OK);
		metrics.iMaxVisible = 3;
		CHECK(xuiToastSetMetrics(p->toast, &metrics) == XUI_OK);
		CHECK(xuiToastGetActiveCount(p->toast) == 3 && xuiToastGetPendingCount(p->toast) == 0);
		CHECK(xuiGetFocusWidget(p->context) == p->after);
		break;
	}
	case LOWER_LIMIT:
	case RESTORE_LIMIT: {
		xui_toast_metrics_t metrics = {0};
		CHECK(xuiToastGetMetrics(p->toast, &metrics) == XUI_OK);
		metrics.iMaxVisible = command == LOWER_LIMIT ? 1 : 3;
		CHECK(xuiToastSetMetrics(p->toast, &metrics) == XUI_OK &&
			xuiToastGetActiveCount(p->toast) == 3 && xuiToastGetPendingCount(p->toast) == 0 &&
			xuiGetFocusWidget(p->context) == p->after);
		break;
	}
	case CLEAR:
		CHECK(xuiToastClear(p->toast) == XUI_OK && xuiToastGetActiveCount(p->toast) == 0);
		break;
	case SHOW_ACTIONS: {
		xui_toast_metrics_t metrics = {0};
		CHECK(xuiToastGetMetrics(p->toast, &metrics) == XUI_OK);
		metrics.iMaxVisible = 1;
		p->close_size = metrics.fCloseSize;
		CHECK(xuiToastSetMetrics(p->toast, &metrics) == XUI_OK);
		p->clicks = p->closes = 0;
		p->first_id = xuiToastShow(p->toast, XUI_TOAST_TYPE_INFO, FIRST_TITLE, FIRST_BODY, 0, toast_action, p);
		p->next_id = xuiToastShow(p->toast, XUI_TOAST_TYPE_SUCCESS, NEXT_TITLE, NEXT_BODY, 0, NULL, NULL);
		CHECK(p->first_id > 0 && p->next_id > 0 && xuiToastGetActiveCount(p->toast) == 1);
		visible(p);
		break;
	}
	case HIDE_CLOSE:
	case SHOW_CLOSE: {
		xui_toast_metrics_t metrics = {0};
		CHECK(xuiToastGetMetrics(p->toast, &metrics) == XUI_OK);
		metrics.fCloseSize = command == SHOW_CLOSE ? p->close_size : 0;
		CHECK(xuiToastSetMetrics(p->toast, &metrics) == XUI_OK);
		break;
	}
	case DISABLE_ACTIONS:
		CHECK(xuiWidgetSetEnabled(xuiToastGetItemWidget(p->toast, 0), 0) == XUI_OK);
		break;
	case ENABLE_ACTIONS:
		CHECK(p->clicks == 0 && p->closes == 0);
		CHECK(xuiWidgetSetEnabled(xuiToastGetItemWidget(p->toast, 0), 1) == XUI_OK);
		break;
	case FLUSH_ACTIVATION:
		CHECK(p->clicks == 0 && p->closes == 0 && xuiToastGetActiveCount(p->toast) == 1);
		CHECK(xuiUpdate(p->context, 0) == XUI_OK);
		CHECK(p->clicks == 1 && p->clicked_id == p->first_id && p->closes == 1 &&
			p->closed_id == p->first_id && p->reason == XUI_TOAST_CLOSE_CLICK &&
			xuiToastGetActiveCount(p->toast) == 1 && xuiToastGetPendingCount(p->toast) == 0);
		break;
	case FLUSH_DISMISSAL:
		CHECK(p->clicks == 1 && p->closes == 1);
		CHECK(xuiUpdate(p->context, 0) == XUI_OK);
		CHECK(p->clicks == 1 && p->closes == 2 && p->closed_id == p->next_id &&
			p->reason == XUI_TOAST_CLOSE_BUTTON && xuiToastGetActiveCount(p->toast) == 0);
		break;
	case CHECK_DIRECT_INVOKES:
		CHECK(p->button_clicks == 3 && p->retired_buttons == 1 && p->retiring_button == NULL);
		CHECK(xuiSetFocusWidget(p->context, p->after) == XUI_OK);
		break;
	case REVOKE_INVOKE:
		p->invoke_revoked = 1;
		break;
	case SHOW_INPUT_ACTION:
		p->clicks = p->closes = 0;
		p->first_id = xuiToastShow(p->toast, XUI_TOAST_TYPE_INFO, FIRST_TITLE, FIRST_BODY, 0, toast_action, p);
		CHECK(p->first_id > 0 && xuiToastGetActiveCount(p->toast) == 1);
		visible(p);
		break;
	case CANCEL_INPUT_PRESS: {
		LPARAM in = MAKELPARAM((int)p->wire->visible.fX + 5, (int)p->wire->visible.fY + 5);
		LPARAM out = MAKELPARAM(WIDTH - 8, HEIGHT - 8);
		SendMessageW(p->wire->hwnd, WM_MOUSEMOVE, 0, in);
		SendMessageW(p->wire->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, in);
		pump(p);
		SendMessageW(p->wire->hwnd, WM_MOUSEMOVE, MK_LBUTTON, out);
		SendMessageW(p->wire->hwnd, WM_LBUTTONUP, 0, out);
		pump(p);
		CHECK(xuiUpdate(p->context, 0) == XUI_OK && p->clicks == 0 && p->closes == 0 &&
			xuiToastGetActiveCount(p->toast) == 1);
		break;
	}
	case INVOKE_INPUT_POINTER:
		click(p, (xui_rect_t){p->wire->visible.fX + 4, p->wire->visible.fY + 4, 4, 4});
		p->wire->toast_pointer_focus_preserved = xuiGetFocusWidget(p->context) == p->after;
		CHECK(p->clicks == 1 && p->closes == 1 && p->clicked_id == p->first_id &&
			p->reason == XUI_TOAST_CLOSE_CLICK && xuiToastGetActiveCount(p->toast) == 0);
		break;
	case TIP_SHOW:
		CHECK(xuiSetFocusWidget(p->context, p->after) == XUI_OK &&
			xuiMsgTipCreate(p->context, &p->tip, NULL) == XUI_OK &&
			xuiMsgTipShow(p->tip, XUI_MSGTIP_ICON_INFO, TIP_FIRST, 0) == XUI_OK &&
			xuiGetFocusWidget(p->context) == p->after);
		break;
	case TIP_REPEAT:
		CHECK(xuiMsgTipShow(p->tip, XUI_MSGTIP_ICON_INFO, TIP_FIRST, 0) == XUI_OK &&
			xuiMsgTipSetText(p->tip, TIP_FIRST) == XUI_OK);
		break;
	case TIP_UPDATE:
		CHECK(xuiMsgTipSetText(p->tip, TIP_UPDATED) == XUI_OK);
		break;
	case TIP_CLICK: {
		int button_clicks = p->button_clicks;
		click(p, xuiMsgTipGetTipRect(p->tip));
		CHECK(!xuiMsgTipIsOpen(p->tip) && p->button_clicks == button_clicks);
		p->wire->tip_pointer_focus_preserved = xuiGetFocusWidget(p->context) == p->after;
		break;
	}
	case TIP_SHOW_HIDDEN:
		CHECK(xuiSetViewportSize(p->context, 0, 0) == XUI_OK &&
			xuiMsgTipShow(p->tip, XUI_MSGTIP_ICON_INFO, TIP_DELAYED, 0) == XUI_OK &&
			xuiMsgTipGetTipRect(p->tip).fW == 0);
		break;
	case TIP_REVEAL:
	case TIP_REFLOW:
		CHECK(xuiSetViewportSize(p->context, command == TIP_REVEAL ? WIDTH : WIDTH - 48, HEIGHT) == XUI_OK &&
			xuiUpdate(p->context, 0) == XUI_OK && xuiMsgTipGetTipRect(p->tip).fW > 0);
		break;
	case TIP_REOPEN:
		CHECK(xuiMsgTipClose(p->tip) == XUI_OK &&
			xuiMsgTipShow(p->tip, XUI_MSGTIP_ICON_INFO, TIP_DELAYED, 0) == XUI_OK);
		break;
	case SHOW_INPUT_KEY: {
		CHECK(xuiSetFocusWidget(p->context, p->after) == XUI_OK);
		p->next_id = xuiToastShow(p->toast, XUI_TOAST_TYPE_INFO, NEXT_TITLE, NEXT_BODY, 0, toast_action, p);
		CHECK(p->next_id > 0 && xuiToastGetActiveCount(p->toast) == 1);
		xui_widget slot = xuiToastGetItemWidget(p->toast, 0);
		CHECK(xuiWidgetSetFocusable(slot, 1) == XUI_OK && xuiSetFocusWidget(p->context, slot) == XUI_OK);
		pump(p);
		break;
	}
	case INVOKE_INPUT_KEY:
		key(p, VK_ESCAPE, 0x01);
		CHECK(xuiUpdate(p->context, 0) == XUI_OK && p->clicks == 1 && p->closes == 2 &&
			p->closed_id == p->next_id && p->reason == XUI_TOAST_CLOSE_BUTTON && xuiToastGetActiveCount(p->toast) == 0 &&
			xuiGetFocusWidget(p->context) == p->after);
		break;
	}
	if (command) { fflush(stdout); CHECK(SetEvent(p->wire->ready)); }
	if (!p->worker) start_client(p);
	if (WaitForSingleObject(p->worker, 0) == WAIT_OBJECT_0) xgeQuit();
	Sleep(1);
	return XGE_OK;
}

int main(int argc, char** argv)
{
	if (argc == 3 && !strcmp(argv[1], "--client")) {
		char* tail;
		HANDLE mapping = (HANDLE)(uintptr_t)strtoull(argv[2], &tail, 10);
		CHECK(mapping && !*tail);
		probe_wire* wire = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(*wire));
		CHECK(wire);
		int result = run_client(wire);
		CloseHandle(wire->ready);
		UnmapViewOfFile(wire);
		CloseHandle(mapping);
		return result;
	}
	probe p = {0};
	xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .sTitle = "Toast Win32 notification audit",
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	SECURITY_ATTRIBUTES inherited = {.nLength = sizeof(inherited), .bInheritHandle = TRUE};
	p.mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &inherited, PAGE_READWRITE, 0, sizeof(probe_wire), NULL);
	CHECK(p.mapping);
	p.wire = MapViewOfFile(p.mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(*p.wire));
	CHECK(p.wire);
	for (int i = 1; i < argc; ++i) {
		if (!strcmp(argv[i], "--require-announcements")) p.wire->require_announcements = 1;
		else if (!strcmp(argv[i], "--require-actions")) p.wire->require_actions = 1;
		else if (!strcmp(argv[i], "--require-input-invoked"))
			p.wire->require_input_invoked = p.wire->require_actions = 1;
		else if (!strcmp(argv[i], "--require-msgtip"))
			p.wire->require_msgtip = p.wire->require_input_invoked = p.wire->require_actions = 1;
		else CHECK(!"Unexpected probe argument");
	}
	CHECK(p.wire->ready = CreateEventW(&inherited, FALSE, FALSE, NULL));
	p.started = GetTickCount();
	CHECK(xgeInit(&desc) == XGE_OK && xgeRun(frame, &p) == XGE_OK);
	DWORD result;
	CHECK(p.worker && WaitForSingleObject(p.worker, 10000) == WAIT_OBJECT_0 && GetExitCodeProcess(p.worker, &result));
	CloseHandle(p.worker);
	CloseHandle(p.wire->ready);
	UnmapViewOfFile(p.wire);
	CloseHandle(p.mapping);
	xuiToastDestroy(p.toast);
	if (p.tip) xuiMsgTipDestroy(p.tip);
	xuiDestroy(p.context);
	xgeUnit();
	return (int)result;
}
