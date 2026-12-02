#include "xui.h"
#include "xui_test_proxy.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct chart_fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget chart;
	xui_font font;
} chart_fixture_t;

static int checks;
static int failures;

#define EXPECT(expr) do { \
	++checks; \
	if (!(expr)) { \
		++failures; \
		fprintf(stderr, "chart audit:%d: %s\n", __LINE__, #expr); \
	} \
} while (0)

static int init_chart(chart_fixture_t* f)
{
	xui_context_desc_t config;
	xui_widget root = NULL;
	xuiTestProxyInit(&f->proxy);
	xuiContextDescDefault(&config);
	config.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	return xuiCreateEx(&config, &f->context) == XUI_OK &&
		xuiSetProxy(f->context, &f->proxy.tProxy) == XUI_OK &&
		f->proxy.tProxy.fontLoadMemory(&f->proxy.tProxy, &f->font, "body", 4, 14, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		xuiSetDefaultFont(f->context, f->font) == XUI_OK &&
		xuiInputViewport(f->context, 640, 420) == XUI_OK &&
		xuiWidgetCreate(f->context, &root) == XUI_OK && xuiSetRootWidget(f->context, root) == XUI_OK &&
		xuiWidgetSetRect(root, (xui_rect_t){0, 0, 640, 420}) == XUI_OK &&
		xuiChartCreate(f->context, &f->chart, NULL) == XUI_OK &&
		xuiChartSetXAxis(f->chart, XUI_CHART_AXIS_VALUE) == XUI_OK &&
		xuiWidgetAddChild(root, f->chart) == XUI_OK &&
		xuiWidgetSetRect(f->chart, (xui_rect_t){35, 27, 450, 315}) == XUI_OK &&
		xuiLayout(f->context) == XUI_OK;
}

static int point(chart_fixture_t* f, int type, int x, int y)
{
	int status;
	if (type == XUI_EVENT_POINTER_DOWN)
		status = xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	else if (type == XUI_EVENT_POINTER_UP)
		status = xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0);
	else
		status = xuiInputPointerMove(f->context, x, y, XUI_POINTER_BUTTON_LEFT);
	return status == XUI_OK ? xuiDispatchPendingEvents(f->context) : status;
}

static void count_error(xui_context context, const xui_error_info_t* error, void* user)
{
	(void)context;
	if (error->iStage == XUI_ERROR_STAGE_INPUT) ++*(int*)user;
}

typedef struct chart_menu_probe_t {
	int calls;
	xui_chart_hit_t hit;
} chart_menu_probe_t;

static int record_menu_hit(xui_widget widget, const xui_chart_hit_t* hit, float x, float y, void* user)
{
	chart_menu_probe_t* probe = user;
	(void)widget;
	(void)x;
	(void)y;
	++probe->calls;
	probe->hit = *hit;
	return XUI_OK;
}

