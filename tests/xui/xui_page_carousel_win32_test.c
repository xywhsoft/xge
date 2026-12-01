#include "xge.h"
#include "xui.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 480, HEIGHT = 320 };
static int failures;
static HWND window;

#define FAIL(expr) do { printf("%s:%d: %s\n", __func__, __LINE__, #expr); ++failures; } while (0)
#define CHECK(expr) do { if (!(expr)) FAIL(expr); } while (0)
#define REQUIRE(expr) do { if (!(expr)) { FAIL(expr); goto cleanup; } } while (0)

static int pump(xui_context context)
{
	int result = xuiProxyXgePumpInput(context);
	return result == XUI_OK ? xuiDispatchPendingEvents(context) : result;
}

static int key(xui_context context, UINT vk, UINT scan, int shift, int ctrl)
{
	BYTE old[256], state[256];
	LPARAM params = 1 | ((LPARAM)scan << 16);
	if (!GetKeyboardState(old)) return XUI_ERROR_INVALID_STATE;
	memcpy(state, old, sizeof(state));
	state[VK_SHIFT] = shift ? 0x80 : 0;
	state[VK_CONTROL] = ctrl ? 0x80 : 0;
	state[VK_MENU] = state[VK_LWIN] = state[VK_RWIN] = 0;
	if (!SetKeyboardState(state)) return XUI_ERROR_INVALID_STATE;
	SendMessageW(window, WM_KEYDOWN, vk, params);
	SendMessageW(window, WM_KEYUP, vk, params | 0xc0000000u);
	if (!SetKeyboardState(old)) return XUI_ERROR_INVALID_STATE;
	return pump(context);
}

static int setup(xui_context* context, xui_widget* root, xui_proxy proxy)
{
	return xuiCreate(context) == XUI_OK && xuiSetProxy(*context, proxy) == XUI_OK &&
		xuiSetViewportSize(*context, WIDTH, HEIGHT) == XUI_OK &&
		xuiWidgetCreate(*context, root) == XUI_OK && xuiSetRootWidget(*context, *root) == XUI_OK &&
		pump(*context) == XUI_OK;
}

static int child_key(xui_widget widget, const xui_event_t* event, void* user)
{
	if (event->pTarget == widget && event->iKey == XUI_KEY_RIGHT) ++*(int*)user;
	return XUI_OK;
}

static int tab_stop(xui_context context, xui_widget parent, xui_widget* widget, int* keys)
{
	return xuiWidgetCreate(context, widget) == XUI_OK &&
		xuiWidgetSetFocusable(*widget, 1) == XUI_OK && xuiWidgetSetTabStop(*widget, 1) == XUI_OK &&
		(!keys || xuiWidgetSetEventHandler(*widget, XUI_EVENT_KEY_DOWN, child_key, keys) == XUI_OK) &&
		xuiWidgetAddChild(parent, *widget) == XUI_OK;
}

static void page_keyboard(void)
{
	xui_proxy_t proxy = xuiProxyXge();
	xui_context context = NULL;
	xui_widget root, before, page, after;
	xui_page_desc_t desc = {.iSize = sizeof(desc), .iPageCount = 4};
	int started = failures;

	REQUIRE(setup(&context, &root, &proxy));
	REQUIRE(tab_stop(context, root, &before, NULL));
	REQUIRE(xuiPageCreate(context, &page, &desc) == XUI_OK && xuiWidgetAddChild(root, page) == XUI_OK);
	REQUIRE(tab_stop(context, root, &after, NULL));
	REQUIRE(xuiLayout(context) == XUI_OK && xuiSetFocusWidget(context, before) == XUI_OK);
	CHECK(key(context, VK_TAB, 0x0f, 0, 0) == XUI_OK && xuiGetFocusWidget(context) == page);
	CHECK(key(context, VK_RIGHT, 0x14d, 0, 0) == XUI_OK && xuiPageGetCurrent(page) == 2);
	CHECK(key(context, VK_RIGHT, 0x14d, 0, 1) == XUI_OK && xuiPageGetCurrent(page) == 2);
	CHECK(key(context, VK_END, 0x14f, 0, 0) == XUI_OK && xuiPageGetCurrent(page) == 4);
	CHECK(key(context, VK_TAB, 0x0f, 0, 0) == XUI_OK && xuiGetFocusWidget(context) == after);
	CHECK(key(context, VK_HOME, 0x147, 0, 0) == XUI_OK && xuiPageGetCurrent(page) == 4);
	CHECK(key(context, VK_TAB, 0x0f, 1, 0) == XUI_OK && xuiGetFocusWidget(context) == page);
	CHECK(key(context, VK_HOME, 0x147, 0, 0) == XUI_OK && xuiPageGetCurrent(page) == 1);

cleanup:
	if (context) xuiDestroy(context);
	printf("Page Win32 keyboard: %s\n", failures == started ? "passed" : "failed");
}

