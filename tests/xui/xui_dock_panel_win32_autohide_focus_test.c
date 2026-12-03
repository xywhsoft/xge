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
	int tool_id, width, height;
} fixture;

static int checks, failures, ran, setup_failed;
#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "DockPanel Win32 line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failed = 1; goto cleanup; } } while (0)

static int pump(fixture* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, f->width, f->height})) &&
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

static int escape(fixture* f)
{
	LPARAM key = 1 | (LPARAM)(MapVirtualKeyW(VK_ESCAPE, MAPVK_VK_TO_VSC) << 16);
	SendMessageW(f->window, WM_KEYDOWN, VK_ESCAPE, key);
	if (!pump(f)) return 0;
	SendMessageW(f->window, WM_KEYUP, VK_ESCAPE, key | 0xc0000000u);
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

enum { RESTORE_MODE = -1 };
enum { KEY_ESCAPE, BLANK_CLICK, CAPTION_CLOSE, API_COLLAPSE, API_HIDE, FOCUSABLE_CLICK, RESIZE_ESCAPE };
enum { RETURN_ORIGIN, RETURN_CLICKED, RETURN_OUTSIDE, RETURN_NONE };
enum { NO_MOVE, MOVE_BEFORE, MOVE_AFTER, MOVE_IN_CLOSE, REPIN_IN_CLOSE, DESTROY_ORIGIN };

static int add_focus_input(fixture* f, xui_widget parent, float x, float y, xui_widget* input)
{
	return OK(xuiInputCreate(f->context, input, NULL)) && OK(xuiWidgetAddChild(parent, *input)) &&
		OK(xuiWidgetSetRect(*input, (xui_rect_t){x, y, 92, 28}));
}

static void move_focus_on_close(xui_widget dock, int window, void* user)
{
	(void)window;
	CHECK(OK(xuiSetFocusWidget(xuiWidgetGetContext(dock), (xui_widget)user)));
}

static void repin_on_close(xui_widget dock, int window, void* user)
{
	xui_context context = xuiWidgetGetContext(dock);
	CHECK(OK(xuiDockPanelDockAutoHideWindow(dock, window)) && OK(xuiLayout(context)) &&
		OK(xuiSetFocusWidget(context, (xui_widget)user)));
}

typedef struct {
	xui_widget input;
	xui_widget_event_proc original;
	void* user;
	int gains;
} focus_counter;

static int count_focus(xui_widget input, const xui_event_t* event, void* user)
{
	focus_counter* counter = (focus_counter*)user;
	if (event->pTarget == input) ++counter->gains;
	return counter->original ? counter->original(input, event, counter->user) : XUI_OK;
}

static int watch_focus(focus_counter* counter, xui_widget input)
{
	if (!OK(xuiWidgetGetEventHandler(input, XUI_EVENT_FOCUS, &counter->original, &counter->user)) ||
		!OK(xuiWidgetSetEventHandler(input, XUI_EVENT_FOCUS, count_focus, counter))) return 0;
	counter->input = input;
	return 1;
}

static void check_dismissal_focus(fixture* f, xui_widget root, xui_widget document)
{
	static const struct {
		const char* name;
		int action, rail, move, destination;
	} cases[] = {
		{"Escape", KEY_ESCAPE, 1, NO_MOVE, RETURN_ORIGIN},
		{"blank document click", BLANK_CLICK, 1, NO_MOVE, RETURN_ORIGIN},
		{"caption close", CAPTION_CLOSE, 1, NO_MOVE, RETURN_ORIGIN},
		{"explicit collapse", API_COLLAPSE, 0, NO_MOVE, RETURN_ORIGIN},
		{"explicit hide", API_HIDE, 0, NO_MOVE, RETURN_ORIGIN},
		{"focusable document click", FOCUSABLE_CLICK, 1, NO_MOVE, RETURN_CLICKED},
		{"collapse after caller moved outside", API_COLLAPSE, 0, MOVE_BEFORE, RETURN_OUTSIDE},
		{"hide after caller moved outside", API_HIDE, 0, MOVE_BEFORE, RETURN_OUTSIDE},
		{"caption close after caller moved outside", CAPTION_CLOSE, 1, MOVE_BEFORE, RETURN_OUTSIDE},
		{"caption close callback moved outside", CAPTION_CLOSE, 1, MOVE_IN_CLOSE, RETURN_OUTSIDE},
		{"caption close callback re-pinned pane", CAPTION_CLOSE, 1, REPIN_IN_CLOSE, RETURN_OUTSIDE},
		{"caller moved outside before collapse layout", API_COLLAPSE, 0, MOVE_AFTER, RETURN_OUTSIDE},
		{"collapse after return editor destroyed", API_COLLAPSE, 0, DESTROY_ORIGIN, RETURN_NONE},
		{"owner resize then Escape", RESIZE_ESCAPE, 1, NO_MOVE, RETURN_ORIGIN},
	};
	xui_widget origin, other, outside, retired;
	focus_counter counters[3] = {0};
	REQUIRE(OK(xuiWidgetSetLayoutType(document, XUI_LAYOUT_MANUAL)) &&
		add_focus_input(f, document, 270, 64, &origin) && add_focus_input(f, document, 270, 104, &other) &&
		add_focus_input(f, document, 270, 144, &retired) && add_focus_input(f, root, 500, 376, &outside) &&
		watch_focus(&counters[0], origin) && watch_focus(&counters[1], f->first) && watch_focus(&counters[2], f->second) &&
		OK(xuiLayout(f->context)) && pump(f));
	xui_widget destinations[] = {origin, other, outside, NULL};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
		xui_dock_window_info_t info = {.iSize = sizeof(info)};
		xui_rect_t dock = xuiWidgetGetWorldRect(f->dock);
		xui_widget previous = cases[i].move == DESTROY_ORIGIN ? retired : origin;
		xui_widget expected = destinations[cases[i].destination];
		int should_hide = cases[i].action == CAPTION_CLOSE || cases[i].action == API_HIDE;
		int repin = cases[i].move == REPIN_IN_CLOSE;
		POINT blank = {520, 220}, point;
		REQUIRE(OK(xuiInputSetText(origin, "")) && OK(xuiInputSetText(other, "")) &&
			OK(xuiInputSetText(outside, "")) && OK(xuiInputSetText(f->second, "")) &&
			OK(xuiSetFocusWidget(f->context, previous)) && pump(f) && xuiGetFocusWidget(f->context) == previous &&
			OK(xuiDockPanelGetWindowInfo(f->dock, f->tool_id, &info)) &&
			info.iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE);
		if (cases[i].rail) {
			point = center(info.tAutoHideRect);
			point.x += (LONG)dock.fX;
			point.y += (LONG)dock.fY;
			REQUIRE(click(f, point));
		} else {
			REQUIRE(OK(xuiDockPanelExpandAutoHideWindow(f->dock, f->tool_id)));
		}
		REQUIRE(OK(xuiLayout(f->context)) && pump(f) && xuiDockPanelGetAutoHideExpandedWindow(f->dock) == f->tool_id);
		point = center(xuiWidgetGetWorldRect(f->second));
		REQUIRE(xuiHitTest(f->context, point.x, point.y, 0) == f->second &&
			click(f, point) && type_char(f, 'a') && xuiGetFocusWidget(f->context) == f->second &&
			!strcmp(xuiInputGetText(f->second), "a"));
		if (cases[i].move == MOVE_BEFORE) REQUIRE(OK(xuiSetFocusWidget(f->context, outside)) && pump(f));
		if (cases[i].move == MOVE_IN_CLOSE) REQUIRE(OK(xuiDockPanelSetWindowClose(f->dock, move_focus_on_close, outside)));
		if (repin) REQUIRE(OK(xuiDockPanelSetWindowClose(f->dock, repin_on_close, outside)));
		if (cases[i].move == DESTROY_ORIGIN) {
			POINT retired_point = center(xuiWidgetGetWorldRect(retired));
			xuiWidgetDestroy(retired);
			REQUIRE(pump(f) && xuiHitTest(f->context, retired_point.x, retired_point.y, 0) == document);
		}
		int gains_before = counters[0].gains + counters[1].gains + counters[2].gains;
		switch (cases[i].action) {
		case RESIZE_ESCAPE: {
			RECT window, client;
			xui_rect_t before = xuiDockPanelGetAutoHideExpandRect(f->dock), after;
			REQUIRE(GetWindowRect(f->window, &window) && SetWindowPos(f->window, NULL, 0, 0,
				window.right - window.left - 96, window.bottom - window.top - 40,
				SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) && GetClientRect(f->window, &client));
			f->width = client.right;
			f->height = client.bottom;
			REQUIRE(f->width == WIDTH - 96 && f->height == HEIGHT - 40 &&
				OK(xuiSetViewportSize(f->context, f->width, f->height)) &&
				OK(xuiWidgetSetRect(f->dock, (xui_rect_t){dock.fX, dock.fY, dock.fW - 96, dock.fH - 40})) &&
				OK(xuiLayout(f->context)) && pump(f));
			after = xuiDockPanelGetAutoHideExpandRect(f->dock);
			printf("owner resize: overlay height %d -> %d, editor focused=%d\n", (int)before.fH, (int)after.fH,
				xuiGetFocusWidget(f->context) == f->second);
			CHECK(after.fH == before.fH - 40 && xuiDockPanelGetAutoHideExpandedWindow(f->dock) == f->tool_id &&
				xuiGetFocusWidget(f->context) == f->second);
			REQUIRE(escape(f));
			break;
		}
		case KEY_ESCAPE: REQUIRE(escape(f)); break;
		case BLANK_CLICK:
			REQUIRE(xuiHitTest(f->context, blank.x, blank.y, 0) == document && click(f, blank));
			break;
		case CAPTION_CLOSE:
			point = center(xuiWidgetGetWorldRect(info.pCloseButtonWidget));
			REQUIRE(xuiHitTest(f->context, point.x, point.y, 0) == info.pCloseButtonWidget && click(f, point));
			break;
		case FOCUSABLE_CLICK:
			point = center(xuiWidgetGetWorldRect(other));
			REQUIRE(xuiHitTest(f->context, point.x, point.y, 0) == other && click(f, point));
			break;
		default:
			REQUIRE(OK(should_hide ? xuiDockPanelHideWindow(f->dock, f->tool_id) : xuiDockPanelCollapseAutoHide(f->dock)));
			break;
		}
		if (cases[i].move == MOVE_AFTER) REQUIRE(OK(xuiSetFocusWidget(f->context, outside)));
		if (cases[i].move == MOVE_IN_CLOSE || repin) REQUIRE(OK(xuiDockPanelSetWindowClose(f->dock, NULL, NULL)));
		REQUIRE(OK(xuiLayout(f->context)) && pump(f) && OK(xuiDockPanelGetWindowInfo(f->dock, f->tool_id, &info)));
		int dismissed = xuiDockPanelGetAutoHideExpandedWindow(f->dock) < 0;
		xui_widget focus = xuiGetFocusWidget(f->context);
		REQUIRE(type_char(f, 'r'));
		printf("%s: dismissed=%d, focus=%s, expected editor=\"%s\", pane editor=\"%s\"\n", cases[i].name,
			dismissed, !focus ? "none" : focus == expected ? "expected" : focus == f->second ? "pane" : focus == f->dock ? "dock" : "other",
			expected ? xuiInputGetText(expected) : "n/a", xuiInputGetText(f->second));
		CHECK(dismissed && info.iState == (repin ? XUI_DOCK_PANEL_WINDOW_DOCKED :
			should_hide ? XUI_DOCK_PANEL_WINDOW_HIDDEN : XUI_DOCK_PANEL_WINDOW_AUTO_HIDE) &&
			xuiWidgetGetEffectiveVisible(f->second) == repin && !xuiGetPointerCapture(f->context));
		CHECK(focus == expected && (!expected || !strcmp(xuiInputGetText(expected), "r")) && !strcmp(xuiInputGetText(f->second), "a"));
		if (expected == outside) {
			int unwanted = counters[0].gains + counters[1].gains + counters[2].gains - gains_before;
			printf("  unwanted return/pane focus events: %d\n", unwanted);
			CHECK(unwanted == 0);
		}
		int ready = 1;
		if (info.iState == XUI_DOCK_PANEL_WINDOW_HIDDEN) {
			ready = OK(xuiDockPanelDockWindow(f->dock, f->tool_id, XUI_DOCK_PANEL_REGION_LEFT,
				XUI_DOCK_PANEL_SIDE_FILL, 0.25f, NULL)) && OK(xuiDockPanelAutoHideWindow(f->dock, f->tool_id));
		} else if (info.iState == XUI_DOCK_PANEL_WINDOW_DOCKED) {
			ready = OK(xuiDockPanelAutoHideWindow(f->dock, f->tool_id));
		} else if (!dismissed) {
			ready = OK(xuiDockPanelCollapseAutoHide(f->dock));
		}
		REQUIRE(ready && OK(xuiLayout(f->context)) && pump(f));
	}
cleanup:
	/* These handlers borrow the stack counters. */
	for (size_t i = 0; i < sizeof(counters) / sizeof(counters[0]); ++i) {
		focus_counter* c = &counters[i];
		if (c->input) (void)xuiWidgetSetEventHandler(c->input, XUI_EVENT_FOCUS, c->original, c->user);
	}
	return;
}

static int frame(void* user)
{
	int mode = user ? *(const int*)user : XUI_DOCK_PANEL_REGION_LEFT;
	int region = mode == RESTORE_MODE ? XUI_DOCK_PANEL_REGION_LEFT : mode;
	fixture f = {.width = WIDTH, .height = HEIGHT};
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
		OK(xuiWidgetSetRect(f.dock, (xui_rect_t){8, 8, 624, mode == RESTORE_MODE ? 352 : 404})));
	REQUIRE(OK(xuiWidgetCreate(f.context, &document)) &&
		OK(xuiDockPanelAddWindow(f.dock, "Document", document, &document_id)) &&
		OK(xuiDockPanelDockWindow(f.dock, document_id, XUI_DOCK_PANEL_REGION_DOCUMENT,
			XUI_DOCK_PANEL_SIDE_FILL, 0.25f, NULL)));
	if (user && mode != RESTORE_MODE) {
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
	if (mode == RESTORE_MODE) {
		check_dismissal_focus(&f, root, document);
		goto cleanup;
	}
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
	else if (argc == 2 && !strcmp(argv[1], "--dismissal-focus")) overlay_region = RESTORE_MODE;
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
