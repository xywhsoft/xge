#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

enum { WIDTH = 480, HEIGHT = 320, START_X = 220, START_Y = 126, END_X = 360, END_Y = 225 };

typedef struct {
	HWND host;
	xui_context context;
	xui_widget canvas;
	xui_flow_graph graph;
} fixture;

static int checks, failures, result = 2;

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

static void run(void)
{
	fixture f = {.host = xgePlatformNativeHandle()};
	xui_proxy_t proxy = xuiProxyXge();
	const xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_widget root = NULL;
	BYTE keys[256];
	HWND other = CreateWindowW(L"STATIC", L"FlowGraph capture owner", WS_POPUP, 0, 0, 32, 32,
		NULL, NULL, GetModuleHandleW(NULL), NULL);
	REQUIRE(IsWindow(f.host) && other);
	SetFocus(f.host);
	REQUIRE(GetFocus() == f.host && add_graph(&f));
	const xui_flow_graph_desc_t canvas_desc = {.iSize = sizeof(canvas_desc), .pGraph = f.graph};
	REQUIRE(OK(xuiCreateEx(&context_desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiFlowGraphWidgetCreate(f.context, &f.canvas, &canvas_desc)) && OK(xuiWidgetAddChild(root, f.canvas)) &&
		OK(xuiWidgetSetRect(f.canvas, (xui_rect_t){20, 24, 440, 270})) && OK(xuiLayout(f.context)) && pump(&f));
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
	printf("FlowGraph Win32 marquee: %d checks, %d failures; XGE status=%d\n", checks, failures, status);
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
