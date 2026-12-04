/* A separate UIA client observes a standalone Menu batch with a reentrant popup close. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <windowsx.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Menu batch line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "Menu batch line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { WIDTH = 440, HEIGHT = 280, BRANCH = 0, PIN, QUIET, FALLBACK, ROWS };
enum { START_PRESS = WM_APP + 1, APPLY_BATCH, REPEAT_BATCH, FINISH_PRESS, CHANGE_REPLACEMENT };
enum { SETTERS, NESTED_BATCH, REPLACE_ROWS };

static xui_context context;
static xui_widget owner, menu, child_menu;
static LPARAM child_point;
static int closes, commits, button_down, close_mode;

static void on_child_close(xui_widget popup, int open, void* user)
{
	(void)popup;
	(void)user;
	if (open) return;
	++closes;
	/* The callback must see the entire outer batch, not a per-row update. */
	CHECK(xuiMenuGetItemState(menu, BRANCH) == 0);
	CHECK(xuiMenuGetItemState(menu, PIN) == (XUI_MENU_ITEM_ENABLED | XUI_MENU_ITEM_CHECKED));
	CHECK(xuiMenuGetItemState(menu, QUIET) == (XUI_MENU_ITEM_ENABLED | XUI_MENU_ITEM_CHECKED));
	if (close_mode != SETTERS) {
		xui_menu_item_t rows[ROWS];
		for (int i = 0; i < ROWS; ++i) rows[i] = *xuiMenuGetItem(menu, i);
		if (close_mode == REPLACE_ROWS) rows[PIN].sText = "Replacement Pin";
		rows[PIN].iState |= XUI_MENU_ITEM_DEFAULT;
		rows[QUIET].iState &= ~XUI_MENU_ITEM_CHECKED;
		rows[FALLBACK].iState &= ~XUI_MENU_ITEM_ENABLED;
		OK(xuiMenuSetItems(menu, rows, ROWS));
	} else {
		OK(xuiMenuSetItemState(menu, PIN, XUI_MENU_ITEM_DEFAULT, XUI_MENU_ITEM_DEFAULT));
		OK(xuiMenuSetItemState(menu, QUIET, XUI_MENU_ITEM_CHECKED, 0));
		OK(xuiMenuSetItemState(menu, FALLBACK, XUI_MENU_ITEM_ENABLED, 0));
	}
}

