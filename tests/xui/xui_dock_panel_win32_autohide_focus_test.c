#include "xge.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { WIDTH = 640, HEIGHT = 420 };

typedef struct {
	HWND window;
	xui_context context;
	xui_widget dock, client, first, second;
	int tool_id;
} fixture;

static int checks, failures, ran, setup_failed;
#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "DockPanel Win32 line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failed = 1; goto cleanup; } } while (0)

static int pump(fixture* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int mouse(fixture* f, UINT message, WPARAM buttons, POINT point)
{
	SendMessageW(f->window, message, buttons, MAKELPARAM(point.x, point.y));
	return pump(f);
}

static int press(fixture* f, POINT point)
{
	return mouse(f, WM_MOUSEMOVE, 0, point) && mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, point);
}

static int click(fixture* f, POINT point)
{
	return press(f, point) && mouse(f, WM_LBUTTONUP, 0, point);
}

static int type_char(fixture* f, WPARAM ch)
{
	SendMessageW(f->window, WM_CHAR, ch, 1);
	return pump(f);
}

static POINT center(xui_rect_t rect)
{
	return (POINT){(LONG)(rect.fX + rect.fW * 0.5f), (LONG)(rect.fY + rect.fH * 0.5f)};
}

static int add_input(fixture* f, float y, xui_widget* input)
{
	return OK(xuiInputCreate(f->context, input, NULL)) &&
		OK(xuiWidgetAddChild(f->client, *input)) &&
		OK(xuiWidgetSetRect(*input, (xui_rect_t){8, y, 92, 28}));
}

static void check_typed(fixture* f, const char* action, const char* expected)
{
	int focused = xuiGetFocusWidget(f->context) == f->second;
	const char* first = xuiInputGetText(f->first);
	const char* second = xuiInputGetText(f->second);
	printf("%s: second focused=%d, first=\"%s\", second=\"%s\" (expected \"%s\")\n",
		action, focused, first, second, expected);
	CHECK(focused && strcmp(first, "") == 0 && strcmp(second, expected) == 0);
}