static void carousel_keyboard(void)
{
	xui_proxy_t proxy = xuiProxyXge();
	xui_context context = NULL;
	xui_widget root, carousel, first, second, survivor, after;
	xui_carousel_desc_t desc = {.iSize = sizeof(desc), .iPageCount = 2};
	int old_keys = 0, new_keys = 0, survivor_keys = 0, started = failures;

	REQUIRE(setup(&context, &root, &proxy));
	REQUIRE(xuiCarouselCreate(context, &carousel, &desc) == XUI_OK && xuiWidgetAddChild(root, carousel) == XUI_OK);
	REQUIRE(tab_stop(context, xuiCarouselGetPageWidget(carousel, 0), &first, &old_keys));
	REQUIRE(tab_stop(context, xuiCarouselGetPageWidget(carousel, 1), &second, &new_keys));
	REQUIRE(tab_stop(context, xuiCarouselGetPageWidget(carousel, 1), &survivor, &survivor_keys));
	REQUIRE(tab_stop(context, root, &after, NULL));
	REQUIRE(xuiLayout(context) == XUI_OK && xuiSetFocusWidget(context, carousel) == XUI_OK);
	CHECK(key(context, VK_TAB, 0x0f, 0, 0) == XUI_OK && xuiGetFocusWidget(context) == first);
	CHECK(key(context, VK_RIGHT, 0x14d, 0, 0) == XUI_OK && old_keys == 1 && xuiCarouselGetCurrent(carousel) == 0);
	CHECK(key(context, VK_TAB, 0x0f, 1, 0) == XUI_OK && xuiGetFocusWidget(context) == carousel);
	CHECK(key(context, VK_RIGHT, 0x14d, 0, 0) == XUI_OK && xuiCarouselGetCurrent(carousel) == 1 &&
		!xuiWidgetGetEffectiveVisible(first) && xuiWidgetGetEffectiveVisible(second));
	CHECK(key(context, VK_TAB, 0x0f, 0, 0) == XUI_OK && xuiGetFocusWidget(context) == second);
	CHECK(key(context, VK_RIGHT, 0x14d, 0, 0) == XUI_OK && old_keys == 1 && new_keys == 1);
	CHECK(xuiWidgetSetVisible(second, 0) == XUI_OK && xuiGetFocusWidget(context) == NULL);
	REQUIRE(xuiSetFocusWidget(context, carousel) == XUI_OK);
	CHECK(key(context, VK_TAB, 0x0f, 0, 0) == XUI_OK && xuiGetFocusWidget(context) == survivor);
	CHECK(key(context, VK_RIGHT, 0x14d, 0, 0) == XUI_OK && new_keys == 1 && survivor_keys == 1);
	CHECK(xuiWidgetRemoveFromParent(survivor) == XUI_OK && xuiGetFocusWidget(context) == NULL &&
		xuiWidgetGetParent(survivor) == NULL && xuiCarouselGetCurrent(carousel) == 1);
	REQUIRE(xuiSetFocusWidget(context, carousel) == XUI_OK);
	CHECK(key(context, VK_TAB, 0x0f, 0, 0) == XUI_OK && xuiGetFocusWidget(context) == after);
	CHECK(key(context, VK_RIGHT, 0x14d, 0, 0) == XUI_OK && new_keys == 1 && survivor_keys == 1);
	CHECK(key(context, VK_TAB, 0x0f, 1, 0) == XUI_OK && xuiGetFocusWidget(context) == carousel);
	CHECK(key(context, VK_LEFT, 0x14b, 0, 0) == XUI_OK && xuiCarouselGetCurrent(carousel) == 0);
	CHECK(key(context, VK_TAB, 0x0f, 0, 0) == XUI_OK && xuiGetFocusWidget(context) == first);

cleanup:
	if (context) xuiDestroy(context);
	printf("Carousel Win32 keyboard and active-child lifetime: %s\n", failures == started ? "passed" : "failed");
}

