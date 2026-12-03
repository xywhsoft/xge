#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 640, HEIGHT = 400, POINT_COUNT = 131072, MOVES = 256, LOD = 8192 };
static const char* const modes[] = {"line-off", "line-on", "scatter-off", "scatter-on", "behavior"};
static xui_chart_point_t data[POINT_COUNT];
static int mode = -1, ran, failures;

typedef struct fixture_t {
	HWND window;
	xui_context ui;
	xui_widget parent, chart;
	xui_proxy_t proxy;
	xui_surface target;
	int moves;
} fixture_t;

static xui_draw_circle_stroke_proc draw_circle;
static xui_draw_line_proc draw_line;
static const uint32_t line_color = XUI_COLOR_RGBA(213, 40, 88, 255);
static int overlays, line_segments;
static xui_vec2_t overlay;

#define OK(call) ((call) == XUI_OK)
#define REQUIRE(test) do { if (!(test)) { \
	fprintf(stderr, "Chart hover line %d: %s\n", __LINE__, #test); ++failures; goto cleanup; \
} } while (0)

static int track_overlay(xui_proxy proxy, xui_draw_context draw, float x, float y,
	float radius, float width, uint32_t color)
{
	if (radius == 7 && width == 2) {
		++overlays;
		overlay = (xui_vec2_t){x, y};
	}
	return draw_circle(proxy, draw, x, y, radius, width, color);
}

static int track_line(xui_proxy proxy, xui_draw_context draw, float x0, float y0,
	float x1, float y1, float width, uint32_t color)
{
	if (color == line_color) ++line_segments;
	return draw_line(proxy, draw, x0, y0, x1, y1, width, color);
}

static int move_event(xui_widget widget, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	(void)widget;
	if (event->pTarget == f->chart && event->iPhase == XUI_EVENT_PHASE_BUBBLE) ++f->moves;
	return XUI_OK;
}

static int mouse(fixture_t* f, UINT message, WPARAM state, POINT at)
{
	SendMessageW(f->window, message, state, MAKELPARAM(at.x, at.y));
	return OK(xuiProxyXgePumpInputRect(f->ui, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->ui));
}

static POINT world(fixture_t* f, float x, float y)
{
	xui_rect_t r = xuiWidgetGetWorldRect(f->chart);
	return (POINT){lroundf(r.fX + x), lroundf(r.fY + y)};
}

static void cost(fixture_t* f, int which)
{
	const char* name = modes[which];
	const int scatter = which >= 2;
	const int lod = which % 2 ? LOD : 0;
	int series;
	REQUIRE(OK(xuiChartAddSeries(f->chart, scatter ? XUI_CHART_SERIES_SCATTER : XUI_CHART_SERIES_LINE,
		name, &series)));
	for (unsigned i = 0; i < POINT_COUNT; ++i) {
		unsigned x = scatter ? ((i * 69621u) & (POINT_COUNT - 1u)) : i;
		data[i] = (xui_chart_point_t){.x = x, .y = 50 + 35 * sin(x / 79.0)};
	}
	REQUIRE(OK(xuiChartSetSeriesData(f->chart, series, data, POINT_COUNT)) &&
		OK(xuiChartSetLodThreshold(f->chart, lod)) && OK(xuiChartSetViewRange(f->chart, 58000, 62000, 0, 100)) &&
		OK(xuiWidgetSetFocusable(f->chart, 0)));
	xui_rect_t plot = xuiChartGetPlotRect(f->chart);
	POINT at = world(f, plot.fX + plot.fW / 2, plot.fY + plot.fH / 2);
	POINT screen = at;
	double zoom_min, zoom_max, pan_min, pan_max;
	REQUIRE(ClientToScreen(f->window, &screen) && mouse(f, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), screen) &&
		xuiChartGetViewRange(f->chart, &zoom_min, &zoom_max, NULL, NULL) == 1 &&
		zoom_min > 58000 && zoom_max < 62000);
	POINT displaced = {at.x + 54, at.y};
	REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, at) && xuiGetPointerCapture(f->ui) == f->chart &&
		mouse(f, WM_MOUSEMOVE, MK_LBUTTON, displaced) && mouse(f, WM_LBUTTONUP, 0, displaced) &&
		!xuiGetPointerCapture(f->ui));
	REQUIRE(xuiChartGetViewRange(f->chart, &pan_min, &pan_max, NULL, NULL) == 1 &&
		pan_min < zoom_min && fabs((pan_max - pan_min) - (zoom_max - zoom_min)) < 1e-8);
	REQUIRE(mouse(f, WM_MOUSEMOVE, 0, at)); /* Warm the LOD indices outside the timer. */
	REQUIRE(lod ? xuiChartGetLastLodStride(f->chart) > 1 : xuiChartGetLastLodStride(f->chart) == 1);
	const int initial = f->moves;
	LARGE_INTEGER begin, end, frequency;
	REQUIRE(QueryPerformanceFrequency(&frequency) && QueryPerformanceCounter(&begin));
	for (int i = 0; i < MOVES; ++i) {
		POINT p = {at.x + (i * 37 % 399) - 199, at.y + (i * 41 % 223) - 111};
		REQUIRE(mouse(f, WM_MOUSEMOVE, 0, p));
	}
	REQUIRE(QueryPerformanceCounter(&end) && f->moves - initial == MOVES);
	printf("%s: %d native moves, %d points, stride=%d, zoom=[%.2f,%.2f], pan=[%.2f,%.2f], mean=%.2f us\n",
		name, MOVES, POINT_COUNT, xuiChartGetLastLodStride(f->chart), zoom_min, zoom_max, pan_min, pan_max,
		1e6 * (double)(end.QuadPart - begin.QuadPart) / (double)frequency.QuadPart / MOVES);
