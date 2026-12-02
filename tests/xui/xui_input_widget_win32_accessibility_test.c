#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <imm.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Input UIA setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) REQUIRE(SUCCEEDED(c))
#define OK(c) REQUIRE((c) == XUI_OK)
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "Input UIA line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

enum { AUDIT_READONLY = WM_APP + 1, AUDIT_READONLY_ROUND_TRIP, AUDIT_PASSWORD,
	AUDIT_PASSWORD_ROUND_TRIP, AUDIT_PROTECTED_TEXT, AUDIT_TICK };
enum { EVENT_READONLY, EVENT_PASSWORD, EVENT_VALUE, EVENT_COUNT };

static PROPERTYID properties[EVENT_COUNT] = {
	UIA_ValueIsReadOnlyPropertyId, UIA_IsPasswordPropertyId, UIA_ValueValuePropertyId
};
static xui_context context;
static xui_widget field;
static int checks, failures, require_password_events;

typedef struct {
	LONG count, boolean, bad_payload;
} probe_result;

typedef struct {
	IUIAutomationPropertyChangedEventHandler iface;
	LONG refs;
	SRWLOCK lock;
	probe_result events[EVENT_COUNT];
} property_probe;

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
	case AUDIT_TICK:
		OK(xuiUpdate(context, 0));
		return 0;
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
			if (value.vt != VT_BSTR || !value.bstrVal || wcscmp(value.bstrVal, L"public change"))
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

static void check_protected(IUIAutomationElement* element)
{
	IUnknown* fresh = NULL;
	VARIANT value;
	check_edit_role(element, TRUE);
	(void)IUIAutomationElement_GetCurrentPattern(element, UIA_ValuePatternId, &fresh);
	CHECK(!fresh);
	if (fresh) IUnknown_Release(fresh);
	fresh = NULL;
	(void)IUIAutomationElement_GetCurrentPattern(element, UIA_TextPatternId, &fresh);
	CHECK(!fresh);
	if (fresh) IUnknown_Release(fresh);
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

static void check_password_transition(HWND window, IUIAutomationElement* element, BOOL password)
{
	LONG before = read_events(EVENT_PASSWORD).count;
	SendMessageW(window, AUDIT_PASSWORD, (WPARAM)password, 0);
	check_edit_role(element, password);
	probe_result result = wait_events(EVENT_PASSWORD, before + 1, 700);
	int delivered = result.count == before + 1 && result.boolean == password && !result.bad_payload;
	printf("IsPassword notification (%s): %s\n", password ? "normal to protected" : "protected to normal",
		delivered ? "delivered" : "missing or incorrect");
	if (require_password_events) CHECK(delivered);
}

static DWORD WINAPI client_thread(void* arg)
{
	HWND window = arg;
	IUIAutomation* client;
	IUIAutomationElement *host, *edit, *password;
	IUIAutomationValuePattern* value = NULL;
	IUnknown* text_pattern = NULL;
	BSTR stale_text = NULL;
	BOOL readonly;
	HRESULT hr;
	LONG readonly_count, password_count;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	REQUIRE(host);
	edit = find_input(client, host, L"Audit input");
	password = find_input(client, host, L"Audit password");
	check_edit_role(edit, FALSE);
	check_protected(password);
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_ValuePatternId, (IUnknown**)&value));
	REQUIRE(value);
	(void)IUIAutomationElement_GetCurrentPattern(edit, UIA_TextPatternId, &text_pattern);
	printf("Normal Input TextPattern: %s\n", text_pattern ? "available" : "unavailable");
	if (text_pattern) IUnknown_Release(text_pattern);
	check_value(value, L"public initial");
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
	CHECK(FAILED(IUIAutomationValuePattern_SetValue(value, L"rejected write")));
	check_value(value, L"public change");
	readonly_count = read_events(EVENT_READONLY).count;
	SendMessageW(window, AUDIT_READONLY, TRUE, 0);
	CHECK(wait_events(EVENT_READONLY, readonly_count + 1, 200).count == readonly_count);
	check_readonly(window, value, FALSE);
	readonly_count = read_events(EVENT_READONLY).count;
	SendMessageW(window, AUDIT_READONLY_ROUND_TRIP, 0, 0);
	CHECK(wait_events(EVENT_READONLY, readonly_count + 1, 200).count == readonly_count);

	check_password_transition(window, edit, TRUE);
	check_protected(edit);
	password_count = read_events(EVENT_PASSWORD).count;
	SendMessageW(window, AUDIT_PASSWORD, TRUE, 0);
	CHECK(wait_events(EVENT_PASSWORD, password_count + 1, 200).count == password_count);
	SendMessageW(window, AUDIT_PROTECTED_TEXT, 0, 0);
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
	password_count = read_events(EVENT_PASSWORD).count;
	SendMessageW(window, AUDIT_PASSWORD_ROUND_TRIP, 0, 0);
	CHECK(wait_events(EVENT_PASSWORD, password_count + 1, 200).count == password_count);

	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, edit, &probe.iface));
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
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	wchar_t desktop_name[64];
	xui_test_proxy_state_t proxy;
	xui_widget root;
	HWND window;
	HANDLE thread;
	DWORD started, result;
	MSG message;

	REQUIRE(argc == 1 || (argc == 2 && !strcmp(argv[1], "--require-password-events")));
	require_password_events = argc == 2;
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-Input-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	REQUIRE(ImmDisableIME(0));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"Input UIA probe", WS_OVERLAPPEDWINDOW,
		0, 0, 320, 160, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	ShowWindow(window, SW_SHOWNOACTIVATE);

	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, 300, 120));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	field = add_field(root, "Audit input", "public initial", 0, 8);
	(void)add_field(root, "Audit password", "private initial", 1, 56);
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 300, 120}));

	started = GetTickCount();
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	REQUIRE(thread);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		REQUIRE(GetTickCount() - started < 15000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeThread(thread, &result) && !result);
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Input UIA: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