static int mouse(xui_context context, UINT message, int x, int y)
{
	SendMessageW(window, message, message == WM_LBUTTONDOWN ? MK_LBUTTON : 0, MAKELPARAM(x, y));
	return pump(context);
}

static int select_on_focus(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)user;
	return event->pTarget == widget ? xuiCarouselSetCurrent(widget, 0, 1) : XUI_OK;
}

static void carousel_keyboard_capture(void)
{
	xui_proxy_t proxy = xuiProxyXge();
	xui_context context = NULL;
	xui_widget root, carousel;
	xui_carousel_desc_t desc = {.iSize = sizeof(desc), .iPageCount = 4};
	int started = failures, changes;

	REQUIRE(setup(&context, &root, &proxy));
	REQUIRE(xuiCarouselCreate(context, &carousel, &desc) == XUI_OK &&
		xuiWidgetAddChild(root, carousel) == XUI_OK &&
		xuiWidgetSetRect(carousel, (xui_rect_t){20, 20, 300, 140}) == XUI_OK && xuiLayout(context) == XUI_OK);
	REQUIRE(mouse(context, WM_LBUTTONDOWN, 284, 90) == XUI_OK && xuiGetPointerCapture(context) == carousel);
	CHECK(key(context, VK_HOME, 0x147, 0, 0) == XUI_OK && xuiGetPointerCapture(context) == carousel);
	CHECK(key(context, VK_RIGHT, 0x14d, 0, 1) == XUI_OK && xuiGetPointerCapture(context) == carousel);
	CHECK(key(context, VK_RIGHT, 0x14d, 0, 0) == XUI_OK && xuiCarouselGetCurrent(carousel) == 1 &&
		xuiGetPointerCapture(context) == NULL);
	CHECK(mouse(context, WM_LBUTTONUP, 284, 90) == XUI_OK && xuiCarouselGetCurrent(carousel) == 1 &&
		xuiCarouselGetChangeCount(carousel) == 1 && GetCapture() != window);
	REQUIRE(xuiCarouselSetCurrent(carousel, 1, 0) == XUI_OK);
	changes = xuiCarouselGetChangeCount(carousel);
	REQUIRE(mouse(context, WM_LBUTTONDOWN, 284, 90) == XUI_OK && xuiGetPointerCapture(context) == carousel);
	CHECK(key(context, VK_ESCAPE, 0x001, 0, 0) == XUI_OK && xuiGetPointerCapture(context) == NULL);
	CHECK(mouse(context, WM_LBUTTONUP, 284, 90) == XUI_OK && xuiCarouselGetCurrent(carousel) == 1 &&
		xuiCarouselGetChangeCount(carousel) == changes);
	REQUIRE(mouse(context, WM_LBUTTONDOWN, 284, 90) == XUI_OK && xuiGetPointerCapture(context) == carousel);
	CHECK(mouse(context, WM_LBUTTONUP, 284, 90) == XUI_OK && xuiCarouselGetCurrent(carousel) == 2 &&
		xuiCarouselGetChangeCount(carousel) == changes + 1 && xuiGetPointerCapture(context) == NULL);
	changes = xuiCarouselGetChangeCount(carousel);
	/* Route the press before the queued focus handler selects a different page. */
	REQUIRE(xuiSetFocusWidget(context, NULL) == XUI_OK &&
		xuiWidgetSetEventHandler(carousel, XUI_EVENT_FOCUS, select_on_focus, NULL) == XUI_OK);
	xui_event_t press = {.iSize = sizeof(press), .iType = XUI_EVENT_POINTER_DOWN, .pTarget = carousel,
		.iPointerId = XUI_POINTER_ID_MOUSE, .iPointerType = XUI_POINTER_TYPE_MOUSE, .fX = 284, .fY = 90,
		.iButton = XUI_POINTER_BUTTON_LEFT, .iButtons = XUI_POINTER_BUTTON_LEFT};
	CHECK(xuiDispatchEvent(context, &press) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiCarouselGetCurrent(carousel) == 0 &&
		xuiGetPointerCapture(context) == NULL);
	press.iType = XUI_EVENT_POINTER_UP;
	press.iButtons = 0;
	CHECK(xuiDispatchEvent(context, &press) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiCarouselGetCurrent(carousel) == 0 &&
		xuiCarouselGetChangeCount(carousel) == changes + 1);

cleanup:
	if (context) xuiDestroy(context);
	printf("Carousel keyboard during native mouse capture: %d failures\n", failures - started);
}

