#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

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
static enum { PROJECTION, SELECTION, REPLACEMENT, MARKER_BOUNDS } mode;

typedef struct fixture_t {
	HWND window;
	xui_context ui;
	xui_widget chart, parent;
	xui_proxy_t proxy;
	xui_surface target;
	int menus;
	int selection_events;
	uint64_t selection_event_target;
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
		OK(xuiDispatchPendingEvents(f->ui)) && (mode == PROJECTION || OK(xuiUpdate(f->ui, 0)));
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

static int key(fixture_t* f, UINT vk, int repeats)
{
	const unsigned scan = vk == VK_LEFT ? 0x14b : vk == VK_RIGHT ? 0x14d : vk == VK_HOME ? 0x147 :
		vk == VK_END ? 0x14f : vk == VK_APPS ? 0x15d : vk == VK_ESCAPE ? 0x001 : 0;
	BYTE original[256], neutral[256] = {0};
	if (!scan || !GetKeyboardState(original) || !SetKeyboardState(neutral)) return 0;
	const LPARAM down = 1 | ((LPARAM)scan << 16);
	SendMessageW(f->window, WM_KEYDOWN, vk, down);
	int ok = pump(f);
	for (int i = 0; i < repeats; ++i) {
		SendMessageW(f->window, WM_KEYDOWN, vk, down | 0x40000000);
		ok &= pump(f);
	}
	SendMessageW(f->window, WM_KEYUP, vk, down | (LPARAM)0xc0000000u);
	return pump(f) && SetKeyboardState(original) && ok;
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

static void marker_edge(fixture_t* f, int type, xui_vec2_t edge, int dx, int dy)
{
	const xui_vec2_t probe = {edge.fX - dx, edge.fY - dy};
	const POINT at = to_world(f, probe);
	xui_chart_point_t points_at_edge[2] = {0};
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	xui_chart_hit_t hit;
	int series = -1;
	REQUIRE(OK(xuiChartClearSeries(f->chart)) &&
		OK(xuiChartAddSeries(f->chart, type, "Edge marker", &series)) &&
		OK(xuiChartSetSeriesColor(f->chart, series, marker)) &&
		OK(xuiChartSetSeriesSymbol(f->chart, series, XUI_CHART_SYMBOL_RECT)) &&
		OK(xuiChartSetSeriesSymbolSize(f->chart, series, 10)));
	REQUIRE(OK(xuiChartPixelToData(f->chart, edge.fX + 8 * dx, edge.fY + 8 * dy,
		&points_at_edge[0].x, &points_at_edge[0].y)) &&
		OK(xuiChartSetSeriesData(f->chart, series, points_at_edge, 1)) && read_pixels(f));
	CHECK(xuiHitTest(f->ui, at.x, at.y, XUI_WIDGET_HIT_DEFAULT) == f->chart);
	CHECK(color_at(at) != marker);
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, 1, &node)) &&
		(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && node.tBounds.fW == 0 && node.tBounds.fH == 0);
	CHECK(OK(xuiChartHitTest(f->chart, probe.fX, probe.fY, &hit)) && hit.iPart == XUI_CHART_HIT_NONE);
	int menus = f->menus;
	CHECK(right_click(f, at) && f->menus == ++menus && f->hit.iPart == XUI_CHART_HIT_NONE);

	// A farther visible point must still win when the nearest point is fully clipped.
	REQUIRE(OK(xuiChartPixelToData(f->chart, edge.fX - 11 * dx, edge.fY - 11 * dy,
		&points_at_edge[1].x, &points_at_edge[1].y)) &&
		OK(xuiChartSetSeriesData(f->chart, series, points_at_edge, 2)) && read_pixels(f));
	CHECK(color_at(to_world(f, (xui_vec2_t){edge.fX - 11 * dx, edge.fY - 11 * dy})) == marker);
	CHECK(OK(xuiChartHitTest(f->chart, probe.fX, probe.fY, &hit)) &&
		hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == series && hit.iItem == 1);
	CHECK(right_click(f, at) && f->menus == ++menus && f->hit.iPart == XUI_CHART_HIT_SERIES && f->hit.iItem == 1);

	// A partially clipped marker keeps its hit tolerance even when its center is outside.
	REQUIRE(OK(xuiChartPixelToData(f->chart, edge.fX + 2 * dx, edge.fY + 2 * dy,
		&points_at_edge[0].x, &points_at_edge[0].y)) &&
		OK(xuiChartSetSeriesData(f->chart, series, points_at_edge, 1)) && read_pixels(f));
	CHECK(color_at(at) == marker);
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, 1, &node)) &&
		!(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && node.tBounds.fW > 0 && node.tBounds.fH > 0);
	CHECK(OK(xuiChartHitTest(f->chart, probe.fX, probe.fY, &hit)) &&
		hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == series && hit.iItem == 0);
	CHECK(right_click(f, at) && f->menus == ++menus && f->hit.iPart == XUI_CHART_HIT_SERIES && f->hit.iItem == 0);
