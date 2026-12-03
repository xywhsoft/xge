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
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "DockPanel floating line %d: %s\n", __LINE__, #expr), 0))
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

static int begin_title_drag(const fixture* f, xui_rect_t initial, POINT title)
{
	return OK(xuiDockPanelFloatWindow(f->dock, f->pane, initial)) && OK(xuiLayout(f->context)) &&
		mouse(f, WM_MOUSEMOVE, 0, title) && mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, title) &&
		GetCapture() == f->window && xuiGetPointerCapture(f->context) == f->host;
}

static int move_title(const fixture* f, POINT p, int region)
{
	xui_dock_drop_info_t preview = {.iSize = sizeof(preview)};
	return mouse(f, WM_MOUSEMOVE, MK_LBUTTON, p) &&
		OK(xuiDockPanelGetDragPreview(f->dock, &preview)) &&
		(region < 0 ? !preview.bValid : preview.bValid && preview.iRegion == region);
}

static void check_title_cancelled(const fixture* f)
{
	xui_dock_drop_info_t preview = {.iSize = sizeof(preview)};
	CHECK(xuiGetPointerCapture(f->context) == NULL);
	CHECK(OK(xuiDockPanelGetDragPreview(f->dock, &preview)) && !preview.bValid);
}

static void check_title_end(const fixture* f)
{
	check_title_cancelled(f);
	CHECK(GetCapture() == NULL);
}

static void check_docked(const fixture* f, const char* action, int region)
{
	xui_dock_window_info_t info = {.iSize = sizeof(info)};
	int ret = xuiDockPanelGetWindowInfo(f->dock, f->pane, &info);
	printf("%s: state=%d, region=%d, expected region=%d\n", action, info.iState, info.iRegion, region);
	CHECK(OK(ret) && info.iState == XUI_DOCK_PANEL_WINDOW_DOCKED && info.iRegion == region);
}

static void test_resize_teardown(const fixture* f, xui_rect_t initial, POINT edge)
{
	const xui_rect_t replacement = {148, 116, 256, 178};
	xui_dock_window_info_t info = {.iSize = sizeof(info)};
	xui_rect_t world, expected = replacement;
	POINT next_edge;

	REQUIRE(OK(xuiDockPanelFloatWindow(f->dock, f->pane, initial)) && OK(xuiLayout(f->context)) && pump(f));
	REQUIRE(press_edge(f, edge, XUI_CURSOR_RESIZE_EW) &&
		mouse(f, WM_MOUSEMOVE, MK_LBUTTON, shift(edge, 12, 0)));
	check_rect(f, "resize preview before application docks pane", initial);

	REQUIRE(OK(xuiDockPanelDockWindow(f->dock, f->pane, XUI_DOCK_PANEL_REGION_RIGHT,
		XUI_DOCK_PANEL_SIDE_FILL, 0, NULL)) && OK(xuiLayout(f->context)) && pump(f));
	check_docked(f, "application docks pane while resize is held", XUI_DOCK_PANEL_REGION_RIGHT);
	CHECK(xuiGetPointerCapture(f->context) == NULL);
	/* Native capture tracks the physical button until up; the XUI gesture must be gone. */
	CHECK(GetCapture() == f->window);

	REQUIRE(OK(xuiDockPanelFloatWindow(f->dock, f->pane, replacement)) && OK(xuiLayout(f->context)) && pump(f) &&
		OK(xuiDockPanelGetWindowInfo(f->dock, f->pane, &info)) && info.pHostWidget == f->host);
	check_rect(f, "same host re-floated with an application-assigned rect", replacement);
	REQUIRE(mouse(f, WM_LBUTTONUP, 0, shift(edge, 62, 0)) && OK(xuiLayout(f->context)));
	check_rect(f, "stale resize release after dock and re-float", replacement);
	CHECK(capture_clear(f));

	world = xuiWidgetGetWorldRect(f->host);
	next_edge = (POINT){world.fX + world.fW - 2, world.fY + world.fH / 2};
	REQUIRE(press_edge(f, next_edge, XUI_CURSOR_RESIZE_EW) &&
		mouse(f, WM_LBUTTONUP, 0, shift(next_edge, 18, 0)) && OK(xuiLayout(f->context)));
	expected.fW += 18;
	check_rect(f, "fresh resize after the state transition", expected);
	CHECK(capture_clear(f));
cleanup:
	return;
}

