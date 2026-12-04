#include "xui_config.h"
#if XUI_ENABLE_FLOW_GRAPH
#include "xui_internal.h"
#include "xui_pointer_press_internal.h"
#include "xui_flow_graph_widget_internal.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XUI_FLOW_NODE_BUCKET_SIZE 256.0f
#define XUI_FLOW_GRID_ZOOM_BUCKET_SCALE 100.0f
#define XUI_FLOW_WHEEL_PAN_PIXELS 48.0f
#define XUI_FLOW_MIN_ZOOM 0.1f
#define XUI_FLOW_MAX_ZOOM 4.0f
#define XUI_FLOW_ACCESSIBLE_ROOT_ID UINT64_C(1)

#define XUI_FLOW_EXTRA_COLORS(X) \
	X(NODE_HOVER, "flowgraph.node.hover_color", XUI_COLOR_RGBA(238,247,255,255)) \
	X(NODE_RUNNING, "flowgraph.node.running_color", XUI_COLOR_RGBA(232,244,255,255)) \
	X(NODE_SUCCESS, "flowgraph.node.success_color", XUI_COLOR_RGBA(232,250,240,255)) \
	X(NODE_FAILED, "flowgraph.node.failed_color", XUI_COLOR_RGBA(255,238,238,255)) \
	X(NODE_WARNING, "flowgraph.node.warning_color", XUI_COLOR_RGBA(255,246,232,255)) \
	X(NODE_DIAGNOSTIC_BORDER, "flowgraph.node.diagnostic_border_color", XUI_COLOR_RGBA(214,72,72,240)) \
	X(NODE_DISABLED_BORDER, "flowgraph.node.disabled_border_color", XUI_COLOR_RGBA(140,150,164,120)) \
	X(NODE_DISABLED, "flowgraph.node.disabled_color", XUI_COLOR_RGBA(246,248,251,190)) \
	X(RUN_QUEUED, "flowgraph.run.queued_color", XUI_COLOR_RGBA(245,180,55,255)) \
	X(RUN_RUNNING, "flowgraph.run.running_color", XUI_COLOR_RGBA(42,134,230,255)) \
	X(RUN_SUCCESS, "flowgraph.run.success_color", XUI_COLOR_RGBA(30,160,95,255)) \
	X(RUN_FAILED, "flowgraph.run.failed_color", XUI_COLOR_RGBA(214,72,72,255)) \
	X(RUN_SKIPPED, "flowgraph.run.skipped_color", XUI_COLOR_RGBA(140,150,164,210)) \
	X(RUN_WARNING, "flowgraph.run.warning_color", XUI_COLOR_RGBA(225,140,36,255)) \
	X(BADGE, "flowgraph.badge.color", XUI_COLOR_RGBA(92,105,121,235)) \
	X(BADGE_TEXT, "flowgraph.badge.text_color", XUI_COLOR_RGBA(255,255,255,255)) \
	X(BADGE_SUCCESS, "flowgraph.badge.success_color", XUI_COLOR_RGBA(30,160,95,235)) \
	X(BADGE_FAILED, "flowgraph.badge.failed_color", XUI_COLOR_RGBA(214,72,72,235)) \
	X(BADGE_SKIPPED, "flowgraph.badge.skipped_color", XUI_COLOR_RGBA(130,140,154,220)) \
	X(BADGE_WARNING, "flowgraph.badge.warning_color", XUI_COLOR_RGBA(232,160,36,235)) \
	X(BADGE_WARNING_TEXT, "flowgraph.badge.warning_text_color", XUI_COLOR_RGBA(30,36,44,255)) \
	X(EDGE_ACTIVE, "flowgraph.edge.active_color", XUI_COLOR_RGBA(42,134,230,245)) \
	X(EDGE_TAKEN, "flowgraph.edge.taken_color", XUI_COLOR_RGBA(30,160,95,245)) \
	X(EDGE_SKIPPED, "flowgraph.edge.skipped_color", XUI_COLOR_RGBA(140,150,164,180)) \
	X(EDGE_INVALID, "flowgraph.edge.invalid_color", XUI_COLOR_RGBA(214,72,72,230)) \
	X(EDGE_HOVER, "flowgraph.edge.hover_color", XUI_COLOR_RGBA(18,102,208,255)) \
	X(CONNECTION_VALID, "flowgraph.connection.valid_color", XUI_COLOR_RGBA(30,160,95,230)) \
	X(CONNECTION_INVALID, "flowgraph.connection.invalid_color", XUI_COLOR_RGBA(214,72,72,210)) \
	X(MARQUEE, "flowgraph.selection.color", XUI_COLOR_RGBA(42,134,230,38)) \
	X(MARQUEE_BORDER, "flowgraph.selection.border_color", XUI_COLOR_RGBA(26,115,232,210)) \
	X(PORT_DISABLED, "flowgraph.port.disabled_color", XUI_COLOR_RGBA(140,150,164,180)) \
	X(PORT_HOVER, "flowgraph.port.hover_color", XUI_COLOR_RGBA(18,102,208,255)) \
	X(TEXT, "flowgraph.text.color", XUI_COLOR_RGBA(26,36,52,255)) \
	X(TEXT_DISABLED, "flowgraph.text.disabled_color", XUI_COLOR_RGBA(108,118,132,180)) \
	X(DIAGNOSTIC_BADGE, "flowgraph.diagnostic.badge_color", XUI_COLOR_RGBA(214,72,72,235)) \
	X(DIAGNOSTIC_TEXT, "flowgraph.diagnostic.text_color", XUI_COLOR_RGBA(255,255,255,255)) \
	X(SUMMARY, "flowgraph.text.summary_color", XUI_COLOR_RGBA(82,96,112,230))

enum {
#define XUI_FLOW_COLOR_ID(id, name, value) XUI_FLOW_COLOR_##id,
	XUI_FLOW_EXTRA_COLORS(XUI_FLOW_COLOR_ID)
#undef XUI_FLOW_COLOR_ID
	XUI_FLOW_COLOR_COUNT
};

static const struct { const char* sName; uint32_t iDefault; } g_xuiFlowExtraColors[] = {
#define XUI_FLOW_COLOR_ENTRY(id, name, value) {name, value},
	XUI_FLOW_EXTRA_COLORS(XUI_FLOW_COLOR_ENTRY)
#undef XUI_FLOW_COLOR_ENTRY
};


typedef struct xui_flow_graph_drag_node_t {
	char* sId;
	float fStartX;
	float fStartY;
} xui_flow_graph_drag_node_t;

typedef struct xui_flow_graph_grid_line_t {
	float fPos;
	int bVertical;
} xui_flow_graph_grid_line_t;

typedef struct xui_flow_graph_node_card_state_t {
	int iNode;
	int iDiagCount;
	uint32_t iFill;
	uint32_t iBorder;
	int bHasRunBadge;
	char sRunBadge[8];
	uint32_t iRunBadgeColor;
	uint32_t iRunBadgeTextColor;
} xui_flow_graph_node_card_state_t;

typedef struct xui_flow_graph_route_t {
	int iCount;
	float arrX[32];
	float arrY[32];
} xui_flow_graph_route_t;

typedef struct xui_flow_graph_visible_edge_t {
	int iEdge;
	xui_flow_graph_route_t tRoute;
} xui_flow_graph_visible_edge_t;

typedef struct xui_flow_graph_edge_layer_state_t {
	uint32_t iVisibleEdge;
	uint32_t iColor;
} xui_flow_graph_edge_layer_state_t;

typedef struct xui_flow_graph_node_bucket_t {
	xarray arrNodes;
} xui_flow_graph_node_bucket_t;

typedef struct xui_flow_graph_edge_bucket_t {
	xarray arrEdges;
} xui_flow_graph_edge_bucket_t;

typedef struct xui_flow_graph_accessible_item_t {
	uint64_t iId;
	uint64_t iLifetimeSerial;
	xbytesview tKey;
	bool bEdge;
} xui_flow_graph_accessible_item_t;

typedef struct xui_flow_graph_widget_data_t {
	xui_flow_graph pGraph;
	int bOwnGraph;
	int bGraphMutationActive;
	uint64_t iGraphBindingRevision;
	xui_flow_context_proc onContext;
	void* pContextUser;
	uint32_t iBackgroundColor;
	uint32_t iGridColor;
	uint32_t iNodeColor;
	uint32_t iSelectedNodeColor;
	uint32_t iNodeBorderColor;
	uint32_t iPortColor;
	uint32_t iEdgeColor;
	uint32_t iSelectedEdgeColor;
	uint32_t arrExtraColors[XUI_FLOW_COLOR_COUNT];
	uint32_t arrLastPaintColors[8];
	xui_flow_graph_widget_state_t tLastGraphState;
	xmap arrAccessibleKeys[2];
	xarray arrAccessibleItems;
	uint64_t iLastAccessibleId;
	uint64_t iAccessibleContentGeneration;
	uint64_t iAccessibleRemovalRevision;
	uint64_t iAccessibleFocusSerial;
	uint64_t iAccessibleFocusGeneration;
	bool bAccessibleFocusTracked;
	bool bAccessibleBindingChanged;
	int bDraggingNode;
	int bDraggingConnection;
	int bDraggingMarquee;
	xui_pointer_owner_t tPointerOwner;
	uint64_t iDragContentGeneration;
	xui_flow_graph_drag_node_t* arrDragNodes;
	int iDragNodeCount;
	char* sDragNodeId;
	char* sDragPortId;
	int iDragPortKind;
	int iDragPortDirection;
	uint32_t iMarqueeModifiers;
	float fDragStartX;
	float fDragStartY;
	float fDragCurrentX;
	float fDragCurrentY;
	int bDragConnectionValid;
	int iHoverType;
	int iHoverNode;
	int iHoverPort;
	int iHoverEdge;
	xarray arrNodeBuckets;
	xarray arrVisibleNodes;
	xarray arrNodeRects;
	uint32_t iNodeBucketRevision;
	xui_rect_t tNodeBucketContent;
	int iNodeBucketCols;
	int iNodeBucketRows;
	xarray arrEdgeBuckets;
	xarray arrVisibleEdges;
	uint32_t iEdgeBucketRevision;
	xui_rect_t tEdgeBucketContent;
	int iEdgeBucketCols;
	int iEdgeBucketRows;
	xarray arrGridLines;
	xui_rect_t tGridCacheContent;
	int iGridZoomBucket;
	float fGridPanX;
	float fGridPanY;
	float fGridStep;
	xarray arrNodeCardStates;
	uint32_t iNodeCardRevision;
	int iNodeCardHoverType;
	int iNodeCardHoverNode;
	int iNodeCardEnabled;
	xarray arrEdgeLayerStates;
	uint32_t iEdgeLayerRevision;
	xui_rect_t tEdgeLayerContent;
	int iEdgeLayerHoverType;
	int iEdgeLayerHoverEdge;
} xui_flow_graph_widget_data_t;

/* Typed native snapshot, retained through the callback's physical return.
 * Scalar arguments and caller-owned hit snapshots precede reentrant Hold. */
static int __xuiOwnedInvoke_xuiFlowGraphWidgetSetContextMenu(xui_widget widget,xui_flow_graph_widget_data_t* data,xui_flow_context_proc selected,void* user,const xui_flow_hit_t* pHit,float fX,float fY)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings)return selected(widget,pHit,fX,fY,user);
    xui_callback_snapshot_t snapshot={0};
    int status=xuiInternalCallbackSnapshotBeginReported(widget,&data->onContext,&user,&snapshot);
    if(status!=XUI_OK)return status;
    int value=selected(widget,pHit,fX,fY,user);
    status=value<0 ? value:XUI_OK;
    xerror* first=status!=XUI_OK ? xrtTakeError():NULL;
    int ended=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);
    return ended!=XUI_OK ? ended:value;
}


static int __xuiFlowGraphWidgetDescValid(const xui_flow_graph_desc_t* pDesc)
{
	return (pDesc == NULL) || (pDesc->iSize == 0u) || (pDesc->iSize >= sizeof(*pDesc));
}

static xui_flow_graph_widget_data_t* __xuiFlowGraphWidgetGetData(xui_widget pWidget)
{
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return NULL;
	}
	pType = xuiFlowGraphGetType(xuiWidgetGetContext(pWidget));
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_flow_graph_widget_data_t*)xuiWidgetGetTypeData(pWidget);
}

static void __xuiFlowGraphWidgetPointToLocal(xui_widget pWidget, float fX, float fY, float* pLocalX, float* pLocalY)
{
	xui_rect_t tWorld;

	tWorld = xuiWidgetGetWorldRect(pWidget);
	if ( pLocalX != NULL ) *pLocalX = fX - tWorld.fX;
	if ( pLocalY != NULL ) *pLocalY = fY - tWorld.fY;
}

static xui_rect_t __xuiFlowGraphWidgetVisibleContent(xui_widget pWidget, xui_rect_t tContent)
{
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	xui_rect_t tVisible = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
	tVisible.fX -= tWorld.fX;
	tVisible.fY -= tWorld.fY;
	return xuiInternalRectIntersect(tContent, tVisible);
}

static int __xuiFlowGraphWidgetEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser);
static int __xuiFlowGraphWidgetCancelDrag(xui_widget pWidget, xui_flow_graph_widget_data_t* pData);
static void __xuiFlowGraphWidgetPortCenter(xui_flow_graph pGraph, int iNode, int iPort, xui_rect_t tContent, float* pX, float* pY);
static void __xuiFlowGraphWidgetPortCenterInRect(xui_flow_graph pGraph, int iNode, int iPort, int iCount,
	xui_rect_t tNodeRect, float* pX, float* pY);
static int __xuiFlowGraphWidgetSelectOnly(xui_flow_graph pGraph, const char* sId, bool bEdge);

static int __xuiFlowGraphWidgetSetHover(xui_widget pWidget, xui_flow_graph_widget_data_t* pData, const xui_flow_hit_t* pHit)
{
	int iType;
	int iNode;
	int iPort;
	int iEdge;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iType = (pHit != NULL) ? pHit->iType : XUI_FLOW_HIT_NONE;
	iNode = (pHit != NULL) ? pHit->iNode : -1;
	iPort = (pHit != NULL) ? pHit->iPort : -1;
	iEdge = (pHit != NULL) ? pHit->iEdge : -1;
	if ( pData->iHoverType == iType && pData->iHoverNode == iNode && pData->iHoverPort == iPort && pData->iHoverEdge == iEdge ) {
		return XUI_OK;
	}
	pData->iHoverType = iType;
	pData->iHoverNode = iNode;
	pData->iHoverPort = iPort;
	pData->iHoverEdge = iEdge;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static uint32_t __xuiFlowGraphWidgetColor(uint32_t iColor, uint32_t iFallback)
{
	return (iColor != 0u) ? iColor : iFallback;
}

static int __xuiFlowGraphWidgetStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
{
	xui_style_property_t tProperty;
	int iRet;

	if ( pColor == NULL ) {
		return 0;
	}
	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR) ) {
		*pColor = tProperty.tValue.iColor;
		return 1;
	}
	return 0;
}

static void __xuiFlowGraphWidgetSaveColors(const xui_flow_graph_widget_data_t* pData, uint32_t arrColors[8])
{
	if ( (pData == NULL) || (arrColors == NULL) ) {
		return;
	}
	arrColors[0] = pData->iBackgroundColor;
	arrColors[1] = pData->iGridColor;
	arrColors[2] = pData->iNodeColor;
	arrColors[3] = pData->iSelectedNodeColor;
	arrColors[4] = pData->iNodeBorderColor;
	arrColors[5] = pData->iPortColor;
	arrColors[6] = pData->iEdgeColor;
	arrColors[7] = pData->iSelectedEdgeColor;
}

static void __xuiFlowGraphWidgetRestoreColors(xui_flow_graph_widget_data_t* pData, const uint32_t arrColors[8])
{
	if ( (pData == NULL) || (arrColors == NULL) ) {
		return;
	}
	pData->iBackgroundColor = arrColors[0];
	pData->iGridColor = arrColors[1];
	pData->iNodeColor = arrColors[2];
	pData->iSelectedNodeColor = arrColors[3];
	pData->iNodeBorderColor = arrColors[4];
	pData->iPortColor = arrColors[5];
	pData->iEdgeColor = arrColors[6];
	pData->iSelectedEdgeColor = arrColors[7];
}

static void __xuiFlowGraphWidgetApplyStyleColors(xui_widget pWidget, xui_flow_graph_widget_data_t* pData)
{
	if ( pData == NULL ) {
		return;
	}
	(void)__xuiFlowGraphWidgetStyleColor(pWidget, "flowgraph.background.color", &pData->iBackgroundColor);
	(void)__xuiFlowGraphWidgetStyleColor(pWidget, "flowgraph.grid.color", &pData->iGridColor);
	(void)__xuiFlowGraphWidgetStyleColor(pWidget, "flowgraph.node.color", &pData->iNodeColor);
	(void)__xuiFlowGraphWidgetStyleColor(pWidget, "flowgraph.node.selected_color", &pData->iSelectedNodeColor);
	(void)__xuiFlowGraphWidgetStyleColor(pWidget, "flowgraph.node.border_color", &pData->iNodeBorderColor);
	(void)__xuiFlowGraphWidgetStyleColor(pWidget, "flowgraph.port.color", &pData->iPortColor);
	(void)__xuiFlowGraphWidgetStyleColor(pWidget, "flowgraph.edge.color", &pData->iEdgeColor);
	(void)__xuiFlowGraphWidgetStyleColor(pWidget, "flowgraph.edge.selected_color", &pData->iSelectedEdgeColor);
}

static uint32_t __xuiFlowGraphWidgetNodeRunColor(const xui_flow_graph_widget_data_t* pData, int iRunState, uint32_t iFallback)
{
	switch ( iRunState ) {
	case XUI_WORKFLOW_NODE_RUN_QUEUED: return pData->arrExtraColors[XUI_FLOW_COLOR_RUN_QUEUED];
	case XUI_WORKFLOW_NODE_RUN_RUNNING: return pData->arrExtraColors[XUI_FLOW_COLOR_RUN_RUNNING];
	case XUI_WORKFLOW_NODE_RUN_SUCCESS: return pData->arrExtraColors[XUI_FLOW_COLOR_RUN_SUCCESS];
	case XUI_WORKFLOW_NODE_RUN_FAILED: return pData->arrExtraColors[XUI_FLOW_COLOR_RUN_FAILED];
	case XUI_WORKFLOW_NODE_RUN_SKIPPED: return pData->arrExtraColors[XUI_FLOW_COLOR_RUN_SKIPPED];
	case XUI_WORKFLOW_NODE_RUN_WARNING: return pData->arrExtraColors[XUI_FLOW_COLOR_RUN_WARNING];
	default: return iFallback;
	}
}

static uint32_t __xuiFlowGraphWidgetEdgeRunColor(const xui_flow_graph_widget_data_t* pData, int iRunState, uint32_t iFallback)
{
	switch ( iRunState ) {
	case XUI_WORKFLOW_EDGE_RUN_ACTIVE: return pData->arrExtraColors[XUI_FLOW_COLOR_EDGE_ACTIVE];
	case XUI_WORKFLOW_EDGE_RUN_TAKEN: return pData->arrExtraColors[XUI_FLOW_COLOR_EDGE_TAKEN];
	case XUI_WORKFLOW_EDGE_RUN_SKIPPED: return pData->arrExtraColors[XUI_FLOW_COLOR_EDGE_SKIPPED];
	case XUI_WORKFLOW_EDGE_RUN_INVALID: return pData->arrExtraColors[XUI_FLOW_COLOR_EDGE_INVALID];
	default: return iFallback;
	}
}

static char* __xuiFlowGraphWidgetCopyString(const char* sText)
{
	return xuiInternalStringDuplicateNullable(sText);
}

static int __xuiFlowGraphWidgetRectNear(xui_rect_t tA, xui_rect_t tB)
{
	return (tA.fX == tB.fX) && (tA.fY == tB.fY) &&
	       (tA.fW == tB.fW) && (tA.fH == tB.fH);
}

static void __xuiFlowGraphWidgetClearNodeBuckets(xui_flow_graph_widget_data_t* pData)
{
	xui_flow_graph_node_bucket_t* pBucket;
	uint32_t i;

	if ( pData == NULL ) {
		return;
	}
	for ( i = 1u; i <= pData->arrNodeBuckets.Count; ++i ) {
		pBucket = (xui_flow_graph_node_bucket_t*)xuiXrtArrayGet(&pData->arrNodeBuckets, i);
		xrtArrayUnit(&pBucket->arrNodes);
	}
	xrtArrayUnit(&pData->arrNodeBuckets);
	xuiXrtArrayInit(&pData->arrNodeBuckets, sizeof(xui_flow_graph_node_bucket_t));
	xrtArrayUnit(&pData->arrVisibleNodes);
	xuiXrtArrayInit(&pData->arrVisibleNodes, sizeof(int));
	xrtArrayUnit(&pData->arrNodeRects);
	xuiXrtArrayInit(&pData->arrNodeRects, sizeof(xui_rect_t));
	pData->iNodeBucketRevision = 0u;
	pData->iNodeBucketCols = 0;
	pData->iNodeBucketRows = 0;
	memset(&pData->tNodeBucketContent, 0, sizeof(pData->tNodeBucketContent));
}

static void __xuiFlowGraphWidgetClearEdgeBuckets(xui_flow_graph_widget_data_t* pData)
{
	xui_flow_graph_edge_bucket_t* pBucket;
	uint32_t i;

	if ( pData == NULL ) {
		return;
	}
	for ( i = 1u; i <= pData->arrEdgeBuckets.Count; ++i ) {
		pBucket = (xui_flow_graph_edge_bucket_t*)xuiXrtArrayGet(&pData->arrEdgeBuckets, i);
		xrtArrayUnit(&pBucket->arrEdges);
	}
	xrtArrayUnit(&pData->arrEdgeBuckets);
	xuiXrtArrayInit(&pData->arrEdgeBuckets, sizeof(xui_flow_graph_edge_bucket_t));
	xrtArrayUnit(&pData->arrVisibleEdges);
	xuiXrtArrayInit(&pData->arrVisibleEdges, sizeof(xui_flow_graph_visible_edge_t));
	pData->iEdgeBucketRevision = 0u;
	pData->iEdgeBucketCols = 0;
	pData->iEdgeBucketRows = 0;
	memset(&pData->tEdgeBucketContent, 0, sizeof(pData->tEdgeBucketContent));
}

static void __xuiFlowGraphWidgetClearGridCache(xui_flow_graph_widget_data_t* pData)
{
	if ( pData == NULL ) {
		return;
	}
	xrtArrayUnit(&pData->arrGridLines);
	xuiXrtArrayInit(&pData->arrGridLines, sizeof(xui_flow_graph_grid_line_t));
	pData->iGridZoomBucket = 0;
	pData->fGridPanX = 0.0f;
	pData->fGridPanY = 0.0f;
	pData->fGridStep = 0.0f;
	memset(&pData->tGridCacheContent, 0, sizeof(pData->tGridCacheContent));
}

static void __xuiFlowGraphWidgetClearNodeCardStates(xui_flow_graph_widget_data_t* pData)
{
	if ( pData == NULL ) {
		return;
	}
	xrtArrayUnit(&pData->arrNodeCardStates);
	xuiXrtArrayInit(&pData->arrNodeCardStates, sizeof(xui_flow_graph_node_card_state_t));
	pData->iNodeCardRevision = 0u;
	pData->iNodeCardHoverType = XUI_FLOW_HIT_NONE;
	pData->iNodeCardHoverNode = -1;
	pData->iNodeCardEnabled = 0;
}

