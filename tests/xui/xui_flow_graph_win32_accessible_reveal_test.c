#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

enum { WIDTH = 480, HEIGHT = 340, RESET_VIEW = WM_APP + 1, READ_REVISION,
	CLEAR_PAINT_DIRTY, READ_PAINT_DIRTY, CHECK_MODEL, WARM_REPEATS = 32 };
static const uint32_t paint_dirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
static const xui_flow_viewport_t initial_view = {.iSize = sizeof(initial_view),
	.fPanX = 5, .fPanY = -3, .fZoom = 2, .fWidth = WIDTH, .fHeight = HEIGHT};
static xui_flow_graph graph;
static xui_context context;
static xui_widget clip, canvas;
static int checks, failures;

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "Setup line %d: %s (%08lx)\n", \
	__LINE__, #c, (unsigned long)hr); ExitProcess(2); } } while (0)

static void check(int condition, const char* label)
{
	++checks;
	if (!condition) ++failures;
	printf("%s: %s\n", condition ? "PASS" : "FAIL", label);
}

static int reset_view(int clip_width, int minimum_zoom)
{
	xui_flow_viewport_t view = initial_view;
	if (minimum_zoom) {
		view.fZoom = 0.001f;
		view.fPanX = 100000.0f;
		view.fPanY = 100000.0f;
	}
	return xuiFlowGraphSetViewport(graph, &view) == XUI_OK &&
		xuiWidgetSetRect(clip, (xui_rect_t){10, 12, (float)clip_width, 76}) == XUI_OK &&
		xuiLayout(context) == XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg) {
	case RESET_VIEW: return reset_view((int)wp, lp != 0);
	case READ_REVISION: return (LRESULT)xuiFlowGraphGetRevision(graph);
	case CLEAR_PAINT_DIRTY: xuiWidgetClearDirty(canvas, paint_dirty); return 0;
	case READ_PAINT_DIRTY: return (LRESULT)(xuiWidgetGetDirtyFlags(canvas) & paint_dirty);
	case CHECK_MODEL: {
		xui_flow_viewport_t view = {.iSize = sizeof(view)};
		return xuiFlowGraphGetViewport(graph, &view) == XUI_OK && view.fZoom == initial_view.fZoom &&
			view.fWidth == initial_view.fWidth && view.fHeight == initial_view.fHeight &&
			view.fPanX == initial_view.fPanX && view.fPanY == initial_view.fPanY &&
			xuiFlowGraphGetSelectedNodeCount(graph) == 1 && xuiFlowGraphIsNodeSelected(graph, "other") &&
			xuiFlowGraphGetSelectedEdgeCount(graph) == 0 && !xuiFlowGraphCanUndo(graph) && !xuiFlowGraphCanRedo(graph);
	}
	default: return DefWindowProcW(window, msg, wp, lp);
	}
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* host, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	REQUIRE(element);
	return element;
}

static IUIAutomationScrollItemPattern* reveal_pattern(IUIAutomationElement* element)
{
	IUnknown* pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_ScrollItemPatternId, &pattern));
	REQUIRE(pattern);
	return (IUIAutomationScrollItemPattern*)pattern;
}

static int offscreen(IUIAutomationElement* element, HWND window, RECT* client_bounds)
{
	BOOL outside;
	POINT origin = {0};
	REQUIRE(ClientToScreen(window, &origin));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &outside));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, client_bounds));
	if (client_bounds->right > client_bounds->left && client_bounds->bottom > client_bounds->top)
		OffsetRect(client_bounds, -origin.x, -origin.y);
	return !!outside;
}