static void test_title_drag(const fixture* f, xui_rect_t initial, POINT title)
{
	POINT intermediate = shift(title, 24, 20), interior = shift(title, 55, 46);
	POINT left = {18, 200}, right = {620, 200}, outside = {700, 470};
	POINT top_title = {title.x, title.y - initial.fY};
	xui_rect_t moved = {initial.fX + 55, initial.fY + 46, initial.fW, initial.fH};
	xui_rect_t clamped = {624 - initial.fW, 404 - initial.fH, initial.fW, initial.fH};
	xui_rect_t top = {initial.fX, 0, initial.fW, initial.fH};
	xui_dock_drop_info_t drop = {.iSize = sizeof(drop)};
	BYTE keys[256], ctrl[256];
	int restore_keys = 0;

	REQUIRE(begin_title_drag(f, initial, title) && move_title(f, left, XUI_DOCK_PANEL_REGION_LEFT));
	check_rect(f, "title preview does not move the host", initial);
	REQUIRE(ReleaseCapture() && pump(f));
	check_title_end(f);
	REQUIRE(mouse(f, WM_LBUTTONUP, 0, right) && OK(xuiLayout(f->context)));
	check_rect(f, "title lost capture before release over a dock target", initial);

	REQUIRE(begin_title_drag(f, initial, title) && move_title(f, intermediate, -1) &&
		mouse(f, WM_LBUTTONUP, 0, interior) && OK(xuiLayout(f->context)));
	check_rect(f, "title release at a newer position", moved);
	check_title_end(f);

	REQUIRE(begin_title_drag(f, initial, title) &&
		mouse(f, WM_LBUTTONUP, 0, outside) && OK(xuiLayout(f->context)));
	check_rect(f, "title release without a move, clamped to panel", clamped);
	check_title_end(f);

	REQUIRE(begin_title_drag(f, initial, title) && move_title(f, left, XUI_DOCK_PANEL_REGION_LEFT) &&
		mouse(f, WM_LBUTTONUP, 0, interior) && OK(xuiLayout(f->context)));
	check_rect(f, "title release leaves the previewed dock target", moved);
	check_title_end(f);

	REQUIRE(begin_title_drag(f, initial, title) && move_title(f, left, XUI_DOCK_PANEL_REGION_LEFT) &&
		mouse(f, WM_LBUTTONUP, 0, title) && OK(xuiLayout(f->context)));
	check_rect(f, "title release returns to the original press", initial);
	check_title_end(f);

	REQUIRE(begin_title_drag(f, initial, title) && move_title(f, left, XUI_DOCK_PANEL_REGION_LEFT) &&
		mouse(f, WM_LBUTTONUP, 0, right) && OK(xuiLayout(f->context)));
	check_docked(f, "title release over a different dock target", XUI_DOCK_PANEL_REGION_RIGHT);
	check_title_end(f);

	REQUIRE(begin_title_drag(f, initial, title) &&
		mouse(f, WM_LBUTTONUP, 0, left) && OK(xuiLayout(f->context)));
	check_docked(f, "title release over a dock target without a move", XUI_DOCK_PANEL_REGION_LEFT);
	check_title_end(f);

	REQUIRE(begin_title_drag(f, top, top_title));
	REQUIRE(OK(xuiDockPanelFindDropTarget(f->dock, f->pane, top_title.x - 8, top_title.y - 8, &drop)) &&
		drop.bValid && drop.iRegion == XUI_DOCK_PANEL_REGION_TOP);
	REQUIRE(mouse(f, WM_LBUTTONUP, 0, top_title) && OK(xuiLayout(f->context)));
	check_rect(f, "stationary title click over an underlying dock target", top);
	check_title_end(f);

	REQUIRE(begin_title_drag(f, initial, title) && move_title(f, left, XUI_DOCK_PANEL_REGION_LEFT));
	REQUIRE(GetKeyboardState(keys));
	for (int i = 0; i < 256; ++i) ctrl[i] = keys[i];
	ctrl[VK_CONTROL] |= 0x80;
	REQUIRE(SetKeyboardState(ctrl));
	restore_keys = 1;
	REQUIRE(GetKeyState(VK_CONTROL) < 0 && mouse(f, WM_LBUTTONUP, MK_CONTROL, right) && OK(xuiLayout(f->context)));
	check_rect(f, "Ctrl first held on release suppresses docking", (xui_rect_t){clamped.fX,
		initial.fY + right.y - title.y, initial.fW, initial.fH});
	check_title_end(f);
cleanup:
	if (restore_keys) (void)SetKeyboardState(keys);
}

