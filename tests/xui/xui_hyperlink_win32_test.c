/* Exercise the system UIA client through the regular XGE input pump. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xge.h"
#include "xui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static LONG checks;
#define REQUIRE(expr) do { \
	if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ExitProcess(1); } \
} while (0)
#define CHECK(expr) do { InterlockedIncrement(&checks); REQUIRE(expr); } while (0)
#define HR(expr) do { \
	HRESULT hr_ = (expr); \
	if (FAILED(hr_)) fprintf(stderr, "UIA HRESULT: %08lx\n", (unsigned long)hr_); \
	CHECK(SUCCEEDED(hr_)); \
} while (0)

enum { WIDTH = 320, HEIGHT = 160, DISABLE = 1, RESTORE, RETIRE };
typedef struct probe_t {
	HWND window;
	HANDLE worker, ready;
	LONG command, done, clicks;
	int cancels, keyboard_failures;
	DWORD started;
	xui_context context;

	xui_font font;
	xui_surface target;
	xui_widget host, link;
} probe_t;

static void request(probe_t* p, LONG command)
{
	CHECK(InterlockedExchange(&p->command, command) == 0);
	CHECK(WaitForSingleObject(p->ready, 10000) == WAIT_OBJECT_0);
}

static void name_is(IUIAutomationElement* link, const wchar_t* expected)
{
	BSTR name = NULL;
	HR(IUIAutomationElement_get_CurrentName(link, &name));
	CHECK(name && wcscmp(name, expected) == 0);
	SysFreeString(name);
}

static DWORD WINAPI client(void* user)
{
	probe_t* p = user;
	IUIAutomation* automation = NULL;
	IUIAutomationElement *window = NULL, *link = NULL;
	IUIAutomationCondition* condition = NULL;
	IUIAutomationInvokePattern* invoke = NULL;
	IUnknown* toggle = NULL;
	VARIANT role = {.vt = VT_I4, .lVal = UIA_HyperlinkControlTypeId};
	RECT bounds = {0};
	BOOL value = FALSE;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&automation));
	HR(IUIAutomation_ElementFromHandle(automation, p->window, &window));
	HR(IUIAutomation_CreatePropertyCondition(automation, UIA_ControlTypePropertyId, role, &condition));
	HR(IUIAutomationElement_FindFirst(window, TreeScope_Descendants, condition, &link));
	CHECK(link != NULL);
	name_is(link, L"\x05d0\x05d1-42");
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(link, &bounds));
	CHECK(bounds.right > bounds.left && bounds.bottom > bounds.top);
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(link, &value));
	CHECK(value);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(link, &value));
	CHECK(value);
	HR(IUIAutomationElement_GetCurrentPattern(link, UIA_TogglePatternId, &toggle));
	CHECK(toggle == NULL);
	HR(IUIAutomationElement_GetCurrentPattern(link, UIA_InvokePatternId, (IUnknown**)&invoke));
	CHECK(invoke != NULL);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	CHECK(InterlockedCompareExchange(&p->clicks, 0, 0) == 1);
	request(p, DISABLE);
	HR(IUIAutomationElement_get_CurrentIsEnabled(link, &value));
	CHECK(!value);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	CHECK(InterlockedCompareExchange(&p->clicks, 0, 0) == 1);
	request(p, RESTORE);
	name_is(link, L"Open settings");
	HR(IUIAutomationElement_get_CurrentIsEnabled(link, &value));
	CHECK(value);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	CHECK(InterlockedCompareExchange(&p->clicks, 0, 0) == 2);
	request(p, RETIRE);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(InterlockedCompareExchange(&p->clicks, 0, 0) == 2);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationCondition_Release(condition);
	IUIAutomationElement_Release(link);
	IUIAutomationElement_Release(window);
	IUIAutomation_Release(automation);
	CoUninitialize();
	InterlockedExchange(&p->done, 1);
	return 0;
}

static void clicked(xui_widget link, void* user)
{
	probe_t* p = user;
	REQUIRE(link == p->link && GetWindowThreadProcessId(p->window, NULL) == GetCurrentThreadId());
	InterlockedIncrement(&p->clicks);
}

static void cancelled(xui_widget host, void* user)
{
	probe_t* p = user;
	CHECK(host == p->host);
	++p->cancels;
}

static void setup(probe_t* p)
{
	char fonts[MAX_PATH];
	UINT path_length = GetWindowsDirectoryA(fonts, sizeof(fonts));
	xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_hyperlink_desc_t link = {.iSize = sizeof(link), .sText = "\xd7\x90\xd7\x91-42",
		.iTextFlags = XUI_TEXT_RTL, .iTextColor = XUI_COLOR_RGBA(240, 30, 40, 255), .bUnderline = 1};
	p->window = (HWND)xgePlatformNativeHandle();
	CHECK(p->window && IsWindow(p->window));
	ShowWindow(p->window, SW_HIDE);
	SetFocus(p->window);
	CHECK(GetFocus() == p->window);
	CHECK(!IsWindowVisible(p->window));
	CHECK(path_length > 0 && path_length + sizeof("\\Fonts\\segoeui.ttf") < sizeof(fonts));
	strcat(fonts, "\\Fonts\\segoeui.ttf");
	CHECK(xuiCreate(&p->context) == XUI_OK);
	CHECK(xuiContextXgeLoadFont(p->context, &p->font, fonts, 18, XUI_FONT_FORMAT_TTF) == XUI_OK);
	CHECK(xuiSetDefaultFont(p->context, p->font) == XUI_OK && xuiSetViewportSize(p->context, WIDTH, HEIGHT) == XUI_OK);
	CHECK(xuiWidgetCreate(p->context, &p->host) == XUI_OK && xuiSetRootWidget(p->context, p->host) == XUI_OK);
	CHECK(xuiWidgetSetRect(p->host, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
	CHECK(xuiWidgetSetCancelAction(p->host, cancelled, p) == XUI_OK);
	CHECK(xuiHyperlinkCreate(p->context, &p->link, &link) == XUI_OK);
	CHECK(xuiWidgetSetRect(p->link, (xui_rect_t){20, 18, 200, 92}) == XUI_OK && xuiWidgetAddChild(p->host, p->link) == XUI_OK);
	CHECK(xuiWidgetSetPadding(p->link, (xui_thickness_t){8, 6, 8, 6}) == XUI_OK);
	CHECK(xuiHyperlinkSetClick(p->link, clicked, p) == XUI_OK);
	CHECK(xuiSetFocusWidget(p->context, p->link) == XUI_OK);
	CHECK(xuiSurfaceCreate(p->context, &p->target, &surface) == XUI_OK);
}

static void render_check(probe_t* p)
{
	const float dpis[] = {1, 1.25f, 1.5f, 2};
	unsigned char* rgba = malloc(WIDTH * HEIGHT * 4);
	CHECK(rgba != NULL);
	for (size_t i = 0; i < sizeof(dpis) / sizeof(*dpis); ++i) {
		unsigned ink = 0, outside = 0;
		const xui_rect_i_t damage = {0, 0, WIDTH, HEIGHT};
		CHECK(xuiSetVirtualDpi(p->context, dpis[i]) == XUI_OK && xuiLayout(p->context) == XUI_OK);
		CHECK(xuiSurfaceClear(p->target, XUI_COLOR_RGBA(0, 0, 0, 255)) == XUI_OK);
		CHECK(xuiRender(p->context, p->target, &damage, 1) == XUI_OK);
		CHECK(xuiSurfaceReadRGBA(p->target, rgba, WIDTH * 4) == XUI_OK);
		for (int y = 0; y < HEIGHT; ++y) for (int x = 0; x < WIDTH; ++x) {
			const unsigned char* px = rgba + 4 * (y * WIDTH + x);
			if (px[0] < 120 || px[0] <= px[1] * 2 || px[0] <= px[2] * 2) continue;
			++ink;
			if (x < 28 || x >= 212 || y < 24 || y >= 104) ++outside;
		}
		CHECK(ink > 50 && outside == 0);
		printf("Win32 %.0f%%: %u red RTL text pixels, %u outside content\n", dpis[i] * 100, ink, outside);
	}
	free(rgba);
}

static void send_key(probe_t* p, UINT message, WPARAM key, int previous)
{
	const UINT scan = MapVirtualKeyW((UINT)key, MAPVK_VK_TO_VSC);
	CHECK(scan != 0);
	const LPARAM state = (LPARAM)(1u | (scan << 16) | (previous ? 1u << 30 : 0) |
		(message == WM_KEYUP ? 1u << 31 : 0));
	SendMessageW(p->window, message, key, state);
	CHECK(xuiPumpInput(p->context) == XUI_OK);
}

static void keyboard_check(probe_t* p)
{
	send_key(p, WM_KEYDOWN, VK_SPACE, 0);
	CHECK((xuiHyperlinkGetState(p->link) & XUI_WIDGET_STATE_ACTIVE) && p->clicks == 0);
	send_key(p, WM_KEYDOWN, VK_ESCAPE, 0);
	CHECK(p->cancels == 1 && xuiGetFocusWidget(p->context) == p->link);
	p->keyboard_failures += (xuiHyperlinkGetState(p->link) & XUI_WIDGET_STATE_ACTIVE) != 0;
	send_key(p, WM_KEYDOWN, VK_SPACE, 1);
	p->keyboard_failures += (xuiHyperlinkGetState(p->link) & XUI_WIDGET_STATE_ACTIVE) != 0;
	send_key(p, WM_KEYUP, VK_SPACE, 1);
	p->keyboard_failures += p->clicks != 0;
	send_key(p, WM_KEYUP, VK_ESCAPE, 1);
	printf("Win32 keyboard: 5 window messages, %d Escape/Space failures (unexpected clicks: %ld)\n",
		p->keyboard_failures, p->clicks);
	/* UIA starts with an independent callback count on both DLLs. */
	InterlockedExchange(&p->clicks, 0);
}

