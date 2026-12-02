#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>

enum { WIDTH = 360, HEIGHT = 256 };
static const uint32_t marker = XUI_COLOR_RGBA(219, 31, 103, 255);
static const uint32_t outside = XUI_COLOR_RGBA(12, 25, 37, 255);
static const xui_chart_point_t points[] = {
	{.x = 4, .y = 22, .label = "zero"}, {.x = 3, .y = 34, .label = "one"},
	{.x = 1, .y = 45, .label = "two"}, {.x = 0, .y = 57, .label = "three"},
	{.x = 2, .y = 68, .label = "four"}
};
static unsigned char pixels[HEIGHT][WIDTH][4];
static int checks, failures, setup_failures, ran;

typedef struct fixture_t {
	HWND window;
	xui_context ui;
	xui_widget chart, parent;
	xui_proxy_t proxy;
	xui_surface target;
	int menus;
	xui_chart_hit_t hit;
	float menu_x, menu_y;
} fixture_t;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "Chart Win32 line %d: %s\n", __LINE__, #expr); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { ++setup_failures; \
	fprintf(stderr, "Chart Win32 setup line %d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

static int context_menu(xui_widget widget, const xui_chart_hit_t* hit, float x, float y, void* user)
{
	fixture_t* f = user;
	(void)widget;
	++f->menus;
	f->hit = *hit;
	f->menu_x = x;
	f->menu_y = y;
	return XUI_EVENT_DISPATCH_STOP;
}

static int pump(fixture_t* f)
{
	return OK(xuiProxyXgePumpInputRect(f->ui, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->ui));
}

static int mouse(fixture_t* f, UINT msg, WPARAM keys, POINT at)
{
	SendMessageW(f->window, msg, keys, MAKELPARAM(at.x, at.y));
	return pump(f);
}

static int right_click(fixture_t* f, POINT at)
{
	return mouse(f, WM_RBUTTONDOWN, MK_RBUTTON, at) && mouse(f, WM_RBUTTONUP, 0, at);
}

static int read_pixels(fixture_t* f)
{
	const xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	return OK(f->proxy.surfaceClear(&f->proxy, f->target, outside)) &&
		OK(xuiRender(f->ui, f->target, &full, 1)) &&
		OK(f->proxy.surfaceReadRGBA(&f->proxy, f->target, pixels, WIDTH * 4));
}

static uint32_t color_at(POINT at)
{
	if (at.x < 0 || at.x >= WIDTH || at.y < 0 || at.y >= HEIGHT) return 0;
	const unsigned char* p = pixels[at.y][at.x];
	return XUI_COLOR_RGBA(p[0], p[1], p[2], p[3]);
}

static POINT to_world(fixture_t* f, xui_vec2_t at)
{
	const xui_rect_t world = xuiWidgetGetWorldRect(f->chart);
	return (POINT){lroundf(world.fX + at.fX), lroundf(world.fY + at.fY)};
}

static xui_vec2_t project(fixture_t* f, double x, double y)
{
	xui_vec2_t at = {0};
	CHECK(OK(xuiChartDataToPixel(f->chart, x, y, &at)));
	return at;
}

static void bar_geometry(fixture_t* f, int direction, int mode)
{
	const xui_chart_point_t first[] = {{.y = 18}, {.y = -18}};
	const xui_chart_point_t second[] = {{.y = 32}, {.y = -32}};
	const int horizontal = direction == XUI_CHART_BAR_HORIZONTAL;
	const int stacked = mode == XUI_CHART_BAR_STACKED;
	const double end = stacked ? 50 : 32;
	const double min = end - 10;
	const double max = end + 15;
	int series = -1;
	REQUIRE(OK(xuiChartClearSeries(f->chart)) &&
		OK(xuiChartSetBarDirection(f->chart, direction)) && OK(xuiChartSetBarMode(f->chart, mode)) &&
		OK(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_BAR, "First", &series)) &&
		OK(xuiChartSetSeriesData(f->chart, series, first, 2)) &&
		OK(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_BAR, "Second", &series)) && series == 1 &&
		OK(xuiChartSetSeriesData(f->chart, series, second, 2)) &&
		OK(xuiChartSetSeriesColor(f->chart, series, marker)) &&
		(horizontal ? OK(xuiChartSetViewRange(f->chart, min, max, -1, 2)) :
			OK(xuiChartSetViewRange(f->chart, -1, 2, min, max))) && read_pixels(f));

	const xui_rect_t plot = xuiChartGetPlotRect(f->chart);
	const xui_rect_t world = xuiWidgetGetWorldRect(f->chart);
	const float slot = (horizontal ? plot.fH : plot.fW) / 2.0f;
	xui_vec2_t center = horizontal ? project(f, (min + end) / 2, 0) : project(f, 0, (min + end) / 2);
	if (!stacked) {
		if (horizontal) center.fY += slot * 0.18f;
		else center.fX += slot * 0.18f;
	}
	const POINT at = to_world(f, center);
	xui_chart_hit_t hit = {0};
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	xui_accessible_node_t hidden = {.iSize = sizeof(hidden)};
	CHECK(color_at(at) == marker);
	CHECK(OK(xuiChartHitTest(f->chart, center.fX, center.fY, &hit)) &&
		hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == 1 && hit.iItem == 0);
	/* Projected data is fractional; paint and hit rectangles use integer pixels. */
	CHECK(fabsf(hit.fX - center.fX) < 2.0f && fabsf(hit.fY - center.fY) < 2.0f &&
		hit.fX == hit.tRect.fX + hit.tRect.fW * 0.5f && hit.fY == hit.tRect.fY + hit.tRect.fH * 0.5f &&
		color_at(to_world(f, (xui_vec2_t){hit.fX, hit.fY})) == marker);
	CHECK(horizontal ? hit.tRect.fX == plot.fX && fabsf(hit.tRect.fW - plot.fW * 0.4f) < 2.0f :
		hit.tRect.fY + hit.tRect.fH == plot.fY + plot.fH && fabsf(hit.tRect.fH - plot.fH * 0.4f) < 2.0f);
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, 3, &node)) &&
		!(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && node.iColumn == 1 && node.iRow == 0 &&
		node.tBounds.fX == world.fX + hit.tRect.fX && node.tBounds.fY == world.fY + hit.tRect.fY &&
		node.tBounds.fW == hit.tRect.fW && node.tBounds.fH == hit.tRect.fH);
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, 1, &hidden)) &&
		(hidden.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && hidden.tBounds.fW == 0 && hidden.tBounds.fH == 0);

	const int menus = f->menus;
	CHECK(right_click(f, at) && f->menus == menus + 1 && f->hit.iSeries == 1 && f->hit.iItem == 0 &&
		f->hit.fX == hit.fX && f->hit.fY == hit.fY && f->menu_x == at.x && f->menu_y == at.y);
	CHECK(OK(xuiSetFocusWidget(f->ui, f->chart)));
	SendMessageW(f->window, WM_KEYDOWN, VK_APPS, 0x015d0001);
	CHECK(pump(f));
	SendMessageW(f->window, WM_KEYUP, VK_APPS, (LPARAM)0xc15d0001);
	CHECK(pump(f));
	CHECK(f->menus == menus + 2 && f->hit.iSeries == 1 && f->hit.iItem == 0 &&
		f->hit.fX == hit.fX && f->hit.fY == hit.fY &&
		f->menu_x == node.tBounds.fX && f->menu_y == node.tBounds.fY + node.tBounds.fH);
	CHECK(hidden.iId != 0 && OK(xuiWidgetPerformAccessibleAction(f->chart, hidden.iId,
		XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL)) &&
		OK(xuiWidgetGetAccessibleNode(f->chart, 1, &hidden)) &&
		!(hidden.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && hidden.tBounds.fW > 0 && hidden.tBounds.fH > 0 &&
		OK(xuiChartHitTest(f->chart, hidden.tBounds.fX - world.fX + hidden.tBounds.fW * 0.5f,
			hidden.tBounds.fY - world.fY + hidden.tBounds.fH * 0.5f, &hit)) &&
		hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == 0 && hit.iItem == 0);
cleanup:
	return;
}

