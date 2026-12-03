#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 500, HEIGHT = 320, NODE_X = 64, NODE_Y = 80, DX = 36, DY = 24 };

typedef struct {
	HWND host, other;
	xui_context context;
	xui_widget workflow, canvas;
	POINT start;
} fixture;

static int checks, failures, result = 2;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "Workflow Win32:%d: %s\n", __LINE__, #expr); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { \
	fprintf(stderr, "Workflow Win32 setup:%d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

static int pump(const fixture* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int mouse(const fixture* f, UINT message, WPARAM buttons, int dx, int dy)
{
	SendMessageW(f->host, message, buttons, MAKELPARAM(f->start.x + dx, f->start.y + dy));
	return pump(f);
}

static int add_task(xui_workflow model, const char* title)
{
	const xui_workflow_node_type_desc_t type = {.iSize = sizeof(type), .sId = "task", .sTitle = title};
	return OK(xuiWorkflowRegisterNodeType(model, &type, NULL)) &&
		OK(xuiWorkflowAddNode(model, "task", "task-id", NULL, NODE_X, NODE_Y, NULL));
}

static int node_at(xui_flow_graph graph, int dx, int dy)
{
	xui_flow_node_info_t node = {.iSize = sizeof(node)};
	return OK(xuiFlowGraphGetNode(graph, 0, &node)) && node.fX == NODE_X + dx && node.fY == NODE_Y + dy;
}

static int begin_drag(fixture* f, xui_flow_graph graph)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	if (!node_at(graph, 0, 0) || !OK(xuiWidgetGetAccessibleNode(f->canvas, 1, &node))) return 0;
	f->start = (POINT){(LONG)node.tBounds.fX + 24, (LONG)node.tBounds.fY + 20};
	return mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, 0, 0) &&
		GetCapture() == f->host && xuiGetPointerCapture(f->context) == f->canvas &&
		xuiGetFocusWidget(f->context) == f->canvas &&
		mouse(f, WM_MOUSEMOVE, MK_LBUTTON, DX, DY) &&
		node_at(graph, DX, DY) && !xuiFlowGraphCanUndo(graph);
}

static int release_at(const fixture* f, int dx, int dy)
{
	return mouse(f, WM_LBUTTONUP, 0, dx, dy) && GetCapture() == NULL &&
		xuiGetPointerCapture(f->context) == NULL;
}

static void check_no_single_node(xui_workflow model, const char* label)
{
	xui_flow_node_info_t output = {.iSize = sizeof(output), .sId = "unchanged", .fX = -42};
	xui_flow_node_info_t before;
	memcpy(&before, &output, sizeof(before));
	int status = xuiWorkflowGetSelectedNode(model, &output);
	printf("%s: single-node query status=%d, output=%s\n", label, status, output.sId ? output.sId : "(null)");
	CHECK(status == XUI_ERROR_INVALID_ARGUMENT && memcmp(&output, &before, sizeof(output)) == 0);
}

