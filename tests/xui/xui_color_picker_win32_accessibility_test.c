#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "ColorPicker UIA line %d: %s\n", __LINE__, #expr); ExitProcess(1); } } while (0)
#define HR(expr) do { HRESULT hr = (expr); if (FAILED(hr)) { fprintf(stderr, "ColorPicker UIA line %d: %08lx (%s)\n", __LINE__, (unsigned long)hr, #expr); ExitProcess(1); } } while (0)

enum { AUDIT_SYNC = WM_APP + 1, AUDIT_COLOR, AUDIT_KEY, AUDIT_NO_ALPHA, AUDIT_PALETTE, AUDIT_DRAFT };
enum { AUDIT_CORE, PALETTE_DIRECT, PALETTE_CALLBACK };
static xui_context context;
static xui_widget picker;
static const uint32_t initial_palette[] = {0x11223344u, 0x88776655u};
static const uint32_t replacement_palette[] = {0xaabbccddu, 0x88776655u};

static void replace_palette_on_change(xui_widget widget, uint32_t color, void* user)
{
	(void)color;
	(void)user;
	CHECK(xuiColorPickerSetPalette(widget, replacement_palette, 2) == XUI_OK);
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
	check_value(hex_value, L"#FF000080");
	check_value(red_value, L"255");
	HR(IUIAutomationRangeValuePattern_SetValue(hue_value, 120));
	HR(IUIAutomationRangeValuePattern_get_CurrentValue(hue_value, &number));
	CHECK(number > 119.9 && number < 120.1);
	SendMessageW(window, AUDIT_COLOR, 0x00ff0080u, 1);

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

static void run_scenario(const WNDCLASSW* wc, int scenario)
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
	started = GetTickCount();
	args = (client_args_t){.window = window, .scenario = scenario};
	thread = CreateThread(NULL, 0, client_thread, &args, 0, NULL);
	CHECK(thread != NULL);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		CHECK(GetTickCount() - started < 20000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result) && result == 0);
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
}

int main(int argc, char** argv)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.ColorPicker.UIA.Probe"};
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	WCHAR name[64];
	int first = AUDIT_CORE, last = PALETTE_CALLBACK;

	CHECK(argc <= 2);
	if (argc == 2) {
		if (strcmp(argv[1], "--palette-direct") == 0) first = last = PALETTE_DIRECT;
		else if (strcmp(argv[1], "--palette-callback") == 0) first = last = PALETTE_CALLBACK;
		else CHECK(0);
	}
	swprintf(name, 64, L"XUI-ColorPicker-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	for (int scenario = first; scenario <= last; ++scenario) run_scenario(&wc, scenario);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	puts("ColorPicker Win32 UIA passed");
	return 0;
}
