#include "xge.h"
#include "xui.h"

#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 320, HEIGHT = 300 };
static HWND window;
static xui_context context;
static xui_widget root, holder, bar;
static int checks, failures, ran, calls;
static float last;

#define FAIL(expr) do { ++failures; \
	fprintf(stderr, "ScrollBar Win32 line %d: %s\n", __LINE__, #expr); } while (0)
#define CHECK(expr) do { ++checks; if (!(expr)) FAIL(expr); } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)
#define REQUIRE(expr) do { ++checks; if (!(expr)) { FAIL(expr); goto done; } } while (0)

static void pump(void)
{
	OK(xuiProxyXgePumpInput(context));
	OK(xuiDispatchPendingEvents(context));
}

static void key(UINT vk, UINT scan, LPARAM flags)
{
	SendMessageW(window, flags & 0x80000000u ? WM_KEYUP : WM_KEYDOWN, vk,
		1 | ((LPARAM)scan << 16) | flags);
	pump();
}

static void tap(UINT vk, UINT scan)
{
	key(vk, scan, 0);
	key(vk, scan, 0xc0000000u);
}

static void mouse(UINT msg, WPARAM buttons, POINT at)
{
	SendMessageW(window, msg, buttons, MAKELPARAM(at.x, at.y));
	pump();
}

static POINT part_center(xui_rect_t rect)
{
	xui_rect_t world = xuiWidgetGetWorldRect(bar);
	return (POINT){world.fX + rect.fX + rect.fW / 2, world.fY + rect.fY + rect.fH / 2};
}

static void changed(xui_widget widget, float value, void* user)
{
	(void)user;
	CHECK(widget == bar && xuiScrollBarGetValue(bar) == value);
	last = value;
	++calls;
}

static void expect(const char* label, float value, int count)
{
	float actual = xuiScrollBarGetValue(bar);
	++checks;
	if (fabsf(actual - value) >= 0.001f || calls != count ||
		(count && fabsf(last - value) >= 0.001f)) {
		++failures;
		fprintf(stderr, "%s: value %g, callbacks %d, last %g; expected %g, %d\n",
			label, actual, calls, last, value, count);
	}
}

static void reset(float value)
{
	calls = 0;
	OK(xuiScrollBarSetValue(bar, value));
	expect("silent set", value, 0);
}

static void keyboard(void)
{
	reset(0);
	CHECK(xuiGetFocusWidget(context) == bar);
	key(VK_DOWN, 0x150, 0);
	expect("line down", 5, 1);
	key(VK_DOWN, 0x150, 0x40000000u);
	expect("held line down", 10, 2);
	key(VK_DOWN, 0x150, 0xc0000000u);
	expect("key up does not step", 10, 2);
	tap(VK_UP, 0x148);
	expect("line up", 5, 3);
	tap(VK_NEXT, 0x151);
	expect("page down", 30, 4);
	tap(VK_PRIOR, 0x149);
	expect("page up", 5, 5);
	tap(VK_END, 0x14f);
	expect("end", 100, 6);
	tap(VK_NEXT, 0x151);
	expect("page down at max", 100, 6);
	tap(VK_HOME, 0x147);
	key(VK_UP, 0x148, 0);
	key(VK_UP, 0x148, 0x40000000u);
	key(VK_UP, 0x148, 0xc0000000u);
	expect("home and repeat at min", 0, 7);
	OK(xuiScrollBarSetOrientation(bar, XUI_ORIENTATION_HORIZONTAL));
	tap(VK_RIGHT, 0x14d);
	expect("horizontal line right", 5, 8);
	tap(VK_LEFT, 0x14b);
	expect("horizontal line left", 0, 9);
	OK(xuiWidgetSetEnabled(holder, 0));
	tap(VK_END, 0x14f);
	expect("inherited disabled", 0, 9);
	OK(xuiWidgetSetEnabled(holder, 1));
	OK(xuiSetFocusWidget(context, bar));
}

static void capture_and_adjust(HWND other)
{
	POINT thumb, after;
	OK(xuiWidgetSetRect(bar, (xui_rect_t){10, 10, 200, 20}));
	OK(xuiLayout(context));
	reset(40);
	thumb = part_center(xuiScrollBarGetThumbRect(bar));
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, thumb);
	CHECK(GetCapture() == window && xuiGetPointerCapture(context) == bar);
	CHECK(xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_THUMB);
	mouse(WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, thumb);
	after = (POINT){thumb.x + 10, thumb.y + 35};
	mouse(WM_RBUTTONUP, MK_LBUTTON, after);
	CHECK(GetCapture() == window && xuiGetPointerCapture(context) == bar);
	expect("right release does not sample drag", 40, 0);
	mouse(WM_LBUTTONUP, 0, after);
	CHECK(GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);
	expect("left release outside supplies last sample", 50, 1);

	for (int i = 0; i < 3; ++i) {
		reset(40);
		mouse(WM_LBUTTONDOWN, MK_LBUTTON, thumb);
		CHECK(GetCapture() == window && xuiGetPointerCapture(context) == bar);
		if (i == 0) {
			SetCapture(other);
			CHECK(GetCapture() == other);
			pump();
			ReleaseCapture();
		} else if (i == 1) {
			SendMessageW(window, WM_CANCELMODE, 0, 0);
			pump();
			CHECK(GetCapture() == NULL);
		} else {
			tap(VK_ESCAPE, 0x001);
		}
		CHECK(xuiGetPointerCapture(context) == NULL && xuiGetFocusWidget(context) == bar);
		CHECK(xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_NONE);
		mouse(WM_LBUTTONUP, 0, after);
		expect("late release after capture cancellation", 40, 0);
		CHECK(GetCapture() == NULL);
	}

	reset(40);
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, thumb);
	mouse(WM_MOUSEMOVE, MK_LBUTTON, (POINT){thumb.x + 10, thumb.y});
	expect("thumb moved before keyboard adjustment", 50, 1);
	tap(VK_NEXT, 0x151);
	expect("keyboard page during capture", 75, 2);
	CHECK(xuiGetPointerCapture(context) == NULL && GetCapture() == window);
	mouse(WM_LBUTTONUP, 0, (POINT){thumb.x + 10, thumb.y});
	expect("stationary release preserves keyboard adjustment", 75, 2);
	CHECK(xuiGetPointerCapture(context) == NULL && GetCapture() == NULL);

	reset(40);
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, thumb);
	POINT screen = thumb;
	CHECK(ClientToScreen(window, &screen));
	mouse(WM_MOUSEWHEEL, MAKEWPARAM(MK_LBUTTON, WHEEL_DELTA), screen);
	expect("wheel during capture", 35, 1);
	CHECK(xuiGetPointerCapture(context) == NULL && GetCapture() == window);
	mouse(WM_LBUTTONUP, 0, thumb);
	expect("stationary release preserves wheel adjustment", 35, 1);

	reset(40);
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, thumb);
	OK(xuiWidgetPerformAccessibleAction(bar, 1, XUI_ACCESSIBLE_ACTION_INCREMENT, NULL));
	expect("accessibility increment during capture", 45, 1);
	CHECK(xuiGetPointerCapture(context) == NULL && GetCapture() == window);
	mouse(WM_LBUTTONUP, 0, thumb);
	expect("stationary release preserves accessibility adjustment", 45, 1);

	reset(100);
	thumb = part_center(xuiScrollBarGetThumbRect(bar));
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, thumb);
	tap(VK_END, 0x14f);
	expect("unchanged keyboard adjustment at max", 100, 0);
	CHECK(xuiGetPointerCapture(context) == bar && GetCapture() == window);
	mouse(WM_MOUSEMOVE, MK_LBUTTON, (POINT){thumb.x + 80, thumb.y});
	expect("drag overshoot at max", 100, 0);
	mouse(WM_LBUTTONUP, 0, (POINT){thumb.x - 150, thumb.y});
	expect("drag overshoot at min", 0, 1);
	CHECK(xuiGetPointerCapture(context) == NULL && GetCapture() == NULL);
}

