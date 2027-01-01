/* Native offscreen regression. Run with both the default and the lean UI build. */
#include "xge.h"
#include "xui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(expr) do { if ( !(expr) ) { \
	fprintf(stderr, "xui_radius_test:%d: %s\n", __LINE__, #expr); exit(1); \
} } while (0)
#define OK(expr) do { int iStatus = (expr); if ( iStatus != 0 ) { \
	fprintf(stderr, "xui_radius_test:%d: %s returned %d\n", __LINE__, #expr, iStatus); exit(1); \
} } while (0)

enum { W = 288, H = 156 };
static unsigned char pixels[H][W][4], reference[H][W][4];
static xui_context ui;
static xui_surface target;
static xui_widget root;

static void attach(xui_widget widget, xui_rect_t rect)
{
	OK(xuiWidgetAddChild(root, widget));
	OK(xuiWidgetSetRect(widget, rect));
}

static int render(void)
{
	xui_rect_i_t damage = {0, 0, W, H};
	xui_render_stats_t stats = {.iSize = sizeof(stats)};
	OK(xuiUpdate(ui, 1.0f / 60.0f));
	OK(xuiContextXgeClearSurface(ui, target, 0));
	OK(xuiRender(ui, target, &damage, 1));
	OK(xuiGetRenderStats(ui, &stats));
	REQUIRE(!stats.iRecoveredErrors);
	OK(xuiContextXgeReadSurfaceRGBA(ui, target, pixels, W * 4));
	return stats.iUpdatedCaches;
}

static void paths(void)
{
	xui_path path = NULL;
	xui_painter painter = NULL;
	xui_path_style_t style = {.iSize = sizeof(style), .iStrokeColor = 0xffffffff, .fStrokeWidth = 2};
	OK(xuiPathCreate(&path));
	OK(xuiPathMoveTo(path, 0, 0));
	OK(xuiPathLineTo(path, 16, 16));
	OK(xuiPainterBegin(ui, target, &painter));
	int expected = XGE_ENABLE_SHAPE_EX ? XUI_OK : XUI_ERROR_UNSUPPORTED;
	REQUIRE(xuiPainterDrawPath(painter, path, &style, 1) == expected);
	xui_rect_t rect = {0, 0, 20, 20};
	REQUIRE(xuiPainterDrawSvgPath(painter, "M0 0 L16 16", rect, rect, &style, 1) == expected);
	for ( int i = 0; i < xuiVectorIconGetCount(); ++i ) {
		xui_rect_t slot = {i * 24, 32, 24, 24};
		OK(xuiPainterDrawVectorIcon(painter, xuiVectorIconGetName(i), slot, 0x2952e2ff));
	}
	OK(xuiDrawBox(xuiPainterGetDrawContext(painter), rect, 4, 0xffffffff, 1, 0x404040ff));
	OK(xuiDrawBox(xuiPainterGetDrawContext(painter), (xui_rect_t){28, 0, 21, 21},
		7, 0x3070d080, 1, 0x10204080));
	OK(xuiPainterEnd(painter));
	OK(xuiContextXgeReadSurfaceRGBA(ui, target, pixels, W * 4));
	REQUIRE(pixels[0][28][3] == 0 && pixels[1][38][3] == 128 && pixels[10][38][3] == 128);
	for ( int i = 0; i < xuiVectorIconGetCount(); ++i ) {
		int count = 0;
		for ( int y = 32; y < 56; ++y )
			for ( int x = i * 24; x < (i + 1) * 24; ++x ) count += pixels[y][x][3] > 64;
		REQUIRE(count > 15);
	}
	xuiPathDestroy(path);
}

/* Rebuilding an antialiased arc can round a channel up or down by one
 * on different shader variants. All straight pixels must match exactly. */
static int nearCapsuleEdge(int x, int y, xui_rect_t box)
{
	float r = box.fH * 0.5f;
	float dx = fabsf(x + 0.5f - box.fX - box.fW * 0.5f) - (box.fW * 0.5f - r);
	float dy = y + 0.5f - box.fY - r;
	return dx > 0 && fabsf(sqrtf(dx * dx + dy * dy) - r) < 2.0f;
}