static void on_select(xui_widget widget, int index, int value, void* user)
{
	(void)widget;
	(void)index;
	(void)value;
	(void)user;
	++commits;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case WM_LBUTTONDOWN:
	case WM_LBUTTONUP:
		if (message == WM_LBUTTONDOWN) {
			OK(xuiInputPointerDown(context, GET_X_LPARAM(lp), GET_Y_LPARAM(lp),
				XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
			++button_down;
		} else {
			OK(xuiInputPointerUp(context, GET_X_LPARAM(lp), GET_Y_LPARAM(lp), XUI_POINTER_BUTTON_LEFT, 0));
		}
		OK(xuiDispatchPendingEvents(context));
		return 0;
	case START_PRESS: {
		const xui_rect_t row = xuiMenuGetItemRect(child_menu, 0);
		const xui_rect_t world = xuiWidgetGetWorldRect(child_menu);
		CHECK(xuiMenuIsOpen(child_menu) && row.fW > 0 && row.fH > 0);
		child_point = MAKELPARAM((int)(world.fX + row.fX + row.fW / 2),
			(int)(world.fY + row.fY + row.fH / 2));
		SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, child_point);
		CHECK(button_down == 1 && xuiGetPointerCapture(context) == child_menu && xuiGetFocusWidget(context) == child_menu);
		/* Keep the Menu's own opening callback intact. */
		OK(xuiPopupSetChange(xuiMenuGetPopupWidget(child_menu), on_child_close, NULL));
		return 1;
	}
	case APPLY_BATCH:
	case REPEAT_BATCH: {
		xui_menu_item_t rows[ROWS];
		for (int i = 0; i < ROWS; ++i) rows[i] = *xuiMenuGetItem(menu, i);
		if (message == APPLY_BATCH) {
			CHECK(xuiGetPointerCapture(context) == child_menu);
			rows[BRANCH].iState = 0;
			rows[PIN].iState |= XUI_MENU_ITEM_CHECKED;
			rows[QUIET].iState |= XUI_MENU_ITEM_CHECKED;
		}
		OK(xuiMenuSetItems(menu, rows, ROWS));
		OK(xuiUpdate(context, 0));
		CHECK(closes == 1 && !xuiMenuIsOpen(child_menu) && xuiMenuIsOpen(menu));
		CHECK(!xuiGetPointerCapture(context) && xuiGetFocusWidget(context) == menu);
		CHECK(xuiMenuGetItemState(menu, BRANCH) == 0);
		CHECK(xuiMenuGetItemState(menu, PIN) == (XUI_MENU_ITEM_ENABLED | XUI_MENU_ITEM_CHECKED | XUI_MENU_ITEM_DEFAULT));
		CHECK(xuiMenuGetItemState(menu, QUIET) == XUI_MENU_ITEM_ENABLED);
		CHECK(xuiMenuGetItemState(menu, FALLBACK) == 0);
		return 1;
	}
	case FINISH_PRESS:
		SendMessageW(window, WM_LBUTTONUP, 0, child_point);
		CHECK(!commits && !xuiGetPointerCapture(context) && xuiMenuIsOpen(menu));
		return 1;
	case CHANGE_REPLACEMENT:
		CHECK(close_mode == REPLACE_ROWS && !strcmp(xuiMenuGetItem(menu, PIN)->sText, "Replacement Pin"));
		OK(xuiMenuSetItemState(menu, PIN, XUI_MENU_ITEM_CHECKED, 0));
		OK(xuiUpdate(context, 0));
		return 1;
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
}

typedef struct sink_t {
	IUIAutomationPropertyChangedEventHandler handler;
	LONG refs, count, last, bad_reads;
	PROPERTYID property;
} sink_t;

static ULONG STDMETHODCALLTYPE sink_addref(IUIAutomationPropertyChangedEventHandler* handler)
{ return (ULONG)InterlockedIncrement(&((sink_t*)handler)->refs); }

static ULONG STDMETHODCALLTYPE sink_release(IUIAutomationPropertyChangedEventHandler* handler)
{ return (ULONG)InterlockedDecrement(&((sink_t*)handler)->refs); }

static HRESULT STDMETHODCALLTYPE sink_query(IUIAutomationPropertyChangedEventHandler* handler, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationPropertyChangedEventHandler))
		return E_NOINTERFACE;
	*out = handler;
	sink_addref(handler);
	return S_OK;
}

static int property_state(PROPERTYID property, const VARIANT* value)
{
	if (property == UIA_IsEnabledPropertyId && value->vt == VT_BOOL) return value->boolVal == VARIANT_TRUE;
	if (property == UIA_ToggleToggleStatePropertyId && value->vt == VT_I4) return value->lVal;
	return -1;
}

static HRESULT STDMETHODCALLTYPE sink_changed(IUIAutomationPropertyChangedEventHandler* handler,
	IUIAutomationElement* sender, PROPERTYID property, VARIANT value)
{
	sink_t* sink = (sink_t*)handler;
	const int state = property_state(property, &value);
	VARIANT current = {0};
	/* Read back through the provider from the notification. Delivery order across elements is not assumed. */
	if (property != sink->property || state < 0 ||
	    FAILED(IUIAutomationElement_GetCurrentPropertyValue(sender, property, &current)) ||
	    property_state(property, &current) != state) InterlockedIncrement(&sink->bad_reads);
	VariantClear(&current);
	InterlockedExchange(&sink->last, state);
	InterlockedIncrement(&sink->count);
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl sink_vtbl = {sink_query, sink_addref, sink_release, sink_changed};

static LONG read_long(LONG* value) { return InterlockedCompareExchange(value, 0, 0); }

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* parent, enum TreeScope scope, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, scope, condition, &result));
	IUIAutomationCondition_Release(condition);
	if (!result) fwprintf(stderr, L"Menu batch: missing UIA element %ls\n", name);
	CHECK(result != NULL);
	return result;
}

