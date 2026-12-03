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

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(e) do { if (!(e)) { fprintf(stderr, "SETUP line %d: %s\n", __LINE__, #e); ExitProcess(2); } } while (0)
#define HR(e) do { HRESULT hr_ = (e); if (FAILED(hr_)) { fprintf(stderr, "SETUP line %d: %s (%08lx)\n", __LINE__, #e, (unsigned long)hr_); ExitProcess(2); } } while (0)

enum { PROBE_FOCUS = WM_APP + 1, PROBE_KEY, PROBE_UPDATE, PROBE_LISTENING };
enum { CONTROL, EDITOR, QUERY, TARGET_COUNT };
static const wchar_t* const names[] = {L"Find audit control", L"Find audit editor", L"Find"};
static xui_context context;
static xui_widget editor, control;
static unsigned checks, failures;

static void check(const char* label, int ok)
{
	++checks;
	failures += !ok;
	printf("%s: %s\n", label, ok ? "PASS" : "FAIL");
}

static void frame(void)
{
	REQUIRE(xuiUpdate(context, 0.1f) == XUI_OK && xuiLayout(context) == XUI_OK &&
		xuiRenderPrepare(context) == XUI_OK);
}

static LRESULT CALLBACK provider_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	switch (message) {
	case PROBE_FOCUS:
		REQUIRE(xuiSetFocusWidget(context, wparam ? editor : control) == XUI_OK);
		break;
	case PROBE_KEY:
		REQUIRE(xuiInputKeyDown(context, (int)wparam, (uint32_t)lparam) == XUI_OK &&
			xuiDispatchPendingEvents(context) == XUI_OK &&
			xuiInputKeyUp(context, (int)wparam, (uint32_t)lparam) == XUI_OK &&
			xuiDispatchPendingEvents(context) == XUI_OK);
		break;
	case PROBE_UPDATE:
		break;
	case PROBE_LISTENING: {
		HMODULE module = GetModuleHandleW(L"UIAutomationCore.dll");
		BOOL (WINAPI *listening)(void) = NULL;
		FARPROC address = module ? GetProcAddress(module, "UiaClientsAreListening") : NULL;
		memcpy(&listening, &address, sizeof(listening));
		return listening ? (listening() != FALSE) : -1;
	}
	default:
		return DefWindowProcW(hwnd, message, wparam, lparam);
	}
	frame();
	return 1;
}

static DWORD provider_pid;
static volatile LONG focus_count[TARGET_COUNT];

static HRESULT STDMETHODCALLTYPE focus_query(IUIAutomationFocusChangedEventHandler* self, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationFocusChangedEventHandler))
		return E_NOINTERFACE;
	*out = self;
	IUIAutomationFocusChangedEventHandler_AddRef(self);
	return S_OK;
}

/* The static sink lives until after the client is disconnected. */
static ULONG STDMETHODCALLTYPE focus_ref(IUIAutomationFocusChangedEventHandler* self)
{
	(void)self;
	return 1;
}

static HRESULT STDMETHODCALLTYPE focus_changed(IUIAutomationFocusChangedEventHandler* self, IUIAutomationElement* sender)
{
	int pid = 0;
	BSTR name = NULL;
	CONTROLTYPEID type = 0;
	(void)self;
	if (sender && SUCCEEDED(IUIAutomationElement_get_CachedProcessId(sender, &pid)) && (DWORD)pid == provider_pid &&
		SUCCEEDED(IUIAutomationElement_get_CachedControlType(sender, &type)) &&
		SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name) {
		for (unsigned i = 0; i < TARGET_COUNT; ++i)
			if (!wcscmp(name, names[i]) && (i != QUERY || type == UIA_EditControlTypeId))
				InterlockedIncrement(&focus_count[i]);
	}
	SysFreeString(name);
	return S_OK;
}

static IUIAutomationFocusChangedEventHandlerVtbl focus_vtable = {focus_query, focus_ref, focus_ref, focus_changed};
static IUIAutomationFocusChangedEventHandler focus_sink = {&focus_vtable};

