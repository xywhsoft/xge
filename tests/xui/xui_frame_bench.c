/* Offscreen CPU frame timings. Compile against the headers of each tested SDK.
 * The timed interval includes Begin, input, update, UI rendering and End.
 * Setup, readback and printing run outside the interval. */
#include "xge.h"
#include "xui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <time.h>
#endif

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); exit(1); } } while (0)
#define OK(expr) do { int status_ = (expr); if (status_) { fprintf(stderr, "line %d: %s returned %d\n", __LINE__, #expr, status_); exit(1); } } while (0)

enum { W = 1280, H = 900, COLUMNS = 25, MAX_BUTTONS = 1000, MAX_FRAMES = 512, WARMUP = 8 };
enum scenario { COLD, SKIP, FULL, HOVER, DRAG, POPUP, SCROLL, ZOOM };
static const char* names[] = {"cold", "idle", "full", "hover", "drag", "popup", "scroll", "zoom"};
static xui_context ui;
static xui_surface target;
static xui_widget root, grid, buttons[MAX_BUTTONS], slider, popup, table, canvas;
static xui_flow_graph graph;
static int frames = 80, button_count = MAX_BUTTONS, rounded;
static unsigned char pixels[H][W][4];

#ifdef XUI_FRAME_PROBE
void xuiFrameProbeStart(void);
void xuiFrameProbeStop(void);
void xuiFrameProbeCollect(int drawn);
void xuiFrameProbeReport(int samples);
#define PROBE_COLUMNS ",composition_passes,passes,flushes,targets,paths,xrt_allocs"
#else
#define PROBE_COLUMNS ""
#endif

static double now_ms(void)
{
#ifdef _WIN32
	static LARGE_INTEGER frequency;
	LARGE_INTEGER stamp;
	if (!frequency.QuadPart) CHECK(QueryPerformanceFrequency(&frequency));
	CHECK(QueryPerformanceCounter(&stamp));
	return stamp.QuadPart * 1000.0 / frequency.QuadPart;
#else
	struct timespec ts;
	CHECK(!clock_gettime(CLOCK_MONOTONIC, &ts));
	return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
#endif
}

static void attach(xui_widget parent, xui_widget widget, xui_rect_t rect)
{
	OK(xuiWidgetAddChild(parent, widget));
	OK(xuiWidgetSetRect(widget, rect));
}

static void make_grid(void)
{
	OK(xuiWidgetCreate(ui, &grid));
	attach(root, grid, (xui_rect_t){0, 0, W, H});
	OK(xuiWidgetSetLayoutType(grid, XUI_LAYOUT_MANUAL));
	for (int i = 0; i < button_count; ++i) {
		OK(xuiButtonCreate(ui, &buttons[i], NULL));
		OK(xuiButtonSetText(buttons[i], "Run"));
		OK(xuiButtonSetBorder(buttons[i], 1, 0x3263a3ff));
#ifdef XUI_RADIUS_CAPSULE
		if (rounded) OK(xuiButtonSetRadius(buttons[i], 6));
#endif
		attach(grid, buttons[i], (xui_rect_t){3 + (i % COLUMNS) * 51, 2 + (i / COLUMNS) * 21, 48, 19});
	}
	xui_slider_desc_t desc = {.iSize = sizeof(desc)};
	OK(xuiSliderCreate(ui, &slider, &desc));
	OK(xuiSliderSetRange(slider, 0, 100));
	attach(grid, slider, (xui_rect_t){12, 852, 320, 32});
	xui_popup_desc_t pd = {.iSize = sizeof(pd), .pOwner = buttons[0], .fContentWidth = 240, .fContentHeight = 160};
	OK(xuiPopupCreate(ui, &popup, &pd));
	xui_widget content = xuiPopupGetContentWidget(popup);
	for (int i = 0; i < 4; ++i) {
		xui_widget item = NULL;
		OK(xuiButtonCreate(ui, &item, NULL));
		OK(xuiButtonSetText(item, "Action"));
		attach(content, item, (xui_rect_t){8, 6 + 34*i, 190, 26});
	}
}

static int row_count(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return 10000;
}

static int cell(xui_widget widget, int row, int column, xui_table_view_cell_t* output, void* user)
{
	(void)widget;
	(void)user;
	output->sText = (row + column) & 1 ? "Ready" : "Active";
	return 1;
}

static void make_table(void)
{
	static xui_table_view_column_t cols[8];
	for (int i = 0; i < 8; ++i)
		cols[i] = (xui_table_view_column_t){.iId = i + 1, .sTitle = "Status", .fWidth = 128};
	xui_table_view_desc_t desc = {.iSize = sizeof(desc), .arrColumns = cols, .iColumnCount = 8,
		.onCount = row_count, .onCell = cell};
	OK(xuiTableViewCreate(ui, &table, &desc));
	attach(root, table, (xui_rect_t){12, 12, 1120, 820});
}