cleanup:
	return;
}

static void marker_bounds(fixture_t* f)
{
	REQUIRE(OK(xuiChartSetXAxis(f->chart, XUI_CHART_AXIS_VALUE)) &&
		OK(xuiChartSetViewRange(f->chart, 0, 100, 0, 100)));
	const xui_rect_t plot = xuiChartGetPlotRect(f->chart);
	const float mx = plot.fX + plot.fW / 2, my = plot.fY + plot.fH / 2;
	const xui_rect_t parent = xuiWidgetGetRect(f->parent);
	const xui_rect_t child = xuiWidgetGetRect(f->chart);
	const int clipped_right = plot.fX + plot.fW - 24;
	const int types[] = {XUI_CHART_SERIES_LINE, XUI_CHART_SERIES_SCATTER};
	for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
		REQUIRE(OK(xuiWidgetSetRect(f->parent, parent)) && OK(xuiLayout(f->ui)));
		marker_edge(f, types[i], (xui_vec2_t){plot.fX, my}, -1, 0);
		marker_edge(f, types[i], (xui_vec2_t){plot.fX + plot.fW, my}, 1, 0);
		marker_edge(f, types[i], (xui_vec2_t){mx, plot.fY}, 0, -1);
		marker_edge(f, types[i], (xui_vec2_t){mx, plot.fY + plot.fH}, 0, 1);
		xui_rect_t narrow = parent;
		narrow.fW = child.fX + clipped_right;
		REQUIRE(OK(xuiWidgetSetRect(f->parent, narrow)) && OK(xuiLayout(f->ui)));
		marker_edge(f, types[i], (xui_vec2_t){clipped_right, my}, 1, 0);
	}
cleanup:
	return;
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

static void accessibility_event(xui_context ui, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	fixture_t* f = user;
	(void)ui;
	if (widget != f->chart || event->iType != XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED) return;
	++f->selection_events;
	if (mode != REPLACEMENT) return;
	f->selection_event_target = 0;
	const int count = xuiWidgetGetAccessibleNodeCount(widget);
	for (int i = 1; i < count; ++i) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		if (OK(xuiWidgetGetAccessibleNode(widget, i, &node)) && (node.iState & XUI_ACCESSIBLE_STATE_SELECTED)) {
			f->selection_event_target = node.iId;
			break;
		}
	}
}

static int cache_updates(fixture_t* f)
{
	const xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	xui_render_stats_t stats = {0};
	return OK(xuiRender(f->ui, f->target, &full, 1)) && OK(xuiGetRenderStats(f->ui, &stats)) ?
		stats.iUpdatedCaches : -1;
}

static int selected(fixture_t* f, int index)
{
	int count = xuiWidgetGetAccessibleNodeCount(f->chart);
	for (int i = 1; i < count; ++i) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		const unsigned mask = XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED;
		if (!OK(xuiWidgetGetAccessibleNode(f->chart, i, &node)) ||
			(node.iState & mask) != (i == index ? mask : 0)) return 0;
	}
	return count > index;
}

