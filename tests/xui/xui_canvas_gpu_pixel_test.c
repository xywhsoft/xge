#include "xge.h"
#include "xui.h"

#include <windows.h>
#include <stdio.h>

enum { WIDTH = 112, HEIGHT = 96, BACKING_W = 128, BACKING_H = 112 };
static const uint32_t outside = XUI_COLOR_RGBA(13, 24, 35, 255);
static const uint32_t paper = XUI_COLOR_RGBA(218, 231, 247, 255);
static const uint32_t vertical = XUI_COLOR_RGBA(182, 29, 67, 255);
static const uint32_t horizontal = XUI_COLOR_RGBA(32, 147, 90, 255);
static const uint32_t ink = XUI_COLOR_RGBA(42, 59, 205, 255);
static const xui_rect_t stripeX = {29, 1, 9, 94};
static const xui_rect_t stripeY = {4, 36, 99, 7};
static const xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
static unsigned char display[HEIGHT][WIDTH][4], backing[BACKING_H][BACKING_W][4];
static int failures, checks, ran;

#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, \
	fprintf(stderr, "Canvas GPU line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) goto done; } while (0)
#define OK(expr) ((expr) == XUI_OK)

static int contains(xui_rect_t rect, int x, int y)
{
	return x >= rect.fX && x < rect.fX + rect.fW && y >= rect.fY && y < rect.fY + rect.fH;
}

static uint32_t rgba(const unsigned char pixel[4])
{
	return XUI_COLOR_RGBA(pixel[0], pixel[1], pixel[2], pixel[3]);
}

static int expect_color(const unsigned char pixel[4], uint32_t expected)
{
	const uint32_t actual = rgba(pixel);
	if (actual == expected) return 1;
	fprintf(stderr, "Canvas GPU color: expected %08x, got %08x\n", (unsigned)expected, (unsigned)actual);
	return 0;
}

static int read_display(xui_context ui, xui_proxy proxy, xui_surface target)
{
	return OK(proxy->surfaceClear(proxy, target, outside)) && OK(xuiRender(ui, target, &full, 1)) &&
		OK(proxy->surfaceReadRGBA(proxy, target, display, WIDTH * 4));
}

static int matches_view(xui_rect_t view, int sx, int sy, int small)
{
	for (int y = 0; y < HEIGHT; ++y) {
		for (int x = 0; x < WIDTH; ++x) {
			int sourceX = x - view.fX + sx, sourceY = y - view.fY + sy;
			uint32_t expected = outside;
			if (contains(view, x, y) && (!small || (sourceX < 19 && sourceY < 17))) {
				expected = paper;
				if (!small && contains(stripeY, sourceX, sourceY)) expected = horizontal;
				else if (!small && contains(stripeX, sourceX, sourceY)) expected = vertical;
			}
			const uint32_t actual = rgba(display[y][x]);
			if (expected == actual) continue;
			fprintf(stderr, "Canvas GPU (%d,%d) src=(%d,%d) small=%d: expected %08x, got %08x\n",
				x, y, sourceX, sourceY, small, (unsigned)expected, (unsigned)actual);
			return 0;
		}
	}
	return 1;
}

static int mouse(xui_context ui, HWND window, UINT message, WPARAM buttons, int x, int y)
{
	SendMessageW(window, message, buttons, MAKELPARAM(x, y));
	return OK(xuiProxyXgePumpInput(ui)) && OK(xuiDispatchPendingEvents(ui));
}

static int set_accessible_offset(xui_widget bar, int verticalAxis, double offset)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	const xui_accessible_value_t value = {.iSize = sizeof(value),
		.iType = XUI_ACCESSIBLE_VALUE_NUMBER, .fNumber = offset};
	return bar && OK(xuiWidgetGetAccessibleNode(bar, 0, &node)) && node.iRole == XUI_ACCESSIBLE_ROLE_SCROLLBAR &&
		!(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) &&
		(!!(node.iState & XUI_ACCESSIBLE_STATE_VERTICAL) == verticalAxis) &&
		node.tRange.fMin == 0 && node.tRange.fMax >= offset &&
		OK(xuiWidgetPerformAccessibleAction(bar, node.iId, XUI_ACCESSIBLE_ACTION_SET_VALUE, &value)) &&
		OK(xuiWidgetGetAccessibleNode(bar, 0, &node)) && node.tRange.fValue == offset;
}

