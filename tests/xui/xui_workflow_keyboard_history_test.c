#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

static unsigned checks, failures;

#define CHECK(expr, label) do { ++checks; if (!(expr)) { ++failures; puts("FAIL: " label); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { ++checks; ++failures; printf("Setup failed at %d: %s\n", __LINE__, #expr); goto done; } } while (0)
#define OK(expr) ((expr) == XUI_OK)

typedef struct {
	xui_widget workflow, canvas;
	xui_workflow model;
	xui_flow_graph graph;
	const char* item;
	bool edge, restored, redo, tracking;
	unsigned events, order;
	bool final_state;
} fixture;

static xui_accessible_node_t item_node(xui_widget canvas, const char* name)
{
	for (int i = 1, n = xuiWidgetGetAccessibleNodeCount(canvas); i < n; ++i) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		if (OK(xuiWidgetGetAccessibleNode(canvas, i, &node)) && node.sName && !strcmp(node.sName, name))
			return node;
	}
	return (xui_accessible_node_t){0};
}

static bool history_state(xui_context ctx, const fixture* f)
{
	const xui_accessible_node_t node = item_node(f->canvas, f->item);
	const uint32_t state = XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED;
	const int selected = f->edge ? xuiFlowGraphIsEdgeSelected(f->graph, f->item) :
		xuiFlowGraphIsNodeSelected(f->graph, f->item);
	return xuiWorkflowWidgetGetWorkflow(f->workflow) == f->model &&
		xuiFlowGraphWidgetGetGraph(f->canvas) == f->graph && xuiGetFocusWidget(ctx) == f->canvas &&
		xuiFlowGraphCanRedo(f->graph) == f->redo && xuiFlowGraphCanUndo(f->graph) == !f->redo &&
		(selected == f->restored) && (f->restored ? node.iId && (node.iState & state) == state : !node.iId) &&
		xuiFlowGraphGetSelectedNodeCount(f->graph) == (f->restored && !f->edge) &&
		xuiFlowGraphGetSelectedEdgeCount(f->graph) == (f->restored && f->edge) &&
		xuiFlowGraphGetEdgeCount(f->graph) == f->restored;
}

static void observe(xui_context ctx, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	fixture* f = user;
	if (widget != f->canvas || !f->tracking) return;
	unsigned kind = event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED ? 1 :
		event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED ? 2 :
		event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED ? 3 : 0;
	if (!kind) return;
	++f->events;
	f->order = f->order * 10 + kind;
	f->final_state = history_state(ctx, f) && f->final_state;
}

static bool key(xui_context ctx, int code, uint32_t mods)
{
	return OK(xuiInputKeyDown(ctx, code, mods)) && OK(xuiInputKeyUp(ctx, code, mods)) &&
		OK(xuiDispatchPendingEvents(ctx));
}

static void transition(xui_context ctx, fixture* f, int code, uint32_t mods, bool restored, bool redo)
{
	f->restored = restored;
	f->redo = redo;
	f->events = f->order = 0;
	f->tracking = f->final_state = true;
	CHECK(key(ctx, code, mods), "dispatch keyboard history");
	CHECK(history_state(ctx, f), "keyboard history restores/removes selection and focus before update");
	CHECK(f->events == 0, "keyboard dispatch does not publish outside update");
	CHECK(OK(xuiUpdate(ctx, 0)), "publish history at update");
	if (f->order != 123 || !f->final_state)
		printf("  %s key %d: events=%u order=%u final_state=%d\n", f->edge ? "edge" : "node",
			code, f->events, f->order, f->final_state);
	CHECK(f->events == 3 && f->order == 123 && f->final_state,
		"tree, selection and focus publish once in order with the final model and history");
	f->events = 0;
	CHECK(OK(xuiUpdate(ctx, 0)) && !f->events, "warm update does not repeat history events");
	f->tracking = false;
}

static void count_canvas_events(xui_context ctx, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	fixture* f = user;
	(void)ctx;
	(void)event;
	if (widget == f->canvas) ++f->events;
}

