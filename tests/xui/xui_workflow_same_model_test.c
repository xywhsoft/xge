#include "xui.h"
#include "xui_test_proxy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum { WARM_BINDS = 64 };

typedef struct {
	xui_widget canvas;
	unsigned tree_changes;
	unsigned selection_changes;
} access_log;

static void access_event(xui_context context, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	(void)context;
	access_log* log = user;
	if (widget != log->canvas) return;
	if (event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED) ++log->tree_changes;
	if (event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED) ++log->selection_changes;
}

static int make_model(xui_workflow* model, const char* title, float x, float y)
{
	const xui_workflow_node_type_desc_t type = {.iSize = sizeof(type), .sId = "task", .sTitle = title};
	return xuiWorkflowCreate(model) == XUI_OK &&
		xuiWorkflowRegisterNodeType(*model, &type, NULL) == XUI_OK &&
		xuiWorkflowAddNode(*model, "task", "task-id", NULL, x, y, NULL) == XUI_OK;
}

static int node_at(xui_flow_graph graph, float x, float y)
{
	xui_flow_node_info_t node = {.iSize = sizeof(node)};
	return xuiFlowGraphGetNode(graph, 0, &node) == XUI_OK && node.fX == x && node.fY == y;
}

static int begin_drag(xui_context context, xui_widget canvas, float x, float y)
{
	return xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK && xuiGetPointerCapture(context) == canvas &&
		xuiInputPointerMove(context, x + 20, y + 20, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK;
}

static int end_drag(xui_context context, float x, float y)
{
	return xuiInputPointerUp(context, x + 20, y + 20, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK && !xuiGetPointerCapture(context);
}

static int near(float a, float b) { return fabsf(a - b) < 0.01f; }

int main(void)
{
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	xui_widget root = NULL, widget = NULL;
	xui_workflow model = NULL, next = NULL, retained = NULL;
	access_log access = {0};
	int checks = 0, failures = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { \
	++failures; fprintf(stderr, "line %d: %s\n", __LINE__, #condition); } } while (0)
#define REQUIRE(condition) do { ++checks; if (!(condition)) { \
	++failures; fprintf(stderr, "line %d: %s\n", __LINE__, #condition); goto cleanup; } } while (0)

	xuiTestProxyInit(&proxy);
	REQUIRE(make_model(&model, "Original task", 64, 80) && make_model(&next, "Replacement task", 220, 150));
	const xui_workflow_desc_t desc = {.iSize = sizeof(desc), .pWorkflow = model};
	REQUIRE(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK &&
		xuiInputViewport(context, 500, 320) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK && xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiWidgetSetRect(root, (xui_rect_t){0, 0, 500, 320}) == XUI_OK &&
		xuiWorkflowWidgetCreate(context, &widget, &desc) == XUI_OK && xuiWidgetAddChild(root, widget) == XUI_OK &&
		xuiWidgetSetRect(widget, (xui_rect_t){12, 16, 460, 280}) == XUI_OK && xuiRenderPrepare(context) == XUI_OK);
	xui_widget canvas = access.canvas = xuiWorkflowWidgetGetCanvas(widget);
	xui_flow_graph graph = xuiWorkflowGetGraph(model);
	REQUIRE(canvas && graph && xuiFlowGraphWidgetGetGraph(canvas) == graph &&
		xuiSetAccessibilityEventCallback(context, access_event, &access) == XUI_OK);
	xui_accessible_node_t aroot = {.iSize = sizeof(aroot)}, before = {.iSize = sizeof(before)};
	REQUIRE(xuiWidgetGetAccessibleNodeCount(canvas) == 2 && xuiWidgetGetAccessibleNode(canvas, 0, &aroot) == XUI_OK &&
		xuiWidgetGetAccessibleNode(canvas, 1, &before) == XUI_OK && before.sName && !strcmp(before.sName, "Original task"));
	CHECK(aroot.iRole == XUI_ACCESSIBLE_ROLE_GROUP && before.iParentId == aroot.iId &&
		near(aroot.tBounds.fX, 12) && near(aroot.tBounds.fY, 16) && near(aroot.tBounds.fW, 460) && near(aroot.tBounds.fH, 280));
	REQUIRE(xuiWidgetPerformAccessibleAction(canvas, before.iId, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_OK &&
		xuiGetFocusWidget(context) == canvas);
	float x = before.tBounds.fX + 30, y = before.tBounds.fY + 20;
	REQUIRE(begin_drag(context, canvas, x, y) && node_at(graph, 84, 100) && !xuiFlowGraphCanUndo(graph));
	REQUIRE(xuiWorkflowWidgetSetWorkflow(widget, model, 0) == XUI_OK);
	int captured = xuiGetPointerCapture(context) == canvas;
	int preview = node_at(graph, 84, 100);
	CHECK(captured && preview && xuiGetFocusWidget(context) == canvas && xuiFlowGraphWidgetGetGraph(canvas) == graph);
	xui_accessible_node_t after = {.iSize = sizeof(after)};
	CHECK(xuiWidgetGetAccessibleNode(canvas, 1, &after) == XUI_OK && after.iId == before.iId &&
		(after.iState & (XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED)) ==
			(XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED) &&
		near(after.tBounds.fX, before.tBounds.fX + 20) && near(after.tBounds.fY, before.tBounds.fY + 20));
	REQUIRE(end_drag(context, x, y));
	int committed = node_at(graph, 84, 100) && xuiFlowGraphCanUndo(graph);
	printf("same model during drag: capture=%d, preview=%d, committed with undo=%d\n", captured, preview, committed);
	CHECK(committed && xuiFlowGraphUndo(graph) == XUI_OK && node_at(graph, 64, 80) && !xuiFlowGraphCanUndo(graph));

	for (int i = 0; i < 3; ++i)
		REQUIRE(xuiUpdate(context, 0.016f) == XUI_OK && xuiRenderPrepare(context) == XUI_OK);
	int destroyed_before = xuiTestProxyGetSurfaceDestroyCount(&proxy);
	int path_before = xuiTestProxyGetPathDrawCount(&proxy);
	int mesh_before = xuiTestProxyGetMeshDrawCount(&proxy);
	unsigned tree_before = access.tree_changes, selection_before = access.selection_changes;
	int dirty_binds = 0, damaged_binds = 0, completed = 0;
	const uint32_t dirty_mask = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	for (; completed < WARM_BINDS; ++completed) {
		uint32_t wrapper_before = xuiWidgetGetDirtyFlags(widget), canvas_before = xuiWidgetGetDirtyFlags(canvas);
		xui_rect_i_t damage;
		xuiClearDamage(context);
		if (xuiWorkflowWidgetSetWorkflow(widget, model, 0) != XUI_OK) break;
		if (((xuiWidgetGetDirtyFlags(widget) & ~wrapper_before) | (xuiWidgetGetDirtyFlags(canvas) & ~canvas_before)) & dirty_mask)
			++dirty_binds;
		if (xuiGetDamageRects(context, &damage, 1) > 0) ++damaged_binds;
		if (xuiUpdate(context, 0.016f) != XUI_OK || xuiRenderPrepare(context) != XUI_OK) break;
	}
	int destroyed = xuiTestProxyGetSurfaceDestroyCount(&proxy) - destroyed_before;
	int paths = xuiTestProxyGetPathDrawCount(&proxy) - path_before;
	int meshes = xuiTestProxyGetMeshDrawCount(&proxy) - mesh_before;
	unsigned trees = access.tree_changes - tree_before, selections = access.selection_changes - selection_before;
	printf("warm same-model binds: %d/%d, new dirty=%d, damaged=%d, surfaces destroyed=%d, path draws=%d, mesh draws=%d, tree=%u, selection=%u\n",
		completed, WARM_BINDS, dirty_binds, damaged_binds, destroyed, paths, meshes, trees, selections);
	CHECK(completed == WARM_BINDS && !dirty_binds && !damaged_binds && !destroyed && !paths && !meshes);
	CHECK(!trees && !selections);

	REQUIRE(node_at(graph, 64, 80) && begin_drag(context, canvas, x, y) && node_at(graph, 84, 100));
	REQUIRE(xuiWorkflowWidgetSetWorkflow(widget, next, 0) == XUI_OK);
	xui_flow_graph next_graph = xuiWorkflowGetGraph(next);
	CHECK(!xuiGetPointerCapture(context) && node_at(graph, 64, 80) && xuiGetFocusWidget(context) == canvas &&
		xuiWorkflowWidgetGetCanvas(widget) == canvas && xuiFlowGraphWidgetGetGraph(canvas) == next_graph);
	CHECK(end_drag(context, x, y) && node_at(next_graph, 220, 150) && !xuiFlowGraphCanUndo(next_graph));
	CHECK(xuiUpdate(context, 0.016f) == XUI_OK && xuiWidgetGetAccessibleNode(canvas, 1, &after) == XUI_OK &&
		after.sName && !strcmp(after.sName, "Replacement task") && !(after.iState & XUI_ACCESSIBLE_STATE_SELECTED) &&
		access.tree_changes > tree_before + trees);

	/* Changing ownership is not the no-op: a borrowed unique model must become promotable. */
	REQUIRE(xuiWorkflowWidgetGetWorkflowOwned(widget, &retained) == XUI_ERROR_INVALID_STATE && !retained);
	REQUIRE(xuiWorkflowWidgetSetWorkflow(widget, next, 1) == XUI_OK);
	next = NULL;
	REQUIRE(xuiWorkflowWidgetGetWorkflowOwned(widget, &retained) == XUI_OK && retained);
	CHECK(xuiWorkflowWidgetSetWorkflow(widget, retained, 2) == XUI_OK &&
		xuiFlowGraphWidgetGetGraph(canvas) == next_graph);

cleanup:
	if (context) CHECK(xuiDestroyChecked(context) == XUI_OK);
	if (retained) {
		CHECK(node_at(xuiWorkflowGetGraph(retained), 220, 150));
		CHECK(xuiWorkflowReleaseChecked(retained) == XUI_OK);
	}
	if (model) CHECK(xuiWorkflowDestroyChecked(model) == XUI_OK);
	if (next) CHECK(xuiWorkflowDestroyChecked(next) == XUI_OK);
	printf("Workflow same-model binding: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