static void carousel_idle_updates(void)
{
	enum { WARMUP = 1000, TICKS = 200000, TRIALS = 3 };
	xui_proxy_t proxy = xuiProxyXge();
	xui_context context = NULL;
	xui_widget root, carousel;
	xui_carousel_desc_t desc = {.iSize = sizeof(desc), .iPageCount = 4};
	LARGE_INTEGER frequency, begin, end;
	uint32_t revision;
	int trial, tick;

	REQUIRE(setup(&context, &root, &proxy));
	REQUIRE(xuiCarouselCreate(context, &carousel, &desc) == XUI_OK &&
		xuiWidgetAddChild(root, carousel) == XUI_OK && xuiLayout(context) == XUI_OK);
	for (tick = 0; tick < WARMUP; ++tick) REQUIRE(xuiUpdate(context, 0.016f) == XUI_OK);
	revision = xuiWidgetGetAccessibilityRevision(carousel);
	REQUIRE(QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0);
	for (trial = 0; trial < TRIALS; ++trial) {
		REQUIRE(QueryPerformanceCounter(&begin));
		for (tick = 0; tick < TICKS; ++tick) REQUIRE(xuiUpdate(context, 0.016f) == XUI_OK);
		REQUIRE(QueryPerformanceCounter(&end));
		printf("Carousel idle updates: %d ticks in %.3f ms\n", TICKS,
			(double)(end.QuadPart - begin.QuadPart) * 1000.0 / frequency.QuadPart);
	}
	CHECK(xuiCarouselGetCurrent(carousel) == 0 && xuiCarouselGetChangeCount(carousel) == 0 &&
		xuiWidgetGetAccessibilityRevision(carousel) == revision);
cleanup:
	if (context) xuiDestroy(context);
}

static int color_center(const unsigned char* pixels, unsigned char r, unsigned char g, unsigned char b,
	int* x, int* y)
{
	int left = WIDTH, top = HEIGHT, right = -1, bottom = -1;
	for (int row = 0; row < HEIGHT; ++row) {
		for (int col = 0; col < WIDTH; ++col) {
			const unsigned char* p = pixels + (row * WIDTH + col) * 4;
			if (p[0] != r || p[1] != g || p[2] != b || p[3] != 255) continue;
			if (left > col) left = col;
			if (right < col) right = col;
			if (top > row) top = row;
			if (bottom < row) bottom = row;
		}
	}
	if (right < 0) return 0;
	*x = (left + right + 1) / 2;
	*y = (top + bottom + 1) / 2;
	return 1;
}

static int click(xui_context context, xui_widget carousel, int x, int y)
{
	int captured;
	if (xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) != XUI_OK ||
		xuiDispatchPendingEvents(context) != XUI_OK) return 0;
	captured = xuiGetPointerCapture(context) == carousel;
	return xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK && captured && xuiGetPointerCapture(context) == NULL;
}

typedef struct slide_paint_t {
	xui_proxy proxy;
	uint32_t color;
} slide_paint_t;

