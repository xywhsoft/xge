#include "xge.h"
#include "xui.h"
#include "xui_test_recorder.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 320, HEIGHT = 220, COST_SAMPLES = 25, COST_NODES = 32, COST_PORTS = 64 };

static const uint32_t background = XUI_COLOR_RGBA(27, 40, 52, 255);
static const uint32_t node_color = XUI_COLOR_RGBA(58, 82, 106, 255);
static const uint32_t selected = XUI_COLOR_RGBA(36, 111, 94, 255);
static const uint32_t port_color = XUI_COLOR_RGBA(255, 234, 160, 255);
static const uint32_t edge_color = XUI_COLOR_RGBA(251, 76, 102, 255);
static const xui_rect_i_t damage = {0, 0, WIDTH, HEIGHT};

typedef struct {
	int nodes, ports, edges, fills;
} commands_t;

typedef struct {
	xui_context ui;
	xui_widget canvas;
	xui_surface target;
} fixture_t;

static xui_test_hooks_t original;
static commands_t commands;
static int failures;

#define OK(call) ((call) == XUI_OK)
#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++failures; \
} } while (0)
#define REQUIRE(expr) do { if (!(expr)) { \
	fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++failures; goto cleanup; \
} } while (0)

static int rect_fill(xui_test_hooks proxy, xui_draw_context draw, xui_rect_t rect, uint32_t color)
{
	++commands.fills;
	if (color == node_color || color == selected) ++commands.nodes;
	return original.drawRectFill(proxy, draw, rect, color);
}

static int circle_fill(xui_test_hooks proxy, xui_draw_context draw, float x, float y, float r, uint32_t color)
{
	if (color == port_color) ++commands.ports;
	return original.drawCircleFill(proxy, draw, x, y, r, color);
}

static int line(xui_test_hooks proxy, xui_draw_context draw, float x0, float y0, float x1, float y1,
	float width, uint32_t color)
{
	if (color == edge_color) ++commands.edges;
	return original.drawLine(proxy, draw, x0, y0, x1, y1, width, color);
}

static void capture(xui_test_hooks proxy)
{
	original = *proxy;
	proxy->drawRectFill = rect_fill;
	proxy->drawCircleFill = circle_fill;
	proxy->drawLine = line;
}