static bool undo_under_budget(xui_context ctx, fixture* f, const char* edge_id, uint64_t retired_id,
	const char* dangling_id)
{
	xui_flow_graph graph = f->graph;
	unsigned rejected = 0, revised = 0, dirty = 0, published = 0, notifications = 0;
	bool retried = false;
	const xui_accessible_node_t before = item_node(f->canvas, "b");
	const uint32_t state = XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED;
	if (!before.iId || (before.iState & state) != state) {
		puts("Undo allocation fixture has no focused surviving node");
		return false;
	}
	for (size_t bytes = 1; bytes <= 32768; bytes += 16) {
		xallocationbudget* budget = NULL;
		xallocationscope scope = {0};
		const uint32_t revision = xuiFlowGraphGetRevision(graph);
		f->events = 0;
		if (!xrtAllocationBudgetCreate(bytes, &budget)) return false;
		if (!xrtAllocationBudgetEnter(budget, &scope)) {
			xrtAllocationBudgetFree(budget);
			return false;
		}
		int status = xuiFlowGraphUndo(graph);
		bool left = xrtAllocationBudgetLeave(&scope);
		xrtAllocationBudgetFree(budget);
		xrtClearError();
		if (!left || xuiFlowGraphGetSelectedNodeCount(graph) != 1 + (status == XUI_OK && dangling_id != NULL) ||
			!xuiFlowGraphIsNodeSelected(graph, "b")) {
			printf("Undo at %zu bytes (status %d) did not preserve unrelated selection\n", bytes, status);
			return false;
		}
		if (status == XUI_OK) {
			const xui_accessible_node_t restored = item_node(f->canvas, edge_id);
			retried = rejected && restored.iId && restored.iId != retired_id && xuiFlowGraphIsDirty(graph) == 1 &&
				xuiFlowGraphIsEdgeSelected(graph, edge_id) && xuiFlowGraphCanRedo(graph) &&
				(!dangling_id || (xuiFlowGraphFindEdge(graph, dangling_id) >= 0 && xuiFlowGraphIsNodeSelected(graph, "a"))) &&
				!f->events && OK(xuiUpdate(ctx, 0)) && f->events > 0;
			printf("%sUndo first success at %zu bytes\n", dangling_id ? "Mixed " : "", bytes);
			break;
		}
		if (dangling_id) {
			xui_flow_edge_info_t edge = {.iSize = sizeof(edge)};
			if (!OK(xuiFlowGraphGetEdge(graph, xuiFlowGraphFindEdge(graph, dangling_id), &edge)) || !edge.bInvalid) {
				printf("Rejected mixed Undo at %zu bytes did not preserve the pre-existing invalid edge\n", bytes);
				break;
			}
			if (xuiFlowGraphFindNode(graph, "a") >= 0 || item_node(f->canvas, "a").iId) return false;
		}
		if (status != XUI_ERROR_OUT_OF_MEMORY || xuiFlowGraphGetEdgeCount(graph) != (dangling_id != NULL) ||
			xuiFlowGraphGetSelectedEdgeCount(graph) || !xuiFlowGraphCanUndo(graph) || xuiFlowGraphCanRedo(graph)) return false;
		++rejected;
		if (xuiFlowGraphGetRevision(graph) != revision) ++revised;
		if (xuiFlowGraphIsDirty(graph) != 0) ++dirty;
		if (!OK(xuiUpdate(ctx, 0))) return false;
		if (f->events) ++published;
		notifications += f->events;
		const xui_accessible_node_t survivor = item_node(f->canvas, "b");
		if (survivor.iId != before.iId || (survivor.iState & state) != state ||
			xuiGetFocusWidget(ctx) != f->canvas || item_node(f->canvas, edge_id).iId) return false;
	}
	printf("  %u verified rejections: %u revision changes, %u dirty results, %u updates published %u canvas events\n",
		rejected, revised, dirty, published, notifications);
	CHECK(!revised && !dirty, "rejected Undo preserves the clean save point and model revision");
	CHECK(!published, "rejected Undo publishes no canvas accessibility events");
	return retried;
}