static void check_overlay_hits(fixture* f, xui_rect_t dock, const xui_dock_window_info_t* info, int region)
{
	xui_rect_t overlay = xuiDockPanelGetAutoHideExpandRect(f->dock);
	POINT covered = {(LONG)(overlay.fX + overlay.fW * 0.5f), 0};
	POINT exposed = {(LONG)(region == XUI_DOCK_PANEL_REGION_RIGHT ? overlay.fX - 24 : overlay.fX + overlay.fW + 24), 0};
	xui_dock_hit_t hit;
	POINT title = {(LONG)(overlay.fX + 12), (LONG)(overlay.fY + 8)};
	POINT pin = center(xuiWidgetGetWorldRect(info->pPinButtonWidget));
	POINT close = center(xuiWidgetGetWorldRect(info->pCloseButtonWidget));

	for (exposed.y = 0; exposed.y < (LONG)dock.fH; ++exposed.y) {
		if (OK(xuiDockPanelHitTest(f->dock, exposed.x, exposed.y, &hit)) &&
			hit.iType == XUI_DOCK_PANEL_HIT_SPLITTER && hit.iRegion == XUI_DOCK_PANEL_REGION_BOTTOM) break;
	}
	REQUIRE(exposed.y < (LONG)dock.fH);
	covered.y = exposed.y = (LONG)(hit.tRect.fY + hit.tRect.fH * 0.5f);
	REQUIRE(hit.tRect.fX <= covered.x && covered.x < hit.tRect.fX + hit.tRect.fW &&
		covered.y > overlay.fY + 40 && covered.y < overlay.fY + overlay.fH - 8);
	CHECK(OK(xuiDockPanelHitTest(f->dock, covered.x, covered.y, &hit)) &&
		hit.iType == XUI_DOCK_PANEL_HIT_NONE && hit.iNode == -1 && hit.iRegion == -1);
	CHECK(OK(xuiDockPanelHitTest(f->dock, title.x, title.y, &hit)) &&
		hit.iType == XUI_DOCK_PANEL_HIT_AUTO_HIDE_PANEL && hit.iWindow == f->tool_id);
	CHECK(OK(xuiDockPanelHitTest(f->dock, pin.x - dock.fX, pin.y - dock.fY, &hit)) &&
		hit.iType == XUI_DOCK_PANEL_HIT_AUTO_HIDE_PIN && hit.iWindow == f->tool_id);
	CHECK(OK(xuiDockPanelHitTest(f->dock, close.x - dock.fX, close.y - dock.fY, &hit)) &&
		hit.iType == XUI_DOCK_PANEL_HIT_AUTO_HIDE_CLOSE && hit.iWindow == f->tool_id);
	CHECK(OK(xuiDockPanelHitTest(f->dock, exposed.x, exposed.y, &hit)) &&
		hit.iType == XUI_DOCK_PANEL_HIT_SPLITTER && hit.iRegion == XUI_DOCK_PANEL_REGION_BOTTOM);

	covered.x += (LONG)dock.fX;
	covered.y += (LONG)dock.fY;
	exposed.x += (LONG)dock.fX;
	exposed.y += (LONG)dock.fY;
	CHECK(xuiHitTest(f->context, covered.x, covered.y, 0) == f->client);
	CHECK(xuiQueryCursor(f->context, covered.x, covered.y) != XUI_CURSOR_RESIZE_NS);
	REQUIRE(press(f, covered));
	CHECK(!xuiGetPointerCapture(f->context) && xuiDockPanelGetAutoHideExpandedWindow(f->dock) == f->tool_id);
	REQUIRE(mouse(f, WM_LBUTTONUP, 0, covered));
	CHECK(xuiQueryCursor(f->context, exposed.x, exposed.y) == XUI_CURSOR_RESIZE_NS);
	REQUIRE(press(f, exposed));
	CHECK(xuiGetPointerCapture(f->context) == f->dock && xuiDockPanelGetAutoHideExpandedWindow(f->dock) < 0);
	REQUIRE(mouse(f, WM_LBUTTONUP, 0, exposed) && OK(xuiLayout(f->context)) && pump(f));
	CHECK(!xuiGetPointerCapture(f->context) && !GetCapture());
	CHECK(OK(xuiDockPanelHitTest(f->dock, covered.x - dock.fX, covered.y - dock.fY, &hit)) &&
		hit.iType == XUI_DOCK_PANEL_HIT_SPLITTER && hit.iRegion == XUI_DOCK_PANEL_REGION_BOTTOM);
	CHECK(xuiQueryCursor(f->context, covered.x, covered.y) == XUI_CURSOR_RESIZE_NS);
cleanup:
	return;
}

