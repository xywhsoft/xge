#include "xge.h"
#include "xui.h"

#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 360, HEIGHT = 270 };
enum { FOCUS_NONE, FOCUS_MOVE, FOCUS_REDIRECT, FOCUS_REPARENT, FOCUS_DELETE };
static HWND window;
static xui_context ui;
static xui_widget root, outer, inner, first, holder, target, horizontal, vertical;
static int checks, failures, ran, focus_case, target_x, redirect_while_arranging;

#define FAIL(expr) do { ++failures; \
	fprintf(stderr, "ScrollView Win32 line %d: %s\n", __LINE__, #expr); } while (0)
#define CHECK(expr) do { ++checks; if (!(expr)) FAIL(expr); } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)
#define REQUIRE(expr) do { ++checks; if (!(expr)) { FAIL(expr); goto done; } } while (0)

static void pump(void)
{
	OK(xuiProxyXgePumpInput(ui));
	OK(xuiDispatchPendingEvents(ui));
}

static void key(UINT vk, UINT scan)
{
	LPARAM data = 1 | ((LPARAM)scan << 16);
	SendMessageW(window, WM_KEYDOWN, vk, data);
	pump();
	SendMessageW(window, WM_KEYUP, vk, data | 0xc0000000u);
	pump();
}

static void mouse(UINT message, WPARAM buttons, POINT at)
{
	SendMessageW(window, message, buttons, MAKELPARAM(at.x, at.y));
	pump();
}

static void wheel(UINT message, int delta, POINT at)
{
	SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(at.x, at.y));
	CHECK(ClientToScreen(window, &at));
	mouse(message, MAKEWPARAM(0, delta), at);
}

static int arrange_target(xui_widget widget, xui_rect_t rect, void* user)
{
	(void)rect;
	(void)user;
	int result = target && xuiWidgetGetParent(target) == widget ?
		xuiLayoutArrangeChild(widget, target, (xui_rect_t){target_x, 8, 30, 22}) : XUI_OK;
	if (result == XUI_OK && redirect_while_arranging) {
		redirect_while_arranging = 0;
		return xuiSetFocusWidget(ui, first);
	}
	return result;
}

static int target_focus(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)user;
	if (event->iPhase != XUI_EVENT_PHASE_TARGET) return XUI_OK;
	int action = focus_case;
	focus_case = FOCUS_NONE;
	if (action == FOCUS_MOVE || action == FOCUS_REDIRECT) {
		target_x = 210;
		redirect_while_arranging = action == FOCUS_REDIRECT;
		return xuiWidgetInvalidate(holder, XUI_WIDGET_DIRTY_LAYOUT);
	}
	if (action == FOCUS_REPARENT) {
		int result = xuiWidgetRemoveFromParent(widget);
		return result == XUI_OK ? xuiWidgetAddChild(root, widget) : result;
	}
	if (action == FOCUS_DELETE) {
		target = NULL;
		return xuiWidgetDestroyChecked(widget);
	}
	return XUI_OK;
}

static void offsets(const char* label, float ox, float oy, float ix, float iy)
{
	float actual_ox = -1, actual_oy = -1, actual_ix = -1, actual_iy = -1;
	OK(xuiScrollViewGetOffset(outer, &actual_ox, &actual_oy));
	OK(xuiScrollViewGetOffset(inner, &actual_ix, &actual_iy));
	printf("%s: outer=(%.3f,%.3f), inner=(%.3f,%.3f)\n", label,
		actual_ox, actual_oy, actual_ix, actual_iy);
	++checks;
	if (actual_ox != ox || actual_oy != oy || actual_ix != ix || actual_iy != iy) {
		++failures;
		fprintf(stderr, "%s: wanted outer=(%g,%g), inner=(%g,%g)\n", label, ox, oy, ix, iy);
	}
}

static POINT local_point(xui_widget widget, int x, int y)
{
	xui_rect_t world = xuiWidgetGetWorldRect(widget);
	return (POINT){world.fX + x, world.fY + y};
}

