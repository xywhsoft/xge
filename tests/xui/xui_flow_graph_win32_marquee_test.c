#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef struct {
	unsigned nodes, edges, projections, additions, accessible, selected_ids;
} operation_counts;

#ifdef XUI_FLOW_GRAPH_INTERACTION_COUNTERS
/* Link only into measurement DLLs, with --wrap for the counted entry points. */
static operation_counts ops;
static unsigned fail_addition;
static int fail_selection_copy;

__declspec(dllexport) void xgeTestFlowGraphInteractionCounts(operation_counts* out, unsigned fail_at)
{
	if (out) *out = ops;
	else {
		ops = (operation_counts){0};
		fail_addition = fail_at;
	}
}

int __real_xuiFlowGraphGetNode(xui_flow_graph, int, xui_flow_node_info_t*);
int __wrap_xuiFlowGraphGetNode(xui_flow_graph graph, int index, xui_flow_node_info_t* info)
{
	++ops.nodes;
	return __real_xuiFlowGraphGetNode(graph, index, info);
}

int __real_xuiFlowGraphGetEdge(xui_flow_graph, int, xui_flow_edge_info_t*);
int __wrap_xuiFlowGraphGetEdge(xui_flow_graph graph, int index, xui_flow_edge_info_t* info)
{
	++ops.edges;
	return __real_xuiFlowGraphGetEdge(graph, index, info);
}

int __real_xuiFlowGraphWorldToScreen(xui_flow_graph, float, float, float*, float*);
int __wrap_xuiFlowGraphWorldToScreen(xui_flow_graph graph, float x, float y, float* sx, float* sy)
{
	++ops.projections;
	return __real_xuiFlowGraphWorldToScreen(graph, x, y, sx, sy);
}

int __real_xuiFlowGraphSelectNode(xui_flow_graph, const char*, int);
int __wrap_xuiFlowGraphSelectNode(xui_flow_graph graph, const char* id, int selected)
{
	fail_selection_copy = selected && ++ops.additions == fail_addition;
	int status = __real_xuiFlowGraphSelectNode(graph, id, selected);
	fail_selection_copy = 0;
	return status;
}

char* __real_xrtStrDup(const char*);
char* __wrap_xrtStrDup(const char* text)
{
	if (fail_selection_copy) {
		fail_selection_copy = 0;
		return NULL;
	}
	return __real_xrtStrDup(text);
}

int __real_xuiWidgetGetAccessibleNode(xui_widget, int, xui_accessible_node_t*);
int __wrap_xuiWidgetGetAccessibleNode(xui_widget widget, int index, xui_accessible_node_t* node)
{
	++ops.accessible;
	return __real_xuiWidgetGetAccessibleNode(widget, index, node);
}

int __real_xuiInternalFlowGraphGetSelectedId(xui_flow_graph, bool, int, const char**);
int __wrap_xuiInternalFlowGraphGetSelectedId(xui_flow_graph graph, bool edge, int index, const char** id)
{
	++ops.selected_ids;
	return __real_xuiInternalFlowGraphGetSelectedId(graph, edge, index, id);
}
#else

enum { WIDTH = 480, HEIGHT = 320, START_X = 220, START_Y = 126, END_X = 360, END_Y = 225 };
enum { SCALE_START_X = 23, SCALE_START_Y = 28, SCALE_END_X = 470, SCALE_END_Y = 310, BOX_NODES = 17 };

typedef struct {
	HWND host;
	xui_context context;
	xui_widget canvas;
	xui_flow_graph graph;
} fixture;

static int checks, failures, result = 2;
static int context_menu_mode;
static int scale_nodes, scale_edges, count_mode;
static void (*read_counts)(operation_counts*, unsigned);
static LARGE_INTEGER counter_frequency, counter_start;

int xuiInternalAccessibilityGetFocusedNode(xui_widget, uint64_t*);

typedef struct {
	xui_widget canvas;
	unsigned selection, focus, tree, bounds, node;
} event_counts;

