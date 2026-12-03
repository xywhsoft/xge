#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

enum { WIDTH = 480, HEIGHT = 340, REMOVE_FIRST = WM_APP + 1, RESTORE_FIRST,
	MOVE_SURVIVOR, SWAP_GRAPH, RELOAD_GRAPH, READ_STATE, REINSERT_FIRST,
	UNDO_EDGE_REMOVE, UNDO_NODE_REMOVE, REDO_UNDO_NODE_REMOVE, WARM_REPEATS = 32 };
static xui_context context;
static xui_widget canvas;
static xui_flow_graph graph, replacement;
static xui_workflow workflow;
static int checks, failures;

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "Setup line %d: %s (%08lx)\n", \
	__LINE__, #c, (unsigned long)hr); ExitProcess(2); } } while (0)

typedef struct graph_state {
	xui_flow_viewport_t view;
	uint32_t revision;
	int nodes_selected, edges_selected;
	int can_undo, can_redo;
} graph_state;

typedef struct retained_item {
	IUIAutomationElement* element;
	IUIAutomationScrollItemPattern* reveal;
} retained_item;

static void check(int condition, const char* label)
{
	++checks;
	if (!condition) ++failures;
	printf("%s: %s\n", condition ? "PASS" : "FAIL", label);
}

static void add_node(xui_flow_graph model, const char* id, const char* title, float x, int input)
{
	const xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = id, .sType = "task",
		.sTitle = title, .fX = x, .fY = 88, .fW = 40, .fH = 30};
	const xui_flow_port_desc_t port = {.iSize = sizeof(port), .sId = input ? "in" : "out",
		.iDirection = input ? XUI_FLOW_PORT_INPUT : XUI_FLOW_PORT_OUTPUT,
		.iKind = XUI_FLOW_PORT_CONTROL, .bMulti = input};
	int index;
	REQUIRE(xuiFlowGraphAddNode(model, &node, &index) == XUI_OK);
	REQUIRE(xuiFlowGraphAddPort(model, index, &port, NULL) == XUI_OK);
}

static void add_edge(xui_flow_graph model, const char* id, const char* source)
{
	const xui_flow_edge_desc_t edge = {.iSize = sizeof(edge), .sId = id, .iKind = XUI_FLOW_PORT_CONTROL,
		.sFromNode = source, .sFromPort = "out", .sToNode = "anchor", .sToPort = "in"};
	REQUIRE(xuiFlowGraphAddEdge(model, &edge, NULL) == XUI_OK);
}

static void create_graph(xui_flow_graph* model, int replacing)
{
	const xui_flow_viewport_t view = {.iSize = sizeof(view), .fZoom = 1, .fWidth = WIDTH, .fHeight = HEIGHT};
	if (replacing) {
		REQUIRE(xuiWorkflowCreate(&workflow) == XUI_OK);
		*model = xuiWorkflowGetGraph(workflow);
		REQUIRE(*model);
	} else {
		REQUIRE(xuiFlowGraphCreate(model) == XUI_OK);
	}
	if (!replacing) add_node(*model, "first", "First node", 32, 0);
	add_node(*model, "keep", replacing ? "Replacement node" : "Surviving node", replacing ? 320 : 112, 0);
	add_node(*model, "anchor", "Anchor", 220, 1);
	if (!replacing) add_edge(*model, "first-edge", "first");
	add_edge(*model, "keep-edge", "keep");
	REQUIRE(xuiFlowGraphSetViewport(*model, &view) == XUI_OK);
}

static LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg) {
	case REMOVE_FIRST:
		return xuiFlowGraphRemoveNode(graph, "first") == XUI_OK;
	case RESTORE_FIRST:
		add_node(graph, "first", "Restored first node", 44, 0);
		add_edge(graph, "first-edge", "first");
		return 1;
	case REINSERT_FIRST:
		REQUIRE(xuiFlowGraphRemoveNode(graph, "first") == XUI_OK);
		add_node(graph, "first", "Reinserted first node", 68, 0);
		add_edge(graph, "first-edge", "first");
		return 1;
	case UNDO_EDGE_REMOVE:
		return xuiFlowGraphCommandRemoveEdge(graph, "first-edge") == XUI_OK && xuiFlowGraphUndo(graph) == XUI_OK;
	case UNDO_NODE_REMOVE:
		return xuiFlowGraphCommandRemoveNode(graph, "first") == XUI_OK && xuiFlowGraphUndo(graph) == XUI_OK;
	case REDO_UNDO_NODE_REMOVE:
		return xuiFlowGraphRedo(graph) == XUI_OK && xuiFlowGraphUndo(graph) == XUI_OK;
	case MOVE_SURVIVOR:
		return xuiFlowGraphSetNodePosition(graph, "keep", 160, 120) == XUI_OK;
	case SWAP_GRAPH:
		return xuiFlowGraphWidgetSetGraph(canvas, replacement, 0) == XUI_OK;
	case RELOAD_GRAPH: {
		xvalue* document = NULL;
		REQUIRE(xuiWorkflowToXValue(workflow, &document) == XUI_OK);
		int status = xuiWorkflowLoadXValue(workflow, document);
		xrtValueRelease(document);
		return status == XUI_OK && xuiWorkflowGetGraph(workflow) == replacement &&
			xuiFlowGraphWidgetGetGraph(canvas) == replacement;
	}
	case READ_STATE: {
		graph_state* state = (graph_state*)lp;
		xui_flow_graph current = xuiFlowGraphWidgetGetGraph(canvas);
		state->revision = xuiFlowGraphGetRevision(current);
		state->nodes_selected = xuiFlowGraphGetSelectedNodeCount(current);
		state->edges_selected = xuiFlowGraphGetSelectedEdgeCount(current);
		state->can_undo = xuiFlowGraphCanUndo(current);
		state->can_redo = xuiFlowGraphCanRedo(current);
		state->view.iSize = sizeof(state->view);
		return xuiFlowGraphGetViewport(current, &state->view) == XUI_OK;
	}
	default:
		return DefWindowProcW(window, msg, wp, lp);
	}
}

static int model_unchanged(graph_state a, graph_state b)
{
	return a.revision == b.revision && a.nodes_selected == b.nodes_selected &&
		a.edges_selected == b.edges_selected && a.can_undo == b.can_undo && a.can_redo == b.can_redo &&
		a.view.fPanX == b.view.fPanX && a.view.fPanY == b.view.fPanY &&
		a.view.fZoom == b.view.fZoom && a.view.fWidth == b.view.fWidth && a.view.fHeight == b.view.fHeight;
}

static retained_item find_item(IUIAutomation* client, IUIAutomationElement* host, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUnknown* pattern = NULL;
	retained_item item = {0};
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &item.element));
	IUIAutomationCondition_Release(condition);
	REQUIRE(item.element);
	HR(IUIAutomationElement_GetCurrentPattern(item.element, UIA_ScrollItemPatternId, &pattern));
	REQUIRE(pattern);
	item.reveal = (IUIAutomationScrollItemPattern*)pattern;
	return item;
}

static int same_item(IUIAutomation* client, retained_item a, retained_item b)
{
	BOOL equal = FALSE;
	HR(IUIAutomation_CompareElements(client, a.element, b.element, &equal));
	return !!equal;
}

static int named(retained_item item, const wchar_t* expected)
{
	BSTR actual = NULL;
	HRESULT result = IUIAutomationElement_get_CurrentName(item.element, &actual);
	int match = result == S_OK && actual && wcscmp(actual, expected) == 0;
	printf("CurrentName: %08lx '%ls'; expected '%ls'\n", (unsigned long)result, actual ? actual : L"", expected);
	SysFreeString(actual);
	return match;
}

static int unavailable(retained_item item, const char* label)
{
	BSTR actual = NULL;
	RECT bounds;
	HRESULT name = IUIAutomationElement_get_CurrentName(item.element, &actual);
	HRESULT rect = IUIAutomationElement_get_CurrentBoundingRectangle(item.element, &bounds);
	HRESULT reveal = IUIAutomationScrollItemPattern_ScrollIntoView(item.reveal);
	HRESULT focus = IUIAutomationElement_SetFocus(item.element);
	printf("%s: Name=%08lx '%ls' Bounds=%08lx ScrollIntoView=%08lx SetFocus=%08lx\n",
		label, (unsigned long)name, actual ? actual : L"", (unsigned long)rect, (unsigned long)reveal,
		(unsigned long)focus);
	SysFreeString(actual);
	return name == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && rect == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE &&
		reveal == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && focus == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
}

static void release_item(retained_item item)
{
	IUIAutomationScrollItemPattern_Release(item.reveal);
	IUIAutomationElement_Release(item.element);
}

static void check_recreated_pair(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	UINT mutation, const char* label, retained_item* node, retained_item* edge)
{
	graph_state before, after;
	REQUIRE(SendMessageW(window, mutation, 0, 0));
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&before));
	printf("Mutation: %s\n", label);
	check(unavailable(*node, "Prior node lifetime"), "prior node is unavailable before any fresh lookup");
	check(unavailable(*edge, "Prior incident edge lifetime"), "prior incident edge is unavailable before any fresh lookup");
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&after));
	check(model_unchanged(before, after), "stale actions preserve viewport, selection, revision and history availability");
	retained_item fresh_node = find_item(client, host, L"Reinserted first node");
	retained_item fresh_edge = find_item(client, host, L"first-edge");
	check(!same_item(client, *node, fresh_node), "same-key node receives a distinct UIA identity");
	check(!same_item(client, *edge, fresh_edge), "same-key incident edge receives a distinct UIA identity");
	release_item(*node);
	release_item(*edge);
	*node = fresh_node;
	*edge = fresh_edge;
}

