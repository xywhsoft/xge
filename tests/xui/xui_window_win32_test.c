#include "xge.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 480, HEIGHT = 320 };

typedef struct window_fixture_t {
	HWND host, other;
	xui_context context;
	xui_widget window;
	int closes;
} window_fixture_t;

static int checks, failures, ran;

#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "Window Win32 line %d: %s\n", __LINE__, #expr); } } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)

static void pump(window_fixture_t* f)
{
	OK(xuiProxyXgePumpInput(f->context));
	OK(xuiDispatchPendingEvents(f->context));
}

static void key(window_fixture_t* f, UINT msg, UINT vk, LPARAM bits)
{
	SendMessageW(f->host, msg, vk, bits);
	pump(f);
}

static void mouse(window_fixture_t* f, UINT msg, WPARAM buttons, POINT at)
{
	SendMessageW(f->host, msg, buttons, MAKELPARAM(at.x, at.y));
	pump(f);
}

static POINT center(xui_widget widget)
{
	xui_rect_t rect = xuiWidgetGetWorldRect(widget);
	CHECK(rect.fW > 0 && rect.fH > 0);
	return (POINT){rect.fX + rect.fW / 2, rect.fY + rect.fH / 2};
}

static int same_rect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static void closed(xui_widget widget, void* user)
{
	window_fixture_t* f = user;
	CHECK(widget == f->window && !xuiWindowIsOpen(widget) && !xuiWidgetGetEffectiveVisible(widget));
	++f->closes;
}

static void caption_capture(window_fixture_t* f, xui_widget button, int part)
{
	POINT at = center(button);
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, at);
	CHECK(GetCapture() == f->host && xuiGetPointerCapture(f->context) == button);
	CHECK(xuiWindowGetActivePart(f->window) == part);
	xui_widget focus = xuiGetFocusWidget(f->context);
	CHECK(focus != NULL);
	SetCapture(f->other);
	CHECK(GetCapture() == f->other && GetFocus() == f->host);
	pump(f);
	CHECK(xuiGetPointerCapture(f->context) == NULL && xuiWindowGetActivePart(f->window) == XUI_WINDOW_PART_NONE);
	CHECK(xuiGetFocusWidget(f->context) == focus && xuiWindowIsActive(f->window));
	CHECK(ReleaseCapture());
	mouse(f, WM_LBUTTONUP, 0, at);
	CHECK(xuiWindowIsOpen(f->window) && !xuiWindowIsMaximized(f->window) && f->closes == 0);
}

static void click(window_fixture_t* f, xui_widget button)
{
	POINT at = center(button);
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, at);
	CHECK(GetCapture() == f->host && xuiGetPointerCapture(f->context) == button);
	mouse(f, WM_LBUTTONUP, 0, at);
	CHECK(GetCapture() == NULL && xuiGetPointerCapture(f->context) == NULL);
	CHECK(xuiWindowGetActivePart(f->window) == XUI_WINDOW_PART_NONE);
}

