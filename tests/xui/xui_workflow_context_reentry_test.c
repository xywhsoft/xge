#include "xui.h"
#include "xui_test_proxy.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum change { KEEP, REPLACE, RELOAD };

typedef struct {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget widget, canvas;
	xui_workflow original, replacement;
	xvalue* saved;
	enum change next;
	int refs, holds, drops, calls, reentry_status;
	char last_node[32];
} fixture;

static int failures;
#define FAIL(c) do { ++failures; fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #c); } while (0)
#define CHECK(c) do { if (!(c)) FAIL(c); } while (0)
#define REQUIRE(c) do { if (!(c)) { FAIL(c); goto cleanup; } } while (0)

static bool hold(const void* raw)
{
	fixture* f = (fixture*)raw;
	enum change next = f->next;
	f->next = KEEP;
	++f->refs;
	++f->holds;
	if (next == REPLACE) f->reentry_status = xuiWorkflowWidgetSetWorkflow(f->widget, f->replacement, 0);
	if (next == RELOAD) f->reentry_status = xuiWorkflowLoadXValue(f->original, f->saved);
	return true;
}

static bool drop(const void* raw)
{
	fixture* f = (fixture*)raw;
	CHECK(f->refs > 0);
	--f->refs;
	++f->drops;
	return true;
}

static bool count(const void* raw, size_t* result) { *result = ((const fixture*)raw)->refs; return true; }
static bool trace(const void* raw, xrtownershipvisitor visitor, void* user)
{ (void)raw; (void)visitor; (void)user; return true; }

static int mark_node(xui_widget widget, const xui_flow_hit_t* hit, float x, float y, void* raw)
{
	(void)x;
	(void)y;
	fixture* f = raw;
	++f->calls;
	CHECK(widget == f->widget && f->refs == 2 && hit->iType == XUI_FLOW_HIT_NODE);
	xui_flow_graph graph = xuiWorkflowGetGraph(xuiWorkflowWidgetGetWorkflow(widget));
	xui_flow_node_info_t node = {.iSize = sizeof(node)};
	if (xuiFlowGraphGetNode(graph, hit->iNode, &node) != XUI_OK || !node.sId) return XUI_ERROR_INVALID_STATE;
	snprintf(f->last_node, sizeof(f->last_node), "%s", node.sId);
	int status = xuiFlowGraphSetNodePosition(graph, node.sId, node.fX + 1, node.fY);
	return status == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : status;
}

static int make_model(xui_workflow* model, const char* id)
{
	xui_workflow_node_type_desc_t type = {.iSize = sizeof(type), .sId = "task", .sTitle = "Task"};
	return xuiWorkflowCreate(model) == XUI_OK &&
		xuiWorkflowRegisterNodeType(*model, &type, NULL) == XUI_OK &&
		xuiWorkflowAddNode(*model, "task", id, NULL, 60, 80, NULL) == XUI_OK;
}

static int setup(fixture* f, enum change mode)
{
	static const xrtownershipops ops = {count, trace};
	const xui_callback_owner_t owner = {{f, &ops}, hold, drop};
	xui_widget root = NULL;
	xuiTestProxyInit(&f->proxy);
	if (!make_model(&f->original, "original") || !make_model(&f->replacement, "replacement") ||
	    xuiWorkflowToXValue(f->replacement, &f->saved) != XUI_OK) return 0;
	xui_workflow_desc_t desc = {.iSize = sizeof(desc), .pWorkflow = f->original, .bOwnWorkflow = mode == REPLACE};
	if (xuiCreate(&f->context) != XUI_OK || xuiSetProxy(f->context, &f->proxy.tProxy) != XUI_OK ||
	    xuiInputViewport(f->context, 500, 300) != XUI_OK || xuiWidgetCreate(f->context, &root) != XUI_OK ||
	    xuiSetRootWidget(f->context, root) != XUI_OK || xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) != XUI_OK ||
	    xuiWidgetSetRect(root, (xui_rect_t){0, 0, 500, 300}) != XUI_OK ||
	    xuiWorkflowWidgetCreate(f->context, &f->widget, &desc) != XUI_OK) return 0;
	if (desc.bOwnWorkflow) f->original = NULL;
	f->canvas = xuiWorkflowWidgetGetCanvas(f->widget);
	return f->canvas && xuiWidgetAddChild(root, f->widget) == XUI_OK &&
		xuiWidgetSetRect(f->widget, (xui_rect_t){8, 10, 450, 270}) == XUI_OK && xuiLayout(f->context) == XUI_OK &&
		xuiWorkflowWidgetSetContextMenuOwned(f->widget, mark_node, f, &owner) == XUI_OK &&
		xuiFlowGraphSelectNode(xuiFlowGraphWidgetGetGraph(f->canvas), "original", 1) == XUI_OK &&
		xuiSetFocusWidget(f->context, f->canvas) == XUI_OK && xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static int menu_key(fixture* f)
{
	return xuiInputKeyDown(f->context, XUI_KEY_CONTEXT_MENU, 0) == XUI_OK &&
		xuiInputKeyUp(f->context, XUI_KEY_CONTEXT_MENU, 0) == XUI_OK && xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static void run(enum change mode)
{
	fixture f = {0};
	xui_flow_node_info_t node = {.iSize = sizeof(node)};
	REQUIRE(setup(&f, mode) && f.refs == 1 && f.holds == 1 && f.drops == 0);
	uintptr_t graph_before = (uintptr_t)xuiFlowGraphWidgetGetGraph(f.canvas);
	f.next = mode;
	REQUIRE(menu_key(&f) && f.reentry_status == XUI_OK);
	xui_flow_graph graph = xuiFlowGraphWidgetGetGraph(f.canvas);
	REQUIRE(graph && ((uintptr_t)graph == graph_before) == (mode == RELOAD) &&
		xuiFlowGraphGetNode(graph, 0, &node) == XUI_OK && !strcmp(node.sId, "replacement"));
	printf("%s during Hold: stale callbacks=%d, target='%s', replacement x=%.0f\n",
		mode == REPLACE ? "replace model" : "reload in place", f.calls, f.last_node, node.fX);
	CHECK(f.calls == 0 && node.fX == 60 && f.refs == 1 && f.holds == 2 && f.drops == 1);
	int calls = f.calls;
	float x = node.fX;
	REQUIRE(xuiFlowGraphSelectNode(graph, "replacement", 1) == XUI_OK && menu_key(&f) &&
		xuiFlowGraphGetNode(graph, 0, &node) == XUI_OK);
	CHECK(f.calls == calls + 1 && !strcmp(f.last_node, "replacement") && node.fX == x + 1);
	CHECK(f.refs == 1 && f.holds == 3 && f.drops == 2);
cleanup:
	if (f.context) CHECK(xuiDestroyChecked(f.context) == XUI_OK);
	CHECK(f.refs == 0 && f.holds == f.drops);
	if (f.saved) xrtValueRelease(f.saved);
	if (f.original) xuiWorkflowDestroy(f.original);
	if (f.replacement) xuiWorkflowDestroy(f.replacement);
}

int main(void)
{
	run(REPLACE);
	run(RELOAD);
	printf("Workflow context reentry: %d failure(s)\n", failures);
	return failures != 0;
}
