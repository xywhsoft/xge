#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

typedef struct {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget dock, tool_client;
	int tool, peer, close_count, closed;
} fixture;

static int failures;
#define FAIL(c) do { ++failures; fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #c); } while (0)
#define CHECK(c) do { if (!(c)) FAIL(c); } while (0)
#define REQUIRE(c) do { if (!(c)) { FAIL(c); goto cleanup; } } while (0)

static void closed(xui_widget dock, int window, void* user)
{
	fixture* f = user;
	CHECK(dock == f->dock);
	f->close_count++;
	f->closed = window;
}

static int layout(fixture* f)
{
	return xuiLayout(f->context) == XUI_OK && xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static int setup(fixture* f)
{
	xui_widget root = NULL, doc = NULL, peer = NULL;
	int document = -1;
	xuiTestProxyInit(&f->proxy);
	return xuiCreate(&f->context) == XUI_OK && xuiSetProxy(f->context, &f->proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(f->context, 640, 420) == XUI_OK && xuiWidgetCreate(f->context, &root) == XUI_OK &&
		xuiSetRootWidget(f->context, root) == XUI_OK && xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiDockPanelCreate(f->context, &f->dock, NULL) == XUI_OK && xuiWidgetAddChild(root, f->dock) == XUI_OK &&
		xuiWidgetSetRect(f->dock, (xui_rect_t){8, 8, 624, 404}) == XUI_OK &&
		xuiWidgetCreate(f->context, &doc) == XUI_OK && xuiDockPanelAddWindow(f->dock, "Document", doc, &document) == XUI_OK &&
		xuiDockPanelDockWindow(f->dock, document, XUI_DOCK_PANEL_REGION_DOCUMENT, XUI_DOCK_PANEL_SIDE_FILL, 0.25f, NULL) == XUI_OK &&
		xuiWidgetCreate(f->context, &f->tool_client) == XUI_OK && xuiWidgetSetFocusable(f->tool_client, 1) == XUI_OK &&
		xuiDockPanelAddWindow(f->dock, "Tool", f->tool_client, &f->tool) == XUI_OK &&
		xuiDockPanelDockWindow(f->dock, f->tool, XUI_DOCK_PANEL_REGION_DOCUMENT, XUI_DOCK_PANEL_SIDE_LEFT, 0.25f, NULL) == XUI_OK &&
		xuiWidgetCreate(f->context, &peer) == XUI_OK && xuiDockPanelAddWindow(f->dock, "Peer", peer, &f->peer) == XUI_OK &&
		xuiDockPanelDockWindow(f->dock, f->peer, XUI_DOCK_PANEL_REGION_DOCUMENT, XUI_DOCK_PANEL_SIDE_RIGHT, 0.25f, NULL) == XUI_OK &&
		xuiDockPanelSetWindowClose(f->dock, closed, f) == XUI_OK && layout(f) &&
		xuiDockPanelAutoHideWindow(f->dock, f->tool) == XUI_OK && xuiDockPanelAutoHideWindow(f->dock, f->peer) == XUI_OK && layout(f);
}

static int window_info(fixture* f, xui_dock_window_info_t* info)
{
	*info = (xui_dock_window_info_t){.iSize = sizeof(*info)};
	return xuiDockPanelGetWindowInfo(f->dock, f->tool, info) == XUI_OK;
}

static int down(fixture* f, int x, int y)
{
	return xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static int up(fixture* f, int x, int y)
{
	return xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK;
}

enum { COLLAPSE, HIDE, SWITCH, PIN, HIDE_PEER };

static void rail_drag(int transition)
{
	static const char* const names[] = {"collapse", "hide", "switch", "pin", "hide unrelated peer"};
	fixture f = {0};
	xui_dock_window_info_t info;
	xui_rect_t dock;
	int x, y, ret, expected_state = XUI_DOCK_PANEL_WINDOW_AUTO_HIDE, expected_expanded = -1;
	REQUIRE(setup(&f) && window_info(&f, &info));
	REQUIRE(info.tAutoHideRect.fW > 0 && info.tAutoHideRect.fH > 0);
	dock = xuiWidgetGetWorldRect(f.dock);
	x = dock.fX + info.tAutoHideRect.fX + info.tAutoHideRect.fW / 2;
	y = dock.fY + info.tAutoHideRect.fY + info.tAutoHideRect.fH / 2;
	REQUIRE(xuiInputSetModifiers(f.context, XUI_MOD_CTRL) == XUI_OK && down(&f, x, y));
	REQUIRE(xuiGetPointerCapture(f.context) == f.dock && xuiDockPanelGetAutoHideExpandedWindow(f.dock) == f.tool);
	REQUIRE(xuiInputPointerMove(f.context, x + 200, y + 100, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f.context) == XUI_OK);
	if (transition == COLLAPSE) ret = xuiDockPanelCollapseAutoHide(f.dock);
	else if (transition == HIDE) {
		ret = xuiDockPanelHideWindow(f.dock, f.tool);
		expected_state = XUI_DOCK_PANEL_WINDOW_HIDDEN;
	} else if (transition == SWITCH) {
		ret = xuiDockPanelExpandAutoHideWindow(f.dock, f.peer);
		expected_expanded = f.peer;
	} else if (transition == PIN) {
		ret = xuiDockPanelDockAutoHideWindow(f.dock, f.tool);
		expected_state = XUI_DOCK_PANEL_WINDOW_DOCKED;
	} else {
		ret = xuiDockPanelHideWindow(f.dock, f.peer);
		expected_state = XUI_DOCK_PANEL_WINDOW_FLOATING;
	}
	REQUIRE(ret == XUI_OK);
	int captured = xuiGetPointerCapture(f.context) == f.dock;
	REQUIRE(up(&f, x + 200, y + 100) && layout(&f) && window_info(&f, &info));
	printf("rail %s: capture-after-transition=%d, state-after-release=%d (expected %d), expanded=%d\n",
		names[transition], captured, info.iState, expected_state, xuiDockPanelGetAutoHideExpandedWindow(f.dock));
	CHECK(captured == (transition == HIDE_PEER));
	CHECK(info.iState == expected_state && xuiDockPanelGetAutoHideExpandedWindow(f.dock) == expected_expanded);
	CHECK(!xuiGetPointerCapture(f.context) && f.close_count == 0);
cleanup:
	if (f.context) xuiDestroy(f.context);
}

static void held_close_on_reopen(void)
{
	fixture f = {0};
	xui_dock_window_info_t info;
	xui_widget close;
	xui_rect_t rect;
	int x,y;
	REQUIRE(setup(&f) && xuiDockPanelExpandAutoHideWindow(f.dock, f.tool) == XUI_OK && layout(&f));
	REQUIRE(xuiGetFocusWidget(f.context) == f.tool_client);
	close = xuiDockPanelGetWindowCloseButtonWidget(f.dock, f.tool);
	REQUIRE(close && xuiWidgetGetEffectiveVisible(close));
	rect = xuiWidgetGetWorldRect(close);
	REQUIRE(rect.fW > 0 && rect.fH > 0);
	x = rect.fX + rect.fW / 2;
	y = rect.fY + rect.fH / 2;
	REQUIRE(down(&f, x, y) && xuiGetPointerCapture(f.context) == close && f.close_count == 0);
	REQUIRE(xuiDockPanelCollapseAutoHide(f.dock) == XUI_OK);
	int captured = xuiGetPointerCapture(f.context) == close;
	/* No layout between collapse and reopen: the internal button is reused. */
	REQUIRE(xuiDockPanelExpandAutoHideWindow(f.dock, f.tool) == XUI_OK && layout(&f));
	REQUIRE(up(&f, x, y) && layout(&f) && window_info(&f, &info));
	printf("held Close across reopen: capture-after-collapse=%d, stale closes=%d, state=%d\n", captured, f.close_count, info.iState);
	CHECK(!captured && !xuiGetPointerCapture(f.context));
	REQUIRE(f.close_count == 0 && info.iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE &&
		xuiDockPanelGetAutoHideExpandedWindow(f.dock) == f.tool && xuiGetFocusWidget(f.context) == f.tool_client);
	REQUIRE(down(&f, x, y) && up(&f, x, y) && layout(&f) && window_info(&f, &info));
	CHECK(f.close_count == 1 && f.closed == f.tool && info.iState == XUI_DOCK_PANEL_WINDOW_HIDDEN);
cleanup:
	if (f.context) xuiDestroy(f.context);
}

int main(void)
{
	for (int i = COLLAPSE; i <= HIDE_PEER; ++i) rail_drag(i);
	held_close_on_reopen();
	printf("DockPanel auto-hide interaction: %d failure(s)\n", failures);
	return failures != 0;
}
