#include "xge.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 640, HEIGHT = 360 };
static HWND window;
static int checks, failures, ran;
static xui_test_proxy_state_t proxy;
static xui_context ctx;
static xui_widget root, tabs, outside;
static int calls, callback_result, context_calls, input_errors, wheel_bubbles;
static int mutation;
static WPARAM buttons;

#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "Tabs Win32 line %d: %s\n", __LINE__, #expr); } } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)

static int pump(void)
{
	int ret = xuiProxyXgePumpInput(ctx);
	return ret == XUI_OK ? xuiDispatchPendingEvents(ctx) : ret;
}

static void key(UINT vk, UINT scan, int ctrl, int shift)
{
	BYTE old[256], state[256];
	if (!GetKeyboardState(old)) { CHECK(0); return; }
	memcpy(state, old, sizeof(state));
	state[VK_SHIFT] = shift ? 0x80 : 0;
	state[VK_CONTROL] = ctrl ? 0x80 : 0;
	state[VK_MENU] = state[VK_LWIN] = state[VK_RWIN] = 0;
	CHECK(SetKeyboardState(state));
	SendMessageW(window, WM_KEYDOWN, vk, 1 | (scan << 16));
	SendMessageW(window, WM_KEYUP, vk, 1 | (scan << 16) | 0xc0000000u);
	CHECK(SetKeyboardState(old));
	OK(pump());
}

static int send_mouse(UINT msg, xui_rect_t rect, int wheel_delta)
{
	RECT client;
	xui_rect_t world = xuiWidgetGetWorldRect(tabs);
	if (!GetClientRect(window, &client)) return XUI_ERROR_INVALID_STATE;
	int x = (int)(world.fX + rect.fX + rect.fW * 0.5f);
	int y = (int)(world.fY + rect.fY + rect.fH * 0.5f);
	POINT point = {MulDiv(x, client.right, WIDTH), MulDiv(y, client.bottom, HEIGHT)};
	if (msg == WM_LBUTTONDOWN) buttons |= MK_LBUTTON;
	if (msg == WM_LBUTTONUP) buttons &= ~MK_LBUTTON;
	if (msg == WM_RBUTTONDOWN) buttons |= MK_RBUTTON;
	if (msg == WM_RBUTTONUP) buttons &= ~MK_RBUTTON;
	WPARAM state = buttons;
	if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) {
		/* The Win32 adapter uses the last mouse-move position for the wheel. */
		SendMessageW(window, WM_MOUSEMOVE, buttons, MAKELPARAM(point.x, point.y));
		if (!ClientToScreen(window, &point)) return XUI_ERROR_INVALID_STATE;
		state = MAKEWPARAM(buttons, wheel_delta);
	}
	SendMessageW(window, msg, state, MAKELPARAM(point.x, point.y));
	return pump();
}

static int mouse(UINT msg, xui_rect_t rect)
{
	return send_mouse(msg, rect, 0);
}

static int shown(xui_rect_t r)
{
	return r.fW > 0 && r.fH > 0;
}

static int overlap(xui_rect_t a, xui_rect_t b)
{
	return shown(a) && shown(b) && a.fX < b.fX + b.fW && b.fX < a.fX + a.fW &&
		a.fY < b.fY + b.fH && b.fY < a.fY + a.fH;
}

static xui_widget probe(xui_widget parent)
{
	xui_widget widget = NULL;
	OK(xuiWidgetCreate(ctx, &widget));
	OK(xuiWidgetSetFocusable(widget, 1));
	OK(xuiWidgetSetTabStop(widget, 1));
	OK(xuiWidgetAddChild(parent, widget));
	return widget;
}

static void on_select(xui_widget widget, int index, void* user)
{
	++calls;
	if (mutation == 1) callback_result = xuiTabsRemovePage(widget, index);
	if (mutation == 2) callback_result = xuiTabsSetSelected(widget, 2);
	(void)user;
}

static void on_close(xui_widget widget, int index, void* user)
{
	++calls;
	(void)widget;
	(void)index;
	(void)user;
}

static int on_context(xui_widget widget, int index, float x, float y, void* user)
{
	++context_calls;
	return XUI_EVENT_DISPATCH_STOP;
}

static int on_wheel(xui_widget widget, const xui_event_t* event, void* user)
{
	if (event->iPhase == XUI_EVENT_PHASE_BUBBLE) ++wheel_bubbles;
	return XUI_OK;
}