static int paint_slide(xui_widget widget, xui_draw_context draw, uint32_t state, void* user)
{
	slide_paint_t* paint = user;
	(void)state;
	return paint->proxy->drawRectFill(paint->proxy, draw, xuiWidgetGetContentRect(widget), paint->color);
}

static int add_slide_marker(xui_context context, xui_widget carousel, int index,
	xui_widget* widget, slide_paint_t* paint)
{
	xui_cache_policy_t policy = {.iSize = sizeof(policy), .iPolicy = XUI_CACHE_POLICY_SELF,
		.iFlags = XUI_CACHE_CLEAR_ON_UPDATE};
	return xuiWidgetCreate(context, widget) == XUI_OK &&
		xuiWidgetSetRect(*widget, (xui_rect_t){90, 48, 34, 28}) == XUI_OK &&
		xuiWidgetSetCachePolicy(*widget, &policy) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(*widget, paint_slide, paint) == XUI_OK &&
		xuiCarouselAddPageChild(carousel, index, *widget) == XUI_OK;
}

static int snapshot(xui_context context, xui_proxy proxy, xui_surface target, unsigned char* pixels)
{
	xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	return proxy->surfaceClear(proxy, target, XUI_COLOR_RGBA(0, 0, 0, 0)) == XUI_OK &&
		xuiRender(context, target, &full, 1) == XUI_OK &&
		proxy->surfaceReadRGBA(proxy, target, pixels, WIDTH * 4) == XUI_OK;
}

static void carousel_draw_hit(void)
{
	static unsigned char pixels[WIDTH * HEIGHT * 4];
	const xui_thickness_t pads[] = {{0, 0, 0, 0}, {37, 31, 5, 4}, {5, 4, 37, 31}};
	const float scales[] = {1.0f, 1.5f, 1.5f};
	xui_proxy_t proxy = xuiProxyXge();
	slide_paint_t paints[] = {{&proxy, XUI_COLOR_RGBA(255, 140, 0, 255)}, {&proxy, XUI_COLOR_RGBA(0, 255, 255, 255)}};
	xui_context context = NULL;
	xui_widget root, carousel, first, second;
	xui_surface target = NULL;
	xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_carousel_desc_t desc = {.iSize = sizeof(desc), .iPageCount = 2, .bShowIndicators = 1,
		.fArrowSize = 22, .fIndicatorSize = 12, .fIndicatorGap = 10, .fIndicatorBottom = 20};
	int x, y, started;

	REQUIRE(setup(&context, &root, &proxy));
	REQUIRE(xuiCarouselCreate(context, &carousel, &desc) == XUI_OK && xuiWidgetAddChild(root, carousel) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(carousel, (xui_rect_t){30, 32, 310, 230}) == XUI_OK);
	REQUIRE(xuiCarouselSetColors(carousel, XUI_COLOR_RGBA(30, 30, 30, 255), XUI_COLOR_RGBA(255, 0, 255, 255),
		XUI_COLOR_RGBA(255, 0, 255, 255), XUI_COLOR_WHITE, XUI_COLOR_RGBA(0, 255, 0, 255),
		XUI_COLOR_RGBA(255, 0, 0, 255), XUI_COLOR_RGBA(0, 255, 0, 255)) == XUI_OK);
	REQUIRE(add_slide_marker(context, carousel, 0, &first, &paints[0]));
	REQUIRE(add_slide_marker(context, carousel, 1, &second, &paints[1]));
	REQUIRE(proxy.surfaceCreate(&proxy, &target, &surface) == XUI_OK);
	for (size_t i = 0; i < sizeof(pads) / sizeof(pads[0]); ++i) {
		xui_accessible_node_t indicator = {.iSize = sizeof(indicator)};
		int ax = -1, ay = -1, dx = -1, dy = -1, started = failures;
		REQUIRE(xuiInputDpi(context, scales[i]) == XUI_OK && xuiWidgetSetPadding(carousel, pads[i]) == XUI_OK &&
			xuiLayout(context) == XUI_OK && snapshot(context, &proxy, target, pixels));
		int arrow = color_center(pixels, 255, 0, 255, &ax, &ay);
		int dot = color_center(pixels, 0, 255, 0, &dx, &dy);
		CHECK(arrow && click(context, carousel, ax, ay) && xuiCarouselGetCurrent(carousel) == 1);
		REQUIRE(xuiCarouselSetCurrent(carousel, 0, 0) == XUI_OK && xuiLayout(context) == XUI_OK);
		CHECK(dot && xuiWidgetGetAccessibleNode(carousel, 2, &indicator) == XUI_OK &&
			dx >= indicator.tBounds.fX && dx < indicator.tBounds.fX + indicator.tBounds.fW &&
			dy >= indicator.tBounds.fY && dy < indicator.tBounds.fY + indicator.tBounds.fH);
		CHECK(dot && click(context, carousel, dx, dy) && xuiCarouselGetCurrent(carousel) == 1);
		REQUIRE(xuiCarouselSetCurrent(carousel, 0, 0) == XUI_OK && xuiRender(context, target, &full, 1) == XUI_OK);
		printf("Carousel painted arrow (%d,%d) and dot (%d,%d) vs hit, DPI %.2f, padding %d,%d,%d,%d: %d failures\n",
			ax, ay, dx, dy, scales[i], pads[i].fLeft, pads[i].fTop, pads[i].fRight, pads[i].fBottom, failures - started);
	}
	started = failures;
	REQUIRE(snapshot(context, &proxy, target, pixels));
	CHECK(color_center(pixels, 255, 140, 0, &x, &y) && !color_center(pixels, 0, 255, 255, &x, &y));
	REQUIRE(xuiCarouselSetCurrent(carousel, 1, 0) == XUI_OK && snapshot(context, &proxy, target, pixels));
	CHECK(!color_center(pixels, 255, 140, 0, &x, &y) && color_center(pixels, 0, 255, 255, &x, &y));
	REQUIRE(xuiWidgetSetVisible(second, 0) == XUI_OK && snapshot(context, &proxy, target, pixels));
	CHECK(!color_center(pixels, 0, 255, 255, &x, &y) && xuiCarouselGetCurrent(carousel) == 1);
	REQUIRE(xuiWidgetSetVisible(second, 1) == XUI_OK && snapshot(context, &proxy, target, pixels));
	CHECK(color_center(pixels, 0, 255, 255, &x, &y));
	REQUIRE(xuiWidgetRemoveFromParent(second) == XUI_OK && snapshot(context, &proxy, target, pixels));
	CHECK(!color_center(pixels, 0, 255, 255, &x, &y) && xuiCarouselGetCurrent(carousel) == 1);
	printf("Carousel rendered slide transition and active-child lifetime: %s\n", failures == started ? "passed" : "failed");

cleanup:
	if (target) proxy.surfaceDestroy(&proxy, target);
	if (context) xuiDestroy(context);
}

