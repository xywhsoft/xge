#include "xge.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 360, HEIGHT = 270 };
static HWND window;
static xui_context ui;
static xui_widget canvas, viewport;
static xui_test_proxy_state_t proxy;
static int checks, failures, ran;

#define FAIL(expr) do { ++failures; \
	fprintf(stderr, "Canvas Win32 line %d: %s\n", __LINE__, #expr); } while (0)
#define CHECK(expr) do { ++checks; if (!(expr)) FAIL(expr); } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)
#define REQUIRE(expr) do { ++checks; if (!(expr)) { FAIL(expr); goto done; } } while (0)

static void mouse(UINT message, WPARAM buttons, POINT at)
{
	SendMessageW(window, message, buttons, MAKELPARAM(at.x, at.y));
	OK(xuiProxyXgePumpInput(ui));
	OK(xuiDispatchPendingEvents(ui));
}

static void wheel(UINT message, int delta, POINT at)
{
	CHECK(ClientToScreen(window, &at));
	mouse(message, MAKEWPARAM(MK_LBUTTON, delta), at);
}

static POINT down(void)
{
	const xui_rect_t world = xuiWidgetGetWorldRect(viewport);
	const xui_rect_t content = xuiWidgetGetContentRect(viewport);
	const POINT at = {world.fX + content.fX + 15, world.fY + content.fY + 20};
	int draws = xuiCanvasGetDrawCount(canvas);
	mouse(WM_LBUTTONDOWN, MK_LBUTTON, at);
	CHECK(xuiGetPointerCapture(ui) == viewport && GetCapture() == window);
	CHECK(xuiCanvasGetDrawCount(canvas) == draws + 1);
	return at;
}

static void up(POINT at)
{
	mouse(WM_LBUTTONUP, 0, at);
	CHECK(xuiGetPointerCapture(ui) == NULL && GetCapture() == NULL);
}

static void expect_view(float x, float y, float sx, float sy, int marks, const char* label)
{
	float actualX = -1, actualY = -1;
	OK(xuiCanvasGetOffset(canvas, &actualX, &actualY));
	OK(xuiRenderPrepare(ui));
	xui_surface cache = xuiWidgetGetCacheSurface(viewport, xuiWidgetGetStateId(viewport));
	CHECK(cache != NULL);
	if (!cache) return;
	xui_rect_t src = xuiTestSurfaceGetLastSrc(cache);
	xui_rect_t dst = xuiTestSurfaceGetLastDst(cache);
	xui_rect_t content = xuiWidgetGetContentRect(viewport);
	printf("%s: raw=(%g,%g) blit=(%d,%d %dx%d) capture=%d marks=%d\n",
		label, actualX, actualY, src.fX, src.fY, src.fW, src.fH,
		xuiGetPointerCapture(ui) == viewport, marks);
	CHECK(actualX == x && actualY == y && src.fX == sx && src.fY == sy);
	CHECK(src.fW == content.fW && src.fH == content.fH &&
		dst.fX == content.fX && dst.fY == content.fY && dst.fW == src.fW && dst.fH == src.fH);
}

static void expect_point(float x, float y)
{
	float actualX, actualY;
	xuiTestProxyGetLastPoint(&proxy, &actualX, &actualY);
	CHECK(actualX == x && actualY == y);
}

static void test_wheel(int horizontal)
{
	const UINT message = horizontal ? WM_MOUSEHWHEEL : WM_MOUSEWHEEL;
	const int delta = horizontal ? WHEEL_DELTA / 8 : -WHEEL_DELTA / 8;
	OK(xuiCanvasSetOffset(canvas, 20, 10));
	OK(xuiRenderPrepare(ui));
	POINT at = down();
	expect_point(35, 30);
	int changes = xuiCanvasGetChangeCount(canvas);
	int draws = xuiCanvasGetDrawCount(canvas);

	wheel(message, delta, at);
	CHECK(xuiCanvasGetChangeCount(canvas) == changes + 1);
	int captured = xuiGetPointerCapture(ui) == viewport;
	at.x += 3;
	mouse(WM_MOUSEMOVE, MK_LBUTTON, at);
	int marks = xuiCanvasGetDrawCount(canvas) - draws;
	expect_view(horizontal ? 20.25f : 20, horizontal ? 10 : 10.25f, 20, 10, marks,
		horizontal ? "horizontal same-pixel wheel" : "vertical same-pixel wheel");
	CHECK(captured && xuiGetPointerCapture(ui) == viewport && marks == 1);
	up(at);

	/* Start a fresh stroke at the fractional offset to isolate the next wheel event. */
	at = down();
	draws = xuiCanvasGetDrawCount(canvas);
	wheel(message, delta, at);
	CHECK(xuiGetPointerCapture(ui) == NULL && xuiCanvasGetChangeCount(canvas) == changes + 2);
	at.x += 4;
	mouse(WM_MOUSEMOVE, MK_LBUTTON, at);
	up(at);
	marks = xuiCanvasGetDrawCount(canvas) - draws;
	expect_view(horizontal ? 20.5f : 20, horizontal ? 10 : 10.5f,
		horizontal ? 21 : 20, horizontal ? 10 : 11, marks,
		horizontal ? "horizontal pixel-changing wheel" : "vertical pixel-changing wheel");
	CHECK(marks == 0);
	at = down();
	expect_point(horizontal ? 36 : 35, horizontal ? 30 : 31);
	up(at);
}

static void test_clamp_and_canvas_scroll(void)
{
	OK(xuiCanvasSetOffset(canvas, 20, 0));
	OK(xuiRenderPrepare(ui));
	POINT at = down();
	int changes = xuiCanvasGetChangeCount(canvas);
	int draws = xuiCanvasGetDrawCount(canvas);
	wheel(WM_MOUSEWHEEL, WHEEL_DELTA, at);
	CHECK(xuiGetPointerCapture(ui) == viewport && xuiCanvasGetChangeCount(canvas) == changes);
	OK(xuiCanvasScrollBy(canvas, 0, 0.25f));
	int captured = xuiGetPointerCapture(ui) == viewport;
	at.x += 3;
	mouse(WM_MOUSEMOVE, MK_LBUTTON, at);
	int marks = xuiCanvasGetDrawCount(canvas) - draws;
	expect_view(20, 0.25f, 20, 0, marks, "clamped wheel then same-pixel CanvasScrollBy");
	CHECK(captured && xuiGetPointerCapture(ui) == viewport && marks == 1);
	up(at);
}

static void test_resize(void)
{
	OK(xuiCanvasSetOffset(canvas, 999, 999));
	expect_view(140, 120, 140, 120, 0, "at max offset before resize");
	POINT at = down();
	expect_point(155, 140);
	int draws = xuiCanvasGetDrawCount(canvas);
	xui_rect_t before = xuiWidgetGetWorldRect(viewport);
	OK(xuiWidgetSetRect(canvas, (xui_rect_t){12, 16, 220, 170}));
	OK(xuiLayout(ui));
	xui_rect_t after = xuiWidgetGetWorldRect(viewport);
	CHECK(after.fX == before.fX && after.fY == before.fY &&
		after.fW == before.fW + 40 && after.fH == before.fH + 30);
	/* Dispatch before paint: the captured stroke must not connect across the clamp. */
	at.x += 4;
	mouse(WM_MOUSEMOVE, MK_LBUTTON, at);
	CHECK(xuiGetPointerCapture(ui) == NULL);
	up(at);
	int marks = xuiCanvasGetDrawCount(canvas) - draws;
	expect_view(100, 90, 100, 90, marks, "after viewport resize and offset clamp");
	CHECK(marks == 0);
	at = down();
	expect_point(115, 110);
	up(at);
}

static int frame(void* user)
{
	(void)user;
	xui_widget root;
	const xui_canvas_desc_t desc = {.iSize = sizeof(desc), .fCanvasWidth = 320, .fCanvasHeight = 260,
		.iPolicyX = XUI_SCROLLBAR_POLICY_HIDDEN, .iPolicyY = XUI_SCROLLBAR_POLICY_HIDDEN,
		.iWheelAxis = XUI_WHEEL_AXIS_BOTH, .fWheelStep = 2, .bPenEnabled = 1};
	window = (HWND)xgePlatformNativeHandle();
	REQUIRE(window != NULL && IsWindow(window));
	ShowWindow(window, SW_HIDE);
	RECT client;
	REQUIRE(GetClientRect(window, &client) && client.right == WIDTH && client.bottom == HEIGHT);
	xuiTestProxyInit(&proxy);
	REQUIRE(xuiCreate(&ui) == XUI_OK && xuiSetProxy(ui, &proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(ui, WIDTH, HEIGHT) == XUI_OK);
	REQUIRE(xuiWidgetCreate(ui, &root) == XUI_OK && xuiSetRootWidget(ui, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiCanvasCreate(ui, &canvas, &desc) == XUI_OK && xuiWidgetAddChild(root, canvas) == XUI_OK &&
		xuiWidgetSetRect(canvas, (xui_rect_t){12, 16, 180, 140}) == XUI_OK);
	viewport = xuiCanvasGetViewportWidget(canvas);
	REQUIRE(viewport != NULL && xuiWidgetSetPadding(viewport, (xui_thickness_t){5, 7, 9, 11}) == XUI_OK &&
		xuiRenderPrepare(ui) == XUI_OK && xuiProxyXgePumpInput(ui) == XUI_OK);
	ran = 1;
	test_wheel(0);
	test_wheel(1);
	test_clamp_and_canvas_scroll();
	test_resize();
done:
	if (ui) xuiDestroy(ui);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Canvas-Test-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "XUI Canvas Win32 test", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Canvas Win32: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