static void on_accessible_event(xui_context context, xui_widget widget,
	const xui_accessibility_event_t* event, void* user)
{
	event_counts* events = user;
	(void)context;
	if (widget != events->canvas) return;
	switch (event->iType) {
	case XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED: ++events->selection; break;
	case XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED: ++events->focus; break;
	case XUI_ACCESSIBLE_EVENT_TREE_CHANGED: ++events->tree; break;
	case XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED: ++events->bounds; break;
	case XUI_ACCESSIBLE_EVENT_NODE_CHANGED: ++events->node; break;
	}
}

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr, label) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "FAIL: %s\n", label); } else { printf("PASS: %s\n", label); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { \
	fprintf(stderr, "FlowGraph Win32 setup:%d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

static int pump(const fixture* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int mouse(const fixture* f, UINT message, int x, int y)
{
	SendMessageW(f->host, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
	return pump(f);
}

static int select_original(const fixture* f)
{
	return OK(xuiFlowGraphClearSelection(f->graph)) && OK(xuiFlowGraphSelectNode(f->graph, "a", 1)) &&
		OK(xuiFlowGraphSelectEdge(f->graph, "a-to-b", 1));
}

static int selection_is(const fixture* f, int a, int b, int edge)
{
	return xuiFlowGraphGetSelectedNodeCount(f->graph) == a + b &&
		xuiFlowGraphGetSelectedEdgeCount(f->graph) == edge &&
		!!xuiFlowGraphIsNodeSelected(f->graph, "a") == a &&
		!!xuiFlowGraphIsNodeSelected(f->graph, "b") == b &&
		!!xuiFlowGraphIsEdgeSelected(f->graph, "a-to-b") == edge;
}

static int begin(const fixture* f)
{
	return mouse(f, WM_LBUTTONDOWN, START_X, START_Y) && GetCapture() == f->host &&
		xuiGetPointerCapture(f->context) == f->canvas && xuiGetFocusWidget(f->context) == f->canvas;
}

static int end(const fixture* f, int x, int y)
{
	return mouse(f, WM_LBUTTONUP, x, y) && !GetCapture() && !xuiGetPointerCapture(f->context);
}

static int add_graph(fixture* f)
{
	const xui_flow_viewport_t view = {.iSize = sizeof(view), .fZoom = 1, .fWidth = WIDTH, .fHeight = HEIGHT};
	const xui_flow_port_desc_t out = {.iSize = sizeof(out), .sId = "out", .iDirection = XUI_FLOW_PORT_OUTPUT, .iKind = XUI_FLOW_PORT_CONTROL};
	const xui_flow_port_desc_t in = {.iSize = sizeof(in), .sId = "in", .iDirection = XUI_FLOW_PORT_INPUT, .iKind = XUI_FLOW_PORT_CONTROL};
	const xui_flow_edge_desc_t edge = {.iSize = sizeof(edge), .sId = "a-to-b", .iKind = XUI_FLOW_PORT_CONTROL,
		.sFromNode = "a", .sFromPort = "out", .sToNode = "b", .sToPort = "in"};
	xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = "a", .sType = "task", .sTitle = "A",
		.fX = 50, .fY = 50, .fW = 84, .fH = 56};
	int a, b;
	if (!OK(xuiFlowGraphCreate(&f->graph)) || !OK(xuiFlowGraphSetViewport(f->graph, &view)) ||
		!OK(xuiFlowGraphAddNode(f->graph, &node, &a))) return 0;
	node.sId = "b";
	node.sTitle = "B";
	node.fX = 235;
	node.fY = 125;
	return OK(xuiFlowGraphAddNode(f->graph, &node, &b)) && OK(xuiFlowGraphAddPort(f->graph, a, &out, NULL)) &&
		OK(xuiFlowGraphAddPort(f->graph, b, &in, NULL)) && OK(xuiFlowGraphAddEdge(f->graph, &edge, NULL));
}

typedef struct {
	int calls;
	xui_flow_hit_t hit;
	float x, y;
} menu_probe;

static int context_menu(xui_widget widget, const xui_flow_hit_t* hit, float x, float y, void* user)
{
	menu_probe* probe = user;
	(void)widget;
	++probe->calls;
	probe->hit = *hit;
	probe->x = x;
	probe->y = y;
	printf("menu: type=%d node=%d edge=%d anchor=(%g,%g)\n", hit->iType, hit->iNode, hit->iEdge, x, y);
	return XUI_EVENT_DISPATCH_STOP;
}

static int menu_key(const fixture* f, int shift_f10)
{
	BYTE keys[256], saved[256];
	if (!GetKeyboardState(saved)) return 0;
	memcpy(keys, saved, sizeof(keys));
	if (shift_f10) keys[VK_SHIFT] |= 0x80;
	if (!SetKeyboardState(keys)) return 0;
	const UINT vk = shift_f10 ? VK_F10 : VK_APPS;
	const LPARAM lp = shift_f10 ? 0x00440001 : 0x015d0001;
	SendMessageW(f->host, shift_f10 ? WM_SYSKEYDOWN : WM_KEYDOWN, vk, lp);
	SendMessageW(f->host, shift_f10 ? WM_SYSKEYUP : WM_KEYUP, vk, lp | (LPARAM)0xc0000000u);
	const int ok = pump(f);
	return SetKeyboardState(saved) && ok;
}

static int run_context_menu(const fixture* f, xui_widget clip)
{
	menu_probe probe = {0};
	xui_flow_viewport_t view = {.iSize = sizeof(view), .fZoom = 2, .fPanX = -40, .fPanY = 60,
		.fWidth = WIDTH, .fHeight = HEIGHT};
	REQUIRE(OK(xuiFlowGraphWidgetSetContextMenu(f->canvas, context_menu, &probe)) &&
		OK(xuiSetFocusWidget(f->context, f->canvas)) && select_original(f));
	REQUIRE(menu_key(f, 0));
	CHECK(probe.calls == 1 && probe.hit.iType == XUI_FLOW_HIT_NODE && probe.hit.iNode == 0 &&
		probe.x == 70 && probe.y == 130 && selection_is(f, 1, 0, 1),
		"Menu key preserves selected-node priority and its visible anchor");

	REQUIRE(OK(xuiFlowGraphSelectNode(f->graph, "a", 0)) && menu_key(f, 1));
	CHECK(probe.calls == 2 && probe.hit.iType == XUI_FLOW_HIT_EDGE && probe.hit.iEdge == 0 &&
		probe.hit.iNode == -1 && probe.hit.tRect.fW > 0 && selection_is(f, 0, 0, 1),
		"Shift+F10 receives the selected edge without changing selection");
	/* The projected route starts at x=154 and ends at y=187, before the edge margin. */
	CHECK(probe.x == 20 + probe.hit.tRect.fX && probe.y == 24 + probe.hit.tRect.fY + probe.hit.tRect.fH &&
		probe.x == 150 && probe.y == 191,
		"visible edge menu anchors to the projected route");

	REQUIRE(OK(xuiFlowGraphSelectNode(f->graph, "a", 1)) && OK(xuiFlowGraphSetViewport(f->graph, &view)) && menu_key(f, 0));
	CHECK(probe.calls == 3 && probe.hit.iType == XUI_FLOW_HIT_NODE && probe.hit.iNode == 0 &&
		probe.hit.tRect.fY == 220 && probe.hit.tRect.fH == 56 && probe.x == 40 && probe.y == 294,
		"zoomed, partly clipped node anchors to its visible portion without changing hit bounds");

	view.fPanY = 170;
	REQUIRE(OK(xuiFlowGraphSetViewport(f->graph, &view)) && menu_key(f, 1));
	CHECK(probe.calls == 4 && probe.hit.iType == XUI_FLOW_HIT_NODE && probe.hit.iNode == 0 &&
		probe.x == 20 && probe.y == 294 && selection_is(f, 1, 0, 1),
		"offscreen node retains its identity and uses the visible canvas anchor");
	REQUIRE(OK(xuiFlowGraphSelectNode(f->graph, "a", 0)) && menu_key(f, 0));
	CHECK(probe.calls == 5 && probe.hit.iType == XUI_FLOW_HIT_EDGE && probe.hit.iEdge == 0 &&
		probe.x == 20 && probe.y == 294 && selection_is(f, 0, 0, 1),
		"offscreen edge retains its identity and uses the visible canvas anchor");

	REQUIRE(OK(xuiFlowGraphClearSelection(f->graph)) && menu_key(f, 0));
	CHECK(probe.calls == 6 && probe.hit.iType == XUI_FLOW_HIT_BACKGROUND && probe.x == 20 && probe.y == 294,
		"no selection still opens a background menu");

	view.fZoom = 1;
	view.fPanX = view.fPanY = 0;
	REQUIRE(OK(xuiFlowGraphSetViewport(f->graph, &view)));
	SendMessageW(f->host, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(88, 88));
	SendMessageW(f->host, WM_RBUTTONUP, 0, MAKELPARAM(88, 88));
	REQUIRE(pump(f));
	CHECK(probe.calls == 7 && probe.hit.iType == XUI_FLOW_HIT_NODE && probe.hit.iNode == 0 &&
		probe.x == 88 && probe.y == 88 && selection_is(f, 1, 0, 0),
		"right click still uses the pointer position and selects its hit");
	CHECK(xuiGetFocusWidget(f->context) == f->canvas && GetFocus() == f->host &&
		!xuiGetPointerCapture(f->context) && !xuiFlowGraphCanUndo(f->graph),
		"menu requests preserve focus and do not create capture or history");

	REQUIRE(begin(f) && menu_key(f, 0));
	CHECK(probe.calls == 7 && xuiGetPointerCapture(f->context) == f->canvas && GetCapture() == f->host,
		"Menu key leaves an active native marquee alone");
	REQUIRE(end(f, START_X, START_Y) && OK(xuiFlowGraphSelectNode(f->graph, "a", 1)) &&
		OK(xuiWidgetSetRect(clip, (xui_rect_t){0, 0, WIDTH, 100})) && OK(xuiLayout(f->context)) && menu_key(f, 0));
	CHECK(probe.calls == 8 && probe.hit.iType == XUI_FLOW_HIT_NODE && probe.hit.iNode == 0 &&
		probe.hit.tRect.fY == 50 && probe.hit.tRect.fH == 56 && probe.x == 70 && probe.y == 100,
		"Menu key resumes after release and respects a clipping ancestor");
	REQUIRE(OK(xuiFlowGraphWidgetSetContextMenu(f->canvas, NULL, NULL)));
	return 1;

cleanup:
	(void)xuiFlowGraphWidgetSetContextMenu(f->canvas, NULL, NULL);
	return 0;
}

static void scale_id(char out[24], char type, int index)
{
	snprintf(out, 24, "%c_%05d", type, index);
}

static int add_scale_graph(fixture* f)
{
	const xui_flow_viewport_t view = {.iSize = sizeof(view), .fZoom = 1, .fWidth = WIDTH, .fHeight = HEIGHT};
	const xui_flow_port_desc_t out = {.iSize = sizeof(out), .sId = "out", .iDirection = XUI_FLOW_PORT_OUTPUT, .iKind = XUI_FLOW_PORT_CONTROL};
	const xui_flow_port_desc_t in = {.iSize = sizeof(in), .sId = "in", .iDirection = XUI_FLOW_PORT_INPUT,
		.iKind = XUI_FLOW_PORT_CONTROL, .bMulti = 1};
	char id[24], from[24], to[24];
	xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = id, .sType = "task", .sTitle = "Scale node",
		.fW = 50, .fH = 39};
	if (!OK(xuiFlowGraphCreate(&f->graph)) || !OK(xuiFlowGraphSetViewport(f->graph, &view))) return 0;
	for (int i = 0; i < scale_nodes; ++i) {
		scale_id(id, 'n', i);
		if (i < BOX_NODES - 1) {
			node.fX = 35.0f + (i % 4) * 74.0f;
			node.fY = 34.0f + (i / 4) * 47.0f;
		} else if (i <= BOX_NODES + 1) {
			/* Partly visible, touching the clip edge, and fully clipped, respectively. */
			node.fX = i == BOX_NODES - 1 ? 360.0f : i == BOX_NODES ? 380.0f : 395.0f;
			node.fY = 45.0f;
		} else {
			node.fX = 1000.0f + i * 90.0f;
			node.fY = 500.0f;
		}
		if (!OK(xuiFlowGraphAddNode(f->graph, &node, NULL))) return 0;
	}
	scale_id(from, 'n', scale_nodes - 2);
	scale_id(to, 'n', scale_nodes - 1);
	if (!OK(xuiFlowGraphAddPort(f->graph, scale_nodes - 2, &out, NULL)) ||
		!OK(xuiFlowGraphAddPort(f->graph, scale_nodes - 1, &in, NULL))) return 0;
	const xui_flow_edge_desc_t edge = {.iSize = sizeof(edge), .sId = id, .iKind = XUI_FLOW_PORT_CONTROL,
		.sFromNode = from, .sFromPort = "out", .sToNode = to, .sToPort = "in"};
	for (int i = 0; i < scale_edges; ++i) {
		scale_id(id, 'e', i);
		if (!OK(xuiFlowGraphAddEdge(f->graph, &edge, NULL))) return 0;
	}
	return 1;
}

static void measure_begin(unsigned fail_at)
{
	if (read_counts) read_counts(NULL, fail_at);
	QueryPerformanceCounter(&counter_start);
}

static operation_counts measure_end(const char* phase)
{
	LARGE_INTEGER now;
	operation_counts counts = {0};
	QueryPerformanceCounter(&now);
	if (read_counts) read_counts(&counts, 0);
	printf("scale %-16s %7.3f ms; ", phase, 1000.0 * (now.QuadPart - counter_start.QuadPart) /
		counter_frequency.QuadPart);
	if (read_counts)
		printf("get_node=%u get_edge=%u project=%u select_node_add=%u accessible=%u selected_ids=%u\n",
			counts.nodes, counts.edges, counts.projections, counts.additions, counts.accessible, counts.selected_ids);
	else puts("uninstrumented");
	return counts;
}

static int scale_selection_is(const fixture* f, int box, int outside, int edges)
{
	char id[24];
	int matches = xuiFlowGraphGetSelectedNodeCount(f->graph) == (box == 1 ? BOX_NODES : box == 2 ? 1 : 0) + outside &&
		xuiFlowGraphGetSelectedEdgeCount(f->graph) == 2 * edges;
	for (int i = 0; matches && i < scale_nodes; ++i) {
		scale_id(id, 'n', i);
		matches = !!xuiFlowGraphIsNodeSelected(f->graph, id) ==
			((box == 1 && i < BOX_NODES) || (box == 2 && i == 0) || i >= scale_nodes - outside);
	}
	for (int i = 0; matches && i < scale_edges; ++i) {
		scale_id(id, 'e', i);
		matches = !!xuiFlowGraphIsEdgeSelected(f->graph, id) == (edges && (i == 0 || i == scale_edges - 1));
	}
	return matches;
}

static int scale_begin(const fixture* f)
{
	return mouse(f, WM_LBUTTONDOWN, SCALE_START_X, SCALE_START_Y) && GetCapture() == f->host &&
		xuiGetPointerCapture(f->context) == f->canvas;
}

static uint64_t accessible_id_at(const fixture* f, int index)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	return OK(xuiWidgetGetAccessibleNode(f->canvas, index, &node)) ? node.iId : 0;
}

static int focus_is(const fixture* f, uint64_t expected)
{
	uint64_t id = 0;
	measure_begin(0);
	int status = xuiInternalAccessibilityGetFocusedNode(f->canvas, &id);
	const operation_counts counts = measure_end("focus resolver");
	return status == XUI_OK && expected != 0 && id == expected && counts.selected_ids <= 2 &&
		counts.nodes == 0 && counts.edges == 0 && counts.projections == 0 && counts.accessible == 0;
}

static int run_scale_selection_events(const fixture* f, event_counts* events,
	const char* last, const char* prev, const char* edge_last)
{
	unsigned before, tree, bounds;
	REQUIRE(OK(xuiFlowGraphClearSelection(f->graph)) && OK(xuiFlowGraphSelectNode(f->graph, last, 1)) &&
		OK(xuiFlowGraphSelectEdge(f->graph, edge_last, 1)) && OK(xuiUpdate(f->context, 0)));
	before = events->selection;
	REQUIRE(OK(xuiFlowGraphSelectNode(f->graph, last, 0)) && OK(xuiFlowGraphSelectNode(f->graph, prev, 1)) &&
		OK(xuiUpdate(f->context, 0)));
	CHECK(events->selection == ++before, "same-count node replacement notifies");
	REQUIRE(OK(xuiFlowGraphSelectEdge(f->graph, edge_last, 0)) && OK(xuiFlowGraphSelectEdge(f->graph, "e_00000", 1)) &&
		OK(xuiUpdate(f->context, 0)));
	CHECK(events->selection == ++before, "same-count edge replacement notifies");
	REQUIRE(OK(xuiFlowGraphSelectNode(f->graph, last, 1)) && OK(xuiUpdate(f->context, 0)));
	before = events->selection;
	REQUIRE(OK(xuiFlowGraphSelectNode(f->graph, prev, 0)) && OK(xuiFlowGraphSelectNode(f->graph, prev, 1)) &&
		OK(xuiFlowGraphSelectEdge(f->graph, "e_00000", 1)) && OK(xuiUpdate(f->context, 0)));
	CHECK(events->selection == before, "reordered selection storage and idempotent writes do not notify");
	REQUIRE(scale_begin(f) && mouse(f, WM_MOUSEMOVE, SCALE_END_X, SCALE_END_Y));
	const LPARAM escape = 1 | ((LPARAM)MapVirtualKeyW(VK_ESCAPE, MAPVK_VK_TO_VSC) << 16);
	SendMessageW(f->host, WM_KEYDOWN, VK_ESCAPE, escape);
	SendMessageW(f->host, WM_KEYUP, VK_ESCAPE, escape | (LPARAM)0xc0000000u);
	REQUIRE(pump(f) && end(f, SCALE_END_X, SCALE_END_Y) && OK(xuiUpdate(f->context, 0)));
	CHECK(!GetCapture() && !xuiGetPointerCapture(f->context) && events->selection == before &&
		xuiFlowGraphGetSelectedNodeCount(f->graph) == 2 && xuiFlowGraphGetSelectedEdgeCount(f->graph) == 1,
		"Escape and stale release preserve selection and emit no selection event");
	if (read_counts) {
		CHECK(focus_is(f, accessible_id_at(f, 1 + scale_nodes)), "native focus prefers a selected edge over nodes");
	}
	REQUIRE(OK(xuiFlowGraphSelectEdge(f->graph, "e_00000", 0)) && OK(xuiUpdate(f->context, 0)));
	uint64_t last_id = accessible_id_at(f, scale_nodes);
	if (read_counts) {
		CHECK(focus_is(f, last_id), "native focus uses model order rather than selection-array order");
	}
	before = events->selection;
	tree = events->tree;
	bounds = events->bounds;
	REQUIRE(OK(xuiFlowGraphRemoveNode(f->graph, "n_00002")) && OK(xuiUpdate(f->context, 0)));
	CHECK(events->selection == before && events->tree == tree + 1 && events->bounds == bounds + 1 &&
		last_id != 0 && accessible_id_at(f, scale_nodes - 1) == last_id,
		"removing an unselected predecessor signals tree and bounds, not selection, and preserves ID");
	if (read_counts) {
		CHECK(focus_is(f, last_id), "native focus follows the retained identity after index shift");
	}
	REQUIRE(OK(xuiFlowGraphRemoveNode(f->graph, last)) && OK(xuiUpdate(f->context, 0)));
	CHECK(events->selection == before + 1 && xuiFlowGraphGetSelectedNodeCount(f->graph) == 1,
		"removing the selected node notifies exactly once");
	REQUIRE(OK(xuiFlowGraphClearSelection(f->graph)) && OK(xuiUpdate(f->context, 0)));
	CHECK(events->selection == before + 2, "clearing the last selection notifies exactly once");
	if (read_counts) {
		CHECK(focus_is(f, accessible_id_at(f, 0)), "empty selection resolves native focus to the canvas root");
	}
	return 1;
cleanup:
	return 0;
}

static int run_scale(const fixture* f)
{
	menu_probe probe = {0};
	event_counts events = {.canvas = f->canvas};
	BYTE saved[256], keys[256];
	char last[24], prev[24], edge_last[24];
	int key_state_saved = 0;
	int completed = 0;
	REQUIRE(GetKeyboardState(saved));
	key_state_saved = 1;
	memcpy(keys, saved, sizeof(keys));
	keys[VK_CONTROL] &= 0x7f;
	keys[VK_SHIFT] &= 0x7f;
	REQUIRE(SetKeyboardState(keys) && QueryPerformanceFrequency(&counter_frequency));
	REQUIRE(OK(xuiSetAccessibilityEventCallback(f->context, on_accessible_event, &events)));
	scale_id(last, 'n', scale_nodes - 1);
	scale_id(prev, 'n', scale_nodes - 2);
	scale_id(edge_last, 'e', scale_edges - 1);
	REQUIRE(OK(xuiFlowGraphSelectNode(f->graph, prev, 1)) &&
		OK(xuiFlowGraphSelectNode(f->graph, "n_00000", 1)) && OK(xuiFlowGraphSelectNode(f->graph, last, 1)) &&
		OK(xuiFlowGraphSelectEdge(f->graph, "e_00000", 1)) && OK(xuiFlowGraphSelectEdge(f->graph, edge_last, 1)));
	printf("fixture: %d nodes, %d edges, %d positive-area marquee targets\n", scale_nodes, scale_edges, BOX_NODES);
	measure_begin(0);
	REQUIRE(scale_begin(f));
	(void)measure_end("cold press");
	CHECK(scale_selection_is(f, 2, 2, 1), "press leaves selection unchanged");
	measure_begin(0);
	REQUIRE(end(f, SCALE_END_X, SCALE_END_Y));
	const operation_counts replace = measure_end("replace release");
	CHECK(scale_selection_is(f, 1, 0, 0), "replace selects only clipped-box intersections and clears selected edges");
	if (read_counts)
		CHECK(replace.nodes > 0 && replace.nodes <= 24 && replace.edges == 0 &&
			replace.projections > 0 && replace.projections <= 24 && replace.additions == BOX_NODES - 1,
			"replace budgets: 1..24 node reads/projections, zero edge reads, 16 adds");
	measure_begin(0);
	REQUIRE(OK(xuiUpdate(f->context, 0)));
	const operation_counts update = measure_end("post-update");
	printf("first update events: selection=%u node=%u bounds=%u tree=%u focus=%u\n",
		events.selection, events.node, events.bounds, events.tree, events.focus);
	CHECK(events.selection == 1 && events.node == 1 && events.bounds == 1 && events.tree == 0 && events.focus == 1,
		"first update coalesces selection and preserves node, initial bounds and focus notifications");
	if (read_counts)
		CHECK(update.nodes <= 4 && update.edges == 0 && update.projections <= 4 &&
			update.accessible <= 48 && update.selected_ids <= BOX_NODES && update.additions == 0,
			"post-update reads are bounded by selected focus and root notifications, not graph size");
	measure_begin(0);
	REQUIRE(OK(xuiRenderPrepare(f->context)));
	const operation_counts prepare = measure_end("post-prepare");
	if (read_counts)
		CHECK(prepare.nodes <= 48 && prepare.edges == 0 && prepare.projections <= 24 &&
			prepare.accessible == 0 && prepare.selected_ids == 0,
			"render preparation uses the warm geometry buckets and visible cards");
	measure_begin(0);
	REQUIRE(OK(xuiUpdate(f->context, 0)));
	const operation_counts idle = measure_end("idle update");
	CHECK(events.selection == 1 && events.focus == 1, "idle update does not repeat notifications");
	if (read_counts)
		CHECK(idle.nodes == 0 && idle.edges == 0 && idle.projections == 0 && idle.accessible == 0 && idle.selected_ids == 0,
			"idle update does not inspect items");

	REQUIRE(OK(xuiFlowGraphSelectNode(f->graph, last, 1)) && OK(xuiFlowGraphSelectNode(f->graph, prev, 1)) &&
		OK(xuiFlowGraphSelectEdge(f->graph, "e_00000", 1)) && OK(xuiFlowGraphSelectEdge(f->graph, edge_last, 1)));
	keys[VK_SHIFT] |= 0x80;
	REQUIRE(SetKeyboardState(keys) && scale_begin(f) && mouse(f, WM_MOUSEMOVE, SCALE_END_X, SCALE_END_Y));
	CHECK(scale_selection_is(f, 1, 2, 1), "large Shift preview leaves membership intact");
	measure_begin(0);
	REQUIRE(end(f, SCALE_END_X, SCALE_END_Y));
	const operation_counts toggle = measure_end("Shift release");
	CHECK(scale_selection_is(f, 0, 2, 1), "Shift toggles only box nodes and preserves selected edges");
	if (read_counts)
		CHECK(toggle.nodes > 0 && toggle.nodes <= 21 && toggle.edges == 0 &&
			toggle.projections > 0 && toggle.projections <= 21 && toggle.additions == 0,
			"Shift budgets: 1..21 node reads/projections, zero edge reads or adds");

	keys[VK_SHIFT] &= 0x7f;
	keys[VK_CONTROL] |= 0x80;
	REQUIRE(SetKeyboardState(keys) && scale_begin(f));
	measure_begin(0);
	REQUIRE(end(f, SCALE_END_X, SCALE_END_Y));
	const operation_counts add = measure_end("Ctrl release");
	CHECK(scale_selection_is(f, 1, 2, 1), "Ctrl adds only box nodes and preserves existing selection");
	if (read_counts)
		CHECK(add.nodes > 0 && add.nodes <= 21 && add.edges == 0 &&
			add.projections > 0 && add.projections <= 21 && add.additions == BOX_NODES,
			"Ctrl budgets: 1..21 node reads/projections, zero edge reads, 17 adds");

	const LPARAM key = 1 | ((LPARAM)MapVirtualKeyW('A', MAPVK_VK_TO_VSC) << 16);
	measure_begin(0);
	SendMessageW(f->host, WM_KEYDOWN, 'A', key);
	SendMessageW(f->host, WM_KEYUP, 'A', key | (LPARAM)0xc0000000u);
	REQUIRE(pump(f));
	(void)measure_end("Ctrl+A");
	CHECK(xuiFlowGraphGetSelectedNodeCount(f->graph) == scale_nodes &&
		xuiFlowGraphGetSelectedEdgeCount(f->graph) == scale_edges, "Ctrl+A selects offscreen nodes and edges too");
	const unsigned before_dense = events.selection;
	measure_begin(0);
	REQUIRE(OK(xuiUpdate(f->context, 0)));
	const operation_counts dense = measure_end("dense update");
	CHECK(events.selection == before_dense + 1, "dense update emits one selection notification");
	if (read_counts)
		CHECK(dense.nodes == 0 && dense.edges == 0 && dense.projections == 0 && dense.selected_ids == 0 && dense.accessible <= 32,
			"selection-only dense update does not enumerate the graph or its selection");
	measure_begin(0);
	REQUIRE(OK(xuiRenderPrepare(f->context)));
	const operation_counts warm_prepare = measure_end("warm prepare");
	if (read_counts)
		CHECK(warm_prepare.nodes <= 48 && warm_prepare.edges == 0 && warm_prepare.projections <= 24 &&
			warm_prepare.accessible == 0 && warm_prepare.selected_ids == 0,
			"dense selection repaints only the warm visible cards");
	keys[VK_CONTROL] &= 0x7f;
	REQUIRE(SetKeyboardState(keys) && OK(xuiFlowGraphClearSelection(f->graph)) &&
		OK(xuiFlowGraphSelectEdge(f->graph, edge_last, 1)) && OK(xuiFlowGraphSelectNode(f->graph, last, 1)) &&
		OK(xuiFlowGraphWidgetSetContextMenu(f->canvas, context_menu, &probe)));
	measure_begin(0);
	REQUIRE(menu_key(f, 0));
	(void)measure_end("Menu tail node");
	CHECK(probe.calls == 1 && probe.hit.iType == XUI_FLOW_HIT_NODE && probe.hit.iNode == scale_nodes - 1 &&
		probe.x == 20 && probe.y == 260, "Menu prefers the tail selected node and uses the clipped canvas anchor");
	REQUIRE(OK(xuiFlowGraphSelectNode(f->graph, last, 0)));
	measure_begin(0);
	REQUIRE(menu_key(f, 1));
	(void)measure_end("Shift+F10 edge");
	CHECK(probe.calls == 2 && probe.hit.iType == XUI_FLOW_HIT_EDGE && probe.hit.iEdge == scale_edges - 1 &&
		probe.x == 20 && probe.y == 260 && xuiFlowGraphGetSelectedEdgeCount(f->graph) == 1,
		"Shift+F10 targets the tail selected edge without changing selection");

	if (read_counts) {
		REQUIRE(OK(xuiFlowGraphSelectEdge(f->graph, "e_00000", 1)) &&
			OK(xuiFlowGraphSelectNode(f->graph, prev, 1)) && OK(xuiFlowGraphSelectNode(f->graph, last, 1)) &&
			OK(xuiFlowGraphSelectNode(f->graph, "n_00000", 1)) && OK(xuiUpdate(f->context, 0)));
		const unsigned before_fail = events.selection;
		const unsigned failure_points[] = {1, 5, BOX_NODES - 1};
		for (size_t i = 0; i < sizeof(failure_points) / sizeof(failure_points[0]); ++i) {
			REQUIRE(scale_begin(f));
			measure_begin(failure_points[i]);
			REQUIRE(end(f, SCALE_END_X, SCALE_END_Y));
			const operation_counts fail = measure_end("failed replace");
			CHECK(fail.additions == failure_points[i] && scale_selection_is(f, 2, 2, 1),
				"selection ID allocation failure rolls back only the completed additions");
			read_counts(NULL, 0);
			REQUIRE(OK(xuiUpdate(f->context, 0)));
			CHECK(events.selection == before_fail, "rolled-back OOM does not emit a selection notification");
		}
	}
	REQUIRE(OK(xuiFlowGraphClearSelection(f->graph)) && scale_begin(f) &&
		OK(xuiFlowGraphSetNodePosition(f->graph, last, 300, 188)) && end(f, SCALE_END_X, SCALE_END_Y));
	CHECK(scale_selection_is(f, 1, 1, 0), "release includes a node moved into the box after capture began");
	CHECK(xuiGetFocusWidget(f->context) == f->canvas && GetFocus() == f->host &&
		!GetCapture() && !xuiGetPointerCapture(f->context) && !xuiFlowGraphCanUndo(f->graph),
		"large interactions preserve focus, release capture and create no undo history");
	REQUIRE(run_scale_selection_events(f, &events, last, prev, edge_last));
	completed = 1;
cleanup:
	if (key_state_saved) SetKeyboardState(saved);
	(void)xuiFlowGraphWidgetSetContextMenu(f->canvas, NULL, NULL);
	(void)xuiSetAccessibilityEventCallback(f->context, NULL, NULL);
	return completed;
}

static void run(void)
{
	fixture f = {.host = xgePlatformNativeHandle()};
	xui_proxy_t proxy = xuiProxyXge();
	const xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_widget root = NULL;
	xui_widget parent;
	BYTE keys[256];
	HWND other = CreateWindowW(L"STATIC", L"FlowGraph capture owner", WS_POPUP, 0, 0, 32, 32,
		NULL, NULL, GetModuleHandleW(NULL), NULL);
	REQUIRE(IsWindow(f.host) && other);
	SetFocus(f.host);
	REQUIRE(GetFocus() == f.host && (scale_nodes ? add_scale_graph(&f) : add_graph(&f)));
	const xui_flow_graph_desc_t canvas_desc = {.iSize = sizeof(canvas_desc), .pGraph = f.graph};
	REQUIRE(OK(xuiCreateEx(&context_desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	parent = root;
	if (context_menu_mode || scale_nodes) {
		REQUIRE(OK(xuiWidgetCreate(f.context, &parent)) && OK(xuiWidgetAddChild(root, parent)) &&
			OK(xuiWidgetSetLayoutType(parent, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetSetOverflow(parent, XUI_OVERFLOW_CLIP)) &&
			OK(xuiWidgetSetRect(parent, scale_nodes ? (xui_rect_t){0, 0, 400, 260} : (xui_rect_t){0, 0, WIDTH, HEIGHT})));
	}
	REQUIRE(OK(xuiFlowGraphWidgetCreate(f.context, &f.canvas, &canvas_desc)) && OK(xuiWidgetAddChild(parent, f.canvas)) &&
		OK(xuiWidgetSetRect(f.canvas, (xui_rect_t){20, 24, 440, 270})) && OK(xuiLayout(f.context)) && pump(&f));
	if (scale_nodes) {
		if (run_scale(&f)) result = failures != 0;
		goto cleanup;
	}
	if (context_menu_mode) {
		if (run_context_menu(&f, parent)) result = failures != 0;
		goto cleanup;
	}
	xui_flow_hit_t hit = {.iSize = sizeof(hit)};
	REQUIRE(OK(xuiFlowGraphWidgetHitTest(f.canvas, START_X, START_Y, &hit)) && hit.iType == XUI_FLOW_HIT_BACKGROUND);

	REQUIRE(select_original(&f) && begin(&f));
	CHECK(selection_is(&f, 1, 0, 1), "background press leaves the selection intact");
	REQUIRE(mouse(&f, WM_MOUSEMOVE, END_X, END_Y));
	CHECK(selection_is(&f, 1, 0, 1), "marquee preview leaves the selection intact");
	UINT scan = MapVirtualKeyW(VK_ESCAPE, MAPVK_VK_TO_VSC);
	REQUIRE(scan != 0);
	const LPARAM key = 1 | ((LPARAM)scan << 16);
	SendMessageW(f.host, WM_KEYDOWN, VK_ESCAPE, key);
	SendMessageW(f.host, WM_KEYUP, VK_ESCAPE, key | (LPARAM)0xc0000000u);
	REQUIRE(pump(&f));
	CHECK(!xuiGetPointerCapture(f.context), "Escape releases the canvas capture");
	CHECK(selection_is(&f, 1, 0, 1), "Escape preserves the previous selection");
	CHECK(end(&f, END_X, END_Y) && selection_is(&f, 1, 0, 1), "release after Escape does not commit");

	REQUIRE(select_original(&f) && begin(&f) && mouse(&f, WM_MOUSEMOVE, END_X, END_Y));
	SetCapture(other); /* Delivers WM_CAPTURECHANGED to the XGE HWND. */
	REQUIRE(GetCapture() == other && pump(&f));
	CHECK(!xuiGetPointerCapture(f.context) && selection_is(&f, 1, 0, 1), "native capture loss cancels the marquee");
	REQUIRE(ReleaseCapture());
	CHECK(end(&f, END_X, END_Y) && selection_is(&f, 1, 0, 1), "release after capture loss does not commit");

	REQUIRE(select_original(&f) && begin(&f));
	CHECK(end(&f, START_X, START_Y) && selection_is(&f, 0, 0, 0), "completed plain background click clears nodes and edges");

	REQUIRE(select_original(&f) && begin(&f));
	CHECK(end(&f, END_X, END_Y) && selection_is(&f, 0, 1, 0), "release without move replaces selection using release coordinates");

	/* On this private window thread, set the modifiers read by the Win32 backend. */
	REQUIRE(GetKeyboardState(keys));
	keys[VK_CONTROL] |= 0x80;
	REQUIRE(SetKeyboardState(keys) && GetKeyState(VK_CONTROL) < 0 && select_original(&f) && begin(&f));
	CHECK(end(&f, START_X, START_Y) && selection_is(&f, 1, 0, 1), "Ctrl background click preserves selection");
	REQUIRE(begin(&f));
	CHECK(end(&f, END_X, END_Y) && selection_is(&f, 1, 1, 1), "Ctrl marquee adds without clearing selected edges");
	keys[VK_CONTROL] &= 0x7f;
	keys[VK_SHIFT] |= 0x80;
	REQUIRE(SetKeyboardState(keys) && GetKeyState(VK_SHIFT) < 0 && begin(&f));
	CHECK(end(&f, END_X, END_Y) && selection_is(&f, 1, 0, 1), "Shift marquee toggles the enclosed node only");
	CHECK(!xuiFlowGraphCanUndo(f.graph), "selection gestures do not create undo entries");
	result = failures != 0;

cleanup:
	if (GetCapture() == f.host || GetCapture() == other) (void)ReleaseCapture();
	if (other) DestroyWindow(other);
	if (f.context) CHECK(OK(xuiDestroyChecked(f.context)), "destroy context");
	if (f.graph) CHECK(OK(xuiFlowGraphDestroyChecked(f.graph)), "destroy graph");
	if (result == 0 && failures) result = 1;
}

static int frame(void* user)
{
	(void)user;
	run();
	xgeQuit();
	return XGE_OK;
}

static DWORD WINAPI desktop_run(void* user)
{
	const xge_desc_t desc = {.sTitle = "FlowGraph Win32 marquee", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	if (!SetThreadDesktop((HDESK)user)) return 2;
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	printf("FlowGraph Win32 %s: %d checks, %d failures; XGE status=%d\n",
		scale_nodes ? "interaction scale" : context_menu_mode ? "context menu" : "marquee", checks, failures, status);
	return status == XGE_OK ? (DWORD)result : 2;
}

int main(int argc, char** argv)
{
	char name[64], dll[MAX_PATH];
	if (argc == 2 && strcmp(argv[1], "--context-menu") == 0) context_menu_mode = 1;
	else if (argc == 2 && (strcmp(argv[1], "--scale") == 0 || strcmp(argv[1], "--scale-counters") == 0 ||
		strcmp(argv[1], "--scale-small-counters") == 0)) {
		count_mode = strcmp(argv[1], "--scale") != 0;
		scale_nodes = strcmp(argv[1], "--scale-small-counters") == 0 ? 256 : 8192;
		scale_edges = scale_nodes / 2;
	}
	else if (argc != 1) return 2;
	setvbuf(stdout, NULL, _IONBF, 0);
	HMODULE module = GetModuleHandleW(L"xge.dll");
	DWORD length = module ? GetModuleFileNameA(module, dll, MAX_PATH) : 0;
	if (!length || length >= MAX_PATH) return 2;
	printf("Loaded DLL: %s\n", dll);
	if (count_mode) {
		read_counts = (void (*)(operation_counts*, unsigned))(void*)GetProcAddress(module, "xgeTestFlowGraphInteractionCounts");
		if (!read_counts) {
			fputs("The counter mode requires a measurement DLL\n", stderr);
			return 2;
		}
	}
	snprintf(name, sizeof(name), "XUI-FlowGraph-Marquee-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop) {
		fprintf(stderr, "Creating private Win32 desktop failed (%lu)\n", GetLastError());
		return 2;
	}
	HANDLE thread = CreateThread(NULL, 0, desktop_run, desktop, 0, NULL);
	DWORD exit_code = 2;
	if (!thread || WaitForSingleObject(thread, 30000u) != WAIT_OBJECT_0 || !GetExitCodeThread(thread, &exit_code)) {
		fprintf(stderr, "Running private Win32 window thread failed (%lu)\n", GetLastError());
		exit_code = 2;
	}
	if (thread) CloseHandle(thread);
	if (!CloseDesktop(desktop) && GetLastError() != ERROR_BUSY) return 2;
	return (int)exit_code;
}
#endif