static int check_selected_node(fixture* f, xui_workflow model, xui_flow_graph graph)
{
	const xui_flow_port_desc_t out = {.iSize = sizeof(out), .sId = "out",
		.iDirection = XUI_FLOW_PORT_OUTPUT, .iKind = XUI_FLOW_PORT_CONTROL};
	const xui_flow_port_desc_t in = {.iSize = sizeof(in), .sId = "in",
		.iDirection = XUI_FLOW_PORT_INPUT, .iKind = XUI_FLOW_PORT_CONTROL};
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	xui_flow_node_info_t selected = {.iSize = sizeof(selected)};
	int peer;
	REQUIRE(OK(xuiWorkflowAddNode(model, "task", "peer", NULL, 270, 115, &peer)) &&
		OK(xuiFlowGraphAddPort(graph, 0, &out, NULL)) && OK(xuiFlowGraphAddPort(graph, peer, &in, NULL)) &&
		OK(xuiWorkflowConnect(model, "link", "task-id", "out", "peer", "in", NULL)) && pump(f));
	CHECK(xuiFlowGraphGetSelectedNodeCount(graph) == 0);
	check_no_single_node(model, "No selection");
	REQUIRE(OK(xuiFlowGraphSelectEdge(graph, "link", 1)));
	CHECK(xuiFlowGraphGetSelectedEdgeCount(graph) == 1);
	check_no_single_node(model, "Edge-only selection");
	REQUIRE(OK(xuiWidgetGetAccessibleNode(f->canvas, 2, &node)));
	f->start = (POINT){(LONG)node.tBounds.fX + 24, (LONG)node.tBounds.fY + 20};
	REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, 0, 0) && GetCapture() == f->host && release_at(f, 0, 0));
	CHECK(xuiFlowGraphGetSelectedNodeCount(graph) == 1 && xuiFlowGraphGetSelectedEdgeCount(graph) == 0);
	CHECK(OK(xuiWorkflowGetSelectedNode(model, &selected)) && selected.sId && !strcmp(selected.sId, "peer") &&
		selected.fX == 270 && selected.fY == 115);
	REQUIRE(OK(xuiFlowGraphSelectEdge(graph, "link", 1)));
	CHECK(OK(xuiWorkflowGetSelectedNode(model, &selected)) && selected.sId && !strcmp(selected.sId, "peer") &&
		xuiFlowGraphGetSelectedEdgeCount(graph) == 1);

	f->start = (POINT){24, 32};
	REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, 0, 0) && GetCapture() == f->host &&
		xuiGetPointerCapture(f->context) == f->canvas && release_at(f, 428, 230));
	REQUIRE(xuiFlowGraphGetSelectedNodeCount(graph) == 2);
	check_no_single_node(model, "Native marquee selects two nodes");
	CHECK(xuiFlowGraphGetSelectedNodeCount(graph) == 2 && xuiGetFocusWidget(f->context) == f->canvas);
	for (int i = 1; i <= 2; ++i) {
		CHECK(OK(xuiWidgetGetAccessibleNode(f->canvas, i, &node)) &&
			(node.iState & XUI_ACCESSIBLE_STATE_SELECTED) != 0 && node.tBounds.fW > 0 && node.tBounds.fH > 0);
	}
	REQUIRE(OK(xuiWorkflowSelectNode(model, "task-id", 0)));
	CHECK(OK(xuiWorkflowGetSelectedNode(model, &selected)) && selected.sId && !strcmp(selected.sId, "peer"));
	REQUIRE(OK(xuiWorkflowRemoveNode(model, "peer")));
	check_no_single_node(model, "Selected node removed");
	CHECK(xuiFlowGraphGetSelectedNodeCount(graph) == 0 && xuiFlowGraphGetSelectedEdgeCount(graph) == 0 &&
		!xuiFlowGraphCanUndo(graph));
	return 1;

cleanup:
	return 0;
}

static void expect_continuation(const fixture* f, xui_flow_graph graph, const char* label)
{
	int hwnd_capture = GetCapture() == f->host;
	int xui_capture = xuiGetPointerCapture(f->context) == f->canvas;
	int preview = node_at(graph, DX, DY);
	CHECK(hwnd_capture && xui_capture && preview && !xuiFlowGraphCanUndo(graph));
	CHECK(xuiGetFocusWidget(f->context) == f->canvas && xuiFlowGraphWidgetGetGraph(f->canvas) == graph);
	CHECK(mouse(f, WM_MOUSEMOVE, MK_LBUTTON, DX + 12, DY + 8) && node_at(graph, DX + 12, DY + 8));
	CHECK(release_at(f, DX + 12, DY + 8));
	int committed = node_at(graph, DX + 12, DY + 8) && xuiFlowGraphCanUndo(graph);
	printf("%s: HWND capture=%d, canvas capture=%d, preview=%d, committed with undo=%d\n",
		label, hwnd_capture, xui_capture, preview, committed);
	CHECK(committed);
	if (xuiFlowGraphCanUndo(graph)) CHECK(OK(xuiFlowGraphUndo(graph)));
	CHECK(node_at(graph, 0, 0) && !xuiFlowGraphCanUndo(graph));
}

enum menu_change { KEEP_CANVAS, DISABLE_WORKFLOW, HIDE_WORKFLOW, MOVE_FOCUS };

typedef struct {
	const fixture* f;
	xui_widget sibling;
	enum menu_change next;
	int refs, holds, drops, calls, status, hit, node, valid_call;
	float x, y;
} menu_probe;

static bool menu_refs(const void* raw, size_t* result)
{
	*result = ((const menu_probe*)raw)->refs;
	return true;
}

static bool menu_trace(const void* raw, xrtownershipvisitor visit, void* user)
{
	(void)raw;
	(void)visit;
	(void)user;
	return true;
}

static bool menu_hold(const void* raw)
{
	menu_probe* p = (menu_probe*)raw;
	enum menu_change next = p->next;
	p->next = KEEP_CANVAS;
	++p->refs;
	++p->holds;
	if (next == DISABLE_WORKFLOW) p->status = xuiWidgetSetEnabled(p->f->workflow, 0);
	if (next == HIDE_WORKFLOW) p->status = xuiWidgetSetVisible(p->f->workflow, 0);
	if (next == MOVE_FOCUS) p->status = xuiSetFocusWidget(p->f->context, p->sibling);
	return true;
}