static LONG focus_events(int target)
{
	return InterlockedCompareExchange(&focus_count[target], 0, 0);
}

static LONG focus_delta(int target, LONG before)
{
	ULONGLONG deadline = GetTickCount64() + 1500;
	while (focus_events(target) == before && GetTickCount64() < deadline) Sleep(20);
	/* Leave time for a duplicate from the same transition to arrive. */
	Sleep(300);
	return focus_events(target) - before;
}

static IUIAutomationElement* find_element(IUIAutomation* client, IUIAutomationElement* host, int target)
{
	IUIAutomationCondition *named = NULL, *edit = NULL, *condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(names[target])};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &named));
	VariantClear(&value);
	if (target == QUERY) {
		value.vt = VT_I4;
		value.lVal = UIA_EditControlTypeId;
		HR(IUIAutomation_CreatePropertyCondition(client, UIA_ControlTypePropertyId, value, &edit));
		HR(IUIAutomation_CreateAndCondition(client, named, edit, &condition));
	}
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition ? condition : named, &element));
	if (condition) IUIAutomationCondition_Release(condition);
	if (edit) IUIAutomationCondition_Release(edit);
	IUIAutomationCondition_Release(named);
	return element;
}

static int focused(IUIAutomationElement* element)
{
	BOOL result = FALSE;
	return element && SUCCEEDED(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &result)) && result;
}