static void on_error(xui_context context, const xui_error_info_t* error, void* user)
{
	if (error->iStage == XUI_ERROR_STAGE_INPUT) {
		++input_errors;
		printf("XUI input diagnostic: %d %s\n", error->iCode, error->sOperation);
	}
}

static void reset_tabs(int count, int selected, int width, int height)
{
	const char* titles[XUI_TABS_PAGE_CAPACITY];
	xui_tabs_desc_t desc = {0};
	if (tabs) xuiWidgetDestroy(tabs);
	tabs = NULL;
	for (int i = 0; i < count; ++i) titles[i] = "Audit tab";
	desc.iSize = sizeof(desc);
	desc.arrItems = titles;
	desc.iItemCount = count;
	desc.iSelected = selected;
	desc.fTabWidth = 100;
	desc.fTabHeight = 30;
	desc.bScrollable = 1;
	OK(xuiTabsCreate(ctx, &tabs, &desc));
	OK(xuiWidgetSetRect(tabs, (xui_rect_t){20, 40, width, height}));
	OK(xuiWidgetAddChild(root, tabs));
	OK(xuiTabsSetSelect(tabs, on_select, NULL));
	calls = mutation = context_calls = input_errors = wheel_bubbles = 0;
	callback_result = XUI_OK;
	OK(xuiLayout(ctx));
	OK(pump());
}

static void focus_and_keyboard(void)
{
	const int enabled[] = {1, 0, 1};
	reset_tabs(3, 0, 500, 220);
	xui_widget child = probe(xuiTabsGetPageWidget(tabs, 0));
	OK(xuiTabsSetEnabledItems(tabs, enabled, 3));
	OK(xuiLayout(ctx));
	OK(xuiSetFocusWidget(ctx, child));
	key(VK_RIGHT, 0x14d, 0, 0);
	CHECK(xuiGetFocusWidget(ctx) == child && xuiTabsGetSelected(tabs) == 0 && calls == 0);
	key(VK_TAB, 0x0f, 1, 0);
	CHECK(xuiTabsGetSelected(tabs) == 2 && calls == 1);
	CHECK(xuiGetFocusWidget(ctx) == tabs);
	key(VK_TAB, 0x0f, 1, 1);
	CHECK(xuiTabsGetSelected(tabs) == 0 && calls == 2);
	OK(xuiSetFocusWidget(ctx, child));
	OK(xuiTabsSetSelected(tabs, 2));
	CHECK(xuiGetFocusWidget(ctx) == tabs && calls == 2);
	OK(xuiSetFocusWidget(ctx, outside));
	OK(xuiTabsSetSelected(tabs, 0));
	CHECK(xuiGetFocusWidget(ctx) == outside);
	OK(xuiSetFocusWidget(ctx, child));
	OK(xuiTabsRemovePage(tabs, 0));
	CHECK(xuiGetFocusWidget(ctx) == tabs && xuiTabsGetSelected(tabs) == 1 && calls == 2);
	key(VK_TAB, 0x0f, 0, 0);
	CHECK(xuiGetFocusWidget(ctx) == outside);

	reset_tabs(3, 1, 500, 220);
	OK(xuiSetFocusWidget(ctx, tabs));
	key(VK_RIGHT, 0x14d, 1, 0);
	CHECK(xuiTabsGetSelected(tabs) == 1 && calls == 0);
	uint32_t result = 0;
	OK(xuiInputKeyDownEx(ctx, XUI_KEY_ESCAPE, 0, &result));
	CHECK(!(result & XUI_INPUT_RESULT_CONSUMED));
	key(VK_HOME, 0x147, 0, 0);
	CHECK(xuiTabsGetSelected(tabs) == 0 && calls == 1);
	key(VK_END, 0x14f, 0, 0);
	CHECK(xuiTabsGetSelected(tabs) == 2 && calls == 2);
}