static DWORD WINAPI client_thread(void* argument)
{
	HWND window = argument;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *node, *edge;
	IUIAutomationScrollItemPattern *node_reveal, *edge_reveal;
	RECT bounds;
	HRESULT result;
	LRESULT rev, after, dirty;
	int outside, warm_ok = 1;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	REQUIRE(host);
	node = find_named(client, host, L"Reveal node");
	edge = find_named(client, host, L"reveal-edge");
	node_reveal = reveal_pattern(node);
	edge_reveal = reveal_pattern(edge);

	check(offscreen(node, window, &bounds), "node starts outside the clipped canvas");
	result = IUIAutomationScrollItemPattern_ScrollIntoView(node_reveal);
	check(result == S_OK, "node ScrollIntoView succeeds");
	outside = offscreen(node, window, &bounds);
	printf("Node UIA offscreen=%d; client bounds=(%ld,%ld)-(%ld,%ld)\n", outside,
		bounds.left, bounds.top, bounds.right, bounds.bottom);
	check(!outside && bounds.left == 40 && bounds.top == 50 && bounds.right == 80 && bounds.bottom == 74,
		"node is centered in the visible 60x52 canvas region at 2x graph zoom");

	REQUIRE(SendMessageW(window, RESET_VIEW, 80, 0));
	check(offscreen(edge, window, &bounds), "edge starts outside the clipped canvas");
	result = IUIAutomationScrollItemPattern_ScrollIntoView(edge_reveal);
	check(result == S_OK, "edge ScrollIntoView succeeds");
	outside = offscreen(edge, window, &bounds);
	printf("Edge UIA offscreen=%d; client bounds=(%ld,%ld)-(%ld,%ld)\n", outside,
		bounds.left, bounds.top, bounds.right, bounds.bottom);
	check(!outside && bounds.right > bounds.left && bounds.bottom > bounds.top &&
		bounds.left >= 30 && bounds.right <= 90 && bounds.top >= 36 && bounds.bottom <= 88,
		"edge has nonempty bounds inside the visible canvas after reveal");

	rev = SendMessageW(window, READ_REVISION, 0, 0);
	SendMessageW(window, CLEAR_PAINT_DIRTY, 0, 0);
	for (int i = 0; i < WARM_REPEATS; ++i)
		if (IUIAutomationScrollItemPattern_ScrollIntoView(edge_reveal) != S_OK) warm_ok = 0;
	after = SendMessageW(window, READ_REVISION, 0, 0);
	dirty = SendMessageW(window, READ_PAINT_DIRTY, 0, 0);
	printf("Warm edge reveals: %d calls, %u model revisions, cache/render dirty=0x%lx\n",
		WARM_REPEATS, (unsigned)(after - rev), (unsigned long)dirty);
	check(warm_ok && rev == after && dirty == 0,
		"32 centered edge reveals do not change the model revision or invalidate cache/render");

	REQUIRE(SendMessageW(window, RESET_VIEW, 80, 1));
	check(offscreen(node, window, &bounds), "node starts outside the clip at minimum graph zoom");
	result = IUIAutomationScrollItemPattern_ScrollIntoView(node_reveal);
	outside = offscreen(node, window, &bounds);
	check(result == S_OK && !outside && bounds.left >= 39 && bounds.left <= 41 &&
		bounds.top >= 49 && bounds.top <= 51 && bounds.right >= 79 && bounds.right <= 81 &&
		bounds.bottom >= 73 && bounds.bottom <= 75, "node is centered at the model's 0.001x minimum zoom");

	REQUIRE(SendMessageW(window, RESET_VIEW, 16, 0));
	rev = SendMessageW(window, READ_REVISION, 0, 0);
	SendMessageW(window, CLEAR_PAINT_DIRTY, 0, 0);
	result = IUIAutomationScrollItemPattern_ScrollIntoView(node_reveal);
	printf("Fully clipped ScrollIntoView HRESULT=%08lx\n", (unsigned long)result);
	check(result == E_INVALIDARG && rev == SendMessageW(window, READ_REVISION, 0, 0) &&
		SendMessageW(window, READ_PAINT_DIRTY, 0, 0) == 0,
		"fully clipped canvas rejects reveal without a model revision or cache/render invalidation");
	check(SendMessageW(window, CHECK_MODEL, 0, 0) != 0, "rejected reveal preserves pan, zoom, dimensions, selection, and history");

	IUIAutomationScrollItemPattern_Release(edge_reveal);
	IUIAutomationScrollItemPattern_Release(node_reveal);
	IUIAutomationElement_Release(edge);
	IUIAutomationElement_Release(node);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

static void create_graph(void)
{
	xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = "reveal", .sType = "task",
		.sTitle = "Reveal node", .fX = 100, .fY = 80, .fW = 40, .fH = 24};
	xui_flow_port_desc_t port = {.iSize = sizeof(port), .sId = "out",
		.iDirection = XUI_FLOW_PORT_OUTPUT, .iKind = XUI_FLOW_PORT_CONTROL};
	const xui_flow_edge_desc_t edge = {.iSize = sizeof(edge), .sId = "reveal-edge", .iKind = XUI_FLOW_PORT_CONTROL,
		.sFromNode = "reveal", .sFromPort = "out", .sToNode = "other", .sToPort = "in"};
	int source, target;
	REQUIRE(xuiFlowGraphCreate(&graph) == XUI_OK && xuiFlowGraphAddNode(graph, &node, &source) == XUI_OK);
	REQUIRE(xuiFlowGraphAddPort(graph, source, &port, NULL) == XUI_OK);
	node.sId = "other";
	node.sTitle = "Other node";
	node.fX = 146;
	port.sId = "in";
	port.iDirection = XUI_FLOW_PORT_INPUT;
	REQUIRE(xuiFlowGraphAddNode(graph, &node, &target) == XUI_OK);
	REQUIRE(xuiFlowGraphAddPort(graph, target, &port, NULL) == XUI_OK);
	REQUIRE(xuiFlowGraphAddEdge(graph, &edge, NULL) == XUI_OK);
	REQUIRE(xuiFlowGraphSelectNode(graph, "other", 1) == XUI_OK);
}