static void checkRebuilt(xui_widget toggle)
{
	xui_rect_t track = xuiToggleGetTrackRect(toggle), thumb = xuiToggleGetThumbRect(toggle);
	for ( int y = 0; y < H; ++y ) for ( int x = 0; x < W; ++x ) {
		if ( memcmp(reference[y][x], pixels[y][x], 4) == 0 ) continue;
		REQUIRE(nearCapsuleEdge(x - 124, y - 8, track) || nearCapsuleEdge(x - 124, y - 8, thumb));
		for ( int c = 0; c < 4; ++c ) REQUIRE(abs(reference[y][x][c] - pixels[y][x][c]) <= 1);
	}
}

/* Compose cached controls into two damage regions under a host pass. */
static void compose(xui_widget button)
{
	xge_render_target_t host = {0};
	xge_pass_t pass = {0};
	OK(xgeRenderTargetCreate(&host, 64, 64));
	OK(xuiContextXgeClearSurface(ui, target, 0));
	uint32_t before, after;
	OK(xuiSurfaceGetGeneration(target, &before));
	xgePassInit(&pass, &host, 0, 0);
	OK(xgePassBegin(&pass));
	xge_camera_t camera = xgeCameraDefault(64, 64);
	camera.fRotation = 0.25f;
	xgeCameraSet(&camera);
	xgeViewportSetPixels((xge_rect_i_t){3, 4, 55, 50});
	xgeClipSetPixels((xge_rect_i_t){8, 9, 25, 26});
	xui_rect_i_t damage[] = {{0, 0, 70, H}, {70, 0, W - 70, H}};
	xui_draw_context manual = NULL;
	REQUIRE(xuiDrawBegin(target, &manual) == XUI_ERROR_BUSY && !manual);
	OK(xuiWidgetInvalidate(button, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
	OK(xuiRender(ui, target, damage, 2));
	xui_render_stats_t stats = {.iSize = sizeof(stats)};
	OK(xuiGetRenderStats(ui, &stats));
	REQUIRE(stats.iUpdatedCaches > 0 && !stats.iRecoveredErrors);
	REQUIRE(xgePassIsCurrent(&pass));
	xge_rect_i_t viewport = xgeViewportGetPixels(), clip = xgeClipGetPixels();
	REQUIRE(viewport.iX == 3 && viewport.iY == 4 && viewport.iW == 55 && viewport.iH == 50);
	REQUIRE(clip.iX == 8 && clip.iY == 9 && clip.iW == 25 && clip.iH == 26);
	REQUIRE(xgeCameraGet().fRotation == camera.fRotation);
	OK(xgePassEnd(&pass));
	OK(xuiSurfaceGetGeneration(target, &after));
	REQUIRE(after == before + 1);
	OK(xuiContextXgeReadSurfaceRGBA(ui, target, pixels, W * 4));
	REQUIRE(!memcmp(reference, pixels, sizeof(pixels)));
	xgeRenderTargetFree(&host);
}

/* Overlap covers the antialiased toggle corners. Preserve untouched holes. */
static void overlappingDamage(void)
{
	xui_rect_i_t damage[] = {
		{130, 10, 18, 18}, {118, 6, 55, 32}, {125, 5, 45, 33}, {118, 6, 55, 32},
		{-8, 12, 62, 21}, {18, 0, 8, 42}, {4, 22, 82, 4}, {98, 8, 8, 12},
		{14, 94, 61, 8}, {36, 60, 12, 65}, {2147483640, 2, 40, 12}, {140, 8, 14, 30}
	};
	int count = (int)(sizeof(damage) / sizeof(damage[0]));
	OK(xuiSurfaceClear(target, 0));
	OK(xuiRender(ui, target, damage, count));
	OK(xuiSurfaceReadRGBA(target, pixels, W * 4));
	for ( int y = 0; y < H; ++y ) for ( int x = 0; x < W; ++x ) {
		int covered = 0;
		for ( int i = 0; i < count; ++i ) {
			xui_rect_i_t r = damage[i];
			covered |= x >= r.iX && x - r.iX < r.iW && y >= r.iY && y - r.iY < r.iH;
		}
		if ( covered ) REQUIRE(!memcmp(pixels[y][x], reference[y][x], 4));
		else REQUIRE(!pixels[y][x][3]);
	}
}

/* Split the frame through both curved edges. Device pixels, including the
 * translucent coverage over the backing color, must match full composition. */
static void checkScaledDamage(xui_widget button)
{
	static unsigned char full[2 * H][2 * W][4], split[2 * H][2 * W][4];
	const float scales[] = {1, 1.25f, 1.5f, 2};
	const uint32_t backgrounds[] = {0, 0xf4f6faff, 0x171926ff};
	xui_rect_i_t damage[] = {
		{0, 0, 13, H}, {13, 0, 128, 15}, {13, 15, 128, H - 15}, {141, 0, W - 141, H}
	};
	xui_rect_i_t screen = {0, 0, W, H};
	xui_theme_t saved = {.iSize = sizeof(saved)};
	OK(xuiGetTheme(ui, &saved));
	for (int n = 0; n < 4; ++n) {
		float scale = scales[n];
		OK(xuiSetRenderScale(ui, scale));
		for (int b = 0; b < 3; ++b) {
			xui_theme_t theme = saved;
			theme.iBackgroundColor = backgrounds[b];
			theme.iStateNormalColor = b == 2 ? 0x444963ff : 0xe7ebf5ff;
			theme.iBorderColor = b == 2 ? 0x8b93aaff : 0x3e5071ff;
			OK(xuiSetTheme(ui, &theme));
			for (int rounded = 0; rounded < 2; ++rounded) {
				xui_surface_read_extent_t size;
				OK(xuiButtonSetRadius(button, rounded ? 8 : 0));
				OK(xuiUpdate(ui, 1.0f / 60));
				OK(xuiSurfaceClear(target, backgrounds[b]));
				OK(xuiRender(ui, target, &screen, 1));
				OK(xuiSurfaceReadPixels(target, full, W * 8, &size));
				REQUIRE(size.iWidth == W * scale && size.iHeight == H * scale);
				OK(xuiSurfaceClear(target, backgrounds[b]));
				OK(xuiRender(ui, target, damage, 1));
				if (!b) {
					OK(xuiSurfaceReadPixels(target, split, W * 8, &size));
					REQUIRE(!split[(int)(20 * scale)][(int)(30 * scale)][3]);
				}
				for (int part = 1; part < 4; ++part)
					OK(xuiRender(ui, target, &damage[part], 1));
				OK(xuiSurfaceReadPixels(target, split, W * 8, &size));
				for (int row = 0; row < size.iHeight; ++row) {
					if (memcmp(full[row], split[row], size.iWidth * 4u)) {
						fprintf(stderr, "scale=%.2f bg=%d rounded=%d row=%d\n", scale, b, rounded, row);
						REQUIRE(0);
					}
				}
				if (!b) {
					int corner = (int)(8 * scale);
					REQUIRE(full[corner][corner][3] == (rounded ? 0 : 255));
					REQUIRE(full[corner + 12][corner + 30][3] == 255);
				}
			}
		}
	}
	OK(xuiSetRenderScale(ui, 1));
	OK(xuiButtonSetRadius(button, 0));
	OK(xuiSetTheme(ui, &saved));
}

static int inputDependentPaint(xui_widget w, xui_draw_context draw, uint32_t id, void* user)
{
	(void)id;
	(void)user;
	uint32_t color = (xuiWidgetGetInputState(w) & XUI_WIDGET_STATE_HOVER) ? 0x00ff00ff : 0xff0000ff;
	return xuiDrawBox(draw, (xui_rect_t){0, 0, 101, 35}, 0, color, 0, 0);
}

static int movePointer(int x, int y)
{
	OK(xuiInputPointerMove(ui, x, y, 0));
	OK(xuiDispatchPendingEvents(ui));
	return render();
}

static void checkStateCache(xui_widget button)
{
	OK(xuiButtonSetColors(button, 0x2465ebff, 0xff2020ff, 0x2465ebff, 0x2465ebff, 0x2465ebff));
	REQUIRE(render() > 0);
	REQUIRE(movePointer(20, 20) == 0);
	REQUIRE(xuiGetHoverWidget(ui) == button && pixels[20][20][0] > 240);
	REQUIRE(movePointer(W - 1, H - 1) == 0 && pixels[20][20][2] > 220);
	xui_style_property_t prop = {.iSize = sizeof(prop), .sName = "button.radius",
		.iDirtyFlags = XUI_STYLE_DIRTY_DEFAULT,
		.tValue = {.iSize = sizeof(prop.tValue), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 9}};
	xui_state_style_desc_t state = {.iSize = sizeof(state), .sClass = "round-on-hover",
		.iStateMask = XUI_WIDGET_STATE_HOVER, .pProperties = &prop, .iPropertyCount = 1};
	OK(xuiStyleSetStateClass(ui, &state));
	OK(xuiWidgetAddStyleClass(button, state.sClass));
	render();
	REQUIRE(movePointer(20, 20) > 0 && !pixels[8][8][3]);
	REQUIRE(movePointer(W - 1, H - 1) > 0 && pixels[8][8][3] == 255);
	OK(xuiWidgetRemoveStyleClass(button, state.sClass));
	OK(xuiStyleRemoveStateClass(ui, state.sClass, state.iStateMask));
	OK(xuiWidgetSetCacheRenderCallback(button, inputDependentPaint, NULL));
	REQUIRE(render() > 0 && pixels[20][20][0] == 255);
	REQUIRE(movePointer(20, 20) > 0 && pixels[20][20][1] == 255);
	REQUIRE(movePointer(W - 1, H - 1) > 0 && pixels[20][20][0] == 255);
}

#if XUI_ENABLE_CHART
static void checkChart(void)
{
	xui_widget chart = NULL;
	int series;
	OK(xuiChartCreate(ui, &chart, NULL));
	attach(chart, (xui_rect_t){0, 0, W, H});
	OK(xuiChartSetLegendVisible(chart, 0));
	OK(xuiChartSetXAxis(chart, XUI_CHART_AXIS_VALUE));
	OK(xuiChartSetAnimation(chart, 0, 0));
	OK(xuiChartSetColors(chart, 0x101010ff, 0x101010ff, 0x101010ff, 0x101010ff,
		0x101010ff, 0x101010ff, 0x101010ff));
	OK(xuiChartAddSeries(chart, XUI_CHART_SERIES_LINE, "Line", &series));
	OK(xuiChartSetSeriesColor(chart, series, 0xff0000ff));
	OK(xuiChartSetSeriesSymbol(chart, series, XUI_CHART_SYMBOL_NONE));
	xui_chart_point_t data[] = {{.x = 0, .y = 1}, {.x = 0.2, .y = 1}, {.x = 1, .y = 1}};
	OK(xuiChartSetSeriesData(chart, series, data, 3));
	OK(xuiChartSetViewRange(chart, 0, 1, -2, 2));
	const float pattern[] = {10, 5};
	OK(xuiChartSetSeriesDash(chart, series, pattern, 2));
	REQUIRE(render() > 0);
	xui_vec2_t first, last;
	OK(xuiChartDataToPixel(chart, 0, 1, &first));
	OK(xuiChartDataToPixel(chart, 1, 1, &last));
	int y = (int)first.fY;
	REQUIRE(last.fX > first.fX + 60 && y > 0 && y + 1 < H);
	/* The middle sample must not restart the pattern. */
	for ( int x = (int)first.fX + 5; x + 8 < last.fX; x += 15 ) {
		REQUIRE(pixels[y][x][0] > 200 && pixels[y][x + 7][0] < 60);
	}
	data[0].y = -1;
	data[1].x = 0.5;
	data[1].y = 0.1;
	OK(xuiChartSetSeriesData(chart, series, data, 3));
	OK(xuiChartSetSeriesSmooth(chart, series, 1));
	OK(xuiChartSetSeriesAreaFill(chart, series, 1, 0x00ff0080));
	REQUIRE(render() > 0);
	for ( int sign = -1; sign <= 1; sign += 2 ) {
		xui_vec2_t inside, outside;
		OK(xuiChartDataToPixel(chart, 0.5 + sign * 0.38, sign * 0.3, &inside));
		OK(xuiChartDataToPixel(chart, 0.5 + sign * 0.38, -sign * 0.3, &outside));
		int green = pixels[(int)inside.fY][(int)inside.fX][1];
		REQUIRE(green > 125 && green < 145 && pixels[(int)outside.fY][(int)outside.fX][1] < 60);
	}
	/* Dragging the last sample past its neighbour must not double-blend the overlap. */
	xui_chart_point_t folded[] = {{.x = 0, .y = 1.5}, {.x = 1, .y = 1.5}, {.x = 0.2, .y = 0.9}};
	OK(xuiChartSetSeriesData(chart, series, folded, 3));
	OK(xuiChartSetXAxis(chart, XUI_CHART_AXIS_CATEGORY));
	OK(xuiChartSetXAxis(chart, XUI_CHART_AXIS_VALUE));
	OK(xuiChartSetSeriesAreaFill(chart, series, 0, 0));
	OK(xuiChartSetSeriesAreaFill(chart, series, 1, 0x00ff0080));
	for ( int smooth = 0; smooth <= 1; smooth++ ) {
		OK(xuiChartSetSeriesSmooth(chart, series, smooth));
		REQUIRE(render() > 0);
		xui_vec2_t sample;
		OK(xuiChartDataToPixel(chart, 0.5, 0.4, &sample));
		for ( int x = (int)sample.fX - 6; x < (int)sample.fX + 6; ++x ) {
			int green = pixels[(int)sample.fY][x][1];
			REQUIRE(green > 125 && green < 145);
		}
	}
	OK(xuiChartSetSeriesData(chart, series, data, 3));
	/* Far-off samples and a tiny, odd-length dash pattern must stay bounded. */
	const float tiny[] = {1e-20f, 0.1f, 1e-18f};
	OK(xuiChartSetSeriesDash(chart, series, tiny, 3));
	OK(xuiChartSetViewRange(chart, 0.499999, 0.500001, -2, 2));
	REQUIRE(render() > 0);
}
#endif

int main(void)
{
	xge_desc_t app = {.iWidth = 64, .iHeight = 64, .iRunMode = XGE_RUN_MANUAL, .iFlags = XGE_INIT_OFFSCREEN};
	xge_graphics_context graphics = NULL;
	xui_widget button, toggle;
	OK(xgeInit(&app));
	OK(xgeGraphicsContextCreateOffscreenOwned(&graphics, 64, 64, NULL));
	xui_context_desc_t desc;
	xuiContextDescDefault(&desc);
	desc.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	OK(xuiCreateXgeEx(&desc, &ui));
	OK(xuiContextXgeCreateSurfaceRGBA(ui, &target, W, H, NULL, 0,
		XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED));
	OK(xuiInputViewport(ui, W, H));
	OK(xuiWidgetCreate(ui, &root));
	OK(xuiSetRootWidget(ui, root));
	OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, W, H}));
	OK(xuiButtonCreate(ui, &button, NULL));
	OK(xuiButtonSetColors(button, 0x2465ebff, 0x2465ebff, 0x2465ebff, 0x2465ebff, 0x2465ebff));
	OK(xuiButtonSetBorder(button, 1, 0x1648a8ff));
	attach(button, (xui_rect_t){8, 8, 101, 35});
	xui_toggle_desc_t td = {.iSize = sizeof(td)};
	OK(xuiToggleCreate(ui, &toggle, &td));
	attach(toggle, (xui_rect_t){124, 8, 80, 35});
	REQUIRE(xuiButtonGetRadius(button) == 0 && xuiToggleGetTrackRadius(toggle) == XUI_RADIUS_CAPSULE);
	REQUIRE(xuiButtonSetRadius(toggle, 4) == XUI_ERROR_INVALID_ARGUMENT);
	REQUIRE(xuiButtonSetRadius(button, -0.5f) == XUI_ERROR_INVALID_ARGUMENT);
	REQUIRE(xuiButtonSetRadius(button, NAN) == XUI_ERROR_INVALID_ARGUMENT);
	REQUIRE(xuiToggleSetTrackRadius(toggle, INFINITY) == XUI_ERROR_INVALID_ARGUMENT);
	REQUIRE(xuiToggleSetTrackRadius(toggle, -2) == XUI_ERROR_INVALID_ARGUMENT);