static int frame(void* user)
{
	probe_t* p = user;
	REQUIRE(GetTickCount() - p->started < 30000);
	if (!p->context) setup(p);
	REQUIRE(xgeBegin() == XGE_OK);
	REQUIRE(xuiPumpInput(p->context) == XUI_OK);
	if (!p->worker) {
		render_check(p);
		keyboard_check(p);
	}
	LONG command = InterlockedExchange(&p->command, 0);
	if (command == DISABLE) CHECK(xuiWidgetSetEnabled(p->host, 0) == XUI_OK);
	if (command == RESTORE) CHECK(xuiWidgetSetEnabled(p->host, 1) == XUI_OK && xuiHyperlinkSetText(p->link, "Open settings") == XUI_OK);
	if (command == RETIRE) CHECK(xuiWidgetDestroyChecked(p->link) == XUI_OK && xuiWidgetGetChildCount(p->host) == 0);
	if (command) CHECK(xuiDispatchPendingEvents(p->context) == XUI_OK && SetEvent(p->ready));
	REQUIRE(xgeEnd() == XGE_OK);
	if (!p->worker) { p->worker = CreateThread(NULL, 0, client, p, 0, NULL); CHECK(p->worker); }
	if (InterlockedCompareExchange(&p->done, 0, 0)) xgeQuit();
	return XGE_OK;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, ARRAYSIZE(name), L"XUI-Hyperlink-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop && SetThreadDesktop(desktop));
	probe_t p = {.started = GetTickCount()};
	xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .sTitle = "Hyperlink Win32 audit",
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	p.ready = CreateEventW(NULL, FALSE, FALSE, NULL);
	CHECK(p.ready && xgeInit(&desc) == XGE_OK);
	CHECK(xgeRun(frame, &p) == XGE_OK);
	CHECK(p.worker && WaitForSingleObject(p.worker, 10000) == WAIT_OBJECT_0);
	CloseHandle(p.worker);
	CloseHandle(p.ready);
	xuiSurfaceReleaseChecked(p.target);
	xuiDestroy(p.context);
	xuiFontReleaseChecked(p.font);
	xgeUnit();
	if (SetThreadDesktop(original)) CloseDesktop(desktop);
	printf("Win32: %ld required checks, 2 UIA invokes, stale Invoke rejected; 4 RGBA reads, %d pixels inspected\n",
		InterlockedCompareExchange(&checks, 0, 0), 4 * WIDTH * HEIGHT);
	return p.keyboard_failures != 0;
}