static int client_run(HWND hwnd, int query_only)
{
	IUIAutomation* client = NULL;
	IUIAutomationCacheRequest* cache = NULL;
	IUIAutomationElement *host = NULL, *edit, *query, *hidden, *reopened;
	IUIAutomationValuePattern* value = NULL;
	BSTR draft = SysAllocString(L"alpha"), text = NULL;
	BOOL same = FALSE;
	REQUIRE(draft && GetWindowThreadProcessId(hwnd, &provider_pid) && provider_pid != GetCurrentProcessId());
	printf("UIA client PID=%lu provider PID=%lu\n", GetCurrentProcessId(), provider_pid);
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, (UIA_HWND)hwnd, &host));
	REQUIRE(host);
	edit = find_element(client, host, EDITOR);
	REQUIRE(edit);
	int observable = 0;
	if (!query_only) {
		HR(IUIAutomation_CreateCacheRequest(client, &cache));
		HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
		HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
		HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ControlTypePropertyId));
		HR(IUIAutomation_AddFocusChangedEventHandler(client, cache, &focus_sink));
		printf("provider UiaClientsAreListening after global subscription: %lld\n",
			(long long)SendMessageW(hwnd, PROBE_LISTENING, 0, 0));
		LONG control_before = focus_events(CONTROL);
		REQUIRE(SendMessageW(hwnd, PROBE_FOCUS, 0, 0));
		LONG control_delta = focus_delta(CONTROL, control_before);
		LONG editor_before = focus_events(EDITOR);
		REQUIRE(SendMessageW(hwnd, PROBE_FOCUS, 1, 0));
		LONG editor_delta = focus_delta(EDITOR, editor_before);
		observable = control_delta > 0 && editor_delta > 0;
		printf("notification control: button=%ld editor=%ld (%s)\n", control_delta, editor_delta,
			observable ? "observable" : "inconclusive: control focus callbacks not delivered");
		if (observable) check("control transitions emit one callback each", control_delta == 1 && editor_delta == 1);
	}
	check("initial editor has focus", focused(edit));

	LONG before = focus_events(QUERY);
	REQUIRE(SendMessageW(hwnd, PROBE_KEY, 'F', XUI_MOD_CTRL));
	query = find_element(client, host, QUERY);
	check("Ctrl+F exposes the focused query", focused(query) && !focused(edit));
	if (query && SUCCEEDED(IUIAutomationElement_GetCurrentPatternAs(query, UIA_ValuePatternId,
		&IID_IUIAutomationValuePattern, (void**)&value)) && value) {
		check("query accepts an out-of-process Value.SetValue", SUCCEEDED(IUIAutomationValuePattern_SetValue(value, draft)));
		IUIAutomationValuePattern_Release(value);
	} else check("query exposes Value", 0);
	REQUIRE(SendMessageW(hwnd, PROBE_UPDATE, 0, 0));
	if (observable) check("open emits one query focus notification", focus_delta(QUERY, before) == 1);

	before = focus_events(EDITOR);
	REQUIRE(SendMessageW(hwnd, PROBE_KEY, XUI_KEY_ESCAPE, 0));
	hidden = find_element(client, host, QUERY);
	check("Escape hides the query from the remote tree", !hidden);
	check("Escape returns provider focus to the editor", focused(edit) && !focused(query));
	if (hidden) IUIAutomationElement_Release(hidden);
	if (observable) check("close emits one editor focus notification", focus_delta(EDITOR, before) == 1);

	before = focus_events(QUERY);
	REQUIRE(SendMessageW(hwnd, PROBE_KEY, 'F', XUI_MOD_CTRL));
	reopened = find_element(client, host, QUERY);
	check("reopen restores provider focus to the query", focused(reopened) && !focused(edit));
	if (query && reopened) HR(IUIAutomation_CompareElements(client, query, reopened, &same));
	check("reopen reuses the remote query identity", same);
	value = NULL;
	if (reopened && SUCCEEDED(IUIAutomationElement_GetCurrentPatternAs(reopened, UIA_ValuePatternId,
		&IID_IUIAutomationValuePattern, (void**)&value)) && value) {
		(void)IUIAutomationValuePattern_get_CurrentValue(value, &text);
		IUIAutomationValuePattern_Release(value);
	}
	check("reopen preserves the query value", text && !wcscmp(text, draft));
	if (observable) {
		check("reopen emits one query focus notification", focus_delta(QUERY, before) == 1);
		LONG total = focus_events(CONTROL) + focus_events(EDITOR) + focus_events(QUERY);
		for (unsigned i = 0; i < 8; ++i) REQUIRE(SendMessageW(hwnd, PROBE_UPDATE, 0, 0));
		Sleep(300);
		check("idle frames emit no duplicate focus notifications",
			total == focus_events(CONTROL) + focus_events(EDITOR) + focus_events(QUERY));
	}
	if (!query_only) printf("recorded focus callbacks: button=%ld editor=%ld query=%ld\n",
		focus_events(CONTROL), focus_events(EDITOR), focus_events(QUERY));
	printf("FIND remote UIA: %u checks, %u failures, focus notifications %s\n", checks, failures,
		query_only ? "not requested" : observable ? "checked" : "inconclusive");

	SysFreeString(text);
	SysFreeString(draft);
	if (cache) {
		HR(IUIAutomation_RemoveFocusChangedEventHandler(client, &focus_sink));
		IUIAutomationCacheRequest_Release(cache);
	}
	if (reopened) IUIAutomationElement_Release(reopened);
	if (query) IUIAutomationElement_Release(query);
	IUIAutomationElement_Release(edit);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return failures ? 1 : (observable || query_only) ? 0 : 3;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	int query_only = argc == 2 && !strcmp(argv[1], "--query-only");
	int offscreen = argc == 2 && !strcmp(argv[1], "--offscreen");
	if ((argc == 3 || (argc == 4 && !strcmp(argv[3], "--query-only"))) && !strcmp(argv[1], "--client"))
		return client_run((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), argc == 4);
	REQUIRE(argc == 1 || query_only || offscreen);
	wchar_t desktop_name[64], executable[MAX_PATH], command[MAX_PATH + 100];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	HDESK desktop = NULL;
	int x = 0, y = 0;
	if (offscreen) {
		REQUIRE(GetUserObjectInformationW(original, UOI_NAME, desktop_name, sizeof(desktop_name), NULL));
		x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
		y = GetSystemMetrics(SM_YVIRTUALSCREEN);
	} else {
		REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-FindReopen-%lu", GetCurrentProcessId()) > 0);
		desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
		REQUIRE(desktop && SetThreadDesktop(desktop));
	}
	printf("provider desktop mode: %s\n", offscreen ? "offscreen, non-activating" : "private desktop");
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	WNDCLASSW wc = {.lpfnWndProc = provider_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.FindReopen"};
	REQUIRE(RegisterClassW(&wc));
	HWND hwnd = CreateWindowExW(offscreen ? WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW : 0,
		wc.lpszClassName, L"Find remote UIA provider", WS_OVERLAPPEDWINDOW,
		x, y, 920, 700, NULL, NULL, wc.hInstance, NULL);
	RECT bounds;
	REQUIRE(hwnd && GetClientRect(hwnd, &bounds));

	xui_test_proxy_state_t proxy;
	xui_widget root;
	xui_font font;
	xui_code_find_scope scope;
	xui_code_edit_desc_t code = {.iSize = sizeof(code), .sText = "alpha beta alpha"};
	xui_button_desc_t button = {.iSize = sizeof(button), .sText = "Find audit control"};
	xuiTestProxyInit(&proxy);
	REQUIRE(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	REQUIRE(xuiSetLanguage(context, XUI_LANGUAGE_EN) == XUI_OK);
	REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0) == XUI_OK);
	REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK && xuiSetViewportSize(context, bounds.right, bounds.bottom) == XUI_OK);
	REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	REQUIRE(xuiCodeEditCreate(context, &editor, &code) == XUI_OK && xuiWidgetAddChild(root, editor) == XUI_OK);
	REQUIRE(xuiWidgetSetAccessibleName(editor, "Find audit editor") == XUI_OK &&
		xuiWidgetSetRect(editor, (xui_rect_t){20, 60, 800, 450}) == XUI_OK);
	REQUIRE(xuiCodeFindScopeCreate(&scope) == XUI_OK && xuiCodeEditSetFindScope(editor, scope) == XUI_OK);
	REQUIRE(xuiButtonCreate(context, &control, &button) == XUI_OK && xuiWidgetAddChild(root, control) == XUI_OK &&
		xuiWidgetSetRect(control, (xui_rect_t){20, 20, 180, 30}) == XUI_OK &&
		xuiWidgetSetAccessibleName(control, "Find audit control") == XUI_OK);
	REQUIRE(xuiLayout(context) == XUI_OK && xuiSetFocusWidget(context, editor) == XUI_OK);
	REQUIRE(xuiInternalNativeAccessibilityBind(context, hwnd, (xui_rect_t){0, 0, bounds.right, bounds.bottom}) == XUI_OK);
	if (offscreen) {
		RECT window;
		REQUIRE(SetWindowPos(hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW));
		REQUIRE(GetWindowRect(hwnd, &window) && window.left >= x && GetForegroundWindow() != hwnd);
	} else {
		ShowWindow(hwnd, SW_SHOW);
		SetActiveWindow(hwnd);
		SetFocus(hwnd);
	}
	frame();

	DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
	REQUIRE(length && length < COUNT(executable));
	REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu%ls", executable,
		(unsigned long long)(UINT_PTR)hwnd, query_only ? L" --query-only" : L"") > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
	PROCESS_INFORMATION child;
	REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	DWORD status = 2, wait;
	ULONGLONG start = GetTickCount64();
	while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
		REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
		if (GetTickCount64() - start >= 30000) {
			TerminateProcess(child.hProcess, 2);
			REQUIRE(0 && "remote UIA client timed out");
		}
		MSG msg;
		while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
	}
	REQUIRE(GetExitCodeProcess(child.hProcess, &status));
	CloseHandle(child.hProcess);
	if (offscreen) REQUIRE(GetForegroundWindow() != hwnd);
	xuiDestroy(context);
	xuiCodeFindScopeDestroy(scope);
	proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	DestroyWindow(hwnd);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	if (desktop) {
		SetThreadDesktop(original);
		CloseDesktop(desktop);
	}
	return (int)status;
}