static int frame(void* user)
{
	int region = user ? *(const int*)user : XUI_DOCK_PANEL_REGION_LEFT;
	fixture f = {0};
	xui_test_proxy_state_t proxy;
	xui_widget root = NULL, document = NULL;
	int document_id = -1;
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_dock_window_info_t info = {.iSize = sizeof(info)};
	POINT rail, edge, preview, end, pin, second;
	xui_rect_t dock, before, after, client_before, client_after;

	ran = 1;
	f.window = (HWND)xgePlatformNativeHandle();
	REQUIRE(f.window && IsWindow(f.window));
	SetFocus(f.window);
	REQUIRE(GetFocus() == f.window);
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy.tProxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiDockPanelCreate(f.context, &f.dock, NULL)) && OK(xuiWidgetAddChild(root, f.dock)) &&
		OK(xuiWidgetSetRect(f.dock, (xui_rect_t){8, 8, 624, 404})));
	REQUIRE(OK(xuiWidgetCreate(f.context, &document)) &&
		OK(xuiDockPanelAddWindow(f.dock, "Document", document, &document_id)) &&
		OK(xuiDockPanelDockWindow(f.dock, document_id, XUI_DOCK_PANEL_REGION_DOCUMENT,
			XUI_DOCK_PANEL_SIDE_FILL, 0.25f, NULL)));
	if (user) {
		xui_widget bottom;
		int bottom_id;
		REQUIRE(OK(xuiWidgetCreate(f.context, &bottom)) &&
			OK(xuiDockPanelAddWindow(f.dock, "Bottom", bottom, &bottom_id)) &&
			OK(xuiDockPanelDockWindow(f.dock, bottom_id, XUI_DOCK_PANEL_REGION_BOTTOM,
				XUI_DOCK_PANEL_SIDE_FILL, 0.25f, NULL)));
	}
	REQUIRE(OK(xuiWidgetCreate(f.context, &f.client)) &&
		OK(xuiWidgetSetLayoutType(f.client, XUI_LAYOUT_MANUAL)) &&
		OK(xuiDockPanelAddWindow(f.dock, "Tool", f.client, &f.tool_id)) &&
		add_input(&f, 12, &f.first) && add_input(&f, 52, &f.second) &&
		OK(xuiDockPanelDockWindow(f.dock, f.tool_id, region,
			XUI_DOCK_PANEL_SIDE_FILL, 0.25f, NULL)) &&
		OK(xuiLayout(f.context)) && OK(xuiDockPanelAutoHideWindow(f.dock, f.tool_id)) &&
		OK(xuiLayout(f.context)) && pump(&f));
	REQUIRE(OK(xuiDockPanelGetWindowInfo(f.dock, f.tool_id, &info)) &&
		info.tAutoHideRect.fW > 0 && info.tAutoHideRect.fH > 0);
	dock = xuiWidgetGetWorldRect(f.dock);
	rail = center(info.tAutoHideRect);
	rail.x += (LONG)dock.fX;
	rail.y += (LONG)dock.fY;
	REQUIRE(click(&f, rail) && OK(xuiLayout(f.context)) && pump(&f) &&
		xuiDockPanelGetAutoHideExpandedWindow(f.dock) == f.tool_id &&
		xuiGetFocusWidget(f.context) == f.first);
	if (user) {
		check_overlay_hits(&f, dock, &info, region);
		goto cleanup;
	}
	second = center(xuiWidgetGetWorldRect(f.second));
	REQUIRE(xuiHitTest(f.context, second.x, second.y, 0) == f.second &&
		click(&f, second) && type_char(&f, 'a') &&
		xuiGetFocusWidget(f.context) == f.second && strcmp(xuiInputGetText(f.second), "a") == 0);

	before = xuiDockPanelGetAutoHideExpandRect(f.dock);
	client_before = xuiWidgetGetWorldRect(f.client);
	edge = (POINT){(LONG)(dock.fX + before.fX + before.fW - 2),
		(LONG)(dock.fY + before.fY + before.fH * 0.5f)};
	preview = (POINT){edge.x + 12, edge.y};
	end = (POINT){edge.x + 32, edge.y};
	REQUIRE(xuiQueryCursor(f.context, edge.x, edge.y) == XUI_CURSOR_RESIZE_EW &&
		press(&f, edge) && xuiGetPointerCapture(f.context) == info.pHostWidget && GetCapture() == f.window &&
		mouse(&f, WM_MOUSEMOVE, MK_LBUTTON, preview) && ReleaseCapture() && pump(&f));
	CHECK(!GetCapture() && !xuiGetPointerCapture(f.context));
	REQUIRE(mouse(&f, WM_LBUTTONUP, 0, end) && OK(xuiLayout(f.context)) && pump(&f));
	after = xuiDockPanelGetAutoHideExpandRect(f.dock);
	printf("capture loss: width %d -> %d, expanded=%d\n", (int)before.fW, (int)after.fW,
		xuiDockPanelGetAutoHideExpandedWindow(f.dock) == f.tool_id);
	CHECK(after.fX == before.fX && after.fW == before.fW &&
		xuiDockPanelGetAutoHideExpandedWindow(f.dock) == f.tool_id && xuiGetFocusWidget(f.context) == f.second);

	REQUIRE(press(&f, edge) && xuiGetPointerCapture(f.context) == info.pHostWidget && GetCapture() == f.window &&
		mouse(&f, WM_MOUSEMOVE, MK_LBUTTON, preview));
	CHECK(xuiDockPanelGetAutoHideExpandRect(f.dock).fW == before.fW &&
		xuiWidgetGetWorldRect(f.client).fW == client_before.fW);
	/* A queued button-up can carry a newer coordinate than the last move. */
	REQUIRE(mouse(&f, WM_LBUTTONUP, 0, end) &&
		OK(xuiLayout(f.context)) && pump(&f));
	after = xuiDockPanelGetAutoHideExpandRect(f.dock);
	client_after = xuiWidgetGetWorldRect(f.client);
	printf("resize (+12 move, +32 release): width %d -> %d, client width %d -> %d, capture released=%d\n",
		(int)before.fW, (int)after.fW, (int)client_before.fW, (int)client_after.fW,
		!GetCapture() && !xuiGetPointerCapture(f.context));
	CHECK(after.fW == before.fW + 32 && after.fX == before.fX &&
		client_after.fW == client_before.fW + 32 && client_after.fX == client_before.fX &&
		!GetCapture() && !xuiGetPointerCapture(f.context));
	REQUIRE(type_char(&f, 'r'));
	check_typed(&f, "after resize", "ar");

	end.x = (LONG)(dock.fX + after.fX + after.fW - 2);
	REQUIRE(OK(xuiDockPanelSetWindowResizable(f.dock, f.tool_id, 0)) && OK(xuiLayout(f.context)));
	CHECK(xuiHitTest(f.context, end.x, end.y, 0) == f.client &&
		xuiQueryCursor(f.context, end.x, end.y) != XUI_CURSOR_RESIZE_EW);
	REQUIRE(OK(xuiDockPanelSetWindowResizable(f.dock, f.tool_id, 1)) && OK(xuiLayout(f.context)));
	CHECK(xuiQueryCursor(f.context, end.x, end.y) == XUI_CURSOR_RESIZE_EW);
	REQUIRE(OK(xuiDockPanelSetWindowResizeEdges(f.dock, f.tool_id, XUI_WINDOW_EDGE_LEFT)) &&
		OK(xuiLayout(f.context)));
	CHECK(xuiHitTest(f.context, end.x, end.y, 0) == f.client &&
		xuiQueryCursor(f.context, end.x, end.y) != XUI_CURSOR_RESIZE_EW);
	REQUIRE(OK(xuiDockPanelSetWindowResizeEdges(f.dock, f.tool_id, XUI_WINDOW_EDGE_ALL)) &&
		OK(xuiLayout(f.context)));
	CHECK(xuiQueryCursor(f.context, end.x, end.y) == XUI_CURSOR_RESIZE_EW);

	REQUIRE(OK(xuiInputSetText(f.first, "")) && OK(xuiInputSetText(f.second, "")));
	second = center(xuiWidgetGetWorldRect(f.second));
	pin = center(xuiWidgetGetWorldRect(info.pPinButtonWidget));
	REQUIRE(click(&f, second) && xuiGetFocusWidget(f.context) == f.second &&
		xuiHitTest(f.context, pin.x, pin.y, 0) == info.pPinButtonWidget &&
		press(&f, pin) && xuiGetPointerCapture(f.context) == info.pPinButtonWidget &&
		mouse(&f, WM_LBUTTONUP, 0, pin) && OK(xuiLayout(f.context)) && pump(&f) &&
		OK(xuiDockPanelGetWindowInfo(f.dock, f.tool_id, &info)));
	printf("re-pin: docked=%d, capture released=%d\n",
		info.iState == XUI_DOCK_PANEL_WINDOW_DOCKED, xuiGetPointerCapture(f.context) == NULL);
	CHECK(info.iState == XUI_DOCK_PANEL_WINDOW_DOCKED && xuiDockPanelGetAutoHideExpandedWindow(f.dock) < 0 &&
		xuiWidgetGetEffectiveVisible(f.second) && !xuiGetPointerCapture(f.context));
	REQUIRE(type_char(&f, 'p'));
	check_typed(&f, "after re-pin", "p");
cleanup:
	if (GetCapture() == f.window) ReleaseCapture();
	if (f.context) xuiDestroy(f.context);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	int overlay_region;
	if (argc == 2 && !strcmp(argv[1], "--overlay-hit")) overlay_region = XUI_DOCK_PANEL_REGION_LEFT;
	else if (argc == 2 && !strcmp(argv[1], "--overlay-right-hit")) overlay_region = XUI_DOCK_PANEL_REGION_RIGHT;
	else if (argc != 1) return 2;
	wchar_t name[64], dll[MAX_PATH];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-DockPanel-Focus-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	if (GetModuleFileNameW(GetModuleHandleW(L"xge.dll"), dll, MAX_PATH)) printf("DLL: %ls\n", dll);
	const xge_desc_t desc = {.sTitle = "DockPanel Win32 focus audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, argc == 2 ? &overlay_region : NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("DockPanel Win32: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran || setup_failed ? 2 : failures != 0;
}