static void make_graph(void)
{
	OK(xuiFlowGraphCreate(&graph));
	for (int i = 0; i < 60; ++i) {
		int index;
		char id[32], previous[32];
		snprintf(id, sizeof(id), "node-%d", i);
		snprintf(previous, sizeof(previous), "node-%d", i - 1);
		xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = id, .sType = "task", .sTitle = id,
			.fX = 18 + (i % 10) * 120, .fY = 12 + (i / 10) * 128, .fW = 88, .fH = 84};
		OK(xuiFlowGraphAddNode(graph, &node, &index));
		xui_flow_port_desc_t port = {.iSize = sizeof(port), .sId = "in",
			.iDirection = XUI_FLOW_PORT_INPUT, .iKind = XUI_FLOW_PORT_CONTROL};
		OK(xuiFlowGraphAddPort(graph, index, &port, NULL));
		port.sId = "out";
		port.iDirection = XUI_FLOW_PORT_OUTPUT;
		OK(xuiFlowGraphAddPort(graph, index, &port, NULL));
		if (i % 10) {
			xui_flow_edge_desc_t edge = {.iSize = sizeof(edge), .sId = id, .sFromNode = previous, .sFromPort = "out",
				.sToNode = id, .sToPort = "in", .iKind = XUI_FLOW_PORT_CONTROL, .iRouteStyle = XUI_FLOW_ROUTE_STRAIGHT};
			OK(xuiFlowGraphAddEdge(graph, &edge, NULL));
		}
	}
	xui_flow_graph_desc_t desc = {.iSize = sizeof(desc), .pGraph = graph};
	OK(xuiFlowGraphWidgetCreate(ui, &canvas, &desc));
	attach(root, canvas, (xui_rect_t){0, 0, W, H});
}

static void input(enum scenario mode, int i)
{
	switch (mode) {
	case HOVER:
		OK(xuiInputPointerMove(ui, 20 + 51*(i & 1), 10, 0));
		break;
	case DRAG:
		OK(xuiInputPointerMove(ui, 42 + (i*11) % 260, 868, XUI_POINTER_BUTTON_LEFT));
		break;
	case POPUP:
		OK(xuiPopupSetOpen(popup, !(i & 1)));
		CHECK(xuiPopupIsOpen(popup) == !(i & 1));
		break;
	case SCROLL:
		OK(xuiTableViewSetOffset(table, 0, (i + 1)*19.0f));
		break;
	case ZOOM: {
		xui_flow_viewport_t viewport = {.iSize = sizeof(viewport), .fZoom = 0.8f + (i % 20)*0.02f,
			.fWidth = W, .fHeight = H};
		OK(xuiFlowGraphSetViewport(graph, &viewport));
		break;
	}
	default:
		break;
	}
	OK(xuiDispatchPendingEvents(ui));
}

static int compare_ms(const void* a, const void* b)
{
	double x = *(const double*)a, y = *(const double*)b;
	return (x > y) - (x < y);
}