int main(void)
{
	const WNDCLASSW cls = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.FlowGraph.Reveal.Probe"};
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	WCHAR desktop_name[64];
	char dll[MAX_PATH];
	DWORD started, result;
	HWND window;
	HANDLE thread;
	MSG message;
	xui_test_proxy_state_t proxy;
	xui_widget root;

	setvbuf(stdout, NULL, _IONBF, 0);
	DWORD len = GetModuleFileNameA(GetModuleHandleW(L"xge.dll"), dll, MAX_PATH);
	REQUIRE(len > 0 && len < MAX_PATH);
	printf("Loaded DLL: %s\n", dll);
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-FlowGraph-Reveal-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&cls));
	window = CreateWindowW(cls.lpszClassName, L"FlowGraph reveal probe", WS_POPUP,
		0, 0, WIDTH, HEIGHT, NULL, NULL, cls.hInstance, NULL);
	REQUIRE(window);
	xuiTestProxyInit(&proxy);
	create_graph();
	const xui_flow_graph_desc_t canvas_desc = {.iSize = sizeof(canvas_desc), .pGraph = graph};
	REQUIRE(xuiCreateEx(&desc, &context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	REQUIRE(xuiSetViewportSize(context, WIDTH, HEIGHT) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK);
	REQUIRE(xuiSetRootWidget(context, root) == XUI_OK && xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiWidgetCreate(context, &clip) == XUI_OK && xuiWidgetAddChild(root, clip) == XUI_OK);
	REQUIRE(xuiWidgetSetLayoutType(clip, XUI_LAYOUT_MANUAL) == XUI_OK && xuiWidgetSetOverflow(clip, XUI_OVERFLOW_CLIP) == XUI_OK);
	REQUIRE(xuiFlowGraphWidgetCreate(context, &canvas, &canvas_desc) == XUI_OK && xuiWidgetAddChild(clip, canvas) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(canvas, (xui_rect_t){20, 24, 420, 255}) == XUI_OK && reset_view(80, 0));
	REQUIRE(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	REQUIRE(thread);
	started = GetTickCount();
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		REQUIRE(GetTickCount() - started < 20000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeThread(thread, &result) && result == 0);
	CloseHandle(thread);
	check(xuiDestroyChecked(context) == XUI_OK && xuiFlowGraphDestroyChecked(graph) == XUI_OK,
		"context, HWND provider, and graph retire cleanly after the UIA client releases them");
	DestroyWindow(window);
	UnregisterClassW(cls.lpszClassName, cls.hInstance);
	CoUninitialize();
	REQUIRE(SetThreadDesktop(original) && CloseDesktop(desktop));
	printf("FlowGraph Win32 accessible reveal: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
