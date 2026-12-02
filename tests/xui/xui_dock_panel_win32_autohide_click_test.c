#include "xge.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 640, HEIGHT = 420 };

typedef struct {
	HWND window;
	xui_context context;
	xui_widget dock, slider, tool, floating;
	int tool_id, tool_clicks, floating_clicks;
} fixture;

static int checks, failures, ran, setup_failed;
#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "DockPanel Win32 line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failed = 1; goto cleanup; } } while (0)

static void clicked(xui_widget button, void* user)
{
	(void)button;
	++*(int*)user;
}

static int add_button(fixture* f, const char* title, xui_widget* button, int* count, int* id)
{
	return OK(xuiButtonCreate(f->context, button, NULL)) &&
		OK(xuiButtonSetClick(*button, clicked, count)) &&
		OK(xuiDockPanelAddWindow(f->dock, title, *button, id));
}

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

static POINT center(xui_rect_t rect)
{
	return (POINT){(LONG)(rect.fX + rect.fW * 0.5f), (LONG)(rect.fY + rect.fH * 0.5f)};
}

static int press(fixture* f, POINT point)
{
	return mouse(f, WM_MOUSEMOVE, 0, point) && mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, point);
}

static int click(fixture* f, POINT point)
{
	return press(f, point) && mouse(f, WM_LBUTTONUP, 0, point);
}

static int finish_drag(fixture* f, POINT to, float* value)
{
	if (!mouse(f, WM_MOUSEMOVE, MK_LBUTTON, to)) return 0;
	*value = xuiSliderGetValue(f->slider);
	return mouse(f, WM_LBUTTONUP, 0, to) && OK(xuiLayout(f->context)) && pump(f);
}