static void button_lifetime(void)
{
	reset_tabs(3, 0, 500, 220);
	xui_rect_t hit = xuiTabsGetTabRect(tabs, 1);
	mutation = 1;
	OK(mouse(WM_LBUTTONDOWN, hit));
	CHECK(callback_result == XUI_OK && calls == 1 && xuiTabsGetItemCount(tabs) == 2);
	CHECK(xuiGetPointerCapture(ctx) == NULL && xuiTabsGetActiveIndex(tabs) == -1 && input_errors == 0);
	OK(mouse(WM_LBUTTONUP, hit));
	CHECK(calls == 1);

	reset_tabs(3, 0, 500, 220);
	hit = xuiTabsGetTabRect(tabs, 1);
	mutation = 2;
	OK(mouse(WM_LBUTTONDOWN, hit));
	OK(mouse(WM_LBUTTONUP, hit));
	CHECK(callback_result == XUI_OK && xuiTabsGetSelected(tabs) == 2 && calls == 1);

	reset_tabs(3, 0, 500, 220);
	OK(xuiTabsSetClose(tabs, on_close, 1, NULL));
	OK(xuiLayout(ctx));
	hit = xuiTabsGetCloseRect(tabs, 1);
	OK(mouse(WM_LBUTTONDOWN, hit));
	CHECK(xuiTabsGetCloseActiveIndex(tabs) == 1);
	OK(mouse(WM_RBUTTONDOWN, hit));
	OK(mouse(WM_RBUTTONUP, hit));
	CHECK(calls == 0 && xuiTabsGetCloseActiveIndex(tabs) == 1);
	OK(mouse(WM_LBUTTONUP, xuiTabsGetTabRect(tabs, 1)));
	CHECK(calls == 0 && xuiTabsGetSelected(tabs) == 0 && xuiGetPointerCapture(ctx) == NULL);
	OK(mouse(WM_LBUTTONDOWN, hit));
	OK(mouse(WM_LBUTTONUP, hit));
	CHECK(calls == 1 && xuiTabsGetSelected(tabs) == 0);

	reset_tabs(3, 0, 500, 220);
	OK(xuiTabsSetContextMenu(tabs, on_context, NULL));
	hit = xuiTabsGetTabRect(tabs, 1);
	mutation = 1;
	OK(mouse(WM_RBUTTONDOWN, hit));
	OK(mouse(WM_RBUTTONUP, hit));
	CHECK(callback_result == XUI_OK && calls == 1 && xuiTabsGetItemCount(tabs) == 2);
	CHECK(context_calls == 0);

	reset_tabs(3, 0, 500, 220);
	hit = xuiTabsGetTabRect(tabs, 1);
	OK(mouse(WM_LBUTTONDOWN, hit));
	CHECK(xuiGetPointerCapture(ctx) == xuiTabsGetButtonWidget(tabs, 1));
	OK(xuiSetPointerCapture(ctx, outside));
	const char* titles[] = {"One", "Two", "Three"};
	OK(xuiTabsSetItems(tabs, titles, 3));
	CHECK(xuiGetPointerCapture(ctx) == outside && xuiTabsGetActiveIndex(tabs) == -1);
	OK(xuiReleasePointerCapture(ctx, outside));
	OK(mouse(WM_LBUTTONUP, hit));
}

