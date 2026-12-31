#include "xge.h"
#include "xui.h"

#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 360, HEIGHT = 270 };
static HWND window;
static xui_context ui;
static xui_widget outer, inner, viewport, horizontal, vertical;
static int checks, failures, ran;

#define FAIL(expr) do { ++failures; \
	fprintf(stderr, "ScrollFrame Win32 line %d: %s\n", __LINE__, #expr); } while (0)
#define CHECK(expr) do { ++checks; if (!(expr)) FAIL(expr); } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)
#define REQUIRE(expr) do { ++checks; if (!(expr)) { FAIL(expr); goto done; } } while (0)

static void pump(void)
{
	OK(xuiPumpInput(ui));
	OK(xuiDispatchPendingEvents(ui));
}

static POINT center(xui_widget widget, xui_rect_t local)
{
	xui_rect_t world = xuiWidgetGetWorldRect(widget);
	return (POINT){world.fX + local.fX + local.fW / 2, world.fY + local.fY + local.fH / 2};
}

static POINT widget_center(xui_widget widget)
{
	xui_rect_t world = xuiWidgetGetWorldRect(widget);
	return center(widget, (xui_rect_t){0, 0, world.fW, world.fH});
}

static void wheel_message(int axis_x, WORD keys, POINT at)
{
	CHECK(ClientToScreen(window, &at));
	SendMessageW(window, axis_x ? WM_MOUSEHWHEEL : WM_MOUSEWHEEL,
		MAKEWPARAM(keys, axis_x ? WHEEL_DELTA : -WHEEL_DELTA), MAKELPARAM(at.x, at.y));
}

static void wheel(int axis_x, xui_widget target, POINT at)
{
	CHECK(xuiHitTest(ui, at.x, at.y, XUI_WIDGET_HIT_DEFAULT) == target);
	SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(at.x, at.y));
	wheel_message(axis_x, 0, at);
	pump();
}

static void key(UINT vk, UINT scan)
{
	LPARAM data = 1 | ((LPARAM)scan << 16);
	SendMessageW(window, WM_KEYDOWN, vk, data);
	pump();
	SendMessageW(window, WM_KEYUP, vk, data | 0xc0000000u);
	pump();
}

static void start_offsets(float ix, float iy)
{
	OK(xuiScrollFrameSetOffset(outer, 60, 50));
	OK(xuiScrollFrameSetOffset(inner, ix, iy));
}

static void offsets(const char* label, float ox, float oy, float ix, float iy)
{
	xui_scroll_model_t os = {0}, is = {0};
	OK(xuiScrollFrameGetScrollSnapshot(outer, &os));
	OK(xuiScrollFrameGetScrollSnapshot(inner, &is));
	printf("%s: outer=(%g,%g), inner=(%g,%g)\n", label,
		os.fScrollX, os.fScrollY, is.fScrollX, is.fScrollY);
	++checks;
	if (os.fScrollX != ox || os.fScrollY != oy || is.fScrollX != ix || is.fScrollY != iy) {
		++failures;
		fprintf(stderr, "%s: expected outer=(%g,%g), inner=(%g,%g)\n", label, ox, oy, ix, iy);
	}
	CHECK(xuiScrollBarGetValue(horizontal) == is.fScrollX);
	CHECK(xuiScrollBarGetValue(vertical) == is.fScrollY);
	CHECK(xuiScrollBarGetValue(xuiScrollFrameGetHScrollBarWidget(outer)) == os.fScrollX);
	CHECK(xuiScrollBarGetValue(xuiScrollFrameGetVScrollBarWidget(outer)) == os.fScrollY);
}

