#include "xge.h"
#include "xui.h"

typedef struct {
	unsigned node, edge, project, port, port_count, array_add, injected;
} counts;

#ifdef XUI_FLOW_GRAPH_COLD_HIT_COUNTERS
/* Linked only into the instrumented audit DLL, never the release DLL. */
static counts observed;
static unsigned fail_at;

__declspec(dllexport) void flow_test_counts(counts* out, unsigned fail)
{
	if (out) *out = observed;
	else {
		observed = (counts){0};
		fail_at = fail;
	}
}

#define WRAP(counter, name, parameters, args) \
	int __real_##name parameters; \
	int __wrap_##name parameters { ++observed.counter; return __real_##name args; }
WRAP(node, xuiFlowGraphGetNode, (xui_flow_graph g, int i, xui_flow_node_info_t* p), (g, i, p))
WRAP(edge, xuiFlowGraphGetEdge, (xui_flow_graph g, int i, xui_flow_edge_info_t* p), (g, i, p))
WRAP(project, xuiFlowGraphWorldToScreen, (xui_flow_graph g, float x, float y, float* sx, float* sy), (g, x, y, sx, sy))
WRAP(port, xuiFlowGraphGetPort, (xui_flow_graph g, int i, int j, xui_flow_port_info_t* p), (g, i, j, p))
WRAP(port_count, xuiFlowGraphGetNodePortCount, (xui_flow_graph g, int i), (g, i))

ptr __real_xrtArrayAdd(xarray*, size_t);
ptr __wrap_xrtArrayAdd(xarray* a, size_t n)
{
	if (++observed.array_add == fail_at) {
		++observed.injected;
		return NULL;
	}
	return __real_xrtArrayAdd(a, n);
}
#else
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { W = 480, H = 320, N = 8192, E = N / 2 };
static int checks, failures, result = 2;
static HWND hwnd;
static xui_context ctx;
static xui_widget canvas;
static xui_flow_graph graph;
static void (*counter)(counts*, unsigned);
static LARGE_INTEGER frequency, start;

#define OK(call) ((call) == XUI_OK)
#define CHECK(cond, label) do { ++checks; if (cond) printf("PASS: %s\n", label); \
	else { ++failures; fprintf(stderr, "FAIL: %s\n", label); } } while (0)
#define REQUIRE(cond) do { if (!(cond)) { fprintf(stderr, "Setup:%d: %s\n", __LINE__, #cond); goto cleanup; } } while (0)

static int pump(void)
{
	return OK(xuiProxyXgePumpInputRect(ctx, (xui_rect_t){0, 0, W, H})) && OK(xuiDispatchPendingEvents(ctx));
}