static void native_axes_and_capture(void)
{
	OK(xuiScrollViewSetOffset(outer, 60, 60));
	POINT at = local_point(xuiScrollViewGetViewportWidget(inner), 50, 45);
	wheel(WM_MOUSEWHEEL, -WHEEL_DELTA, at);
	offsets("vertical wheel", 60, 60, 0, 20);
	wheel(WM_MOUSEHWHEEL, WHEEL_DELTA, at);
	offsets("horizontal wheel", 60, 60, 20, 20);
	OK(xuiSetFocusWidget(ui, horizontal));
	key(VK_RIGHT, 0x14d);
	offsets("horizontal scrollbar key", 60, 60, 40, 20);
	OK(xuiSetFocusWidget(ui, vertical));
	key(VK_DOWN, 0x150);
	offsets("vertical scrollbar key", 60, 60, 40, 40);
	OK(xuiScrollViewSetOffset(inner, 292, 272));
	wheel(WM_MOUSEWHEEL, -WHEEL_DELTA, at);
	offsets("vertical wheel bubbles at the inner edge", 60, 80, 292, 272);
	wheel(WM_MOUSEHWHEEL, WHEEL_DELTA, at);
	offsets("horizontal wheel bubbles at the inner edge", 80, 80, 292, 272);
	OK(xuiScrollViewSetOffset(inner, 60, 60));
	OK(xuiScrollViewSetOffset(outer, 60, 60));
	xui_rect_t thumb = xuiScrollBarGetThumbRect(horizontal);
	at = local_point(horizontal, thumb.fX + thumb.fW / 2, thumb.fY + thumb.fH / 2);
	CHECK(xuiHitTest(ui, at.x, at.y, XUI_WIDGET_HIT_DEFAULT) == horizontal);
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, at);
	CHECK(xuiGetPointerCapture(ui) == horizontal && GetCapture() == window);
	CHECK(xuiScrollBarGetActivePart(horizontal) == XUI_SCROLLBAR_PART_THUMB);
	OK(xuiScrollViewSetOffset(outer, 40, 60));
	pump();
	CHECK(xuiGetPointerCapture(ui) == NULL);
	mouse(WM_LBUTTONUP, 0, at);
	CHECK(GetCapture() == NULL);
	offsets("outer movement cancels stale inner thumb release", 40, 60, 60, 60);
	OK(xuiScrollViewSetOffset(outer, 0, 60));
	xui_rect_t bar = xuiWidgetGetWorldRect(horizontal);
	xui_rect_t view = xuiWidgetGetWorldRect(xuiScrollViewGetViewportWidget(outer));
	at = (POINT){view.fX + view.fW + 2, bar.fY + bar.fH / 2};
	CHECK(at.x >= bar.fX && at.x < bar.fX + bar.fW);
	CHECK(xuiHitTest(ui, at.x, at.y, XUI_WIDGET_HIT_DEFAULT) != horizontal);
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, at);
	CHECK(xuiGetPointerCapture(ui) == NULL);
	mouse(WM_LBUTTONUP, 0, at);
	offsets("clipped bar cannot capture", 0, 60, 60, 60);
}