#if XUI_ENABLE_PROGRESS
	xui_widget progress;
	OK(xuiProgressCreate(ui, &progress, NULL));
	OK(xuiProgressSetRange(progress, 0, 100));
	OK(xuiProgressSetValue(progress, 1));
	OK(xuiProgressSetColors(progress, 0x909090ff, 0xff0000ff));
	OK(xuiProgressSetTrackRadius(progress, XUI_RADIUS_CAPSULE));
	attach(progress, (xui_rect_t){8, 52, 100, 18});
#endif
#if XUI_ENABLE_CHECKBOX
	xui_widget check;
	OK(xuiCheckBoxCreate(ui, &check, NULL));
	OK(xuiCheckBoxSetRadius(check, 4));
	attach(check, (xui_rect_t){124, 50, 80, 26});
#endif
#if XUI_ENABLE_SLIDER && XUI_ENABLE_RANGE_SLIDER
	xui_widget slider, range;
	float radius;
	OK(xuiSliderCreate(ui, &slider, NULL));
	OK(xuiSliderGetMetrics(slider, NULL, NULL, &radius));
	REQUIRE(radius == 0);
	OK(xuiSliderSetMetrics(slider, 5, 13, XUI_RADIUS_CAPSULE));
	attach(slider, (xui_rect_t){8, 80, 110, 24});
	OK(xuiRangeSliderCreate(ui, &range, NULL));
	OK(xuiRangeSliderSetTrackRadius(range, XUI_RADIUS_CAPSULE));
	attach(range, (xui_rect_t){138, 80, 110, 24});