static void layout_during_drag(void)
{
	for (int vertical = 0; vertical <= 1; ++vertical) {
		xui_rect_t normal = vertical ? (xui_rect_t){10, 10, 20, 200} : (xui_rect_t){10, 10, 200, 20};
		xui_rect_t parent = {40, 40, 250, 250};
		OK(xuiScrollBarSetOrientation(bar, vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL));
		for (int mode = 0; mode < 3; ++mode) {
			int resize = mode == 1, cross_only = mode == 2;
			OK(xuiWidgetSetRect(holder, parent));
			OK(xuiWidgetSetRect(bar, normal));
			OK(xuiLayout(context));
			reset(40);
			POINT thumb = part_center(xuiScrollBarGetThumbRect(bar));
			mouse(WM_LBUTTONDOWN, MK_LBUTTON, thumb);
			CHECK(GetCapture() == window && xuiGetPointerCapture(context) == bar);
			xui_rect_t changed_rect = resize ? normal : parent;
			if (resize && vertical) changed_rect.fH = 120;
			if (resize && !vertical) changed_rect.fW = 120;
			if (!resize && vertical != cross_only) changed_rect.fY += 20;
			if (!resize && vertical == cross_only) changed_rect.fX += 20;
			OK(xuiWidgetSetRect(resize ? bar : holder, changed_rect));
			OK(xuiLayout(context));
			OK(xuiDispatchPendingEvents(context));
			CHECK(xuiGetPointerCapture(context) == (cross_only ? bar : NULL) && GetCapture() == window);
			if (resize || cross_only) {
				thumb.x += vertical ? 0 : 10;
				thumb.y += vertical ? 10 : 0;
				mouse(WM_MOUSEMOVE, MK_LBUTTON, thumb);
			}
			mouse(WM_LBUTTONUP, 0, thumb);
			expect(resize ? "resized drag cannot use old thumb travel" : cross_only ?
				"cross-axis move preserves drag" : "stationary release after parent moves",
				cross_only ? 50 : 40, cross_only ? 1 : 0);
			CHECK(GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);
		}
	}
}

