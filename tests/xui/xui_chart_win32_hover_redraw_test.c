#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>

enum { WIDTH = 360, HEIGHT = 256, CLIP_LEFT = 18, CLIP_TOP = 50, CLIP_RIGHT = 286 };
static const uint32_t tip = XUI_COLOR_RGBA(220, 51, 171, 255);
static unsigned char pixels[HEIGHT][WIDTH][4];
static xui_draw_circle_stroke_proc draw_circle;
static int checks, failures, setup, ran, rings;

typedef struct fixture_t {
	HWND window;
	xui_context ui;
	xui_widget chart;
	xui_proxy_t proxy;
	xui_surface target;
	int tips, item;
} fixture_t;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "Chart hover redraw line %d: %s\n", __LINE__, #expr); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { ++setup; \
	fprintf(stderr, "Chart hover redraw setup line %d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

static int track_ring(xui_proxy proxy, xui_draw_context draw, float x, float y,
	float radius, float width, uint32_t color)
{
	if (radius == 7 && width == 2) ++rings;
	return draw_circle(proxy, draw, x, y, radius, width, color);
}

static int tooltip(xui_widget widget, int series, int item, char* text, int capacity, void* user)
{
	fixture_t* f = user;
	(void)widget;
	(void)series;
	++f->tips;
	f->item = item;
	snprintf(text, (size_t)capacity, "Hover %d", item);
	return XUI_OK;
}

static int mouse(fixture_t* f, UINT msg, WPARAM buttons, POINT at)
{
	if (msg == WM_MOUSEWHEEL && !ClientToScreen(f->window, &at)) return 0;
	SendMessageW(f->window, msg, buttons, MAKELPARAM(at.x, at.y));
	return OK(xuiProxyXgePumpInputRect(f->ui, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->ui));
}

static int paint(fixture_t* f, int initial)
{
	const xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	f->tips = rings = 0;
	f->item = -1;
	return OK(xuiUpdate(f->ui, 0)) && (initial || xuiHasDamage(f->ui)) &&
		OK(xuiRender(f->ui, f->target, initial ? &full : NULL, initial ? 1 : 0)) &&
		OK(f->proxy.surfaceReadRGBA(&f->proxy, f->target, pixels, WIDTH * 4));
}

static void witness(fixture_t* f, const char* name, int expected, int edge)
{
	int count = 0, x0 = WIDTH, y0 = HEIGHT, x1 = -1, y1 = -1;
	for (int y = 0; y < HEIGHT; ++y) for (int x = 0; x < WIDTH; ++x) {
		const unsigned char* p = pixels[y][x];
		if (XUI_COLOR_RGBA(p[0], p[1], p[2], p[3]) != tip) continue;
		++count;
		if (x < x0) x0 = x;
		if (x > x1) x1 = x;
		if (y < y0) y0 = y;
		if (y > y1) y1 = y;
	}
	printf("%s: callback=%d item=%d ring=%d tooltip_pixels=%d bounds=(%d,%d)-(%d,%d)\n",
		name, f->tips, f->item, rings, count, x0, y0, x1, y1);
	if (expected >= 0) {
		CHECK(f->tips == 1 && f->item == expected && rings == 1);
		CHECK(count > 1400 && x1 - x0 >= 110 && y1 - y0 >= 22);
		CHECK(x0 >= CLIP_LEFT && x1 < CLIP_RIGHT && y0 >= CLIP_TOP);
		if (edge) CHECK(x1 < CLIP_RIGHT - 2 && y0 > CLIP_TOP + 2);
	} else {
		CHECK(f->tips == 0 && rings == 0);
		CHECK(count == 0);
	}
}

static POINT project(fixture_t* f, xui_chart_point_t point)
{
	xui_vec2_t pixel = {0};
	xui_rect_t world = xuiWidgetGetWorldRect(f->chart);
	CHECK(OK(xuiChartDataToPixel(f->chart, point.x, point.y, &pixel)));
	return (POINT){lroundf(world.fX + pixel.fX), lroundf(world.fY + pixel.fY)};
}

static int hit_at(fixture_t* f, POINT p, int expected)
{
	xui_chart_hit_t hit;
	xui_rect_t world = xuiWidgetGetWorldRect(f->chart);
	return OK(xuiChartHitTest(f->chart, p.x - world.fX, p.y - world.fY, &hit)) &&
		(expected < 0 ? hit.iPart == XUI_CHART_HIT_NONE :
			hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == 0 && hit.iItem == expected);
}

static void run(HWND window)
{
	fixture_t f = {.window = window, .proxy = xuiProxyXge()};
	xui_context_desc_t config;
	xui_widget root, parent;
	xui_font font = NULL;
	uint32_t background, plot, grid, axis, text, tip_text;
	int series;
	xui_chart_point_t data[] = {{.x = 0, .y = 0}, {.x = 100, .y = 100},
		{.x = 37, .y = 45}, {.x = 0, .y = 0}};
	const POINT corner = {CLIP_RIGHT - 2, CLIP_TOP + 2};
	const POINT outside = {CLIP_RIGHT + 2, CLIP_TOP + 2};
	const xui_surface_desc_t surface = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
		WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xuiContextDescDefault(&config);
	config.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	draw_circle = f.proxy.drawCircleStroke;
	f.proxy.drawCircleStroke = track_ring;
	REQUIRE(OK(xuiCreateEx(&config, &f.ui)) && OK(xuiSetProxy(f.ui, &f.proxy)) &&
		OK(xuiSetViewportSize(f.ui, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.ui, &root)) &&
		OK(xuiSetRootWidget(f.ui, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiWidgetCreate(f.ui, &parent)) && OK(xuiWidgetAddChild(root, parent)) &&
		OK(xuiWidgetSetRect(parent, (xui_rect_t){CLIP_LEFT, CLIP_TOP, CLIP_RIGHT - CLIP_LEFT, 193})) &&
		OK(xuiWidgetSetLayoutType(parent, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetSetOverflow(parent, XUI_OVERFLOW_HIDDEN)) &&
		OK(xuiChartCreate(f.ui, &f.chart, NULL)) && OK(xuiWidgetAddChild(parent, f.chart)) &&
		OK(xuiWidgetSetRect(f.chart, (xui_rect_t){14, -105, 300, 278})) &&
		OK(xuiChartSetXAxis(f.chart, XUI_CHART_AXIS_VALUE)) && OK(xuiChartSetLegendVisible(f.chart, 0)) &&
		OK(xuiChartSetViewRange(f.chart, 20, 80, 20, 80)) && OK(xuiLayout(f.ui)) &&
		OK(f.proxy.fontLoadFile(&f.proxy, &font, "res/xui/document_web/fonts/KaTeX_SansSerif-Regular.ttf", 14, XUI_FONT_FORMAT_TTF)) &&
		OK(xuiChartSetFont(f.chart, font)) && OK(xuiChartSetTooltipCallback(f.chart, tooltip, &f)) &&
		OK(xuiChartGetColors(f.chart, &background, &plot, &grid, &axis, &text, NULL, &tip_text)) &&
		OK(xuiChartSetColors(f.chart, background, plot, grid, axis, text, tip, tip_text)) &&
		OK(f.proxy.surfaceCreate(&f.proxy, &f.target, &surface)));
	const xui_rect_t world = xuiWidgetGetWorldRect(f.chart);
	REQUIRE(OK(xuiChartPixelToData(f.chart, CLIP_RIGHT + 2 - world.fX, CLIP_TOP - 2 - world.fY,
		&data[3].x, &data[3].y)) && OK(xuiChartAddSeries(f.chart, XUI_CHART_SERIES_SCATTER, "points", &series)) &&
		OK(xuiChartSetSeriesData(f.chart, series, data, 4)) && OK(xuiWidgetSetFocusable(f.chart, 0)) && paint(&f, 1));
	REQUIRE(xuiHitTest(f.ui, corner.x, corner.y, XUI_WIDGET_HIT_DEFAULT) == f.chart &&
		xuiHitTest(f.ui, outside.x, outside.y, XUI_WIDGET_HIT_DEFAULT) != f.chart && hit_at(&f, corner, 3));
	REQUIRE(mouse(&f, WM_MOUSEMOVE, 0, corner) && paint(&f, 0));
	witness(&f, "clipped corner", 3, 1);
	REQUIRE(mouse(&f, WM_MOUSEMOVE, 0, outside) && paint(&f, 0));
	witness(&f, "leave ancestor clip", -1, 0);

	POINT at = project(&f, data[2]);
	REQUIRE(hit_at(&f, at, 2) && mouse(&f, WM_MOUSEMOVE, 0, at) && paint(&f, 0));
	witness(&f, "interior hover", 2, 0);
	REQUIRE(mouse(&f, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), at) && hit_at(&f, at, 2) && paint(&f, 0));
	witness(&f, "wheel zoom on hovered point", 2, 0);
	REQUIRE(OK(xuiChartSetViewRange(f.chart, 20, 80, 20, 80)) && mouse(&f, WM_MOUSEMOVE, 0, at) && paint(&f, 0));
	POINT zoom_at = {at.x - 56, at.y};
	REQUIRE(mouse(&f, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), zoom_at) && hit_at(&f, zoom_at, -1) && paint(&f, 0));
	double min_x;
	REQUIRE(xuiChartGetViewRange(f.chart, &min_x, NULL, NULL, NULL) == 1 && min_x > 20);
	witness(&f, "wheel zoom without move", -1, 0);

	REQUIRE(OK(xuiChartSetViewRange(f.chart, 20, 80, 20, 80)) && mouse(&f, WM_MOUSEMOVE, 0, at) && paint(&f, 0));
	const POINT drag = {outside.x, at.y + 18};
	REQUIRE(mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, at) && xuiGetPointerCapture(f.ui) == f.chart &&
		mouse(&f, WM_MOUSEMOVE, MK_LBUTTON, drag) && mouse(&f, WM_LBUTTONUP, 0, drag) &&
		!xuiGetPointerCapture(f.ui) && xuiChartGetViewRange(f.chart, &min_x, NULL, NULL, NULL) == 1 && min_x < 20 && paint(&f, 0));
	witness(&f, "pan and release outside clip", -1, 0);

	REQUIRE(OK(xuiChartSetViewRange(f.chart, 20, 80, 20, 80)) && mouse(&f, WM_MOUSEMOVE, 0, at) && paint(&f, 0));
	data[2].x = 58;
	data[2].y = 36;
	REQUIRE(OK(xuiChartSetSeriesData(f.chart, series, data, 4)) && hit_at(&f, at, -1) && paint(&f, 0));
	witness(&f, "same-size data replacement without move", -1, 0);
	REQUIRE(mouse(&f, WM_MOUSEMOVE, 0, outside));
	at = project(&f, data[2]);
	REQUIRE(hit_at(&f, at, 2) && mouse(&f, WM_MOUSEMOVE, 0, at) && paint(&f, 0));
	witness(&f, "reenter after replacement", 2, 0);
cleanup:
	if (f.ui) CHECK(OK(xuiDestroyChecked(f.ui)));
	if (f.target) f.proxy.surfaceDestroy(&f.proxy, f.target);
	if (font) f.proxy.fontDestroy(&f.proxy, font);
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
	snprintf(name, sizeof(name), "XUI-Chart-Redraw-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "XUI Chart hover redraw", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Chart Win32 hover redraw: %d checks, %d failures, %d setup failures; frame=%d status=%d\n",
		checks, failures, setup, ran, status);
	return status != XGE_OK || !ran || setup ? 2 : failures != 0;
}