static void test_plot_hit_clip(chart_fixture_t* f)
{
	xui_chart_point_t value = {.x=50, .y=100};
	chart_menu_probe_t menu = {0};
	xui_chart_hit_t hit;
	xui_rect_t plot, world;
	xui_vec2_t endpoint;
	int series = -1;
	EXPECT(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_BAR, "clipped bar", &series) == XUI_OK);
	EXPECT(xuiChartSetSeriesData(f->chart, series, &value, 1) == XUI_OK);
	EXPECT(xuiChartSetViewRange(f->chart, 0, 100, 30, 70) == XUI_OK);
	plot = xuiChartGetPlotRect(f->chart);
	world = xuiWidgetGetWorldRect(f->chart);
	float x = plot.fX + plot.fW * 0.5f;
	float bottom = plot.fY + plot.fH;
	float legend_x = world.fW - 50.0f;
	EXPECT(plot.fY > 4 && bottom + 4 < world.fH && legend_x >= plot.fX + plot.fW);
	EXPECT(xuiChartHitTest(f->chart, x, plot.fY - 4, &hit) == XUI_OK && hit.iPart == XUI_CHART_HIT_NONE);
	EXPECT(xuiChartHitTest(f->chart, x, plot.fY, &hit) == XUI_OK &&
		hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == series && hit.iItem == 0);
	EXPECT(xuiChartHitTest(f->chart, x, bottom - 1, &hit) == XUI_OK &&
		hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == series && hit.iItem == 0);
	EXPECT(xuiChartHitTest(f->chart, x, bottom + 1, &hit) == XUI_OK && hit.iPart == XUI_CHART_HIT_NONE);
	EXPECT(xuiChartHitTest(f->chart, legend_x, 45, &hit) == XUI_OK &&
		hit.iPart == XUI_CHART_HIT_LEGEND && hit.iSeries == series);

	EXPECT(xuiChartSetContextMenu(f->chart, record_menu_hit, &menu) == XUI_OK);
	xui_event_t event = {.iSize=sizeof(event), .iType=XUI_EVENT_CONTEXT_MENU, .pTarget=f->chart,
		.fX=world.fX + x, .fY=world.fY + bottom + 4};
	EXPECT(xuiDispatchEvent(f->context, &event) == XUI_OK && menu.calls == 1 && menu.hit.iPart == XUI_CHART_HIT_NONE);
	event.fY = world.fY + bottom - 1;
	EXPECT(xuiDispatchEvent(f->context, &event) == XUI_OK && menu.calls == 2 &&
		menu.hit.iPart == XUI_CHART_HIT_SERIES && menu.hit.iSeries == series && menu.hit.iItem == 0);
	EXPECT(xuiChartSetContextMenu(f->chart, NULL, NULL) == XUI_OK);

	EXPECT(xuiChartClearSeries(f->chart) == XUI_OK);
	EXPECT(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_SCATTER, "endpoint", &series) == XUI_OK);
	value.x = 100;
	value.y = 30;
	EXPECT(xuiChartSetSeriesData(f->chart, series, &value, 1) == XUI_OK);
	EXPECT(xuiChartDataToPixel(f->chart, value.x, value.y, &endpoint) == XUI_OK &&
		endpoint.fX == plot.fX + plot.fW && endpoint.fY == bottom);
	EXPECT(xuiChartHitTest(f->chart, endpoint.fX, endpoint.fY, &hit) == XUI_OK &&
		hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == series && hit.iItem == 0);
	EXPECT(xuiChartHitTest(f->chart, endpoint.fX + 1, endpoint.fY, &hit) == XUI_OK && hit.iPart == XUI_CHART_HIT_NONE);
	EXPECT(xuiChartHitTest(f->chart, endpoint.fX, endpoint.fY + 1, &hit) == XUI_OK && hit.iPart == XUI_CHART_HIT_NONE);
	EXPECT(xuiChartClearSeries(f->chart) == XUI_OK && xuiChartResetViewRange(f->chart) == XUI_OK);
}

