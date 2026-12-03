#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <float.h>
#include <math.h>
#include <stdio.h>

enum { WIDTH = 480, HEIGHT = 320 };
typedef struct fixture_t {
	HWND window;
	xui_context ui;
	xui_widget chart;
	xui_rect_t plot, world;
	int input_errors;
} fixture_t;

typedef struct range_t { double left, right, bottom, top; } range_t;
static int checks, failures, setup_failed, ran;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "Chart Win32 range:%d: %s\n", __LINE__, #expr); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { setup_failed = 1; \
	fprintf(stderr, "Chart Win32 range setup:%d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

static void count_errors(xui_context ui, const xui_error_info_t* error, void* user)
{
	(void)ui;
	if (error->iStage == XUI_ERROR_STAGE_INPUT) ++((fixture_t*)user)->input_errors;
}

static int pump(fixture_t* f)
{
	return OK(xuiProxyXgePumpInputRect(f->ui, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->ui));
}

static int mouse(fixture_t* f, UINT msg, WPARAM keys, POINT p)
{
	SendMessageW(f->window, msg, keys, MAKELPARAM(p.x, p.y));
	return pump(f);
}

static POINT plot_point(const fixture_t* f, double x, double y)
{
	return (POINT){f->world.fX + f->plot.fX + lround(x * f->plot.fW),
		f->world.fY + f->plot.fY + lround(y * f->plot.fH)};
}

static int wheel(fixture_t* f, POINT p, int delta)
{
	return ClientToScreen(f->window, &p) && mouse(f, WM_MOUSEWHEEL, MAKEWPARAM(0, delta), p);
}

static void drag(fixture_t* f, POINT from, POINT to)
{
	CHECK(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, from) && GetCapture() == f->window &&
		xuiGetPointerCapture(f->ui) == f->chart);
	CHECK(mouse(f, WM_MOUSEMOVE, MK_LBUTTON, to));
	CHECK(mouse(f, WM_LBUTTONUP, 0, to) && !GetCapture() && !xuiGetPointerCapture(f->ui));
}

static int read_range(fixture_t* f, range_t* r)
{
	return xuiChartGetViewRange(f->chart, &r->left, &r->right, &r->bottom, &r->top);
}

static int range_is(fixture_t* f, int manual, range_t want)
{
	range_t got = {0};
	int mode = read_range(f, &got);
	if (mode == manual && got.left == want.left && got.right == want.right &&
		got.bottom == want.bottom && got.top == want.top) return 1;
	fprintf(stderr, "  range (%d): [%.17g,%.17g] [%.17g,%.17g], want (%d): [%.17g,%.17g] [%.17g,%.17g]\n",
		mode, got.left, got.right, got.bottom, got.top,
		manual, want.left, want.right, want.bottom, want.top);
	return 0;
}

static int set_scatter(fixture_t* f, const xui_chart_point_t* p, int count)
{
	return OK(xuiChartClearSeries(f->chart)) && OK(xuiChartResetViewRange(f->chart)) &&
		OK(xuiChartAddSeries(f->chart, XUI_CHART_SERIES_SCATTER, "Points", NULL)) &&
		OK(xuiChartSetSeriesData(f->chart, 0, p, count));
}

