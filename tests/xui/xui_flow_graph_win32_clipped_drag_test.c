#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

enum {
	WIDTH = 480, HEIGHT = 340, CLIP_HEIGHT = 152, OPEN_HEIGHT = 326,
	START_X = 50, START_Y = 55, END_X = 395, END_Y = 327,
	SOURCE_X = 168, SOURCE_Y = 113, TARGET_X = 270, TARGET_Y = 183
};

typedef struct {
	HWND host;
	xui_context context;
	xui_widget clip;
	xui_widget canvas;
	xui_flow_graph graph;
} fixture;

static int checks, failures, result = 2;

#define OK(call) ((call) == XUI_OK)
#define CHECK(expr, label) do { ++checks; if (expr) printf("PASS: %s\n", label); \
	else { ++failures; fprintf(stderr, "FAIL: %s\n", label); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { \
	fprintf(stderr, "FlowGraph HWND setup:%d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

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

static int key(const fixture* f, UINT vk)
{
	UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
	if (vk == VK_DELETE) scan |= 0x100u;
	const LPARAM code = 1 | ((LPARAM)scan << 16);
	SendMessageW(f->host, WM_KEYDOWN, vk, code);
	SendMessageW(f->host, WM_KEYUP, vk, code | (LPARAM)0xc0000000u);
	return pump(f);
}

static int begin(const fixture* f, int x, int y)
{
	return mouse(f, WM_LBUTTONDOWN, x, y) && GetCapture() == f->host &&
		xuiGetPointerCapture(f->context) == f->canvas && xuiGetFocusWidget(f->context) == f->canvas;
}

static int released(const fixture* f)
{
	return !GetCapture() && !xuiGetPointerCapture(f->context);
}

static int set_clip(const fixture* f, int height)
{
	return OK(xuiWidgetSetRect(f->clip, (xui_rect_t){10, 12, 450, height})) && OK(xuiLayout(f->context));
}

static int add_graph(fixture* f)
{
	const xui_flow_viewport_t view = {.iSize = sizeof(view), .fZoom = 2, .fPanX = 5, .fPanY = -3,
		.fWidth = WIDTH, .fHeight = HEIGHT};
	const xui_flow_port_desc_t out = {.iSize = sizeof(out), .sId = "out",
		.iDirection = XUI_FLOW_PORT_OUTPUT, .iKind = XUI_FLOW_PORT_CONTROL};
	const xui_flow_port_desc_t in = {.iSize = sizeof(in), .sId = "in",
		.iDirection = XUI_FLOW_PORT_INPUT, .iKind = XUI_FLOW_PORT_CONTROL};
	xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = "visible", .sType = "task", .sTitle = "Node",
		.fX = 24, .fY = 23, .fW = 80, .fH = 54};
	int source, target;
	if (!OK(xuiFlowGraphCreate(&f->graph)) || !OK(xuiFlowGraphSetViewport(f->graph, &view)) ||
		!OK(xuiFlowGraphAddNode(f->graph, &node, &source))) return 0;
	node.sId = "partial";
	node.fX = 115;
	node.fY = 58;
	if (!OK(xuiFlowGraphAddNode(f->graph, &node, &target)) ||
		!OK(xuiFlowGraphAddPort(f->graph, source, &out, NULL)) ||
		!OK(xuiFlowGraphAddPort(f->graph, target, &in, NULL))) return 0;
	node.sId = "ancestor-clipped";
	node.fX = 44;
	node.fY = 67; /* Its top touches the clip boundary, but none of the node is visible. */
	if (!OK(xuiFlowGraphAddNode(f->graph, &node, NULL))) return 0;
	node.sId = "canvas-clipped";
	node.fY = 135;
	return OK(xuiFlowGraphAddNode(f->graph, &node, NULL));
}

static int selected(const fixture* f, int visible, int partial, int ancestor, int canvas)
{
	return xuiFlowGraphGetSelectedNodeCount(f->graph) == visible + partial + ancestor + canvas &&
		!!xuiFlowGraphIsNodeSelected(f->graph, "visible") == visible &&
		!!xuiFlowGraphIsNodeSelected(f->graph, "partial") == partial &&
		!!xuiFlowGraphIsNodeSelected(f->graph, "ancestor-clipped") == ancestor &&
		!!xuiFlowGraphIsNodeSelected(f->graph, "canvas-clipped") == canvas;
}

static void run(void)
{
	fixture f = {.host = xgePlatformNativeHandle()};
	xui_proxy_t proxy = xuiProxyXge();
	const xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_widget root = NULL;
	xui_flow_hit_t hit = {.iSize = sizeof(hit)};

	REQUIRE(IsWindow(f.host));
	SetFocus(f.host);
	REQUIRE(GetFocus() == f.host && add_graph(&f));
	const xui_flow_graph_desc_t graph_desc = {.iSize = sizeof(graph_desc), .pGraph = f.graph};
	REQUIRE(OK(xuiCreateEx(&context_desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiWidgetCreate(f.context, &f.clip)) && OK(xuiWidgetAddChild(root, f.clip)) &&
		OK(xuiWidgetSetLayoutType(f.clip, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetSetOverflow(f.clip, XUI_OVERFLOW_CLIP)) &&
		OK(xuiFlowGraphWidgetCreate(f.context, &f.canvas, &graph_desc)) && OK(xuiWidgetAddChild(f.clip, f.canvas)) &&
		OK(xuiWidgetSetRect(f.canvas, (xui_rect_t){20, 24, 420, 255})) && set_clip(&f, OPEN_HEIGHT) && pump(&f));
	REQUIRE(OK(xuiFlowGraphWidgetHitTest(f.canvas, SOURCE_X, SOURCE_Y, &hit)) &&
		hit.iType == XUI_FLOW_HIT_PORT && hit.iNode == 0 &&
		OK(xuiFlowGraphWidgetHitTest(f.canvas, TARGET_X, TARGET_Y, &hit)) &&
		hit.iType == XUI_FLOW_HIT_PORT && hit.iNode == 1);

	/* Make the preview valid, then clip the target before the captured release. */
	REQUIRE(begin(&f, SOURCE_X, SOURCE_Y) && mouse(&f, WM_MOUSEMOVE, TARGET_X, TARGET_Y) &&
		set_clip(&f, CLIP_HEIGHT) && mouse(&f, WM_LBUTTONUP, TARGET_X, TARGET_Y));
	CHECK(xuiFlowGraphGetEdgeCount(f.graph) == 0 && !xuiFlowGraphCanUndo(f.graph),
		"release cannot connect to a newly clipped port or add history");
	CHECK(released(&f), "clipped drop releases capture");
	if (xuiFlowGraphCanUndo(f.graph)) REQUIRE(OK(xuiFlowGraphUndo(f.graph)));

	REQUIRE(set_clip(&f, OPEN_HEIGHT) && begin(&f, SOURCE_X, SOURCE_Y) &&
		mouse(&f, WM_LBUTTONUP, TARGET_X, TARGET_Y));
	xui_flow_edge_info_t edge;
	CHECK(xuiFlowGraphGetEdgeCount(f.graph) == 1 && OK(xuiFlowGraphGetEdge(f.graph, 0, &edge)) &&
		edge.iFromNode == 0 && edge.iToNode == 1 && released(&f),
		"visible port still accepts release without a move");
	REQUIRE(OK(xuiFlowGraphUndo(f.graph)) && OK(xuiFlowGraphClearSelection(f.graph)));
	CHECK(xuiFlowGraphGetEdgeCount(f.graph) == 0, "visible connection remains undoable");

	REQUIRE(begin(&f, START_X, START_Y) && mouse(&f, WM_LBUTTONUP, END_X, END_Y));
	CHECK(released(&f) && selected(&f, 1, 1, 1, 0),
		"marquee reaching beyond the widget ignores nodes outside the canvas");

	REQUIRE(set_clip(&f, CLIP_HEIGHT) && OK(xuiFlowGraphClearSelection(f.graph)) &&
		OK(xuiFlowGraphSelectNode(f.graph, "partial", 1)) && begin(&f, START_X, START_Y) &&
		mouse(&f, WM_MOUSEMOVE, END_X, END_Y) && key(&f, VK_ESCAPE) &&
		mouse(&f, WM_LBUTTONUP, END_X, END_Y));
	CHECK(released(&f) && selected(&f, 0, 1, 0, 0) && !xuiFlowGraphCanUndo(f.graph),
		"Escape and stale release preserve the original selection and history");

	REQUIRE(begin(&f, START_X, START_Y) && mouse(&f, WM_LBUTTONUP, END_X, END_Y));
	CHECK(released(&f) && selected(&f, 1, 1, 0, 0),
		"marquee includes partially visible nodes but not nodes hidden by an ancestor");
	REQUIRE(key(&f, VK_DELETE));
	CHECK(xuiFlowGraphGetNodeCount(f.graph) == 2 &&
		xuiFlowGraphFindNode(f.graph, "ancestor-clipped") >= 0 && xuiFlowGraphFindNode(f.graph, "canvas-clipped") >= 0,
		"Delete after marquee leaves invisible nodes intact");
	CHECK(OK(xuiFlowGraphUndo(f.graph)) && xuiFlowGraphGetNodeCount(f.graph) == 4,
		"Delete is undone in one operation");
	result = failures != 0;

cleanup:
	if (GetCapture() == f.host) (void)ReleaseCapture();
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
	const xge_desc_t desc = {.sTitle = "FlowGraph Win32 clipped drag", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	if (!SetThreadDesktop((HDESK)user)) return 2;
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	printf("FlowGraph Win32 clipped drag: %d checks, %d failures; XGE status=%d\n", checks, failures, status);
	return status == XGE_OK ? (DWORD)result : 2;
}

int main(void)
{
	char name[64], dll[MAX_PATH];
	setvbuf(stdout, NULL, _IONBF, 0);
	HMODULE module = GetModuleHandleW(L"xge.dll");
	DWORD length = module ? GetModuleFileNameA(module, dll, MAX_PATH) : 0;
	if (!length || length >= MAX_PATH) return 2;
	printf("Loaded DLL: %s\n", dll);
	snprintf(name, sizeof(name), "XUI-FlowGraph-ClippedDrag-%lu", GetCurrentProcessId());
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