#endif
#if XUI_ENABLE_INPUT && XUI_ENABLE_NUMERIC_INPUT && XUI_ENABLE_COMBOBOX
	xui_widget input, number, combo;
	OK(xuiInputCreate(ui, &input, NULL));
	OK(xuiNumericInputCreate(ui, &number, NULL));
	OK(xuiComboBoxCreate(ui, &combo, NULL));
	OK(xuiInputSetRadius(input, 8));
	OK(xuiNumericInputSetRadius(number, 8));
	OK(xuiComboBoxSetRadius(combo, 8));
	attach(input, (xui_rect_t){8, 114, 82, 32});
	attach(number, (xui_rect_t){100, 114, 82, 32});
	attach(combo, (xui_rect_t){192, 114, 82, 32});
#endif
	OK(xgeBegin());
	OK(xuiContextXgeClearSurface(ui, target, 0));
	paths();
	REQUIRE(render() > 0);
	xui_rect_t track = xuiToggleGetTrackRect(toggle);
	int x = 124 + track.fX, y = 8 + track.fY;
	REQUIRE(track.fW == 38 && track.fH == 22);
	REQUIRE(pixels[8][8][3] == 255 && pixels[20][20][3] == 255);
	REQUIRE(pixels[y][x][3] == 0 && pixels[y + 11][x + 11][3] > 240);