static bool menu_drop(const void* raw)
{
	menu_probe* p = (menu_probe*)raw;
	CHECK(p->refs > 0);
	--p->refs;
	++p->drops;
	return true;
}

static int menu_called(xui_widget widget, const xui_flow_hit_t* hit, float x, float y, void* raw)
{
	menu_probe* p = raw;
	++p->calls;
	p->valid_call = widget == p->f->workflow && p->refs == 2;
	p->hit = hit->iType;
	p->node = hit->iNode;
	p->x = x;
	p->y = y;
	return XUI_EVENT_DISPATCH_STOP;
}

static int key(const fixture* f, WPARAM vk, unsigned scan)
{
	LPARAM bits = (LPARAM)((scan << 16) | 1u);
	SendMessageW(f->host, WM_KEYDOWN, vk, bits);
	if (!pump(f)) return 0;
	SendMessageW(f->host, WM_KEYUP, vk, bits | (LPARAM)0xc0000000u);
	return pump(f);
}

static int request_menu(const fixture* f, int pointer, xui_rect_t target)
{
	if (!pointer) return key(f, VK_APPS, 0x15d);
	fixture at = *f;
	at.start = (POINT){(LONG)target.fX + 24, (LONG)target.fY + 20};
	return mouse(&at, WM_RBUTTONDOWN, MK_RBUTTON, 0, 0) && mouse(&at, WM_RBUTTONUP, 0, 0, 0);
}

