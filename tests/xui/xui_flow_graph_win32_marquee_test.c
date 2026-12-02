#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 480, HEIGHT = 320, START_X = 220, START_Y = 126, END_X = 360, END_Y = 225 };

typedef struct {
	HWND host;
	xui_context context;
	xui_widget canvas;
	xui_flow_graph graph;
} fixture;

static int checks, failures, result = 2;
static int context_menu_mode;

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
	REQUIRE(GetFocus() == f.host && add_graph(&f));
	const xui_flow_graph_desc_t canvas_desc = {.iSize = sizeof(canvas_desc), .pGraph = f.graph};
	REQUIRE(OK(xuiCreateEx(&context_desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	parent = root;
	if (context_menu_mode) {
		REQUIRE(OK(xuiWidgetCreate(f.context, &parent)) && OK(xuiWidgetAddChild(root, parent)) &&
			OK(xuiWidgetSetLayoutType(parent, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetSetOverflow(parent, XUI_OVERFLOW_CLIP)) &&
			OK(xuiWidgetSetRect(parent, (xui_rect_t){0, 0, WIDTH, HEIGHT})));
	}
	REQUIRE(OK(xuiFlowGraphWidgetCreate(f.context, &f.canvas, &canvas_desc)) && OK(xuiWidgetAddChild(parent, f.canvas)) &&
		OK(xuiWidgetSetRect(f.canvas, (xui_rect_t){20, 24, 440, 270})) && OK(xuiLayout(f.context)) && pump(&f));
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
		context_menu_mode ? "context menu" : "marquee", checks, failures, status);
	return status == XGE_OK ? (DWORD)result : 2;
}

int main(int argc, char** argv)
{
	char name[64], dll[MAX_PATH];
	if (argc == 2 && strcmp(argv[1], "--context-menu") == 0) context_menu_mode = 1;
	else if (argc != 1) return 2;
	setvbuf(stdout, NULL, _IONBF, 0);
	HMODULE module = GetModuleHandleW(L"xge.dll");
	DWORD length = module ? GetModuleFileNameA(module, dll, MAX_PATH) : 0;
	if (!length || length >= MAX_PATH) return 2;
	printf("Loaded DLL: %s\n", dll);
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