static int empty_bounds(xui_accessible_node_t node)
{
	return (node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && node.tBounds.fW == 0 && node.tBounds.fH == 0;
}

static void selection_after_replacement(fixture_t* f)
{
	const xui_chart_point_t replacement[] = {
		{.x = 4, .y = 24, .label = "new zero"}, {.x = 3, .y = 36, .label = "new one"},
		{.x = 1, .y = 48, .label = "new two"}
	};
	xui_accessible_node_t first = {.iSize = sizeof(first)}, old = first, other = first, node = first;
	int series = -1, next = -1;
	REQUIRE(OK(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_SCATTER, "Primary", &series)) &&
		OK(xuiChartSetSeriesData(f->chart, series, points, 3)) &&
		OK(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_SCATTER, "Secondary", &next)) &&
		OK(xuiChartSetSeriesData(f->chart, next, points + 3, 1)) &&
		OK(xuiSetAccessibilityEventCallback(f->ui, accessibility_event, f)) &&
		OK(xuiSetFocusWidget(f->ui, f->chart)) && pump(f) &&
		key(f, VK_RIGHT, 0) && key(f, VK_RIGHT, 0) && selected(f, 3));
	REQUIRE(OK(xuiWidgetGetAccessibleNode(f->chart, 1, &first)) &&
		OK(xuiWidgetGetAccessibleNode(f->chart, 3, &old)) &&
		OK(xuiWidgetGetAccessibleNode(f->chart, 4, &other)) && f->selection_event_target == old.iId);

	int events = f->selection_events;
	CHECK(OK(xuiChartSetSeriesData(f->chart, series, replacement, 3)) && pump(f) && selected(f, 3));
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, 3, &node)) && node.iId == old.iId &&
		node.sName && strcmp(node.sName, "new two") == 0 && node.tRange.fValue == 48);
	CHECK(f->selection_events == events);

	REQUIRE(OK(xuiChartSetSeriesData(f->chart, series, replacement, 2)) && pump(f));
	CHECK(selected(f, 1) && xuiGetFocusWidget(f->ui) == f->chart);
	CHECK(f->selection_events == events + 1 && f->selection_event_target == first.iId);
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, 1, &node)) && node.iId == first.iId);
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, 3, &node)) && node.iId == other.iId);
	CHECK(xuiWidgetPerformAccessibleAction(f->chart, old.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION,
		NULL) == XUI_ERROR_NOT_FOUND);
	events = f->selection_events;
	CHECK(OK(xuiChartSetSeriesData(f->chart, series, replacement, 2)) && pump(f) &&
		f->selection_events == events);

	REQUIRE(key(f, VK_END, 0) && selected(f, 3) && f->selection_event_target == other.iId);
	events = f->selection_events;
	REQUIRE(OK(xuiChartClearSeries(f->chart)) && pump(f));
	CHECK(xuiWidgetGetAccessibleNodeCount(f->chart) == 1 && xuiGetFocusWidget(f->ui) == NULL);
	CHECK(f->selection_events == events + 1 && f->selection_event_target == 0);
	CHECK(xuiWidgetPerformAccessibleAction(f->chart, other.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION,
		NULL) == XUI_ERROR_NOT_FOUND);
	events = f->selection_events;
	CHECK(OK(xuiChartClearSeries(f->chart)) && pump(f) && f->selection_events == events);
cleanup:
	return;
}