static void native_wheel(void)
{
	const POINT hp = widget_center(horizontal), vp = widget_center(vertical);
	float max_x = 0, max_y = 0;
	OK(xuiScrollModelGetMaxOffset(xuiScrollFrameGetModel(inner), &max_x, &max_y));
	CHECK(max_x > 50 && max_y > 60);

	start_offsets(30, 40);
	wheel(1, viewport, widget_center(viewport));
	offsets("horizontal wheel over viewport", 60, 50, 50, 40);
	wheel(0, viewport, widget_center(viewport));
	offsets("vertical wheel over viewport", 60, 50, 50, 60);
	start_offsets(30, 40);
	wheel(1, horizontal, hp);
	offsets("horizontal wheel over horizontal bar", 60, 50, 50, 40);
	wheel(0, vertical, vp);
	offsets("vertical wheel over vertical bar", 60, 50, 50, 60);

	start_offsets(30, 40);
	int before = xuiScrollFrameGetChangeCount(inner);
	int outer_before = xuiScrollFrameGetChangeCount(outer);
	wheel(1, vertical, vp);
	offsets("horizontal wheel over vertical bar", 60, 50, 50, 40);
	wheel(0, horizontal, hp);
	offsets("vertical wheel over horizontal bar", 60, 50, 50, 60);
	CHECK(xuiScrollFrameGetChangeCount(inner) == before + 2);
	CHECK(xuiScrollFrameGetChangeCount(outer) == outer_before);

	start_offsets(max_x, 40);
	wheel(1, vertical, vp);
	offsets("horizontal wheel chains only at the inner X edge", 91, 50, max_x, 40);
	start_offsets(30, max_y);
	wheel(0, horizontal, hp);
	offsets("vertical wheel chains only at the inner Y edge", 60, 81, 30, max_y);

	start_offsets(30, 40);
	OK(xuiScrollFrameSetWheelAxis(inner, XUI_WHEEL_AXIS_VERTICAL));
	wheel(1, horizontal, hp);
	offsets("inner vertical-only policy lets horizontal wheel chain", 91, 50, 30, 40);
	start_offsets(30, 40);
	OK(xuiScrollFrameSetWheelAxis(inner, XUI_WHEEL_AXIS_HORIZONTAL));
	wheel(0, vertical, vp);
	offsets("inner horizontal-only policy maps vertical wheel to X", 60, 50, 50, 40);
	OK(xuiScrollFrameSetWheelAxis(inner, XUI_WHEEL_AXIS_BOTH));
}

static void native_keys_and_capture(void)
{
	start_offsets(30, 40);
	OK(xuiSetFocusWidget(ui, horizontal));
	key(VK_RIGHT, 0x14d);
	offsets("Right on inner horizontal bar", 60, 50, 50, 40);
	key(VK_TAB, 0x0f);
	CHECK(xuiGetFocusWidget(ui) == vertical);
	key(VK_DOWN, 0x150);
	offsets("Down on inner vertical bar", 60, 50, 50, 60);

	start_offsets(30, 40);
	const POINT at = center(horizontal, xuiScrollBarGetThumbRect(horizontal));
	CHECK(xuiHitTest(ui, at.x, at.y, XUI_WIDGET_HIT_DEFAULT) == horizontal);
	SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(at.x, at.y));
	pump();
	CHECK(xuiGetPointerCapture(ui) == horizontal && GetCapture() == window);
	CHECK(xuiScrollBarGetActivePart(horizontal) == XUI_SCROLLBAR_PART_THUMB);
	/* A zero-button mouse move would report a missed release before the wheel. */
	SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(at.x, at.y));
	wheel_message(0, MK_LBUTTON, at);
	pump();
	offsets("vertical wheel preserves the horizontal thumb drag", 60, 50, 30, 60);
	CHECK(xuiGetPointerCapture(ui) == horizontal && GetCapture() == window);
	CHECK(xuiScrollBarGetActivePart(horizontal) == XUI_SCROLLBAR_PART_THUMB);
	wheel_message(1, MK_LBUTTON, at);
	pump();
	offsets("horizontal wheel replaces the horizontal thumb drag", 60, 50, 50, 60);
	CHECK(xuiGetPointerCapture(ui) == NULL);
	CHECK(xuiScrollBarGetActivePart(horizontal) == XUI_SCROLLBAR_PART_NONE);
	SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(at.x, at.y));
	pump();
	CHECK(GetCapture() == NULL);
	offsets("stationary release does not undo the wheel", 60, 50, 50, 60);

	const POINT thumb = center(horizontal, xuiScrollBarGetThumbRect(horizontal));
	SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(thumb.x, thumb.y));
	pump();
	CHECK(xuiGetPointerCapture(ui) == horizontal && GetCapture() == window);
	SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(thumb.x, thumb.y));
	pump();
	CHECK(xuiGetPointerCapture(ui) == NULL && GetCapture() == NULL);
	CHECK(xuiScrollBarGetActivePart(horizontal) == XUI_SCROLLBAR_PART_NONE);
	offsets("a move without the held button cancels the drag", 60, 50, 50, 60);
}