cleanup:
	if (!OK(xuiChartClearSeries(f->chart))) ++failures;
}

static int hit_is(fixture_t* f, float x, float y, int series, int item)
{
	xui_chart_hit_t hit;
	if (!OK(xuiChartHitTest(f->chart, x, y, &hit))) return 0;
	return item < 0 ? hit.iPart == XUI_CHART_HIT_NONE :
		hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == series && hit.iItem == item;
}

static int hover_is(fixture_t* f, float x, float y, int visible, xui_vec2_t center)
{
	const xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	overlays = 0;
	if (!mouse(f, WM_MOUSEMOVE, 0, world(f, x, y)) || !OK(xuiRender(f->ui, f->target, &full, 1))) return 0;
	const int ok = visible ? overlays == 1 && fabsf(overlay.fX - center.fX) < 0.01f &&
		fabsf(overlay.fY - center.fY) < 0.01f : overlays == 0;
	if (!ok) fprintf(stderr, "hover at %.1f,%.1f: overlays=%d last=%.1f,%.1f; want %d at %.1f,%.1f\n",
		x, y, overlays, overlay.fX, overlay.fY, visible, center.fX, center.fY);
	return ok;
}

static void behavior(fixture_t* f)
{
	enum { N = 4097, A = 2046, B = 2048 };
	int first, second;
	xui_vec2_t a, b;
	REQUIRE(OK(xuiChartSetLodThreshold(f->chart, 0)) && OK(xuiChartSetViewRange(f->chart, 2000, 2100, 0, 100)));
	REQUIRE(OK(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_SCATTER, "first", &first)) &&
		OK(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_SCATTER, "second", &second)));
	for (int i = 0; i < N; ++i) data[i] = (xui_chart_point_t){.x = i, .y = 0};
	const xui_rect_t plot = xuiChartGetPlotRect(f->chart);
	const float x = plot.fX + plot.fW / 2, y = plot.fY + plot.fH / 2;
	REQUIRE(OK(xuiChartPixelToData(f->chart, x - 4, y, &data[A].x, &data[A].y)) &&
		OK(xuiChartPixelToData(f->chart, x + 4, y, &data[B].x, &data[B].y)));
	/* Keep X duplicates in source order around the two special samples. */
	for (int i = A - 1; i >= 0 && data[i].x > data[A].x; --i) data[i].x = data[A].x;
	data[A + 1] = data[A];
	for (int i = B + 1; i < N && data[i].x < data[B].x; ++i) data[i].x = data[B].x;
	REQUIRE(OK(xuiChartSetSeriesData(f->chart, first, data, N)) &&
		OK(xuiChartSetSeriesData(f->chart, second, &data[A], 1)) &&
		OK(xuiChartDataToPixel(f->chart, data[A].x, data[A].y, &a)) &&
		OK(xuiChartDataToPixel(f->chart, data[B].x, data[B].y, &b)));
	REQUIRE(a.fX == x - 4 && b.fX == x + 4 && a.fY == b.fY);
	REQUIRE(OK(xuiWidgetSetFocusable(f->chart, 0)));
	for (int lod = 0; lod <= 2049; lod += 2049) {
		REQUIRE(OK(xuiChartSetLodThreshold(f->chart, lod)) && hit_is(f, x, y, first, A) &&
			hit_is(f, a.fX, y, first, A) && hit_is(f, x + 2, y, first, B) && hit_is(f, a.fX - 12, y, 0, -1));
		REQUIRE(hover_is(f, x + 2, y, 1, b) && hover_is(f, x, y, 1, a) &&
			hover_is(f, a.fX - 12, y, 0, a));
	}
	/* Same-size data replacement breaks sorting; ties must still follow source order. */
	data[A + 1].y = 0;
	xui_chart_point_t swap = data[A];
	data[A] = data[B];
	data[B] = swap;
	REQUIRE(OK(xuiChartSetSeriesData(f->chart, first, data, N)) && hit_is(f, x, y, first, A) &&
		hover_is(f, x, y, 1, b));
	REQUIRE(OK(xuiChartSetLodThreshold(f->chart, 0)) && hit_is(f, x - 2, y, first, B));
	/* A point just outside an ancestor clip remains eligible; a fully clipped nearer point does not. */
	const xui_rect_t original_parent = xuiWidgetGetRect(f->parent);
	xui_rect_t parent = original_parent;
	parent.fW = world(f, x, y).x - xuiWidgetGetWorldRect(f->parent).fX;
	REQUIRE(OK(xuiWidgetSetRect(f->parent, parent)) && OK(xuiLayout(f->ui)) &&
		OK(xuiChartPixelToData(f->chart, x + 6, y, &data[A].x, &data[A].y)) &&
		OK(xuiChartSetSeriesData(f->chart, first, data, N)) && hit_is(f, x - 1, y, first, B) &&
		OK(xuiChartSetSeriesVisible(f->chart, second, 0)) &&
		OK(xuiChartPixelToData(f->chart, x + 2, y, &data[A].x, &data[A].y)) &&
		OK(xuiChartPixelToData(f->chart, x - 6, y, &data[B].x, &data[B].y)) &&
		OK(xuiChartSetSeriesData(f->chart, first, data, N)) && hit_is(f, x - 1, y, first, A));
	REQUIRE(OK(xuiChartPixelToData(f->chart, x - 5, y + 9, &data[B].x, &data[B].y)) &&
		OK(xuiChartPixelToData(f->chart, x + 6, y, &data[A].x, &data[A].y)) &&
		OK(xuiChartSetSeriesData(f->chart, first, data, N)) && hit_is(f, x - 1, y, first, B));
	REQUIRE(OK(xuiWidgetSetRect(f->parent, original_parent)) && OK(xuiLayout(f->ui)) &&
		OK(xuiChartClearSeries(f->chart)) && OK(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_LINE, "line", &first)) &&
		OK(xuiChartSetSeriesColor(f->chart, first, line_color)) &&
		OK(xuiChartSetSeriesAreaFill(f->chart, first, 1, line_color)));
	for (int axis = 0; axis < 2; ++axis) {
		for (int i = 0; i < N; ++i) {
			data[i] = (xui_chart_point_t){.x = axis ? (double)(i - B) : (double)(N - i), .y = i == B ? 50 : 0};
		}
		if (axis) {
			data[0].x = -DBL_MAX;
			data[N - 1].x = DBL_MAX;
		}
		REQUIRE(OK(xuiChartSetXAxis(f->chart, axis ? XUI_CHART_AXIS_VALUE : XUI_CHART_AXIS_CATEGORY)) &&
			OK(xuiChartSetViewRange(f->chart, axis ? -DBL_MAX : B - 32, axis ? DBL_MAX : B + 32, 0, 100)) &&
			OK(xuiChartSetSeriesData(f->chart, first, data, N)) &&
			OK(xuiChartDataToPixel(f->chart, axis ? 0 : B, 50, &a)));
		for (int lod = 0; lod <= 2049; lod += 2049) {
			line_segments = 0;
			REQUIRE(OK(xuiChartSetLodThreshold(f->chart, lod)) && hit_is(f, a.fX, a.fY, first, B) &&
				hover_is(f, a.fX, a.fY, 1, a) && line_segments > 0);
		}
	}
	printf("behavior: nearest, source/series ties, strict radius, native hover overlay, replacement, ancestor clipping,\n"
		"          dense category and extreme value axes, no-mesh line renderer (LOD off/on)\n");