static void selection_and_clipping(fixture_t* f)
{
	const int last = (int)(sizeof(points) / sizeof(points[0]));
	const xui_rect_t parent = xuiWidgetGetRect(f->parent);
	const xui_rect_t parent_world = xuiWidgetGetWorldRect(f->parent);
	const xui_rect_t world = xuiWidgetGetWorldRect(f->chart);
	xui_accessible_node_t first = {.iSize = sizeof(first)}, third = first, node = first;
	int series = -1;
	REQUIRE(OK(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_SCATTER, "Scatter", &series)) &&
		OK(xuiChartSetSeriesData(f->chart, series, points, last)) &&
		OK(xuiChartSetViewRange(f->chart, -1, 5, 0, 100)) &&
		OK(xuiSetAccessibilityEventCallback(f->ui, accessibility_event, f)) &&
		OK(xuiSetFocusWidget(f->ui, f->chart)) && pump(f) && cache_updates(f) > 0);
	REQUIRE(OK(xuiWidgetGetAccessibleNode(f->chart, 1, &first)) &&
		OK(xuiWidgetGetAccessibleNode(f->chart, 3, &third)) && selected(f, 1));

	int events = f->selection_events;
	CHECK(key(f, VK_LEFT, 5) && selected(f, 1) && f->selection_events == events);
	int left_updates = cache_updates(f);
	CHECK(left_updates == 0);
	CHECK(key(f, VK_END, 0) && selected(f, last));
	CHECK(cache_updates(f) > 0);
	CHECK(f->selection_events == events + 1);
	events = f->selection_events;
	CHECK(key(f, VK_END, 5) && key(f, VK_RIGHT, 5) && selected(f, last));
	int end_updates = cache_updates(f);
	CHECK(f->selection_events == events && end_updates == 0);

	const POINT at = to_world(f, project(f, 2, points[2].y));
	CHECK(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, at) && mouse(f, WM_LBUTTONUP, 0, at) && selected(f, 3));
	CHECK(cache_updates(f) > 0);
	CHECK(f->selection_events == events + 1);
	events = f->selection_events;
	CHECK(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, at) && mouse(f, WM_LBUTTONUP, 0, at) && selected(f, 3));
	int click_updates = cache_updates(f);
	CHECK(f->selection_events == events);

	const POINT start = to_world(f, project(f, 0, points[0].y));
	CHECK(right_click(f, start) && selected(f, 1) && f->menu_x == start.x && f->menu_y == start.y);
	CHECK(cache_updates(f) > 0);
	CHECK(f->selection_events == events + 1);
	events = f->selection_events;
	CHECK(right_click(f, start) && selected(f, 1) && f->selection_events == events);
	CHECK(key(f, VK_ESCAPE, 0) && selected(f, 0));
	CHECK(cache_updates(f) > 0);
	CHECK(f->selection_events == events + 1);
	CHECK(key(f, VK_HOME, 0) && selected(f, 1));

	CHECK(OK(xuiChartSetViewRange(f->chart, 0, 2, 10, 80)) && cache_updates(f) > 0);
	const xui_rect_t plot = xuiChartGetPlotRect(f->chart);
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, 3, &node)) &&
		!(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && node.tBounds.fW > 0 &&
		node.tBounds.fX + node.tBounds.fW == world.fX + plot.fX + plot.fW);
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, last, &node)) && empty_bounds(node));
	const uint64_t last_id = node.iId;
	events = f->selection_events;
	CHECK(OK(xuiWidgetPerformAccessibleAction(f->chart, last_id, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL)) && pump(f) && selected(f, 1));
	CHECK(cache_updates(f) > 0);
	CHECK(f->selection_events == events);
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, last, &node)) && !(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN));
	CHECK(OK(xuiWidgetPerformAccessibleAction(f->chart, last_id, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL)) && pump(f) &&
		selected(f, 1) && f->selection_events == events && cache_updates(f) == 0);
	CHECK(OK(xuiWidgetPerformAccessibleAction(f->chart, last_id, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL)) && pump(f) && selected(f, last));
	CHECK(cache_updates(f) > 0);
	CHECK(f->selection_events == events + 1);
	CHECK(OK(xuiWidgetPerformAccessibleAction(f->chart, last_id, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL)) && pump(f) &&
		selected(f, last) && f->selection_events == events + 1 && cache_updates(f) == 0);
	REQUIRE(OK(xuiChartSetViewRange(f->chart, -1, 5, 0, 100)) && key(f, VK_HOME, 0) &&
		key(f, VK_RIGHT, 0) && key(f, VK_RIGHT, 0) && selected(f, 3));

	/* The visible sliver, not the offscreen center, anchors the native Menu key. */
	const float edge = at.x - 1;
	REQUIRE(OK(xuiWidgetSetRect(f->parent, (xui_rect_t){parent.fX, parent.fY, edge - parent_world.fX, parent.fH})) &&
		OK(xuiLayout(f->ui)));
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, 3, &node)) && node.iId == third.iId &&
		!(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && node.tBounds.fX == third.tBounds.fX &&
		node.tBounds.fW > 0 && node.tBounds.fX + node.tBounds.fW == edge);
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, last, &node)) && node.iId == last_id && empty_bounds(node));
	CHECK(OK(xuiWidgetGetAccessibleNode(f->chart, 0, &node)) && node.tBounds.fX + node.tBounds.fW == edge);
	int menus = f->menus;
	CHECK(key(f, VK_APPS, 0) && f->menus == ++menus && f->hit.iItem == 2 &&
		f->menu_x == third.tBounds.fX && f->menu_y == third.tBounds.fY + third.tBounds.fH &&
		f->hit.tRect.fX + f->hit.tRect.fW + world.fX == edge);
	CHECK(key(f, VK_END, 0) && selected(f, last));
	CHECK(key(f, VK_APPS, 0) && f->menus == ++menus && f->hit.iItem == last - 1 &&
		f->hit.tRect.fW == 0 && f->hit.tRect.fH == 0 && f->menu_x == world.fX && f->menu_y == world.fY + world.fH);
	CHECK(OK(xuiChartSetLegendVisible(f->chart, 1)) &&
		OK(xuiWidgetGetAccessibleNode(f->chart, last + 1, &node)) && node.iRole == XUI_ACCESSIBLE_ROLE_CHECKBOX &&
		(node.iState & XUI_ACCESSIBLE_STATE_CHECKED) && empty_bounds(node));
	CHECK(OK(xuiWidgetSetRect(f->parent, parent)) && OK(xuiLayout(f->ui)) &&
		OK(xuiWidgetGetAccessibleNode(f->chart, last + 1, &node)) && !(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN));
	CHECK(OK(xuiWidgetSetEnabled(f->parent, 0)) && pump(f) &&
		OK(xuiWidgetGetAccessibleNode(f->chart, 1, &node)) && node.iId == first.iId &&
		(node.iState & XUI_ACCESSIBLE_STATE_DISABLED) && !(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED) && node.iActions == 0 &&
		xuiWidgetPerformAccessibleAction(f->chart, node.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) != XUI_OK);
	CHECK(OK(xuiWidgetSetEnabled(f->parent, 1)) && OK(xuiWidgetSetVisible(f->parent, 0)) && pump(f) &&
		OK(xuiWidgetGetAccessibleNode(f->chart, 0, &node)) && empty_bounds(node) && node.iActions == 0 &&
		OK(xuiWidgetGetAccessibleNode(f->chart, 1, &node)) && empty_bounds(node) && node.iActions == 0);
	CHECK(OK(xuiWidgetSetVisible(f->parent, 1)) && OK(xuiChartSetSeriesVisible(f->chart, series, 0)) && pump(f) &&
		xuiWidgetGetAccessibleNodeCount(f->chart) == 2 &&
		xuiWidgetPerformAccessibleAction(f->chart, first.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_ERROR_NOT_FOUND);
	printf("  warm cache updates: first-arrow=%d repeated-end/arrow=%d repeated-click=%d\n",
		left_updates, end_updates, click_updates);
cleanup:
	return;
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
	if (mode == MARKER_BOUNDS) {
		marker_bounds(&f);
		goto cleanup;
	}
	if (mode == REPLACEMENT) {
		selection_after_replacement(&f);
		goto cleanup;
	}
	if (mode == SELECTION) {
		selection_and_clipping(&f);
		goto cleanup;
	}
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

int main(int argc, char** argv)
{
	if (argc > 2) return 2;
	if (argc == 2) {
		if (strcmp(argv[1], "--selection") == 0) mode = SELECTION;
		else if (strcmp(argv[1], "--replacement") == 0) mode = REPLACEMENT;
		else if (strcmp(argv[1], "--marker-bounds") == 0) mode = MARKER_BOUNDS;
		else return 2;
	}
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
	printf("Chart Win32 %s: %d checks, %d failures, %d setup failures; frame=%d status=%d\n",
		mode == MARKER_BOUNDS ? "marker bounds" : mode == REPLACEMENT ? "replacement" :
		mode == SELECTION ? "selection" : "projection",
		checks, failures, setup_failures, ran, status);
	return status != XGE_OK || !ran || setup_failures ? 2 : failures != 0;
}