static void style_during_drag(void)
{
	OK(xuiScrollBarSetOrientation(bar, XUI_ORIENTATION_HORIZONTAL));
	OK(xuiWidgetSetRect(bar, (xui_rect_t){10, 10, 200, 20}));
	OK(xuiLayout(context));
	reset(40);
	POINT thumb = part_center(xuiScrollBarGetThumbRect(bar));
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, thumb);
	CHECK(xuiGetPointerCapture(context) == bar && GetCapture() == window);
	xui_style_property_t property = {.iSize = sizeof(property), .sName = "scrollbar.min_thumb_size",
		.tValue = {.iSize = sizeof(property.tValue), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 150}};
	OK(xuiWidgetSetInlineStyle(bar, &property, 1));
	CHECK(xuiScrollBarGetThumbRect(bar).fW == 150);
	mouse(WM_MOUSEMOVE, MK_LBUTTON, (POINT){thumb.x + 10, thumb.y});
	CHECK(xuiGetPointerCapture(context) == NULL && GetCapture() == window);
	mouse(WM_LBUTTONUP, 0, (POINT){thumb.x + 10, thumb.y});
	expect("style-adjusted thumb cannot use old travel", 40, 0);
	OK(xuiWidgetSetInlineStyle(bar, NULL, 0));
}