static void native_wheel_message_metadata(void)
{
	const POINT hp = widget_center(horizontal), vp = widget_center(vertical);
	xui_widget outer_viewport = xuiScrollFrameGetViewportWidget(outer);
	xui_rect_t outer_world = xuiWidgetGetWorldRect(outer_viewport);
	const POINT outside = {outer_world.fX + 5, outer_world.fY + 5};
	float max_x = 0, max_y = 0;
	OK(xuiScrollModelGetMaxOffset(xuiScrollFrameGetModel(inner), &max_x, &max_y));
	CHECK(xuiHitTest(ui, outside.x, outside.y, XUI_WIDGET_HIT_DEFAULT) == outer_viewport);

	start_offsets(30, 40);
	SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(vp.x, vp.y));
	wheel_message(0, MK_SHIFT, vp);
	pump();
	offsets("Shift + vertical wheel over vertical bar moves X", 60, 50, 50, 40);

	start_offsets(30, 40);
	SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(hp.x, hp.y));
	wheel_message(0, MK_SHIFT, hp);
	pump();
	offsets("Shift + vertical wheel over horizontal bar moves X", 60, 50, 50, 40);

	start_offsets(30, 40);
	SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(outside.x, outside.y));
	wheel_message(0, 0, vp);
	pump();
	offsets("vertical wheel targets its screen point, not the last mouse move", 60, 50, 30, 60);

	start_offsets(30, 40);
	SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(vp.x, vp.y));
	wheel_message(1, 0, outside);
	pump();
	offsets("horizontal wheel can target the outer frame without a mouse move", 91, 50, 30, 40);

	start_offsets(max_x, 40);
	wheel_message(0, MK_SHIFT, vp);
	pump();
	offsets("Shift + wheel chains at the inner X edge", 91, 50, max_x, 40);

	RECT old_window = {0};
	CHECK(GetWindowRect(window, &old_window));
	CHECK(SetWindowPos(window, NULL, -WIDTH - 20, -HEIGHT - 50, 0, 0,
		SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE));
	pump();
	POINT screen = hp;
	CHECK(ClientToScreen(window, &screen) && screen.x < 0 && screen.y < 0);
	xge_input_event_t event = {0};
	wheel_message(1, MK_SHIFT | MK_CONTROL, hp);
	CHECK(xgeInputEventGet(&event) == 1 && event.iType == XGE_EVENT_MOUSE_WHEEL);
	CHECK(event.fX == hp.x && event.fY == hp.y && event.fDX == -1 && event.fDY == 0);
	CHECK((event.iModifiers & (XGE_KEY_MOD_SHIFT | XGE_KEY_MOD_CTRL)) ==
		(XGE_KEY_MOD_SHIFT | XGE_KEY_MOD_CTRL));
	CHECK(xgeInputEventGet(&event) == 0);
	CHECK(SetWindowPos(window, NULL, old_window.left, old_window.top, 0, 0,
		SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE));
	pump();
}

static int frame(void* user)
{
	(void)user;
	xui_widget root, outer_viewport;
	RECT client;
	xui_scroll_frame_desc_t desc = {.iSize = sizeof(desc),
		.iPolicyX = XUI_SCROLLBAR_POLICY_ALWAYS, .iPolicyY = XUI_SCROLLBAR_POLICY_ALWAYS,
		.iWheelAxis = XUI_WHEEL_AXIS_BOTH, .fContentWidth = 500, .fContentHeight = 460,
		.fWheelStep = 31};
	window = (HWND)xgePlatformNativeHandle();
	REQUIRE(window && IsWindow(window));
	ShowWindow(window, SW_HIDE);
	REQUIRE(GetClientRect(window, &client) && client.right == WIDTH && client.bottom == HEIGHT);
	REQUIRE(xuiCreate(&ui) == XUI_OK && xuiSetViewportSize(ui, WIDTH, HEIGHT) == XUI_OK);
	REQUIRE(xuiWidgetCreate(ui, &root) == XUI_OK && xuiSetRootWidget(ui, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiScrollFrameCreate(ui, &outer, &desc) == XUI_OK && xuiWidgetAddChild(root, outer) == XUI_OK &&
		xuiWidgetSetRect(outer, (xui_rect_t){20, 20, 275, 215}) == XUI_OK);
	outer_viewport = xuiScrollFrameGetViewportWidget(outer);
	desc.fContentWidth = 400;
	desc.fContentHeight = 360;
	desc.fWheelStep = 20;
	REQUIRE(outer_viewport && xuiScrollFrameCreate(ui, &inner, &desc) == XUI_OK &&
		xuiWidgetAddChild(outer_viewport, inner) == XUI_OK &&
		xuiWidgetSetRect(inner, (xui_rect_t){40, 35, 150, 110}) == XUI_OK && xuiLayout(ui) == XUI_OK);
	viewport = xuiScrollFrameGetViewportWidget(inner);
	horizontal = xuiScrollFrameGetHScrollBarWidget(inner);
	vertical = xuiScrollFrameGetVScrollBarWidget(inner);
	REQUIRE(viewport && horizontal && vertical);
	ran = 1;
	pump();
	native_wheel();
	native_wheel_message_metadata();
	native_keys_and_capture();
done:
	if (ui) xuiDestroy(ui);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-ScrollFrame-Test-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	xge_desc_t desc = {.sTitle = "XUI ScrollFrame Win32 test", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("ScrollFrame Win32: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