static void test_title_teardown(const fixture* f, xui_widget client, xui_rect_t initial, POINT title)
{
	const POINT left = {18, 200}, right = {620, 200};
	fixture replacement = *f;
	xui_dock_window_info_t info = {.iSize = sizeof(info)};

	REQUIRE(begin_title_drag(f, initial, title) && move_title(f, left, XUI_DOCK_PANEL_REGION_LEFT));
	REQUIRE(OK(xuiDockPanelDockWindow(f->dock, f->pane, XUI_DOCK_PANEL_REGION_RIGHT,
		XUI_DOCK_PANEL_SIDE_FILL, 0, NULL)) && OK(xuiLayout(f->context)) && pump(f));
	/* The XGE window still owns native capture until the mouse button goes up. */
	check_title_cancelled(f);
	CHECK(GetCapture() == f->window);
	REQUIRE(mouse(f, WM_LBUTTONUP, 0, left) && OK(xuiLayout(f->context)));
	check_docked(f, "stale title release after application docks pane", XUI_DOCK_PANEL_REGION_RIGHT);
	check_title_end(f);

	REQUIRE(begin_title_drag(f, initial, title) && move_title(f, left, XUI_DOCK_PANEL_REGION_LEFT));
	REQUIRE(OK(xuiDockPanelClear(f->dock)) && OK(xuiLayout(f->context)) && pump(f));
	CHECK(xuiWidgetGetParent(client) == NULL);
	check_title_cancelled(f);
	CHECK(GetCapture() == f->window);
	REQUIRE(OK(xuiDockPanelAddWindow(f->dock, "Replacement", client, &replacement.pane)) &&
		OK(xuiDockPanelFloatWindow(f->dock, replacement.pane, initial)) && OK(xuiLayout(f->context)) &&
		OK(xuiDockPanelGetWindowInfo(f->dock, replacement.pane, &info)) && info.pHostWidget);
	replacement.host = info.pHostWidget;
	REQUIRE(mouse(f, WM_LBUTTONUP, 0, left) && OK(xuiLayout(f->context)));
	check_rect(&replacement, "stale title release after host retirement and rebuild", initial);
	check_title_end(f);

	REQUIRE(begin_title_drag(&replacement, initial, title) && move_title(&replacement, right, XUI_DOCK_PANEL_REGION_RIGHT) &&
		mouse(f, WM_LBUTTONUP, 0, right) && OK(xuiLayout(f->context)));
	check_docked(&replacement, "new drag docks normally after host rebuild", XUI_DOCK_PANEL_REGION_RIGHT);
	check_title_end(f);
cleanup:
	return;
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

	test_resize_teardown(&f, initial, edge);
	if (!setup_failed) test_title_drag(&f, initial, (POINT){world.fX + 56, world.fY + 12});
	if (!setup_failed) test_title_teardown(&f, client, initial, (POINT){world.fX + 56, world.fY + 12});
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
	const xge_desc_t desc = {.sTitle = "DockPanel Win32 floating interaction", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("DockPanel Win32 floating interaction: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran || setup_failed ? 2 : failures != 0;
}