static void native_partial_thumb(int is_vertical)
{
	xui_widget bar = is_vertical ? vertical : horizontal;
	float ox = is_vertical ? 60 : 20;
	float oy = is_vertical ? 20 : 60;
	for (int already_focused = 0; already_focused <= 1; ++already_focused) {
		OK(xuiScrollViewSetOffset(outer, 60, 60));
		OK(xuiScrollViewSetOffset(inner, 60, 60));
		OK(xuiSetFocusWidget(ui, already_focused ? bar : first));
		pump();
		OK(xuiScrollViewSetOffset(outer, ox, oy));
		xui_rect_t thumb = xuiScrollBarGetThumbRect(bar);
		xui_rect_t bounds = xuiWidgetGetWorldRect(bar);
		xui_rect_t view = xuiWidgetGetWorldRect(xuiScrollViewGetViewportWidget(outer));
		CHECK(is_vertical ? bounds.fY + bounds.fH > view.fY + view.fH :
			bounds.fX + bounds.fW > view.fX + view.fW);
		POINT at = local_point(bar, thumb.fX + thumb.fW / 2, thumb.fY + thumb.fH / 2);
		CHECK(xuiHitTest(ui, at.x, at.y, XUI_WIDGET_HIT_DEFAULT) == bar);
		CHECK(xuiGetFocusWidget(ui) == (already_focused ? bar : first));
		printf("Partial %s thumb: already focused=%d, press=(%ld,%ld)\n",
			is_vertical ? "vertical" : "horizontal", already_focused, at.x, at.y);
		mouse(WM_LBUTTONDOWN, MK_LBUTTON, at);
		CHECK(xuiGetFocusWidget(ui) == bar);
		CHECK(xuiGetPointerCapture(ui) == bar && GetCapture() == window);
		CHECK(xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_THUMB);
		offsets("partial thumb down preserves offsets", ox, oy, 60, 60);
		mouse(WM_LBUTTONUP, 0, at);
		CHECK(!xuiGetPointerCapture(ui) && GetCapture() == NULL);
		offsets("stationary thumb up preserves offsets", ox, oy, 60, 60);
	}

	OK(xuiSetFocusWidget(ui, first));
	pump();
	xui_rect_t thumb = xuiScrollBarGetThumbRect(bar);
	POINT at = local_point(bar, thumb.fX + thumb.fW / 2, thumb.fY + thumb.fH / 2);
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, at);
	if (is_vertical) at.y += 8;
	else at.x += 8;
	mouse(WM_MOUSEMOVE, MK_LBUTTON, at);
	float first_x, first_y, drag_x, drag_y;
	OK(xuiScrollViewGetOffset(inner, &first_x, &first_y));
	CHECK(is_vertical ? first_y > 60 && first_x == 60 : first_x > 60 && first_y == 60);
	CHECK(xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_THUMB);
	mouse(WM_LBUTTONUP, 0, at);
	CHECK(!xuiGetPointerCapture(ui) && GetCapture() == NULL);
	offsets("partial thumb drag keeps outer position", ox, oy, first_x, first_y);

	OK(xuiScrollViewSetOffset(inner, 60, 60));
	OK(xuiSetFocusWidget(ui, first));
	pump();
	thumb = xuiScrollBarGetThumbRect(bar);
	at = local_point(bar, is_vertical ? thumb.fX + thumb.fW / 2 : thumb.fX + thumb.fW + 5,
		is_vertical ? thumb.fY + thumb.fH + 5 : thumb.fY + thumb.fH / 2);
	CHECK(xuiHitTest(ui, at.x, at.y, XUI_WIDGET_HIT_DEFAULT) == bar);
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, at);
	CHECK(xuiScrollBarGetActivePart(bar) != XUI_SCROLLBAR_PART_THUMB);
	OK(xuiScrollViewGetOffset(inner, &drag_x, &drag_y));
	CHECK(is_vertical ? drag_y == 148 && drag_x == 60 : drag_x == 168 && drag_y == 60);
	mouse(WM_LBUTTONUP, 0, at);
	offsets("track click still pages", ox, oy, drag_x, drag_y);

	OK(xuiSetFocusWidget(ui, first));
	pump();
	OK(xuiSetFocusWidget(ui, bar));
	pump();
	offsets("programmatic focus still reveals the bar", is_vertical ? 60 : 48,
		is_vertical ? 48 : 60, drag_x, drag_y);
}

static void native_focus(void)
{
	OK(xuiScrollViewSetOffset(outer, 0, 0));
	OK(xuiScrollViewSetOffset(inner, 0, 0));
	OK(xuiSetFocusWidget(ui, first));
	pump();
	CHECK(xuiWidgetGetRect(target).fX == 8);
	xui_layout_stats_t before = {0}, after = {0};
	OK(xuiGetLayoutStats(ui, &before));
	key(VK_TAB, 0x0f);
	CHECK(xuiGetFocusWidget(ui) == target);
	OK(xuiGetLayoutStats(ui, &after));
	printf("Clean Tab layout generation: %u -> %u\n", before.iGeneration, after.iGeneration);
	CHECK(before.iGeneration == after.iGeneration);
	OK(xuiSetFocusWidget(ui, first));
	pump();
	focus_case = FOCUS_MOVE;
	key(VK_TAB, 0x0f);
	CHECK(focus_case == FOCUS_NONE && xuiGetFocusWidget(ui) == target);
	OK(xuiLayout(ui));
	CHECK(xuiWidgetGetRect(target).fX == 210);
	POINT at = local_point(target, 15, 11);
	int hit = xuiHitTest(ui, at.x, at.y, XUI_WIDGET_HIT_DEFAULT) == target;
	printf("Tab after pending layout: target center=(%ld,%ld), hit=%d\n", at.x, at.y, hit);
	CHECK(hit);
	offsets("Tab after pending layout", 48, 0, 132, 0);

	OK(xuiScrollViewSetOffset(outer, 0, 0));
	OK(xuiScrollViewSetOffset(inner, 0, 0));
	OK(xuiSetFocusWidget(ui, first));
	pump();
	target_x = 8;
	OK(xuiWidgetInvalidate(holder, XUI_WIDGET_DIRTY_LAYOUT));
	OK(xuiLayout(ui));
	focus_case = FOCUS_REDIRECT;
	key(VK_TAB, 0x0f);
	OK(xuiLayout(ui));
	CHECK(xuiDispatchPendingEvents(ui) == XUI_OK && redirect_while_arranging == 0);
	CHECK(xuiGetFocusWidget(ui) == first);
	offsets("focus redirected while arranging", 0, 0, 0, 0);

	focus_case = FOCUS_REPARENT;
	key(VK_TAB, 0x0f);
	CHECK(focus_case == FOCUS_NONE && xuiWidgetGetParent(target) == root);
	CHECK(xuiGetFocusWidget(ui) == NULL);
	offsets("reparent during Tab focus", 0, 0, 0, 0);
	OK(xuiWidgetRemoveFromParent(target));
	OK(xuiWidgetAddChild(holder, target));
	OK(xuiLayout(ui));
	OK(xuiSetFocusWidget(ui, first));
	pump();
	focus_case = FOCUS_DELETE;
	key(VK_TAB, 0x0f);
	CHECK(focus_case == FOCUS_NONE && target == NULL && xuiGetFocusWidget(ui) == NULL);
	offsets("delete during Tab focus", 0, 0, 0, 0);
	key(VK_TAB, 0x0f);
	CHECK(xuiGetFocusWidget(ui) == first);
}