static void projection(fixture_t* f, int axis, int lod)
{
	REQUIRE(OK(xuiChartSetXAxis(f->chart, axis)) && OK(xuiChartSetLodThreshold(f->chart, lod)) &&
		OK(xuiChartSetViewRange(f->chart, -1, 5, 0, 100)) && read_pixels(f));
	int painted = 0, expected = 0;
	for (int i = 0; i < (int)(sizeof(points) / sizeof(points[0])); ++i) {
		const double x = axis == XUI_CHART_AXIS_CATEGORY ? i : points[i].x;
		const xui_vec2_t projected = project(f, x, points[i].y);
		const POINT at = to_world(f, projected);
		const int sampled = !lod || i % 2 == 0;
		const int has_pixel = color_at(at) == marker;
		xui_chart_hit_t hit;
		CHECK(has_pixel == sampled);
		CHECK(OK(xuiChartHitTest(f->chart, projected.fX, projected.fY, &hit)) &&
			(sampled ? hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == 0 && hit.iItem == i &&
				hit.fX == projected.fX && hit.fY == projected.fY : hit.iPart == XUI_CHART_HIT_NONE));
		painted += has_pixel;
		expected += sampled;
		if (axis == XUI_CHART_AXIS_CATEGORY) {
			const xui_vec2_t raw = project(f, points[i].x, points[i].y);
			CHECK(color_at(to_world(f, raw)) != marker);
			CHECK(OK(xuiChartHitTest(f->chart, raw.fX, raw.fY, &hit)) && hit.iPart == XUI_CHART_HIT_NONE);
		}
	}
	CHECK(xuiChartGetLastLodStride(f->chart) == (lod ? 2 : 1));
	xui_render_stats_t stats = {0};
	CHECK(read_pixels(f) && OK(xuiGetRenderStats(f->ui, &stats)) && stats.iUpdatedCaches == 0);
	printf("  %s-axis LOD=%d: %d/%d projected centers painted\n",
		axis == XUI_CHART_AXIS_CATEGORY ? "category" : "value", lod, painted, expected);
cleanup:
	return;
}