static void test_gestures(chart_fixture_t* f)
{
	xui_chart_point_t values[] = {{.x=0,.y=0}, {.x=100,.y=100}};
	xui_rect_t plot, world;
	int series = -1, x, y, delta, input_errors = 0;
	double lo, hi, ymin, ymax, wanted;
	EXPECT(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_LINE, "line", &series) == XUI_OK);
	EXPECT(xuiChartSetSeriesData(f->chart, series, values, 2) == XUI_OK);
	EXPECT(xuiChartSetViewRange(f->chart, 20, 80, 20, 80) == XUI_OK);
	plot = xuiChartGetPlotRect(f->chart);
	world = xuiWidgetGetWorldRect(f->chart);
	x = (int)(world.fX + plot.fX + plot.fW * 0.5f);
	y = (int)(world.fY + plot.fY + plot.fH * 0.5f);
	delta = (int)(plot.fW * 0.125f);
	EXPECT(delta > 4);
	EXPECT(point(f, XUI_EVENT_POINTER_DOWN, x, y) == XUI_OK && xuiGetPointerCapture(f->context) == f->chart);
	EXPECT(point(f, XUI_EVENT_POINTER_UP, x + delta, y) == XUI_OK && xuiGetPointerCapture(f->context) == NULL);
	wanted = 20.0 - 60.0 * delta / plot.fW;
	EXPECT(xuiChartGetViewRange(f->chart, &lo, &hi, &ymin, &ymax) == 1 &&
		fabs(lo - wanted) < 1e-8 && fabs(hi - wanted - 60.0) < 1e-8 && ymin == 20 && ymax == 80);

	EXPECT(point(f, XUI_EVENT_POINTER_DOWN, x, y) == XUI_OK && xuiGetPointerCapture(f->context) == f->chart);
	EXPECT(point(f, XUI_EVENT_POINTER_MOVE, x + delta, y) == XUI_OK);
	EXPECT(xuiRenderPrepare(f->context) == XUI_OK && xuiChartGetDirtyFlags(f->chart) == 0);
	EXPECT(point(f, XUI_EVENT_POINTER_MOVE, x + delta, y) == XUI_OK && xuiChartGetDirtyFlags(f->chart) == 0);
	EXPECT(point(f, XUI_EVENT_POINTER_UP, x + delta, y) == XUI_OK && xuiChartGetDirtyFlags(f->chart) == 0);
	EXPECT(xuiChartSetViewRange(f->chart, 20, 80, 20, 80) == XUI_OK);
	EXPECT(point(f, XUI_EVENT_POINTER_DOWN, x, y) == XUI_OK);
	EXPECT(point(f, XUI_EVENT_POINTER_MOVE, x + delta, y) == XUI_OK);
	EXPECT(point(f, XUI_EVENT_POINTER_UP, x, y) == XUI_OK);
	EXPECT(xuiChartGetViewRange(f->chart, &lo, &hi, NULL, NULL) == 1 && lo == 20 && hi == 80);

	EXPECT(xuiChartSetBrushRange(f->chart, 30, 40, 30, 40) == XUI_OK);
	EXPECT(xuiSetErrorCallback(f->context, count_error, &input_errors) == XUI_OK);
	EXPECT(xuiInputSetModifiers(f->context, XUI_MOD_SHIFT) == XUI_OK);
	EXPECT(point(f, XUI_EVENT_POINTER_DOWN, x, y) == XUI_OK && xuiGetPointerCapture(f->context) == f->chart);
	EXPECT(point(f, XUI_EVENT_POINTER_MOVE, x + delta, y) == XUI_OK);
	EXPECT(point(f, XUI_EVENT_POINTER_UP, x + delta, y) == XUI_OK && xuiGetPointerCapture(f->context) == NULL);
	EXPECT(xuiSetErrorCallback(f->context, NULL, NULL) == XUI_OK && input_errors == 0);
	EXPECT(xuiChartGetBrushRange(f->chart, &lo, &hi, &ymin, &ymax) == 1 && lo == 30 && hi == 40 && ymin == 30 && ymax == 40);
	EXPECT(point(f, XUI_EVENT_POINTER_DOWN, x, y) == XUI_OK && xuiGetPointerCapture(f->context) == f->chart);
	EXPECT(point(f, XUI_EVENT_POINTER_UP, x - (int)plot.fW, y + (int)plot.fH) == XUI_OK &&
		xuiGetPointerCapture(f->context) == NULL);
	EXPECT(xuiChartGetViewRange(f->chart, &wanted, NULL, NULL, NULL) == 1);
	EXPECT(xuiChartGetBrushRange(f->chart, &lo, &hi, &ymin, &ymax) == 1 && fabs(lo - wanted) < 1e-8 && ymin == 20);
	EXPECT(xuiInputSetModifiers(f->context, 0) == XUI_OK);
}

static xui_widget mouse_capture(chart_fixture_t* f)
{
	return xuiGetPointerCaptureEx(f->context, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE);
}

static double view_start(chart_fixture_t* f)
{
	double start = 0;
	EXPECT(xuiChartGetViewRange(f->chart, &start, NULL, NULL, NULL) == 1);
	return start;
}

static double brush_end(chart_fixture_t* f)
{
	double end = 0;
	EXPECT(xuiChartGetBrushRange(f->chart, NULL, &end, NULL, NULL) == 1);
	return end;
}