static int frame(void* user)
{
	(void)user;
	window = (HWND)xgePlatformNativeHandle();
	REQUIRE(window && IsWindow(window));
	ShowWindow(window, SW_HIDE);
	RECT client;
	REQUIRE(GetClientRect(window, &client) && client.right == WIDTH && client.bottom == HEIGHT);
	REQUIRE(xuiCreate(&ui) == XUI_OK && xuiSetViewportSize(ui, WIDTH, HEIGHT) == XUI_OK);
	REQUIRE(xuiWidgetCreate(ui, &root) == XUI_OK && xuiSetRootWidget(ui, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiWidgetCreate(ui, &first) == XUI_OK && xuiWidgetAddChild(root, first) == XUI_OK &&
		xuiWidgetSetRect(first, (xui_rect_t){10, 190, 40, 20}) == XUI_OK &&
		xuiWidgetSetFocusable(first, 1) == XUI_OK && xuiWidgetSetTabStop(first, 1) == XUI_OK);
	xui_scroll_view_desc_t desc = {.iSize = sizeof(desc), .iPolicyX = XUI_SCROLLBAR_POLICY_HIDDEN,
		.iPolicyY = XUI_SCROLLBAR_POLICY_HIDDEN, .iWheelAxis = XUI_WHEEL_AXIS_BOTH,
		.fContentWidth = 400, .fContentHeight = 360, .fScrollbarSize = 12, .fWheelStep = 20};
	REQUIRE(xuiScrollViewCreate(ui, &outer, &desc) == XUI_OK && xuiWidgetAddChild(root, outer) == XUI_OK &&
		xuiWidgetSetRect(outer, (xui_rect_t){20, 20, 180, 140}) == XUI_OK);
	desc.iPolicyX = desc.iPolicyY = XUI_SCROLLBAR_POLICY_ALWAYS;
	REQUIRE(xuiScrollViewCreate(ui, &inner, &desc) == XUI_OK &&
		xuiWidgetAddChild(xuiScrollViewGetContentWidget(outer), inner) == XUI_OK &&
		xuiWidgetSetRect(inner, (xui_rect_t){120, 100, 120, 100}) == XUI_OK);
	horizontal = xuiScrollFrameGetHScrollBarWidget(xuiScrollViewGetFrameWidget(inner));
	vertical = xuiScrollFrameGetVScrollBarWidget(xuiScrollViewGetFrameWidget(inner));
	REQUIRE(horizontal && vertical && xuiWidgetSetTabStop(horizontal, 0) == XUI_OK &&
		xuiWidgetSetTabStop(vertical, 0) == XUI_OK);
	REQUIRE(xuiWidgetCreate(ui, &holder) == XUI_OK &&
		xuiWidgetAddChild(xuiScrollViewGetContentWidget(inner), holder) == XUI_OK &&
		xuiWidgetSetRect(holder, (xui_rect_t){0, 0, 300, 80}) == XUI_OK &&
		xuiWidgetSetLayoutChildrenCallback(holder, arrange_target, NULL) == XUI_OK);
	target_x = 8;
	REQUIRE(xuiWidgetCreate(ui, &target) == XUI_OK && xuiWidgetAddChild(holder, target) == XUI_OK &&
		xuiWidgetSetFocusable(target, 1) == XUI_OK && xuiWidgetSetTabStop(target, 1) == XUI_OK &&
		xuiWidgetSetEventHandler(target, XUI_EVENT_FOCUS, target_focus, NULL) == XUI_OK &&
		xuiLayout(ui) == XUI_OK);
	ran = 1;
	pump();
	native_axes_and_capture();
	native_partial_thumb(0);
	native_partial_thumb(1);
	native_focus();
done:
	if (ui) xuiDestroy(ui);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-ScrollView-Test-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	xge_desc_t desc = {.sTitle = "XUI ScrollView Win32 test", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("ScrollView Win32: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