cleanup:
	return;
}

static void run(HWND window, int which)
{
	fixture_t f = {.window = window, .proxy = xuiProxyXge()};
	xui_widget root;
	xui_context_desc_t config;
	const xui_surface_desc_t surface = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
		WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xuiContextDescDefault(&config);
	config.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	draw_circle = f.proxy.drawCircleStroke;
	f.proxy.drawCircleStroke = track_overlay;
	draw_line = f.proxy.drawLine;
	f.proxy.drawLine = track_line;
	if (which == 4) f.proxy.drawMeshTriangles = NULL;
	REQUIRE(OK(xuiCreateEx(&config, &f.ui)) && OK(xuiSetProxy(f.ui, &f.proxy)) &&
		OK(xuiSetViewportSize(f.ui, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.ui, &root)) &&
		OK(xuiSetRootWidget(f.ui, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiWidgetCreate(f.ui, &f.parent)) && OK(xuiWidgetAddChild(root, f.parent)) &&
		OK(xuiWidgetSetRect(f.parent, (xui_rect_t){10, 10, WIDTH - 20, HEIGHT - 20})) &&
		OK(xuiWidgetSetLayoutType(f.parent, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetSetOverflow(f.parent, XUI_OVERFLOW_HIDDEN)) &&
		OK(xuiChartCreate(f.ui, &f.chart, NULL)) && OK(xuiWidgetAddChild(f.parent, f.chart)) &&
		OK(xuiWidgetSetRect(f.chart, (xui_rect_t){10, 10, WIDTH - 40, HEIGHT - 40})) &&
		OK(xuiChartSetXAxis(f.chart, XUI_CHART_AXIS_VALUE)) && OK(xuiChartSetLegendVisible(f.chart, 0)) &&
		OK(xuiChartSetTooltipVisible(f.chart, 0)) &&
		OK(xuiWidgetSetEventHandler(f.parent, XUI_EVENT_POINTER_MOVE, move_event, &f)) && OK(xuiLayout(f.ui)));
	if (which == 4) {
		REQUIRE(OK(f.proxy.surfaceCreate(&f.proxy, &f.target, &surface)));
		behavior(&f);
	} else cost(&f, which);
cleanup:
	if (f.ui && !OK(xuiDestroyChecked(f.ui))) ++failures;
	if (f.target) f.proxy.surfaceDestroy(&f.proxy, f.target);
}

static int frame(void* user)
{
	(void)user;
	int status = xgeBegin();
	if (status == XGE_OK) {
		HWND hwnd = (HWND)xgePlatformNativeHandle();
		if (hwnd && IsWindow(hwnd)) {
			ShowWindow(hwnd, SW_HIDE);
			ran = 1;
			if (mode < 0) {
				for (int i = 0; i < 5; ++i) run(hwnd, i);
			} else run(hwnd, mode);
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
		for (mode = 0; mode < 5 && strcmp(argv[1], modes[mode]); ++mode) {}
		if (mode == 5) return 2;
	}
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-Chart-Hover-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "XUI Chart hover", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