static void test_capture_lifetime(chart_fixture_t* f)
{
	xui_chart_point_t values[] = {{.x=0,.y=0}, {.x=100,.y=100}};
	xui_widget other = NULL;
	int series = -1;
	EXPECT(xuiChartClearSeries(f->chart) == XUI_OK);
	EXPECT(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_LINE, "capture line", &series) == XUI_OK);
	EXPECT(xuiChartSetSeriesData(f->chart, series, values, 2) == XUI_OK);
	EXPECT(xuiWidgetCreate(f->context, &other) == XUI_OK &&
		xuiWidgetSetRect(other, (xui_rect_t){520, 24, 80, 60}) == XUI_OK &&
		xuiWidgetAddChild(xuiGetRootWidget(f->context), other) == XUI_OK && xuiLayout(f->context) == XUI_OK);
	if (!other) return;
	EXPECT(xuiChartSetViewRange(f->chart, 20, 80, 20, 80) == XUI_OK);
	xui_rect_t plot = xuiChartGetPlotRect(f->chart), world = xuiWidgetGetWorldRect(f->chart);
	int x = (int)(world.fX + plot.fX + plot.fW * .5f), y = (int)(world.fY + plot.fY + plot.fH * .5f);
	int delta = (int)(plot.fW / 8);
	EXPECT(delta > 4);

	EXPECT(point(f, XUI_EVENT_POINTER_DOWN, x, y) == XUI_OK && mouse_capture(f) == f->chart);
	EXPECT(point(f, XUI_EVENT_POINTER_MOVE, x + delta, y) == XUI_OK);
	double prior = view_start(f);
	EXPECT(prior < 20);
	EXPECT(xuiInputPointerMove(f->context, x + 2 * delta, y, XUI_POINTER_BUTTON_RIGHT) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK);
	printf("capture pan, right still held: old=%.3f current=%.3f captured=%d\n", prior, view_start(f), mouse_capture(f) == f->chart);
	EXPECT(view_start(f) == prior && mouse_capture(f) == NULL);
	EXPECT(point(f, XUI_EVENT_POINTER_UP, x + 3 * delta, y) == XUI_OK && view_start(f) == prior);
	EXPECT(xuiChartSetViewRange(f->chart, 20, 80, 20, 80) == XUI_OK);

	EXPECT(xuiInputSetModifiers(f->context, XUI_MOD_SHIFT) == XUI_OK);
	EXPECT(point(f, XUI_EVENT_POINTER_DOWN, x, y) == XUI_OK && mouse_capture(f) == f->chart);
	EXPECT(point(f, XUI_EVENT_POINTER_MOVE, x + delta, y - 16) == XUI_OK);
	prior = brush_end(f);
	EXPECT(xuiInputPointerMove(f->context, x + 2 * delta, y - 32, 0) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK);
	printf("capture brush, no buttons: old=%.3f current=%.3f captured=%d\n", prior, brush_end(f), mouse_capture(f) == f->chart);
	EXPECT(brush_end(f) == prior && mouse_capture(f) == NULL);
	EXPECT(point(f, XUI_EVENT_POINTER_UP, x + 3 * delta, y - 48) == XUI_OK && brush_end(f) == prior);
	EXPECT(xuiInputSetModifiers(f->context, 0) == XUI_OK);

	EXPECT(point(f, XUI_EVENT_POINTER_DOWN, x, y) == XUI_OK && mouse_capture(f) == f->chart);
	EXPECT(xuiInputPointerUp(f->context, x + delta, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiSetPointerCapture(f->context, other) == XUI_OK && mouse_capture(f) == other);
	EXPECT(xuiDispatchPendingEvents(f->context) == XUI_OK);
	printf("capture transfer before queued up: current=%.3f new owner=%d\n", view_start(f), mouse_capture(f) == other);
	EXPECT(view_start(f) == 20 && mouse_capture(f) == other);
	EXPECT(xuiReleasePointerCapture(f->context, other) == XUI_OK && xuiDispatchPendingEvents(f->context) == XUI_OK);
	EXPECT(xuiChartSetViewRange(f->chart, 20, 80, 20, 80) == XUI_OK);

	EXPECT(point(f, XUI_EVENT_POINTER_DOWN, x, y) == XUI_OK && mouse_capture(f) == f->chart);
	EXPECT(xuiInputPointerUp(f->context, x + delta, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK);
	prior = view_start(f);
	EXPECT(prior < 20 && mouse_capture(f) == f->chart);
	EXPECT(point(f, XUI_EVENT_POINTER_UP, x + delta, y) == XUI_OK);
	printf("capture loss from previous press: old=%.3f current=%.3f captured=%d\n", prior, view_start(f), mouse_capture(f) == f->chart);
	EXPECT(view_start(f) < prior && mouse_capture(f) == NULL);
	EXPECT(xuiReleasePointerCapture(f->context, f->chart) == XUI_OK && xuiDispatchPendingEvents(f->context) == XUI_OK);
	EXPECT(xuiChartSetViewRange(f->chart, 20, 80, 20, 80) == XUI_OK);

	/* A touch update can have no mouse-button bits; it does not end the contact. */
	EXPECT(xuiInputPointerDownEx(f->context, 301, XUI_POINTER_TYPE_TOUCH, x, y,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(f->context) == XUI_OK);
	EXPECT(xuiInputPointerMoveEx(f->context, 301, XUI_POINTER_TYPE_TOUCH, x + delta, y, 0) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK);
	EXPECT(view_start(f) < 20 && xuiGetPointerCaptureEx(f->context, 301, XUI_POINTER_TYPE_TOUCH) == f->chart);
	EXPECT(xuiInputPointerUpEx(f->context, 301, XUI_POINTER_TYPE_TOUCH, x + delta, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK && !xuiGetPointerCaptureEx(f->context, 301, XUI_POINTER_TYPE_TOUCH));
}

static void test_ranges(chart_fixture_t* f, int run_perf)
{
	enum { POINT_COUNT = 65536, QUERIES = 2048 };
	xui_chart_point_t* points = calloc(POINT_COUNT, sizeof(*points));
	int line = -1, bar0 = -1, bar1 = -1, i;
	double minx, maxx, miny, maxy;
	double start;
	EXPECT(points != NULL);
	if (!points) return;
	for (i = 0; i < POINT_COUNT; ++i) { points[i].x = 10.0 + i; points[i].y = 20.0 + i; }
	EXPECT(xuiChartClearSeries(f->chart) == XUI_OK && xuiChartResetViewRange(f->chart) == XUI_OK);
	EXPECT(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_LINE, "many", &line) == XUI_OK);
	EXPECT(xuiChartSetSeriesData(f->chart, line, points, POINT_COUNT) == XUI_OK);
	EXPECT(xuiChartGetViewRange(f->chart, NULL, &maxx, NULL, &maxy) == 0 &&
		maxx > points[POINT_COUNT - 1].x && maxy > points[POINT_COUNT - 1].y);
	if (run_perf) {
		start = xrtTimer();
		for (i = 0; i < QUERIES; ++i) {
			if (xuiChartGetViewRange(f->chart, NULL, &maxx, NULL, &maxy) != 0) break;
		}
		EXPECT(i == QUERIES);
		printf("chart range: %d points, %d warm queries, %.3f ms\n", POINT_COUNT, i, 1000.0 * (xrtTimer() - start));
	}
	EXPECT(xuiChartSetXAxis(f->chart, XUI_CHART_AXIS_CATEGORY) == XUI_OK);
	EXPECT(xuiChartGetViewRange(f->chart, &minx, &maxx, NULL, NULL) == 0 && minx == 0 && maxx == POINT_COUNT - 1);
	EXPECT(xuiChartSetYAxis(f->chart, XUI_CHART_AXIS_CATEGORY) == XUI_OK);
	EXPECT(xuiChartGetViewRange(f->chart, NULL, NULL, &miny, &maxy) == 0 && miny == 20 && maxy == 20 + POINT_COUNT - 1);
	EXPECT(xuiChartSetSeriesData(f->chart, line, points, 2) == XUI_OK);
	EXPECT(xuiChartGetViewRange(f->chart, NULL, &maxx, NULL, &maxy) == 0 && maxx == 1 && maxy == 21);
	EXPECT(xuiChartSetSeriesVisible(f->chart, line, 0) == XUI_OK);
	EXPECT(xuiChartGetViewRange(f->chart, &minx, &maxx, &miny, &maxy) == 0 && minx == 0 && maxx == 1 && miny == 0 && maxy == 1);
	EXPECT(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_BAR, "a", &bar0) == XUI_OK &&
		xuiChartAddSeries(f->chart, XUI_CHART_SERIES_BAR, "b", &bar1) == XUI_OK);
	EXPECT(xuiChartSetSeriesData(f->chart, bar0, points, 2) == XUI_OK && xuiChartSetSeriesData(f->chart, bar1, points, 2) == XUI_OK);
	EXPECT(xuiChartGetViewRange(f->chart, NULL, NULL, NULL, &maxy) == 0 && maxy == 21);
	EXPECT(xuiChartSetBarMode(f->chart, XUI_CHART_BAR_STACKED) == XUI_OK);
	EXPECT(xuiChartGetViewRange(f->chart, NULL, NULL, NULL, &maxy) == 0 && maxy == 42);
	EXPECT(xuiChartSetBarDirection(f->chart, XUI_CHART_BAR_HORIZONTAL) == XUI_OK);
	EXPECT(xuiChartGetViewRange(f->chart, NULL, &maxx, NULL, &maxy) == 0 && maxx == 42 && maxy == 1.5);
	EXPECT(xuiChartClearSeries(f->chart) == XUI_OK);
	EXPECT(xuiChartGetViewRange(f->chart, &minx, &maxx, &miny, &maxy) == 0 && minx == 0 && maxx == 1 && miny == 0 && maxy == 1);
	free(points);
}

int main(int argc, char** argv)
{
	chart_fixture_t f = {0};
	if (!init_chart(&f)) {
		fprintf(stderr, "chart audit setup failed\n");
		failures++;
	} else {
		test_plot_hit_clip(&f);
		test_gestures(&f);
		test_capture_lifetime(&f);
		test_ranges(&f, argc > 1 && strcmp(argv[1], "--perf") == 0);
	}
	if (f.context) xuiDestroy(f.context);
	if (f.font) f.proxy.tProxy.fontDestroy(&f.proxy.tProxy, f.font);
	printf("chart audit: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