static int frame(void* user)
{
	int result;
	window = (HWND)xgePlatformNativeHandle();
	if (window && IsWindow(window)) ShowWindow(window, SW_HIDE);
	if (!window || !IsWindow(window) || IsWindowVisible(window)) {
		fprintf(stderr, "No hidden XGE HWND on the private desktop\n");
		xgeQuit();
		return XUI_ERROR_INVALID_STATE;
	}
	if (user) {
		carousel_idle_updates();
		xgeQuit();
		return XUI_OK;
	}
	page_keyboard();
	carousel_keyboard();
	carousel_keyboard_capture();
	result = xgeBegin();
	if (result == XGE_OK) {
		carousel_draw_hit();
		result = xgeEnd();
	}
	xgeQuit();
	return result;
}

int main(int argc, char** argv)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	HDESK desktop;
	xge_desc_t desc = {.sTitle = "Page and Carousel Win32 audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int result;

	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Pager-Audit-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	result = xgeInit(&desc);
	if (result == XGE_OK) {
		result = xgeRun(frame, argc == 2 && strcmp(argv[1], "--steady") == 0 ? argv[1] : NULL);
		xgeUnit();
	} else fprintf(stderr, "xgeInit returned %d\n", result);
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Page and Carousel Win32: %d failures; status=%d\n", failures, result);
	return result != XGE_OK ? 2 : failures != 0;
}