static void __xuiFlowGraphWidgetClearEdgeLayerStates(xui_flow_graph_widget_data_t* pData)
{
	if ( pData == NULL ) {
		return;
	}
	xrtArrayUnit(&pData->arrEdgeLayerStates);
	xuiXrtArrayInit(&pData->arrEdgeLayerStates, sizeof(xui_flow_graph_edge_layer_state_t));
	pData->iEdgeLayerRevision = 0u;
	pData->iEdgeLayerHoverType = XUI_FLOW_HIT_NONE;
	pData->iEdgeLayerHoverEdge = -1;
	memset(&pData->tEdgeLayerContent, 0, sizeof(pData->tEdgeLayerContent));
}

static int __xuiFlowGraphWidgetAppendInt(xarray* pArray, int iValue)
{
	int* pItem;
	uint32_t iPos;

	if ( pArray == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iPos = xuiXrtArrayAppendSpace(pArray, 1u);
	if ( iPos == 0u ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pItem = (int*)xuiXrtArrayGet(pArray, iPos);
	*pItem = iValue;
	return XUI_OK;
}

static int __xuiFlowGraphWidgetAppendGridLine(xarray* pArray, float fPos, int bVertical)
{
	xui_flow_graph_grid_line_t* pLine;
	uint32_t iPos;

	if ( pArray == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iPos = xuiXrtArrayAppendSpace(pArray, 1u);
	if ( iPos == 0u ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pLine = (xui_flow_graph_grid_line_t*)xuiXrtArrayGet(pArray, iPos);
	pLine->fPos = fPos;
	pLine->bVertical = bVertical ? 1 : 0;
	return XUI_OK;
}

static xui_rect_t __xuiFlowGraphWidgetInflateRect(xui_rect_t tRect, float fAmount)
{
	tRect.fX -= fAmount;
	tRect.fY -= fAmount;
	tRect.fW += fAmount * 2.0f;
	tRect.fH += fAmount * 2.0f;
	return tRect;
}

static void __xuiFlowGraphWidgetClearDrag(xui_flow_graph_widget_data_t* pData)
{
	int i;

	if ( pData == NULL ) {
		return;
	}
	if ( pData->arrDragNodes != NULL ) {
		for ( i = 0; i < pData->iDragNodeCount; ++i ) {
			xrtFree(pData->arrDragNodes[i].sId);
		}
		xrtFree(pData->arrDragNodes);
	}
	pData->arrDragNodes = NULL;
	pData->iDragNodeCount = 0;
	xrtFree(pData->sDragNodeId);
	xrtFree(pData->sDragPortId);
	pData->sDragNodeId = NULL;
	pData->sDragPortId = NULL;
	pData->bDraggingNode = 0;
	pData->bDraggingConnection = 0;
	pData->bDraggingMarquee = 0;
	pData->iDragPortKind = 0;
	pData->iDragPortDirection = 0;
	pData->iMarqueeModifiers = 0u;
	pData->fDragStartX = 0.0f;
	pData->fDragStartY = 0.0f;
	pData->fDragCurrentX = 0.0f;
	pData->fDragCurrentY = 0.0f;
	pData->bDragConnectionValid = 0;
}

static int __xuiFlowGraphWidgetDragReplaced(const xui_flow_graph_widget_data_t* pData, bool* pReplaced)
{
	uint64_t iGeneration;
	int iRet = xuiInternalFlowGraphGetContentGeneration(pData->pGraph, &iGeneration);
	*pReplaced = iRet == XUI_OK && iGeneration != pData->iDragContentGeneration;
	return iRet;
}

static int __xuiFlowGraphWidgetRestoreDraggedNodes(xui_flow_graph_widget_data_t* pData)
{
	int i;
	int iRet;
	int iFirstError;
	bool bReplaced;

	if ( (pData == NULL) || !pData->bDraggingNode || (pData->pGraph == NULL) ) {
		return XUI_OK;
	}
	iRet = __xuiFlowGraphWidgetDragReplaced(pData, &bReplaced);
	if ( iRet != XUI_OK || bReplaced ) return iRet;
	iFirstError = XUI_OK;
	for ( i = 0; i < pData->iDragNodeCount; ++i ) {
		if ( pData->arrDragNodes == NULL || pData->arrDragNodes[i].sId == NULL ||
		     xuiFlowGraphFindNode(pData->pGraph, pData->arrDragNodes[i].sId) < 0 ) {
			continue;
		}
		iRet = xuiFlowGraphSetNodePosition(pData->pGraph, pData->arrDragNodes[i].sId,
			pData->arrDragNodes[i].fStartX, pData->arrDragNodes[i].fStartY);
		if ( iFirstError == XUI_OK && iRet != XUI_OK ) {
			iFirstError = iRet;
		}
	}
	return iFirstError;
}

static int __xuiFlowGraphWidgetZoomBucket(float fZoom)
{
	if ( fZoom <= 0.001f ) {
		fZoom = 0.001f;
	}
	return (int)floorf(fZoom * XUI_FLOW_GRID_ZOOM_BUCKET_SCALE + 0.5f);
}

static int __xuiFlowGraphWidgetRebuildGridCache(xui_flow_graph_widget_data_t* pData, xui_rect_t tRect, const xui_flow_viewport_t* pViewport)
{
	float fStep;
	float fStartX;
	float fStartY;
	float fX;
	float fY;
	int iZoomBucket;
	int iRet;

	if ( (pData == NULL) || (pViewport == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	iZoomBucket = __xuiFlowGraphWidgetZoomBucket(pViewport->fZoom);
	fStep = 32.0f * ((pViewport->fZoom > 0.0f) ? pViewport->fZoom : 1.0f);
	if ( fStep < 8.0f ) {
		fStep = 8.0f;
	}
	fStartX = tRect.fX + fmodf(pViewport->fPanX * pViewport->fZoom, fStep);
	fStartY = tRect.fY + fmodf(pViewport->fPanY * pViewport->fZoom, fStep);
	while ( fStartX > tRect.fX ) fStartX -= fStep;
	while ( fStartY > tRect.fY ) fStartY -= fStep;
	if ( pData->iGridZoomBucket == iZoomBucket &&
	     __xuiFlowGraphWidgetRectNear(pData->tGridCacheContent, tRect) &&
	     fabsf(pData->fGridPanX - fStartX) < 0.01f &&
	     fabsf(pData->fGridPanY - fStartY) < 0.01f &&
	     fabsf(pData->fGridStep - fStep) < 0.01f &&
	     pData->arrGridLines.Count > 0u ) {
		return XUI_OK;
	}
	__xuiFlowGraphWidgetClearGridCache(pData);
	pData->iGridZoomBucket = iZoomBucket;
	pData->tGridCacheContent = tRect;
	pData->fGridPanX = fStartX;
	pData->fGridPanY = fStartY;
	pData->fGridStep = fStep;
	for ( fX = fStartX; fX < tRect.fX + tRect.fW; fX += fStep ) {
		iRet = __xuiFlowGraphWidgetAppendGridLine(&pData->arrGridLines, fX, 1);
		if ( iRet != XUI_OK ) {
			__xuiFlowGraphWidgetClearGridCache(pData);
			return iRet;
		}
	}
	for ( fY = fStartY; fY < tRect.fY + tRect.fH; fY += fStep ) {
		iRet = __xuiFlowGraphWidgetAppendGridLine(&pData->arrGridLines, fY, 0);
		if ( iRet != XUI_OK ) {
			__xuiFlowGraphWidgetClearGridCache(pData);
			return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiFlowGraphWidgetDrawGrid(xui_proxy pProxy, xui_draw_context pDraw, xui_flow_graph_widget_data_t* pData, xui_rect_t tRect, const xui_flow_viewport_t* pViewport, uint32_t iColor)
{
	xui_flow_graph_grid_line_t* pLine;
	uint32_t i;
	int iRet;

	if ( (pProxy->drawRectFill == NULL) || (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	iRet = __xuiFlowGraphWidgetRebuildGridCache(pData, tRect, pViewport);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 1u; i <= pData->arrGridLines.Count; ++i ) {
		pLine = (xui_flow_graph_grid_line_t*)xuiXrtArrayGet(&pData->arrGridLines, i);
		if ( pLine->bVertical ) {
			iRet = pProxy->drawRectFill(pProxy, pDraw, (xui_rect_t){pLine->fPos, tRect.fY, 1.0f, tRect.fH}, iColor);
		} else {
			iRet = pProxy->drawRectFill(pProxy, pDraw, (xui_rect_t){tRect.fX, pLine->fPos, tRect.fW, 1.0f}, iColor);
		}
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static xui_rect_t __xuiFlowGraphWidgetNodeRect(xui_flow_graph pGraph, const xui_flow_node_info_t* pNode, xui_rect_t tContent)
{
	xui_rect_t tRect;
	float fX;
	float fY;

	memset(&tRect, 0, sizeof(tRect));
	if ( xuiFlowGraphWorldToScreen(pGraph, pNode->fX, pNode->fY, &fX, &fY) != XUI_OK ) {
		tRect.fX = INT_MIN / 4;
		tRect.fY = INT_MIN / 4;
		return tRect;
	}
	tRect.fX = tContent.fX + fX;
	tRect.fY = tContent.fY + fY;
	tRect.fW = pNode->fW;
	tRect.fH = pNode->fH;
	if ( tRect.fW <= 0.0f ) tRect.fW = 160.0f;
	if ( tRect.fH <= 0.0f ) tRect.fH = 88.0f;
	return tRect;
}

static int __xuiFlowGraphWidgetPointInRect(xui_rect_t tRect, float fX, float fY)
{
	return (fX >= tRect.fX) && (fY >= tRect.fY) && (fX <= tRect.fX + tRect.fW) && (fY <= tRect.fY + tRect.fH);
}

static xui_rect_t __xuiFlowGraphWidgetRectFromPoints(float fX0, float fY0, float fX1, float fY1)
{
	xui_rect_t tRect;

	tRect.fX = (fX0 < fX1) ? fX0 : fX1;
	tRect.fY = (fY0 < fY1) ? fY0 : fY1;
	tRect.fW = fabsf(fX1 - fX0);
	tRect.fH = fabsf(fY1 - fY0);
	return tRect;
}

static int __xuiFlowGraphWidgetRouteStyle(int iRouteStyle)
{
	if ( iRouteStyle == XUI_FLOW_ROUTE_STRAIGHT || iRouteStyle == XUI_FLOW_ROUTE_ORTHOGONAL || iRouteStyle == XUI_FLOW_ROUTE_BEZIER ) {
		return iRouteStyle;
	}
	return XUI_FLOW_ROUTE_ORTHOGONAL;
}

static void __xuiFlowGraphWidgetRouteAppend(xui_flow_graph_route_t* pRoute, float fX, float fY)
{
	int iLast;

	if ( (pRoute == NULL) || (pRoute->iCount >= (int)(sizeof(pRoute->arrX) / sizeof(pRoute->arrX[0]))) ) {
		return;
	}
	iLast = pRoute->iCount - 1;
	if ( iLast >= 0 && fabsf(pRoute->arrX[iLast] - fX) < 0.01f && fabsf(pRoute->arrY[iLast] - fY) < 0.01f ) {
		return;
	}
	pRoute->arrX[pRoute->iCount] = fX;
	pRoute->arrY[pRoute->iCount] = fY;
	pRoute->iCount++;
}

static float __xuiFlowGraphWidgetRouteDefaultOffset(float fOffset)
{
	return (fabsf(fOffset) > 0.001f) ? fabsf(fOffset) : 32.0f;
}

static void __xuiFlowGraphWidgetBuildRoute(xui_flow_graph_route_t* pRoute, float fX0, float fY0, float fX1, float fY1, int iRouteStyle, float fRouteBias, float fSourceOffset, float fTargetOffset)
{
	float fDir;
	float fMidX;
	float fDeltaX;
	float fT;
	float fU;
	float fCX0;
	float fCX1;
	float fX;
	float fY;
	int i;

	if ( pRoute == NULL ) {
		return;
	}
	memset(pRoute, 0, sizeof(*pRoute));
	iRouteStyle = __xuiFlowGraphWidgetRouteStyle(iRouteStyle);
	if ( iRouteStyle == XUI_FLOW_ROUTE_STRAIGHT ) {
		__xuiFlowGraphWidgetRouteAppend(pRoute, fX0, fY0);
		__xuiFlowGraphWidgetRouteAppend(pRoute, fX1, fY1);
		return;
	}
	fDir = (fX1 >= fX0) ? 1.0f : -1.0f;
	fSourceOffset = __xuiFlowGraphWidgetRouteDefaultOffset(fSourceOffset);
	fTargetOffset = __xuiFlowGraphWidgetRouteDefaultOffset(fTargetOffset);
	if ( fRouteBias <= 0.001f ) fRouteBias = 0.5f;
	if ( fRouteBias > 0.999f ) fRouteBias = 0.999f;
	if ( iRouteStyle == XUI_FLOW_ROUTE_BEZIER ) {
		fCX0 = fX0 + fDir * fSourceOffset;
		fCX1 = fX1 - fDir * fTargetOffset;
		for ( i = 0; i <= 24; ++i ) {
			fT = (float)i / 24.0f;
			fU = 1.0f - fT;
			fX = fU * fU * fU * fX0 + 3.0f * fU * fU * fT * fCX0 + 3.0f * fU * fT * fT * fCX1 + fT * fT * fT * fX1;
			fY = fU * fU * fU * fY0 + 3.0f * fU * fU * fT * fY0 + 3.0f * fU * fT * fT * fY1 + fT * fT * fT * fY1;
			__xuiFlowGraphWidgetRouteAppend(pRoute, fX, fY);
		}
		return;
	}
	fDeltaX = fX1 - fX0;
	if ( fabsf(fDeltaX) >= (fSourceOffset + fTargetOffset + 8.0f) ) {
		fMidX = fX0 + fDeltaX * fRouteBias;
	} else {
		fMidX = fX0 + fDir * fSourceOffset;
	}
	__xuiFlowGraphWidgetRouteAppend(pRoute, fX0, fY0);
	__xuiFlowGraphWidgetRouteAppend(pRoute, fMidX, fY0);
	__xuiFlowGraphWidgetRouteAppend(pRoute, fMidX, fY1);
	__xuiFlowGraphWidgetRouteAppend(pRoute, fX1, fY1);
}

static xui_rect_t __xuiFlowGraphWidgetRouteBounds(const xui_flow_graph_route_t* pRoute)
{
	xui_rect_t tRect;
	float fMinX;
	float fMinY;
	float fMaxX;
	float fMaxY;
	int i;

	memset(&tRect, 0, sizeof(tRect));
	if ( (pRoute == NULL) || (pRoute->iCount <= 0) ) {
		return tRect;
	}
	fMinX = pRoute->arrX[0];
	fMaxX = pRoute->arrX[0];
	fMinY = pRoute->arrY[0];
	fMaxY = pRoute->arrY[0];
	for ( i = 1; i < pRoute->iCount; ++i ) {
		if ( pRoute->arrX[i] < fMinX ) fMinX = pRoute->arrX[i];
		if ( pRoute->arrX[i] > fMaxX ) fMaxX = pRoute->arrX[i];
		if ( pRoute->arrY[i] < fMinY ) fMinY = pRoute->arrY[i];
		if ( pRoute->arrY[i] > fMaxY ) fMaxY = pRoute->arrY[i];
	}
	tRect.fX = fMinX;
	tRect.fY = fMinY;
	tRect.fW = fMaxX - fMinX;
	tRect.fH = fMaxY - fMinY;
	return tRect;
}

static int __xuiFlowGraphWidgetRectsIntersect(xui_rect_t tA, xui_rect_t tB)
{
	return (tA.fX <= tB.fX + tB.fW) && (tA.fX + tA.fW >= tB.fX) &&
	       (tA.fY <= tB.fY + tB.fH) && (tA.fY + tA.fH >= tB.fY);
}

static int __xuiFlowGraphWidgetClampInt(int iValue, int iMin, int iMax)
{
	if ( iValue < iMin ) return iMin;
	if ( iValue > iMax ) return iMax;
	return iValue;
}

static int __xuiFlowGraphWidgetBucketIndex(const xui_flow_graph_widget_data_t* pData, float fX, float fY)
{
	int iCol;
	int iRow;

	if ( (pData == NULL) || (pData->iNodeBucketCols <= 0) || (pData->iNodeBucketRows <= 0) ) {
		return -1;
	}
	iCol = (int)floorf((fX - pData->tNodeBucketContent.fX) / XUI_FLOW_NODE_BUCKET_SIZE);
	iRow = (int)floorf((fY - pData->tNodeBucketContent.fY) / XUI_FLOW_NODE_BUCKET_SIZE);
	iCol = __xuiFlowGraphWidgetClampInt(iCol, 0, pData->iNodeBucketCols - 1);
	iRow = __xuiFlowGraphWidgetClampInt(iRow, 0, pData->iNodeBucketRows - 1);
	return iRow * pData->iNodeBucketCols + iCol;
}

static int __xuiFlowGraphWidgetEdgeBucketIndex(const xui_flow_graph_widget_data_t* pData, float fX, float fY)
{
	int iCol;
	int iRow;

	if ( (pData == NULL) || (pData->iEdgeBucketCols <= 0) || (pData->iEdgeBucketRows <= 0) ) {
		return -1;
	}
	iCol = (int)floorf((fX - pData->tEdgeBucketContent.fX) / XUI_FLOW_NODE_BUCKET_SIZE);
	iRow = (int)floorf((fY - pData->tEdgeBucketContent.fY) / XUI_FLOW_NODE_BUCKET_SIZE);
	iCol = __xuiFlowGraphWidgetClampInt(iCol, 0, pData->iEdgeBucketCols - 1);
	iRow = __xuiFlowGraphWidgetClampInt(iRow, 0, pData->iEdgeBucketRows - 1);
	return iRow * pData->iEdgeBucketCols + iCol;
}

/* Retain checked Busy even when a paint fallback ignores a bucket status. */
static int __xuiFlowGraphWidgetGeometryRevision(xui_flow_graph graph,uint32_t* revision)
{
    int status=xuiInternalFlowGraphGetGeometryRevisionChecked(graph,revision);
    if(status==XUI_ERROR_BUSY && !xrtGetError())
        xrtSetErrorInfo(XERR_STATE,"xui.flow_graph",status,
            "FlowGraph is busy during a configuration value callback");
    return status;
}

static int __xuiFlowGraphWidgetRebuildNodeBuckets(xui_flow_graph_widget_data_t* pData, xui_rect_t tContent)
{
	xui_flow_graph_node_bucket_t* pBucket;
	xui_flow_node_info_t tNode;
	xui_rect_t* arrRects = NULL;
	xui_rect_t tNodeRect;
	int iNodeCount;
	int iBucketCount;
	int iNode;
	int iCol0;
	int iCol1;
	int iRow0;
	int iRow1;
	int iCol;
	int iRow;
	int iRet;
	uint32_t iGeometryRevision;
	uint32_t iPos;

	if ( (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet=__xuiFlowGraphWidgetGeometryRevision(pData->pGraph,&iGeometryRevision);
	if(iRet!=XUI_OK)return iRet;
	if ( pData->iNodeBucketRevision == iGeometryRevision &&
	     __xuiFlowGraphWidgetRectNear(pData->tNodeBucketContent, tContent) &&
	     pData->arrNodeBuckets.Count > 0u ) {
		return XUI_OK;
	}
	__xuiFlowGraphWidgetClearNodeBuckets(pData);
	pData->tNodeBucketContent = tContent;
	pData->iNodeBucketRevision = iGeometryRevision;
	pData->iNodeBucketCols = (int)ceilf(tContent.fW / XUI_FLOW_NODE_BUCKET_SIZE);
	pData->iNodeBucketRows = (int)ceilf(tContent.fH / XUI_FLOW_NODE_BUCKET_SIZE);
	if ( pData->iNodeBucketCols < 1 ) pData->iNodeBucketCols = 1;
	if ( pData->iNodeBucketRows < 1 ) pData->iNodeBucketRows = 1;
	if ( pData->iNodeBucketCols > INT_MAX / pData->iNodeBucketRows ) {
		__xuiFlowGraphWidgetClearNodeBuckets(pData);
		return XUI_ERROR_LIMIT_EXCEEDED;
	}
	iBucketCount = pData->iNodeBucketCols * pData->iNodeBucketRows;
	iPos = xuiXrtArrayAppendSpace(&pData->arrNodeBuckets, (uint32_t)iBucketCount);
	if ( iPos == 0u ) {
		__xuiFlowGraphWidgetClearNodeBuckets(pData);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	for ( iNode = 0; iNode < iBucketCount; ++iNode ) {
		pBucket = (xui_flow_graph_node_bucket_t*)xuiXrtArrayGet(&pData->arrNodeBuckets, (uint32_t)iNode + 1u);
		memset(pBucket, 0, sizeof(*pBucket));
		xuiXrtArrayInit(&pBucket->arrNodes, sizeof(int));
	}
	iNodeCount = xuiFlowGraphGetNodeCount(pData->pGraph);
	/* Offscreen nodes can still be the endpoints of visible edges. */
	if ( iNodeCount > 0 ) {
		arrRects = xrtArrayAdd(&pData->arrNodeRects, (uint32_t)iNodeCount);
		if ( arrRects == NULL ) {
			__xuiFlowGraphWidgetClearNodeBuckets(pData);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	for ( iNode = 0; iNode < iNodeCount; ++iNode ) {
		iRet = xuiFlowGraphGetNode(pData->pGraph, iNode, &tNode);
		if ( iRet != XUI_OK ) {
			__xuiFlowGraphWidgetClearNodeBuckets(pData);
			return iRet;
		}
		arrRects[iNode] = __xuiFlowGraphWidgetNodeRect(pData->pGraph, &tNode, tContent);
		tNodeRect = __xuiFlowGraphWidgetInflateRect(arrRects[iNode], 8.0f);
		/* Short cards that draw can have port centers up to 28 px below their top. */
		if ( arrRects[iNode].fH < 27.0f && __xuiFlowGraphWidgetRectsIntersect(arrRects[iNode], tContent) )
			tNodeRect.fH = 8.0f + 28.0f + 7.0f;
		if ( !__xuiFlowGraphWidgetRectsIntersect(tNodeRect, tContent) ) {
			continue;
		}
		iRet = __xuiFlowGraphWidgetAppendInt(&pData->arrVisibleNodes, iNode);
		if ( iRet != XUI_OK ) {
			__xuiFlowGraphWidgetClearNodeBuckets(pData);
			return iRet;
		}
		iCol0 = __xuiFlowGraphWidgetClampInt((int)floorf((tNodeRect.fX - tContent.fX) / XUI_FLOW_NODE_BUCKET_SIZE), 0, pData->iNodeBucketCols - 1);
		iCol1 = __xuiFlowGraphWidgetClampInt((int)floorf((tNodeRect.fX + tNodeRect.fW - tContent.fX) / XUI_FLOW_NODE_BUCKET_SIZE), 0, pData->iNodeBucketCols - 1);
		iRow0 = __xuiFlowGraphWidgetClampInt((int)floorf((tNodeRect.fY - tContent.fY) / XUI_FLOW_NODE_BUCKET_SIZE), 0, pData->iNodeBucketRows - 1);
		iRow1 = __xuiFlowGraphWidgetClampInt((int)floorf((tNodeRect.fY + tNodeRect.fH - tContent.fY) / XUI_FLOW_NODE_BUCKET_SIZE), 0, pData->iNodeBucketRows - 1);
		for ( iRow = iRow0; iRow <= iRow1; ++iRow ) {
			for ( iCol = iCol0; iCol <= iCol1; ++iCol ) {
				pBucket = (xui_flow_graph_node_bucket_t*)xuiXrtArrayGet(&pData->arrNodeBuckets, (uint32_t)(iRow * pData->iNodeBucketCols + iCol) + 1u);
				iRet = __xuiFlowGraphWidgetAppendInt(&pBucket->arrNodes, iNode);
				if ( iRet != XUI_OK ) {
					__xuiFlowGraphWidgetClearNodeBuckets(pData);
					return iRet;
				}
			}
		}
	}
	return XUI_OK;
}

/* Called with node geometry already prepared for this content and revision. */
static void __xuiFlowGraphWidgetIndexedPortCenter(xui_flow_graph_widget_data_t* pData,
	int iNode, int iPort, xui_rect_t tContent, float* pX, float* pY)
{
	const xui_rect_t* pRect = iNode < 0 ? NULL :
		xuiXrtArrayGet(&pData->arrNodeRects, (uint32_t)iNode + 1u);
	if ( pRect == NULL ) {
		*pX = tContent.fX;
		*pY = tContent.fY;
		return;
	}
	__xuiFlowGraphWidgetPortCenterInRect(pData->pGraph, iNode, iPort,
		xuiFlowGraphGetNodePortCount(pData->pGraph, iNode), *pRect, pX, pY);
}

static int __xuiFlowGraphWidgetRebuildEdgeBuckets(xui_flow_graph_widget_data_t* pData, xui_rect_t tContent)
{
	xui_flow_graph_edge_bucket_t* pBucket;
	xui_flow_graph_visible_edge_t* pVisible;
	xui_flow_edge_info_t tEdge;
	xui_flow_graph_route_t tRoute;
	xui_rect_t tEdgeRect;
	float fX0;
	float fY0;
	float fX1;
	float fY1;
	int iEdgeCount;
	int iBucketCount;
	int iEdge;
	int iCol0;
	int iCol1;
	int iRow0;
	int iRow1;
	int iCol;
	int iRow;
	int iRet;
	uint32_t iGeometryRevision;
	uint32_t iPos;

	if ( (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet=__xuiFlowGraphWidgetGeometryRevision(pData->pGraph,&iGeometryRevision);
	if(iRet!=XUI_OK)return iRet;
	if ( pData->iEdgeBucketRevision == iGeometryRevision &&
	     __xuiFlowGraphWidgetRectNear(pData->tEdgeBucketContent, tContent) &&
	     pData->arrEdgeBuckets.Count > 0u ) {
		return XUI_OK;
	}
	__xuiFlowGraphWidgetClearEdgeBuckets(pData);
	pData->tEdgeBucketContent = tContent;
	pData->iEdgeBucketRevision = iGeometryRevision;
	pData->iEdgeBucketCols = (int)ceilf(tContent.fW / XUI_FLOW_NODE_BUCKET_SIZE);
	pData->iEdgeBucketRows = (int)ceilf(tContent.fH / XUI_FLOW_NODE_BUCKET_SIZE);
	if ( pData->iEdgeBucketCols < 1 ) pData->iEdgeBucketCols = 1;
	if ( pData->iEdgeBucketRows < 1 ) pData->iEdgeBucketRows = 1;
	if ( pData->iEdgeBucketCols > INT_MAX / pData->iEdgeBucketRows ) {
		__xuiFlowGraphWidgetClearEdgeBuckets(pData);
		return XUI_ERROR_LIMIT_EXCEEDED;
	}
	iBucketCount = pData->iEdgeBucketCols * pData->iEdgeBucketRows;
	iPos = xuiXrtArrayAppendSpace(&pData->arrEdgeBuckets, (uint32_t)iBucketCount);
	if ( iPos == 0u ) {
		__xuiFlowGraphWidgetClearEdgeBuckets(pData);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	for ( iEdge = 0; iEdge < iBucketCount; ++iEdge ) {
		pBucket = (xui_flow_graph_edge_bucket_t*)xuiXrtArrayGet(&pData->arrEdgeBuckets, (uint32_t)iEdge + 1u);
		memset(pBucket, 0, sizeof(*pBucket));
		xuiXrtArrayInit(&pBucket->arrEdges, sizeof(int));
	}
	iEdgeCount = xuiFlowGraphGetEdgeCount(pData->pGraph);
	for ( iEdge = 0; iEdge < iEdgeCount; ++iEdge ) {
		if ( xuiFlowGraphGetEdge(pData->pGraph, iEdge, &tEdge) != XUI_OK ) {
			continue;
		}
		__xuiFlowGraphWidgetIndexedPortCenter(pData, tEdge.iFromNode, tEdge.iFromPort, tContent, &fX0, &fY0);
		__xuiFlowGraphWidgetIndexedPortCenter(pData, tEdge.iToNode, tEdge.iToPort, tContent, &fX1, &fY1);
		__xuiFlowGraphWidgetBuildRoute(&tRoute, fX0, fY0, fX1, fY1, tEdge.iRouteStyle, tEdge.fRouteBias, tEdge.fRouteSourceOffset, tEdge.fRouteTargetOffset);
		tEdgeRect = __xuiFlowGraphWidgetInflateRect(__xuiFlowGraphWidgetRouteBounds(&tRoute), 8.0f);
		if ( !__xuiFlowGraphWidgetRectsIntersect(tEdgeRect, tContent) ) {
			continue;
		}
		iPos = xuiXrtArrayAppendSpace(&pData->arrVisibleEdges, 1u);
		if ( iPos == 0u ) {
			__xuiFlowGraphWidgetClearEdgeBuckets(pData);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		pVisible = xuiXrtArrayGet(&pData->arrVisibleEdges, iPos);
		pVisible->iEdge = iEdge;
		pVisible->tRoute = tRoute;
		iCol0 = __xuiFlowGraphWidgetClampInt((int)floorf((tEdgeRect.fX - tContent.fX) / XUI_FLOW_NODE_BUCKET_SIZE), 0, pData->iEdgeBucketCols - 1);
		iCol1 = __xuiFlowGraphWidgetClampInt((int)floorf((tEdgeRect.fX + tEdgeRect.fW - tContent.fX) / XUI_FLOW_NODE_BUCKET_SIZE), 0, pData->iEdgeBucketCols - 1);
		iRow0 = __xuiFlowGraphWidgetClampInt((int)floorf((tEdgeRect.fY - tContent.fY) / XUI_FLOW_NODE_BUCKET_SIZE), 0, pData->iEdgeBucketRows - 1);
		iRow1 = __xuiFlowGraphWidgetClampInt((int)floorf((tEdgeRect.fY + tEdgeRect.fH - tContent.fY) / XUI_FLOW_NODE_BUCKET_SIZE), 0, pData->iEdgeBucketRows - 1);
		for ( iRow = iRow0; iRow <= iRow1; ++iRow ) {
			for ( iCol = iCol0; iCol <= iCol1; ++iCol ) {
				pBucket = (xui_flow_graph_edge_bucket_t*)xuiXrtArrayGet(&pData->arrEdgeBuckets, (uint32_t)(iRow * pData->iEdgeBucketCols + iCol) + 1u);
				iRet = __xuiFlowGraphWidgetAppendInt(&pBucket->arrEdges, (int)iPos);
				if ( iRet != XUI_OK ) {
					__xuiFlowGraphWidgetClearEdgeBuckets(pData);
					return iRet;
				}
			}
		}
	}
	return XUI_OK;
}

static int __xuiFlowGraphWidgetRebuildNodeCardStates(xui_flow_graph_widget_data_t* pData, int bEnabled)
{
	xui_flow_graph_node_card_state_t* pState;
	xui_flow_node_info_t tNode;
	int* pNodeIndex;
	int i;
	int iNode;
	int iDiagCount;
	uint32_t iRevision;
	uint32_t iPos;
	uint32_t iFill;
	uint32_t iBorder;

	if ( (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRevision = xuiFlowGraphGetRevision(pData->pGraph);
	if ( pData->iNodeCardRevision == iRevision &&
	     pData->iNodeCardHoverType == pData->iHoverType &&
	     pData->iNodeCardHoverNode == pData->iHoverNode &&
	     pData->iNodeCardEnabled == (bEnabled ? 1 : 0) &&
	     pData->arrNodeCardStates.Count == pData->arrVisibleNodes.Count ) {
		return XUI_OK;
	}
	__xuiFlowGraphWidgetClearNodeCardStates(pData);
	pData->iNodeCardRevision = iRevision;
	pData->iNodeCardHoverType = pData->iHoverType;
	pData->iNodeCardHoverNode = pData->iHoverNode;
	pData->iNodeCardEnabled = bEnabled ? 1 : 0;
	for ( i = 1; i <= (int)pData->arrVisibleNodes.Count; ++i ) {
		pNodeIndex = (int*)xuiXrtArrayGet(&pData->arrVisibleNodes, (uint32_t)i);
		if ( pNodeIndex == NULL ) {
			continue;
		}
		iNode = *pNodeIndex;
		if ( xuiFlowGraphGetNode(pData->pGraph, iNode, &tNode) != XUI_OK ) {
			continue;
		}
		iPos = xuiXrtArrayAppendSpace(&pData->arrNodeCardStates, 1u);
		if ( iPos == 0u ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		pState = (xui_flow_graph_node_card_state_t*)xuiXrtArrayGet(&pData->arrNodeCardStates, iPos);
		if ( pState == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		memset(pState, 0, sizeof(*pState));
		pState->iNode = iNode;
		iFill = xuiFlowGraphIsNodeSelected(pData->pGraph, tNode.sId) ? pData->iSelectedNodeColor : pData->iNodeColor;
		if ( pData->iHoverType == XUI_FLOW_HIT_NODE && pData->iHoverNode == iNode ) {
			iFill = pData->arrExtraColors[XUI_FLOW_COLOR_NODE_HOVER];
		}
		if ( tNode.iRunState == XUI_WORKFLOW_NODE_RUN_RUNNING ) {
			iFill = pData->arrExtraColors[XUI_FLOW_COLOR_NODE_RUNNING];
		} else if ( tNode.iRunState == XUI_WORKFLOW_NODE_RUN_SUCCESS ) {
			iFill = pData->arrExtraColors[XUI_FLOW_COLOR_NODE_SUCCESS];
		} else if ( tNode.iRunState == XUI_WORKFLOW_NODE_RUN_FAILED ) {
			iFill = pData->arrExtraColors[XUI_FLOW_COLOR_NODE_FAILED];
		} else if ( tNode.iRunState == XUI_WORKFLOW_NODE_RUN_WARNING ) {
			iFill = pData->arrExtraColors[XUI_FLOW_COLOR_NODE_WARNING];
		}
		iDiagCount = xuiFlowGraphGetNodeDiagnosticCount(pData->pGraph, tNode.sId);
		if ( iDiagCount > 0 ) {
			iBorder = pData->arrExtraColors[XUI_FLOW_COLOR_NODE_DIAGNOSTIC_BORDER];
		} else {
			iBorder = __xuiFlowGraphWidgetNodeRunColor(pData, tNode.iRunState,
				bEnabled ? pData->iNodeBorderColor : pData->arrExtraColors[XUI_FLOW_COLOR_NODE_DISABLED_BORDER]);
		}
		if ( !bEnabled ) {
			iFill = pData->arrExtraColors[XUI_FLOW_COLOR_NODE_DISABLED];
		}
		pState->iFill = iFill;
		pState->iBorder = iBorder;
		pState->iDiagCount = iDiagCount;
		pState->iRunBadgeColor = pData->arrExtraColors[XUI_FLOW_COLOR_BADGE];
		pState->iRunBadgeTextColor = pData->arrExtraColors[XUI_FLOW_COLOR_BADGE_TEXT];
		if ( tNode.iRunState == XUI_WORKFLOW_NODE_RUN_SUCCESS ) {
			pState->bHasRunBadge = 1;
			pState->iRunBadgeColor = pData->arrExtraColors[XUI_FLOW_COLOR_BADGE_SUCCESS];
			snprintf(pState->sRunBadge, sizeof(pState->sRunBadge), "OK");
		} else if ( tNode.iRunState == XUI_WORKFLOW_NODE_RUN_FAILED ) {
			pState->bHasRunBadge = 1;
			pState->iRunBadgeColor = pData->arrExtraColors[XUI_FLOW_COLOR_BADGE_FAILED];
			snprintf(pState->sRunBadge, sizeof(pState->sRunBadge), "!");
		} else if ( tNode.iRunState == XUI_WORKFLOW_NODE_RUN_SKIPPED ) {
			pState->bHasRunBadge = 1;
			pState->iRunBadgeColor = pData->arrExtraColors[XUI_FLOW_COLOR_BADGE_SKIPPED];
			snprintf(pState->sRunBadge, sizeof(pState->sRunBadge), "--");
		} else if ( tNode.iRunState == XUI_WORKFLOW_NODE_RUN_WARNING ) {
			pState->bHasRunBadge = 1;
			pState->iRunBadgeColor = pData->arrExtraColors[XUI_FLOW_COLOR_BADGE_WARNING];
			pState->iRunBadgeTextColor = pData->arrExtraColors[XUI_FLOW_COLOR_BADGE_WARNING_TEXT];
			snprintf(pState->sRunBadge, sizeof(pState->sRunBadge), "!");
		}
	}
	return XUI_OK;
}

static int __xuiFlowGraphWidgetRebuildEdgeLayerStates(xui_flow_graph_widget_data_t* pData, xui_rect_t tContent)
{
	xui_flow_graph_edge_layer_state_t* pState;
	xui_flow_edge_info_t tEdge;
	const xui_flow_graph_visible_edge_t* pVisible;
	int i;
	int iEdge;
	uint32_t iRevision;
	uint32_t iColor;
	uint32_t iPos;

	if ( (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRevision = xuiFlowGraphGetRevision(pData->pGraph);
	if ( pData->iEdgeLayerRevision == iRevision &&
	     __xuiFlowGraphWidgetRectNear(pData->tEdgeLayerContent, tContent) &&
	     pData->iEdgeLayerHoverType == pData->iHoverType &&
	     pData->iEdgeLayerHoverEdge == pData->iHoverEdge &&
	     pData->arrEdgeLayerStates.Count == pData->arrVisibleEdges.Count ) {
		return XUI_OK;
	}
	__xuiFlowGraphWidgetClearEdgeLayerStates(pData);
	pData->iEdgeLayerRevision = iRevision;
	pData->tEdgeLayerContent = tContent;
	pData->iEdgeLayerHoverType = pData->iHoverType;
	pData->iEdgeLayerHoverEdge = pData->iHoverEdge;
	for ( i = 1; i <= (int)pData->arrVisibleEdges.Count; ++i ) {
		pVisible = xuiXrtArrayGet(&pData->arrVisibleEdges, (uint32_t)i);
		iEdge = pVisible->iEdge;
		if ( xuiFlowGraphGetEdge(pData->pGraph, iEdge, &tEdge) != XUI_OK ) {
			continue;
		}
		iPos = xuiXrtArrayAppendSpace(&pData->arrEdgeLayerStates, 1u);
		if ( iPos == 0u ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		pState = (xui_flow_graph_edge_layer_state_t*)xuiXrtArrayGet(&pData->arrEdgeLayerStates, iPos);
		pState->iVisibleEdge = (uint32_t)i;
		iColor = xuiFlowGraphIsEdgeSelected(pData->pGraph, tEdge.sId) ? pData->iSelectedEdgeColor : pData->iEdgeColor;
		iColor = __xuiFlowGraphWidgetEdgeRunColor(pData, tEdge.iRunState, iColor);
		if ( pData->iHoverType == XUI_FLOW_HIT_EDGE && pData->iHoverEdge == iEdge ) {
			iColor = pData->arrExtraColors[XUI_FLOW_COLOR_EDGE_HOVER];
		}
		if ( tEdge.bInvalid || xuiFlowGraphGetEdgeDiagnosticCount(pData->pGraph, tEdge.sId) > 0 ) {
			iColor = pData->arrExtraColors[XUI_FLOW_COLOR_EDGE_INVALID];
		}
		pState->iColor = iColor;
	}
	return XUI_OK;
}

static float __xuiFlowGraphWidgetDistanceToSegment(float fPX, float fPY, float fX0, float fY0, float fX1, float fY1)
{
	float fDX;
	float fDY;
	float fLen2;
	float fT;
	float fX;
	float fY;

	fDX = fX1 - fX0;
	fDY = fY1 - fY0;
	fLen2 = fDX * fDX + fDY * fDY;
	if ( fLen2 <= 0.0001f ) {
		fDX = fPX - fX0;
		fDY = fPY - fY0;
		return sqrtf(fDX * fDX + fDY * fDY);
	}
	fT = ((fPX - fX0) * fDX + (fPY - fY0) * fDY) / fLen2;
	if ( fT < 0.0f ) fT = 0.0f;
	if ( fT > 1.0f ) fT = 1.0f;
	fX = fX0 + fT * fDX;
	fY = fY0 + fT * fDY;
	fDX = fPX - fX;
	fDY = fPY - fY;
	return sqrtf(fDX * fDX + fDY * fDY);
}

static float __xuiFlowGraphWidgetDistanceToRoute(float fPX, float fPY, const xui_flow_graph_route_t* pRoute)
{
	float fBest;
	float fDistance;
	int i;

	if ( (pRoute == NULL) || (pRoute->iCount <= 0) ) {
		return 1000000.0f;
	}
	if ( pRoute->iCount == 1 ) {
		return __xuiFlowGraphWidgetDistanceToSegment(fPX, fPY, pRoute->arrX[0], pRoute->arrY[0], pRoute->arrX[0], pRoute->arrY[0]);
	}
	fBest = 1000000.0f;
	for ( i = 1; i < pRoute->iCount; ++i ) {
		fDistance = __xuiFlowGraphWidgetDistanceToSegment(fPX, fPY, pRoute->arrX[i - 1], pRoute->arrY[i - 1], pRoute->arrX[i], pRoute->arrY[i]);
		if ( fDistance < fBest ) {
			fBest = fDistance;
		}
	}
	return fBest;
}

static void __xuiFlowGraphWidgetPortCenter(xui_flow_graph pGraph, int iNode, int iPort, xui_rect_t tContent, float* pX, float* pY)
{
	xui_flow_node_info_t tNode;

	*pX = tContent.fX;
	*pY = tContent.fY;
	if ( xuiFlowGraphGetNode(pGraph, iNode, &tNode) != XUI_OK ) {
		return;
	}
	__xuiFlowGraphWidgetPortCenterInRect(pGraph, iNode, iPort, xuiFlowGraphGetNodePortCount(pGraph, iNode),
		__xuiFlowGraphWidgetNodeRect(pGraph, &tNode, tContent), pX, pY);
}

static void __xuiFlowGraphWidgetPortCenterInRect(xui_flow_graph pGraph, int iNode, int iPort, int iCount,
	xui_rect_t tNodeRect, float* pX, float* pY)
{
	xui_flow_port_info_t tPort;
	if ( iCount <= 0 ) iCount = 1;
	*pY = tNodeRect.fY + 28.0f + ((float)iPort + 1.0f) * ((tNodeRect.fH - 36.0f) / ((float)iCount + 1.0f));
	*pX = tNodeRect.fX;
	if ( xuiFlowGraphGetPort(pGraph, iNode, iPort, &tPort) == XUI_OK && tPort.iDirection == XUI_FLOW_PORT_OUTPUT ) {
		*pX = tNodeRect.fX + tNodeRect.fW;
	}
}

static void __xuiFlowGraphWidgetSetHit(xui_flow_hit_t* pHit, int iType, int iNode, int iPort, int iEdge, xui_rect_t tRect, float fX, float fY)
{
	if ( pHit == NULL ) {
		return;
	}
	memset(pHit, 0, sizeof(*pHit));
	pHit->iSize = sizeof(*pHit);
	pHit->iType = iType;
	pHit->iNode = iNode;
	pHit->iPort = iPort;
	pHit->iEdge = iEdge;
	pHit->tRect = tRect;
	pHit->fX = fX;
	pHit->fY = fY;
}

static int __xuiFlowGraphWidgetFindPortById(xui_flow_graph pGraph, const char* sNodeId, const char* sPortId, int* pNode, int* pPort)
{
	xui_flow_port_info_t tPort;
	int iNode;
	int i;
	int iCount;

	if ( (pGraph == NULL) || (sNodeId == NULL) || (sPortId == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iNode = xuiFlowGraphFindNode(pGraph, sNodeId);
	if ( iNode < 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iCount = xuiFlowGraphGetNodePortCount(pGraph, iNode);
	for ( i = 0; i < iCount; ++i ) {
		if ( xuiFlowGraphGetPort(pGraph, iNode, i, &tPort) != XUI_OK ) {
			continue;
		}
		if ( (tPort.sId != NULL) && (strcmp(tPort.sId, sPortId) == 0) ) {
			if ( pNode != NULL ) *pNode = iNode;
			if ( pPort != NULL ) *pPort = i;
			return XUI_OK;
		}
	}
	return XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiFlowGraphWidgetConnectionTargetValid(xui_flow_graph_widget_data_t* pData, const xui_flow_hit_t* pHit)
{
	xui_flow_port_info_t tPort;

	if ( (pData == NULL) || (pHit == NULL) || !pData->bDraggingConnection || (pHit->iType != XUI_FLOW_HIT_PORT) || (pHit->iNode < 0) || (pHit->iPort < 0) ) {
		return 0;
	}
	if ( xuiFlowGraphGetPort(pData->pGraph, pHit->iNode, pHit->iPort, &tPort) != XUI_OK ) {
		return 0;
	}
	return ((tPort.iKind == pData->iDragPortKind) && (tPort.iDirection != pData->iDragPortDirection)) ? 1 : 0;
}

static int __xuiFlowGraphWidgetDrawEdges(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tContent, xui_flow_graph_widget_data_t* pData)
{
	xui_flow_graph_edge_layer_state_t* pState;
	int i;
	int iPoint;
	int iRet;

	if ( pProxy->drawLine == NULL ) {
		return XUI_OK;
	}
	iRet = __xuiFlowGraphWidgetRebuildEdgeLayerStates(pData, tContent);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 1; i <= (int)pData->arrEdgeLayerStates.Count; ++i ) {
		const xui_flow_graph_visible_edge_t* pVisible;
		const xui_flow_graph_route_t* pRoute;
		pState = (xui_flow_graph_edge_layer_state_t*)xuiXrtArrayGet(&pData->arrEdgeLayerStates, (uint32_t)i);
		if ( pState == NULL ) {
			continue;
		}
		pVisible = xuiXrtArrayGet(&pData->arrVisibleEdges, pState->iVisibleEdge);
		pRoute = &pVisible->tRoute;
		for ( iPoint = 1; iPoint < pRoute->iCount; ++iPoint ) {
			iRet = pProxy->drawLine(pProxy, pDraw, pRoute->arrX[iPoint - 1], pRoute->arrY[iPoint - 1], pRoute->arrX[iPoint], pRoute->arrY[iPoint], 2.0f, pState->iColor);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiFlowGraphWidgetDrawConnectionPreview(xui_proxy pProxy, xui_draw_context pDraw, xui_flow_graph pGraph, xui_rect_t tContent, const xui_flow_graph_widget_data_t* pData)
{
	xui_flow_graph_route_t tRoute;
	float fX0;
	float fY0;
	uint32_t iColor;
	int iNode;
	int iPort;
	int i;
	int iRet;

	if ( (pProxy->drawLine == NULL) || (pData == NULL) || !pData->bDraggingConnection || (pData->sDragNodeId == NULL) || (pData->sDragPortId == NULL) ) {
		return XUI_OK;
	}
	if ( __xuiFlowGraphWidgetFindPortById(pGraph, pData->sDragNodeId, pData->sDragPortId, &iNode, &iPort) != XUI_OK ) {
		return XUI_OK;
	}
	__xuiFlowGraphWidgetPortCenter(pGraph, iNode, iPort, tContent, &fX0, &fY0);
	iColor = pData->arrExtraColors[pData->bDragConnectionValid ? XUI_FLOW_COLOR_CONNECTION_VALID : XUI_FLOW_COLOR_CONNECTION_INVALID];
	__xuiFlowGraphWidgetBuildRoute(&tRoute, fX0, fY0, pData->fDragCurrentX, pData->fDragCurrentY, XUI_FLOW_ROUTE_AUTO, 0.5f, 0.0f, 0.0f);
	for ( i = 1; i < tRoute.iCount; ++i ) {
		iRet = pProxy->drawLine(pProxy, pDraw, tRoute.arrX[i - 1], tRoute.arrY[i - 1], tRoute.arrX[i], tRoute.arrY[i], 2.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiFlowGraphWidgetDrawMarquee(xui_proxy pProxy, xui_draw_context pDraw, const xui_flow_graph_widget_data_t* pData)
{
	xui_rect_t tRect;
	int iRet;

	if ( (pData == NULL) || !pData->bDraggingMarquee ) {
		return XUI_OK;
	}
	tRect = __xuiFlowGraphWidgetRectFromPoints(pData->fDragStartX, pData->fDragStartY, pData->fDragCurrentX, pData->fDragCurrentY);
	if ( (tRect.fW < 1.0f) || (tRect.fH < 1.0f) ) {
		return XUI_OK;
	}
	if ( pProxy->drawRectFill != NULL ) {
		iRet = pProxy->drawRectFill(pProxy, pDraw, tRect, pData->arrExtraColors[XUI_FLOW_COLOR_MARQUEE]);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pProxy->drawRectStroke != NULL ) {
		return pProxy->drawRectStroke(pProxy, pDraw, tRect, 1.0f, pData->arrExtraColors[XUI_FLOW_COLOR_MARQUEE_BORDER]);
	}
	return XUI_OK;
}

static int __xuiFlowGraphWidgetDrawNodes(xui_widget pWidget, xui_proxy pProxy, xui_draw_context pDraw, xui_flow_graph pGraph, xui_rect_t tContent, xui_flow_graph_widget_data_t* pData)
{
	xui_flow_node_info_t tNode;
	xui_flow_graph_node_card_state_t* pState;
	xui_rect_t tNodeRect;
	xui_rect_t tTitleRect;
	xui_rect_t tSummaryRect;
	xui_rect_t tBadgeRect;
	xui_font pFont;
	float fPortX;
	float fPortY;
	uint32_t iPort;
	uint32_t iText;
	char sBadge[16];
	int bEnabled;
	int i;
	int j;
	int iNode;
	int iPortCount;
	int iRet;

	if ( (pProxy->drawRectFill == NULL) || (pProxy->drawRectStroke == NULL) ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	pFont = xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
	bEnabled = xuiWidgetGetEnabled(pWidget);
	iPort = bEnabled ? pData->iPortColor : pData->arrExtraColors[XUI_FLOW_COLOR_PORT_DISABLED];
	iText = pData->arrExtraColors[bEnabled ? XUI_FLOW_COLOR_TEXT : XUI_FLOW_COLOR_TEXT_DISABLED];
	iRet = __xuiFlowGraphWidgetRebuildNodeCardStates(pData, bEnabled);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 1; i <= (int)pData->arrNodeCardStates.Count; ++i ) {
		pState = (xui_flow_graph_node_card_state_t*)xuiXrtArrayGet(&pData->arrNodeCardStates, (uint32_t)i);
		if ( pState == NULL ) {
			continue;
		}
		iNode = pState->iNode;
		if ( xuiFlowGraphGetNode(pGraph, iNode, &tNode) != XUI_OK ) {
			continue;
		}
		tNodeRect = __xuiFlowGraphWidgetNodeRect(pGraph, &tNode, tContent);
		if ( (tNodeRect.fX + tNodeRect.fW < tContent.fX) || (tNodeRect.fY + tNodeRect.fH < tContent.fY) ||
		     (tNodeRect.fX > tContent.fX + tContent.fW) || (tNodeRect.fY > tContent.fY + tContent.fH) ) {
			continue;
		}
		iRet = pProxy->drawRectFill(pProxy, pDraw, tNodeRect, pState->iFill);
		if ( iRet != XUI_OK ) return iRet;
		iRet = pProxy->drawRectStroke(pProxy, pDraw, tNodeRect, 1.0f, pState->iBorder);
		if ( iRet != XUI_OK ) return iRet;
		if ( pState->iDiagCount > 0 ) {
			tBadgeRect.fX = tNodeRect.fX + tNodeRect.fW - 30.0f;
			tBadgeRect.fY = tNodeRect.fY + 8.0f;
			tBadgeRect.fW = 20.0f;
			tBadgeRect.fH = 16.0f;
			snprintf(sBadge, sizeof(sBadge), "%d", pState->iDiagCount);
			iRet = pProxy->drawRectFill(pProxy, pDraw, tBadgeRect, pData->arrExtraColors[XUI_FLOW_COLOR_DIAGNOSTIC_BADGE]);
			if ( iRet != XUI_OK ) return iRet;
			if ( pProxy->drawText != NULL && pFont != NULL ) {
				iRet = pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sBadge, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tBadgeRect, pData->arrExtraColors[XUI_FLOW_COLOR_DIAGNOSTIC_TEXT], XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		if ( pState->bHasRunBadge ) {
			tBadgeRect.fX = tNodeRect.fX + tNodeRect.fW - ((pState->iDiagCount > 0) ? 56.0f : 30.0f);
			tBadgeRect.fY = tNodeRect.fY + 8.0f;
			tBadgeRect.fW = 20.0f;
			tBadgeRect.fH = 16.0f;
			iRet = pProxy->drawRectFill(pProxy, pDraw, tBadgeRect, pState->iRunBadgeColor);
			if ( iRet != XUI_OK ) return iRet;
			if ( pProxy->drawText != NULL && pFont != NULL ) {
				iRet = pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=pState->sRunBadge, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tBadgeRect, pState->iRunBadgeTextColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		if ( (pProxy->drawText != NULL) && (pFont != NULL) && (tNode.sTitle != NULL) ) {
			tTitleRect.fX = tNodeRect.fX + 12.0f;
			tTitleRect.fY = tNodeRect.fY + 8.0f;
			tTitleRect.fW = tNodeRect.fW - 24.0f;
			tTitleRect.fH = 22.0f;
			iRet = pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=tNode.sTitle, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tTitleRect, iText, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( (pProxy->drawText != NULL) && (pFont != NULL) && (tNode.sSummary != NULL) && (tNode.sSummary[0] != 0) ) {
			tSummaryRect.fX = tNodeRect.fX + 12.0f;
			tSummaryRect.fY = tNodeRect.fY + 32.0f;
			tSummaryRect.fW = tNodeRect.fW - 24.0f;
			tSummaryRect.fH = 18.0f;
			iRet = pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=tNode.sSummary, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tSummaryRect, pData->arrExtraColors[XUI_FLOW_COLOR_SUMMARY], XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( (pProxy->drawText != NULL) && (pFont != NULL) && (tNode.sRunPreview != NULL) && (tNode.sRunPreview[0] != 0) ) {
			tSummaryRect.fX = tNodeRect.fX + 12.0f;
			tSummaryRect.fY = tNodeRect.fY + tNodeRect.fH - 24.0f;
			tSummaryRect.fW = tNodeRect.fW - 24.0f;
			tSummaryRect.fH = 16.0f;
			iRet = pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=tNode.sRunPreview, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tSummaryRect, __xuiFlowGraphWidgetNodeRunColor(pData, tNode.iRunState, pData->arrExtraColors[XUI_FLOW_COLOR_SUMMARY]), XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
			if ( iRet != XUI_OK ) return iRet;
		}
		iPortCount = xuiFlowGraphGetNodePortCount(pGraph, iNode);
		for ( j = 0; j < iPortCount; ++j ) {
			__xuiFlowGraphWidgetPortCenterInRect(pGraph, iNode, j, iPortCount, tNodeRect, &fPortX, &fPortY);
			if ( pData->iHoverType == XUI_FLOW_HIT_PORT && pData->iHoverNode == iNode && pData->iHoverPort == j ) {
				iPort = pData->arrExtraColors[XUI_FLOW_COLOR_PORT_HOVER];
			} else {
				iPort = bEnabled ? pData->iPortColor : pData->arrExtraColors[XUI_FLOW_COLOR_PORT_DISABLED];
			}
			if ( pProxy->drawCircleFill != NULL ) {
				iRet = pProxy->drawCircleFill(pProxy, pDraw, fPortX, fPortY, 4.0f, iPort);
			} else {
				iRet = pProxy->drawRectFill(pProxy, pDraw, (xui_rect_t){fPortX - 3.0f, fPortY - 3.0f, 6.0f, 6.0f}, iPort);
			}
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static void __xuiFlowGraphWidgetResolveExtraColors(xui_widget pWidget, xui_flow_graph_widget_data_t* pData)
{
	uint32_t arrColors[XUI_FLOW_COLOR_COUNT];
	uint32_t arrBase[8];
	int i;
	for ( i = 0; i < XUI_FLOW_COLOR_COUNT; i++ ) {
		arrColors[i] = g_xuiFlowExtraColors[i].iDefault;
		(void)__xuiFlowGraphWidgetStyleColor(pWidget, g_xuiFlowExtraColors[i].sName, &arrColors[i]);
	}
	__xuiFlowGraphWidgetSaveColors(pData, arrBase);
	if ( memcmp(arrBase, pData->arrLastPaintColors, sizeof(arrBase)) == 0 &&
	     memcmp(arrColors, pData->arrExtraColors, sizeof(arrColors)) == 0 ) return;
	memcpy(pData->arrLastPaintColors, arrBase, sizeof(arrBase));
	memcpy(pData->arrExtraColors, arrColors, sizeof(arrColors));
	/* Colors participate in paint caches, but never in graph geometry or spatial indexes. */
	__xuiFlowGraphWidgetClearNodeCardStates(pData);
	__xuiFlowGraphWidgetClearEdgeLayerStates(pData);
}

static int __xuiFlowGraphWidgetCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_flow_graph_widget_data_t* pData;
	xui_proxy pProxy;
	xui_rect_t tContent;
	xui_flow_viewport_t tViewport;
	uint32_t arrSavedColors[8];
	int iRet;

	(void)iStateId;
	(void)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiFlowGraphWidgetGetData(pWidget);
	if ( (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( (pProxy == NULL) || (pProxy->drawRectFill == NULL) ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	__xuiFlowGraphWidgetSaveColors(pData, arrSavedColors);
	__xuiFlowGraphWidgetApplyStyleColors(pWidget, pData);
	__xuiFlowGraphWidgetResolveExtraColors(pWidget, pData);
	tContent = xuiWidgetGetContentRect(pWidget);
	iRet = pProxy->drawRectFill(pProxy, pDraw, tContent, pData->iBackgroundColor);
	if ( iRet != XUI_OK ) goto cleanup;
	memset(&tViewport, 0, sizeof(tViewport));
	tViewport.iSize = sizeof(tViewport);
	(void)xuiFlowGraphGetViewport(pData->pGraph, &tViewport);
	iRet = __xuiFlowGraphWidgetRebuildNodeBuckets(pData, tContent);
	if ( iRet != XUI_OK ) goto cleanup;
	iRet = __xuiFlowGraphWidgetRebuildEdgeBuckets(pData, tContent);
	if ( iRet != XUI_OK ) goto cleanup;
	iRet = __xuiFlowGraphWidgetDrawGrid(pProxy, pDraw, pData, tContent, &tViewport, pData->iGridColor);
	if ( iRet != XUI_OK ) goto cleanup;
	iRet = __xuiFlowGraphWidgetDrawEdges(pProxy, pDraw, tContent, pData);
	if ( iRet != XUI_OK ) goto cleanup;
	iRet = __xuiFlowGraphWidgetDrawNodes(pWidget, pProxy, pDraw, pData->pGraph, tContent, pData);
	if ( iRet != XUI_OK ) goto cleanup;
	if ( pData->bDraggingConnection || pData->bDraggingMarquee ) {
		bool bReplaced;
		iRet = __xuiFlowGraphWidgetDragReplaced(pData, &bReplaced);
		if ( iRet != XUI_OK || bReplaced ) goto cleanup;
		iRet = pData->bDraggingConnection ?
			__xuiFlowGraphWidgetDrawConnectionPreview(pProxy, pDraw, pData->pGraph, tContent, pData) :
			__xuiFlowGraphWidgetDrawMarquee(pProxy, pDraw, pData);
	}
cleanup:
	__xuiFlowGraphWidgetRestoreColors(pData, arrSavedColors);
	return iRet;
}

static void __xuiFlowGraphWidgetClearAccessibleItems(xui_flow_graph_widget_data_t* pData)
{
	xrtArrayClear(&pData->arrAccessibleItems);
	xrtMapClear(&pData->arrAccessibleKeys[0]);
	xrtMapClear(&pData->arrAccessibleKeys[1]);
}

static int __xuiFlowGraphWidgetAccessibleFind(xui_flow_graph pGraph, const xui_flow_graph_accessible_item_t* pItem)
{
	const char* sId = (const char*)pItem->tKey.Data;
	return xuiInternalFlowGraphFindLiveItem(pGraph, pItem->bEdge, sId, pItem->iLifetimeSerial);
}

static int __xuiFlowGraphWidgetSyncAccessibleItems(xui_flow_graph_widget_data_t* pData)
{
	uint64_t iGeneration;
	uint64_t iRemovals;

	int iRet = xuiInternalFlowGraphGetItemEpoch(pData->pGraph, &iGeneration, &iRemovals);
	if ( iRet != XUI_OK ) return iRet;
	if ( iGeneration != pData->iAccessibleContentGeneration ) {
		__xuiFlowGraphWidgetClearAccessibleItems(pData);
	} else if ( iRemovals != pData->iAccessibleRemovalRevision && pData->arrAccessibleItems.Count != 0u ) {
		xui_flow_graph_accessible_item_t* pItems = xrtArrayGet(&pData->arrAccessibleItems, 0u);
		size_t i, iKept = 0u, iCount = pData->arrAccessibleItems.Count;

		/* Keep exposed items whose original lifetime is still live, in UIA ID order. */
		for ( i = 0; i < iCount; ++i ) {
			int iIndex = __xuiFlowGraphWidgetAccessibleFind(pData->pGraph, &pItems[i]);
			if ( iIndex == XUI_ERROR_NOT_FOUND ) {
				xrtMapRemove(&pData->arrAccessibleKeys[pItems[i].bEdge], pItems[i].tKey);
			} else {
				if ( iIndex < 0 ) iRet = iIndex;
				pItems[iKept++] = pItems[i];
			}
		}
		if ( iKept < iCount ) xrtArrayRemove(&pData->arrAccessibleItems, iKept, iCount - iKept);
		if ( iRet != XUI_OK ) return iRet;
	}
	pData->iAccessibleContentGeneration = iGeneration;
	pData->iAccessibleRemovalRevision = iRemovals;
	return XUI_OK;
}

static int __xuiFlowGraphWidgetAccessibleId(xui_flow_graph_widget_data_t* pData,
	bool bEdge, int iIndex, const char* sId, uint64_t* pId)
{
	xmap* pKeys = &pData->arrAccessibleKeys[bEdge];
	xbytesview tKey = xuiXrtBytes(sId, strlen(sId) + 1u);
	uint64_t* pStoredId = xrtMapGet(pKeys, tKey);
	if ( pStoredId == NULL ) {
		xui_flow_graph_accessible_item_t tItem = {.bEdge = bEdge};
		if ( pData->iLastAccessibleId == UINT64_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
		int iRet = xuiInternalFlowGraphGetItemSerial(pData->pGraph, bEdge, iIndex, &tItem.iLifetimeSerial);
		if ( iRet != XUI_OK ) return iRet;
		pStoredId = xrtMapGetOrAdd(pKeys, tKey, NULL);
		if ( pStoredId == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		/* Include the terminator in the map's owned copy for the graph lookup API. */
		xrtMapStoredKey(pKeys, tKey, &tItem.tKey);
		xui_flow_graph_accessible_item_t* pItem = xrtArrayAdd(&pData->arrAccessibleItems, 1u);
		if ( pItem == NULL ) {
			xrtMapRemove(pKeys, tKey);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		*pStoredId = tItem.iId = ++pData->iLastAccessibleId;
		*pItem = tItem;
	}
	*pId = *pStoredId;
	return XUI_OK;
}

static int __xuiFlowGraphWidgetResolveAccessibleItem(xui_flow_graph_widget_data_t* pData,
	uint64_t iId, bool* pEdge, int* pIndex)
{
	int iRet = __xuiFlowGraphWidgetSyncAccessibleItems(pData);
	if ( iRet != XUI_OK ) return iRet;
	size_t iFirst = 0u, iEnd = pData->arrAccessibleItems.Count;
	while ( iFirst < iEnd ) {
		size_t iMiddle = iFirst + (iEnd - iFirst) / 2u;
		const xui_flow_graph_accessible_item_t* pItem = xrtArrayGet(&pData->arrAccessibleItems, iMiddle);
		if ( iId == pItem->iId ) {
			int iIndex = __xuiFlowGraphWidgetAccessibleFind(pData->pGraph, pItem);
			if ( iIndex < 0 ) return iIndex;
			*pEdge = pItem->bEdge;
			*pIndex = iIndex;
			return XUI_OK;
		}
		if ( iId < pItem->iId ) iEnd = iMiddle;
		else iFirst = iMiddle + 1u;
	}
	return XUI_ERROR_NOT_FOUND;
}

static xui_rect_t __xuiFlowGraphWidgetEdgeRect(xui_flow_graph pGraph,
	const xui_flow_edge_info_t* pEdge, xui_rect_t tContent)
{
	xui_flow_graph_route_t tRoute;
	xui_rect_t tRect;
	float fX0;
	float fY0;
	float fX1;
	float fY1;

	memset(&tRect, 0, sizeof(tRect));
	if ( pGraph == NULL || pEdge == NULL || pEdge->iFromNode < 0 || pEdge->iFromPort < 0 ||
	     pEdge->iToNode < 0 || pEdge->iToPort < 0 ) return tRect;
	__xuiFlowGraphWidgetPortCenter(pGraph, pEdge->iFromNode, pEdge->iFromPort, tContent, &fX0, &fY0);
	__xuiFlowGraphWidgetPortCenter(pGraph, pEdge->iToNode, pEdge->iToPort, tContent, &fX1, &fY1);
	__xuiFlowGraphWidgetBuildRoute(&tRoute, fX0, fY0, fX1, fY1, pEdge->iRouteStyle,
		pEdge->fRouteBias, pEdge->fRouteSourceOffset, pEdge->fRouteTargetOffset);
	return __xuiFlowGraphWidgetInflateRect(__xuiFlowGraphWidgetRouteBounds(&tRoute), 4.0f);
}

static int __xuiFlowGraphWidgetAccessibleCount(xui_widget pWidget, void* pUser)
{
	xui_flow_graph_widget_data_t* pData = (xui_flow_graph_widget_data_t*)pUser;
	size_t iCount;

	if ( __xuiFlowGraphWidgetGetData(pWidget) != pData || pData->pGraph == NULL ||
	     __xuiFlowGraphWidgetSyncAccessibleItems(pData) != XUI_OK ) return 0;
	iCount = 1u + (size_t)xuiFlowGraphGetNodeCount(pData->pGraph) +
		(size_t)xuiFlowGraphGetEdgeCount(pData->pGraph);
	return iCount <= 0x7fffffffu ? (int)iCount : 0;
}

static int __xuiFlowGraphWidgetAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_flow_graph_widget_data_t* pData = (xui_flow_graph_widget_data_t*)pUser;
	xui_flow_node_info_t tNode;
	xui_flow_edge_info_t tEdge;
	xui_rect_t tContent;
	xui_rect_t tWorld;
	int iNodeCount;
	int bDisabled;
	int bOffscreen;
	int iRet;

	if ( pNode == NULL || iIndex < 0 || __xuiFlowGraphWidgetGetData(pWidget) != pData ||
	     pData->pGraph == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiFlowGraphWidgetSyncAccessibleItems(pData);
	if ( iRet != XUI_OK ) return iRet;
	tContent = xuiWidgetGetContentRect(pWidget);
	tWorld = xuiWidgetGetWorldRect(pWidget);
	bDisabled = !xuiWidgetGetEffectiveEnabled(pWidget);
	bOffscreen = !xuiWidgetGetEffectiveVisible(pWidget);
	if ( iIndex == 0 ) {
		pNode->iId = XUI_FLOW_ACCESSIBLE_ROOT_ID;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
			xuiWidgetGetAccessibleName(pWidget) : "Flow graph";
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		pNode->tBounds = tWorld;
		pNode->iRowCount = xuiFlowGraphGetNodeCount(pData->pGraph);
		pNode->iColumnCount = xuiFlowGraphGetEdgeCount(pData->pGraph);
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget )
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		if ( bDisabled ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
		if ( bOffscreen ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
		if ( !bDisabled ) pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		return XUI_OK;
	}
	iNodeCount = xuiFlowGraphGetNodeCount(pData->pGraph);
	if ( iIndex - 1 < iNodeCount ) {
		iIndex--;
		if ( xuiFlowGraphGetNode(pData->pGraph, iIndex, &tNode) != XUI_OK ) return XUI_ERROR_NOT_FOUND;
		iRet = __xuiFlowGraphWidgetAccessibleId(pData, false, iIndex, tNode.sId, &pNode->iId);
		if ( iRet != XUI_OK ) return iRet;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
		pNode->sName = (tNode.sTitle != NULL && tNode.sTitle[0] != 0) ? tNode.sTitle : tNode.sId;
		pNode->sValue = tNode.sRunPreview;
		pNode->sDescription = tNode.sSummary;
		pNode->iRow = iIndex;
		pNode->iRowCount = iNodeCount;
		pNode->tBounds = __xuiFlowGraphWidgetNodeRect(pData->pGraph, &tNode, tContent);
		if ( xuiFlowGraphIsNodeSelected(pData->pGraph, tNode.sId) ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
	} else {
		iIndex -= iNodeCount + 1;
		if ( xuiFlowGraphGetEdge(pData->pGraph, iIndex, &tEdge) != XUI_OK ) return XUI_ERROR_NOT_FOUND;
		iRet = __xuiFlowGraphWidgetAccessibleId(pData, true, iIndex, tEdge.sId, &pNode->iId);
		if ( iRet != XUI_OK ) return iRet;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_GENERIC;
		pNode->sName = tEdge.sId;
		pNode->sValue = tEdge.sRunPreview;
		pNode->iColumn = iIndex;
		pNode->iColumnCount = xuiFlowGraphGetEdgeCount(pData->pGraph);
		pNode->tBounds = __xuiFlowGraphWidgetEdgeRect(pData->pGraph, &tEdge, tContent);
		if ( xuiFlowGraphIsEdgeSelected(pData->pGraph, tEdge.sId) ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
	}
	pNode->iParentId = XUI_FLOW_ACCESSIBLE_ROOT_ID;
	pNode->tBounds.fX += tWorld.fX;
	pNode->tBounds.fY += tWorld.fY;
	pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_SELECTABLE;
	if ( (pNode->iState & XUI_ACCESSIBLE_STATE_SELECTED) != 0u &&
	     xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget )
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
	if ( bDisabled ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	if ( bOffscreen || !__xuiFlowGraphWidgetRectsIntersect((xui_rect_t){
		pNode->tBounds.fX - tWorld.fX, pNode->tBounds.fY - tWorld.fY,
		pNode->tBounds.fW, pNode->tBounds.fH}, tContent) )
		pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	if ( !bDisabled ) {
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
	}
	return XUI_OK;
}

static int __xuiFlowGraphWidgetFocusItem(xui_flow_graph pGraph, const xui_flow_graph_widget_state_t* pState,
	bool* pEdge, int* pIndex, const char** psId)
{
	/* Preserve focus order: edges follow nodes, irrespective of selection-array order. */
	bool bEdge = pState->iSelectedEdges > 0;
	int iCount = bEdge ? pState->iSelectedEdges : pState->iSelectedNodes;
	int iLast = (bEdge ? pState->iEdges : pState->iNodes) - 1;
	int iBest = -1;
	const char* sBest = NULL;
	for ( int i = 0; i < iCount; ++i ) {
		const char* sId;
		int iRet = xuiInternalFlowGraphGetSelectedId(pGraph, bEdge, i, &sId);
		if ( iRet != XUI_OK ) return iRet;
		int iIndex = bEdge ? xuiFlowGraphFindEdge(pGraph, sId) : xuiFlowGraphFindNode(pGraph, sId);
		if ( iIndex < 0 ) return iIndex;
		if ( iIndex > iBest ) {
			iBest = iIndex;
			sBest = sId;
			if ( iBest == iLast ) break;
		}
	}
	*pEdge = bEdge;
	*pIndex = iBest;
	*psId = sBest;
	return XUI_OK;
}

static int __xuiFlowGraphWidgetAccessibleFocus(xui_widget pWidget, uint64_t* pId, void* pUser)
{
	xui_flow_graph_widget_data_t* pData = pUser;
	if ( pId == NULL || pData == NULL || __xuiFlowGraphWidgetGetData(pWidget) != pData ||
	     pData->pGraph == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pId = XUI_FLOW_ACCESSIBLE_ROOT_ID;
	if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) != pWidget || !xuiInternalAccessibilityCanAct(pWidget) )
		return XUI_OK;

	xui_flow_graph_widget_state_t tState;
	bool bEdge;
	int iIndex;
	const char* sId;
	int iRet = xuiInternalFlowGraphGetWidgetState(pData->pGraph, &tState);
	if ( iRet == XUI_OK ) iRet = __xuiFlowGraphWidgetFocusItem(pData->pGraph, &tState, &bEdge, &iIndex, &sId);
	if ( iRet != XUI_OK || iIndex < 0 ) return iRet;
	iRet = __xuiFlowGraphWidgetSyncAccessibleItems(pData);
	return iRet == XUI_OK ? __xuiFlowGraphWidgetAccessibleId(pData, bEdge, iIndex, sId, pId) : iRet;
}

static int __xuiFlowGraphWidgetSyncFocus(xui_widget pWidget, xui_flow_graph_widget_data_t* pData,
	const xui_flow_graph_widget_state_t* pState, bool bNotify, bool bGraphReplaced)
{
	if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) != pWidget || !xuiInternalAccessibilityCanAct(pWidget) ) {
		pData->bAccessibleFocusTracked = false;
		return XUI_OK;
	}
	bool bEdge;
	int iIndex;
	const char* sId;
	uint64_t iSerial = 0u; /* The graph root, not a selectable item. */
	int iRet = __xuiFlowGraphWidgetFocusItem(pData->pGraph, pState, &bEdge, &iIndex, &sId);
	if ( iRet == XUI_OK && iIndex >= 0 )
		iRet = xuiInternalFlowGraphGetItemSerial(pData->pGraph, bEdge, iIndex, &iSerial);
	if ( iRet != XUI_OK ) return iRet;
	if ( bNotify && pData->bAccessibleFocusTracked &&
	     (iSerial != pData->iAccessibleFocusSerial || (iSerial != 0u &&
	      (bGraphReplaced || pState->iContentGeneration != pData->iAccessibleFocusGeneration))) )
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	pData->iAccessibleFocusSerial = iSerial;
	pData->iAccessibleFocusGeneration = pState->iContentGeneration;
	pData->bAccessibleFocusTracked = true;
	return XUI_OK;
}

static int __xuiFlowGraphWidgetSyncAccessibility(xui_widget pWidget, xui_flow_graph_widget_data_t* pData,
	const xui_flow_graph_widget_state_t* pState)
{
	/* A callback (even one that calls Update) must not consume a delta while the
	 * active drain can suppress its events. Publish it at the next update. */
	if ( pWidget->pContext->bAccessibilityFlushing ) return XUI_OK;
	const bool bGraphReplaced = pData->bAccessibleBindingChanged;
	const xui_flow_graph_widget_state_t* pLast = &pData->tLastGraphState;
	const bool bItemsReplaced = bGraphReplaced || pState->iContentGeneration != pLast->iContentGeneration;
	const bool bSelectionChanged = pState->iSelectedNodes != pLast->iSelectedNodes ||
		pState->iSelectedEdges != pLast->iSelectedEdges || pState->iNodeSelectionHash != pLast->iNodeSelectionHash ||
		pState->iEdgeSelectionHash != pLast->iEdgeSelectionHash ||
		(bItemsReplaced && (pState->iSelectedNodes != 0 || pState->iSelectedEdges != 0));
	if ( pData->arrAccessibleItems.Count != 0u ) {
		int iRet = __xuiFlowGraphWidgetSyncAccessibleItems(pData);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( bSelectionChanged || !pData->bAccessibleFocusTracked ) {
		int iRet = __xuiFlowGraphWidgetSyncFocus(pWidget, pData, pState, true, bGraphReplaced);
		if ( iRet != XUI_OK ) return iRet;
	}
	/* A removal followed by Undo can retire item identities without changing the counts. */
	const bool bTreeChanged = bItemsReplaced || pState->iNodes != pLast->iNodes || pState->iEdges != pLast->iEdges ||
		pState->iItemRemovalRevision != pLast->iItemRemovalRevision;
	xuiInternalAccessibilityQueue(pWidget, bTreeChanged ? XUI_ACCESSIBLE_EVENT_TREE_CHANGED : XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	if ( pState->iGeometryRevision != pLast->iGeometryRevision )
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	if ( bSelectionChanged ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	pData->tLastGraphState = *pState;
	pData->bAccessibleBindingChanged = false;
	return XUI_OK;
}

static int __xuiFlowGraphWidgetRefreshGraph(xui_widget pWidget, xui_flow_graph_widget_data_t* pData)
{
	xui_flow_graph_widget_state_t tState;
	int iRet = xuiInternalFlowGraphGetWidgetState(pData->pGraph, &tState);
	if ( iRet != XUI_OK ) return iRet;
	if ( !pData->bAccessibleBindingChanged && tState.iRevision == pData->tLastGraphState.iRevision ) {
		const bool bFocused = xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget;
		return bFocused != pData->bAccessibleFocusTracked ?
			__xuiFlowGraphWidgetSyncFocus(pWidget, pData, &tState, false, false) : XUI_OK;
	}
	iRet = __xuiFlowGraphWidgetSyncAccessibility(pWidget, pData, &tState);
	if ( iRet != XUI_OK ) return iRet;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiFlowGraphWidgetAccessibleScrollTo(xui_widget pWidget,
	xui_flow_graph_widget_data_t* pData, bool bEdge, int iIndex)
{
	xui_flow_viewport_t tViewport;
	xui_flow_node_info_t tNode;
	xui_flow_edge_info_t tEdge;
	xui_rect_t tContent;
	xui_rect_t tVisible;
	xui_rect_t tTarget;
	float fDeltaX;
	float fDeltaY;
	int iRet;

	tContent = xuiWidgetGetContentRect(pWidget);
	tVisible = __xuiFlowGraphWidgetVisibleContent(pWidget, tContent);
	if ( tVisible.fW <= 0.0f || tVisible.fH <= 0.0f ) return XUI_ERROR_INVALID_STATE;
	if ( !bEdge ) {
		iRet = xuiFlowGraphGetNode(pData->pGraph, iIndex, &tNode);
		if ( iRet != XUI_OK ) return XUI_ERROR_NOT_FOUND;
		tTarget = __xuiFlowGraphWidgetNodeRect(pData->pGraph, &tNode, tContent);
	} else {
		iRet = xuiFlowGraphGetEdge(pData->pGraph, iIndex, &tEdge);
		if ( iRet != XUI_OK || tEdge.iFromNode < 0 || tEdge.iToNode < 0 ) return XUI_ERROR_NOT_FOUND;
		tTarget = __xuiFlowGraphWidgetEdgeRect(pData->pGraph, &tEdge, tContent);
	}
	memset(&tViewport, 0, sizeof(tViewport));
	tViewport.iSize = sizeof(tViewport);
	iRet = xuiFlowGraphGetViewport(pData->pGraph, &tViewport);
	if ( iRet != XUI_OK ) return iRet;
	fDeltaX = tVisible.fX + tVisible.fW * 0.5f - (tTarget.fX + tTarget.fW * 0.5f);
	fDeltaY = tVisible.fY + tVisible.fH * 0.5f - (tTarget.fY + tTarget.fH * 0.5f);
	/* Avoid rewriting the viewport for rounding noise in projected route bounds. */
	if ( fabsf(fDeltaX) < 1.0f / 64.0f && fabsf(fDeltaY) < 1.0f / 64.0f ) {
		xui_rect_t tOverlap = xuiInternalRectIntersect(tTarget, tVisible);
		if ( tOverlap.fW > 0.0f && tOverlap.fH > 0.0f ) return XUI_OK;
	}
	tViewport.fPanX += fDeltaX / tViewport.fZoom;
	tViewport.fPanY += fDeltaY / tViewport.fZoom;
	iRet = xuiFlowGraphSetViewport(pData->pGraph, &tViewport);
	if ( iRet != XUI_OK ) return iRet;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiFlowGraphWidgetAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_flow_graph_widget_data_t* pData = (xui_flow_graph_widget_data_t*)pUser;
	xui_flow_node_info_t tNode;
	xui_flow_edge_info_t tEdge;
	bool bEdge;
	int iIndex;
	int iRet;

	(void)pPayload;
	if ( __xuiFlowGraphWidgetGetData(pWidget) != pData || pData->pGraph == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) )
		return XUI_ERROR_INVALID_STATE;
	if ( iNodeId == 0u || iNodeId == XUI_FLOW_ACCESSIBLE_ROOT_ID ) {
		return iAction == XUI_ACCESSIBLE_ACTION_FOCUS ?
			xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget) : XUI_ERROR_UNSUPPORTED;
	}
	iRet = __xuiFlowGraphWidgetResolveAccessibleItem(pData, iNodeId, &bEdge, &iIndex);
	if ( iRet != XUI_OK ) return iRet;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW ) {
		return __xuiFlowGraphWidgetAccessibleScrollTo(pWidget, pData, bEdge, iIndex);
	}
	if ( iAction != XUI_ACCESSIBLE_ACTION_FOCUS && iAction != XUI_ACCESSIBLE_ACTION_SET_SELECTION &&
	     iAction != XUI_ACCESSIBLE_ACTION_ACTIVATE ) return XUI_ERROR_UNSUPPORTED;
	iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	if ( iRet != XUI_OK || __xuiFlowGraphWidgetGetData(pWidget) != pData ) return iRet;
	/* Focus callbacks may remove the item or replace the model before selection. */
	iRet = __xuiFlowGraphWidgetResolveAccessibleItem(pData, iNodeId, &bEdge, &iIndex);
	if ( iRet != XUI_OK ) return iRet;
	if ( !bEdge ) {
		if ( xuiFlowGraphGetNode(pData->pGraph, iIndex, &tNode) != XUI_OK ) return XUI_ERROR_NOT_FOUND;
		iRet = __xuiFlowGraphWidgetSelectOnly(pData->pGraph, tNode.sId, false);
	} else {
		if ( xuiFlowGraphGetEdge(pData->pGraph, iIndex, &tEdge) != XUI_OK ) return XUI_ERROR_NOT_FOUND;
		iRet = __xuiFlowGraphWidgetSelectOnly(pData->pGraph, tEdge.sId, true);
	}
	if ( iRet != XUI_OK ) return iRet;
	return __xuiFlowGraphWidgetRefreshGraph(pWidget, pData);
}

/* Pure readiness participates in both widget and whole-Context retirement.
 * A config callback must not make its model lose the owning widget slot. */
static int __xuiFlowGraphWidgetDestroyReady(xui_widget widget,const void* raw)
{
    (void)widget;
    const xui_flow_graph_widget_data_t* data=raw;
    if(!data)return XUI_OK;
    if(data->bGraphMutationActive || xuiInternalFlowGraphIsValueCallbackActive(data->pGraph))return XUI_ERROR_BUSY;
    if(xuiFlowGraphIsOwned(data->pGraph)){
        xrtownershipref ref=xuiFlowGraphOwnership(data->pGraph);
        const xrtownershipquiescencev1* quiet=xuiFlowGraphOwnershipQuiescenceV1(ref);
        if(!quiet || quiet->Busy(ref.Data))return XUI_ERROR_BUSY;
    }
    return XUI_OK;
}

static void __xuiFlowGraphWidgetReleaseData(xui_flow_graph_widget_data_t* pData, int bDestroyGraph)
{
	if ( pData == NULL ) return;
	(void)__xuiFlowGraphWidgetRestoreDraggedNodes(pData);
	__xuiFlowGraphWidgetClearDrag(pData);
	__xuiFlowGraphWidgetClearNodeBuckets(pData);
	__xuiFlowGraphWidgetClearEdgeBuckets(pData);
	__xuiFlowGraphWidgetClearGridCache(pData);
	__xuiFlowGraphWidgetClearNodeCardStates(pData);
	__xuiFlowGraphWidgetClearEdgeLayerStates(pData);
	xrtArrayUnit(&pData->arrAccessibleItems);
	xrtMapUnit(&pData->arrAccessibleKeys[0]);
	xrtMapUnit(&pData->arrAccessibleKeys[1]);
	if ( bDestroyGraph && pData->pGraph != NULL ) xuiFlowGraphDestroy(pData->pGraph);
	memset(pData, 0, sizeof(*pData));
}

int xuiInternalFlowGraphWidgetPrepareModelRelease(xui_widget widget,xui_widget authority)
{
    /* Logical retirement clears public/stable part slots before physical
     * destruction. The native owner's part list still retains the real part. */
    if(!widget && authority){
        for(xui_widget part=authority->pFirstOwnedPart;part;part=part->pOwnedPartNext){
            if(part->pInitializedType && part->pInitializedType->sName &&
               strcmp(part->pInitializedType->sName,"flowgraph")==0){widget=part;break;}
        }
    }
    if(!widget)return XUI_OK;
    /* The native composite owns this physically live part through preparation,
     * including after logical retirement. Public GetData rejects that state. */
    if(!authority || widget->pInternalOwner!=authority || widget->pContext!=authority->pContext ||
       !(authority->bDestroyPending || authority->pContext->bCloseRequested || authority->pContext->bDestroying))
        return XUI_ERROR_INVALID_STATE;
    xui_flow_graph_widget_data_t* data=widget->pTypeData;
    if(!data || data->bOwnGraph)return XUI_ERROR_INVALID_STATE;
    int status=__xuiFlowGraphWidgetDestroyReady(widget,data);
    if(status!=XUI_OK)return status;
    data->bGraphMutationActive=1;
    status=__xuiFlowGraphWidgetRestoreDraggedNodes(data);
    if(status==XUI_OK){
        __xuiFlowGraphWidgetClearDrag(data);
        data->pGraph=NULL;
    }
    data->bGraphMutationActive=0;return status;
}

static int __xuiFlowGraphWidgetInitModel(xui_widget pWidget, void* pTypeData, const void* pCreateData, bool share)
{
	static const int arrEvents[] = {
		XUI_EVENT_POINTER_DOWN, XUI_EVENT_POINTER_MOVE, XUI_EVENT_POINTER_UP,
		XUI_EVENT_POINTER_WHEEL, XUI_EVENT_POINTER_LEAVE, XUI_EVENT_POINTER_CAPTURE_LOST,
		XUI_EVENT_KEY_DOWN, XUI_EVENT_CONTEXT_MENU, XUI_EVENT_FOCUS, XUI_EVENT_BLUR,
		XUI_EVENT_ENABLED_CHANGED, XUI_EVENT_VISIBLE_CHANGED
	};
	xui_flow_graph_widget_data_t* pData;
	const xui_flow_graph_desc_t* pDesc;
	int bCreatedGraph;
	int i;
	int iRet;

	if ( (pWidget == NULL) || (pTypeData == NULL) || !__xuiFlowGraphWidgetDescValid((const xui_flow_graph_desc_t*)pCreateData) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = (xui_flow_graph_widget_data_t*)pTypeData;
	pDesc = (const xui_flow_graph_desc_t*)pCreateData;
	if(pDesc && xuiInternalFlowGraphIsValueCallbackActive(pDesc->pGraph))return XUI_ERROR_BUSY;
	bCreatedGraph = 0;
	memset(pData, 0, sizeof(*pData));
	xuiXrtArrayInit(&pData->arrNodeBuckets, sizeof(xui_flow_graph_node_bucket_t));
	xuiXrtArrayInit(&pData->arrVisibleNodes, sizeof(int));
	xuiXrtArrayInit(&pData->arrNodeRects, sizeof(xui_rect_t));
	xuiXrtArrayInit(&pData->arrEdgeBuckets, sizeof(xui_flow_graph_edge_bucket_t));
	xuiXrtArrayInit(&pData->arrVisibleEdges, sizeof(xui_flow_graph_visible_edge_t));
	xuiXrtArrayInit(&pData->arrGridLines, sizeof(xui_flow_graph_grid_line_t));
	xuiXrtArrayInit(&pData->arrNodeCardStates, sizeof(xui_flow_graph_node_card_state_t));
	xuiXrtArrayInit(&pData->arrEdgeLayerStates, sizeof(xui_flow_graph_edge_layer_state_t));
	xuiXrtArrayInit(&pData->arrAccessibleItems, sizeof(xui_flow_graph_accessible_item_t));
	xuiXrtMapInit(&pData->arrAccessibleKeys[0], sizeof(uint64_t));
	xuiXrtMapInit(&pData->arrAccessibleKeys[1], sizeof(uint64_t));
	pData->iLastAccessibleId = XUI_FLOW_ACCESSIBLE_ROOT_ID;
	pData->iBackgroundColor = XUI_COLOR_RGBA(246, 248, 252, 255);
	pData->iGridColor = XUI_COLOR_RGBA(214, 220, 230, 120);
	pData->iNodeColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	pData->iSelectedNodeColor = XUI_COLOR_RGBA(226, 242, 255, 255);
	pData->iNodeBorderColor = XUI_COLOR_RGBA(74, 93, 118, 180);
	pData->iPortColor = XUI_COLOR_RGBA(42, 134, 230, 255);
	pData->iEdgeColor = XUI_COLOR_RGBA(86, 108, 134, 220);
	pData->iSelectedEdgeColor = XUI_COLOR_RGBA(26, 115, 232, 255);
	if ( pDesc != NULL ) {
		pData->iBackgroundColor = __xuiFlowGraphWidgetColor(pDesc->iBackgroundColor, pData->iBackgroundColor);
		pData->iGridColor = __xuiFlowGraphWidgetColor(pDesc->iGridColor, pData->iGridColor);
		pData->iNodeColor = __xuiFlowGraphWidgetColor(pDesc->iNodeColor, pData->iNodeColor);
		pData->iSelectedNodeColor = __xuiFlowGraphWidgetColor(pDesc->iSelectedNodeColor, pData->iSelectedNodeColor);
		pData->iNodeBorderColor = __xuiFlowGraphWidgetColor(pDesc->iNodeBorderColor, pData->iNodeBorderColor);
		pData->iPortColor = __xuiFlowGraphWidgetColor(pDesc->iPortColor, pData->iPortColor);
		pData->iEdgeColor = __xuiFlowGraphWidgetColor(pDesc->iEdgeColor, pData->iEdgeColor);
		pData->iSelectedEdgeColor = __xuiFlowGraphWidgetColor(pDesc->iSelectedEdgeColor, pData->iSelectedEdgeColor);
		if(!share){
			pData->pGraph = pDesc->pGraph;
			pData->bOwnGraph = pDesc->bOwnGraph;
		}
	}
	if(share){
		xrtownershipscope mutation={0};
		if(!xrtOwnershipMutationBegin(&mutation))return XUI_ERROR_INVALID_STATE;
		iRet=pDesc && pDesc->pGraph ? xuiFlowGraphShareOwned(pDesc->pGraph,&pData->pGraph):
			xuiFlowGraphCreateOwned(&pData->pGraph);
		if(iRet==XUI_OK){
			pData->bOwnGraph=1;
			/* Once the slot owns a model, checked widget retirement also
			 * handles a failure later in this constructor. */
			pWidget->pInitializedType=pWidget->pType;
		}
		if(!xrtOwnershipScopeEnd(&mutation))abort();
		if(iRet!=XUI_OK)return iRet;
	}else if ( pData->pGraph == NULL ) {
		iRet = xuiFlowGraphCreate(&pData->pGraph);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		pData->bOwnGraph = 1;
		bCreatedGraph = 1;
	}
	pData->iHoverType = XUI_FLOW_HIT_NONE;
	pData->iHoverNode = -1;
	pData->iHoverPort = -1;
	pData->iHoverEdge = -1;
	iRet = xuiInternalFlowGraphGetWidgetState(pData->pGraph, &pData->tLastGraphState);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 1);
	for ( i = 0; iRet == XUI_OK && i < (int)(sizeof(arrEvents) / sizeof(arrEvents[0])); ++i ) {
		iRet = xuiWidgetSetEventHandler(pWidget, arrEvents[i], __xuiFlowGraphWidgetEvent, NULL);
	}
	if ( iRet == XUI_OK ) {
		iRet = xuiWidgetSetAccessibilityProvider(pWidget, __xuiFlowGraphWidgetAccessibleCount,
			__xuiFlowGraphWidgetAccessibleGet, __xuiFlowGraphWidgetAccessibleAction, pData);
	}
	if ( iRet == XUI_OK ) iRet = xuiInternalAccessibilitySetFocusResolver(pWidget, __xuiFlowGraphWidgetAccessibleFocus);
	if ( iRet != XUI_OK && !share ) {
		__xuiFlowGraphWidgetReleaseData(pData, bCreatedGraph);
	}
	return iRet;
}

static int __xuiFlowGraphWidgetInit(xui_widget widget,void* data,const void* desc,void* user)
{(void)user;return __xuiFlowGraphWidgetInitModel(widget,data,desc,false);}

static int __xuiFlowGraphWidgetInitShared(xui_widget widget,void* data,const void* desc,void* user)
{(void)user;return __xuiFlowGraphWidgetInitModel(widget,data,desc,true);}

static int __xuiFlowGraphWidgetUpdate(xui_widget pWidget, float fDelta, void* pUser)
{
	xui_flow_graph_widget_data_t* pData;

	(void)fDelta;
	(void)pUser;
	pData = __xuiFlowGraphWidgetGetData(pWidget);
	if ( (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_OK;
	}
	if ( pData->tPointerOwner.bActive ) {
		bool bReplaced;
		int iRet = __xuiFlowGraphWidgetDragReplaced(pData, &bReplaced);
		if ( iRet != XUI_OK ) return iRet;
		if ( bReplaced ) return __xuiFlowGraphWidgetCancelDrag(pWidget, pData);
	}
	return __xuiFlowGraphWidgetRefreshGraph(pWidget, pData);
}

static void __xuiFlowGraphWidgetDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_flow_graph_widget_data_t* pData;

	(void)pUser;
	pData = (xui_flow_graph_widget_data_t*)pTypeData;
	if ( pData != NULL ) {
		if ( pWidget != NULL ) {
			(void)xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget),
				pWidget, &pData->tPointerOwner);
		}
		__xuiFlowGraphWidgetReleaseData(pData, pData->bOwnGraph);
	}
}

static bool __xuiFlowGraphWidgetTraceOwnership(xui_widget pWidget, const void* pTypeData,
	xrtownershipvisitor onVisit, void* pUser)
{
	(void)pWidget;
	const xui_flow_graph_widget_data_t* pData = pTypeData;
    if(!pData || !pData->bOwnGraph || !pData->pGraph)return true;
    if(xuiFlowGraphIsOwned(pData->pGraph)){
        /* This slot owns one model reference, not each of its value edges. */
        xrtownershipref ref=xuiFlowGraphOwnership(pData->pGraph);
        return ref.Data && onVisit && onVisit(ref,pUser);
    }
    return xuiFlowGraphTraceOwnedValues(pData->pGraph,onVisit,pUser);
}

static void __xuiFlowGraphWidgetDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_FILL;
	pLayout->iHeightMode = XUI_SIZE_FILL;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_CLIP;
	pLayout->iAlignX = XUI_ALIGN_STRETCH;
	pLayout->iAlignY = XUI_ALIGN_STRETCH;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiFlowGraphWidgetDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static void __xuiFlowGraphWidgetRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
{
	xui_style_property_info_t tInfo;

	if ( xuiStyleFindProperty(pContext, sName) != 0 ) {
		return;
	}
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.sName = sName;
	tInfo.iValueType = iValueType;
	tInfo.iDirtyFlags = iDirtyFlags;
	tInfo.iFlags = iFlags;
	tInfo.pWidgetType = pType;
	(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
}

static void __xuiFlowGraphWidgetRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	int i;
	uint32_t iPaintDirty;

	iPaintDirty = XUI_WIDGET_DIRTY_STYLE | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiFlowGraphWidgetRegisterStyleProperty(pContext, pType, "flowgraph.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiFlowGraphWidgetRegisterStyleProperty(pContext, pType, "flowgraph.grid.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiFlowGraphWidgetRegisterStyleProperty(pContext, pType, "flowgraph.node.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiFlowGraphWidgetRegisterStyleProperty(pContext, pType, "flowgraph.node.selected_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiFlowGraphWidgetRegisterStyleProperty(pContext, pType, "flowgraph.node.border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiFlowGraphWidgetRegisterStyleProperty(pContext, pType, "flowgraph.port.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiFlowGraphWidgetRegisterStyleProperty(pContext, pType, "flowgraph.edge.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiFlowGraphWidgetRegisterStyleProperty(pContext, pType, "flowgraph.edge.selected_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	for ( i = 0; i < XUI_FLOW_COLOR_COUNT; i++ )
		__xuiFlowGraphWidgetRegisterStyleProperty(pContext, pType, g_xuiFlowExtraColors[i].sName, XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
}

XUI_API xui_widget_type xuiFlowGraphGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "flowgraph");
	if ( pType != NULL ) {
		__xuiFlowGraphWidgetRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "flowgraph";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_flow_graph_widget_data_t);
	tDesc.onInit = __xuiFlowGraphWidgetInit;
	tDesc.onDestroy = __xuiFlowGraphWidgetDestroy;
	tDesc.onCacheRender = __xuiFlowGraphWidgetCacheRender;
	tDesc.onUpdate = __xuiFlowGraphWidgetUpdate;
	__xuiFlowGraphWidgetDefaultLayout(&tDesc.tLayout);
	__xuiFlowGraphWidgetDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet == XUI_OK ) {
		pType->onTraceOwnership = __xuiFlowGraphWidgetTraceOwnership;
		pType->onDestroyReady = __xuiFlowGraphWidgetDestroyReady;
		__xuiFlowGraphWidgetRegisterStyleProperties(pContext, pType);
	}
	return (iRet == XUI_OK) ? pType : NULL;
}

XUI_API int xuiFlowGraphWidgetCreate(xui_context pContext, xui_widget* ppWidget, const xui_flow_graph_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( (ppWidget == NULL) || !__xuiFlowGraphWidgetDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if(pDesc && xuiInternalFlowGraphIsValueCallbackActive(pDesc->pGraph))return XUI_ERROR_BUSY;
	*ppWidget = NULL;
	pType = xuiFlowGraphGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiFlowGraphWidgetCreateShared(xui_context context,xui_widget* output,const xui_flow_graph_desc_t* desc)
{
    if(!output)return XUI_ERROR_INVALID_ARGUMENT;
    *output=NULL;
    if(!xuiInternalContextIsValid(context) || !__xuiFlowGraphWidgetDescValid(desc) || (desc && desc->bOwnGraph))
        return XUI_ERROR_INVALID_ARGUMENT;
    if(context->pOwnedProxy && !xuiInternalProxyCreator(context->pOwnedProxy))return XUI_ERROR_BUSY;
    xui_widget_type type=xuiFlowGraphGetType(context);
    if(!type)return XUI_ERROR_NOT_INITIALIZED;
    if(type->onInit!=__xuiFlowGraphWidgetInit)return XUI_ERROR_INVALID_STATE;
    return xuiInternalWidgetCreateTypedWithInit(context,type,output,desc,__xuiFlowGraphWidgetInitShared);
}

XUI_API xui_flow_graph xuiFlowGraphWidgetGetGraph(xui_widget pWidget)
{
	xui_flow_graph_widget_data_t* pData;

	pData = __xuiFlowGraphWidgetGetData(pWidget);
	if(pData && __xuiFlowGraphWidgetDestroyReady(pWidget,pData)!=XUI_OK){
		if(!xrtGetError())xrtSetErrorInfo(XERR_STATE,"xui.flow_graph",XUI_ERROR_BUSY,"FlowGraph widget model is busy");
		return NULL;
	}
	return (pData != NULL) ? pData->pGraph : NULL;
}

static int __xuiFlowGraphWidgetSetGraph(xui_widget pWidget, xui_flow_graph pGraph, int bOwnGraph,xui_widget authority,bool* installed,bool* published)
{
	xui_flow_graph_widget_data_t* pData;
	int iRet;
    int cleanupStatus=XUI_OK;xerror* cleanupError=NULL;
    if(installed)*installed=false;
    if(published)*published=false;

	pData = __xuiFlowGraphWidgetGetData(pWidget);
	if ( pData == NULL || pGraph == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if(pWidget->pInternalOwner && pWidget->pInternalOwner!=authority)return XUI_ERROR_INVALID_STATE;
	if(__xuiFlowGraphWidgetDestroyReady(pWidget,pData)!=XUI_OK ||
	   xuiInternalFlowGraphIsValueCallbackActive(pGraph))return XUI_ERROR_BUSY;
    if(xuiFlowGraphIsOwned(pGraph) && !xuiFlowGraphOwnershipReadReady(xuiFlowGraphOwnership(pGraph)))return XUI_ERROR_INVALID_STATE;
	xui_call_scope_t scope={0};
	iRet=xuiCallScopeBegin(pWidget->pContext,&scope);
	if(iRet!=XUI_OK)return iRet;
	pData->bGraphMutationActive=1;
	iRet = __xuiFlowGraphWidgetRestoreDraggedNodes(pData);
	if ( iRet != XUI_OK ) {
		goto finish;
	}
	__xuiFlowGraphWidgetClearDrag(pData);
	iRet = xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget), pWidget,
		&pData->tPointerOwner);
	if ( iRet != XUI_OK ) {
		goto finish;
	}
	if(!xuiInternalWidgetIsValid(pWidget)){iRet=XUI_ERROR_INVALID_STATE;goto finish;}
	__xuiFlowGraphWidgetClearNodeBuckets(pData);
	__xuiFlowGraphWidgetClearEdgeBuckets(pData);
	__xuiFlowGraphWidgetClearGridCache(pData);
	__xuiFlowGraphWidgetClearNodeCardStates(pData);
	__xuiFlowGraphWidgetClearEdgeLayerStates(pData);
	if(!xuiInternalWidgetIsValid(pWidget)){iRet=XUI_ERROR_INVALID_STATE;goto finish;}
	if ( pData->bOwnGraph && (pData->pGraph != NULL) && (pData->pGraph != pGraph) ) {
        bool consumed=false;
        if(xuiFlowGraphIsOwned(pData->pGraph))cleanupStatus=xuiFlowGraphReleaseOwnerChecked(pData->pGraph,&consumed);
        else{cleanupStatus=xuiFlowGraphDestroyChecked(pData->pGraph);consumed=cleanupStatus==XUI_OK;}
        cleanupError=xrtTakeError();
        if(cleanupStatus==XUI_OK && cleanupError)cleanupStatus=XUI_ERROR_CALLBACK_FAILED;
        if(!consumed){iRet=cleanupStatus;goto finish;}
        pData->pGraph=NULL;pData->bOwnGraph=0;
	}
    if(installed && bOwnGraph && (pData->pGraph!=pGraph || !pData->bOwnGraph))*installed=true;
	if ( pData->pGraph != pGraph ) {
		__xuiFlowGraphWidgetClearAccessibleItems(pData);
		pData->bAccessibleBindingChanged = true;
	}
	pData->pGraph = pGraph;
	pData->bOwnGraph = bOwnGraph ? 1 : 0;
	++pData->iGraphBindingRevision;
    if(published)*published=true;
	pData->iHoverType = XUI_FLOW_HIT_NONE;
	pData->iHoverNode = -1;
	pData->iHoverPort = -1;
	pData->iHoverEdge = -1;
	xui_flow_graph_widget_state_t tState;
	iRet = xuiInternalFlowGraphGetWidgetState(pGraph, &tState);
	if ( iRet != XUI_OK ) goto finish;
	iRet = __xuiFlowGraphWidgetSyncAccessibility(pWidget, pData, &tState);
	if ( iRet != XUI_OK ) goto finish;
	iRet=xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
finish:
	pData->bGraphMutationActive=0;
    xerror* first=NULL;
    if(cleanupStatus!=XUI_OK){iRet=cleanupStatus;xrtClearError();first=cleanupError;cleanupError=NULL;}
    else if(iRet!=XUI_OK)first=xrtTakeError();
    xrtErrorFree(cleanupError);
	iRet=xuiInternalCallScopeEndOutcome(&scope,iRet,&first);
	xrtSetErrorTake(first);return iRet;
}

int xuiInternalFlowGraphWidgetSetGraph(xui_widget widget,xui_flow_graph graph,int ownGraph,xui_widget authority)
{return __xuiFlowGraphWidgetSetGraph(widget,graph,ownGraph,authority,NULL,NULL);}

int xuiInternalFlowGraphWidgetSetGraphPublished(xui_widget widget,xui_flow_graph graph,int ownGraph,xui_widget authority,bool* published)
{return __xuiFlowGraphWidgetSetGraph(widget,graph,ownGraph,authority,NULL,published);}

XUI_API int xuiFlowGraphWidgetSetGraph(xui_widget widget,xui_flow_graph graph,int ownGraph)
{return xuiInternalFlowGraphWidgetSetGraph(widget,graph,ownGraph,NULL);}

XUI_API int xuiFlowGraphWidgetGetGraphOwned(xui_widget widget,xui_flow_graph* output)
{
    if(!output)return XUI_ERROR_INVALID_ARGUMENT;
    xui_flow_graph_widget_data_t* data=__xuiFlowGraphWidgetGetData(widget);
    if(!data || !data->pGraph)return XUI_ERROR_INVALID_ARGUMENT;
    if(__xuiFlowGraphWidgetDestroyReady(widget,data)!=XUI_OK)return XUI_ERROR_BUSY;
    if(!data->bOwnGraph && !xuiFlowGraphIsOwned(data->pGraph))return XUI_ERROR_INVALID_STATE;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(widget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->bGraphMutationActive=1;
    xui_flow_graph held=NULL;
    status=xuiInternalFlowGraphPromoteOwned(data->pGraph);
    if(status==XUI_OK)status=xuiFlowGraphShareOwned(data->pGraph,&held);
    data->bGraphMutationActive=0;
    xerror* first=status!=XUI_OK ? xrtTakeError():NULL;
    status=xuiInternalCallScopeEndOutcome(&scope,status,&first);
    if(status==XUI_OK)*output=held;
    else if(held){(void)xuiFlowGraphReleaseChecked(held);xrtClearError();}
    xrtSetErrorTake(first);return status;
}

XUI_API int xuiFlowGraphWidgetSetGraphShared(xui_widget widget,xui_flow_graph graph)
{
    xui_flow_graph_widget_data_t* data=__xuiFlowGraphWidgetGetData(widget);
    if(!data || !graph)return XUI_ERROR_INVALID_ARGUMENT;
    if(widget->pInternalOwner)return XUI_ERROR_INVALID_STATE;
    if(__xuiFlowGraphWidgetDestroyReady(widget,data)!=XUI_OK || xuiInternalFlowGraphIsValueCallbackActive(graph))return XUI_ERROR_BUSY;
    if(!xuiFlowGraphIsOwned(graph))return XUI_ERROR_INVALID_ARGUMENT;
    if(!xuiFlowGraphOwnershipReadReady(xuiFlowGraphOwnership(graph)))return XUI_ERROR_INVALID_STATE;
    if(data->pGraph==graph && data->bOwnGraph)return XUI_OK;
    xui_flow_graph held=NULL;int status=xuiFlowGraphShareOwned(graph,&held);
    if(status!=XUI_OK)return status;
    bool installed=false;
    status=__xuiFlowGraphWidgetSetGraph(widget,held,1,NULL,&installed,NULL);
    if(!installed){
        xerror* first=xrtTakeError();
        int dropped=xuiFlowGraphReleaseChecked(held);xerror* secondary=xrtTakeError();
        if(status==XUI_OK && (dropped!=XUI_OK || secondary)){
            status=dropped!=XUI_OK ? dropped:XUI_ERROR_CALLBACK_FAILED;
            xrtErrorFree(first);first=secondary;secondary=NULL;
        }
        xrtErrorFree(secondary);xrtSetErrorTake(first);
    }
    return status;
}

XUI_API int xuiFlowGraphWidgetSetContextMenuOwned(xui_widget pWidget, xui_flow_context_proc onContext, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_flow_graph_widget_data_t* pData = __xuiFlowGraphWidgetGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t ownedUpdate={0};
    int ownedStatus=xuiInternalCallbackUpdateBegin(pWidget,&pData->onContext,onContext!=NULL,pUser,pOwner,&ownedUpdate);
    if(ownedStatus!=XUI_OK)return ownedStatus;
    pData->onContext = onContext;
	pData->pContextUser = pUser;
    xuiInternalCallbackUpdatePublish(&ownedUpdate);
	return xuiInternalCallbackUpdateEnd(&ownedUpdate,XUI_OK);
}

XUI_API int xuiFlowGraphWidgetSetContextMenu(xui_widget pWidget, xui_flow_context_proc onContext, void* pUser)
{
	xui_flow_graph_widget_data_t* pData = __xuiFlowGraphWidgetGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if(xuiInternalCallbackSlotOwned(pWidget,&pData->onContext))return xuiFlowGraphWidgetSetContextMenuOwned(pWidget,onContext,pUser,NULL);
    pData->onContext = onContext;
	pData->pContextUser = pUser;
	return XUI_OK;
}

static int __xuiFlowGraphWidgetHitTestLocal(xui_widget pWidget, float fX, float fY, xui_flow_hit_t* pHit)
{
	xui_flow_graph_widget_data_t* pData;
	xui_flow_graph pGraph;
	xui_rect_t tContent;
	xui_rect_t tNodeRect;
	xui_rect_t tPortRect;
	xui_flow_graph_node_bucket_t* pBucket;
	xui_flow_graph_edge_bucket_t* pEdgeBucket;
	int* pNodeIndex;
	float fPortX;
	float fPortY;
	int i;
	int j;
	int iBucket;
	int iEdgeBucket;
	int iPortCount;
	int iRet;

	if ( (pHit == NULL) || !xuiInternalWidgetIsValid(pWidget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiFlowGraphWidgetGetData(pWidget);
	if ( (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if(__xuiFlowGraphWidgetDestroyReady(pWidget,pData)!=XUI_OK)return XUI_ERROR_BUSY;
	__xuiFlowGraphWidgetSetHit(pHit, XUI_FLOW_HIT_NONE, -1, -1, -1, (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f}, fX, fY);
	pGraph = pData->pGraph;
	tContent = xuiWidgetGetContentRect(pWidget);
	if ( !__xuiFlowGraphWidgetPointInRect(tContent, fX, fY) ) {
		return XUI_OK;
	}

	iRet = __xuiFlowGraphWidgetRebuildNodeBuckets(pData, tContent);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iBucket = __xuiFlowGraphWidgetBucketIndex(pData, fX, fY);
	if ( iBucket >= 0 && (uint32_t)iBucket < pData->arrNodeBuckets.Count ) {
		pBucket = (xui_flow_graph_node_bucket_t*)xuiXrtArrayGet(&pData->arrNodeBuckets, (uint32_t)iBucket + 1u);
		for ( i = (int)pBucket->arrNodes.Count; i >= 1; --i ) {
			pNodeIndex = (int*)xuiXrtArrayGet(&pBucket->arrNodes, (uint32_t)i);
			if ( pNodeIndex == NULL ) {
				continue;
			}
			tNodeRect = *(const xui_rect_t*)xuiXrtArrayGet(&pData->arrNodeRects, (uint32_t)*pNodeIndex + 1u);
			iPortCount = (fabsf(fX - tNodeRect.fX) <= 8.0f ||
				fabsf(fX - (tNodeRect.fX + tNodeRect.fW)) <= 8.0f)
				? xuiFlowGraphGetNodePortCount(pGraph, *pNodeIndex) : 0;
			for ( j = 0; j < iPortCount; ++j ) {
				__xuiFlowGraphWidgetPortCenterInRect(pGraph, *pNodeIndex, j, iPortCount, tNodeRect, &fPortX, &fPortY);
				tPortRect = (xui_rect_t){fPortX - 7.0f, fPortY - 7.0f, 14.0f, 14.0f};
				if ( __xuiFlowGraphWidgetPointInRect(tPortRect, fX, fY) ) {
					__xuiFlowGraphWidgetSetHit(pHit, XUI_FLOW_HIT_PORT, *pNodeIndex, j, -1, tPortRect, fX, fY);
					return XUI_OK;
				}
			}
			if ( __xuiFlowGraphWidgetPointInRect(tNodeRect, fX, fY) ) {
				__xuiFlowGraphWidgetSetHit(pHit, XUI_FLOW_HIT_NODE, *pNodeIndex, -1, -1, tNodeRect, fX, fY);
				return XUI_OK;
			}
		}
	}

	iRet = __xuiFlowGraphWidgetRebuildEdgeBuckets(pData, tContent);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iEdgeBucket = __xuiFlowGraphWidgetEdgeBucketIndex(pData, fX, fY);
	if ( iEdgeBucket >= 0 && (uint32_t)iEdgeBucket < pData->arrEdgeBuckets.Count ) {
		pEdgeBucket = (xui_flow_graph_edge_bucket_t*)xuiXrtArrayGet(&pData->arrEdgeBuckets, (uint32_t)iEdgeBucket + 1u);
		for ( i = (int)pEdgeBucket->arrEdges.Count; i >= 1; --i ) {
			const int* pIndex = xuiXrtArrayGet(&pEdgeBucket->arrEdges, (uint32_t)i);
			const xui_flow_graph_visible_edge_t* pVisible = xuiXrtArrayGet(&pData->arrVisibleEdges, (uint32_t)*pIndex);
			if ( __xuiFlowGraphWidgetDistanceToRoute(fX, fY, &pVisible->tRoute) <= 6.0f ) {
				tPortRect = __xuiFlowGraphWidgetRouteBounds(&pVisible->tRoute);
				__xuiFlowGraphWidgetSetHit(pHit, XUI_FLOW_HIT_EDGE, -1, -1, pVisible->iEdge, tPortRect, fX, fY);
				return XUI_OK;
			}
		}
	}

	__xuiFlowGraphWidgetSetHit(pHit, XUI_FLOW_HIT_BACKGROUND, -1, -1, -1, tContent, fX, fY);
	return XUI_OK;
}

XUI_API int xuiFlowGraphWidgetHitTest(xui_widget pWidget, float fX, float fY, xui_flow_hit_t* pHit)
{
	float fLocalX;
	float fLocalY;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiFlowGraphWidgetPointToLocal(pWidget, fX, fY, &fLocalX, &fLocalY);
	return __xuiFlowGraphWidgetHitTestLocal(pWidget, fLocalX, fLocalY, pHit);
}

XUI_API int xuiFlowGraphWidgetGetHoverHit(xui_widget pWidget, xui_flow_hit_t* pHit)
{
	xui_flow_graph_widget_data_t* pData;

	if ( pHit == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiFlowGraphWidgetGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if(__xuiFlowGraphWidgetDestroyReady(pWidget,pData)!=XUI_OK)return XUI_ERROR_BUSY;
	memset(pHit, 0, sizeof(*pHit));
	pHit->iSize = sizeof(*pHit);
	pHit->iType = pData->iHoverType;
	pHit->iNode = pData->iHoverNode;
	pHit->iPort = pData->iHoverPort;
	pHit->iEdge = pData->iHoverEdge;
	return XUI_OK;
}

static int __xuiFlowGraphWidgetSelectHit(xui_widget pWidget, xui_flow_graph pGraph,
	const xui_flow_hit_t* pHit, uint32_t iModifiers)
{
	xui_flow_node_info_t tNode;
	xui_flow_edge_info_t tEdge;
	int bToggle;
	int bSelected;
	int iRet = XUI_OK;

	bToggle = ((iModifiers & (XUI_MOD_CTRL | XUI_MOD_SHIFT)) != 0u) ? 1 : 0;
	if ( pHit->iType == XUI_FLOW_HIT_PORT || pHit->iType == XUI_FLOW_HIT_NODE ) {
		iRet = xuiFlowGraphGetNode(pGraph, pHit->iNode, &tNode);
		if ( iRet == XUI_OK ) {
			if ( bToggle ) {
				bSelected = !xuiFlowGraphIsNodeSelected(pGraph, tNode.sId);
				iRet = xuiFlowGraphSelectNode(pGraph, tNode.sId, bSelected);
			} else {
				iRet = __xuiFlowGraphWidgetSelectOnly(pGraph, tNode.sId, false);
			}
		}
	} else if ( pHit->iType == XUI_FLOW_HIT_EDGE ) {
		iRet = xuiFlowGraphGetEdge(pGraph, pHit->iEdge, &tEdge);
		if ( iRet == XUI_OK ) {
			if ( bToggle ) {
				bSelected = !xuiFlowGraphIsEdgeSelected(pGraph, tEdge.sId);
				iRet = xuiFlowGraphSelectEdge(pGraph, tEdge.sId, bSelected);
			} else {
				iRet = __xuiFlowGraphWidgetSelectOnly(pGraph, tEdge.sId, true);
			}
		}
	} else if ( !bToggle ) {
		iRet = xuiFlowGraphClearSelection(pGraph);
	}
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiFlowGraphWidgetSelectOnly(xui_flow_graph pGraph, const char* sId, bool bEdge)
{
	/* Selecting is the only allocation-prone step. Preserve the old selection until it succeeds. */
	int iRet = bEdge ? xuiFlowGraphSelectEdge(pGraph, sId, 1) : xuiFlowGraphSelectNode(pGraph, sId, 1);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	for ( int iKind = 0; iKind < 2; ++iKind ) {
		const bool bSelectedEdge = iKind != 0;
		const int iCount = bSelectedEdge ? xuiFlowGraphGetSelectedEdgeCount(pGraph) : xuiFlowGraphGetSelectedNodeCount(pGraph);
		for ( int i = iCount - 1; i >= 0; --i ) {
			const char* sSelected;
			iRet = xuiInternalFlowGraphGetSelectedId(pGraph, bSelectedEdge, i, &sSelected);
			if ( iRet != XUI_OK ) return iRet;
			if ( bSelectedEdge == bEdge && strcmp(sSelected, sId) == 0 ) continue;
			iRet = bSelectedEdge ? xuiFlowGraphSelectEdge(pGraph, sSelected, 0) :
				xuiFlowGraphSelectNode(pGraph, sSelected, 0);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiFlowGraphWidgetCaptureDrag(xui_widget pWidget,
	xui_flow_graph_widget_data_t* pData, const xui_event_t* pEvent)
{
	int iRet = xuiInternalFlowGraphGetContentGeneration(pData->pGraph, &pData->iDragContentGeneration);
	if ( iRet == XUI_OK ) {
		iRet = xuiInternalPointerOwnerBegin(xuiWidgetGetContext(pWidget), pWidget, pEvent, &pData->tPointerOwner);
	}
	if ( iRet != XUI_OK ) __xuiFlowGraphWidgetClearDrag(pData);
	return iRet;
}

static int __xuiFlowGraphWidgetStartNodeDrag(xui_widget pWidget,
	xui_flow_graph_widget_data_t* pData, const xui_flow_hit_t* pHit,
	const xui_event_t* pEvent)
{
	xui_flow_graph_drag_node_t* arrNodes;
	xui_flow_node_info_t tNode;
	int i;
	int iCount;
	int iSelectedCount;
	int iDragCount;
	int iRet;

	if ( (pData == NULL) || (pData->pGraph == NULL) || (pHit == NULL) || (pHit->iNode < 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiFlowGraphGetNode(pData->pGraph, pHit->iNode, &tNode);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	__xuiFlowGraphWidgetClearDrag(pData);
	iSelectedCount = xuiFlowGraphGetSelectedNodeCount(pData->pGraph);
	iDragCount = (xuiFlowGraphIsNodeSelected(pData->pGraph, tNode.sId) && (iSelectedCount > 1)) ? iSelectedCount : 1;
	arrNodes = (xui_flow_graph_drag_node_t*)xrtMalloc(sizeof(*arrNodes) * (size_t)iDragCount);
	if ( arrNodes == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	memset(arrNodes, 0, sizeof(*arrNodes) * (size_t)iDragCount);
	if ( iDragCount == 1 ) {
		arrNodes[0].sId = __xuiFlowGraphWidgetCopyString(tNode.sId);
		arrNodes[0].fStartX = tNode.fX;
		arrNodes[0].fStartY = tNode.fY;
		if ( arrNodes[0].sId == NULL ) {
			xrtFree(arrNodes);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	} else {
		iCount = xuiFlowGraphGetNodeCount(pData->pGraph);
		iDragCount = 0;
		for ( i = 0; i < iCount; ++i ) {
			if ( xuiFlowGraphGetNode(pData->pGraph, i, &tNode) != XUI_OK ) {
				continue;
			}
			if ( !xuiFlowGraphIsNodeSelected(pData->pGraph, tNode.sId) ) {
				continue;
			}
			arrNodes[iDragCount].sId = __xuiFlowGraphWidgetCopyString(tNode.sId);
			if ( arrNodes[iDragCount].sId == NULL ) {
				pData->arrDragNodes = arrNodes;
				pData->iDragNodeCount = iDragCount;
				__xuiFlowGraphWidgetClearDrag(pData);
				return XUI_ERROR_OUT_OF_MEMORY;
			}
			arrNodes[iDragCount].fStartX = tNode.fX;
			arrNodes[iDragCount].fStartY = tNode.fY;
			iDragCount++;
		}
	}
	pData->arrDragNodes = arrNodes;
	pData->iDragNodeCount = iDragCount;
	pData->bDraggingNode = 1;
	pData->fDragStartX = pHit->fX;
	pData->fDragStartY = pHit->fY;
	return __xuiFlowGraphWidgetCaptureDrag(pWidget, pData, pEvent);
}

static int __xuiFlowGraphWidgetApplyNodeDrag(xui_flow_graph_widget_data_t* pData, float fX, float fY)
{
	xui_flow_viewport_t tViewport;
	float fDeltaX;
	float fDeltaY;
	float fZoom;
	int i;
	int iRet;

	if ( (pData == NULL) || !pData->bDraggingNode || (pData->arrDragNodes == NULL) || (pData->iDragNodeCount <= 0) || (pData->pGraph == NULL) ) {
		return XUI_OK;
	}
	memset(&tViewport, 0, sizeof(tViewport));
	tViewport.iSize = sizeof(tViewport);
	iRet = xuiFlowGraphGetViewport(pData->pGraph, &tViewport);
	if ( iRet != XUI_OK ) return iRet;
	fZoom = (tViewport.fZoom > 0.001f) ? tViewport.fZoom : 1.0f;
	fDeltaX = (fX - pData->fDragStartX) / fZoom;
	fDeltaY = (fY - pData->fDragStartY) / fZoom;
	for ( i = 0; i < pData->iDragNodeCount; ++i ) {
		iRet = xuiFlowGraphSetNodePosition(pData->pGraph, pData->arrDragNodes[i].sId,
			pData->arrDragNodes[i].fStartX + fDeltaX,
			pData->arrDragNodes[i].fStartY + fDeltaY);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiFlowGraphWidgetFinishNodeDrag(xui_flow_graph_widget_data_t* pData)
{
	xui_flow_move_node_record_t* pRecords;
	xui_flow_node_info_t tNode;
	int i;
	int iNode;
	int iRecordCount;
	int iRet;

	if ( (pData == NULL) || !pData->bDraggingNode || (pData->pGraph == NULL) ) {
		return XUI_OK;
	}
	pRecords = (xui_flow_move_node_record_t*)xrtMalloc(sizeof(*pRecords) * (size_t)pData->iDragNodeCount);
	if ( pRecords == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	memset(pRecords, 0, sizeof(*pRecords) * (size_t)pData->iDragNodeCount);
	iRecordCount = 0;
	for ( i = 0; i < pData->iDragNodeCount; ++i ) {
		if ( pData->arrDragNodes[i].sId == NULL ) {
			continue;
		}
		iNode = xuiFlowGraphFindNode(pData->pGraph, pData->arrDragNodes[i].sId);
		if ( iNode < 0 ) {
			continue;
		}
		memset(&tNode, 0, sizeof(tNode));
		tNode.iSize = sizeof(tNode);
		iRet = xuiFlowGraphGetNode(pData->pGraph, iNode, &tNode);
		if ( iRet != XUI_OK ) {
			xrtFree(pRecords);
			return iRet;
		}
		pRecords[iRecordCount].iSize = sizeof(pRecords[iRecordCount]);
		pRecords[iRecordCount].sId = pData->arrDragNodes[i].sId;
		pRecords[iRecordCount].fOldX = pData->arrDragNodes[i].fStartX;
		pRecords[iRecordCount].fOldY = pData->arrDragNodes[i].fStartY;
		pRecords[iRecordCount].fNewX = tNode.fX;
		pRecords[iRecordCount].fNewY = tNode.fY;
		iRecordCount++;
	}
	iRet = XUI_OK;
	if ( iRecordCount > 0 ) {
		iRet = xuiFlowGraphCommandRecordMoveNodes(pData->pGraph, pRecords, iRecordCount);
	}
	xrtFree(pRecords);
	return iRet;
}

static int __xuiFlowGraphWidgetStartMarquee(xui_widget pWidget,
	xui_flow_graph_widget_data_t* pData, float fX, float fY,
	uint32_t iModifiers, const xui_event_t* pEvent)
{
	if ( (pWidget == NULL) || (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiFlowGraphWidgetClearDrag(pData);
	pData->bDraggingMarquee = 1;
	pData->iMarqueeModifiers = iModifiers;
	pData->fDragStartX = fX;
	pData->fDragStartY = fY;
	pData->fDragCurrentX = fX;
	pData->fDragCurrentY = fY;
	return __xuiFlowGraphWidgetCaptureDrag(pWidget, pData, pEvent);
}

static int __xuiFlowGraphWidgetUpdateMarquee(xui_widget pWidget, xui_flow_graph_widget_data_t* pData, float fX, float fY)
{
	if ( (pWidget == NULL) || (pData == NULL) || !pData->bDraggingMarquee ) {
		return XUI_OK;
	}
	pData->fDragCurrentX = fX;
	pData->fDragCurrentY = fY;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiFlowGraphWidgetMarqueeContains(xui_flow_graph pGraph, const xui_flow_node_info_t* pNode,
	xui_rect_t tContent, xui_rect_t tMarquee)
{
	xui_rect_t tOverlap = xuiInternalRectIntersect(tMarquee, __xuiFlowGraphWidgetNodeRect(pGraph, pNode, tContent));
	return tOverlap.fW > 0 && tOverlap.fH > 0;
}

static int __xuiFlowGraphWidgetFinishMarquee(xui_widget pWidget, xui_flow_graph_widget_data_t* pData)
{
	typedef struct {
		const char* sId;
		int bSelected;
	} xui_flow_marquee_target_t;
	xui_flow_graph pGraph;
	xui_flow_node_info_t tNode;
	xui_rect_t tContent;
	xui_rect_t tVisible;
	xui_rect_t tMarquee;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pGraph == NULL) || !pData->bDraggingMarquee ) {
		return XUI_OK;
	}
	tContent = xuiWidgetGetContentRect(pWidget);
	tVisible = __xuiFlowGraphWidgetVisibleContent(pWidget, tContent);
	if ( tVisible.fW <= 0 || tVisible.fH <= 0 ) return XUI_OK;
	tMarquee = __xuiFlowGraphWidgetRectFromPoints(pData->fDragStartX, pData->fDragStartY, pData->fDragCurrentX, pData->fDragCurrentY);
	if ( (tMarquee.fW < 2.0f) || (tMarquee.fH < 2.0f) ) {
		return (pData->iMarqueeModifiers & (XUI_MOD_CTRL | XUI_MOD_SHIFT)) != 0u
			? XUI_OK : xuiFlowGraphClearSelection(pData->pGraph);
	}
	/* Capture can extend the marquee past the rendered canvas. */
	tMarquee = xuiInternalRectIntersect(tMarquee, tVisible);
	if ( tMarquee.fW <= 0 || tMarquee.fH <= 0 ) return XUI_OK;
	pGraph = pData->pGraph;
	iRet = __xuiFlowGraphWidgetRebuildNodeBuckets(pData, tContent);
	if ( iRet != XUI_OK ) return iRet;
	const int bToggle = (pData->iMarqueeModifiers & XUI_MOD_SHIFT) != 0u;
	const int bReplace = (pData->iMarqueeModifiers & (XUI_MOD_CTRL | XUI_MOD_SHIFT)) == 0u;
	const int iOriginalNodes = bReplace ? xuiFlowGraphGetSelectedNodeCount(pGraph) : 0;
	xarray arrTargets;
	xuiXrtArrayInit(&arrTargets, sizeof(xui_flow_marquee_target_t));
	for ( uint32_t i = 1u; i <= pData->arrVisibleNodes.Count; ++i ) {
		const int* pIndex = xuiXrtArrayGet(&pData->arrVisibleNodes, i);
		iRet = xuiFlowGraphGetNode(pGraph, *pIndex, &tNode);
		if ( iRet != XUI_OK ) goto done;
		if ( !__xuiFlowGraphWidgetMarqueeContains(pGraph, &tNode, tContent, tMarquee) ) continue;
		uint32_t iPos = xuiXrtArrayAppendSpace(&arrTargets, 1u);
		if ( iPos == 0u ) {
			iRet = XUI_ERROR_OUT_OF_MEMORY;
			goto done;
		}
		xui_flow_marquee_target_t* pTarget = xuiXrtArrayGet(&arrTargets, iPos);
		pTarget->sId = tNode.sId;
		pTarget->bSelected = xuiFlowGraphIsNodeSelected(pGraph, tNode.sId);
	}
	/* Add every target first. On failure, remove only additions made by this operation. */
	for ( uint32_t i = 1u; i <= arrTargets.Count; ++i ) {
		const xui_flow_marquee_target_t* pTarget = xuiXrtArrayGet(&arrTargets, i);
		if ( pTarget->bSelected ) continue;
		iRet = xuiFlowGraphSelectNode(pGraph, pTarget->sId, 1);
		if ( iRet != XUI_OK ) {
			while ( --i > 0u ) {
				pTarget = xuiXrtArrayGet(&arrTargets, i);
				if ( !pTarget->bSelected ) (void)xuiFlowGraphSelectNode(pGraph, pTarget->sId, 0);
			}
			goto done;
		}
	}
	if ( bToggle ) {
		for ( uint32_t i = 1u; i <= arrTargets.Count; ++i ) {
			const xui_flow_marquee_target_t* pTarget = xuiXrtArrayGet(&arrTargets, i);
			if ( pTarget->bSelected ) (void)xuiFlowGraphSelectNode(pGraph, pTarget->sId, 0);
		}
	} else if ( bReplace ) {
		/* Removal swaps in the last selection entry. That entry is either already
		 * visited or a target just appended above, so walk the original prefix backwards. */
		for ( int i = iOriginalNodes - 1; i >= 0; --i ) {
			const char* sId;
			if ( xuiInternalFlowGraphGetSelectedId(pGraph, false, i, &sId) == XUI_OK &&
			     xuiFlowGraphGetNode(pGraph, xuiFlowGraphFindNode(pGraph, sId), &tNode) == XUI_OK &&
			     !__xuiFlowGraphWidgetMarqueeContains(pGraph, &tNode, tContent, tMarquee) )
				(void)xuiFlowGraphSelectNode(pGraph, sId, 0);
		}
		for ( int i = xuiFlowGraphGetSelectedEdgeCount(pGraph) - 1; i >= 0; --i ) {
			const char* sId;
			if ( xuiInternalFlowGraphGetSelectedId(pGraph, true, i, &sId) == XUI_OK )
				(void)xuiFlowGraphSelectEdge(pGraph, sId, 0);
		}
	}
done:
	xrtArrayUnit(&arrTargets);
	return iRet;
}

static int __xuiFlowGraphWidgetStartConnectionDrag(xui_widget pWidget,
	xui_flow_graph_widget_data_t* pData, const xui_flow_hit_t* pHit,
	const xui_event_t* pEvent)
{
	xui_flow_node_info_t tNode;
	xui_flow_port_info_t tPort;
	int iRet;

	if ( (pData == NULL) || (pData->pGraph == NULL) || (pHit == NULL) || (pHit->iNode < 0) || (pHit->iPort < 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiFlowGraphGetNode(pData->pGraph, pHit->iNode, &tNode);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = xuiFlowGraphGetPort(pData->pGraph, pHit->iNode, pHit->iPort, &tPort);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	__xuiFlowGraphWidgetClearDrag(pData);
	pData->sDragNodeId = __xuiFlowGraphWidgetCopyString(tNode.sId);
	pData->sDragPortId = __xuiFlowGraphWidgetCopyString(tPort.sId);
	if ( (pData->sDragNodeId == NULL) || (pData->sDragPortId == NULL) ) {
		__xuiFlowGraphWidgetClearDrag(pData);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pData->bDraggingConnection = 1;
	pData->iDragPortKind = tPort.iKind;
	pData->iDragPortDirection = tPort.iDirection;
	pData->fDragStartX = pHit->fX;
	pData->fDragStartY = pHit->fY;
	pData->fDragCurrentX = pHit->fX;
	pData->fDragCurrentY = pHit->fY;
	pData->bDragConnectionValid = 0;
	return __xuiFlowGraphWidgetCaptureDrag(pWidget, pData, pEvent);
}

static int __xuiFlowGraphWidgetHitConnectionTarget(xui_widget pWidget, float fX, float fY, xui_flow_hit_t* pHit)
{
	xui_rect_t tVisible = __xuiFlowGraphWidgetVisibleContent(pWidget, xuiWidgetGetContentRect(pWidget));
	if ( fX >= tVisible.fX && fY >= tVisible.fY &&
	     fX < tVisible.fX + tVisible.fW && fY < tVisible.fY + tVisible.fH ) {
		return __xuiFlowGraphWidgetHitTestLocal(pWidget, fX, fY, pHit);
	}
	__xuiFlowGraphWidgetSetHit(pHit, XUI_FLOW_HIT_NONE, -1, -1, -1, (xui_rect_t){0}, fX, fY);
	return XUI_OK;
}

static int __xuiFlowGraphWidgetUpdateConnectionPreview(xui_widget pWidget, xui_flow_graph_widget_data_t* pData, float fX, float fY)
{
	xui_flow_hit_t tHit;
	int iRet;

	if ( (pData == NULL) || !pData->bDraggingConnection || (pData->pGraph == NULL) ) {
		return XUI_OK;
	}
	pData->fDragCurrentX = fX;
	pData->fDragCurrentY = fY;
	iRet = __xuiFlowGraphWidgetHitConnectionTarget(pWidget, fX, fY, &tHit);
	if ( iRet != XUI_OK ) {
		pData->bDragConnectionValid = 0;
		return iRet;
	}
	pData->bDragConnectionValid = __xuiFlowGraphWidgetConnectionTargetValid(pData, &tHit);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiFlowGraphWidgetFinishConnectionDrag(xui_widget pWidget, xui_flow_graph_widget_data_t* pData, float fX, float fY)
{
	xui_flow_hit_t tHit;
	xui_flow_node_info_t tNode;
	xui_flow_port_info_t tPort;
	xui_flow_edge_desc_t tEdge;
	char sEdgeId[64];
	int iRet;

	if ( (pData == NULL) || !pData->bDraggingConnection || (pData->pGraph == NULL) || (pData->sDragNodeId == NULL) || (pData->sDragPortId == NULL) ) {
		return XUI_OK;
	}
	iRet = __xuiFlowGraphWidgetHitConnectionTarget(pWidget, fX, fY, &tHit);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( !__xuiFlowGraphWidgetConnectionTargetValid(pData, &tHit) ) {
		return XUI_OK;
	}
	iRet = xuiFlowGraphGetNode(pData->pGraph, tHit.iNode, &tNode);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = xuiFlowGraphGetPort(pData->pGraph, tHit.iNode, tHit.iPort, &tPort);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = xuiFlowGraphMakeEdgeId(pData->pGraph, sEdgeId, (int)sizeof(sEdgeId));
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	memset(&tEdge, 0, sizeof(tEdge));
	tEdge.iSize = sizeof(tEdge);
	tEdge.sId = sEdgeId;
	tEdge.iKind = pData->iDragPortKind;
	if ( pData->iDragPortDirection == XUI_FLOW_PORT_OUTPUT ) {
		tEdge.sFromNode = pData->sDragNodeId;
		tEdge.sFromPort = pData->sDragPortId;
		tEdge.sToNode = tNode.sId;
		tEdge.sToPort = tPort.sId;
	} else {
		tEdge.sFromNode = tNode.sId;
		tEdge.sFromPort = tPort.sId;
		tEdge.sToNode = pData->sDragNodeId;
		tEdge.sToPort = pData->sDragPortId;
	}
	return xuiFlowGraphCommandAddEdge(pData->pGraph, &tEdge, NULL);
}

static int __xuiFlowGraphWidgetDeleteSelection(xui_widget pWidget, xui_flow_graph_widget_data_t* pData)
{
	int iHasSelection;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iHasSelection = (xuiFlowGraphGetSelectedNodeCount(pData->pGraph) > 0 || xuiFlowGraphGetSelectedEdgeCount(pData->pGraph) > 0);
	if ( !iHasSelection ) {
		return XUI_OK;
	}
	__xuiFlowGraphWidgetClearDrag(pData);
	iRet = xuiFlowGraphDeleteSelection(pData->pGraph);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiFlowGraphWidgetSelectAll(xui_widget pWidget, xui_flow_graph_widget_data_t* pData)
{
	xui_flow_node_info_t tNode;
	xui_flow_edge_info_t tEdge;
	uint8_t* pEdgeState;
	uint8_t* pNodeState;
	int iEdgeCount;
	int iNodeCount;
	int i;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iNodeCount = xuiFlowGraphGetNodeCount(pData->pGraph);
	iEdgeCount = xuiFlowGraphGetEdgeCount(pData->pGraph);
	pNodeState = iNodeCount > 0 ? (uint8_t*)xrtMalloc((size_t)iNodeCount) : NULL;
	pEdgeState = iEdgeCount > 0 ? (uint8_t*)xrtMalloc((size_t)iEdgeCount) : NULL;
	if ( (iNodeCount > 0 && pNodeState == NULL) || (iEdgeCount > 0 && pEdgeState == NULL) ) {
		xrtFree(pNodeState);
		xrtFree(pEdgeState);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	for ( i = 0; i < iNodeCount; ++i ) {
		iRet = xuiFlowGraphGetNode(pData->pGraph, i, &tNode);
		if ( iRet != XUI_OK ) {
			xrtFree(pNodeState);
			xrtFree(pEdgeState);
			return iRet;
		}
		pNodeState[i] = xuiFlowGraphIsNodeSelected(pData->pGraph, tNode.sId) ? 1u : 0u;
	}
	for ( i = 0; i < iEdgeCount; ++i ) {
		iRet = xuiFlowGraphGetEdge(pData->pGraph, i, &tEdge);
		if ( iRet != XUI_OK ) {
			xrtFree(pNodeState);
			xrtFree(pEdgeState);
			return iRet;
		}
		pEdgeState[i] = xuiFlowGraphIsEdgeSelected(pData->pGraph, tEdge.sId) ? 1u : 0u;
	}
	for ( i = 0; i < iNodeCount; ++i ) {
		if ( pNodeState[i] ) continue;
		iRet = xuiFlowGraphGetNode(pData->pGraph, i, &tNode);
		if ( iRet == XUI_OK ) iRet = xuiFlowGraphSelectNode(pData->pGraph, tNode.sId, 1);
		if ( iRet != XUI_OK ) goto rollback;
	}
	for ( i = 0; i < iEdgeCount; ++i ) {
		if ( pEdgeState[i] ) continue;
		iRet = xuiFlowGraphGetEdge(pData->pGraph, i, &tEdge);
		if ( iRet == XUI_OK ) iRet = xuiFlowGraphSelectEdge(pData->pGraph, tEdge.sId, 1);
		if ( iRet != XUI_OK ) goto rollback;
	}
	xrtFree(pNodeState);
	xrtFree(pEdgeState);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);

rollback:
	for ( i = 0; i < iNodeCount; ++i ) {
		if ( pNodeState[i] ) continue;
		if ( xuiFlowGraphGetNode(pData->pGraph, i, &tNode) == XUI_OK )
			(void)xuiFlowGraphSelectNode(pData->pGraph, tNode.sId, 0);
	}
	for ( i = 0; i < iEdgeCount; ++i ) {
		if ( pEdgeState[i] ) continue;
		if ( xuiFlowGraphGetEdge(pData->pGraph, i, &tEdge) == XUI_OK )
			(void)xuiFlowGraphSelectEdge(pData->pGraph, tEdge.sId, 0);
	}
	xrtFree(pNodeState);
	xrtFree(pEdgeState);
	return iRet;
}

static int __xuiFlowGraphWidgetWheel(xui_widget pWidget, xui_flow_graph_widget_data_t* pData,
	const xui_event_t* pEvent)
{
	xui_flow_viewport_t tViewport;
	xui_rect_t tContent;
	float fLocalX;
	float fLocalY;
	float fOldZoom;
	float fNewZoom;
	float fWheel;
	float fScreenX;
	float fScreenY;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pGraph == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->bDraggingNode || pData->bDraggingConnection || pData->bDraggingMarquee ) {
		return XUI_OK;
	}
	memset(&tViewport, 0, sizeof(tViewport));
	tViewport.iSize = sizeof(tViewport);
	iRet = xuiFlowGraphGetViewport(pData->pGraph, &tViewport);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	fOldZoom = (tViewport.fZoom > 0.001f) ? tViewport.fZoom : 1.0f;
	if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0u ) {
		fWheel = pEvent->fWheelY;
		if ( fWheel == 0.0f ) {
			return XUI_OK;
		}
		fNewZoom = fOldZoom * powf(1.1f, fWheel);
		if ( fNewZoom < XUI_FLOW_MIN_ZOOM ) fNewZoom = XUI_FLOW_MIN_ZOOM;
		if ( fNewZoom > XUI_FLOW_MAX_ZOOM ) fNewZoom = XUI_FLOW_MAX_ZOOM;
		__xuiFlowGraphWidgetPointToLocal(pWidget, pEvent->fX, pEvent->fY, &fLocalX, &fLocalY);
		tContent = xuiWidgetGetContentRect(pWidget);
		fScreenX = fLocalX - tContent.fX;
		fScreenY = fLocalY - tContent.fY;
		tViewport.fPanX += fScreenX / fNewZoom - fScreenX / fOldZoom;
		tViewport.fPanY += fScreenY / fNewZoom - fScreenY / fOldZoom;
		tViewport.fZoom = fNewZoom;
	} else {
		if ( pEvent->fWheelX == 0.0f && pEvent->fWheelY == 0.0f ) {
			return XUI_OK;
		}
		tViewport.fPanX += pEvent->fWheelX * XUI_FLOW_WHEEL_PAN_PIXELS / fOldZoom;
		tViewport.fPanY += pEvent->fWheelY * XUI_FLOW_WHEEL_PAN_PIXELS / fOldZoom;
	}
	iRet = xuiFlowGraphSetViewport(pData->pGraph, &tViewport);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiFlowGraphWidgetCancelDrag(xui_widget pWidget, xui_flow_graph_widget_data_t* pData)
{
	int iRet;
	int iInvalidateRet;
	int iReleaseRet;
	int bHadDrag;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pGraph == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	bHadDrag = (pData->bDraggingNode || pData->bDraggingConnection || pData->bDraggingMarquee) ? 1 : 0;
	iRet = __xuiFlowGraphWidgetRestoreDraggedNodes(pData);
	__xuiFlowGraphWidgetClearDrag(pData);
	iReleaseRet = xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget),
		pWidget, &pData->tPointerOwner);
	if ( iRet == XUI_OK ) iRet = iReleaseRet;
	if ( bHadDrag ) {
		iInvalidateRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet == XUI_OK ) {
			iRet = iInvalidateRet;
		}
	}
	return iRet;
}

static xui_rect_t __xuiFlowGraphWidgetKeyboardMenu(xui_widget pWidget, xui_flow_graph pGraph,
	xui_flow_hit_t* pHit)
{
	xui_rect_t tContent = xuiWidgetGetContentRect(pWidget);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	xui_rect_t tVisible = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
	xui_rect_t tCanvas = tContent;
	xui_flow_node_info_t tNode;
	xui_flow_edge_info_t tEdge;
	int i, iCount;

	__xuiFlowGraphWidgetSetHit(pHit, XUI_FLOW_HIT_BACKGROUND, -1, -1, -1, (xui_rect_t){0}, 0, 0);
	if ( xuiFlowGraphGetSelectedNodeCount(pGraph) > 0 ) {
		for ( i = 0, iCount = xuiFlowGraphGetNodeCount(pGraph); i < iCount; ++i ) {
			if ( xuiFlowGraphGetNode(pGraph, i, &tNode) != XUI_OK ||
			     !xuiFlowGraphIsNodeSelected(pGraph, tNode.sId) ) continue;
			__xuiFlowGraphWidgetSetHit(pHit, XUI_FLOW_HIT_NODE, i, -1, -1,
				__xuiFlowGraphWidgetNodeRect(pGraph, &tNode, tContent), 0, 0);
			break;
		}
	}
	if ( pHit->iType == XUI_FLOW_HIT_BACKGROUND && xuiFlowGraphGetSelectedEdgeCount(pGraph) > 0 ) {
		for ( i = 0, iCount = xuiFlowGraphGetEdgeCount(pGraph); i < iCount; ++i ) {
			if ( xuiFlowGraphGetEdge(pGraph, i, &tEdge) != XUI_OK ||
			     !xuiFlowGraphIsEdgeSelected(pGraph, tEdge.sId) ) continue;
			__xuiFlowGraphWidgetSetHit(pHit, XUI_FLOW_HIT_EDGE, -1, -1, i,
				__xuiFlowGraphWidgetEdgeRect(pGraph, &tEdge, tContent), 0, 0);
			break;
		}
	}

	/* Clip only the menu anchor; the callback still receives the selected object's local bounds. */
	tCanvas.fX += tWorld.fX;
	tCanvas.fY += tWorld.fY;
	tCanvas = xuiInternalRectIntersect(tCanvas, tVisible);
	if ( tCanvas.fW <= 0 || tCanvas.fH <= 0 )
		return tVisible.fW > 0 && tVisible.fH > 0 ? tVisible : tWorld;
	if ( pHit->iType != XUI_FLOW_HIT_BACKGROUND ) {
		xui_rect_t tTarget = pHit->tRect;
		tTarget.fX += tWorld.fX;
		tTarget.fY += tWorld.fY;
		tTarget = xuiInternalRectIntersect(tTarget, tCanvas);
		if ( tTarget.fW > 0 && tTarget.fH > 0 ) return tTarget;
	}
	return tCanvas;
}

static int __xuiFlowGraphWidgetEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_flow_graph_widget_data_t* pData;
	xui_flow_hit_t tHit;
	xui_flow_node_info_t tNode;
	float fLocalX;
	float fLocalY;
	int bPreserveSelection;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) {
		return 0;
	}
	pData = __xuiFlowGraphWidgetGetData(pWidget);
	if ( pData == NULL ) {
		return 0;
	}
	if ( pData->tPointerOwner.bActive &&
	     (pEvent->iType == XUI_EVENT_POINTER_DOWN ||
	      pEvent->iType == XUI_EVENT_POINTER_MOVE ||
	      pEvent->iType == XUI_EVENT_POINTER_UP ||
	      pEvent->iType == XUI_EVENT_POINTER_LEAVE) &&
	     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
		return 0;
	}
	if ( pData->tPointerOwner.bActive &&
	     (pEvent->iType == XUI_EVENT_POINTER_MOVE ||
	      (pEvent->iType == XUI_EVENT_POINTER_UP && pEvent->iButton == XUI_POINTER_BUTTON_LEFT)) ) {
		bool bReplaced;
		iRet = __xuiFlowGraphWidgetDragReplaced(pData, &bReplaced);
		if ( iRet != XUI_OK ) return iRet;
		if ( bReplaced ) {
			iRet = __xuiFlowGraphWidgetCancelDrag(pWidget, pData);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_CAPTURE_LOST ) {
		if ( !xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) )
			return 0;
		(void)__xuiFlowGraphWidgetCancelDrag(pWidget, pData);
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_LEAVE ) {
		if ( !pData->bDraggingNode && !pData->bDraggingConnection && !pData->bDraggingMarquee ) {
			(void)__xuiFlowGraphWidgetSetHover(pWidget, pData, NULL);
		}
		return 0;
	}
	if ( pEvent->iType == XUI_EVENT_BLUR ||
	     (pEvent->iType == XUI_EVENT_ENABLED_CHANGED && !xuiWidgetGetEffectiveEnabled(pWidget)) ||
	     (pEvent->iType == XUI_EVENT_VISIBLE_CHANGED && !xuiWidgetGetEffectiveVisible(pWidget)) ) {
		/* A queued blur can arrive after reentry and after a key changed the published target. */
		if ( pEvent->iType != XUI_EVENT_BLUR || xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) != pWidget )
			pData->bAccessibleFocusTracked = false;
		(void)__xuiFlowGraphWidgetCancelDrag(pWidget, pData);
		(void)__xuiFlowGraphWidgetSetHover(pWidget, pData, NULL);
		return 0;
	}
	if ( pEvent->iType == XUI_EVENT_FOCUS ) {
		/* The context already queues entry focus; seed the virtual target without another event. */
		xui_flow_graph_widget_state_t tState;
		if ( !pData->bAccessibleFocusTracked && pData->pGraph != NULL &&
		     xuiInternalFlowGraphGetWidgetState(pData->pGraph, &tState) == XUI_OK )
			(void)__xuiFlowGraphWidgetSyncFocus(pWidget, pData, &tState, false, false);
		return 0;
	}
	if ( pEvent->iType == XUI_EVENT_ENABLED_CHANGED ||
	     pEvent->iType == XUI_EVENT_VISIBLE_CHANGED ) {
		return 0;
	}
	if ( pData->pGraph == NULL || !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) return 0;
	if ( pEvent->iType == XUI_EVENT_KEY_DOWN ) {
		if ( pEvent->iKey == XUI_KEY_ESCAPE ) {
			iRet = __xuiFlowGraphWidgetCancelDrag(pWidget, pData);
			return (iRet == XUI_OK) ? XUI_EVENT_DISPATCH_STOP : 0;
		}
		if ( pData->tPointerOwner.bActive ) return XUI_EVENT_DISPATCH_STOP;
		if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0u && (pEvent->iKey == 'Z' || pEvent->iKey == 'z') ) {
			if ( (pEvent->iModifiers & XUI_MOD_SHIFT) != 0u ) {
				iRet = xuiFlowGraphCanRedo(pData->pGraph) ? xuiFlowGraphRedo(pData->pGraph) : XUI_OK;
			} else {
				iRet = xuiFlowGraphCanUndo(pData->pGraph) ? xuiFlowGraphUndo(pData->pGraph) : XUI_OK;
			}
			if ( iRet == XUI_OK ) {
				(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0u && (pEvent->iKey == 'Y' || pEvent->iKey == 'y') ) {
			iRet = xuiFlowGraphCanRedo(pData->pGraph) ? xuiFlowGraphRedo(pData->pGraph) : XUI_OK;
			if ( iRet == XUI_OK ) {
				(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0u && (pEvent->iKey == 'A' || pEvent->iKey == 'a') ) {
			iRet = __xuiFlowGraphWidgetSelectAll(pWidget, pData);
			return (iRet == XUI_OK) ? XUI_EVENT_DISPATCH_STOP : 0;
		}
		if ( (pEvent->iKey == XUI_KEY_DELETE) || (pEvent->iKey == XUI_KEY_BACKSPACE) ) {
			iRet = __xuiFlowGraphWidgetDeleteSelection(pWidget, pData);
			return (iRet == XUI_OK) ? XUI_EVENT_DISPATCH_STOP : 0;
		}
		return 0;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_WHEEL ) {
		if ( pData->tPointerOwner.bActive ) return 0;
		iRet = __xuiFlowGraphWidgetWheel(pWidget, pData, pEvent);
		return (iRet == XUI_OK) ? XUI_EVENT_DISPATCH_STOP : 0;
	}
	if ( pEvent->iType == XUI_EVENT_CONTEXT_MENU ) {
		if ( pData->tPointerOwner.bActive ) return 0;
		xui_rect_t tAnchor = {0};
		float fMenuX;
		float fMenuY;
		if ( pEvent->iKey == XUI_KEY_CONTEXT_MENU ) {
			tAnchor = __xuiFlowGraphWidgetKeyboardMenu(pWidget, pData->pGraph, &tHit);
		} else {
			int bSelected = 0;
			__xuiFlowGraphWidgetPointToLocal(pWidget, pEvent->fX, pEvent->fY, &fLocalX, &fLocalY);
			iRet = __xuiFlowGraphWidgetHitTestLocal(pWidget, fLocalX, fLocalY, &tHit);
			if ( iRet != XUI_OK ) return iRet;
			if ( tHit.iType == XUI_FLOW_HIT_NODE || tHit.iType == XUI_FLOW_HIT_PORT ) {
				if ( xuiFlowGraphGetNode(pData->pGraph, tHit.iNode, &tNode) == XUI_OK ) {
					bSelected = xuiFlowGraphIsNodeSelected(pData->pGraph, tNode.sId);
				}
			} else if ( tHit.iType == XUI_FLOW_HIT_EDGE ) {
				xui_flow_edge_info_t tEdge;
				if ( xuiFlowGraphGetEdge(pData->pGraph, tHit.iEdge, &tEdge) == XUI_OK ) {
					bSelected = xuiFlowGraphIsEdgeSelected(pData->pGraph, tEdge.sId);
				}
			}
			if ( !bSelected && tHit.iType != XUI_FLOW_HIT_BACKGROUND ) {
				iRet = __xuiFlowGraphWidgetSelectHit(pWidget, pData->pGraph, &tHit, 0u);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		xuiInternalContextMenuPoint(pEvent, tAnchor, &fMenuX, &fMenuY);
		iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( pData->onContext != NULL ) {
			return __xuiOwnedInvoke_xuiFlowGraphWidgetSetContextMenu(pWidget,pData,pData->onContext,pData->pContextUser ,&tHit,fMenuX,fMenuY);
		}
		return XUI_OK;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_DOWN ) {
		xui_context pContext;
		xui_rect_t tWorld;
		xui_rect_t tVisible;
		uint64_t iBindingRevision;
		uint64_t iContentGeneration;
		uint64_t iCurrentGeneration;

		if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) {
			return 0;
		}
		if ( pData->tPointerOwner.bActive ) return 0;
		pContext = xuiWidgetGetContext(pWidget);
		iBindingRevision = pData->iGraphBindingRevision;
		iRet = xuiInternalFlowGraphGetContentGeneration(pData->pGraph, &iContentGeneration);
		if ( iRet != XUI_OK ) return iRet;
		iRet = xuiSetFocusWidget(pContext, pWidget);
		if ( iRet != XUI_OK ) return iRet;
		/* Focus can synchronously call the host or the widget's IME callback. */
		if ( !xuiInternalContextIsValid(pContext) || xuiInternalContextDestroyPending(pContext) ||
		     !xuiInternalInputFocusAllowed(pContext, pWidget) || xuiGetFocusWidget(pContext) != pWidget ||
		     __xuiFlowGraphWidgetGetData(pWidget) != pData || !xuiWidgetIsAttachedToContext(pWidget) ||
		     pData->tPointerOwner.bActive || pData->iGraphBindingRevision != iBindingRevision ||
		     pData->pGraph == NULL ) return XUI_EVENT_DISPATCH_STOP;
		iRet = xuiInternalFlowGraphGetContentGeneration(pData->pGraph, &iCurrentGeneration);
		if ( iRet != XUI_OK ) return iRet;
		if ( iContentGeneration != iCurrentGeneration ) return XUI_EVENT_DISPATCH_STOP;
		tWorld = xuiWidgetGetWorldRect(pWidget);
		tVisible = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
		if ( tVisible.fW <= 0.0f || tVisible.fH <= 0.0f ||
		     !__xuiFlowGraphWidgetPointInRect(tVisible, pEvent->fX, pEvent->fY) ) return XUI_EVENT_DISPATCH_STOP;
		fLocalX = pEvent->fX - tWorld.fX;
		fLocalY = pEvent->fY - tWorld.fY;
		iRet = __xuiFlowGraphWidgetHitTestLocal(pWidget, fLocalX, fLocalY, &tHit);
		if ( iRet != XUI_OK ) {
			return 0;
		}
		bPreserveSelection = 0;
		if ( ((pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_SHIFT)) == 0u) &&
		     ((tHit.iType == XUI_FLOW_HIT_NODE) || (tHit.iType == XUI_FLOW_HIT_PORT)) &&
		     (xuiFlowGraphGetSelectedNodeCount(pData->pGraph) > 1) &&
		     (xuiFlowGraphGetNode(pData->pGraph, tHit.iNode, &tNode) == XUI_OK) &&
		     xuiFlowGraphIsNodeSelected(pData->pGraph, tNode.sId) ) {
			bPreserveSelection = 1;
		}
		/* A background press starts a preview. Only a completed gesture changes selection. */
		if ( !bPreserveSelection && tHit.iType != XUI_FLOW_HIT_BACKGROUND ) {
			iRet = __xuiFlowGraphWidgetSelectHit(pWidget, pData->pGraph, &tHit, pEvent->iModifiers);
			if ( iRet != XUI_OK ) {
				return 0;
			}
		}
		if ( ((pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_SHIFT)) == 0u) && (tHit.iType == XUI_FLOW_HIT_PORT) ) {
			iRet = __xuiFlowGraphWidgetStartConnectionDrag(pWidget, pData, &tHit, pEvent);
		} else if ( ((pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_SHIFT)) == 0u) && (tHit.iType == XUI_FLOW_HIT_NODE) ) {
			iRet = __xuiFlowGraphWidgetStartNodeDrag(pWidget, pData, &tHit, pEvent);
		} else if ( tHit.iType == XUI_FLOW_HIT_BACKGROUND ) {
			iRet = __xuiFlowGraphWidgetStartMarquee(pWidget, pData, fLocalX,
				fLocalY, pEvent->iModifiers, pEvent);
		}
		if ( iRet != XUI_OK ) {
			(void)__xuiFlowGraphWidgetCancelDrag(pWidget, pData);
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_MOVE ) {
		if ( pData->tPointerOwner.bActive &&
		     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) return 0;
		if ( pData->tPointerOwner.bActive &&
		     (pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) == 0u ) {
			iRet = __xuiFlowGraphWidgetCancelDrag(pWidget, pData);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		__xuiFlowGraphWidgetPointToLocal(pWidget, pEvent->fX, pEvent->fY, &fLocalX, &fLocalY);
		if ( pData->bDraggingMarquee ) {
			iRet = __xuiFlowGraphWidgetUpdateMarquee(pWidget, pData, fLocalX, fLocalY);
			if ( iRet != XUI_OK ) {
				(void)__xuiFlowGraphWidgetCancelDrag(pWidget, pData);
			}
			return (iRet == XUI_OK) ? XUI_EVENT_DISPATCH_STOP : 0;
		}
		if ( pData->bDraggingConnection ) {
			iRet = __xuiFlowGraphWidgetUpdateConnectionPreview(pWidget, pData, fLocalX, fLocalY);
			if ( iRet != XUI_OK ) {
				(void)__xuiFlowGraphWidgetCancelDrag(pWidget, pData);
			}
			return (iRet == XUI_OK) ? XUI_EVENT_DISPATCH_STOP : 0;
		}
		if ( !pData->bDraggingNode ) {
			memset(&tHit, 0, sizeof(tHit));
			tHit.iSize = sizeof(tHit);
			if ( __xuiFlowGraphWidgetHitTestLocal(pWidget, fLocalX, fLocalY, &tHit) == XUI_OK ) {
				(void)__xuiFlowGraphWidgetSetHover(pWidget, pData, &tHit);
			}
			return 0;
		}
		iRet = __xuiFlowGraphWidgetApplyNodeDrag(pData, fLocalX, fLocalY);
		if ( iRet == XUI_OK ) {
			iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
		if ( iRet != XUI_OK ) {
			(void)__xuiFlowGraphWidgetCancelDrag(pWidget, pData);
		}
		return (iRet == XUI_OK) ? XUI_EVENT_DISPATCH_STOP : 0;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_UP ) {
		int iReleaseRet;
		int iInvalidateRet;
		if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) return 0;
		if ( !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) return 0;
		__xuiFlowGraphWidgetPointToLocal(pWidget, pEvent->fX, pEvent->fY, &fLocalX, &fLocalY);
		if ( pData->bDraggingMarquee ) {
			pData->fDragCurrentX = fLocalX;
			pData->fDragCurrentY = fLocalY;
			iRet = __xuiFlowGraphWidgetFinishMarquee(pWidget, pData);
		} else if ( pData->bDraggingConnection ) {
			iRet = __xuiFlowGraphWidgetFinishConnectionDrag(pWidget, pData, fLocalX, fLocalY);
		} else if ( pData->bDraggingNode ) {
			iRet = __xuiFlowGraphWidgetApplyNodeDrag(pData, fLocalX, fLocalY);
			if ( iRet == XUI_OK ) iRet = __xuiFlowGraphWidgetFinishNodeDrag(pData);
			if ( iRet != XUI_OK ) (void)__xuiFlowGraphWidgetRestoreDraggedNodes(pData);
		} else {
			return 0;
		}
		/* Clear preview state before any native notification can redraw. */
		__xuiFlowGraphWidgetClearDrag(pData);
		iReleaseRet = xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget),
			pWidget, &pData->tPointerOwner);
		if ( iRet == XUI_OK ) iRet = iReleaseRet;
		iInvalidateRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet == XUI_OK ) iRet = iInvalidateRet;
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	return 0;
}

XUI_API int xuiFlowGraphWidgetSelectAt(xui_widget pWidget, float fX, float fY, xui_flow_hit_t* pHit)
{
	xui_flow_hit_t tHit;
	int iRet = xuiFlowGraphWidgetHitTest(pWidget, fX, fY, &tHit);
	if ( iRet != XUI_OK ) return iRet;
	xui_flow_graph_widget_data_t* pData = __xuiFlowGraphWidgetGetData(pWidget);
	iRet = __xuiFlowGraphWidgetSelectHit(pWidget, pData->pGraph, &tHit, 0u);
	if ( pHit != NULL ) *pHit = tHit;
	return iRet;
}

#endif