static int run_client(HWND window, int replaced)
{
	static const wchar_t* names[] = {L"Settings", L"Pin", L"Quiet", L"Fallback"};
	static sink_t sinks[] = {
		{.handler = {&sink_vtbl}, .refs = 1, .last = -1, .property = UIA_IsEnabledPropertyId},
		{.handler = {&sink_vtbl}, .refs = 1, .last = -1, .property = UIA_IsEnabledPropertyId},
		{.handler = {&sink_vtbl}, .refs = 1, .last = -1, .property = UIA_ToggleToggleStatePropertyId},
		{.handler = {&sink_vtbl}, .refs = 1, .last = -1, .property = UIA_ToggleToggleStatePropertyId},
	};
	static sink_t replacement = {
		.handler = {&sink_vtbl}, .refs = 1, .last = -1, .property = UIA_ToggleToggleStatePropertyId
	};
	const int indices[] = {BRANCH, FALLBACK, PIN, QUIET};
	DWORD provider_pid = 0;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *popup, *rows[ROWS], *fresh[ROWS];
	IUIAutomationExpandCollapsePattern* branch = NULL;
	IUIAutomationTogglePattern *pin = NULL, *quiet = NULL;
	enum ExpandCollapseState expansion;
	enum ToggleState pin_state, quiet_state;
	BOOL branch_enabled, fallback_enabled;

	CHECK(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
	printf("Menu batch: provider PID=%lu, client PID=%lu\n", provider_pid, GetCurrentProcessId());
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	popup = find(client, host, TreeScope_Descendants, L"Standalone audit menu");
	for (int i = 0; i < ROWS; ++i) rows[i] = find(client, popup, TreeScope_Children, names[i]);
	HR(IUIAutomationElement_GetCurrentPatternAs(rows[BRANCH], UIA_ExpandCollapsePatternId,
		&IID_IUIAutomationExpandCollapsePattern, (void**)&branch));
	HR(IUIAutomationElement_GetCurrentPatternAs(rows[PIN], UIA_TogglePatternId,
		&IID_IUIAutomationTogglePattern, (void**)&pin));
	HR(IUIAutomationElement_GetCurrentPatternAs(rows[QUIET], UIA_TogglePatternId,
		&IID_IUIAutomationTogglePattern, (void**)&quiet));
	CHECK(branch && pin && quiet);
	HR(IUIAutomationExpandCollapsePattern_Expand(branch));
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(branch, &expansion));
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(pin, &pin_state));
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(quiet, &quiet_state));
	HR(IUIAutomationElement_get_CurrentIsEnabled(rows[BRANCH], &branch_enabled));
	HR(IUIAutomationElement_get_CurrentIsEnabled(rows[FALLBACK], &fallback_enabled));
	CHECK(expansion == ExpandCollapseState_Expanded && pin_state == ToggleState_Off && quiet_state == ToggleState_Off &&
		branch_enabled && fallback_enabled);
	for (size_t i = 0; i < COUNT(sinks); ++i)
		HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, rows[indices[i]], TreeScope_Element,
			NULL, &sinks[i].handler, &sinks[i].property, 1));

	CHECK(SendMessageW(window, START_PRESS, 0, 0) == 1);
	CHECK(SendMessageW(window, APPLY_BATCH, 0, 0) == 1);
	for (int i = 0; i < ROWS; ++i) {
		BOOL same = FALSE;
		fresh[i] = find(client, popup, TreeScope_Children, replaced && i == PIN ? L"Replacement Pin" : names[i]);
		HR(IUIAutomation_CompareElements(client, rows[i], fresh[i], &same));
		CHECK(same == !replaced);
		if (replaced) {
			RECT bounds;
			CHECK(IUIAutomationElement_get_CurrentBoundingRectangle(rows[i], &bounds) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		}
	}
	if (replaced) {
		IUIAutomationTogglePattern_Release(pin);
		IUIAutomationTogglePattern_Release(quiet);
		pin = quiet = NULL;
		HR(IUIAutomationElement_GetCurrentPatternAs(fresh[PIN], UIA_TogglePatternId,
			&IID_IUIAutomationTogglePattern, (void**)&pin));
		HR(IUIAutomationElement_GetCurrentPatternAs(fresh[QUIET], UIA_TogglePatternId,
			&IID_IUIAutomationTogglePattern, (void**)&quiet));
		CHECK(pin && quiet);
	}
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(pin, &pin_state));
	HR(IUIAutomationTogglePattern_get_CurrentToggleState(quiet, &quiet_state));
	HR(IUIAutomationElement_get_CurrentIsEnabled(fresh[BRANCH], &branch_enabled));
	HR(IUIAutomationElement_get_CurrentIsEnabled(fresh[FALLBACK], &fallback_enabled));
	CHECK(pin_state == ToggleState_On && quiet_state == ToggleState_Off && !branch_enabled && !fallback_enabled);
	CHECK(SendMessageW(window, FINISH_PRESS, 0, 0) == 1);
	CHECK(SendMessageW(window, REPEAT_BATCH, 0, 0) == 1);
	if (replaced) {
		HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, fresh[PIN], TreeScope_Element,
			NULL, &replacement.handler, &replacement.property, 1));
		CHECK(SendMessageW(window, CHANGE_REPLACEMENT, 0, 0) == 1);
		HR(IUIAutomationTogglePattern_get_CurrentToggleState(pin, &pin_state));
		CHECK(pin_state == ToggleState_Off);
	}
	/* Allow asynchronous property delivery, including any spurious repeats. */
	const ULONGLONG start = GetTickCount64();
	while ((replaced ? !read_long(&replacement.count) :
		(!read_long(&sinks[0].count) || !read_long(&sinks[1].count) || !read_long(&sinks[2].count))) &&
		GetTickCount64() - start < 1500) Sleep(10);
	Sleep(200);
	const LONG branch_events = read_long(&sinks[0].count), fallback_events = read_long(&sinks[1].count);
	const LONG pin_toggle_events = read_long(&sinks[2].count), quiet_events = read_long(&sinks[3].count);
	const int counts_ok = replaced ?
		!branch_events && !fallback_events && !pin_toggle_events && !quiet_events &&
			read_long(&replacement.count) == 1 && read_long(&replacement.last) == ToggleState_Off :
		branch_events == 1 && read_long(&sinks[0].last) == 0 &&
		fallback_events == 1 && read_long(&sinks[1].last) == 0 &&
		pin_toggle_events == 1 && read_long(&sinks[2].last) == ToggleState_On && quiet_events == 0;
	LONG bad_reads = read_long(&replacement.bad_reads);
	for (size_t i = 0; i < COUNT(sinks); ++i) bad_reads += read_long(&sinks[i].bad_reads);
	printf("Menu batch: final values, 4 %s rows, capture release and stale mouse-up OK\n"
		"Menu batch UIA events: branch enabled=%ld, fallback enabled=%ld, pin toggle=%ld, reverted toggle=%ld; inconsistent sink reads=%ld\n",
		replaced ? "retired" : "retained", branch_events, fallback_events, pin_toggle_events, quiet_events, bad_reads);
	if (replaced) {
		printf("Menu batch UIA events on the replacement generation: pin toggle=%ld\n", read_long(&replacement.count));
		HR(IUIAutomation_RemovePropertyChangedEventHandler(client, fresh[PIN], &replacement.handler));
	}
	for (size_t i = 0; i < COUNT(sinks); ++i)
		HR(IUIAutomation_RemovePropertyChangedEventHandler(client, rows[indices[i]], &sinks[i].handler));
	IUIAutomationTogglePattern_Release(quiet);
	IUIAutomationTogglePattern_Release(pin);
	IUIAutomationExpandCollapsePattern_Release(branch);
	for (int i = 0; i < ROWS; ++i) {
		IUIAutomationElement_Release(fresh[i]);
		IUIAutomationElement_Release(rows[i]);
	}
	IUIAutomationElement_Release(popup);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return !counts_ok || bad_reads != 0;
}