static void routing_and_accessibility(fixture_t* f)
{
	const xui_vec2_t projected = project(f, 2, points[2].y);
	const POINT at = to_world(f, projected);
	const POINT raw = to_world(f, project(f, points[2].x, points[2].y));
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	int menus = f->menus;
	CHECK(xuiWidgetGetAccessibleNodeCount(f->chart) == 6 &&
		OK(xuiWidgetGetAccessibleNode(f->chart, 3, &node)) &&
		node.iRole == XUI_ACCESSIBLE_ROLE_LIST_ITEM && node.iRow == 2 &&
		!(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) &&
		node.tBounds.fX + node.tBounds.fW / 2 == at.x && node.tBounds.fY + node.tBounds.fH / 2 == at.y);
	CHECK(right_click(f, at));
	CHECK(f->menus == ++menus && f->hit.iPart == XUI_CHART_HIT_SERIES && f->hit.iItem == 2 &&
		f->menu_x == at.x && f->menu_y == at.y);
	CHECK(right_click(f, raw));
	CHECK(f->menus == ++menus && f->hit.iPart == XUI_CHART_HIT_NONE);
	CHECK(OK(xuiSetFocusWidget(f->ui, f->chart)));
	SendMessageW(f->window, WM_KEYDOWN, VK_APPS, 0x015d0001);
	CHECK(pump(f));
	SendMessageW(f->window, WM_KEYUP, VK_APPS, (LPARAM)0xc15d0001);
	CHECK(pump(f));
	CHECK(f->menus == ++menus && f->hit.iPart == XUI_CHART_HIT_SERIES && f->hit.iItem == 2 &&
		f->menu_x == node.tBounds.fX && f->menu_y == node.tBounds.fY + node.tBounds.fH);

	const POINT clipped = to_world(f, project(f, 4, points[4].y));
	xui_rect_t parent = xuiWidgetGetRect(f->parent);
	parent.fW = clipped.x - xuiWidgetGetWorldRect(f->parent).fX - 15;
	CHECK(OK(xuiWidgetSetRect(f->parent, parent)) && OK(xuiLayout(f->ui)) && read_pixels(f));
	CHECK(color_at(at) == marker);
	CHECK(color_at(clipped) == outside);
	CHECK(xuiHitTest(f->ui, at.x, at.y, XUI_WIDGET_HIT_DEFAULT) == f->chart &&
		xuiHitTest(f->ui, clipped.x, clipped.y, XUI_WIDGET_HIT_DEFAULT) != f->chart);
	CHECK(right_click(f, clipped) && f->menus == menus);
}