static void typed_data(fixture_t* f)
{
	const xui_chart_point_t p[] = {{.x=100, .y=10}, {.x=-50, .y=30}, {.x=20, .y=50}};
	const xui_chart_point_t replaced[] = {{.x=6, .y=-9}, {.x=8, .y=-7}};
	const xui_chart_point_t rejected = {.x=NAN, .y=1};
	xui_vec2_t at;
	xui_chart_hit_t hit;
	range_t r;
	CHECK(set_scatter(f, p, 3));
	CHECK(OK(xuiChartSetXAxis(f->chart, XUI_CHART_AXIS_CATEGORY)) &&
		OK(xuiChartSetYAxis(f->chart, XUI_CHART_AXIS_CATEGORY)));
	CHECK(range_is(f, 0, (range_t){0, 2, 10, 50}));
	CHECK(OK(xuiChartDataToPixel(f->chart, 1, 30, &at)) &&
		OK(xuiChartHitTest(f->chart, at.fX, at.fY, &hit)) && hit.iPart == XUI_CHART_HIT_SERIES && hit.iItem == 1);
	CHECK(OK(xuiChartSetXAxis(f->chart, XUI_CHART_AXIS_VALUE)) &&
		OK(xuiChartSetYAxis(f->chart, XUI_CHART_AXIS_VALUE)));
	CHECK(range_is(f, 0, (range_t){-57.5, 107.5, 0, 52.5}));
	CHECK(OK(xuiChartDataToPixel(f->chart, -50, 30, &at)) &&
		OK(xuiChartHitTest(f->chart, at.fX, at.fY, &hit)) && hit.iPart == XUI_CHART_HIT_SERIES && hit.iItem == 1);
	CHECK(xuiChartSetSeriesData(f->chart, 0, &rejected, 1) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiChartSetViewRange(f->chart, 1, 1, 0, 1) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(range_is(f, 0, (range_t){-57.5, 107.5, 0, 52.5}));
	CHECK(OK(xuiChartSetViewRange(f->chart, -20, 20, 5, 25)));
	CHECK(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, plot_point(f, .5, .5)) && xuiGetPointerCapture(f->ui) == f->chart);
	CHECK(OK(xuiChartSetSeriesVisible(f->chart, 0, 0)) && !xuiGetPointerCapture(f->ui));
	CHECK(mouse(f, WM_LBUTTONUP, 0, plot_point(f, .75, .75)) && !GetCapture());
	CHECK(OK(xuiChartSetSeriesData(f->chart, 0, replaced, 2)));
	CHECK(range_is(f, 1, (range_t){-20, 20, 5, 25}));
	CHECK(OK(xuiChartResetViewRange(f->chart)) && range_is(f, 0, (range_t){0, 1, 0, 1}));
	CHECK(OK(xuiChartSetSeriesVisible(f->chart, 0, 1)) && read_range(f, &r) == 0 &&
		r.left < 6 && r.right > 8 && r.bottom < -9 && r.top > -7);
	CHECK(OK(xuiChartSetViewRange(f->chart, 6, 7, -9, -8)) &&
		mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, plot_point(f, .5, .5)) && xuiGetPointerCapture(f->ui) == f->chart);
	CHECK(OK(xuiChartSetSeriesData(f->chart, 0, replaced, 1)) && !xuiGetPointerCapture(f->ui));
	CHECK(mouse(f, WM_LBUTTONUP, 0, plot_point(f, .75, .75)) && !GetCapture() &&
		range_is(f, 1, (range_t){6, 7, -9, -8}));
	CHECK(OK(xuiChartResetViewRange(f->chart)) && read_range(f, &r) == 0 &&
		r.left < 6 && r.right > 6 && r.right < 8 && r.bottom < -9 && r.top > -9);
}

static void degenerate_ranges(fixture_t* f)
{
	const xui_chart_point_t singleton = {0};
	xui_vec2_t at;
	xui_chart_hit_t hit;
	range_t r;
	CHECK(set_scatter(f, &singleton, 1) && read_range(f, &r) == 0 &&
		r.left < 0 && r.right > 0 && r.bottom < 0 && r.top > 0);
	CHECK(OK(xuiChartDataToPixel(f->chart, 0, 0, &at)) &&
		OK(xuiChartHitTest(f->chart, at.fX, at.fY, &hit)) && hit.iPart == XUI_CHART_HIT_SERIES && hit.iItem == 0);
	CHECK(OK(xuiChartSetViewRange(f->chart, 0, DBL_TRUE_MIN, -10, 10)));
	CHECK(wheel(f, plot_point(f, 0, 0), WHEEL_DELTA) && read_range(f, &r) == 1 &&
		r.left == 0 && r.right == DBL_TRUE_MIN && fabs(r.bottom + 6) < 1e-12 && r.top == 10);
	CHECK(OK(xuiChartSetSeriesData(f->chart, 0, NULL, 0)) && OK(xuiChartResetViewRange(f->chart)) &&
		range_is(f, 0, (range_t){0, 1, 0, 1}));
}