static void test_scale(HWND window, float scale)
{
	xui_context ui = NULL;
	xui_widget root = NULL, canvas = NULL, viewport = NULL;
	xui_surface target = NULL;
	xui_proxy_t proxy = xuiProxyXge();
	const xui_canvas_desc_t desc = {.iSize = sizeof(desc), .fCanvasWidth = BACKING_W, .fCanvasHeight = BACKING_H,
		.iPolicyX = XUI_SCROLLBAR_POLICY_HIDDEN, .iPolicyY = XUI_SCROLLBAR_POLICY_HIDDEN,
		.bPenEnabled = 1, .fPenWidth = 7, .iPenColor = ink, .iBackgroundColor = outside};
	const xui_surface_desc_t targetDesc = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
		WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	REQUIRE(OK(xuiCreate(&ui)) && OK(xuiSetProxy(ui, &proxy)) && OK(xuiSetViewportSize(ui, WIDTH, HEIGHT)) &&
		OK(xuiSetVirtualDpi(ui, scale)) && OK(xuiWidgetCreate(ui, &root)) && OK(xuiSetRootWidget(ui, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiCanvasCreate(ui, &canvas, &desc)) && OK(xuiWidgetAddChild(root, canvas)) &&
		OK(xuiWidgetSetRect(canvas, (xui_rect_t){9, 12, 80, 63})) &&
		OK(xuiCanvasSetColors(canvas, outside, 0, ink)));
	viewport = xuiCanvasGetViewportWidget(canvas);
	REQUIRE(viewport && OK(xuiWidgetSetPadding(viewport, (xui_thickness_t){3, 5, 7, 9})) &&
		OK(xuiLayout(ui)) && OK(proxy.surfaceCreate(&proxy, &target, &targetDesc)));
	const xui_rect_t content = xuiWidgetGetContentRect(viewport), world = xuiWidgetGetWorldRect(viewport);
	const xui_rect_t view = {world.fX + content.fX, world.fY + content.fY, content.fW, content.fH};
	REQUIRE(view.fX > 0 && view.fY > 0 && view.fW >= 48 && view.fH >= 40 &&
		view.fX + view.fW < WIDTH && view.fY + view.fH < HEIGHT);
	REQUIRE(OK(xuiCanvasClear(canvas, paper)) && OK(xuiCanvasDrawRectFill(canvas, stripeX, vertical)) &&
		OK(xuiCanvasDrawRectFill(canvas, stripeY, horizontal)));
	REQUIRE(OK(xuiCanvasSetOffset(canvas, 12.25f, 9.25f)) && read_display(ui, &proxy, target));
	REQUIRE(matches_view(view, 12, 9, 0));
	REQUIRE(OK(xuiCanvasSetOffset(canvas, 12.5f, 9.5f)) && read_display(ui, &proxy, target));
	REQUIRE(matches_view(view, 13, 10, 0));
	REQUIRE(read_display(ui, &proxy, target) && matches_view(view, 13, 10, 0));
	xui_render_stats_t stats = {0};
	REQUIRE(OK(xuiGetRenderStats(ui, &stats)) && stats.iUpdatedCaches == 0);

	const int px = view.fX + 8, py = view.fY + 21;
	REQUIRE(OK(xuiProxyXgePumpInput(ui)) && mouse(ui, window, WM_LBUTTONDOWN, MK_LBUTTON, px, py));
	REQUIRE(xuiGetPointerCapture(ui) == viewport && GetCapture() == window);
	REQUIRE(OK(xuiCanvasSetOffset(canvas, 13.25f, 10.25f)) && xuiGetPointerCapture(ui) == viewport);
	const int draws = xuiCanvasGetDrawCount(canvas);
	REQUIRE(mouse(ui, window, WM_MOUSEMOVE, MK_LBUTTON, px + 15, py) &&
		xuiCanvasGetDrawCount(canvas) == draws + 1);
	REQUIRE(OK(xuiCanvasSetOffset(canvas, 13.5f, 10.5f)) && read_display(ui, &proxy, target));
	REQUIRE(xuiGetPointerCapture(ui) == NULL);
	REQUIRE(mouse(ui, window, WM_MOUSEMOVE, MK_LBUTTON, px + 22, py) &&
		mouse(ui, window, WM_LBUTTONUP, 0, px + 22, py) && GetCapture() == NULL &&
		xuiCanvasGetDrawCount(canvas) == draws + 1);
	xui_surface surface = xuiCanvasGetSurface(canvas);
	REQUIRE(surface && OK(proxy.surfaceReadRGBA(&proxy, surface, backing, BACKING_W * 4)));
	REQUIRE(expect_color(backing[31][21], ink));
	REQUIRE(expect_color(backing[31][31], ink));
	REQUIRE(expect_color(backing[31][43], paper));
	REQUIRE(read_display(ui, &proxy, target) && expect_color(display[py - 1][px - 1], ink) &&
		expect_color(display[py - 1][px + 9], ink) && expect_color(display[py - 1][px + 21], paper));
	REQUIRE(OK(xuiCanvasSetCanvasSize(canvas, 19, 17)) && read_display(ui, &proxy, target));
	REQUIRE(matches_view(view, 0, 0, 1));
	REQUIRE(OK(xuiCanvasSetCanvasSize(canvas, BACKING_W, BACKING_H)) &&
		OK(xuiCanvasSetScrollbarPolicy(canvas, XUI_SCROLLBAR_POLICY_ALWAYS, XUI_SCROLLBAR_POLICY_ALWAYS)) &&
		OK(xuiRenderPrepare(ui)));
	xui_widget scroll = xuiCanvasGetFrameWidget(canvas);
	REQUIRE(set_accessible_offset(xuiScrollFrameGetHScrollBarWidget(scroll), 0, 7));
	REQUIRE(set_accessible_offset(xuiScrollFrameGetVScrollBarWidget(scroll), 1, 9));
	float offsetX, offsetY;
	REQUIRE(OK(xuiCanvasGetOffset(canvas, &offsetX, &offsetY)) && offsetX == 7 && offsetY == 9);
	printf("Canvas GPU %.2fx: clip, fractional scroll, idle cache, pen, resize and accessible offsets passed\n", scale);
done:
	if (ui) xuiDestroy(ui);
	if (target) proxy.surfaceDestroy(&proxy, target);
}

static int frame(void* user)
{
	(void)user;
	int status = xgeBegin();
	if (status == XGE_OK) {
		HWND window = (HWND)xgePlatformNativeHandle();
		if (CHECK(window && IsWindow(window))) {
			ran = 1;
			ShowWindow(window, SW_HIDE);
			const float scales[] = {1.0f, 1.25f, 2.0f};
			for (unsigned i = 0; i < sizeof(scales) / sizeof(scales[0]); ++i) test_scale(window, scales[i]);
		}
		status = xgeEnd();
	}
	xgeQuit();
	return status;
}

int main(void)
{
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-Canvas-GPU-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "Canvas GPU pixel test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Canvas GPU: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