static void keyboard(window_fixture_t* f, xui_widget child, xui_rect_t restored)
{
	POINT title = {restored.fX + 45, restored.fY + 15};
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, title);
	mouse(f, WM_MOUSEMOVE, MK_LBUTTON, ((POINT){title.x + 35, title.y + 20}));
	CHECK(xuiGetPointerCapture(f->context) == f->window);
	key(f, WM_KEYDOWN, VK_ESCAPE, 0x00010001);
	key(f, WM_KEYUP, VK_ESCAPE, 0xc0010001);
	CHECK(xuiGetPointerCapture(f->context) == NULL);
	mouse(f, WM_LBUTTONUP, 0, ((POINT){title.x + 35, title.y + 20}));
	CHECK(same_rect(xuiWidgetGetRect(f->window), restored));

	OK(xuiWindowSetShowClose(f->window, 0));
	OK(xuiLayout(f->context));
	CHECK(!xuiWidgetGetEffectiveVisible(xuiWindowGetCloseButtonWidget(f->window)));
	key(f, WM_KEYDOWN, VK_TAB, 0x000f0001);
	key(f, WM_KEYUP, VK_TAB, 0xc00f0001);
	CHECK(xuiGetFocusWidget(f->context) == child);

	BYTE saved[256], state[256];
	if (!GetKeyboardState(saved)) { CHECK(0); return; }
	for (int i = 0; i < 256; ++i) state[i] = saved[i];
	state[VK_MENU] = state[VK_LMENU] = 0x80;
	if (!SetKeyboardState(state)) { CHECK(0); return; }
	key(f, WM_SYSKEYDOWN, VK_F4, 0x203e0001);
	key(f, WM_SYSKEYUP, VK_F4, 0xe03e0001);
	CHECK(xuiGetFocusWidget(f->context) == child && xuiWindowIsOpen(f->window) && f->closes == 0);
	OK(xuiWindowSetShowClose(f->window, 1));
	key(f, WM_SYSKEYDOWN, VK_F4, 0x203e0001);
	key(f, WM_SYSKEYUP, VK_F4, 0xe03e0001);
	CHECK(!xuiWindowIsOpen(f->window) && f->closes == 1);
	CHECK(SetKeyboardState(saved));
}

static int frame(void* user)
{
	(void)user;
	window_fixture_t f = {0};
	xui_test_proxy_state_t proxy;
	xui_widget root = NULL, child = NULL;
	const xui_rect_t rect = {60, 60, 280, 190};
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};

	ran = 1;
	f.host = (HWND)xgePlatformNativeHandle();
	f.other = CreateWindowW(L"STATIC", L"Capture owner", WS_POPUP, 0, 0, 32, 32,
		NULL, NULL, GetModuleHandleW(NULL), NULL);
	CHECK(f.host && f.other);
	if (failures) goto done;
	SetFocus(f.host);
	CHECK(GetFocus() == f.host);
	xuiTestProxyInit(&proxy);
	OK(xuiCreateEx(&desc, &f.context));
	OK(xuiSetProxy(f.context, &proxy.tProxy));
	OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(f.context, &root));
	OK(xuiSetRootWidget(f.context, root));
	OK(xuiWindowCreate(f.context, &f.window, NULL));
	OK(xuiWidgetSetRect(f.window, rect));
	OK(xuiWindowSetShowMaximize(f.window, 1));
	OK(xuiWindowSetClose(f.window, closed, &f));
	OK(xuiWidgetCreate(f.context, &child));
	OK(xuiWidgetSetFocusable(child, 1));
	OK(xuiWidgetSetTabStop(child, 1));
	OK(xuiWindowAddChild(f.window, child));
	OK(xuiLayout(f.context));
	pump(&f);
	if (failures) goto done;

	xui_widget maximize = xuiWindowGetMaximizeButtonWidget(f.window);
	xui_widget close = xuiWindowGetCloseButtonWidget(f.window);
	caption_capture(&f, close, XUI_WINDOW_PART_CLOSE);
	caption_capture(&f, maximize, XUI_WINDOW_PART_MAXIMIZE);
	click(&f, maximize);
	OK(xuiLayout(f.context));
	CHECK(xuiWindowIsMaximized(f.window) &&
		same_rect(xuiWidgetGetRect(f.window), ((xui_rect_t){0, 0, WIDTH, HEIGHT})));
	click(&f, maximize);
	OK(xuiLayout(f.context));
	CHECK(!xuiWindowIsMaximized(f.window) && same_rect(xuiWidgetGetRect(f.window), rect));
	keyboard(&f, child, rect);

done:
	if (GetCapture()) ReleaseCapture();
	if (f.context) xuiDestroy(f.context);
	if (f.other) DestroyWindow(f.other);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	wchar_t name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Window-Audit-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "Window Win32 audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Window Win32: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