static void overflow(void)
{
	reset_tabs(5, 4, 200, 225);
	CHECK(shown(xuiTabsGetTabRect(tabs, 4)));
	for (int placement = XUI_TABS_PLACEMENT_TOP; placement <= XUI_TABS_PLACEMENT_RIGHT; ++placement) {
		int vertical = placement == XUI_TABS_PLACEMENT_LEFT || placement == XUI_TABS_PLACEMENT_RIGHT;
		reset_tabs(5, 0, vertical ? 215 : 70, vertical ? 70 : 215);
		OK(xuiTabsSetPlacement(tabs, placement));
		OK(xuiLayout(ctx));
		xui_rect_t list = xuiTabsGetOverflowRect(tabs);
		xui_rect_t forward = xuiTabsGetScrollForwardRect(tabs);
		CHECK(xuiTabsIsOverflow(tabs) && shown(list));
		CHECK(!overlap(xuiTabsGetTabRect(tabs, 0), list));
		CHECK(!overlap(xuiTabsGetTabRect(tabs, 0), forward));
		OK(mouse(WM_LBUTTONDOWN, list));
		OK(mouse(WM_LBUTTONUP, list));
		CHECK(xuiMenuIsOpen(xuiTabsGetOverflowMenu(tabs)));
		OK(xuiTabsSetTabListButtonVisible(tabs, 0));
		CHECK(!xuiMenuIsOpen(xuiTabsGetOverflowMenu(tabs)) && xuiGetFocusWidget(ctx) == tabs);
		CHECK(xuiTabsGetScrollButtonsVisible(tabs) && xuiTabsIsScrollable(tabs));
	}

	reset_tabs(5, 0, 230, 220);
	xui_rect_t list = xuiTabsGetOverflowRect(tabs);
	OK(mouse(WM_LBUTTONDOWN, list));
	OK(mouse(WM_LBUTTONUP, list));
	CHECK(xuiMenuIsOpen(xuiTabsGetOverflowMenu(tabs)));
	const int enabled[] = {1, 0, 1, 1, 1};
	OK(xuiTabsSetEnabledItems(tabs, enabled, 5));
	CHECK(!xuiMenuIsOpen(xuiTabsGetOverflowMenu(tabs)));
	OK(xuiLayout(ctx));
	OK(mouse(WM_LBUTTONDOWN, list));
	OK(mouse(WM_LBUTTONUP, list));
	const xui_menu_item_t* item = xuiMenuGetItem(xuiTabsGetOverflowMenu(tabs), 1);
	CHECK(item && !(item->iState & XUI_MENU_ITEM_ENABLED));
	CHECK(xuiMenuIsOpen(xuiTabsGetOverflowMenu(tabs)));
	OK(xuiTabsAddPage(tabs, "Added while open", NULL));
	CHECK(!xuiMenuIsOpen(xuiTabsGetOverflowMenu(tabs)));
	OK(xuiTabsRemovePage(tabs, 5));
	OK(xuiLayout(ctx));
	xui_rect_t arrow = xuiTabsGetScrollForwardRect(tabs);
	CHECK(shown(arrow));
	OK(mouse(WM_LBUTTONDOWN, arrow));
	CHECK(xuiGetPointerCapture(ctx) == xuiTabsGetTabBarWidget(tabs));
	OK(xuiWidgetSetRect(tabs, (xui_rect_t){20, 40, 620, 220}));
	OK(xuiLayout(ctx));
	CHECK(!shown(xuiTabsGetScrollForwardRect(tabs)) && xuiGetPointerCapture(ctx) == NULL &&
		!(xuiTabsGetState(tabs) & XUI_WIDGET_STATE_ACTIVE));
	OK(mouse(WM_LBUTTONUP, arrow));

	reset_tabs(5, 0, 230, 220);
	list = xuiTabsGetOverflowRect(tabs);
	OK(mouse(WM_LBUTTONDOWN, list));
	OK(mouse(WM_LBUTTONUP, list));
	CHECK(xuiMenuIsOpen(xuiTabsGetOverflowMenu(tabs)));
	OK(xuiWidgetSetRect(tabs, (xui_rect_t){20, 40, 12, 220}));
	OK(xuiLayout(ctx));
	CHECK(xuiTabsIsOverflow(tabs) && !shown(xuiTabsGetOverflowRect(tabs)));
	CHECK(!xuiMenuIsOpen(xuiTabsGetOverflowMenu(tabs)));

	reset_tabs(0, 4, 200, 225);
	CHECK(xuiTabsGetSelected(tabs) == -1);
	OK(xuiTabsAddPage(tabs, "First page", NULL));
	CHECK(xuiTabsGetSelected(tabs) == 0);
}

static void move_without_left_button(xui_rect_t rect)
{
	xui_rect_t world = xuiWidgetGetWorldRect(tabs);
	/* XGE keeps its native button state until an up or cancel is received. */
	OK(xuiInputPointerMove(ctx, (int)(world.fX + rect.fX + rect.fW * 0.5f),
		(int)(world.fY + rect.fY + rect.fH * 0.5f), 0));
	OK(xuiDispatchPendingEvents(ctx));
}

static void missed_mouse_release(void)
{
	reset_tabs(3, 0, 500, 220);
	OK(xuiTabsSetClose(tabs, on_close, 1, NULL));
	OK(xuiLayout(ctx));
	xui_rect_t close = xuiTabsGetCloseRect(tabs, 1);
	CHECK(shown(close));
	OK(mouse(WM_LBUTTONDOWN, close));
	CHECK(xuiGetPointerCapture(ctx) == xuiTabsGetButtonWidget(tabs, 1));
	OK(mouse(WM_MOUSEMOVE, xuiTabsGetClientRect(tabs)));
	CHECK(xuiTabsGetCloseActiveIndex(tabs) == 1);
	/* The next move, rather than a button-up or capture loss, reports release. */
	move_without_left_button(close);
	CHECK(xuiGetPointerCapture(ctx) == NULL && xuiTabsGetActiveIndex(tabs) == -1 &&
		xuiTabsGetCloseActiveIndex(tabs) == -1);
	OK(mouse(WM_LBUTTONUP, close));
	CHECK(calls == 0 && xuiTabsGetCloseCount(tabs) == 0);
	OK(mouse(WM_LBUTTONDOWN, close));
	OK(mouse(WM_LBUTTONUP, close));
	CHECK(calls == 1 && xuiTabsGetCloseCount(tabs) == 1);

	reset_tabs(6, 0, 240, 220);
	xui_rect_t arrow = xuiTabsGetScrollForwardRect(tabs);
	CHECK(shown(arrow));
	OK(mouse(WM_LBUTTONDOWN, arrow));
	CHECK(xuiGetPointerCapture(ctx) == xuiTabsGetTabBarWidget(tabs));
	move_without_left_button(arrow);
	CHECK(xuiGetPointerCapture(ctx) == NULL && !(xuiTabsGetState(tabs) & XUI_WIDGET_STATE_ACTIVE));
	OK(mouse(WM_LBUTTONUP, arrow));
	CHECK(xuiTabsGetScroll(tabs) == 0);
	OK(mouse(WM_LBUTTONDOWN, arrow));
	OK(mouse(WM_LBUTTONUP, arrow));
	CHECK(xuiTabsGetScroll(tabs) > 0 && xuiTabsGetSelected(tabs) == 0 && calls == 0);
}