int main(int argc, char** argv)
{
	if (argc >= 3 && !strcmp(argv[1], "--client")) {
		CHECK(argc == 3 || (argc == 4 && !strcmp(argv[3], "--replace-in-close")));
		return run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), argc == 4);
	}
	if (argc == 2 && !strcmp(argv[1], "--nested-batch")) close_mode = NESTED_BATCH;
	else if (argc == 2 && !strcmp(argv[1], "--replace-in-close")) close_mode = REPLACE_ROWS;
	else CHECK(argc == 1);
	printf("Menu batch close callback: %s\n", close_mode == REPLACE_ROWS ? "structural replacement" :
		close_mode == NESTED_BATCH ? "nested batch" : "single-item setters");
	fflush(stdout);

	wchar_t desktop_name[64], exe[MAX_PATH], command[MAX_PATH + 96];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	CHECK(swprintf(desktop_name, COUNT(desktop_name), L"XUI-Menu-Batch-%lu", GetCurrentProcessId()) > 0);
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	const WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.Menu.Batch.State"};
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"Menu batch host", WS_POPUP,
		0, 0, WIDTH, HEIGHT, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);

	xui_test_proxy_state_t proxy;
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiInputViewport(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &owner));
	OK(xuiWidgetSetRect(owner, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	OK(xuiWidgetSetFocusable(owner, 1));
	OK(xuiSetRootWidget(context, owner));
	OK(xuiSetFocusWidget(context, owner));
	OK(xuiMenuCreate(context, &menu, NULL));
	OK(xuiWidgetSetAccessibleName(menu, "Standalone audit menu"));
	OK(xuiMenuSetSelect(menu, on_select, NULL));
	OK(xuiMenuCreate(context, &child_menu, NULL));
	const xui_menu_item_t child = {.sText = "Child command", .iState = XUI_MENU_ITEM_ENABLED};
	const xui_menu_item_t rows[] = {
		{.sText = "Settings", .iType = XUI_MENU_ITEM_SUBMENU, .iState = XUI_MENU_ITEM_ENABLED, .pSubmenu = child_menu},
		{.sText = "Pin", .iType = XUI_MENU_ITEM_CHECK, .iState = XUI_MENU_ITEM_ENABLED},
		{.sText = "Quiet", .iType = XUI_MENU_ITEM_CHECK, .iState = XUI_MENU_ITEM_ENABLED},
		{.sText = "Fallback", .iState = XUI_MENU_ITEM_ENABLED},
	};
	OK(xuiMenuSetItems(menu, rows, ROWS));
	OK(xuiMenuSetItems(child_menu, &child, 1));
	OK(xuiMenuSetSelect(child_menu, on_select, NULL));
	OK(xuiMenuOpenAt(menu, owner, 40, 50));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	ShowWindow(window, SW_SHOWNOACTIVATE);
	CHECK(IsWindowVisible(window));

	DWORD length = GetModuleFileNameW(NULL, exe, COUNT(exe));
	CHECK(length && length < COUNT(exe));
	CHECK(swprintf(command, COUNT(command), L"\"%ls\" --client %llu%ls", exe, (unsigned long long)(UINT_PTR)window,
		close_mode == REPLACE_ROWS ? L" --replace-in-close" : L"") > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
	PROCESS_INFORMATION process;
	CHECK(CreateProcessW(exe, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &process));
	CloseHandle(process.hThread);
	const ULONGLONG start = GetTickCount64();
	DWORD wait, code;
	while ((wait = MsgWaitForMultipleObjects(1, &process.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
		if (GetTickCount64() - start > 20000 || (wait != WAIT_TIMEOUT && wait != WAIT_OBJECT_0 + 1)) {
			TerminateProcess(process.hProcess, 2);
			CHECK(0 && "cross-process UIA client timed out or wait failed");
		}
		MSG message;
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeProcess(process.hProcess, &code));
	CloseHandle(process.hProcess);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	CHECK(SetThreadDesktop(original) && CloseDesktop(desktop));
	return (int)code;
}