static void ordinary_edges(fixture_t* f)
{
	const xui_chart_point_t p[] = {{.x=0, .y=-100}, {.x=100, .y=100}};
	const POINT center = plot_point(f, .5, .5), outside = plot_point(f, -.05, .5);
	const POINT corner = plot_point(f, 0, 0);
	range_t full, r;
	CHECK(set_scatter(f, p, 2) && read_range(f, &full) == 0);
	CHECK(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, center) && !xuiGetPointerCapture(f->ui));
	CHECK(mouse(f, WM_LBUTTONUP, 0, center) && !GetCapture() && wheel(f, outside, WHEEL_DELTA));
	CHECK(range_is(f, 0, full));
	CHECK(OK(xuiChartSetViewRange(f->chart, 20, 60, -30, 30)) && wheel(f, corner, WHEEL_DELTA));
	CHECK(read_range(f, &r) == 1 && r.left == 20 && fabs(r.right - 52) < 1e-12 &&
		fabs(r.bottom + 18) < 1e-12 && r.top == 30);
	CHECK(wheel(f, corner, -WHEEL_DELTA) && read_range(f, &r) == 1 && r.left == 20 &&
		fabs(r.right - 60) < 1e-12 && fabs(r.bottom + 30) < 1e-12 && r.top == 30);
	const POINT bottom_right = plot_point(f, 1, 1);
	const POINT inside = {bottom_right.x - 1, bottom_right.y - 1};
	double before_x, before_y, after_x, after_y;
	const float local_x = inside.x - f->world.fX, local_y = inside.y - f->world.fY;
	CHECK(wheel(f, bottom_right, WHEEL_DELTA) && range_is(f, 1, r));
	CHECK(OK(xuiChartPixelToData(f->chart, local_x, local_y, &before_x, &before_y)) &&
		wheel(f, inside, WHEEL_DELTA) && OK(xuiChartPixelToData(f->chart, local_x, local_y, &after_x, &after_y)) &&
		fabs(before_x - after_x) < 1e-12 && fabs(before_y - after_y) < 1e-12);
	CHECK(OK(xuiChartSetViewRange(f->chart, 20, 60, -30, 30)));
	drag(f, center, plot_point(f, -1.5, 2.5));
	CHECK(read_range(f, &r) == 1 && r.right == full.right && r.top == full.top &&
		fabs(r.left - (full.right - 40)) < 1e-12 && fabs(r.bottom - (full.top - 60)) < 1e-12);
	drag(f, center, plot_point(f, 3.5, -3.5));
	CHECK(read_range(f, &r) == 1 && r.left == full.left && r.bottom == full.bottom &&
		fabs(r.right - (full.left + 40)) < 1e-12 && fabs(r.top - (full.bottom + 60)) < 1e-12);
}

static void tiny_pan(fixture_t* f)
{
	const xui_chart_point_t p[] = {{.x=0, .y=-1e-12}, {.x=1e-12, .y=1e-12}};
	const POINT from = plot_point(f, .5, .5), to = plot_point(f, .75, .25);
	range_t r;
	CHECK(set_scatter(f, p, 2) && OK(xuiChartSetViewRange(f->chart, 2e-13, 6e-13, -2e-13, 2e-13)));
	drag(f, from, to);
	const double dx = 4e-13 * (from.x - to.x) / f->plot.fW;
	const double dy = 4e-13 * (to.y - from.y) / f->plot.fH;
	CHECK(read_range(f, &r) == 1 && fabs(r.left - (2e-13 + dx)) < 1e-26 &&
		fabs(r.right - (6e-13 + dx)) < 1e-26 && fabs(r.bottom - (-2e-13 + dy)) < 1e-26 &&
		fabs(r.top - (2e-13 + dy)) < 1e-26);
}