static void wheel_during_capture(void)
{
	for (int vertical = 0; vertical <= 1; ++vertical) {
		reset_tabs(6, 0, 240, 240);
		if (vertical) OK(xuiTabsSetPlacement(tabs, XUI_TABS_PLACEMENT_LEFT));
		xui_widget selected_page = xuiTabsGetPageWidget(tabs, 0);
		xui_widget child = probe(selected_page);
		OK(xuiLayout(ctx));
		xui_rect_t content = xuiTabsGetClientRect(tabs);
		xui_rect_t arrow = xuiTabsGetScrollForwardRect(tabs);
		CHECK(shown(arrow) && !shown(xuiTabsGetScrollBackwardRect(tabs)));
		OK(mouse(WM_LBUTTONDOWN, arrow));
		CHECK(xuiGetPointerCapture(ctx) == xuiTabsGetTabBarWidget(tabs));
		UINT wheel = vertical ? WM_MOUSEWHEEL : WM_MOUSEHWHEEL;
		int delta = -WHEEL_DELTA;
		OK(send_mouse(wheel, content, delta));
		CHECK(xuiTabsGetScroll(tabs) == 0 &&
			xuiGetPointerCapture(ctx) == xuiTabsGetTabBarWidget(tabs));
		CHECK(wheel_bubbles == 1);
		OK(mouse(WM_LBUTTONUP, content));
		CHECK(xuiTabsGetScroll(tabs) == 0 && xuiGetPointerCapture(ctx) == NULL);

		OK(xuiTabsSetScroll(tabs, 0));
		OK(xuiLayout(ctx));
		OK(xuiSetFocusWidget(ctx, child));
		wheel_bubbles = 0;
		OK(send_mouse(wheel, xuiTabsGetTabRect(tabs, 0), delta));
		OK(xuiLayout(ctx));
		CHECK(xuiTabsGetScroll(tabs) > 0 && shown(xuiTabsGetScrollBackwardRect(tabs)));
		CHECK(xuiTabsGetSelected(tabs) == 0 && calls == 0 &&
			xuiWidgetGetEffectiveVisible(selected_page) && xuiGetFocusWidget(ctx) == child);
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		OK(xuiWidgetGetAccessibleNode(tabs, 1, &node));
		CHECK((node.iState & (XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_OFFSCREEN)) ==
			(XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_OFFSCREEN));
		OK(send_mouse(wheel, xuiTabsGetScrollBackwardRect(tabs), -delta));
		OK(xuiLayout(ctx));
		CHECK(xuiTabsGetScroll(tabs) == 0 && shown(xuiTabsGetScrollForwardRect(tabs)) &&
			!shown(xuiTabsGetScrollBackwardRect(tabs)) && xuiGetFocusWidget(ctx) == child);
		CHECK(wheel_bubbles == 0);
		OK(send_mouse(wheel, xuiTabsGetTabRect(tabs, 0), -delta));
		CHECK(xuiTabsGetScroll(tabs) == 0 && xuiGetFocusWidget(ctx) == child && wheel_bubbles == 1);
		CHECK(input_errors == 0);
	}
}