static int check_menu_reentry(const fixture* f, xui_widget root, xui_flow_graph graph, menu_probe* probe)
{
	static const xrtownershipops ops = {menu_refs, menu_trace};
	static const struct {
		const char* label;
		enum menu_change change;
		int pointer;
	} cases[] = {
		{"Menu key, Hold disable", DISABLE_WORKFLOW, 0},
		{"Menu key, Hold hide", HIDE_WORKFLOW, 0},
		{"Menu key, Hold redirect focus", MOVE_FOCUS, 0},
		{"Right click, Hold disable", DISABLE_WORKFLOW, 1},
	};
	const xui_callback_owner_t owner = {{probe, &ops}, menu_hold, menu_drop};
	int completed = 0, installed = 0;
	xui_accessible_node_t task = {.iSize = sizeof(task)};
	probe->f = f;
	REQUIRE(OK(xuiWidgetSetPadding(f->workflow, (xui_thickness_t){31, 23, 17, 13})) &&
		OK(xuiWidgetCreate(f->context, &probe->sibling)) && OK(xuiWidgetAddChild(root, probe->sibling)) &&
		OK(xuiWidgetSetRect(probe->sibling, (xui_rect_t){12, 300, 100, 16})) &&
		OK(xuiWidgetSetFocusable(probe->sibling, 1)) && OK(xuiLayout(f->context)) &&
		OK(xuiFlowGraphClearSelection(graph)) && OK(xuiFlowGraphSelectNode(graph, "task-id", 1)) && pump(f));
	xui_rect_t wrapper = xuiWidgetGetWorldRect(f->workflow), canvas = xuiWidgetGetWorldRect(f->canvas);
	CHECK(canvas.fX == wrapper.fX + 31 && canvas.fY == wrapper.fY + 23);
	REQUIRE(OK(xuiSetFocusWidget(f->context, probe->sibling)) && pump(f) &&
		key(f, VK_TAB, 0x0f) && xuiGetFocusWidget(f->context) == f->canvas &&
		OK(xuiWidgetGetAccessibleNode(f->canvas, 1, &task)));
	CHECK(task.sName && !strcmp(task.sName, "Replacement task") &&
		(task.iState & XUI_ACCESSIBLE_STATE_SELECTED) && (task.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	REQUIRE(OK(xuiWorkflowWidgetSetContextMenuOwned(f->workflow, menu_called, probe, &owner)));
	installed = 1;
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
		int calls = probe->calls, holds = probe->holds, drops = probe->drops;
		probe->status = XUI_ERROR_INVALID_STATE;
		probe->next = cases[i].change;
		REQUIRE(request_menu(f, cases[i].pointer, task.tBounds) && probe->status == XUI_OK);
		printf("%s: stale calls=%d, canvas still focused=%d, holds/drops=%d/%d\n",
			cases[i].label, probe->calls - calls, xuiGetFocusWidget(f->context) == f->canvas,
			probe->holds - holds, probe->drops - drops);
		CHECK(probe->calls == calls);
		CHECK(xuiGetFocusWidget(f->context) != f->canvas &&
			(cases[i].change != MOVE_FOCUS || xuiGetFocusWidget(f->context) == probe->sibling));
		CHECK(probe->holds == holds + 1 && probe->drops == drops + 1 && probe->refs == 1);
		CHECK(GetCapture() == NULL && xuiGetPointerCapture(f->context) == NULL &&
			xuiFlowGraphGetSelectedNodeCount(graph) == 1 && xuiFlowGraphIsNodeSelected(graph, "task-id"));
		REQUIRE(OK(xuiWidgetSetEnabled(f->workflow, 1)) && OK(xuiWidgetSetVisible(f->workflow, 1)) &&
			OK(xuiLayout(f->context)) && OK(xuiSetFocusWidget(f->context, probe->sibling)) && pump(f) &&
			key(f, VK_TAB, 0x0f) && xuiGetFocusWidget(f->context) == f->canvas);
		calls = probe->calls;
		REQUIRE(request_menu(f, cases[i].pointer, task.tBounds));
		CHECK(probe->calls == calls + 1 && probe->valid_call &&
			probe->hit == XUI_FLOW_HIT_NODE && probe->node == 0 &&
			probe->x >= task.tBounds.fX && probe->x <= task.tBounds.fX + task.tBounds.fW &&
			probe->y >= task.tBounds.fY && probe->y <= task.tBounds.fY + task.tBounds.fH);
	}
	completed = 1;

cleanup:
	if (installed) {
		CHECK(OK(xuiWorkflowWidgetSetContextMenuOwned(f->workflow, NULL, NULL, NULL)));
		CHECK(probe->refs == 0 && probe->holds == probe->drops);
	}
	return completed;
}

static void run(void)
{
	fixture f = {.host = xgePlatformNativeHandle()};
	menu_probe probe = {0};
	xui_proxy_t proxy = xuiProxyXge();
	const xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_widget root = NULL;
	xui_workflow raw = NULL, shared = NULL, retained = NULL;
	int widget_owns_raw = 0;
	f.other = CreateWindowW(L"STATIC", L"Workflow capture owner", WS_POPUP, 0, 0, 32, 32,
		NULL, NULL, GetModuleHandleW(NULL), NULL);
	REQUIRE(IsWindow(f.host) && f.other);
	SetFocus(f.host);
	REQUIRE(GetFocus() == f.host);
	REQUIRE(OK(xuiWorkflowCreate(&raw)) && add_task(raw, "Original task") &&
		OK(xuiWorkflowCreateOwned(&shared)) && add_task(shared, "Replacement task"));
	xui_flow_graph graph = xuiWorkflowGetGraph(raw), replacement = xuiWorkflowGetGraph(shared);
	const xui_workflow_desc_t desc = {.iSize = sizeof(desc), .pWorkflow = raw};
	REQUIRE(graph && replacement && graph != replacement);
	REQUIRE(OK(xuiCreateEx(&context_desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiWorkflowWidgetCreate(f.context, &f.workflow, &desc)) && OK(xuiWidgetAddChild(root, f.workflow)) &&
		OK(xuiWidgetSetRect(f.workflow, (xui_rect_t){12, 16, 460, 280})) && OK(xuiLayout(f.context)) && pump(&f));
	f.canvas = xuiWorkflowWidgetGetCanvas(f.workflow);
	REQUIRE(f.canvas && xuiFlowGraphWidgetGetGraph(f.canvas) == graph);
	REQUIRE(check_selected_node(&f, raw, graph));

	REQUIRE(begin_drag(&f, graph) && OK(xuiWorkflowWidgetSetWorkflow(f.workflow, raw, 0)));
	expect_continuation(&f, graph, "Unchanged borrowed binding");
	REQUIRE(begin_drag(&f, graph) && OK(xuiWorkflowWidgetSetWorkflow(f.workflow, raw, 1)));
	widget_owns_raw = 1;
	expect_continuation(&f, graph, "Adopt the displayed model");
	REQUIRE(OK(xuiWorkflowWidgetGetWorkflowOwned(f.workflow, &retained)) && retained == raw);
	REQUIRE(OK(xuiWorkflowReleaseChecked(retained)));
	retained = NULL;
	REQUIRE(begin_drag(&f, graph) && OK(xuiWorkflowWidgetSetWorkflow(f.workflow, raw, 0)));
	widget_owns_raw = 0;
	expect_continuation(&f, graph, "Relinquish the displayed model");

	REQUIRE(begin_drag(&f, graph) && OK(xuiWorkflowWidgetSetWorkflow(f.workflow, shared, 0)));
	CHECK(!xuiGetPointerCapture(f.context) && xuiGetFocusWidget(f.context) == f.canvas &&
		xuiWorkflowWidgetGetCanvas(f.workflow) == f.canvas && xuiFlowGraphWidgetGetGraph(f.canvas) == replacement);
	CHECK(node_at(graph, 0, 0) && !xuiFlowGraphCanUndo(graph));
	CHECK(release_at(&f, DX, DY) && node_at(replacement, 0, 0) && !xuiFlowGraphCanUndo(replacement));
	puts("Different model: old preview rolled back; stale release checked against both graphs");

	REQUIRE(begin_drag(&f, replacement) && OK(xuiWorkflowWidgetSetWorkflowShared(f.workflow, shared)));
	REQUIRE(OK(xuiWorkflowReleaseChecked(shared)));
	shared = NULL;
	expect_continuation(&f, replacement, "Acquire a shared reference to the displayed model");

	REQUIRE(begin_drag(&f, replacement));
	SetCapture(f.other); /* Win32 delivers WM_CAPTURECHANGED to the XGE HWND. */
	REQUIRE(GetCapture() == f.other && pump(&f));
	CHECK(xuiGetPointerCapture(f.context) == NULL && xuiGetFocusWidget(f.context) == f.canvas);
	CHECK(node_at(replacement, 0, 0) && !xuiFlowGraphCanUndo(replacement));
	REQUIRE(ReleaseCapture());
	CHECK(release_at(&f, DX, DY) && node_at(replacement, 0, 0) && !xuiFlowGraphCanUndo(replacement));
	REQUIRE(begin_drag(&f, replacement));
	expect_continuation(&f, replacement, "New drag after native capture theft");
	REQUIRE(check_menu_reentry(&f, root, replacement, &probe));
	result = failures != 0;

cleanup:
	if (GetCapture() == f.host || GetCapture() == f.other) (void)ReleaseCapture();
	if (f.other) DestroyWindow(f.other);
	if (f.context) CHECK(OK(xuiDestroyChecked(f.context)));
	if (retained) CHECK(OK(xuiWorkflowReleaseChecked(retained)));
	if (raw && !widget_owns_raw) CHECK(OK(xuiWorkflowDestroyChecked(raw)));
	if (shared) CHECK(OK(xuiWorkflowReleaseChecked(shared)));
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
	const xge_desc_t desc = {.sTitle = "Workflow Win32 capture", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	if (!SetThreadDesktop((HDESK)user)) {
		fprintf(stderr, "Attaching to the private Win32 desktop failed (%lu)\n", GetLastError());
		return 2;
	}
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	printf("Workflow Win32 capture: %d checks, %d failures; XGE status=%d\n", checks, failures, status);
	return status == XGE_OK ? (DWORD)result : 2;
}

int main(void)
{
	char name[64], dll[MAX_PATH];
	HMODULE module = GetModuleHandleW(L"xge.dll");
	DWORD path_length = module ? GetModuleFileNameA(module, dll, MAX_PATH) : 0;
	if (!path_length || path_length >= MAX_PATH) return 2;
	printf("Loaded DLL: %s\n", dll);
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	if (!original) return 2;
	snprintf(name, sizeof(name), "XUI-Workflow-Capture-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(original)) {
		fprintf(stderr, "Preparing the private Win32 desktop failed (%lu)\n", GetLastError());
		return 2;
	}
	/* Let the window thread exit before closing its desktop. */
	HANDLE thread = CreateThread(NULL, 0, desktop_run, desktop, 0, NULL);
	DWORD exit_code = 2;
	if (!thread || WaitForSingleObject(thread, 30000u) != WAIT_OBJECT_0 || !GetExitCodeThread(thread, &exit_code)) {
		fprintf(stderr, "Running the private Win32 window thread failed (%lu)\n", GetLastError());
		exit_code = 2;
	}
	if (thread) CloseHandle(thread);
	if (!CloseDesktop(desktop)) {
		DWORD error = GetLastError();
		if (error != ERROR_BUSY) {
			fprintf(stderr, "Closing the private Win32 desktop failed (%lu)\n", error);
			return 2;
		}
		/* Backend helper threads may retain the desktop until process exit. */
		puts("Private desktop handle cleanup deferred to test process exit");
	}
	return (int)exit_code;
}