static void extreme_edges(fixture_t* f)
{
	const xui_chart_point_t p[] = {{.x=-DBL_MAX, .y=-DBL_MAX}, {.x=DBL_MAX, .y=DBL_MAX}};
	const xui_chart_point_t next[] = {{.x=4, .y=10}, {.x=6, .y=20}};
	const double half = .5 * DBL_MAX, quarter = .25 * DBL_MAX, upper = DBL_MAX - quarter;
	const POINT center = plot_point(f, .5, .5);
	const range_t full = {-DBL_MAX, DBL_MAX, -DBL_MAX, DBL_MAX};
	double x, y;
	xui_vec2_t at;
	range_t r;
	CHECK(set_scatter(f, p, 2) && range_is(f, 0, full));
	CHECK(OK(xuiChartDataToPixel(f->chart, DBL_MAX, -DBL_MAX, &at)) &&
		at.fX == f->plot.fX + f->plot.fW && at.fY == f->plot.fY + f->plot.fH &&
		OK(xuiChartPixelToData(f->chart, at.fX, at.fY, &x, &y)) && x == DBL_MAX && y == -DBL_MAX);
	CHECK(OK(xuiChartSetViewRange(f->chart, half, upper, -upper, -half)));
	drag(f, center, plot_point(f, -1.5, -1.5));
	CHECK(read_range(f, &r) == 1 && r.right == DBL_MAX && r.bottom == -DBL_MAX &&
		fabs((r.left - upper) / DBL_MAX) < 1e-15 && fabs((r.top + upper) / DBL_MAX) < 1e-15);
	drag(f, center, plot_point(f, 2.5, 2.5));
	CHECK(read_range(f, &r) == 1 && fabs((r.left - quarter) / DBL_MAX) < 1e-15 &&
		fabs((r.right - half) / DBL_MAX) < 1e-15 && fabs((r.bottom + half) / DBL_MAX) < 1e-15 &&
		fabs((r.top + quarter) / DBL_MAX) < 1e-15);
	CHECK(OK(xuiChartSetViewRange(f->chart, -.625 * DBL_MAX, .625 * DBL_MAX, -half, half)));
	drag(f, center, plot_point(f, 0, .5));
	CHECK(read_range(f, &r) == 1 && fabs(r.left / DBL_MAX + .25) < 1e-15 &&
		r.right == DBL_MAX && r.bottom == -half && r.top == half);
	CHECK(OK(xuiChartResetViewRange(f->chart)) && range_is(f, 0, full));
	CHECK(OK(xuiRenderPrepare(f->ui)) && xuiChartGetDirtyFlags(f->chart) == 0);
	CHECK(wheel(f, center, -WHEEL_DELTA));
	CHECK(range_is(f, 0, full) && xuiChartGetDirtyFlags(f->chart) == 0);
	CHECK(OK(xuiChartSetSeriesData(f->chart, 0, next, 2)) && read_range(f, &r) == 0 &&
		r.left < 4 && r.right > 6 && r.bottom == 0 && r.top > 20);
}

static void run(HWND window)
{
	fixture_t f = {.window = window};
	xui_context_desc_t config;
	xui_proxy_t proxy = xuiProxyXge();
	xui_widget root = NULL;
	xuiContextDescDefault(&config);
	config.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	REQUIRE(OK(xuiCreateEx(&config, &f.ui)) && OK(xuiSetProxy(f.ui, &proxy)) &&
		OK(xuiSetViewportSize(f.ui, WIDTH, HEIGHT)) && OK(xuiSetVirtualDpi(f.ui, 1)) &&
		OK(xuiWidgetCreate(f.ui, &root)) && OK(xuiSetRootWidget(f.ui, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiChartCreate(f.ui, &f.chart, NULL)) &&
		OK(xuiWidgetAddChild(root, f.chart)) && OK(xuiWidgetSetRect(f.chart, (xui_rect_t){22, 18, 430, 280})) &&
		OK(xuiChartSetLegendVisible(f.chart, 0)) && OK(xuiChartSetTooltipVisible(f.chart, 0)) &&
		OK(xuiSetErrorCallback(f.ui, count_errors, &f)) && OK(xuiLayout(f.ui)) && pump(&f));
	f.plot = xuiChartGetPlotRect(f.chart);
	f.world = xuiWidgetGetWorldRect(f.chart);
	REQUIRE(f.plot.fW > 100 && f.plot.fH > 100 && !IsWindowVisible(window));
	typed_data(&f);
	degenerate_ranges(&f);
	ordinary_edges(&f);
	tiny_pan(&f);
	extreme_edges(&f);
	CHECK(f.input_errors == 0);
cleanup:
	if (f.ui) CHECK(OK(xuiDestroyChecked(f.ui)));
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
			run(window);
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
	snprintf(name, sizeof(name), "XUI-Chart-Range-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "XUI Chart Win32 range", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Chart Win32 range: %d checks, %d failures (setup=%d, ran=%d, xge=%d)\n",
		checks, failures, setup_failed, ran, status);
	return status != XGE_OK || !ran || setup_failed ? 2 : failures ? 1 : 0;
}