static int frame(void* user)
{
	(void)user;
	fixture f = {0};
	xui_test_proxy_state_t proxy;
	xui_widget root = NULL;
	int document_id = -1, floating_id = -1;
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_dock_window_info_t info = {.iSize = sizeof(info)};
	POINT rail, tool, slider, drag_end, floating;
	int captured, held;
	float pressed, moved;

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
	REQUIRE(OK(xuiSliderCreate(f.context, &f.slider, NULL)) &&
		OK(xuiSliderSetRange(f.slider, 0, 100)) && OK(xuiSliderSetValue(f.slider, 20)) &&
		OK(xuiDockPanelAddWindow(f.dock, "Document", f.slider, &document_id)) &&
		OK(xuiDockPanelDockWindow(f.dock, document_id, XUI_DOCK_PANEL_REGION_DOCUMENT,
			XUI_DOCK_PANEL_SIDE_FILL, 0.25f, NULL)) &&
		add_button(&f, "Tool", &f.tool, &f.tool_clicks, &f.tool_id) &&
		OK(xuiDockPanelDockWindow(f.dock, f.tool_id, XUI_DOCK_PANEL_REGION_DOCUMENT,
			XUI_DOCK_PANEL_SIDE_LEFT, 0.25f, NULL)) &&
		add_button(&f, "Floating", &f.floating, &f.floating_clicks, &floating_id) &&
		OK(xuiDockPanelFloatWindow(f.dock, floating_id, (xui_rect_t){460, 70, 140, 140})) &&
		OK(xuiLayout(f.context)) && OK(xuiDockPanelAutoHideWindow(f.dock, f.tool_id)) &&
		OK(xuiLayout(f.context)) && pump(&f));
	REQUIRE(OK(xuiDockPanelGetWindowInfo(f.dock, f.tool_id, &info)) &&
		info.tAutoHideRect.fW > 0 && info.tAutoHideRect.fH > 0);
	rail = center(info.tAutoHideRect);
	xui_rect_t dock = xuiWidgetGetWorldRect(f.dock);
	rail.x += (LONG)dock.fX;
	rail.y += (LONG)dock.fY;
	REQUIRE(click(&f, rail) && OK(xuiLayout(f.context)) && pump(&f) &&
		xuiDockPanelGetAutoHideExpandedWindow(f.dock) == f.tool_id);
	tool = center(xuiWidgetGetWorldRect(f.tool));
	slider = center(xuiWidgetGetWorldRect(f.slider));
	drag_end = (POINT){slider.x + 95, slider.y};
	floating = center(xuiWidgetGetWorldRect(f.floating));
	REQUIRE(xuiHitTest(f.context, tool.x, tool.y, 0) == f.tool &&
		xuiHitTest(f.context, slider.x, slider.y, 0) == f.slider &&
		xuiHitTest(f.context, drag_end.x, drag_end.y, 0) == f.slider &&
		xuiHitTest(f.context, floating.x, floating.y, 0) == f.floating);
	REQUIRE(click(&f, tool));
	CHECK(f.tool_clicks == 1 && xuiSliderGetValue(f.slider) == 20 &&
		xuiDockPanelGetAutoHideExpandedWindow(f.dock) == f.tool_id && xuiGetFocusWidget(f.context) == f.tool);
	REQUIRE(click(&f, floating));
	CHECK(f.floating_clicks == 1 && xuiSliderGetValue(f.slider) == 20 && xuiGetFocusWidget(f.context) == f.floating);
	REQUIRE(OK(xuiDockPanelExpandAutoHideWindow(f.dock, f.tool_id)) && OK(xuiLayout(f.context)) && pump(&f));

	REQUIRE(press(&f, slider));
	captured = xuiGetPointerCapture(f.context) == f.slider;
	pressed = xuiSliderGetValue(f.slider);
	CHECK(xuiDockPanelGetAutoHideExpandedWindow(f.dock) < 0);
	/* Lay out the now-collapsed pane while the mouse is still held. */
	REQUIRE(OK(xuiLayout(f.context)) && pump(&f));
	held = xuiGetPointerCapture(f.context) == f.slider;
	REQUIRE(finish_drag(&f, drag_end, &moved));
	printf("first docked slider drag: collapsed=%d, capture=%d/%d, value=20 -> %.1f -> %.1f, focused=%d\n",
		xuiDockPanelGetAutoHideExpandedWindow(f.dock) < 0, captured, held, pressed, moved,
		xuiGetFocusWidget(f.context) == f.slider);
	CHECK(captured && held && pressed > 20 && moved > pressed && xuiSliderGetValue(f.slider) == moved &&
		xuiGetFocusWidget(f.context) == f.slider);
	CHECK(!xuiGetPointerCapture(f.context) && f.tool_clicks == 1 && f.floating_clicks == 1);
	REQUIRE(OK(xuiSliderSetValue(f.slider, 20)) && press(&f, slider));
	captured = xuiGetPointerCapture(f.context) == f.slider;
	REQUIRE(finish_drag(&f, drag_end, &moved));
	printf("docked slider drag without overlay: captured=%d, value=%.1f\n", captured, moved);
	CHECK(captured && moved > 20 && !xuiGetPointerCapture(f.context));

	REQUIRE(OK(xuiSliderSetValue(f.slider, 20)) && OK(xuiDockPanelExpandAutoHideWindow(f.dock, f.tool_id)) &&
		OK(xuiLayout(f.context)) && pump(&f) && press(&f, slider));
	captured = xuiGetPointerCapture(f.context) == f.slider;
	pressed = xuiSliderGetValue(f.slider);
	/* The first mouse move must work even when hit testing lays out the collapsed pane. */
	REQUIRE(finish_drag(&f, drag_end, &moved));
	printf("same-frame docked slider drag: capture=%d, value=20 -> %.1f -> %.1f, released=%.1f\n",
		captured, pressed, moved, xuiSliderGetValue(f.slider));
	CHECK(xuiDockPanelGetAutoHideExpandedWindow(f.dock) < 0 && captured && pressed > 20 && moved > pressed &&
		xuiSliderGetValue(f.slider) == moved && !xuiGetPointerCapture(f.context));
	printf("control clicks: expanded=%d, floating=%d\n", f.tool_clicks, f.floating_clicks);
cleanup:
	if (GetCapture() == f.window) ReleaseCapture();
	if (f.context) xuiDestroy(f.context);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	wchar_t name[64], dll[MAX_PATH];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-DockPanel-Audit-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	if (GetModuleFileNameW(GetModuleHandleW(L"xge.dll"), dll, MAX_PATH)) printf("DLL: %ls\n", dll);
	const xge_desc_t desc = {.sTitle = "DockPanel Win32 audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("DockPanel Win32: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran || setup_failed ? 2 : failures != 0;
}