typedef struct {
	fixture* original;
	xui_workflow replacement;
	unsigned order;
	bool armed, installed, final_state;
} publish_fixture;

static void observe_publish(xui_context ctx, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	publish_fixture* p = user;
	fixture* f = p->original;
	if (widget != f->canvas) return;
	const unsigned kind = event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED ? 1 :
		event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED ? 2 :
		event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED ? 3 : 0;
	if (!kind) return;
	p->order = p->order * 10 + kind;
	if (kind == 1 && p->armed) {
		p->armed = false;
		p->installed = item_node(widget, "trigger").iId &&
			OK(xuiWorkflowWidgetSetWorkflow(f->workflow, p->replacement, 0)) &&
			xuiWorkflowWidgetGetWorkflow(f->workflow) == p->replacement &&
			xuiFlowGraphWidgetGetGraph(widget) == xuiWorkflowGetGraph(p->replacement) &&
			!item_node(widget, "trigger").iId && OK(xuiUpdate(ctx, 0));
		return;
	}
	const xui_accessible_node_t node = item_node(widget, "replacement");
	const uint32_t state = XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED;
	p->final_state = p->final_state && xuiGetFocusWidget(ctx) == widget && node.iId && (node.iState & state) == state;
}

static xui_workflow publish_reentry(xui_context ctx, fixture* f)
{
	publish_fixture p = {.original = f, .armed = true, .final_state = true};
	xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = "replacement", .sTitle = "replacement",
		.sType = "task", .fX = 20, .fY = 30, .fW = 80, .fH = 60};
	REQUIRE(OK(xuiWorkflowCreate(&p.replacement)));
	xui_flow_graph replacement = xuiWorkflowGetGraph(p.replacement);
	REQUIRE(OK(xuiFlowGraphAddNode(replacement, &node, NULL)) &&
		OK(xuiFlowGraphSelectNode(replacement, node.sId, 1)) &&
		OK(xuiFlowGraphSelectNode(f->graph, "b", 1)) && OK(xuiUpdate(ctx, 0)));
	REQUIRE(OK(xuiSetAccessibilityEventCallback(ctx, observe_publish, &p)));
	node.sId = node.sTitle = "trigger";
	REQUIRE(OK(xuiFlowGraphAddNode(f->graph, &node, NULL)) && OK(xuiUpdate(ctx, 0)));
	printf("Publish reentry: first update order=%u\n", p.order);
	CHECK(p.installed && !p.armed, "tree callback can immediately replace and query the Workflow model");
	CHECK(p.order == 1, "reentrant replacement does not mix its selection and focus into the prior tree publication");
	p.order = 0;
	REQUIRE(OK(xuiUpdate(ctx, 0)));
	printf("Publish reentry: second update order=%u\n", p.order);
	CHECK(p.order == 123 && p.final_state, "replacement publishes tree, selection and focus once at the next update");
	p.order = 0;
	CHECK(OK(xuiUpdate(ctx, 0)) && !p.order, "warm update does not repeat replacement notifications");

done:
	CHECK(OK(xuiSetAccessibilityEventCallback(ctx, NULL, NULL)), "clear publish observer");
	return p.replacement;
}