static int create_fixture(fixture_t* f, xui_test_hooks proxy, xui_flow_graph graph, int clipped)
{
	const xui_context_desc_t ctx = {.iSize = sizeof(ctx), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_surface_desc_t surface = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
		WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	const xui_flow_graph_desc_t desc = {.iSize = sizeof(desc), .pGraph = graph,
		.iBackgroundColor = background, .iGridColor = background, .iNodeColor = node_color,
		.iSelectedNodeColor = selected, .iPortColor = port_color, .iEdgeColor = edge_color};
	xui_widget root, clip;
	if (proxy) {
		if (!OK(xuiCreateEx(&ctx, &f->ui)) || !OK(xuiTestRecord(f->ui, proxy)) ||
		    !OK(proxy->surfaceCreate(proxy, &f->target, &surface))) return 0;
	} else if (!OK(xuiCreateXgeEx(&ctx, &f->ui)) || !OK(xuiSurfaceCreate(f->ui, &f->target, &surface))) {
		return 0;
	}
	return OK(xuiSetViewportSize(f->ui, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(f->ui, &root)) && OK(xuiSetRootWidget(f->ui, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiWidgetCreate(f->ui, &clip)) && OK(xuiWidgetAddChild(root, clip)) &&
		OK(xuiWidgetSetLayoutType(clip, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetSetOverflow(clip, XUI_OVERFLOW_CLIP)) &&
		OK(xuiWidgetSetRect(clip, (xui_rect_t){16, 12, clipped ? 200 : 280, 166})) &&
		OK(xuiFlowGraphWidgetCreate(f->ui, &f->canvas, &desc)) && OK(xuiWidgetAddChild(clip, f->canvas)) &&
		OK(xuiWidgetSetRect(f->canvas, (xui_rect_t){8, 10, 248, 170}));
}

static void destroy_fixture(fixture_t* f, xui_test_hooks proxy)
{
	if (f->ui) CHECK(OK(xuiDestroyChecked(f->ui)));
	if (f->target && proxy) proxy->surfaceDestroy(proxy, f->target);
	else if (f->target) CHECK(OK(xuiSurfaceReleaseChecked(f->target)));
}

static int add_node(xui_flow_graph graph, const char* id, float x, float y, float w, float h, int* index)
{
	const xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = id, .sType = "task", .sTitle = id,
		.fX = x, .fY = y, .fW = w, .fH = h};
	return OK(xuiFlowGraphAddNode(graph, &node, index));
}

static int add_port(xui_flow_graph graph, int index, const char* id, int direction)
{
	const xui_flow_port_desc_t port = {.iSize = sizeof(port), .sId = id,
		.iDirection = direction, .iKind = XUI_FLOW_PORT_CONTROL};
	return OK(xuiFlowGraphAddPort(graph, index, &port, NULL));
}

static int add_edge(xui_flow_graph graph, const char* id, const char* from, const char* to)
{
	const xui_flow_edge_desc_t edge = {.iSize = sizeof(edge), .sId = id, .sFromNode = from, .sFromPort = "out",
		.sToNode = to, .sToPort = "in", .iKind = XUI_FLOW_PORT_CONTROL, .iRouteStyle = XUI_FLOW_ROUTE_STRAIGHT};
	return OK(xuiFlowGraphAddEdge(graph, &edge, NULL));
}

static int create_pixel_graph(xui_flow_graph* graph)
{
	const xui_flow_viewport_t viewport = {.iSize = sizeof(viewport), .fPanX = 3, .fPanY = -2, .fZoom = 2,
		.fWidth = 248, .fHeight = 170};
	int left, right, cover, partial, below_left, below_right;
	return OK(xuiFlowGraphCreate(graph)) && OK(xuiFlowGraphSetViewport(*graph, &viewport)) &&
		add_node(*graph, "left", -43, 20, 40, 60, &left) && add_node(*graph, "right", 137, 20, 40, 60, &right) &&
		add_port(*graph, left, "out", XUI_FLOW_PORT_OUTPUT) && add_port(*graph, right, "in", XUI_FLOW_PORT_INPUT) &&
		add_edge(*graph, "crossing", "left", "right") &&
		add_node(*graph, "cover", 41, 28, 64, 70, &cover) && OK(xuiFlowGraphSelectNode(*graph, "cover", 1)) &&
		add_port(*graph, cover, "in0", XUI_FLOW_PORT_INPUT) &&
		add_port(*graph, cover, "out", XUI_FLOW_PORT_OUTPUT) && add_port(*graph, cover, "in2", XUI_FLOW_PORT_INPUT) &&
		add_node(*graph, "partial", 87, 56, 80, 60, &partial) && add_port(*graph, partial, "in", XUI_FLOW_PORT_INPUT) &&
		add_node(*graph, "below-left", 10, 115, 40, 60, &below_left) &&
		add_node(*graph, "below-right", 65, 115, 40, 60, &below_right) &&
		add_port(*graph, below_left, "out", XUI_FLOW_PORT_OUTPUT) &&
		add_port(*graph, below_right, "in", XUI_FLOW_PORT_INPUT) && add_edge(*graph, "culled", "below-left", "below-right");
}

static unsigned char cold[HEIGHT][WIDTH][4], next[HEIGHT][WIDTH][4];

static uint32_t pixel_digest(const void* data, size_t size)
{
	const unsigned char* bytes = data;
	uint32_t digest = UINT32_C(2166136261);
	for (size_t i = 0; i < size; ++i) digest = (digest ^ bytes[i]) * UINT32_C(16777619);
	return digest;
}

static void sample(const char* name, int x, int y, uint32_t expected)
{
	const unsigned char* p = cold[y][x];
	uint32_t actual = XUI_COLOR_RGBA(p[0], p[1], p[2], p[3]);
	if (actual != expected) {
		fprintf(stderr, "%s (%d,%d): got %08x, expected %08x\n", name, x, y, actual, expected);
		++failures;
	}
}

static int draw_pixels(const fixture_t* f, void* pixels, int repaint)
{
	xui_render_stats_t stats = {.iSize = sizeof(stats)};
	return OK(xuiSurfaceClear(f->target, 0)) && OK(xuiRender(f->ui, f->target, &damage, 1)) &&
		OK(xuiGetRenderStats(f->ui, &stats)) && !stats.iRecoveredErrors &&
		(stats.iUpdatedCaches > 0) == repaint && stats.iDrawnCaches > 0 &&
		OK(xuiSurfaceReadRGBA(f->target, pixels, WIDTH * 4));
}

static void count(const char* phase, int nodes, int edges, int ports, int max_fills)
{
	printf("%s: node fills=%d edge segments=%d port fills=%d total rect fills=%d\n",
		phase, commands.nodes, commands.edges, commands.ports, commands.fills);
	CHECK(commands.nodes == nodes && commands.edges == edges && commands.ports == ports && commands.fills <= max_fills);
}

/* Count the same fixture independently. The native pass is checked through
 * actual pixels and cache statistics and never installs drawing callbacks. */
static void command_cases(void)
{
	static xui_test_recorder_t state;
	xui_flow_graph graph = NULL;
	fixture_t f = {0};
	xuiTestRecorderInit(&state);
	capture(&state.hooks);
	REQUIRE(create_pixel_graph(&graph) && create_fixture(&f, &state.hooks, graph, 1));
	commands = (commands_t){0};
	REQUIRE(OK(xuiRender(f.ui, f.target, &damage, 1)));
	count("cold", 2, 1, 4, 24);
	commands = (commands_t){0};
	REQUIRE(OK(xuiRender(f.ui, f.target, &damage, 1)));
	count("warm retained", 0, 0, 0, 0);
	commands = (commands_t){0};
	REQUIRE(OK(xuiWidgetInvalidate(f.canvas, XUI_WIDGET_DIRTY_CACHE)) &&
		OK(xuiRender(f.ui, f.target, &damage, 1)));
	count("warm repaint", 2, 1, 4, 24);
cleanup:
	destroy_fixture(&f, &state.hooks);
	if (graph) CHECK(OK(xuiFlowGraphDestroyChecked(graph)));
}

static void pixel_cases(void)
{
	xui_flow_graph graph = NULL;
	fixture_t f = {0};
	REQUIRE(create_pixel_graph(&graph) && create_fixture(&f, NULL, graph, 1));
	/* No layout, render preparation, hit test, or input primes the first frame. */
	REQUIRE(draw_pixels(&f, cold, 1));
	sample("background", 32, 32, background);
	sample("offscreen endpoints still connect", 80, 98, edge_color);
	sample("node paints over edge", 144, 98, selected);
	sample("edge reappears behind node", 198, 98, edge_color);
	sample("edge inside parent clip", 214, 98, edge_color);
	sample("edge outside parent clip", 218, 98, 0);
	sample("partial node inside parent clip", 212, 142, node_color);
	sample("partial node outside parent clip", 218, 142, 0);
	sample("input port 0", 112, 110, port_color);
	sample("output port 1", 176, 119, port_color);
	sample("input port 2", 112, 127, port_color);
	REQUIRE(draw_pixels(&f, next, 0));
	CHECK(memcmp(cold, next, sizeof(cold)) == 0);
	REQUIRE(OK(xuiWidgetInvalidate(f.canvas, XUI_WIDGET_DIRTY_CACHE)) && draw_pixels(&f, next, 1));
	CHECK(memcmp(cold, next, sizeof(cold)) == 0);
	printf("native %dx%d RGBA: cold/retained/repaint byte comparison, cold digest %08x\n",
		WIDTH, HEIGHT, pixel_digest(cold, sizeof(cold)));
cleanup:
	destroy_fixture(&f, NULL);
	if (graph) CHECK(OK(xuiFlowGraphDestroyChecked(graph)));
}

static int frame(void* user)
{
	(void)user;
	int status = xgeBegin();
	if (status == XGE_OK) {
		pixel_cases();
		status = xgeEnd();
	}
	xgeQuit();
	return status;
}

static int elapsed_compare(const void* a, const void* b)
{
	const LONGLONG x = *(const LONGLONG*)a, y = *(const LONGLONG*)b;
	return (x > y) - (x < y);
}

static int timed_render(const fixture_t* f, LONGLONG* elapsed)
{
	LARGE_INTEGER start, stop;
	commands = (commands_t){0};
	QueryPerformanceCounter(&start);
	int result = xuiRender(f->ui, f->target, &damage, 1);
	QueryPerformanceCounter(&stop);
	*elapsed = stop.QuadPart - start.QuadPart;
	return OK(result);
}

static void cost_cases(void)
{
	static xui_test_recorder_t state;
	xui_flow_graph graph = NULL;
	fixture_t f = {0};
	LARGE_INTEGER freq;
	LONGLONG times[3][COST_SAMPLES];
	const char* phases[] = {"cold", "warm retained", "warm repaint"};
	xuiTestRecorderInit(&state);
	capture(&state.hooks);
	REQUIRE(QueryPerformanceFrequency(&freq) && OK(xuiFlowGraphCreate(&graph)));
	for (int i = 0; i < COST_NODES; ++i) {
		int node;
		char id[16];
		snprintf(id, sizeof(id), "node-%d", i);
		REQUIRE(add_node(graph, id, 16.0f, 12.0f, 160.0f, 132.0f, &node));
		for (int j = 0; j < COST_PORTS; ++j) {
			snprintf(id, sizeof(id), "port-%d", j);
			REQUIRE(add_port(graph, node, id, j % 2 ? XUI_FLOW_PORT_OUTPUT : XUI_FLOW_PORT_INPUT));
		}
	}
	for (int i = 0; i < COST_SAMPLES; ++i) {
		REQUIRE(create_fixture(&f, &state.hooks, graph, 0));
		for (int phase = 0; phase < 3; ++phase) {
			int paint = phase != 1;
			if (phase == 2) REQUIRE(OK(xuiWidgetInvalidate(f.canvas, XUI_WIDGET_DIRTY_CACHE)));
			REQUIRE(timed_render(&f, &times[phase][i]));
			if (i == 0) count(phases[phase], paint * COST_NODES, 0, paint * COST_NODES * COST_PORTS,
				paint * (COST_NODES + 24));
			else CHECK(commands.nodes == paint * COST_NODES && commands.ports == paint * COST_NODES * COST_PORTS);
		}
		destroy_fixture(&f, &state.hooks);
		f = (fixture_t){0};
	}
	for (int phase = 0; phase < 3; ++phase) {
		qsort(times[phase], COST_SAMPLES, sizeof(times[phase][0]), elapsed_compare);
		printf("%s: median %.1f us (%d frames, %d nodes x %d ports)\n", phases[phase],
			1e6 * times[phase][COST_SAMPLES / 2] / freq.QuadPart, COST_SAMPLES, COST_NODES, COST_PORTS);
	}
cleanup:
	destroy_fixture(&f, &state.hooks);
	if (graph) CHECK(OK(xuiFlowGraphDestroyChecked(graph)));
}

int main(int argc, char** argv)
{
	int status = XGE_OK;
	if (argc == 2 && strcmp(argv[1], "--cost") == 0) {
		cost_cases();
	} else if (argc == 1) {
		command_cases();
		const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
			.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "FlowGraph cold paint"};
		status = xgeInit(&desc);
		if (status == XGE_OK) {
			status = xgeRun(frame, NULL);
			xgeUnit();
		}
	} else {
		fprintf(stderr, "usage: %s [--cost]\n", argv[0]);
		return 2;
	}
	printf("FlowGraph cold paint: %d failures (backend status %d)\n", failures, status);
	return status != XGE_OK || failures != 0;
}