static void gestures(fixture_t* f)
{
	const xui_rect_t plot = xuiChartGetPlotRect(f->chart);
	const xui_vec2_t middle = {plot.fX + plot.fW * 0.35f, plot.fY + plot.fH * 0.5f};
	const POINT at = to_world(f, middle);
	POINT screen = at;
	const xui_rect_t world = xuiWidgetGetWorldRect(f->chart);
	const float x = at.x - world.fX, y = at.y - world.fY;
	const POINT displaced = {at.x + 24, at.y - 16};
	double x0 = 0, y0 = 0, x1 = 0, y1 = 0, start = 0, next = 0;
	CHECK(OK(xuiChartSetViewRange(f->chart, 0.5, 3.5, 12, 60)));
	CHECK(OK(xuiChartPixelToData(f->chart, x, y, &x0, &y0)) && ClientToScreen(f->window, &screen));
	CHECK(mouse(f, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), screen));
	CHECK(OK(xuiChartPixelToData(f->chart, x, y, &x1, &y1)) && fabs(x1 - x0) < 1e-8 && fabs(y1 - y0) < 1e-8);
	CHECK(xuiChartGetViewRange(f->chart, &start, NULL, NULL, NULL) == 1 && start > 0.5);
	CHECK(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, at) && GetCapture() == f->window &&
		xuiGetPointerCapture(f->ui) == f->chart);
	CHECK(mouse(f, WM_LBUTTONUP, 0, displaced) && !GetCapture() && !xuiGetPointerCapture(f->ui));
	CHECK(xuiChartGetViewRange(f->chart, &next, NULL, NULL, NULL) == 1 && next < start);
	CHECK(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, at) && GetCapture() == f->window &&
		xuiGetPointerCapture(f->ui) == f->chart);
	SendMessageW(f->window, WM_CANCELMODE, 0, 0);
	CHECK(pump(f) && !GetCapture() && !xuiGetPointerCapture(f->ui));
	CHECK(mouse(f, WM_LBUTTONUP, 0, displaced));
	CHECK(xuiChartGetViewRange(f->chart, &start, NULL, NULL, NULL) == 1 && start == next);
	CHECK(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, at) && GetCapture() == f->window &&
		xuiGetPointerCapture(f->ui) == f->chart);
	/* The host HWND owns the physical button until release, independent of the widget. */
	CHECK(OK(xuiWidgetDestroyChecked(f->chart)) && pump(f) && !xuiGetPointerCapture(f->ui));
	CHECK(mouse(f, WM_LBUTTONUP, 0, displaced) && !GetCapture() && !xuiGetPointerCapture(f->ui));
}