static int mouse(UINT message, int x, int y)
{
	SendMessageW(hwnd, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
	return pump();
}

static int captures(void)
{
	return GetCapture() == hwnd && xuiGetPointerCapture(ctx) == canvas;
}

static int released(void)
{
	return !GetCapture() && !xuiGetPointerCapture(ctx);
}

static int hit(int x, int y, int type, int item, int port)
{
	xui_flow_hit_t h;
	return OK(xuiFlowGraphWidgetHitTest(canvas, x, y, &h)) && h.iType == type &&
		(type == XUI_FLOW_HIT_EDGE ? h.iEdge : h.iNode) == item && h.iPort == port;
}

static int view(float pan, float zoom)
{
	const xui_flow_viewport_t v = {.iSize = sizeof(v), .fPanX = pan, .fZoom = zoom, .fWidth = W, .fHeight = H};
	return OK(xuiFlowGraphSetViewport(graph, &v));
}

static int node(xui_flow_graph g, const char* id, float x, float y, float h)
{
	const xui_flow_node_desc_t d = {.iSize = sizeof(d), .sId = id, .sType = "task", .sTitle = id,
		.fX = x, .fY = y, .fW = 80, .fH = h};
	return OK(xuiFlowGraphAddNode(g, &d, NULL));
}

static int port(int i, const char* id, int direction)
{
	const xui_flow_port_desc_t p = {.iSize = sizeof(p), .sId = id, .iDirection = direction,
		.iKind = XUI_FLOW_PORT_CONTROL, .bMulti = 1};
	return OK(xuiFlowGraphAddPort(graph, i, &p, NULL));
}

static int edge(const char* id, const char* from, const char* to)
{
	const xui_flow_edge_desc_t d = {.iSize = sizeof(d), .sId = id, .iKind = XUI_FLOW_PORT_CONTROL,
		.sFromNode = from, .sFromPort = "out", .sToNode = to, .sToPort = "in", .iRouteStyle = XUI_FLOW_ROUTE_STRAIGHT};
	return OK(xuiFlowGraphAddEdge(graph, &d, NULL));
}

static int fill(void)
{
	char id[24];
	if (!OK(xuiFlowGraphCreate(&graph)) || !view(0, 1)) return 0;
	for (int i = 0; i < N; ++i) {
		const float x[] = {40, 260, -240, 600};
		snprintf(id, sizeof(id), "n%d", i);
		if (!node(graph, id, i < 4 ? x[i] : 2000 + i * 90.0f, i < 2 ? 40 : i < 4 ? 150 : 600, 72)) return 0;
	}
	if (!port(0, "out", XUI_FLOW_PORT_OUTPUT) || !port(1, "in", XUI_FLOW_PORT_INPUT) ||
		!port(2, "out", XUI_FLOW_PORT_OUTPUT) || !port(3, "in", XUI_FLOW_PORT_INPUT) ||
		!port(N - 2, "out", XUI_FLOW_PORT_OUTPUT) || !port(N - 1, "in", XUI_FLOW_PORT_INPUT)) return 0;
	char from[24], to[24];
	snprintf(from, sizeof(from), "n%d", N - 2);
	snprintf(to, sizeof(to), "n%d", N - 1);
	for (int i = 0; i < E; ++i) {
		snprintf(id, sizeof(id), "e%d", i);
		if (!edge(id, i == 0 ? "n0" : i == 1 ? "n2" : from, i == 0 ? "n1" : i == 1 ? "n3" : to)) return 0;
	}
	return 1;
}

static void begin(unsigned fail)
{
	if (counter) counter(NULL, fail);
	QueryPerformanceCounter(&start);
}

static counts finish(const char* name)
{
	LARGE_INTEGER now;
	counts c = {0};
	QueryPerformanceCounter(&now);
	if (counter) counter(&c, 0);
	printf("%-20s %.3f ms; node=%u edge=%u project=%u port=%u port_count=%u arrays=%u injected=%u\n",
		name, 1000.0 * (now.QuadPart - start.QuadPart) / frequency.QuadPart,
		c.node, c.edge, c.project, c.port, c.port_count, c.array_add, c.injected);
	return c;
}

static int budget(counts c, unsigned nodes, unsigned edges, unsigned projects)
{
	return c.node == nodes && c.edge == edges && c.project == projects;
}

static int allocation_failure(unsigned attempt, int x, int y)
{
	xui_flow_hit_t h;
	begin(attempt);
	int status = xuiFlowGraphWidgetHitTest(canvas, x, y, &h);
	const counts c = finish("allocation failure");
	counter(NULL, 0);
	return status == XUI_ERROR_OUT_OF_MEMORY && h.iType == XUI_FLOW_HIT_NONE && c.injected == 1;
}

enum { FOCUS_HIDE, FOCUS_REFOCUS, FOCUS_REBIND, FOCUS_MOVE, FOCUS_MOVE_AWAY, FOCUS_CLIP, FOCUS_DESTROY };

typedef struct {
	int action, armed, calls, status;
	xui_widget clip;
} focus_probe;

static xui_rect_t on_focus_ime(xui_widget widget, void* user)
{
	focus_probe* probe = user;
	const xui_rect_t rect = {0, 0, 1, 1};
	if (!probe->armed) return rect;
	probe->armed = 0;
	++probe->calls;
	switch (probe->action) {
	case FOCUS_HIDE: probe->status = xuiWidgetSetVisible(widget, 0); break;
	case FOCUS_REFOCUS: probe->status = xuiSetFocusWidget(ctx, NULL); break;
	case FOCUS_REBIND: probe->status = xuiFlowGraphWidgetSetGraph(widget, graph, 0); break;
	case FOCUS_MOVE:
	case FOCUS_MOVE_AWAY:
		probe->status = xuiWidgetSetRect(widget, (xui_rect_t){probe->action == FOCUS_MOVE ? -80 : 200, 0, W, H});
		if (OK(probe->status)) probe->status = xuiLayout(ctx);
		break;
	case FOCUS_CLIP:
		probe->status = xuiWidgetSetRect(probe->clip, (xui_rect_t){0, 0, W, 50});
		if (OK(probe->status)) probe->status = xuiLayout(ctx);
		break;
	case FOCUS_DESTROY: probe->status = xuiWidgetDestroyChecked(widget); break;
	}
	return rect;
}

/* Targeted dispatch enters the widget's own focus handoff. HWND input usually
 * focuses during input routing, before the widget's down handler runs. */
static int focus_dispatch(int type)
{
	const xui_event_t e = {.iSize = sizeof(e), .iType = type, .pTarget = canvas,
		.fX = 90, .fY = 66, .iButton = XUI_POINTER_BUTTON_LEFT,
		.iButtons = type == XUI_EVENT_POINTER_DOWN ? XUI_POINTER_BUTTON_LEFT : 0,
		.iPointerType = XUI_POINTER_TYPE_MOUSE};
	return OK(xuiDispatchEvent(ctx, &e));
}

static int focus_press(focus_probe* probe, int action)
{
	if (!OK(xuiSetFocusWidget(ctx, NULL)) || !OK(xuiDispatchPendingEvents(ctx))) return 0;
	probe->action = action;
	probe->armed = 1;
	probe->calls = 0;
	return focus_dispatch(XUI_EVENT_POINTER_DOWN) && probe->calls == 1 && OK(probe->status);
}

static int focus_cases(xui_flow_graph current, xui_widget clip)
{
	static focus_probe probe;
	probe = (focus_probe){.clip = clip};
	REQUIRE(node(current, "moved-target", 145, 51, 60) && node(graph, "focus-alternate", 65, 51, 60));
	REQUIRE(OK(xuiFlowGraphClearSelection(graph)) && OK(xuiSetFocusWidget(ctx, NULL)) &&
		OK(xuiWidgetSetImeMode(canvas, XUI_IME_ENABLED)) && OK(xuiWidgetSetImeCandidateRect(canvas, on_focus_ime, &probe)));
	REQUIRE(focus_press(&probe, FOCUS_HIDE));
	CHECK(!xuiWidgetGetEffectiveVisible(canvas) && !xuiGetPointerCapture(ctx) &&
		xuiFlowGraphGetSelectedNodeCount(current) == 0, "focus callback can hide canvas without stale selection or capture");
	REQUIRE(OK(xuiWidgetSetVisible(canvas, 1)) && OK(xuiFlowGraphClearSelection(current)));
	REQUIRE(focus_press(&probe, FOCUS_REFOCUS));
	CHECK(!xuiGetFocusWidget(ctx) && !xuiGetPointerCapture(ctx) &&
		xuiFlowGraphGetSelectedNodeCount(current) == 0, "focus callback can divert focus without routing the old press");
	REQUIRE(OK(xuiFlowGraphClearSelection(current)) && focus_press(&probe, FOCUS_REBIND));
	CHECK(xuiFlowGraphWidgetGetGraph(canvas) == graph && !xuiGetPointerCapture(ctx) &&
		xuiFlowGraphGetSelectedNodeCount(current) == 0 && xuiFlowGraphGetSelectedNodeCount(graph) == 0,
		"focus callback can rebind without routing the press to either graph");
	REQUIRE(OK(xuiFlowGraphWidgetSetGraph(canvas, current, 0)) && focus_dispatch(XUI_EVENT_POINTER_UP));
	REQUIRE(focus_press(&probe, FOCUS_MOVE));
	CHECK(xuiGetPointerCapture(ctx) == canvas && xuiFlowGraphIsNodeSelected(current, "moved-target") &&
		!xuiFlowGraphIsNodeSelected(current, "replacement"), "focus relayout uses the new local coordinates");
	REQUIRE(focus_dispatch(XUI_EVENT_POINTER_UP) && released() &&
		OK(xuiWidgetSetRect(canvas, (xui_rect_t){0, 0, W, H})) && OK(xuiLayout(ctx)));
	REQUIRE(focus_press(&probe, FOCUS_MOVE_AWAY));
	CHECK(!xuiGetPointerCapture(ctx) && xuiFlowGraphIsNodeSelected(current, "moved-target"),
		"focus relayout that moves the canvas away does not clear selection or capture");
	REQUIRE(OK(xuiWidgetSetRect(canvas, (xui_rect_t){0, 0, W, H})) && OK(xuiLayout(ctx)));
	REQUIRE(focus_press(&probe, FOCUS_CLIP));
	CHECK(!xuiGetPointerCapture(ctx) && xuiFlowGraphIsNodeSelected(current, "moved-target"),
		"focus relayout that clips the pointer does not clear selection or capture");
	REQUIRE(OK(xuiWidgetSetRect(clip, (xui_rect_t){0, 0, W, H})) && OK(xuiLayout(ctx)));
	REQUIRE(focus_dispatch(XUI_EVENT_POINTER_UP) && OK(xuiFlowGraphClearSelection(current)));
	REQUIRE(focus_press(&probe, FOCUS_DESTROY));
	canvas = NULL;
	CHECK(!xuiGetFocusWidget(ctx) && !xuiGetPointerCapture(ctx) &&
		xuiFlowGraphGetSelectedNodeCount(current) == 0, "focus callback can destroy canvas without stale selection or capture");
	return 1;
cleanup:
	if (probe.action != FOCUS_DESTROY && canvas) (void)xuiWidgetSetImeCandidateRect(canvas, NULL, NULL);
	return 0;
}

static void run(void)
{
	xui_widget root = NULL, clip = NULL;
	xui_flow_graph replacement = NULL;
	const xui_context_desc_t cd = {.iSize = sizeof(cd), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_proxy_t proxy = xuiProxyXge();
	hwnd = xgePlatformNativeHandle();
	REQUIRE(IsWindow(hwnd) && QueryPerformanceFrequency(&frequency) && fill());
	SetFocus(hwnd);
	const xui_flow_graph_desc_t gd = {.iSize = sizeof(gd), .pGraph = graph};
	REQUIRE(OK(xuiCreateEx(&cd, &ctx)) && OK(xuiSetProxy(ctx, &proxy)) && OK(xuiSetViewportSize(ctx, W, H)) &&
		OK(xuiWidgetCreate(ctx, &root)) && OK(xuiSetRootWidget(ctx, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiWidgetCreate(ctx, &clip)) && OK(xuiWidgetAddChild(root, clip)) &&
		OK(xuiWidgetSetLayoutType(clip, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetSetOverflow(clip, XUI_OVERFLOW_CLIP)) &&
		OK(xuiWidgetSetRect(clip, (xui_rect_t){0, 0, W, H})) &&
		OK(xuiFlowGraphWidgetCreate(ctx, &canvas, &gd)) && OK(xuiWidgetAddChild(clip, canvas)) &&
		OK(xuiWidgetSetRect(canvas, (xui_rect_t){0, 0, W, H})) && OK(xuiLayout(ctx)) && pump());
	REQUIRE(OK(xuiFlowGraphSelectEdge(graph, "e0", 1)));
	begin(0);
	const int pressed = mouse(WM_LBUTTONDOWN, 220, 225);
	const counts cold_background = finish("cold background");
	CHECK(pressed && captures() && xuiFlowGraphIsEdgeSelected(graph, "e0"), "cold background starts marquee without selection change");
	if (counter) CHECK(budget(cold_background, N, E, N), "cold background: one node and edge pass");
	CHECK(mouse(WM_LBUTTONUP, 342, 242) && released() && xuiFlowGraphGetSelectedEdgeCount(graph) == 0,
		"releasing marquee clears old edge selection and capture");

	REQUIRE(view(1, 1));
	begin(0);
	const int node_down = mouse(WM_LBUTTONDOWN, 65, 56);
	const counts cold_node = finish("cold node");
	CHECK(node_down && captures() && xuiFlowGraphIsNodeSelected(graph, "n0"), "cold node selects and captures");
	if (counter) CHECK(budget(cold_node, N + 2, 0, N), "cold node: one node pass and no edge scan");
	REQUIRE(mouse(WM_MOUSEMOVE, 78, 58) && mouse(WM_LBUTTONUP, 78, 58));
	CHECK(released() && hit(140, 90, XUI_FLOW_HIT_PORT, 0, 0) &&
		OK(xuiFlowGraphUndo(graph)) && hit(121, 86, XUI_FLOW_HIT_PORT, 0, 0) &&
		OK(xuiFlowGraphRedo(graph)) && hit(134, 88, XUI_FLOW_HIT_PORT, 0, 0),
		"node drag, undo and redo invalidate cold port geometry");
	REQUIRE(OK(xuiFlowGraphUndo(graph)) && view(2, 1));

	begin(0);
	const int edge_down = mouse(WM_LBUTTONDOWN, 180, 86);
	const counts cold_edge = finish("cold edge");
	CHECK(edge_down && !xuiGetPointerCapture(ctx) && xuiFlowGraphIsEdgeSelected(graph, "e0"), "cold edge selects without graph capture");
	if (counter) CHECK(budget(cold_edge, N, E + 1, N), "cold edge: one graph pass and one selection read");
	REQUIRE(mouse(WM_LBUTTONUP, 180, 86) && released());
	begin(0);
	const int edge_hits = hit(180, 86, XUI_FLOW_HIT_EDGE, 0, -1) && hit(230, 196, XUI_FLOW_HIT_EDGE, 1, -1) &&
		hit(230, 203, XUI_FLOW_HIT_BACKGROUND, -1, -1);
	const counts warm = finish("warm edges");
	CHECK(edge_hits, "edge crossing from two offscreen endpoints and six-pixel tolerance");
	if (counter) CHECK(budget(warm, 0, 0, 0) && warm.port == 0 && warm.port_count == 0,
		"warm edge hits reuse routes without rereading their models");
	if (counter) {
		xui_flow_hit_t attempted;
		begin(1);
		const int status = xuiFlowGraphWidgetSelectAt(canvas, 65, 56, &attempted);
		const counts fail = finish("selection OOM");
		counter(NULL, 0);
		CHECK(status == XUI_ERROR_OUT_OF_MEMORY && fail.injected == 1 &&
			attempted.iType == XUI_FLOW_HIT_NODE && xuiFlowGraphIsEdgeSelected(graph, "e0") &&
			xuiFlowGraphGetSelectedNodeCount(graph) == 0, "failed single-item selection leaves old membership intact");
		CHECK(OK(xuiFlowGraphWidgetSelectAt(canvas, 65, 56, &attempted)) &&
			xuiFlowGraphIsNodeSelected(graph, "n0") && xuiFlowGraphGetSelectedEdgeCount(graph) == 0,
			"single-item selection retry removes only old membership");
	}

	REQUIRE(edge("top-edge", "n0", "n1"));
	CHECK(hit(180, 86, XUI_FLOW_HIT_EDGE, E, -1) && OK(xuiFlowGraphRemoveEdge(graph, "e0")) &&
		hit(180, 86, XUI_FLOW_HIT_EDGE, E - 1, -1) && OK(xuiFlowGraphRemoveEdge(graph, "top-edge")) &&
		hit(180, 86, XUI_FLOW_HIT_BACKGROUND, -1, -1), "latest overlapping edge wins and deletion shifts cached indices");
	REQUIRE(OK(xuiFlowGraphSetEdgeRoute(graph, "e1", XUI_FLOW_ROUTE_ORTHOGONAL, 0.5f, 210, 16)) &&
		OK(xuiFlowGraphSetNodePosition(graph, "n3", 600, 210)));
	CHECK(hit(222, 225, XUI_FLOW_HIT_EDGE, 0, -1) && hit(345, 225, XUI_FLOW_HIT_BACKGROUND, -1, -1),
		"cold orthogonal hit follows changed route and offscreen endpoint");
	REQUIRE(OK(xuiFlowGraphRebuildNodeDynamicPorts(graph, "n1", NULL, 0)) && port(1, "new", XUI_FLOW_PORT_OUTPUT));
	CHECK(hit(342, 92, XUI_FLOW_HIT_PORT, 1, 1), "dynamic port mutation changes port layout");
	REQUIRE(view(12, 2));
	CHECK(hit(110, 95, XUI_FLOW_HIT_NODE, 0, -1) && hit(70, 55, XUI_FLOW_HIT_BACKGROUND, -1, -1),
		"pan and zoom invalidate hit geometry without render");
	REQUIRE(view(0, 1) && node(graph, "top-node", 40, 40, 72));
	CHECK(hit(65, 56, XUI_FLOW_HIT_NODE, N, -1) && OK(xuiFlowGraphRemoveNode(graph, "n0")) &&
		hit(65, 56, XUI_FLOW_HIT_NODE, N - 1, -1) && OK(xuiFlowGraphRemoveNode(graph, "top-node")) &&
		hit(65, 56, XUI_FLOW_HIT_BACKGROUND, -1, -1), "latest overlapping node wins and deletion shifts cached indices");

	REQUIRE(view(2, 1) && OK(xuiWidgetSetRect(clip, (xui_rect_t){0, 0, W, 170})) && OK(xuiLayout(ctx)));
	CHECK(mouse(WM_LBUTTONDOWN, 222, 225) && !xuiGetPointerCapture(ctx) &&
		mouse(WM_LBUTTONUP, 222, 225) && released() && xuiFlowGraphGetSelectedEdgeCount(graph) == 0,
		"cold route below an ancestor clip cannot receive a native press");
	REQUIRE(OK(xuiWidgetSetRect(clip, (xui_rect_t){0, 0, W, H})) && OK(xuiLayout(ctx)));
	CHECK(mouse(WM_LBUTTONDOWN, 222, 225) && mouse(WM_LBUTTONUP, 222, 225) &&
		released() && xuiFlowGraphIsEdgeSelected(graph, "e1"), "edge receives native press after ancestor clip opens");

	if (counter) {
		REQUIRE(view(1, 1));
		CHECK(allocation_failure(1, 270, 53), "node bucket allocation failure is reported");
		CHECK(allocation_failure(2, 270, 53), "second allocation failure leaves no partial node index");
		CHECK(hit(270, 53, XUI_FLOW_HIT_NODE, 0, -1), "node hit retries after OOM");
		CHECK(allocation_failure(1, 222, 225), "edge bucket allocation failure is reported");
		CHECK(allocation_failure(3, 222, 225), "partial edge index allocation failure is reported");
		CHECK(hit(222, 225, XUI_FLOW_HIT_EDGE, 0, -1), "edge hit retries after OOM");
		REQUIRE(view(2, 1));
		begin(1);
		const int oom_pressed = mouse(WM_LBUTTONDOWN, 275, 54);
		const counts fail = finish("native press OOM");
		counter(NULL, 0);
		CHECK(oom_pressed && fail.injected == 1 && !xuiGetPointerCapture(ctx) &&
			mouse(WM_LBUTTONUP, 275, 54) && released() && xuiFlowGraphIsEdgeSelected(graph, "e1"),
			"failed cold press neither captures nor changes selection");
		CHECK(mouse(WM_LBUTTONDOWN, 275, 54) && captures() && xuiFlowGraphIsNodeSelected(graph, "n1") &&
			mouse(WM_LBUTTONUP, 275, 54) && released(), "next cold native press succeeds after failure");
	}
	REQUIRE(node(graph, "short", 60, 245, 1) &&
		port(xuiFlowGraphFindNode(graph, "short"), "in", XUI_FLOW_PORT_INPUT) &&
		xuiFlowGraphFindNode(graph, "short") == N - 1);
	CHECK(hit(61, 260, XUI_FLOW_HIT_PORT, N - 1, 0), "short node port extends into neighboring bucket");
	REQUIRE(node(graph, "above", 60, -25, 1));
	for (int i = 0; i < 4; ++i) {
		const char* ids[] = {"a", "b", "c", "d"};
		REQUIRE(port(N, ids[i], XUI_FLOW_PORT_INPUT));
	}
	CHECK(hit(61, 2, XUI_FLOW_HIT_BACKGROUND, -1, -1), "fully off-canvas short card does not expose an undrawn port");
	REQUIRE(OK(xuiFlowGraphCreate(&replacement)) && node(replacement, "replacement", 65, 51, 60) &&
		OK(xuiFlowGraphWidgetSetGraph(canvas, replacement, 0)));
	CHECK(hit(90, 66, XUI_FLOW_HIT_NODE, 0, -1) && hit(273, 55, XUI_FLOW_HIT_BACKGROUND, -1, -1),
		"binding a different graph clears node and edge geometry");
	REQUIRE(focus_cases(replacement, clip));
	result = failures != 0;
cleanup:
	if (ctx && !OK(xuiDestroyChecked(ctx))) result = 2;
	if (replacement && !OK(xuiFlowGraphDestroyChecked(replacement))) result = 2;
	if (graph && !OK(xuiFlowGraphDestroyChecked(graph))) result = 2;
}

static int frame(void* user)
{
	(void)user;
	run();
	xgeQuit();
	return XGE_OK;
}

static DWORD WINAPI desktop_thread(void* desktop)
{
	const xge_desc_t d = {.sTitle = "FlowGraph cold hit", .iWidth = W, .iHeight = H,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	if (!SetThreadDesktop((HDESK)desktop)) return 2;
	int status = xgeInit(&d);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	printf("FlowGraph cold hit: %d checks, %d failures; XGE status=%d\n", checks, failures, status);
	return status == XGE_OK ? (DWORD)result : 2;
}

int main(int argc, char** argv)
{
	char name[64], path[MAX_PATH];
	setvbuf(stdout, NULL, _IONBF, 0);
	HMODULE dll = GetModuleHandleW(L"xge.dll");
	if (!dll || !GetModuleFileNameA(dll, path, sizeof(path))) return 2;
	printf("Loaded DLL: %s\n", path);
	if (argc == 2 && !strcmp(argv[1], "--counters")) {
		counter = (void (*)(counts*, unsigned))(void*)GetProcAddress(dll, "flow_test_counts");
		if (!counter) return 2;
	} else if (argc != 1) return 2;
	snprintf(name, sizeof(name), "XUI-R108-FlowGraph-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop) return 2;
	HANDLE thread = CreateThread(NULL, 0, desktop_thread, desktop, 0, NULL);
	DWORD code = 2;
	if (thread) {
		if (WaitForSingleObject(thread, 30000) == WAIT_OBJECT_0) GetExitCodeThread(thread, &code);
		CloseHandle(thread);
	}
	CloseDesktop(desktop);
	return (int)code;
}
#endif