static void range_and_edges(void)
{
	OK(xuiScrollBarSetOrientation(bar, XUI_ORIENTATION_HORIZONTAL));
	OK(xuiScrollBarSetRange(bar, 20, -10, 0));
	float min, max, page;
	OK(xuiScrollBarGetRange(bar, &min, &max, &page));
	CHECK(min == -10 && max == 20 && page == 0);
	reset(-10);
	OK(xuiScrollBarSetValue(bar, -100));
	expect("silent low clamp", -10, 0);
	OK(xuiScrollBarSetButtonMode(bar, XUI_SCROLLBAR_BUTTONS_ON));
	OK(xuiWidgetSetRect(bar, (xui_rect_t){10, 10, 11, 20}));
	OK(xuiLayout(context));
	xui_rect_t decrease = xuiScrollBarGetDecreaseRect(bar);
	xui_rect_t increase = xuiScrollBarGetIncreaseRect(bar);
	CHECK(decrease.fX == 0 && decrease.fW == 6 && increase.fX == 6 && increase.fW == 5);
	CHECK(xuiScrollBarGetTrackRect(bar).fW == 0 && xuiScrollBarGetThumbRect(bar).fW == 0);
	POINT edge = part_center(decrease);
	edge.x += 2;
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, edge);
	CHECK(xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_DECREASE);
	mouse(WM_LBUTTONUP, 0, edge);
	expect("lower boundary on last decrease pixel", -10, 0);
	++edge.x;
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, edge);
	CHECK(xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_INCREASE);
	mouse(WM_LBUTTONUP, 0, edge);
	expect("first increase pixel adjacent to decrease", -5, 1);
	++edge.x;
	OK(xuiScrollBarSetValue(bar, 19));
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, edge);
	mouse(WM_LBUTTONUP, 0, edge);
	expect("line step saturates at upper range", 20, 2);
	calls = 0;
	OK(xuiScrollBarSetRange(bar, -12, -3, 3));
	expect("shrinking range silently clamps the position", -3, 0);
}

static int frame(void* user)
{
	(void)user;
	HWND other = NULL;
	window = (HWND)xgePlatformNativeHandle();
	REQUIRE(window && IsWindow(window));
	ShowWindow(window, SW_HIDE);
	REQUIRE(!IsWindowVisible(window));
	other = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 20, 20, NULL, NULL, NULL, NULL);
	REQUIRE(other != NULL);
	RECT client;
	REQUIRE(GetClientRect(window, &client) && client.right == WIDTH && client.bottom == HEIGHT);
	REQUIRE(xuiCreate(&context) == XUI_OK && xuiSetViewportSize(context, WIDTH, HEIGHT) == XUI_OK);
	REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiWidgetCreate(context, &holder) == XUI_OK && xuiWidgetAddChild(root, holder) == XUI_OK &&
		xuiWidgetSetLayoutType(holder, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiWidgetSetRect(holder, (xui_rect_t){40, 40, 250, 250}) == XUI_OK);
	xui_scrollbar_desc_t desc = {.iSize = sizeof(desc), .fMax = 100, .fPage = 100,
		.fSmallStep = 5, .fLargeStep = 25, .iOrientation = XUI_ORIENTATION_VERTICAL,
		.iButtonMode = XUI_SCROLLBAR_BUTTONS_OFF};
	REQUIRE(xuiScrollBarCreate(context, &bar, &desc) == XUI_OK &&
		xuiWidgetAddChild(holder, bar) == XUI_OK && xuiScrollBarSetChange(bar, changed, NULL) == XUI_OK &&
		xuiWidgetSetRect(bar, (xui_rect_t){10, 10, 20, 200}) == XUI_OK && xuiLayout(context) == XUI_OK &&
		xuiSetFocusWidget(context, bar) == XUI_OK);
	ran = 1;
	pump();
	keyboard();
	capture_and_adjust(other);
	layout_during_drag();
	style_during_drag();
	range_and_edges();
done:
	if (context) xuiDestroy(context);
	if (other) DestroyWindow(other);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-ScrollBar-Test-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	xge_desc_t desc = {.sTitle = "XUI ScrollBar Win32 test", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("ScrollBar Win32: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