static DWORD WINAPI client_thread(void* argument)
{
	HWND window = argument;
	IUIAutomation* client = NULL;
	IUIAutomationElement* host = NULL;
	graph_state before, after;
	RECT initial_bounds, moved_bounds;
	int warm_ok = 1;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	REQUIRE(host);
	retained_item first = find_item(client, host, L"First node");
	retained_item first_edge = find_item(client, host, L"first-edge");
	retained_item keep = find_item(client, host, L"Surviving node");
	retained_item keep_edge = find_item(client, host, L"keep-edge");
	check(!same_item(client, first, keep) && !same_item(client, first_edge, keep_edge),
		"initial nodes and edges have distinct UIA identities");

	REQUIRE(SendMessageW(window, REMOVE_FIRST, 0, 0));
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&before));
	check(unavailable(first, "Removed node"), "removed node and its retained pattern become unavailable");
	check(unavailable(first_edge, "Removed incident edge"), "removed incident edge and its retained pattern become unavailable");
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&after));
	check(model_unchanged(before, after), "stale node/edge actions leave viewport, selection and revision untouched");

	retained_item shifted = find_item(client, host, L"Surviving node");
	retained_item shifted_edge = find_item(client, host, L"keep-edge");
	check(named(keep, L"Surviving node") && same_item(client, keep, shifted),
		"retained node keeps its name and identity across index compaction");
	check(named(keep_edge, L"keep-edge") && same_item(client, keep_edge, shifted_edge),
		"retained edge keeps its name and identity across index compaction");
	check(!same_item(client, first, shifted) && !same_item(client, first_edge, shifted_edge),
		"removed identities are not issued to the compacted neighbors");
	/* Use the fresh lookup for bounds so that the baseline can keep running after aliasing. */
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(shifted.element, &initial_bounds));
	REQUIRE(SendMessageW(window, MOVE_SURVIVOR, 0, 0));
	HRESULT moved = IUIAutomationElement_get_CurrentBoundingRectangle(keep.element, &moved_bounds);
	check(moved == S_OK && moved_bounds.left - initial_bounds.left == 48 &&
		moved_bounds.top - initial_bounds.top == 32, "retained node bounds follow a non-structural move");
	check(IUIAutomationScrollItemPattern_ScrollIntoView(keep_edge.reveal) == S_OK,
		"retained surviving-edge pattern can still reveal its edge");
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&before));
	for (int i = 0; i < WARM_REPEATS; ++i)
		if (IUIAutomationScrollItemPattern_ScrollIntoView(keep_edge.reveal) != S_OK) warm_ok = 0;
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&after));
	check(warm_ok && model_unchanged(before, after), "32 warm retained edge reveals do not rewrite the model");

	REQUIRE(SendMessageW(window, RESTORE_FIRST, 0, 0));
	retained_item restored = find_item(client, host, L"Restored first node");
	retained_item restored_edge = find_item(client, host, L"first-edge");
	check(unavailable(first, "Old node after restoration") && !same_item(client, first, restored),
		"an observed removed node stays unavailable after reusing its model key");
	check(unavailable(first_edge, "Old edge after restoration") && !same_item(client, first_edge, restored_edge),
		"an observed removed edge stays unavailable after reusing its model key");

	/* Each mutation message finishes both removal and restoration on the UI thread. */
	check_recreated_pair(window, client, host, REINSERT_FIRST, "direct same-key remove/reinsert", &restored, &restored_edge);

	REQUIRE(SendMessageW(window, UNDO_EDGE_REMOVE, 0, 0));
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&before));
	check(unavailable(restored_edge, "Prior standalone edge lifetime"), "edge-only remove/undo retires the retained edge");
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&after));
	check(model_unchanged(before, after), "stale edge actions after undo do not mutate the graph");
	retained_item undo_edge = find_item(client, host, L"first-edge");
	retained_item unchanged_node = find_item(client, host, L"Reinserted first node");
	check(!same_item(client, undo_edge, restored_edge), "edge-only undo creates a new edge identity");
	check(same_item(client, unchanged_node, restored), "edge-only undo preserves its endpoint node identity");
	release_item(unchanged_node);
	release_item(restored_edge);
	restored_edge = undo_edge;

	check_recreated_pair(window, client, host, UNDO_NODE_REMOVE, "command remove/undo", &restored, &restored_edge);
	check_recreated_pair(window, client, host, REDO_UNDO_NODE_REMOVE, "command redo/undo", &restored, &restored_edge);
	retained_item final_keep = find_item(client, host, L"Surviving node");
	retained_item final_keep_edge = find_item(client, host, L"keep-edge");
	check(same_item(client, keep, final_keep), "surviving node identity is stable through move and all mutation batches");
	check(same_item(client, keep_edge, final_keep_edge), "surviving edge identity is stable through move and all mutation batches");
	check(IUIAutomationScrollItemPattern_ScrollIntoView(restored.reveal) == S_OK &&
		IUIAutomationScrollItemPattern_ScrollIntoView(restored_edge.reveal) == S_OK,
		"fresh node and edge are actionable after redo/undo");
	release_item(final_keep_edge);
	release_item(final_keep);

	REQUIRE(SendMessageW(window, SWAP_GRAPH, 0, 0));
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&before));
	check(unavailable(shifted, "Node from prior graph"), "graph replacement retires retained node identity");
	check(unavailable(shifted_edge, "Edge from prior graph"), "graph replacement retires retained edge identity");
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&after));
	check(model_unchanged(before, after), "stale actions cannot touch the replacement graph");
	retained_item new_node = find_item(client, host, L"Replacement node");
	retained_item new_edge = find_item(client, host, L"keep-edge");
	check(!same_item(client, shifted, new_node) && !same_item(client, shifted_edge, new_edge),
		"replacement graph gets fresh identities even for identical model keys");
	check(IUIAutomationScrollItemPattern_ScrollIntoView(new_node.reveal) == S_OK &&
		IUIAutomationScrollItemPattern_ScrollIntoView(new_edge.reveal) == S_OK, "new node and edge remain actionable");

	REQUIRE(SendMessageW(window, RELOAD_GRAPH, 0, 0));
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&before));
	int old_node_unavailable = unavailable(new_node, "Node from prior graph contents");
	int old_edge_unavailable = unavailable(new_edge, "Edge from prior graph contents");
	check(old_node_unavailable && old_edge_unavailable, "workflow reload retires item identities on the same graph handle");
	REQUIRE(SendMessageW(window, READ_STATE, 0, (LPARAM)&after));
	check(model_unchanged(before, after), "pre-reload objects cannot touch the reloaded graph");
	retained_item reloaded_node = find_item(client, host, L"Replacement node");
	retained_item reloaded_edge = find_item(client, host, L"keep-edge");
	check(!same_item(client, new_node, reloaded_node) && !same_item(client, new_edge, reloaded_edge),
		"reloaded node and edge get new identities despite unchanged model keys");

	release_item(reloaded_edge);
	release_item(reloaded_node);
	release_item(new_edge);
	release_item(new_node);
	release_item(restored_edge);
	release_item(restored);
	release_item(shifted_edge);
	release_item(shifted);
	release_item(keep_edge);
	release_item(keep);
	release_item(first_edge);
	release_item(first);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(void)
{
	const WNDCLASSW cls = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.FlowGraph.Identity.Probe"};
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
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-FlowGraph-Identity-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&cls));
	window = CreateWindowW(cls.lpszClassName, L"FlowGraph identity probe", WS_POPUP,
		0, 0, WIDTH, HEIGHT, NULL, NULL, cls.hInstance, NULL);
	REQUIRE(window);
	xuiTestProxyInit(&proxy);
	create_graph(&graph, 0);
	create_graph(&replacement, 1);
	const xui_flow_graph_desc_t canvas_desc = {.iSize = sizeof(canvas_desc), .pGraph = graph};
	REQUIRE(xuiCreateEx(&desc, &context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	REQUIRE(xuiSetViewportSize(context, WIDTH, HEIGHT) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK);
	REQUIRE(xuiSetRootWidget(context, root) == XUI_OK && xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiFlowGraphWidgetCreate(context, &canvas, &canvas_desc) == XUI_OK && xuiWidgetAddChild(root, canvas) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(canvas, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK && xuiLayout(context) == XUI_OK);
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
	check(xuiDestroyChecked(context) == XUI_OK && xuiFlowGraphDestroyChecked(graph) == XUI_OK &&
		xuiWorkflowDestroyChecked(workflow) == XUI_OK, "provider, widget, and borrowed models retire cleanly");
	DestroyWindow(window);
	UnregisterClassW(cls.lpszClassName, cls.hInstance);
	CoUninitialize();
	REQUIRE(SetThreadDesktop(original) && CloseDesktop(desktop));
	printf("FlowGraph Win32 accessible identity: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