static void measure(enum scenario mode)
{
	double times[MAX_FRAMES];
	int samples = mode == COLD ? 1 : frames;
	int warmup = mode == COLD ? 0 : WARMUP;
	long long draws = 0, batches = 0, rebuilt = 0, composed = 0;
	int layouts = 0;
	xui_layout_stats_t layout = {.iSize = sizeof(layout)};
	OK(xuiGetLayoutStats(ui, &layout));
	if (mode == DRAG) {
		OK(xuiInputPointerDown(ui, 40, 868, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
		OK(xuiDispatchPendingEvents(ui));
		CHECK(xuiGetPointerCapture(ui) == slider);
	}
	for (int i = 0; i < samples + warmup; ++i) {
		xui_rect_i_t dirty = {0, 0, W, H};
		if (mode == HOVER) dirty = (xui_rect_i_t){0, 0, 105, 22};
		if (mode == DRAG) dirty = (xui_rect_i_t){12, 852, 320, 32};
		/* Manual offscreen runs accumulate draw and batch counts. */
		xge_frame_stats_t previous = xgeFrameStatsGet();
#ifdef XUI_FRAME_PROBE
		if (i >= warmup) xuiFrameProbeStart();
#endif
		double start = now_ms();
		OK(xgeBegin());
		input(mode, i);
		OK(xuiUpdate(ui, 1.0f / 60));
		if (mode != SKIP) {
			if (mode != HOVER && mode != DRAG) OK(xuiContextXgeClearSurface(ui, target, 0x192331ff));
			OK(xuiRender(ui, target, &dirty, 1));
		}
		OK(xgeEnd());
		double elapsed = now_ms() - start;
#ifdef XUI_FRAME_PROBE
		if (i >= warmup) xuiFrameProbeStop();
#endif
		xge_frame_stats_t frame = xgeFrameStatsGet();
		xui_render_stats_t render = {.iSize = sizeof(render)};
		if (mode != SKIP) OK(xuiGetRenderStats(ui, &render));
#ifdef XUI_FRAME_PROBE
		if (i >= warmup) xuiFrameProbeCollect(render.iDrawnCaches);
#endif
		CHECK(render.iRecoveredErrors == 0);
		if (mode == HOVER) CHECK(xuiGetHoverWidget(ui) == buttons[i & 1]);
		if (mode == FULL) CHECK(!render.iUpdatedCaches && render.iDrawnCaches >= button_count);
		if (mode == ZOOM && i >= warmup) CHECK(render.iUpdatedCaches > 0);
		if (mode == SCROLL && i >= warmup) {
			float x, y;
			OK(xuiTableViewGetOffset(table, &x, &y));
			CHECK(y == (i + 1)*19.0f);
			CHECK(render.iUpdatedCaches > 0);
		}
		uint32_t generation = layout.iGeneration;
		OK(xuiGetLayoutStats(ui, &layout));
		if (i < warmup) continue;
		times[i - warmup] = elapsed;
		draws += frame.iDrawCallCount - previous.iDrawCallCount;
		batches += frame.iBatchCount - previous.iBatchCount;
		rebuilt += render.iUpdatedCaches;
		composed += render.iDrawnCaches;
		layouts += generation != layout.iGeneration;
	}
	if (mode == DRAG) {
		CHECK(xuiSliderGetValue(slider) > 0);
		OK(xuiInputPointerUp(ui, 200, 868, XUI_POINTER_BUTTON_LEFT, 0));
		OK(xuiDispatchPendingEvents(ui));
	}
	xui_cache_stats_t cache = {.iSize = sizeof(cache)};
	OK(xuiGetCacheStats(ui, &cache));
	OK(xuiContextXgeReadSurfaceRGBA(ui, target, pixels, W*4));
	uint32_t digest = 2166136261u;
	for (size_t i = 0; i < sizeof(pixels); ++i) digest = (digest ^ ((unsigned char*)pixels)[i]) * 16777619u;
	qsort(times, samples, sizeof(times[0]), compare_ms);
	printf("%s,%d,%d,%d,%.4f,%.4f,%.2f,%.2f,%.2f,%.2f,%d,%d,%zu,%08x", names[mode],
		button_count, rounded, samples, (times[(samples-1)/2]+times[samples/2])/2, times[(95*samples-1)/100],
		(double)draws/samples, (double)batches/samples, (double)rebuilt/samples, (double)composed/samples,
		layouts, cache.iSurfaceCount, cache.iUsedBytes, digest);
#ifdef XUI_FRAME_PROBE
	xuiFrameProbeReport(samples);
#endif
	putchar('\n');
	fflush(stdout);
}

int main(int argc, char** argv)
{
	if (argc > 1) button_count = atoi(argv[1]);
	if (argc > 2) frames = atoi(argv[2]);
	if (argc > 3) rounded = atoi(argv[3]);
	CHECK(button_count >= 2 && button_count <= MAX_BUTTONS && frames >= 2 && frames <= MAX_FRAMES && frames % 2 == 0);
#ifndef XUI_RADIUS_CAPSULE
	CHECK(!rounded);
#endif
	xge_desc_t app = {.iWidth = W, .iHeight = H, .iRunMode = XGE_RUN_MANUAL, .iFlags = XGE_INIT_OFFSCREEN};
	xge_graphics_context graphics = NULL;
	xui_font font = NULL;
	OK(xgeInit(&app));
	OK(xgeGraphicsContextCreateOffscreenOwned(&graphics, W, H, NULL));
	OK(xuiCreateXge(&ui));
#ifdef _WIN32
	const char* path = "C:/Windows/Fonts/segoeui.ttf";
#else
	const char* path = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
#endif
	OK(xuiContextXgeLoadFont(ui, &font, path, 12, XUI_FONT_FORMAT_TTF));
	OK(xuiSetDefaultFont(ui, font));
	OK(xuiSetCacheBudget(ui, 256u * 1024 * 1024));
	OK(xuiContextXgeCreateSurfaceRGBA(ui, &target, W, H, NULL, 0,
		XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED));
	OK(xuiInputViewport(ui, W, H));
	OK(xuiWidgetCreate(ui, &root));
	OK(xuiSetRootWidget(ui, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, W, H}));
	make_grid();
	puts("scenario,buttons,rounded,samples,median_ms,p95_ms,draws,batches,updated,composed,layouts,surfaces,bytes,digest" PROBE_COLUMNS);
	measure(COLD);
	measure(SKIP);
	measure(FULL);
	measure(HOVER);
	measure(DRAG);
	measure(POPUP);
	OK(xuiWidgetSetVisible(grid, 0));
	make_table();
	CHECK(xuiTableViewGetRowCount(table) == 10000);
	measure(SCROLL);
	OK(xuiWidgetSetVisible(table, 0));
	make_graph();
	measure(ZOOM);
	OK(xuiDestroyChecked(ui));
	OK(xuiFlowGraphDestroyChecked(graph));
	OK(xuiFontReleaseChecked(font));
	OK(xuiSurfaceReleaseChecked(target));
	OK(xgeGraphicsContextReleaseChecked(graphics));
	OK(xgeUnitChecked());
	return 0;
}
