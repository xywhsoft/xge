#include "xui.h"
#include "xui_test_proxy.h"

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
	if ( iFailed ) {
		return 1;
	}
	printf("xui_workflow_widget_test passed\n");
	return 0;
}