static void run(HWND window, float scale)
{
	fixture_t f = {.window = window, .proxy = xuiProxyXge()};
	xui_widget root = NULL;
	int series = -1;
	xui_context_desc_t config;
	const xui_surface_desc_t surface = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
		WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xuiContextDescDefault(&config);
	config.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	REQUIRE(OK(xuiCreateEx(&config, &f.ui)) && OK(xuiSetProxy(f.ui, &f.proxy)) &&
		OK(xuiSetViewportSize(f.ui, WIDTH, HEIGHT)) && OK(xuiSetVirtualDpi(f.ui, scale)) &&
		OK(xuiWidgetCreate(f.ui, &root)) && OK(xuiSetRootWidget(f.ui, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiWidgetCreate(f.ui, &f.parent)) && OK(xuiWidgetAddChild(root, f.parent)) &&
		OK(xuiWidgetSetLayoutType(f.parent, XUI_LAYOUT_MANUAL)) &&
		OK(xuiWidgetSetRect(f.parent, (xui_rect_t){18, 15, 325, 229})) &&
		OK(xuiWidgetSetOverflow(f.parent, XUI_OVERFLOW_HIDDEN)) &&
		OK(xuiChartCreate(f.ui, &f.chart, NULL)) && OK(xuiWidgetAddChild(f.parent, f.chart)) &&
		OK(xuiWidgetSetRect(f.chart, (xui_rect_t){14, 10, 300, 212})));
	REQUIRE(OK(xuiChartSetLegendVisible(f.chart, 0)) && OK(xuiChartSetTooltipVisible(f.chart, 0)) &&
		OK(xuiChartSetContextMenu(f.chart, context_menu, &f)) &&
		OK(xuiLayout(f.ui)) && OK(f.proxy.surfaceCreate(&f.proxy, &f.target, &surface)) && pump(&f));
	printf("Chart Win32 %.2fx\n", scale);
	for (int direction = XUI_CHART_BAR_VERTICAL; direction <= XUI_CHART_BAR_HORIZONTAL; ++direction) {
		for (int mode = XUI_CHART_BAR_GROUPED; mode <= XUI_CHART_BAR_STACKED; ++mode) {
			bar_geometry(&f, direction, mode);
		}
	}
	REQUIRE(OK(xuiChartClearSeries(f.chart)) && xuiChartGetXAxis(f.chart) == XUI_CHART_AXIS_CATEGORY &&
		OK(xuiChartAddSeries(f.chart, XUI_CHART_SERIES_SCATTER, "Scatter", &series)) && series == 0 &&
		OK(xuiChartSetSeriesData(f.chart, series, points, sizeof(points) / sizeof(points[0]))) &&
		OK(xuiChartSetSeriesColor(f.chart, series, marker)) &&
		OK(xuiChartSetSeriesSymbol(f.chart, series, XUI_CHART_SYMBOL_RECT)) &&
		OK(xuiChartSetSeriesSymbolSize(f.chart, series, 10)));
	projection(&f, XUI_CHART_AXIS_CATEGORY, 0);
	projection(&f, XUI_CHART_AXIS_VALUE, 0);
	projection(&f, XUI_CHART_AXIS_CATEGORY, 3);
	routing_and_accessibility(&f);
	gestures(&f);
cleanup:
	if (f.ui) CHECK(OK(xuiDestroyChecked(f.ui)));
	if (f.target) f.proxy.surfaceDestroy(&f.proxy, f.target);
}

static int frame(void* user)
{
	(void)user;
	int status = xgeBegin();
	if (status == XGE_OK) {
		HWND window = (HWND)xgePlatformNativeHandle();
		if (window && IsWindow(window)) {
			ShowWindow(window, SW_HIDE);
			ran = 1;
			run(window, 1.0f);
			run(window, 1.25f);
			run(window, 2.0f);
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
	snprintf(name, sizeof(name), "XUI-Chart-Test-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "XUI Chart Win32 projection", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Chart Win32 projection: %d checks, %d failures, %d setup failures; frame=%d status=%d\n",
		checks, failures, setup_failures, ran, status);
	return status != XGE_OK || !ran || setup_failures ? 2 : failures != 0;
}
