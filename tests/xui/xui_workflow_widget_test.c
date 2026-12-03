#include "xui.h"
#include "xui_test_proxy.h"
#include "xui_xrt_port.h"

#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_workflow_widget_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static void make_control_port(xui_flow_port_desc_t* pPort, const char* sId, int iDirection)
{
	memset(pPort, 0, sizeof(*pPort));
	pPort->iSize = sizeof(*pPort);
	pPort->sId = sId;
	pPort->sTitle = sId;
	pPort->iDirection = iDirection;
	pPort->iKind = XUI_FLOW_PORT_CONTROL;
}

typedef struct workflow_context_test_t {
	int iCount;
	int iType;
	int iNode;
	xui_widget pWidget;
} workflow_context_test_t;

static int workflow_context(xui_widget pWidget, const xui_flow_hit_t* pHit,
	float fX, float fY, void* pUser)
{
	workflow_context_test_t* pData = (workflow_context_test_t*)pUser;
	(void)fX;
	(void)fY;
	if ( pData != NULL && pHit != NULL ) {
		pData->iCount++;
		pData->iType = pHit->iType;
		pData->iNode = pHit->iNode;
		pData->pWidget = pWidget;
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static xui_draw_text_proc summary_draw_next;
static char summary_draw_text[256];

static int capture_summary_draw(xui_proxy proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if ( item && item->sText ) {
		size_t length = item->iTextSize < 0 ? strlen(item->sText) : (size_t)item->iTextSize;
		if ( length >= 2 && length < sizeof(summary_draw_text) && !memcmp(item->sText, "a=", 2) ) {
			memcpy(summary_draw_text, item->sText, length);
			summary_draw_text[length] = '\0';
		}
	}
	return summary_draw_next(proxy, draw, item, rect, color, flags);
}

static int check_summary(xui_context context, xui_flow_graph graph, const char* label, const char* expected)
{
	xui_flow_node_info_t node = {.iSize = sizeof(node)};
	summary_draw_text[0] = '\0';
	int render = xuiUpdate(context, 0.0f);
	if ( render == XUI_OK ) render = xuiRenderPrepare(context);
	const char* actual = xuiFlowGraphGetNode(graph, 0, &node) == XUI_OK ? node.sSummary : NULL;
	int stored_ok = actual && !strcmp(actual, expected);
	int draw_ok = render == XUI_OK && !strcmp(summary_draw_text, expected);
	size_t bytes = actual ? strlen(actual) : 0;
	printf("Workflow summary %s: stored=%s draw=%s bytes=%zu expected=%zu",
		label, stored_ok ? "ok" : "FAIL", draw_ok ? "ok" : "FAIL", bytes, strlen(expected));
	if ( actual && !stored_ok ) {
		size_t at = 0;
		while ( actual[at] && actual[at] == expected[at] ) ++at;
		printf(" first difference at byte %zu: 0x%02x vs 0x%02x", at,
			(unsigned)(unsigned char)actual[at], (unsigned)(unsigned char)expected[at]);
	}
	printf("\n");
	return !stored_ok || !draw_ok;
}

static int test_utf8_summaries(void)
{
	static const char emoji[] = "\xF0\x9F\x98\x80";
	static const char han[] = "\xE4\xB8\xAD";
	const char* ids[] = {"a", "b", "c", "d"};
	char a[100], b[94], c[64], expected[256];
	const char* stored;
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	xui_workflow workflow = NULL;
	xui_widget widget = NULL;
	xvalue* schema = NULL;
	xvalue* config = NULL;
	xvalue* readback = NULL;
	int iFailed = 0;

	xuiTestProxyInit(&proxy);
	summary_draw_next = proxy.tProxy.drawText;
	proxy.tProxy.drawText = capture_summary_draw;
	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK &&
		xuiInputViewport(context, 640, 360) == XUI_OK, "summary context");
	XUI_TEST_CHECK(xuiWorkflowCreate(&workflow) == XUI_OK &&
		xuiWorkflowConfigSchemaCreate(&schema) == XUI_OK, "summary model and schema");

	/* The four-byte glyph starts at byte 94 of a 95-byte field budget. */
	memset(a, 'A', 92);
	memcpy(a + 92, emoji, sizeof(emoji));
	const char* defaults[] = {a, "next", "", ""};
	for ( int i = 0; i < 4; ++i ) {
		xvalue* value = xuiXrtValueCreateText(defaults[i], strlen(defaults[i]));
		XUI_TEST_CHECK(value != NULL, "summary field default");
		xui_workflow_config_field_desc_t field = {.iSize = sizeof(field), .sId = ids[i],
			.sTitle = ids[i], .iKind = XUI_WORKFLOW_CONFIG_FIELD_STRING, .bHasDefault = 1, .pDefaultValue = value};
		int status = xuiWorkflowConfigSchemaAddField(schema, &field);
		xrtValueRelease(value);
		XUI_TEST_CHECK(status == XUI_OK, "summary field registration");
	}
	xui_workflow_node_type_desc_t type = {.iSize = sizeof(type), .sId = "summary", .sTitle = "Summary",
		.iVersion = 1, .pConfigSchema = schema};
	XUI_TEST_CHECK(xuiWorkflowRegisterNodeType(workflow, &type, NULL) == XUI_OK &&
		xuiWorkflowAddNode(workflow, "summary", "node", NULL, 64, 80, NULL) == XUI_OK, "add summary node");
	xui_workflow_desc_t desc = {.iSize = sizeof(desc), .pWorkflow = workflow};
	XUI_TEST_CHECK(xuiWorkflowWidgetCreate(context, &widget, &desc) == XUI_OK &&
		xuiWidgetSetRect(widget, (xui_rect_t){0, 0, 640, 360}) == XUI_OK &&
		xuiSetRootWidget(context, widget) == XUI_OK, "attach summary widget");
	xui_flow_graph graph = xuiFlowGraphWidgetGetGraph(xuiWorkflowWidgetGetCanvas(widget));
	snprintf(expected, sizeof(expected), "a=%.92s, b=next", a);
	iFailed |= check_summary(context, graph, "default field cutoff", expected);
	XUI_TEST_CHECK(xuiWorkflowGetNodeConfig(workflow, "node", &readback) == XUI_OK &&
		(stored = xuiXrtValueObjectGetText(readback, "a", 1)) != NULL && !strcmp(a, stored), "full default value retained");
	xrtValueRelease(readback);
	readback = NULL;

	/* Two 95-byte parts leave 61 bytes for the third, including its key. */
	memcpy(a + 89, emoji, sizeof(emoji));
	memset(b, 'B', 93);
	b[93] = '\0';
	memset(c, 'C', 57);
	memcpy(c + 57, han, sizeof(han));
	config = xrtValueObject();
	XUI_TEST_CHECK(config && xuiXrtValueObjectSetText(config, "a", 1, a, strlen(a), false) &&
		xuiXrtValueObjectSetText(config, "b", 1, b, strlen(b), false) &&
		xuiXrtValueObjectSetText(config, "c", 1, c, strlen(c), false) &&
		xuiXrtValueObjectSetText(config, "d", 1, "not shown", 9, false) &&
		xuiWorkflowSetNodeConfig(workflow, "node", config) == XUI_OK, "edit summary config");
	snprintf(expected, sizeof(expected), "a=%.93s, b=%.93s, c=%.57s", a, b, c);
	iFailed |= check_summary(context, graph, "edited total cutoff", expected);
	XUI_TEST_CHECK(xuiWorkflowGetNodeConfig(workflow, "node", &readback) == XUI_OK &&
		(stored = xuiXrtValueObjectGetText(readback, "c", 1)) != NULL && !strcmp(c, stored), "full edited value retained");

	memcpy(c + 56, han, sizeof(han));
	XUI_TEST_CHECK(xuiXrtValueObjectSetText(config, "c", 1, c, strlen(c), false) &&
		xuiWorkflowSetNodeConfigShared(workflow, "node", config) == XUI_OK, "edit shared summary config");
	snprintf(expected, sizeof(expected), "a=%.93s, b=%.93s, c=%.59s", a, b, c);
	iFailed |= check_summary(context, graph, "shared edit exact fit", expected);

	xrtValueRelease(config);
	config = xrtValueObject();
	XUI_TEST_CHECK(config && xuiXrtValueObjectSetText(config, "a", 1, "plain", 5, false) &&
		xuiXrtValueObjectSetText(config, "b", 1, "text", 4, false) &&
		xuiXrtValueObjectSetText(config, "c", 1, "short", 5, false) &&
		xuiWorkflowSetNodeConfig(workflow, "node", config) == XUI_OK, "edit short summary config");
	iFailed |= check_summary(context, graph, "short ASCII", "a=plain, b=text, c=short");

cleanup:
	if ( readback ) xrtValueRelease(readback);
	if ( config ) xrtValueRelease(config);
	if ( schema ) xrtValueRelease(schema);
	if ( context ) xuiDestroy(context);
	if ( workflow ) xuiWorkflowDestroy(workflow);
	return iFailed;
}

int main(void)
{
	xui_test_proxy_state_t tState;
	xui_context pContext;
	xui_widget_type pType;
	xui_widget pRoot;
	xui_widget pWidget;
	xui_widget pCanvas;
	xui_workflow pWorkflow;
	xui_workflow pOtherWorkflow;
	xui_flow_graph pGraphBeforeLoad;
	xvalue* pSavedWorkflow;
	xui_workflow_desc_t tDesc;
	xui_workflow_node_type_desc_t tType;
	xui_flow_port_desc_t tPort;
	xui_flow_node_info_t tNode;
	xui_surface pCache;
	workflow_context_test_t tContextMenu;
	int iFailed;
	int iRet;

	pContext = NULL;
	pRoot = NULL;
	pWidget = NULL;
	pWorkflow = NULL;
	pOtherWorkflow = NULL;
	pSavedWorkflow = NULL;
	iFailed = 0;
	memset(&tContextMenu, 0, sizeof(tContextMenu));
	tContextMenu.iType = XUI_FLOW_HIT_NONE;
	tContextMenu.iNode = -1;
	xuiTestProxyInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "context create");
	iRet = xuiSetProxy(pContext, &tState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 640.0f, 360.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	pType = xuiWorkflowGetType(pContext);
	XUI_TEST_CHECK(pType != NULL && strcmp(xuiWidgetTypeGetName(pType), "workflow") == 0, "workflow type register");
	XUI_TEST_CHECK(xuiWorkflowGetType(pContext) == pType, "workflow type reuse");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 640.0f, 360.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "root rect");
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");

	iRet = xuiWorkflowCreate(&pWorkflow);
	XUI_TEST_CHECK(iRet == XUI_OK && pWorkflow != NULL, "workflow create");
	make_control_port(&tPort, "out", XUI_FLOW_PORT_OUTPUT);
	memset(&tType, 0, sizeof(tType));
	tType.iSize = sizeof(tType);
	tType.sId = "start";
	tType.iVersion = 1;
	tType.sTitle = "Start";
	tType.sCategory = "Flow";
	tType.pOutputs = &tPort;
	tType.iOutputCount = 1;
	iRet = xuiWorkflowRegisterNodeType(pWorkflow, &tType, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "register node type");
	iRet = xuiWorkflowAddNode(pWorkflow, "start", "n_start", NULL, 64.0f, 80.0f, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "workflow add node");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pWorkflow = pWorkflow;
	tDesc.bOwnWorkflow = 0;
	tDesc.tGraph.iSize = sizeof(tDesc.tGraph);
	iRet = xuiWorkflowWidgetCreate(pContext, &pWidget, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pWidget != NULL, "workflow widget create");
	XUI_TEST_CHECK(xuiWorkflowWidgetGetWorkflow(pWidget) == pWorkflow, "workflow widget model");
	pCanvas = xuiWorkflowWidgetGetCanvas(pWidget);
	XUI_TEST_CHECK(pCanvas != NULL && xuiFlowGraphWidgetGetGraph(pCanvas) == xuiWorkflowGetGraph(pWorkflow), "workflow widget canvas graph");
	iRet = xuiWidgetSetRect(pWidget, (xui_rect_t){0.0f, 0.0f, 640.0f, 360.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "workflow widget rect");
	iRet = xuiWidgetAddChild(pRoot, pWidget);
	XUI_TEST_CHECK(iRet == XUI_OK, "workflow widget add");
	iRet = xuiWorkflowWidgetSetContextMenu(pWidget, workflow_context, &tContextMenu);
	XUI_TEST_CHECK(iRet == XUI_OK, "workflow context callback");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare");
	pCache = xuiWidgetGetCacheSurface(pCanvas, xuiWidgetGetStateId(pCanvas));
	XUI_TEST_CHECK(pCache != NULL && xuiTestSurfaceGetDrawCount(pCache) > 0, "workflow canvas render");
	iRet = xuiFlowGraphSelectNode(xuiWorkflowGetGraph(pWorkflow), "n_start", 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "workflow select context node");
	iRet = xuiSetFocusWidget(pContext, pCanvas);
	XUI_TEST_CHECK(iRet == XUI_OK, "workflow context focus");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_CONTEXT_MENU, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tContextMenu.iCount == 1,
		"workflow context forwarded");
	XUI_TEST_CHECK(tContextMenu.pWidget == pWidget &&
		tContextMenu.iType == XUI_FLOW_HIT_NODE && tContextMenu.iNode == 0,
		"workflow context uses wrapper and selected node");
	pGraphBeforeLoad = xuiWorkflowGetGraph(pWorkflow);
	iRet = xuiWorkflowToXValue(pWorkflow, &pSavedWorkflow);
	XUI_TEST_CHECK(iRet == XUI_OK && pSavedWorkflow != NULL, "serialize attached workflow");
	iRet = xuiWorkflowLoadXValue(pWorkflow, pSavedWorkflow);
	XUI_TEST_CHECK(iRet == XUI_OK, "reload attached workflow");
	XUI_TEST_CHECK(xuiWorkflowGetGraph(pWorkflow) == pGraphBeforeLoad &&
		xuiFlowGraphWidgetGetGraph(pCanvas) == pGraphBeforeLoad,
		"workflow load preserves attached graph handle");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiFlowGraphGetNodeCount(pGraphBeforeLoad) == 1,
		"attached canvas renders reloaded workflow");

	const char* arrReloadFailures[] = {
		"reload then release leaves replacement history untouched",
		"reload then escape preserves replacement position",
		"reload then update drops pointer capture"
	};
	for ( int iEnd = 0; iEnd < 3; ++iEnd ) {
		XUI_TEST_CHECK(xuiFlowGraphSetNodePosition(pGraphBeforeLoad, "n_start", 104.0f, 110.0f) == XUI_OK,
			"set different pre-reload node position");
		XUI_TEST_CHECK(xuiInputPointerDown(pContext, 134.0f, 130.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pCanvas,
			"workflow reload starts on a captured node drag");
		XUI_TEST_CHECK(xuiInputPointerMove(pContext, 154.0f, 150.0f, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiFlowGraphGetNode(pGraphBeforeLoad, 0, &tNode) == XUI_OK &&
			tNode.fX == 124.0f && tNode.fY == 130.0f, "pre-reload node drag preview moves existing node");
		XUI_TEST_CHECK(xuiWorkflowLoadXValue(pWorkflow, pSavedWorkflow) == XUI_OK &&
			xuiFlowGraphWidgetGetGraph(pCanvas) == pGraphBeforeLoad && xuiFlowGraphGetNode(pGraphBeforeLoad, 0, &tNode) == XUI_OK &&
			tNode.fX == 64.0f && tNode.fY == 80.0f && !xuiFlowGraphCanUndo(pGraphBeforeLoad),
			"reload replaces graph contents at the same handle with no history");
		if ( iEnd == 1 ) {
			XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0u) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
				xuiGetPointerCapture(pContext) == NULL, "escape after reload clears capture");
		} else if ( iEnd == 2 ) {
			XUI_TEST_CHECK(xuiUpdate(pContext, 0.016f) == XUI_OK, "idle update after reload");
			if ( xuiGetPointerCapture(pContext) != NULL ) {
				printf("%s: capture still held\n", arrReloadFailures[iEnd]);
				iFailed = 1;
			}
		}
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, 154.0f, 150.0f, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
			xuiFlowGraphGetNode(pGraphBeforeLoad, 0, &tNode) == XUI_OK, "pointer release after reload clears capture");
		if ( tNode.fX != 64.0f || tNode.fY != 80.0f || xuiFlowGraphCanUndo(pGraphBeforeLoad) ) {
			printf("%s: expected 64,80 and no undo, got %g,%g undo=%d\n", arrReloadFailures[iEnd],
				tNode.fX, tNode.fY, xuiFlowGraphCanUndo(pGraphBeforeLoad));
			iFailed = 1;
		}
	}

	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 20.0f, 20.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pCanvas &&
		xuiInputPointerMove(pContext, 130.0f, 130.0f, XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"marquee is active before workflow reload");
	XUI_TEST_CHECK(xuiWorkflowLoadXValue(pWorkflow, pSavedWorkflow) == XUI_OK && xuiFlowGraphGetSelectedNodeCount(pGraphBeforeLoad) == 0 &&
		xuiInputPointerUp(pContext, 130.0f, 130.0f, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "release stale workflow marquee");
	if ( xuiFlowGraphGetSelectedNodeCount(pGraphBeforeLoad) != 0 ) {
		printf("reload then marquee release leaves replacement selection untouched: selected=%d\n",
			xuiFlowGraphGetSelectedNodeCount(pGraphBeforeLoad));
		iFailed = 1;
	}
	XUI_TEST_CHECK(xuiWorkflowLoadXValue(pWorkflow, pSavedWorkflow) == XUI_OK, "reset fixture before fresh drag");
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 94.0f, 100.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pCanvas &&
		xuiInputPointerMove(pContext, 114.0f, 120.0f, XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiInputPointerUp(pContext, 114.0f, 120.0f, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCapture(pContext) == NULL && xuiFlowGraphGetNode(pGraphBeforeLoad, 0, &tNode) == XUI_OK &&
		tNode.fX == 84.0f && tNode.fY == 100.0f && xuiFlowGraphCanUndo(pGraphBeforeLoad), "fresh drag can edit replacement graph");
	xrtValueRelease(pSavedWorkflow);
	pSavedWorkflow = NULL;

	iRet = xuiWorkflowCreate(&pOtherWorkflow);
	XUI_TEST_CHECK(iRet == XUI_OK && pOtherWorkflow != NULL, "other workflow create");
	iRet = xuiWorkflowWidgetSetWorkflow(pWidget, pOtherWorkflow, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWorkflowWidgetGetWorkflow(pWidget) == pOtherWorkflow, "workflow widget set model");
	XUI_TEST_CHECK(xuiFlowGraphWidgetGetGraph(pCanvas) == xuiWorkflowGetGraph(pOtherWorkflow), "workflow canvas graph swapped");
	XUI_TEST_CHECK((xuiWidgetGetDirtyFlags(pWidget) & XUI_WIDGET_DIRTY_CACHE) != 0, "workflow widget cache dirty after model swap");

cleanup:
	if ( pSavedWorkflow != NULL ) {
		xrtValueRelease(pSavedWorkflow);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pWorkflow != NULL ) {
		xuiWorkflowDestroy(pWorkflow);
	}
	if ( pOtherWorkflow != NULL ) {
		xuiWorkflowDestroy(pOtherWorkflow);
	}
	if ( iFailed || test_utf8_summaries() ) {
		return 1;
	}
	printf("xui_workflow_widget_test passed\n");
	return 0;
}