static void focus_pixels(void)
{
	xui_context context = NULL;
	xui_widget widget = NULL;
	xui_surface target = NULL;
	xui_proxy_t renderer = xuiProxyXge();
	const char* titles[] = {"First", "Second"};
	xui_tabs_desc_t desc = {.iSize = sizeof(desc), .arrItems = titles, .iItemCount = 2,
		.iFocusColor = XUI_COLOR_RGBA(255, 0, 255, 255)};
	xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	unsigned char* pixels = malloc(WIDTH * HEIGHT * 4u);
	unsigned counts[3] = {0};
	int begin = xgeBegin();
	CHECK(pixels && begin == XGE_OK);
	if (!pixels || begin != XGE_OK) goto done;
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &renderer));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiTabsCreate(context, &widget, &desc));
	OK(xuiSetRootWidget(context, widget));
	OK(xuiWidgetSetRect(widget, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	OK(renderer.surfaceCreate(&renderer, &target, &surface));
	for (int pass = 0; pass < 3; ++pass) {
		OK(xuiSetFocusWidget(context, pass == 1 ? widget : NULL));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiLayout(context));
		OK(xuiRender(context, target, &full, 1));
		if (renderer.surfaceReadRGBA(&renderer, target, pixels, WIDTH * 4) != XUI_OK) {
			CHECK(0);
			break;
		}
		for (size_t i = 0; i < WIDTH * HEIGHT * 4u; i += 4)
			if (pixels[i] == 255 && pixels[i + 1] == 0 && pixels[i + 2] == 255 && pixels[i + 3] == 255)
				++counts[pass];
	}
	printf("native RGBA focus pixels (unfocused/focused/blurred): %u/%u/%u\n", counts[0], counts[1], counts[2]);
	CHECK(counts[0] == 0 && counts[1] > 0 && counts[2] == 0);
done:
	if (context) xuiDestroy(context);
	if (target) renderer.surfaceDestroy(&renderer, target);
	if (begin == XGE_OK) CHECK(xgeEnd() == XGE_OK);
	free(pixels);
}

static void focus_benchmark(void)
{
	enum { ITERATIONS = 3000, TRIALS = 5 };
	LARGE_INTEGER hz, start, end;
	xui_layout_stats_t layout = {.iSize = sizeof(layout)};
	QueryPerformanceFrequency(&hz);
	reset_tabs(XUI_TABS_PAGE_CAPACITY, 0, 300, 220);
	for (int trial = 0; trial < TRIALS; ++trial) {
		int status = XUI_OK;
		int arrange_passes = 0;
		QueryPerformanceCounter(&start);
		for (int i = 0; i < ITERATIONS && status == XUI_OK; ++i) {
			status = xuiSetFocusWidget(ctx, (i & 1) ? outside : tabs);
			if (status == XUI_OK) status = xuiDispatchPendingEvents(ctx);
			if (status == XUI_OK) status = xuiLayout(ctx);
			if (status == XUI_OK) status = xuiGetLayoutStats(ctx, &layout);
			arrange_passes += layout.iPassCount;
		}
		QueryPerformanceCounter(&end);
		OK(status);
		printf("focus/layout %d: %.3f ms, %d arrange passes (%d transitions, %d tabs)\n",
			trial + 1, (end.QuadPart - start.QuadPart) * 1000.0 / hz.QuadPart,
			arrange_passes, ITERATIONS, XUI_TABS_PAGE_CAPACITY);
	}
}

static int frame(void* user)
{
	(void)user;
	ran = 1;
	window = (HWND)xgePlatformNativeHandle();
	if (!window || !IsWindow(window)) { CHECK(0); goto done; }
	ShowWindow(window, SW_HIDE);
	CHECK(!IsWindowVisible(window));
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&ctx));
	OK(xuiSetProxy(ctx, &proxy.tProxy));
	OK(xuiSetErrorCallback(ctx, on_error, NULL));
	OK(xuiSetViewportSize(ctx, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(ctx, &root));
	OK(xuiSetRootWidget(ctx, root));
	OK(xuiWidgetSetEventHandler(root, XUI_EVENT_POINTER_WHEEL, on_wheel, NULL));
	OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	outside = probe(root);
	OK(xuiWidgetSetRect(outside, (xui_rect_t){20, 5, 80, 24}));
	OK(pump());
	focus_and_keyboard();
	button_lifetime();
	overflow();
	missed_mouse_release();
	wheel_during_capture();
	focus_benchmark();
	xuiDestroy(ctx);
	focus_pixels();
done:
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Tabs-Audit-%lu", GetCurrentProcessId());
	HDESK private_desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!private_desktop || !SetThreadDesktop(private_desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (private_desktop) CloseDesktop(private_desktop);
		return 2;
	}
	xge_desc_t desc = {.sTitle = "XUI Tabs Win32 audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(private_desktop);
	printf("Tabs Win32: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