int main(void)
{
	fixture f = {0};
	xui_context ctx = NULL;
	xui_widget root = NULL, sibling = NULL;
	xui_workflow replacement = NULL;
	xui_test_recorder_t proxy;
	xuiTestRecorderInit(&proxy);
	REQUIRE(OK(xuiCreate(&ctx)) && OK(xuiTestRecord(ctx, &proxy.hooks)) && OK(xuiInputViewport(ctx, 350, 200)));
	REQUIRE(OK(xuiWidgetCreate(ctx, &root)) && OK(xuiSetRootWidget(ctx, root)) &&
		OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, 350, 200})) && OK(xuiWorkflowCreate(&f.model)));
	f.graph = xuiWorkflowGetGraph(f.model);
	xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = "a", .sType = "task", .sTitle = "a",
		.fX = 20, .fY = 30, .fW = 80, .fH = 60};
	REQUIRE(f.graph && OK(xuiFlowGraphAddNode(f.graph, &node, NULL)));
	node.sId = node.sTitle = "b";
	node.fX = 180;
	REQUIRE(OK(xuiFlowGraphAddNode(f.graph, &node, NULL)));
	xui_flow_port_desc_t port = {.iSize = sizeof(port), .sId = "out", .iDirection = XUI_FLOW_PORT_OUTPUT,
		.iKind = XUI_FLOW_PORT_CONTROL};
	REQUIRE(OK(xuiFlowGraphAddPort(f.graph, 0, &port, NULL)));
	port.sId = "in";
	port.iDirection = XUI_FLOW_PORT_INPUT;
	REQUIRE(OK(xuiFlowGraphAddPort(f.graph, 1, &port, NULL)));
	/* Keep the selection ID allocation large enough to fault after the edge has been inserted. */
	char edge_id[4096];
	memset(edge_id, 'e', sizeof(edge_id) - 1);
	edge_id[sizeof(edge_id) - 1] = 0;
	const xui_flow_edge_desc_t edge = {.iSize = sizeof(edge), .sId = edge_id, .iKind = XUI_FLOW_PORT_CONTROL,
		.sFromNode = "a", .sFromPort = "out", .sToNode = "b", .sToPort = "in"};
	REQUIRE(OK(xuiFlowGraphAddEdge(f.graph, &edge, NULL)));
	const xui_workflow_desc_t desc = {.iSize = sizeof(desc), .pWorkflow = f.model};
	REQUIRE(OK(xuiWidgetCreate(ctx, &sibling)) && OK(xuiWidgetAddChild(root, sibling)) &&
		OK(xuiWidgetSetRect(sibling, (xui_rect_t){0, 0, 16, 16})) && OK(xuiWidgetSetFocusable(sibling, 1)) &&
		OK(xuiWorkflowWidgetCreate(ctx, &f.workflow, &desc)) && OK(xuiWidgetAddChild(root, f.workflow)) &&
		OK(xuiWidgetSetRect(f.workflow, (xui_rect_t){0, 0, 350, 200})) && OK(xuiLayout(ctx)));
	f.canvas = xuiWorkflowWidgetGetCanvas(f.workflow);
	REQUIRE(f.canvas && OK(xuiSetFocusWidget(ctx, f.canvas)) && OK(xuiSetAccessibilityEventCallback(ctx, observe, &f)));

	for (int i = 0; i < 2; ++i) {
		f.edge = i != 0;
		f.item = f.edge ? edge_id : "a";
		REQUIRE(OK(xuiFlowGraphClearSelection(f.graph)) &&
			OK(f.edge ? xuiFlowGraphSelectEdge(f.graph, f.item, 1) : xuiFlowGraphSelectNode(f.graph, f.item, 1)) &&
			OK(xuiUpdate(ctx, 0)));
		const xui_accessible_node_t before = item_node(f.canvas, f.item);
		REQUIRE(before.iId && (before.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
		if (!i) {
			/* Publish both new focus states, but leave the input blur/focus queued until after Delete. */
			REQUIRE(OK(xuiSetFocusWidget(ctx, sibling)) && OK(xuiUpdate(ctx, 0)) &&
				OK(xuiSetFocusWidget(ctx, f.canvas)) && OK(xuiUpdate(ctx, 0)));
		}
		transition(ctx, &f, XUI_KEY_DELETE, 0, false, false);
		transition(ctx, &f, 'Z', XUI_MOD_CTRL, true, true);
		const xui_accessible_node_t restored = item_node(f.canvas, f.item);
		CHECK(restored.iId && restored.iId != before.iId && !memcmp(&restored.tBounds, &before.tBounds, sizeof(before.tBounds)),
			"Undo restores geometry with a fresh item identity");
		transition(ctx, &f, i ? 'Z' : 'Y', XUI_MOD_CTRL | (i ? XUI_MOD_SHIFT : 0), false, false);
		transition(ctx, &f, 'Z', XUI_MOD_CTRL, true, true);
	}

	const uint64_t previous = item_node(f.canvas, f.item).iId;
	f.events = f.order = 0;
	f.tracking = f.final_state = true;
	CHECK(key(ctx, XUI_KEY_DELETE, 0) && key(ctx, 'Z', XUI_MOD_CTRL), "dispatch Delete and Undo without an update");
	CHECK(!f.events && item_node(f.canvas, f.item).iId != previous && history_state(ctx, &f),
		"same-count round trip restores selected and focused edge under a new identity");
	CHECK(OK(xuiUpdate(ctx, 0)) && f.events == 3 && f.order == 123 && f.final_state,
		"same-count round trip publishes tree, selection and new focus once, in order");
	f.tracking = false;
	const uint64_t before_fault_delete = item_node(f.canvas, edge_id).iId;
	REQUIRE(before_fault_delete && OK(xuiFlowGraphClearSelection(f.graph)) && OK(xuiFlowGraphSelectEdge(f.graph, f.item, 1)) &&
		key(ctx, XUI_KEY_DELETE, 0) && OK(xuiFlowGraphSelectNode(f.graph, "b", 1)) &&
		OK(xuiFlowGraphMarkClean(f.graph)) && OK(xuiUpdate(ctx, 0)) &&
		OK(xuiSetAccessibilityEventCallback(ctx, count_canvas_events, &f)));
	CHECK(undo_under_budget(ctx, &f, edge_id, before_fault_delete, NULL),
		"rejected Undo preserves history and unrelated focus; successful retry publishes a fresh selected edge");
	CHECK(OK(xuiFlowGraphCommandRemoveEdge(f.graph, edge_id)) && OK(xuiFlowGraphUndo(f.graph)) &&
		xuiFlowGraphFindEdge(f.graph, edge_id) >= 0 && !xuiFlowGraphIsEdgeSelected(f.graph, edge_id) &&
		xuiFlowGraphIsNodeSelected(f.graph, "b"), "ordinary RemoveEdge Undo still restores the edge unselected");
	CHECK(OK(xuiFlowGraphCommandRemoveNode(f.graph, "b")) && OK(xuiFlowGraphUndo(f.graph)) &&
		xuiFlowGraphFindNode(f.graph, "b") >= 0 && !xuiFlowGraphIsNodeSelected(f.graph, "b") &&
		xuiFlowGraphFindEdge(f.graph, edge_id) >= 0 && !xuiFlowGraphIsEdgeSelected(f.graph, edge_id),
		"ordinary RemoveNode Undo still restores the node and incident edge unselected");

	const uint64_t before_mixed_delete = item_node(f.canvas, edge_id).iId;
	xui_flow_edge_desc_t dangling = edge;
	dangling.sId = "dangling";
	REQUIRE(before_mixed_delete && OK(xuiFlowGraphSelectNode(f.graph, "a", 1)) &&
		OK(xuiFlowGraphSelectEdge(f.graph, edge_id, 1)) && key(ctx, XUI_KEY_DELETE, 0) &&
		OK(xuiFlowGraphAddEdgePreserveInvalid(f.graph, &dangling, NULL)) && OK(xuiFlowGraphSelectNode(f.graph, "b", 1)) &&
		OK(xuiFlowGraphMarkClean(f.graph)) && OK(xuiUpdate(ctx, 0)));
	CHECK(undo_under_budget(ctx, &f, edge_id, before_mixed_delete, dangling.sId),
		"rejected mixed Undo preserves a pre-existing invalid edge; retry restores the selected node and edge");
	replacement = publish_reentry(ctx, &f);

done:
	if (ctx) CHECK(OK(xuiDestroyChecked(ctx)), "destroy context");
	if (replacement) CHECK(OK(xuiWorkflowDestroyChecked(replacement)), "destroy replacement Workflow");
	if (f.model) CHECK(OK(xuiWorkflowDestroyChecked(f.model)), "destroy Workflow");
	printf("Workflow keyboard history: %u/%u checks passed\n", checks - failures, checks);
	return failures ? 1 : 0;
}