#if XUI_ENABLE_PROGRESS
	REQUIRE(pixels[52][8][3] == 0 && pixels[61][8][0] > pixels[61][9][0]);
#endif
#if XUI_ENABLE_INPUT && XUI_ENABLE_NUMERIC_INPUT && XUI_ENABLE_COMBOBOX
	REQUIRE(!pixels[114][8][3] && !pixels[114][181][3] && !pixels[114][273][3]);
#endif
	memcpy(reference, pixels, sizeof(pixels));
	xui_cache_stats_t initial = {.iSize = sizeof(initial)}, final = {.iSize = sizeof(final)};
	OK(xuiGetCacheStats(ui, &initial));
	OK(xuiButtonSetRadius(button, 0));
	REQUIRE(render() == 0 && !memcmp(reference, pixels, sizeof(pixels)));
#if XUI_ENABLE_SLIDER && XUI_ENABLE_RANGE_SLIDER
	xui_rect_t knob = xuiRangeSliderGetStartKnobRect(range);
	int kx = 138 + knob.fX, ky = 80 + knob.fY;
	REQUIRE(pixels[ky][kx][3] == 255);
	xui_style_property_t thumb = {.iSize = sizeof(thumb), .sName = "rangeslider.knob.radius",
		.tValue = {.iSize = sizeof(thumb.tValue), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = XUI_RADIUS_CAPSULE}};
	OK(xuiWidgetSetInlineStyle(range, &thumb, 1));
	REQUIRE(!(xuiWidgetGetDirtyFlags(range) & XUI_WIDGET_DIRTY_LAYOUT));
	REQUIRE(render() > 0 && !pixels[ky][kx][3] && pixels[ky + knob.fH/2][kx + knob.fW/2][3] == 255);
	REQUIRE(xuiHitTest(ui, kx, ky, 0) == range && render() == 0);
	OK(xuiWidgetSetInlineStyle(range, NULL, 0));
	REQUIRE(render() > 0 && !memcmp(reference, pixels, sizeof(pixels)));
	OK(xuiSliderSetMetrics(slider, 5, 13, 0));
	REQUIRE(!(xuiWidgetGetDirtyFlags(slider) & XUI_WIDGET_DIRTY_LAYOUT));
	OK(xuiSliderSetMetrics(slider, 5, 13, XUI_RADIUS_CAPSULE));
