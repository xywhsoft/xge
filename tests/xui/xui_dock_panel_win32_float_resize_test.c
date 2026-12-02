#include "xge.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 640, HEIGHT = 420, MIN_WIDTH = 160, MIN_HEIGHT = 100 };

typedef struct {
	HWND window;
	xui_context context;
	xui_widget dock, host;
	int pane;
} fixture;

static int checks, failures, ran, setup_failed;
#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "DockPanel float resize line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failed = 1; goto cleanup; } } while (0)

static int pump(const fixture* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int mouse(const fixture* f, UINT message, WPARAM buttons, POINT point)
{
	SendMessageW(f->window, message, buttons, MAKELPARAM(point.x, point.y));
	return pump(f);
}

static POINT shift(POINT p, LONG dx, LONG dy)
{
	return (POINT){p.x + dx, p.y + dy};
}

static int press_edge(const fixture* f, POINT p, int cursor)
{
	return xuiQueryCursor(f->context, p.x, p.y) == cursor &&
		mouse(f, WM_MOUSEMOVE, 0, p) && mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, p) &&
		GetCapture() == f->window && xuiGetPointerCapture(f->context) == f->host;
}

static int capture_clear(const fixture* f)
{
	return GetCapture() == NULL && xuiGetPointerCapture(f->context) == NULL;
}

static int same_rect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static void check_rect(const fixture* f, const char* action, xui_rect_t expected)
{
	xui_dock_window_info_t info = {.iSize = sizeof(info)};
	xui_rect_t dock = xuiWidgetGetWorldRect(f->dock);
	xui_rect_t world = expected;
	world.fX += dock.fX;
	world.fY += dock.fY;
	CHECK(OK(xuiDockPanelGetWindowInfo(f->dock, f->pane, &info)) &&
		info.iState == XUI_DOCK_PANEL_WINDOW_FLOATING);
	printf("%s: rect=(%d,%d %dx%d), expected=(%d,%d %dx%d)\n", action,
		info.tRect.fX, info.tRect.fY, info.tRect.fW, info.tRect.fH,
		expected.fX, expected.fY, expected.fW, expected.fH);
	CHECK(same_rect(info.tRect, expected) && same_rect(xuiWidgetGetWorldRect(f->host), world));
}

static int frame(void* user)
{
	(void)user;
	fixture f = {0};
	xui_test_proxy_state_t proxy;
	xui_widget root = NULL, client = NULL;
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_dock_window_info_t info = {.iSize = sizeof(info)};
	xui_rect_t initial = {120, 82, 220, 150};
	xui_rect_t world, expected;
	POINT edge, corner;

	ran = 1;
	f.window = (HWND)xgePlatformNativeHandle();
	REQUIRE(f.window && IsWindow(f.window));
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy.tProxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiDockPanelCreate(f.context, &f.dock, NULL)) && OK(xuiWidgetAddChild(root, f.dock)) &&
		OK(xuiWidgetSetRect(f.dock, (xui_rect_t){8, 8, 624, 404})) &&
		OK(xuiWidgetCreate(f.context, &client)) &&
		OK(xuiDockPanelAddWindow(f.dock, "Floating", client, &f.pane)) &&
		OK(xuiDockPanelSetWindowMinSize(f.dock, f.pane, MIN_WIDTH, MIN_HEIGHT)) &&
		OK(xuiDockPanelFloatWindow(f.dock, f.pane, initial)) && OK(xuiLayout(f.context)) && pump(&f) &&
		OK(xuiDockPanelGetWindowInfo(f.dock, f.pane, &info)) && info.pHostWidget &&
		info.iState == XUI_DOCK_PANEL_WINDOW_FLOATING && same_rect(info.tRect, initial));
	f.host = info.pHostWidget;
	world = xuiWidgetGetWorldRect(f.host);
	edge = (POINT){(LONG)(world.fX + world.fW - 2), (LONG)(world.fY + world.fH * 0.5f)};

	REQUIRE(press_edge(&f, edge, XUI_CURSOR_RESIZE_EW) &&
		mouse(&f, WM_MOUSEMOVE, MK_LBUTTON, shift(edge, 12, 0)));
	check_rect(&f, "while captured", initial);
	REQUIRE(ReleaseCapture() && pump(&f));
	CHECK(capture_clear(&f));
	REQUIRE(mouse(&f, WM_LBUTTONUP, 0, shift(edge, 32, 0)) && OK(xuiLayout(f.context)));
	check_rect(&f, "after native capture loss and release", initial);

	REQUIRE(press_edge(&f, edge, XUI_CURSOR_RESIZE_EW) &&
		mouse(&f, WM_MOUSEMOVE, MK_LBUTTON, shift(edge, 12, 0)) &&
		mouse(&f, WM_LBUTTONUP, 0, shift(edge, 32, 0)) && OK(xuiLayout(f.context)));
	expected = initial;
	expected.fW += 32;
	check_rect(&f, "right edge (+12 move, +32 release)", expected);
	CHECK(capture_clear(&f));

	REQUIRE(OK(xuiDockPanelFloatWindow(f.dock, f.pane, initial)) && OK(xuiLayout(f.context)) && pump(&f));
	REQUIRE(press_edge(&f, edge, XUI_CURSOR_RESIZE_EW) &&
		mouse(&f, WM_MOUSEMOVE, MK_LBUTTON, shift(edge, 24, 0)) &&
		mouse(&f, WM_LBUTTONUP, 0, edge) && OK(xuiLayout(f.context)));
	check_rect(&f, "right edge (release at press point)", initial);
	CHECK(capture_clear(&f));

	REQUIRE(OK(xuiDockPanelFloatWindow(f.dock, f.pane, initial)) && OK(xuiLayout(f.context)) && pump(&f));
	corner = (POINT){(LONG)world.fX + 2, (LONG)world.fY + 2};
	/* No WM_MOUSEMOVE between the press and the button-up carrying both deltas. */
	REQUIRE(press_edge(&f, corner, XUI_CURSOR_RESIZE_NWSE) &&
		mouse(&f, WM_LBUTTONUP, 0, shift(corner, 100, 80)) && OK(xuiLayout(f.context)));
	expected = (xui_rect_t){initial.fX + initial.fW - MIN_WIDTH, initial.fY + initial.fH - MIN_HEIGHT,
		MIN_WIDTH, MIN_HEIGHT};
	check_rect(&f, "top-left corner (release only, clamped to minimum)", expected);
	CHECK(capture_clear(&f));
cleanup:
	if (f.window && GetCapture() == f.window) ReleaseCapture();
	if (f.context) xuiDestroy(f.context);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	wchar_t name[64], dll[MAX_PATH];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-DockPanel-FloatResize-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	if (GetModuleFileNameW(GetModuleHandleW(L"xge.dll"), dll, MAX_PATH)) printf("DLL: %ls\n", dll);
	const xge_desc_t desc = {.sTitle = "DockPanel Win32 float resize", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("DockPanel Win32 float resize: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran || setup_failed ? 2 : failures != 0;
}