#endif
	OK(xuiButtonSetRadius(button, 6));
	OK(xuiToggleSetTrackRadius(toggle, 0));
	REQUIRE(!(xuiWidgetGetDirtyFlags(button) & XUI_WIDGET_DIRTY_LAYOUT));
	REQUIRE(render() > 0 && pixels[8][8][3] == 0 && pixels[y][x][3] == 255);
	/* The opaque border and the opaque fill partition the same coverage. */
	REQUIRE(pixels[9][58][3] == 255);
	REQUIRE(pixels[10][12][3] > 220);
	xui_style_property_t prop = {.iSize = sizeof(prop), .sName = "button.radius",
		.tValue = {.iSize = sizeof(prop.tValue), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = XUI_RADIUS_CAPSULE}};
	OK(xuiWidgetSetInlineStyle(button, &prop, 1));
	REQUIRE(render() > 0 && pixels[10][12][3] == 0);
	REQUIRE(xuiButtonGetRadius(button) == 6);
	REQUIRE(xuiHitTest(ui, 8, 8, 0) == button);
	OK(xuiWidgetSetInlineStyle(button, NULL, 0));
	REQUIRE(render() > 0 && pixels[10][12][3] > 220);
	OK(xuiButtonSetRadius(button, 1000));
	REQUIRE(render() > 0 && pixels[10][12][3] == 0 && xuiButtonGetRadius(button) == 1000);
	OK(xuiButtonSetRadius(button, 0));
	OK(xuiToggleSetTrackRadius(toggle, XUI_RADIUS_CAPSULE));
	REQUIRE(render() > 0);
	checkRebuilt(toggle);
	memcpy(reference, pixels, sizeof(pixels));
	REQUIRE(render() == 0 && !memcmp(reference, pixels, sizeof(pixels)));
	OK(xuiGetCacheStats(ui, &final));
	REQUIRE(initial.iSurfaceCount == final.iSurfaceCount && initial.iUsedBytes == final.iUsedBytes);
	compose(button);
	overlappingDamage();
	checkScaledDamage(button);
	checkStateCache(button);
#if XUI_ENABLE_CHART
	checkChart();
#endif
	OK(xgeEnd());
	OK(xuiSurfaceReleaseChecked(target));
	OK(xuiDestroyChecked(ui));
	OK(xgeGraphicsContextReleaseChecked(graphics));
	OK(xgeUnitChecked());
	printf("xui_radius_test passed (ShapeEx=%d)\n", XGE_ENABLE_SHAPE_EX);
	return 0;
}
