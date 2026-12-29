#include "xui.h"
#include "xui_internal.h"
#include "xui_test_recorder.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_tree_view_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static void __xuiTreeViewSelected(xui_widget pWidget, int iNodeId, void* pUser)
{
	int* pCount;

	(void)pWidget;
	(void)iNodeId;
	pCount = (int*)pUser;
	if ( pCount != NULL ) {
		(*pCount)++;
	}
}

typedef struct xui_tree_view_event_state_t {
	int iLeftDoubleClickCount;
	int iRightDoubleClickCount;
	int iContextMenuCount;
	int iContextNode;
	int iContextVisible;
	float fContextX;
	float fContextY;
} xui_tree_view_event_state_t;

static int __xuiTreeViewEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_tree_view_event_state_t* pState = (xui_tree_view_event_state_t*)pUser;
	(void)pWidget;
	if ( (pState == NULL) || (pEvent == NULL) ) return XUI_OK;
	if ( pEvent->iType == XUI_EVENT_POINTER_DOUBLE_CLICK && pEvent->iPhase != XUI_EVENT_PHASE_BUBBLE ) {
		if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT ) pState->iLeftDoubleClickCount++;
		if ( pEvent->iButton == XUI_POINTER_BUTTON_RIGHT ) pState->iRightDoubleClickCount++;
	}
	return XUI_OK;
}

static int __xuiTreeViewContext(xui_widget pWidget, int iNodeId, int iVisibleIndex, float fX, float fY, void* pUser)
{
	xui_tree_view_event_state_t* pState = (xui_tree_view_event_state_t*)pUser;
	(void)pWidget;
	if ( pState == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pState->iContextMenuCount++;
	pState->iContextNode = iNodeId;
	pState->iContextVisible = iVisibleIndex;
	pState->fContextX = fX;
	pState->fContextY = fY;
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiTreeViewRenderItem(xui_widget pWidget, int iNodeId, int iVisible, const xui_tree_view_node_t* pNode, xui_draw_context pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	int* pCount;

	(void)iNodeId;
	(void)pNode;
	(void)pDraw;
	xui_rect_t tView = xuiTreeViewGetViewportRect(pWidget);
	xui_rect_t tItem = xuiTreeViewGetItemRect(pWidget, iVisible);
	if ( tRect.fY + tRect.fH <= 0 || tRect.fY >= tView.fH ||
	     tRect.fY + tView.fY != tItem.fY || tRect.fH != tItem.fH ) return XUI_ERROR_INVALID_STATE;
	(void)iState;
	pCount = (int*)pUser;
	if ( pCount != NULL ) {
		(*pCount)++;
	}
	return 0;
}

typedef struct xui_tree_view_destroy_state_t {
	xui_widget* ppWidget;
	int iCount;
} xui_tree_view_destroy_state_t;

static void __xuiTreeViewDestroyOnSelect(xui_widget pWidget, int iNodeId, void* pUser)
{
	xui_tree_view_destroy_state_t* pState = (xui_tree_view_destroy_state_t*)pUser;
	(void)iNodeId;
	if ( pState == NULL ) return;
	pState->iCount++;
	(void)xuiWidgetDestroy(pWidget);
	if ( pState->ppWidget != NULL ) *pState->ppWidget = NULL;
}

static int __xuiTreeViewDestroyOnContext(xui_widget pWidget, int iNodeId, int iVisibleIndex,
	float fX, float fY, void* pUser)
{
	xui_tree_view_destroy_state_t* pState = (xui_tree_view_destroy_state_t*)pUser;
	(void)iNodeId;
	(void)iVisibleIndex;
	(void)fX;
	(void)fY;
	if ( pState != NULL ) {
		pState->iCount++;
		(void)xuiWidgetDestroy(pWidget);
		if ( pState->ppWidget != NULL ) *pState->ppWidget = NULL;
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiTreeViewDestroyOnRender(xui_widget pWidget, int iNodeId, int iVisible,
	const xui_tree_view_node_t* pNode, xui_draw_context pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	xui_tree_view_destroy_state_t* pState = (xui_tree_view_destroy_state_t*)pUser;
	(void)iNodeId;
	(void)iVisible;
	(void)pNode;
	(void)pDraw;
	(void)tRect;
	(void)iState;
	if ( pState != NULL ) {
		pState->iCount++;
		(void)xuiWidgetDestroy(pWidget);
		if ( pState->ppWidget != NULL ) *pState->ppWidget = NULL;
	}
	return 1;
}

static int __xuiTreeViewNear(float fA, float fB)
{
	float fDelta = fA - fB;
	if ( fDelta < 0.0f ) fDelta = -fDelta;
	return fDelta < 0.01f;
}

static int g_iTreeViewChevronLineCount = 0;
static int g_iTreeViewWhiteChevronLineCount = 0;
static float g_fTreeViewChevronMinX = 1000000.0f;
static xui_draw_rect_fill_proc g_onTreeViewDrawRectFill = NULL;
static xui_draw_rect_stroke_proc g_onTreeViewDrawRectStroke = NULL;
static int g_bTreeViewTrackFocusOrder = 0;
static int g_iTreeViewDrawOrder = 0;
static int g_iTreeViewRootExpanderOrder = 0;
static int g_iTreeViewRowFocusOrder = 0;
static uint32_t g_iTreeViewRowFocusColor = XUI_COLOR_RGBA(197, 108, 0, 255);

static int __xuiTreeViewTestDrawRectFill(xui_test_hooks hooks, xui_draw_context pDraw,
	xui_rect_t tRect, uint32_t iColor)
{
	if ( g_bTreeViewTrackFocusOrder ) {
		g_iTreeViewDrawOrder++;
	}
	return g_onTreeViewDrawRectFill(hooks, pDraw, tRect, iColor);
}

static int __xuiTreeViewTestDrawRectStroke(xui_test_hooks hooks, xui_draw_context pDraw,
	xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( g_bTreeViewTrackFocusOrder ) {
		g_iTreeViewDrawOrder++;
		if ( iColor == g_iTreeViewRowFocusColor && __xuiTreeViewNear(tRect.fY, 2.0f) &&
		     tRect.fW > 100.0f && tRect.fH < 30.0f ) {
			g_iTreeViewRowFocusOrder = g_iTreeViewDrawOrder;
		}
	}
	return g_onTreeViewDrawRectStroke(hooks, pDraw, tRect, fWidth, iColor);
}

static int __xuiTreeViewTestDrawLine(xui_test_hooks hooks, xui_draw_context pDraw,
	float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)fY0;
	(void)fY1;
	if ( g_bTreeViewTrackFocusOrder ) {
		g_iTreeViewDrawOrder++;
		if ( __xuiTreeViewNear(fWidth, 1.35f) && fY0 < 22.0f && fY1 < 22.0f ) {
			g_iTreeViewRootExpanderOrder = g_iTreeViewDrawOrder;
		}
	}
	if ( __xuiTreeViewNear(fWidth, 1.35f) ) {
		g_iTreeViewChevronLineCount++;
		if ( fX0 < g_fTreeViewChevronMinX ) g_fTreeViewChevronMinX = fX0;
		if ( fX1 < g_fTreeViewChevronMinX ) g_fTreeViewChevronMinX = fX1;
		if ( iColor == XUI_COLOR_RGBA(255, 255, 255, 255) ) {
			g_iTreeViewWhiteChevronLineCount++;
		}
	}
	if ( (hooks != NULL) && (hooks->drawRectFill != NULL) ) {
		return hooks->drawRectFill(hooks, pDraw, (xui_rect_t){0.0f, 0.0f, 1.0f, 1.0f}, iColor);
	}
	return XUI_OK;
}

static int __xuiTreeViewRender(xui_context pContext, xui_surface pTarget)
{
	xui_rect_i_t tFullRect;

	tFullRect = (xui_rect_i_t){0, 0, 520, 340};
	return xuiRender(pContext, pTarget, &tFullRect, 1);
}

static int __xuiTreeViewClickButton(xui_context pContext, float fX, float fY, int iButton)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX, fY, iButton, iButton);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext, fX, fY, iButton, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	return iRet;
}

static int __xuiTreeViewClick(xui_context pContext, float fX, float fY)
{
	return __xuiTreeViewClickButton(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT);
}

static xui_tree_view_node_t __xuiTreeViewTestNode(int iId, int iParent)
{
	xui_tree_view_node_t tNode;
	memset(&tNode, 0, sizeof(tNode));
	tNode.iId = iId;
	tNode.iParent = iParent;
	tNode.sText = "indexed node";
	tNode.bEnabled = 1;
	tNode.bExpanded = 1;
	return tNode;
}

static int __xuiTreeViewDecorationHitRegression(xui_context pContext, xui_widget pTree)
{
	const float arrIndent[] = {18.0f, 40.0f};
	xui_tree_view_node_t arrNodes[24];
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pTree);
	int iFailed = 0;
	int i;
	int j;

	for ( i = 0; i < 24; i++ ) {
		arrNodes[i] = __xuiTreeViewTestNode(4100 + i, i == 0 ? -1 : 4100);
	}
	arrNodes[10].bExpanded = 0;
	arrNodes[10].bCheckReserved = 1;
	arrNodes[11].iParent = 4110;
	for ( j = 0; j < 2; j++ ) {
		xui_rect_t tItem;
		float fExpanderX;
		float fY;
		int iSelectCount;
		XUI_TEST_CHECK(xuiTreeViewSetMetrics(pTree, j ? 22.5f : 22.0f, arrIndent[j], 8.0f, 1.0f) == XUI_OK &&
			xuiTreeViewSetNodes(pTree, arrNodes, 24) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
			xuiTreeViewSetSelected(pTree, -1) == XUI_OK && xuiTreeViewSetScroll(pTree, 181.0f) == XUI_OK,
			"layout a scrolled tree with a collapsed checkable branch");
		XUI_TEST_CHECK(xuiTreeViewGetVisibleIndexOfId(pTree, 4110) == 10 &&
			xuiTreeViewGetVisibleIndexOfId(pTree, 4111) == -1 &&
			__xuiTreeViewNear(xuiTreeViewGetScroll(pTree), 181.0f), "collapsed branch and scroll fixture");
		tItem = xuiTreeViewGetItemRect(pTree, 10);
		fY = tWorld.fY + tItem.fY + 11.0f;
		fExpanderX = tWorld.fX + tItem.fX + 8.0f + arrIndent[j];
		iSelectCount = xuiTreeViewGetSelectCount(pTree);
		int iNodeId = -1;
		float fLocalX = fExpanderX - tWorld.fX;
		float fLocalY = fY - tWorld.fY;
		XUI_TEST_CHECK(xuiTreeViewHitTest(pTree, fLocalX + 15.5f, fLocalY, &iNodeId) == XUI_TREE_VIEW_HIT_CHECKBOX &&
			iNodeId == 4110, "query uses the native checkbox precedence where padded parts overlap");
		XUI_TEST_CHECK(xuiTreeViewHitTest(pTree, fLocalX + 7.0f, fLocalY, &iNodeId) == XUI_TREE_VIEW_HIT_EXPANDER &&
			iNodeId == 4110, "query resolves the scrolled branch disclosure");
		XUI_TEST_CHECK(xuiTreeViewHitTest(pTree, fLocalX + 38.0f, fLocalY, NULL) == XUI_TREE_VIEW_HIT_ROW &&
			xuiTreeViewHitTest(pTree, fLocalX, -1.0f, &iNodeId) == XUI_TREE_VIEW_HIT_NONE && iNodeId == -1,
			"query classifies labels and misses without mutating selection");

		if ( j ) {
			xui_rect_t tNext = xuiTreeViewGetItemRect(pTree, 11);
			float fEdge = xuiTreeViewGetViewportRect(pTree).fY + 67.0f;
			float fCheck = fLocalX + 19.0f;
			XUI_TEST_CHECK(tItem.fY + tItem.fH == fEdge && tNext.fY == fEdge &&
				xuiTreeViewGetItemAt(pTree, fCheck, fEdge - 0.25f) == 10 &&
				xuiTreeViewGetItemAt(pTree, fCheck, fEdge) == 11 &&
				xuiTreeViewHitTest(pTree, fCheck, fEdge - 0.25f, &iNodeId) == XUI_TREE_VIEW_HIT_CHECKBOX &&
				iNodeId == 4110, "fractional rows share one rounded boundary for paint and hit testing");
			fY = tWorld.fY + fEdge - 0.25f;
		}

		/* The checkbox starts 19 px after the disclosure origin; its label starts at 37 px. */
		XUI_TEST_CHECK(__xuiTreeViewClick(pContext, fExpanderX + 19.0f, fY) == XUI_OK &&
			xuiTreeViewGetNodeChecked(pTree, 4110) && !xuiTreeViewGetNodeExpanded(pTree, 4110) &&
			xuiTreeViewGetSelected(pTree) == -1 && xuiGetPointerCapture(pContext) == NULL,
			"checkbox left edge checks without expanding or selecting the branch");
		fY = tWorld.fY + fLocalY;
		XUI_TEST_CHECK(__xuiTreeViewClick(pContext, fExpanderX + 38.0f, fY) == XUI_OK &&
			xuiTreeViewGetSelected(pTree) == 4110 && xuiTreeViewGetSelectCount(pTree) == iSelectCount + 1 &&
			xuiTreeViewGetNodeChecked(pTree, 4110) && !xuiTreeViewGetNodeExpanded(pTree, 4110),
			"branch label selects without toggling either decoration");
		XUI_TEST_CHECK(__xuiTreeViewClick(pContext, fExpanderX + 7.0f, fY) == XUI_OK &&
			xuiTreeViewGetNodeExpanded(pTree, 4110) && xuiTreeViewGetVisibleIndexOfId(pTree, 4111) == 11 &&
			xuiTreeViewGetNodeChecked(pTree, 4110) && xuiTreeViewGetSelectCount(pTree) == iSelectCount + 1,
			"disclosure still expands and inserts the child without selecting again");
		XUI_TEST_CHECK(__xuiTreeViewClick(pContext, fExpanderX + 7.0f, fY) == XUI_OK &&
			!xuiTreeViewGetNodeExpanded(pTree, 4110) && xuiTreeViewGetVisibleIndexOfId(pTree, 4111) == -1 &&
			xuiTreeViewGetSelected(pTree) == 4110 && xuiGetPointerCapture(pContext) == NULL,
			"disclosure still collapses the branch and releases capture");
	}

cleanup:
	return !iFailed;
}

static int __xuiTreeViewExpectOrder(xui_widget pTree, const int* pIds, int iCount)
{
	int i;
	if ( xuiTreeViewGetVisibleCount(pTree) != iCount ) return 0;
	for ( i = 0; i < iCount; i++ ) {
		if ( xuiTreeViewGetVisibleNodeId(pTree, i) != pIds[i] ||
		     xuiTreeViewGetVisibleIndexOfId(pTree, pIds[i]) != i ||
		     xuiTreeViewGetVisibleNode(pTree, i) != xuiTreeViewGetNodeById(pTree, pIds[i]) ) return 0;
	}
	return 1;
}

typedef struct xui_tree_view_adapter_test_t {
	xui_tree_view_node_t arrNodes[8];
	int iCount;
	int iFailedIndex;
} xui_tree_view_adapter_test_t;

static int __xuiTreeViewAdapterCount(xui_widget pTree, void* pUser)
{
	(void)pTree;
	return ((xui_tree_view_adapter_test_t*)pUser)->iCount;
}

static int __xuiTreeViewAdapterNode(xui_widget pTree, int iIndex, xui_tree_view_node_t* pNode, void* pUser)
{
	xui_tree_view_adapter_test_t* pAdapter = (xui_tree_view_adapter_test_t*)pUser;
	(void)pTree;
	if ( iIndex == pAdapter->iFailedIndex ) return XUI_ERROR_INVALID_ARGUMENT;
	*pNode = pAdapter->arrNodes[iIndex];
	return XUI_OK;
}

static int __xuiTreeViewIndexRegression(xui_widget pTree)
{
	xui_tree_view_node_t arrNodes[7];
	xui_tree_view_node_t arrInvalid[2];
	xui_tree_view_node_t tSwap;
	xui_tree_view_adapter_test_t tAdapter;
	int iFailed = 0;
	int i;
	int iChange;
	arrNodes[0] = __xuiTreeViewTestNode(0, -9);
	arrNodes[1] = __xuiTreeViewTestNode(INT_MAX, 0);
	arrNodes[2] = __xuiTreeViewTestNode(7, INT_MAX);
	arrNodes[3] = __xuiTreeViewTestNode(900, -1);
	arrNodes[4] = __xuiTreeViewTestNode(3, 0);
	arrNodes[5] = __xuiTreeViewTestNode(11, 3);
	arrNodes[6] = __xuiTreeViewTestNode(25, 900);
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, arrNodes, 7) == XUI_OK, "set interleaved hierarchy");
	XUI_TEST_CHECK(__xuiTreeViewExpectOrder(pTree, (int[]){0, INT_MAX, 7, 3, 11, 900, 25}, 7), "preorder preserves sibling insertion order");
	for ( i = 0; i < 7; i++ ) {
		XUI_TEST_CHECK(xuiTreeViewFindNode(pTree, arrNodes[i].iId) == i, "ID maps to storage index, not visible index");
	}
	XUI_TEST_CHECK(xuiTreeViewGetNodeById(pTree, 11)->iDepth == 2, "visible depth");
	XUI_TEST_CHECK(xuiTreeViewGetNodeById(pTree, 0)->bHasChildren && !xuiTreeViewGetNodeById(pTree, 7)->bHasChildren, "children flags");
	XUI_TEST_CHECK(xuiTreeViewSetSelected(pTree, 7) == XUI_OK, "select descendant");
	XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, INT_MAX, 0) == XUI_OK, "collapse middle subtree");
	XUI_TEST_CHECK(__xuiTreeViewExpectOrder(pTree, (int[]){0, INT_MAX, 3, 11, 900, 25}, 6), "collapse preserves suffix inverse indices");
	XUI_TEST_CHECK(xuiTreeViewGetVisibleIndexOfId(pTree, 7) == -1 && xuiTreeViewGetSelected(pTree) == INT_MAX && xuiTreeViewGetFocusIndex(pTree) == 1, "hidden selection falls back to collapsed parent");
	XUI_TEST_CHECK(xuiTreeViewSetNodeEnabled(pTree, INT_MAX, 0) == XUI_OK && xuiTreeViewGetSelected(pTree) == -1, "disable selected clears selection");
	XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, INT_MAX, 0) == XUI_OK && xuiTreeViewGetSelected(pTree) == -1, "disabled collapse fallback is rejected");
	XUI_TEST_CHECK(xuiTreeViewSetNodeEnabled(pTree, INT_MAX, 1) == XUI_OK, "enable parent");
	XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, 0, 0) == XUI_OK, "collapse ancestor");
	XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, INT_MAX, 1) == XUI_OK && xuiTreeViewSetNodeExpanded(pTree, 3, 0) == XUI_OK, "change hidden expansion state");
	XUI_TEST_CHECK(__xuiTreeViewExpectOrder(pTree, (int[]){0, 900, 25}, 3), "hidden expansion does not insert rows");
	XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, 0, 1) == XUI_OK, "restore ancestor");
	XUI_TEST_CHECK(__xuiTreeViewExpectOrder(pTree, (int[]){0, INT_MAX, 7, 3, 900, 25}, 6), "restore nested expansion state");
	XUI_TEST_CHECK(xuiTreeViewAddNode(pTree, 8, INT_MAX, "new sibling") == XUI_OK, "append to nonlast parent");
	XUI_TEST_CHECK(xuiTreeViewAddNode(pTree, 12, 3, "hidden sibling") == XUI_OK && xuiTreeViewGetVisibleIndexOfId(pTree, 12) == -1, "append hidden child");
	XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, 3, 1) == XUI_OK, "show appended hidden child");
	XUI_TEST_CHECK(xuiTreeViewAddNode(pTree, 14, 0, "after expanded sibling") == XUI_OK, "append after previous sibling subtree");
	XUI_TEST_CHECK(__xuiTreeViewExpectOrder(pTree, (int[]){0, INT_MAX, 7, 8, 3, 11, 12, 14, 900, 25}, 10), "incremental inserts retain DFS order");
	iChange = xuiTreeViewGetChangeCount(pTree);
	XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, 0, 1) == XUI_OK && xuiTreeViewGetChangeCount(pTree) == iChange, "no-op expansion is idempotent");
	XUI_TEST_CHECK(xuiTreeViewSetNodeEnabled(pTree, 0, 0) == XUI_OK && xuiTreeViewSetSelected(pTree, 12) == XUI_OK && xuiTreeViewGetSelected(pTree) == 12, "disabled parent does not disable children");
	arrInvalid[0] = __xuiTreeViewTestNode(123, -1);
	arrInvalid[1] = __xuiTreeViewTestNode(123, -1);
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, arrInvalid, 2) == XUI_ERROR_INVALID_ARGUMENT, "duplicate replacement rejected");
	arrInvalid[1] = __xuiTreeViewTestNode(124, 999);
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, arrInvalid, 2) == XUI_ERROR_INVALID_ARGUMENT, "missing parent rejected");
	arrInvalid[0] = __xuiTreeViewTestNode(123, 124);
	arrInvalid[1] = __xuiTreeViewTestNode(124, 123);
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, arrInvalid, 2) == XUI_ERROR_INVALID_ARGUMENT, "cycle and forward parent rejected");
	XUI_TEST_CHECK(xuiTreeViewAddNode(pTree, 15, 15, "self") == XUI_ERROR_INVALID_ARGUMENT && xuiTreeViewAddNode(pTree, -1, -1, "negative") == XUI_ERROR_INVALID_ARGUMENT, "self parent and negative ID rejected");
	XUI_TEST_CHECK(xuiTreeViewGetNodeCount(pTree) == 10 && xuiTreeViewGetSelected(pTree) == 12 && xuiTreeViewFindNode(pTree, 123) == -1, "rejected edits preserve indices and selection");
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, xuiTreeViewGetNode(pTree, 0), 10) == XUI_OK && xuiTreeViewGetSelected(pTree) == -1, "self-backed replacement owns its storage and resets selection");
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, arrNodes, 7) == XUI_OK && xuiTreeViewFindNode(pTree, 12) == -1 && xuiTreeViewGetNodeById(pTree, 14) == NULL, "replacement deletion removes old IDs");
	XUI_TEST_CHECK(xuiTreeViewAddNode(pTree, 12, 900, "reinserted") == XUI_OK && xuiTreeViewGetNodeById(pTree, 12)->iParent == 900, "deleted ID reinserts under a different parent");
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, NULL, 0) == XUI_OK && xuiTreeViewFindNode(pTree, 0) == -1, "empty replacement clears indices");
	for ( i = 0; i < 300; i++ ) {
		XUI_TEST_CHECK(xuiTreeViewAddNode(pTree, INT_MAX - i * 7919, -1, "sparse root") == XUI_OK, "grow sparse ID and row storage");
	}
	for ( i = 0; i < 300; i++ ) {
		XUI_TEST_CHECK(xuiTreeViewFindNode(pTree, INT_MAX - i * 7919) == i && xuiTreeViewGetVisibleIndexOfId(pTree, INT_MAX - i * 7919) == i, "IDs survive realloc and hash rehash");
	}
	XUI_TEST_CHECK(xuiTreeViewClear(pTree) == XUI_OK && xuiTreeViewFindNode(pTree, INT_MAX) == -1, "clear removes retained hash entries");
	iChange = xuiTreeViewGetChangeCount(pTree);
	XUI_TEST_CHECK(xuiTreeViewClear(pTree) == XUI_OK &&
		xuiTreeViewGetChangeCount(pTree) == iChange,
		"repeated clear is idempotent");
	XUI_TEST_CHECK(xuiTreeViewAddNode(pTree, INT_MAX, -1, "reused root") == XUI_OK && xuiTreeViewGetVisibleIndexOfId(pTree, INT_MAX) == 0, "clear then reuse ID");

	memset(&tAdapter, 0, sizeof(tAdapter));
	tAdapter.iFailedIndex = -1;
	tAdapter.iCount = 3;
	tAdapter.arrNodes[0] = __xuiTreeViewTestNode(100, -1);
	tAdapter.arrNodes[1] = __xuiTreeViewTestNode(300, 100);
	tAdapter.arrNodes[2] = __xuiTreeViewTestNode(200, 100);
	XUI_TEST_CHECK(xuiTreeViewSetAdapter(pTree, __xuiTreeViewAdapterCount, __xuiTreeViewAdapterNode, &tAdapter) == XUI_OK, "adapter initial refresh");
	XUI_TEST_CHECK(xuiTreeViewSetSelected(pTree, 300) == XUI_OK, "adapter select stable ID");
	tSwap = tAdapter.arrNodes[1];
	tAdapter.arrNodes[1] = tAdapter.arrNodes[2];
	tAdapter.arrNodes[2] = tSwap;
	XUI_TEST_CHECK(xuiTreeViewRefreshAdapter(pTree) == XUI_OK && __xuiTreeViewExpectOrder(pTree, (int[]){100, 200, 300}, 3), "adapter sibling sorting");
	XUI_TEST_CHECK(xuiTreeViewGetSelected(pTree) == 300 && xuiTreeViewGetFocusIndex(pTree) == 2, "adapter sorting retains selected ID at new index");
	tAdapter.iCount = 2;
	XUI_TEST_CHECK(xuiTreeViewRefreshAdapter(pTree) == XUI_OK && xuiTreeViewFindNode(pTree, 300) == -1 && xuiTreeViewGetSelected(pTree) == -1, "adapter filtering deletes ID and hidden selection");
	tAdapter.arrNodes[0] = __xuiTreeViewTestNode(400, -1);
	tAdapter.arrNodes[1] = __xuiTreeViewTestNode(300, 400);
	tAdapter.arrNodes[2] = __xuiTreeViewTestNode(300, -1);
	tAdapter.arrNodes[3] = __xuiTreeViewTestNode(800, 999);
	tAdapter.arrNodes[4] = __xuiTreeViewTestNode(700, -1);
	tAdapter.iCount = 5;
	tAdapter.iFailedIndex = 4;
	XUI_TEST_CHECK(xuiTreeViewRefreshAdapter(pTree) == XUI_OK && __xuiTreeViewExpectOrder(pTree, (int[]){400, 300}, 2), "adapter ID reuse, duplicate/orphan/callback errors skipped");
	XUI_TEST_CHECK(xuiTreeViewGetNodeById(pTree, 300)->iParent == 400 && xuiTreeViewFindNode(pTree, 100) == -1, "adapter indices have no stale parent or ID");
	tAdapter.iCount = -1;
	XUI_TEST_CHECK(xuiTreeViewRefreshAdapter(pTree) == XUI_OK && xuiTreeViewGetNodeCount(pTree) == 0, "negative adapter count is empty");
	tAdapter.iCount = 2;
	XUI_TEST_CHECK(xuiTreeViewRefreshAdapter(pTree) == XUI_OK && xuiTreeViewGetNodeById(pTree, 300) != NULL, "adapter repopulates empty tree");
cleanup:
	(void)xuiTreeViewSetAdapter(pTree, NULL, NULL, NULL);
	return !iFailed;
}

static int __xuiTreeViewModalRegression(xui_context pContext, xui_widget pTree,
	xui_surface pTarget, int* pRenderCount)
{
	xui_msgbox pBox = NULL;
	xui_msgbox_desc_t tDesc = {.iSize = sizeof(tDesc), .sTitle = "TreeView scale",
		.sMessage = "Modal over an 18,000-row tree", .iButtons = XUI_MSGBOX_BUTTON_OK,
		.bHasModal = 1, .bModal = 1};
	xui_render_stats_t tStats = {.iSize = sizeof(tStats)};
	xui_render_stats_t tBefore = {.iSize = sizeof(tBefore)};
	int iSelected = xuiTreeViewGetSelected(pTree);
	int iFocus = xuiTreeViewGetFocusIndex(pTree);
	int iSelectCount = xuiTreeViewGetSelectCount(pTree);
	float fScroll = xuiTreeViewGetScroll(pTree);
	int iFailed = 0;
	int i;
	XUI_TEST_CHECK(xuiGetRenderStats(pContext, &tBefore) == XUI_OK, "18K modal baseline");
	for ( i = 0; i < 4; ++i ) {
		int iPaintBefore = *pRenderCount;
		XUI_TEST_CHECK(xuiMsgBoxShow(pContext, &pBox, i == 0 ? &tDesc : NULL) == XUI_OK &&
			xuiGetFocusWidget(pContext) != pTree && xuiUpdate(pContext, 0.016f) == XUI_OK &&
			xuiRenderPrepare(pContext) == XUI_OK && xuiBuildRenderTree(pContext) == XUI_OK &&
			xuiGetRenderStats(pContext, &tStats) == XUI_OK, "18K modal prepare and render tree");
		if ( i > 0 ) {
			int iNodeWork = tStats.iRenderNodesUpdated + tStats.iRenderNodesInserted + tStats.iRenderNodesRemoved;
			printf("18K warm modal: prepare=%d render=%d dirty=%llu event=%llu\n", tStats.iPrepareVisitedWidgets,
				iNodeWork, (unsigned long long)tStats.iDirtyPropagationSteps,
				(unsigned long long)tStats.iEventMaskPropagationSteps);
			XUI_TEST_CHECK(tStats.iRootStructureRevision == tBefore.iRootStructureRevision &&
				tStats.iPrepareVisitedWidgets <= 32 && iNodeWork <= 48 &&
				tStats.iDirtyPropagationSteps <= 128 && tStats.iEventMaskPropagationSteps <= 32,
				"warm modal work is bounded independently of tree row count");
		}
		XUI_TEST_CHECK(__xuiTreeViewRender(pContext, pTarget) == XUI_OK && *pRenderCount - iPaintBefore <= 8,
			"opening the modal paints at most one viewport of rows");
		iPaintBefore = *pRenderCount;
		XUI_TEST_CHECK(xuiMsgBoxSetOpen(pBox, 0) == XUI_OK && xuiUpdate(pContext, 0.016f) == XUI_OK &&
			xuiGetFocusWidget(pContext) == pTree && xuiTreeViewGetFocusIndex(pTree) == iFocus &&
			xuiTreeViewGetSelected(pTree) == iSelected && xuiTreeViewGetSelectCount(pTree) == iSelectCount &&
			xuiTreeViewGetScroll(pTree) == fScroll, "modal restores tree focus without disturbing row state");
		XUI_TEST_CHECK(__xuiTreeViewRender(pContext, pTarget) == XUI_OK && *pRenderCount - iPaintBefore <= 8,
			"closing the modal paints at most one viewport of rows");
	}
cleanup:
	if ( pBox != NULL ) xuiMsgBoxDestroy(pBox);
	return !iFailed;
}

static int __xuiTreeViewLargeRegression(xui_context pContext, xui_widget pTree, xui_surface pTarget, int* pRenderCount)
{
	xui_tree_view_node_t* pNodes = (xui_tree_view_node_t*)malloc(32768u * sizeof(*pNodes));
	int iFailed = 0;
	int i;
	int bChain;
	int iBefore;
	uint64_t iFocusedNodeId;
	xui_accessible_node_t tFocusedNode = {.iSize = sizeof(tFocusedNode)};
	XUI_TEST_CHECK(pNodes != NULL, "large descriptors allocated");
	for ( bChain = 0; bChain <= 1; bChain++ ) {
		int iCount = bChain ? 32768 : 18000;
		for ( i = 0; i < iCount; i++ ) pNodes[i] = __xuiTreeViewTestNode(i, (i == 0) ? -1 : (bChain ? i - 1 : 0));
		XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, pNodes, iCount) == XUI_OK, "large public replacement");
		XUI_TEST_CHECK(xuiTreeViewGetVisibleCount(pTree) == iCount && xuiTreeViewGetVisibleIndexOfId(pTree, iCount - 1) == iCount - 1, "large public ID/visible lookup");
		XUI_TEST_CHECK(xuiTreeViewGetNodeById(pTree, iCount - 1)->iDepth == (bChain ? iCount - 1 : 1), "large public depth");
		XUI_TEST_CHECK(xuiLayout(pContext) == XUI_OK && xuiUpdate(pContext, 0.016f) == XUI_OK, "large layout and update");
		XUI_TEST_CHECK(xuiTreeViewSetSelected(pTree, iCount - 1) == XUI_OK && xuiTreeViewEnsureVisible(pTree, iCount - 1) == XUI_OK, "large selected ID and scroll");
		XUI_TEST_CHECK(xuiSetFocusWidget(pContext, pTree) == XUI_OK &&
			xuiInternalAccessibilityGetFocusedNode(pTree, &iFocusedNodeId) == XUI_OK &&
			xuiWidgetGetAccessibleNode(pTree, iCount, &tFocusedNode) == XUI_OK &&
			iFocusedNodeId == tFocusedNode.iId,
			"large tree resolves focused accessible node directly");
		iBefore = *pRenderCount;
		XUI_TEST_CHECK(__xuiTreeViewRender(pContext, pTarget) == XUI_OK, "large tree renders");
		XUI_TEST_CHECK(*pRenderCount > iBefore && *pRenderCount - iBefore <= 16, "large tree draws only viewport rows");
		if ( !bChain ) XUI_TEST_CHECK(__xuiTreeViewModalRegression(pContext, pTree, pTarget, pRenderCount), "18K modal regression");
		XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, 0, 0) == XUI_OK && xuiTreeViewGetVisibleCount(pTree) == 1, "large public collapse");
		XUI_TEST_CHECK(xuiTreeViewGetSelected(pTree) == 0 && xuiTreeViewGetScroll(pTree) == 0.0f, "collapse clamps scroll and selection");
		XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, 0, 1) == XUI_OK && xuiTreeViewGetVisibleCount(pTree) == iCount, "large public expand");
	}
cleanup:
	free(pNodes);
	return !iFailed;
}

static int __xuiTreeViewKey(xui_context pContext, int iKey)
{
	int iRet = xuiInputKeyDown(pContext, iKey, 0);
	return iRet == XUI_OK ? xuiDispatchPendingEvents(pContext) : iRet;
}

static int __xuiTreeViewKeyboardRegression(xui_context pContext, xui_widget pTree)
{
	xui_tree_view_node_t arrNodes[] = {
		__xuiTreeViewTestNode(6000, -1), __xuiTreeViewTestNode(6001, 6000),
		__xuiTreeViewTestNode(6002, 6001), __xuiTreeViewTestNode(6003, -1)
	};
	xui_rect_t tItem;
	xui_rect_t tWorld;
	uint64_t iFocusedNode;
	xui_accessible_node_t tFocusedNode = {.iSize = sizeof(tFocusedNode)};
	int iNotices;
	int iFailed = 0;
	arrNodes[1].bEnabled = 0;
	arrNodes[0].bCheckReserved = arrNodes[3].bCheckReserved = 1;
	XUI_TEST_CHECK(xuiTreeViewSetMetrics(pTree, 22, 18, 6, 1) == XUI_OK &&
		xuiTreeViewSetNodes(pTree, arrNodes, 4) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiSetFocusWidget(pContext, pTree) == XUI_OK && xuiTreeViewSetSelected(pTree, 6002) == XUI_OK,
		"keyboard ancestry setup");
	iNotices = xuiTreeViewGetSelectCount(pTree);
	XUI_TEST_CHECK(__xuiTreeViewKey(pContext, XUI_KEY_LEFT) == XUI_OK &&
		xuiTreeViewGetSelected(pTree) == 6000 && xuiTreeViewGetFocusIndex(pTree) == 0 &&
		xuiTreeViewGetSelectCount(pTree) == iNotices + 1, "Left skips disabled parent to enabled ancestor");
	XUI_TEST_CHECK(__xuiTreeViewKey(pContext, XUI_KEY_RIGHT) == XUI_OK &&
		xuiTreeViewGetSelected(pTree) == 6002, "Right stays in the subtree and skips disabled rows");
	XUI_TEST_CHECK(xuiTreeViewSetNodeEnabled(pTree, 6000, 0) == XUI_OK &&
		__xuiTreeViewKey(pContext, XUI_KEY_LEFT) == XUI_OK && xuiTreeViewGetSelected(pTree) == 6002 &&
		xuiTreeViewGetFocusIndex(pTree) == 2, "Left without an enabled ancestor preserves selection");
	XUI_TEST_CHECK(xuiTreeViewSetNodeEnabled(pTree, 6000, 1) == XUI_OK &&
		xuiTreeViewSetSelected(pTree, 6000) == XUI_OK, "select first checkable row");
	tWorld = xuiWidgetGetWorldRect(pTree);
	tItem = xuiTreeViewGetItemRect(pTree, 3);
	iNotices = xuiTreeViewGetSelectCount(pTree);
	XUI_TEST_CHECK(__xuiTreeViewClick(pContext, tWorld.fX + tItem.fX + 30, tWorld.fY + tItem.fY + 11) == XUI_OK &&
		xuiTreeViewGetSelected(pTree) == 6000 && xuiTreeViewGetFocusIndex(pTree) == 3 &&
		xuiTreeViewGetNodeChecked(pTree, 6003) && xuiTreeViewGetSelectCount(pTree) == iNotices &&
		xuiWidgetGetAccessibleNode(pTree, 4, &tFocusedNode) == XUI_OK &&
		xuiInternalAccessibilityGetFocusedNode(pTree, &iFocusedNode) == XUI_OK && iFocusedNode == tFocusedNode.iId,
		"checking a different row moves focus without selecting it");
	XUI_TEST_CHECK(__xuiTreeViewKey(pContext, XUI_KEY_SPACE) == XUI_OK &&
		!xuiTreeViewGetNodeChecked(pTree, 6003) && !xuiTreeViewGetNodeChecked(pTree, 6000) &&
		xuiTreeViewGetSelected(pTree) == 6000 && xuiTreeViewGetSelectCount(pTree) == iNotices,
		"Space acts on the focused checkbox, not the selected row");
	XUI_TEST_CHECK(__xuiTreeViewKey(pContext, XUI_KEY_UP) == XUI_OK && xuiTreeViewGetSelected(pTree) == 6002 &&
		xuiTreeViewGetFocusIndex(pTree) == 2, "Up starts at the focused row");
	XUI_TEST_CHECK(xuiTreeViewSetSelected(pTree, 6003) == XUI_OK, "select a row outside the branch");
	tItem = xuiTreeViewGetItemRect(pTree, 0);
	XUI_TEST_CHECK(__xuiTreeViewClick(pContext, tWorld.fX + tItem.fX + 12, tWorld.fY + tItem.fY + 11) == XUI_OK &&
		!xuiTreeViewGetNodeExpanded(pTree, 6000) && xuiTreeViewGetSelected(pTree) == 6003 &&
		xuiTreeViewGetFocusIndex(pTree) == 0, "expansion splice preserves the focused expander by identity");
	XUI_TEST_CHECK(__xuiTreeViewKey(pContext, XUI_KEY_RIGHT) == XUI_OK && xuiTreeViewGetNodeExpanded(pTree, 6000) &&
		xuiTreeViewGetSelected(pTree) == 6003 && xuiTreeViewGetFocusIndex(pTree) == 0,
		"Right expands the focused branch without changing selection");
	iNotices = xuiTreeViewGetSelectCount(pTree);
	XUI_TEST_CHECK(__xuiTreeViewKey(pContext, XUI_KEY_ENTER) == XUI_OK && xuiTreeViewGetSelected(pTree) == 6000 &&
		xuiTreeViewGetSelectCount(pTree) == iNotices + 1, "Enter activates the focused row exactly once");
cleanup:
	return !iFailed;
}

static void __xuiTreeViewReplaceOnSelect(xui_widget pTree, int iId, void* pUser)
{
	int* pStatus = pUser;
	xui_tree_view_node_t arrNodes[] = {__xuiTreeViewTestNode(iId, -1), __xuiTreeViewTestNode(99, iId)};
	*pStatus = xuiTreeViewSetNodes(pTree, arrNodes, 2);
}

static int __xuiTreeViewClippingRegression(xui_context pContext, xui_widget pRoot)
{
	xui_widget pOffset = NULL;
	xui_widget pScroll = NULL;
	xui_widget pClip = NULL;
	xui_widget pTree = NULL;
	xui_widget pViewport;
	xui_scroll_view_desc_t tScrollDesc = {.iSize = sizeof(tScrollDesc), .fContentWidth = 400,
		.fContentHeight = 300, .iPolicyX = XUI_SCROLLBAR_POLICY_HIDDEN, .iPolicyY = XUI_SCROLLBAR_POLICY_HIDDEN};
	xui_tree_view_node_t arrNodes[] = {__xuiTreeViewTestNode(0, -1), __xuiTreeViewTestNode(1, 0)};
	xui_rect_t tWorld;
	xui_rect_t tUnscrolled;
	xui_rect_t tItem;
	xui_accessible_node_t tAccessible = {.iSize = sizeof(tAccessible)};
	xui_event_t tDouble = {.iType = XUI_EVENT_POINTER_DOUBLE_CLICK, .iButton = XUI_POINTER_BUTTON_LEFT};
	float fX, fY;
	int iReplaceStatus = XUI_ERROR_INVALID_STATE;
	int iFailed = 0;
	int i, iPass;
	arrNodes[0].bCheckReserved = 1;
	XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pOffset) == XUI_OK && xuiWidgetAddChild(pRoot, pOffset) == XUI_OK &&
		xuiWidgetSetRect(pOffset, (xui_rect_t){265, 76, 250, 180}) == XUI_OK &&
		xuiScrollViewCreate(pContext, &pScroll, &tScrollDesc) == XUI_OK && xuiWidgetAddChild(pOffset, pScroll) == XUI_OK &&
		xuiWidgetSetRect(pScroll, (xui_rect_t){7, 9, 226, 148}) == XUI_OK &&
		xuiWidgetCreate(pContext, &pClip) == XUI_OK &&
		xuiWidgetAddChild(xuiScrollViewGetContentWidget(pScroll), pClip) == XUI_OK &&
		xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_CLIP) == XUI_OK &&
		xuiWidgetSetRect(pClip, (xui_rect_t){35, 41, 14, 65}) == XUI_OK &&
		xuiTreeViewCreate(pContext, &pTree, NULL) == XUI_OK && xuiWidgetAddChild(pClip, pTree) == XUI_OK &&
		xuiWidgetSetRect(pTree, (xui_rect_t){1, 2, 180, 60}) == XUI_OK &&
		xuiTreeViewSetMetrics(pTree, 22, 18, 6, 1) == XUI_OK &&
		xuiTreeViewSetNodes(pTree, arrNodes, 2) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"clipped tree setup");
	pViewport = xuiTreeViewGetViewportWidget(pTree);
	tUnscrolled = xuiWidgetGetWorldRect(pTree);
	for ( iPass = 0; iPass < 2; ++iPass ) {
		xui_rect_t tPaint = {0};
		XUI_TEST_CHECK(xuiScrollViewSetOffset(pScroll, 12 * iPass, 17 * iPass) == XUI_OK &&
			xuiLayout(pContext) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK && xuiBuildRenderTree(pContext) == XUI_OK,
			"build clipped viewport render node at both scroll offsets");
		for ( i = xuiGetRenderNodeCount(pContext) - 1; i >= 0; --i ) {
			xui_render_node_t tNode = {.iSize = sizeof(tNode)};
			XUI_TEST_CHECK(xuiGetRenderNode(pContext, i, &tNode) == XUI_OK, "read render node");
			if ( tNode.pWidget != pViewport ) continue;
			tWorld = xuiWidgetGetWorldRect(pClip);
			XUI_TEST_CHECK(tNode.tPaintRect.fW > 0 && tNode.tPaintRect.fW < tNode.tWorldRect.fW &&
				tNode.tPaintRect.fX + tNode.tPaintRect.fW == tWorld.fX + tWorld.fW,
				"composited viewport ends at the translated ancestor clip edge");
			tPaint = tNode.tPaintRect;
			break;
		}
		XUI_TEST_CHECK(i >= 0, "visible part of clipped viewport is rendered");
		tWorld = xuiWidgetGetWorldRect(pTree);
		XUI_TEST_CHECK(tWorld.fX == tUnscrolled.fX - 12 * iPass && tWorld.fY == tUnscrolled.fY - 17 * iPass,
			"outer scroll translates the tree in both axes");
		tItem = xuiTreeViewGetItemRect(pTree, 0);
		XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pTree, 0, &tAccessible) == XUI_OK &&
			tAccessible.tBounds.fX + tAccessible.tBounds.fW == tPaint.fX + tPaint.fW &&
			(tAccessible.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0,
			"tree accessible root ends at the translated ancestor clip edge");
		XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pTree, 1, &tAccessible) == XUI_OK &&
			tAccessible.tBounds.fX == tPaint.fX && tAccessible.tBounds.fW == tPaint.fW &&
			tAccessible.tBounds.fY == tWorld.fY + tItem.fY &&
			(tAccessible.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0,
			"partially clipped accessible row keeps only visible pixels");
		fX = tWorld.fX + tItem.fX;
		fY = tWorld.fY + tItem.fY + 11;
		XUI_TEST_CHECK(xuiInputPointerDown(pContext, fX + 8, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pTree,
			"visible part of clipped expander captures");
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, fX + 17, fY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
			xuiTreeViewGetNodeExpanded(pTree, 0), "release on clipped part of same expander does not toggle");
	}
	XUI_TEST_CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){35, 41, 14, 15}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiWidgetGetAccessibleNode(pTree, 2, &tAccessible) == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0 && tAccessible.tBounds.fH == 0 &&
		(tAccessible.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW)) != 0,
		"fully ancestor-clipped row is offscreen but remains discoverable");
	XUI_TEST_CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){35, 41, 14, 65}) == XUI_OK,
		"restore ancestor clip for pointer tests");
	/* Remove the local clip and scroll the expander through the outer viewport edge. */
	tWorld = xuiWidgetGetWorldRect(xuiScrollViewGetViewportWidget(pScroll));
	XUI_TEST_CHECK(xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_VISIBLE) == XUI_OK &&
		xuiScrollViewSetOffset(pScroll, tUnscrolled.fX + tItem.fX - tWorld.fX + 12, 17) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "scroll viewport clips the expander with no local clip");
	tWorld = xuiWidgetGetWorldRect(pTree);
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, tWorld.fX + tItem.fX + 17, fY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pTree &&
		xuiInputPointerUp(pContext, tWorld.fX + tItem.fX + 8, fY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiTreeViewGetNodeExpanded(pTree, 0), "captured release respects the outer scroll viewport edge");
	XUI_TEST_CHECK(xuiScrollViewSetOffset(pScroll, 12, 17) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiInputPointerDown(pContext, fX + 8, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pTree &&
		xuiInputPointerUp(pContext, fX + 80, fY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiTreeViewGetNodeExpanded(pTree, 0),
		"release on the row body does not activate its captured expander");
	XUI_TEST_CHECK(__xuiTreeViewClick(pContext, fX + 17, fY) == XUI_OK && !xuiTreeViewGetNodeExpanded(pTree, 0),
		"unclipped expander still toggles on matching release");
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, fX + 30, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pTree &&
		xuiInputPointerUp(pContext, fX + 80, fY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && !xuiTreeViewGetNodeChecked(pTree, 0),
		"release on the row body does not activate its captured checkbox");
	tDouble.pTarget = pTree;
	tDouble.fX = fX + 17;
	tDouble.fY = fY;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tDouble) == XUI_OK && !xuiTreeViewGetNodeExpanded(pTree, 0),
		"decoration double-click does not bypass pointer-up");
	tDouble.fX = fX + 80;
	XUI_TEST_CHECK(xuiTreeViewSetSelect(pTree, __xuiTreeViewReplaceOnSelect, &iReplaceStatus) == XUI_OK &&
		xuiTreeViewSetSelected(pTree, -1) == XUI_OK && xuiDispatchEvent(pContext, &tDouble) == XUI_OK &&
		iReplaceStatus == XUI_OK && xuiTreeViewGetNodeExpanded(pTree, 0) && xuiTreeViewGetNodeById(pTree, 99) != NULL,
		"stale double-click cannot toggle the replacement branch with the same ID");
cleanup:
	if ( pTree != NULL ) xuiWidgetDestroy(pTree);
	if ( pClip != NULL ) xuiWidgetDestroy(pClip);
	if ( pScroll != NULL ) xuiWidgetDestroy(pScroll);
	if ( pOffset != NULL ) xuiWidgetDestroy(pOffset);
	return !iFailed;
}

static int __xuiTreeViewPressedIndexRegression(xui_context pContext, xui_widget pTree)
{
	xui_tree_view_node_t arrNodes[4];
	xui_rect_t tItem;
	xui_rect_t tWorld;
	float fX;
	float fY;
	int iFailed = 0;
	int i;
	for ( i = 0; i < 4; i++ ) arrNodes[i] = __xuiTreeViewTestNode(i, (i == 1) ? 0 : -1);
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, arrNodes, 4) == XUI_OK && xuiLayout(pContext) == XUI_OK, "pressed-index tree");
	tWorld = xuiWidgetGetWorldRect(pTree);
	tItem = xuiTreeViewGetItemRect(pTree, 2);
	fX = tWorld.fX + tItem.fX + 90.0f;
	fY = tWorld.fY + tItem.fY + 10.0f;
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK, "press suffix row");
	XUI_TEST_CHECK(xuiGetPointerCapture(pContext) == pTree, "pressed row captures");
	XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, 0, 0) == XUI_OK, "splice above pressed row");
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK, "release after suffix moves");
	XUI_TEST_CHECK(xuiTreeViewGetSelected(pTree) != 3 && xuiGetPointerCapture(pContext) == NULL, "stale row index cannot activate the next ID");
	XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, 0, 1) == XUI_OK, "restore pressed-index tree");
	tItem = xuiTreeViewGetItemRect(pTree, 1);
	fY = tWorld.fY + tItem.fY + 10.0f;
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK, "press descendant");
	XUI_TEST_CHECK(xuiTreeViewSetNodeExpanded(pTree, 0, 0) == XUI_OK, "hide pressed descendant");
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK, "release hidden descendant");
	XUI_TEST_CHECK(xuiTreeViewGetSelected(pTree) != 2 && xuiGetPointerCapture(pContext) == NULL, "hidden press is canceled and capture released");
cleanup:
	return !iFailed;
}

static int __xuiTreeViewContractRegression(xui_context pContext, xui_widget pRoot,
	xui_widget pTree, xui_surface pTarget)
{
	xui_tree_view_node_t arrNodes[24];
	xui_tree_view_desc_t tDesc;
	xui_tree_view_destroy_state_t tDestroy;
	xui_accessible_node_t tAccessible;
	xui_widget pInvalid;
	xui_widget pTemp;
	xui_rect_t tWorld;
	xui_rect_t tItem;
	float fOldItemHeight;
	float fItemHeight;
	float fContentHeight;
	float fX;
	float fY;
	int iFailed = 0;
	int iRet;
	int i;

	pTemp = NULL;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	pInvalid = pRoot;
	tDesc.fItemHeight = INFINITY;
	XUI_TEST_CHECK(xuiTreeViewCreate(pContext, &pInvalid, &tDesc) == XUI_ERROR_INVALID_ARGUMENT &&
		pInvalid == NULL, "invalid descriptor clears output");
	pInvalid = pRoot;
	tDesc.fItemHeight = 0.0f;
	tDesc.iNodeCount = 1;
	XUI_TEST_CHECK(xuiTreeViewCreate(pContext, &pInvalid, &tDesc) == XUI_ERROR_INVALID_ARGUMENT &&
		pInvalid == NULL, "missing node array clears output");

	for ( i = 0; i < 20; i++ ) arrNodes[i] = __xuiTreeViewTestNode(1000 + i, -1);
	arrNodes[20] = __xuiTreeViewTestNode(2000, -1);
	arrNodes[20].bExpanded = 0;
	arrNodes[21] = __xuiTreeViewTestNode(2001, 2000);
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, arrNodes, 22) == XUI_OK &&
		xuiTreeViewGetVisibleIndexOfId(pTree, 2001) < 0, "hidden descendant setup");
	XUI_TEST_CHECK(xuiTreeViewSetScroll(pTree, 0.0f) == XUI_OK &&
		xuiTreeViewEnsureVisible(pTree, 2001) == XUI_OK, "ensure hidden descendant");
	XUI_TEST_CHECK(xuiTreeViewGetNodeExpanded(pTree, 2000) &&
		xuiTreeViewGetVisibleIndexOfId(pTree, 2001) >= 0 && xuiTreeViewGetScroll(pTree) > 0.0f,
		"ensure visible expands ancestors and scrolls");
	XUI_TEST_CHECK(xuiTreeViewEnsureVisible(pTree, 999999) == XUI_ERROR_INVALID_ARGUMENT,
		"ensure visible rejects missing ID");

	XUI_TEST_CHECK(xuiTreeViewGetMetrics(pTree, &fOldItemHeight, NULL, NULL, NULL) == XUI_OK,
		"read old tree metrics");
	XUI_TEST_CHECK(xuiTreeViewSetMetrics(pTree, XUI_LAYOUT_UNBOUNDED, 0.0f, 0.0f, 0.0f) ==
		XUI_ERROR_INVALID_ARGUMENT, "oversized metrics rejected");
	XUI_TEST_CHECK(xuiTreeViewGetMetrics(pTree, &fItemHeight, NULL, NULL, NULL) == XUI_OK &&
		__xuiTreeViewNear(fItemHeight, fOldItemHeight), "rejected metrics preserve state");
	XUI_TEST_CHECK(xuiTreeViewSetMetrics(pTree, 30.0f, 18.0f, 6.0f, 1.0f) == XUI_OK &&
		xuiScrollModelGetContentSize(xuiTreeViewGetModel(pTree), NULL, &fContentHeight) == XUI_OK &&
		__xuiTreeViewNear(fContentHeight, 22.0f * 30.0f), "metrics update content extent immediately");

	arrNodes[0] = __xuiTreeViewTestNode(3000, -1);
	arrNodes[1] = __xuiTreeViewTestNode(3001, 3000);
	arrNodes[1].bEnabled = 0;
	arrNodes[2] = __xuiTreeViewTestNode(3002, -1);
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, arrNodes, 3) == XUI_OK &&
		xuiTreeViewSetSelected(pTree, 3000) == XUI_OK && xuiSetFocusWidget(pContext, pTree) == XUI_OK,
		"keyboard subtree setup");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pTree) == 4 &&
		xuiWidgetGetAccessibleNode(pTree, 0, &tAccessible) == XUI_OK &&
		tAccessible.iRole == XUI_ACCESSIBLE_ROLE_TREE &&
		tAccessible.iRowCount == 3 &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_VERTICAL) != 0,
		"tree accessibility root");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pTree, 1, &tAccessible) == XUI_OK &&
		tAccessible.iRole == XUI_ACCESSIBLE_ROLE_TREE_ITEM &&
		strcmp(tAccessible.sName, "indexed node") == 0 &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_EXPANDED) != 0 &&
		(tAccessible.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_COLLAPSE)) != 0,
		"tree accessibility item");
	const uint64_t parentAccessibleId = tAccessible.iId;
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pTree, 2, &tAccessible) == XUI_OK &&
		tAccessible.iParentId == parentAccessibleId &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0 &&
		xuiWidgetPerformAccessibleAction(pTree, tAccessible.iId,
			XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_ERROR_INVALID_STATE,
		"disabled tree item rejects accessibility action");
	XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(pTree, parentAccessibleId,
		XUI_ACCESSIBLE_ACTION_COLLAPSE, NULL) == XUI_OK &&
		xuiTreeViewGetVisibleIndexOfId(pTree, 3001) < 0 &&
		xuiWidgetPerformAccessibleAction(pTree, parentAccessibleId,
			XUI_ACCESSIBLE_ACTION_EXPAND, NULL) == XUI_OK &&
		xuiTreeViewGetVisibleIndexOfId(pTree, 3001) >= 0,
		"tree accessibility expand and collapse");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pTree, 3, &tAccessible) == XUI_OK &&
		xuiWidgetPerformAccessibleAction(pTree, tAccessible.iId,
			XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_OK &&
		xuiTreeViewGetSelected(pTree) == 3002 &&
		xuiTreeViewSetSelected(pTree, 3000) == XUI_OK,
		"tree accessibility selection");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_RIGHT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetSelected(pTree) == 3000,
		"right key does not escape current subtree");
	XUI_TEST_CHECK(xuiTreeViewSetNodeDecorations(pTree, 3000, 0, 1) == XUI_OK,
		"keyboard check decoration");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_SPACE, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetNodeChecked(pTree, 3000),
		"space toggles checkable row");

	arrNodes[0] = __xuiTreeViewTestNode(4000, -1);
	arrNodes[1] = __xuiTreeViewTestNode(4001, -1);
	XUI_TEST_CHECK(xuiTreeViewSetNodes(pTree, arrNodes, 2) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"multi-pointer tree setup");
	tWorld = xuiWidgetGetWorldRect(pTree);
	tItem = xuiTreeViewGetItemRect(pTree, 0);
	fX = tWorld.fX + tItem.fX + 80.0f;
	fY = tWorld.fY + tItem.fY + tItem.fH * 0.5f;
	iRet = xuiInputPointerDownEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH, (int)fX, (int)fY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetSelected(pTree) == 4000 &&
		xuiGetPointerCaptureEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH) == pTree,
		"first touch owns tree press");
	tItem = xuiTreeViewGetItemRect(pTree, 1);
	fY = tWorld.fY + tItem.fY + tItem.fH * 0.5f;
	iRet = xuiInputPointerDownEx(pContext, 702u, XUI_POINTER_TYPE_TOUCH, (int)fX, (int)fY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 702u, XUI_POINTER_TYPE_TOUCH,
		(int)fX, (int)fY, XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetSelected(pTree) == 4000 &&
		xuiGetPointerCaptureEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH) == pTree,
		"unrelated touch cannot select or release tree press");
	tItem = xuiTreeViewGetItemRect(pTree, 0);
	fY = tWorld.fY + tItem.fY + tItem.fH * 0.5f;
	iRet = xuiInputPointerUpEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH, (int)fX, (int)fY,
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"owning touch releases tree press");

	XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 0) == XUI_OK && xuiTreeViewSetSelected(pTree, -1) == XUI_OK,
		"effective disabled setup");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pTree, 0, &tAccessible) == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0 &&
		tAccessible.iActions == 0 &&
		xuiWidgetPerformAccessibleAction(pTree, 1u,
			XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_ERROR_INVALID_ARGUMENT,
		"disabled tree rejects accessibility actions");
	iRet = __xuiTreeViewClick(pContext, fX, fY);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetSelected(pTree) == -1,
		"disabled ancestor blocks direct tree interaction");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 1) == XUI_OK, "restore root enabled state");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.arrNodes = arrNodes;
	tDesc.iNodeCount = 2;
	memset(&tDestroy, 0, sizeof(tDestroy));
	pTemp = NULL;
	iRet = xuiTreeViewCreate(pContext, &pTemp, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pTemp);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pTemp, (xui_rect_t){280.0f, 20.0f, 180.0f, 70.0f});
	tDestroy.ppWidget = &pTemp;
	if ( iRet == XUI_OK ) iRet = xuiTreeViewSetSelect(pTemp, __xuiTreeViewDestroyOnSelect, &tDestroy);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection destroy tree setup");
	tWorld = xuiWidgetGetWorldRect(pTemp);
	tItem = xuiTreeViewGetItemRect(pTemp, 1);
	fX = tWorld.fX + tItem.fX + 70.0f;
	fY = tWorld.fY + tItem.fY + tItem.fH * 0.5f;
	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pTemp == NULL && tDestroy.iCount == 1,
		"selection callback may destroy tree");

	memset(&tDestroy, 0, sizeof(tDestroy));
	pTemp = NULL;
	iRet = xuiTreeViewCreate(pContext, &pTemp, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pTemp);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pTemp, (xui_rect_t){280.0f, 20.0f, 180.0f, 70.0f});
	tDestroy.ppWidget = &pTemp;
	if ( iRet == XUI_OK ) iRet = xuiTreeViewSetContextMenu(pTemp, __xuiTreeViewDestroyOnContext, &tDestroy);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "context destroy tree setup");
	tWorld = xuiWidgetGetWorldRect(pTemp);
	tItem = xuiTreeViewGetItemRect(pTemp, 1);
	fX = tWorld.fX + tItem.fX + 70.0f;
	fY = tWorld.fY + tItem.fY + tItem.fH * 0.5f;
	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_RIGHT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_RIGHT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pTemp == NULL && tDestroy.iCount == 1,
		"context callback may destroy tree");

	memset(&tDestroy, 0, sizeof(tDestroy));
	pTemp = NULL;
	iRet = xuiTreeViewCreate(pContext, &pTemp, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pTemp);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pTemp, (xui_rect_t){280.0f, 20.0f, 180.0f, 70.0f});
	tDestroy.ppWidget = &pTemp;
	if ( iRet == XUI_OK ) iRet = xuiTreeViewSetItemRenderer(pTemp, __xuiTreeViewDestroyOnRender, &tDestroy);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = __xuiTreeViewRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && pTemp == NULL && tDestroy.iCount == 1,
		"item renderer may destroy tree");

cleanup:
	if ( pTemp != NULL && xuiWidgetGetContext(pTemp) == pContext ) (void)xuiWidgetDestroy(pTemp);
	return !iFailed;
}

int main(void)
{
	xui_test_recorder_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pTree;
	xui_surface pTarget;
	xui_surface pCache;
	xui_tree_view_desc_t tDesc;
	xui_rect_t tItem;
	xui_rect_t tTreeWorld;
	uint32_t iBorderColor;
	float fScroll;
	int iSelectCount;
	int iRenderCount;
	xui_tree_view_event_state_t tEventState;
	int iFailed;
	int iRet;
	int i;
	char arrText[48][32];
	xui_tree_view_node_t arrInvalidNodes[3];

	pContext = NULL;
	pRoot = NULL;
	pTree = NULL;
	pTarget = NULL;
	pCache = NULL;
	iBorderColor = XUI_COLOR_RGBA(96, 148, 204, 255);
	iSelectCount = 0;
	iRenderCount = 0;
	memset(&tEventState, 0, sizeof(tEventState));
	iFailed = 0;
	xuiTestRecorderInit(&tState);
	g_onTreeViewDrawRectFill = tState.hooks.drawRectFill;
	g_onTreeViewDrawRectStroke = tState.hooks.drawRectStroke;
	tState.hooks.drawRectFill = __xuiTreeViewTestDrawRectFill;
	tState.hooks.drawRectStroke = __xuiTreeViewTestDrawRectStroke;
	tState.hooks.drawLine = __xuiTreeViewTestDrawLine;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 520.0f, 340.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 520.0f, 340.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.fItemHeight = 22.0f;
	iRet = xuiTreeViewCreate(pContext, &pTree, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTree != NULL, "treeview create");
	iRet = xuiWidgetAddChild(pRoot, pTree);
	XUI_TEST_CHECK(iRet == XUI_OK, "add treeview");
	xuiWidgetSetRect(pTree, (xui_rect_t){24.0f, 20.0f, 240.0f, 132.0f});
	iRet = xuiTreeViewSetSelect(pTree, __xuiTreeViewSelected, &iSelectCount);
	XUI_TEST_CHECK(iRet == XUI_OK, "select callback");
	iRet = xuiWidgetSetEventCallback(pTree, __xuiTreeViewEvent, &tEventState);
	XUI_TEST_CHECK(iRet == XUI_OK, "event callback");
	iRet = xuiTreeViewSetContextMenu(pTree, __xuiTreeViewContext, &tEventState);
	XUI_TEST_CHECK(iRet == XUI_OK, "context callback");
	iRet = xuiTreeViewSetItemRenderer(pTree, __xuiTreeViewRenderItem, &iRenderCount);
	XUI_TEST_CHECK(iRet == XUI_OK, "renderer callback");
	iRet = xuiTreeViewSetColors(pTree,
		XUI_COLOR_RGBA(247, 251, 255, 255),
		iBorderColor,
		XUI_COLOR_RGBA(0, 0, 0, 0),
		XUI_COLOR_RGBA(255, 255, 255, 0),
		XUI_COLOR_RGBA(228, 240, 252, 255),
		XUI_COLOR_RGBA(47, 128, 237, 255),
		XUI_COLOR_RGBA(31, 49, 68, 255),
		XUI_COLOR_RGBA(150, 162, 176, 180));
	XUI_TEST_CHECK(iRet == XUI_OK, "transparent focus color setup");

	iRet = xuiTreeViewAddNode(pTree, 10, -1, "Project");
	XUI_TEST_CHECK(iRet == XUI_OK, "add root");
	iRet = xuiTreeViewAddNode(pTree, 20, 10, "src");
	XUI_TEST_CHECK(iRet == XUI_OK, "add src");
	iRet = xuiTreeViewAddNode(pTree, 30, 20, "xui_tree_view.c");
	XUI_TEST_CHECK(iRet == XUI_OK, "add source file");
	iRet = xuiTreeViewAddNode(pTree, 40, 20, "disabled file");
	XUI_TEST_CHECK(iRet == XUI_OK, "add disabled file");
	iRet = xuiTreeViewAddNode(pTree, 50, 10, "examples");
	XUI_TEST_CHECK(iRet == XUI_OK, "add examples");
	iRet = xuiTreeViewAddNode(pTree, 60, 50, "xui_treeview");
	XUI_TEST_CHECK(iRet == XUI_OK, "add hidden child");
	iRet = xuiTreeViewAddNode(pTree, 70, 10, "docs");
	XUI_TEST_CHECK(iRet == XUI_OK, "add docs");
	iRet = xuiTreeViewSetNodeExpanded(pTree, 10, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "expand root");
	iRet = xuiTreeViewSetNodeExpanded(pTree, 20, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "expand src");
	iRet = xuiTreeViewSetNodeEnabled(pTree, 40, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable node");
	iRet = xuiTreeViewSetNodeChecked(pTree, 30, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "check node");
	iRet = xuiTreeViewSetNodeDecorations(pTree, 70, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "decorations");
	iRet = xuiTreeViewSetSelected(pTree, 30);
	XUI_TEST_CHECK(iRet == XUI_OK, "set selected");

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 520, 340, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "update");
	iRet = __xuiTreeViewRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && iRenderCount > 0, "render rows");

	XUI_TEST_CHECK(xuiTreeViewGetNodeCount(pTree) == 7, "node count");
	XUI_TEST_CHECK(xuiTreeViewGetVisibleCount(pTree) == 6, "visible count");
	XUI_TEST_CHECK(xuiTreeViewGetVisibleNodeId(pTree, 2) == 30, "visible node id");
	XUI_TEST_CHECK(xuiTreeViewGetSelected(pTree) == 30, "initial selected");
	XUI_TEST_CHECK(xuiTreeViewGetNodeEnabled(pTree, 40) == 0, "disabled node state");
	XUI_TEST_CHECK(xuiTreeViewGetNodeChecked(pTree, 30) == 1, "checked state");
	XUI_TEST_CHECK(xuiTreeViewGetFrameWidget(pTree) != NULL, "frame exists");
	XUI_TEST_CHECK(xuiTreeViewGetViewportWidget(pTree) != NULL, "viewport exists");
	XUI_TEST_CHECK(xuiScrollFrameIsVScrollBarVisible(xuiTreeViewGetFrameWidget(pTree)), "vertical bar visible");
	XUI_TEST_CHECK(!xuiScrollFrameIsHScrollBarVisible(xuiTreeViewGetFrameWidget(pTree)), "horizontal bar hidden");
	memset(arrInvalidNodes, 0, sizeof(arrInvalidNodes));
	arrInvalidNodes[0].iId = 800;
	arrInvalidNodes[0].iParent = -1;
	arrInvalidNodes[0].sText = "candidate root";
	arrInvalidNodes[0].bEnabled = 1;
	arrInvalidNodes[1].iId = 801;
	arrInvalidNodes[1].iParent = 800;
	arrInvalidNodes[1].sText = "candidate child";
	arrInvalidNodes[1].bEnabled = 1;
	arrInvalidNodes[2].iId = 800;
	arrInvalidNodes[2].iParent = -1;
	arrInvalidNodes[2].sText = "duplicate";
	arrInvalidNodes[2].bEnabled = 1;
	iRet = xuiTreeViewSetNodes(pTree, arrInvalidNodes, 3);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject invalid replacement tree");
	XUI_TEST_CHECK(xuiTreeViewGetNodeCount(pTree) == 7 && xuiTreeViewGetNodeById(pTree, 30) != NULL &&
		xuiTreeViewGetSelected(pTree) == 30, "failed replacement preserves tree state");
	g_iTreeViewChevronLineCount = 0;
	g_iTreeViewWhiteChevronLineCount = 0;
	g_fTreeViewChevronMinX = 1000000.0f;
	iRet = xuiTreeViewSetMetrics(pTree, 22.0f, 18.0f, 0.0f, 1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "zero-padding expander setup");
	iRet = xuiTreeViewSetSelected(pTree, 20);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetSelected(pTree) == 20, "select expandable row");
	iRet = __xuiTreeViewRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && g_iTreeViewChevronLineCount >= 2, "expander chevron rendered");
	XUI_TEST_CHECK(g_iTreeViewWhiteChevronLineCount >= 2, "selected expander contrast");
	XUI_TEST_CHECK(g_fTreeViewChevronMinX >= 3.0f, "expander chevron clears left border");
	iRet = xuiTreeViewSetColors(pTree,
		XUI_COLOR_RGBA(247, 251, 255, 255), iBorderColor, g_iTreeViewRowFocusColor,
		XUI_COLOR_RGBA(255, 255, 255, 0), XUI_COLOR_RGBA(228, 240, 252, 255),
		XUI_COLOR_RGBA(47, 128, 237, 255), XUI_COLOR_RGBA(31, 49, 68, 255),
		XUI_COLOR_RGBA(150, 162, 176, 180));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewSetSelected(pTree, 10) == XUI_OK &&
		xuiSetFocusWidget(pContext, pTree) == XUI_OK, "focused root order setup");
	g_iTreeViewDrawOrder = g_iTreeViewRootExpanderOrder = g_iTreeViewRowFocusOrder = 0;
	g_bTreeViewTrackFocusOrder = 1;
	iRet = __xuiTreeViewRender(pContext, pTarget);
	g_bTreeViewTrackFocusOrder = 0;
	XUI_TEST_CHECK(iRet == XUI_OK && g_iTreeViewRootExpanderOrder > 0 &&
		g_iTreeViewRowFocusOrder > g_iTreeViewRootExpanderOrder,
		"focused row outline renders above root expander decoration");
	iRet = xuiTreeViewSetColors(pTree,
		XUI_COLOR_RGBA(247, 251, 255, 255), iBorderColor, XUI_COLOR_RGBA(0, 0, 0, 0),
		XUI_COLOR_RGBA(255, 255, 255, 0), XUI_COLOR_RGBA(228, 240, 252, 255),
		XUI_COLOR_RGBA(47, 128, 237, 255), XUI_COLOR_RGBA(31, 49, 68, 255),
		XUI_COLOR_RGBA(150, 162, 176, 180));
	XUI_TEST_CHECK(iRet == XUI_OK, "restore transparent focus color");
	iRet = xuiTreeViewSetMetrics(pTree, 22.0f, 18.0f, 6.0f, 1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore tree metrics");
	iRet = xuiTreeViewSetSelected(pTree, 30);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetSelected(pTree) == 30, "restore selected row");

	tTreeWorld = xuiWidgetGetWorldRect(pTree);
	tItem = xuiTreeViewGetItemRect(pTree, xuiTreeViewGetVisibleIndexOfId(pTree, 40));
	iRet = __xuiTreeViewClick(pContext, tTreeWorld.fX + tItem.fX + 88.0f, tTreeWorld.fY + tItem.fY + 10.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "click disabled");
	XUI_TEST_CHECK(xuiTreeViewGetSelected(pTree) == 30 && iSelectCount == 0, "disabled not selected");

	tItem = xuiTreeViewGetItemRect(pTree, xuiTreeViewGetVisibleIndexOfId(pTree, 50));
	iRet = __xuiTreeViewClick(pContext, tTreeWorld.fX + tItem.fX + 86.0f, tTreeWorld.fY + tItem.fY + 10.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "click row");
	XUI_TEST_CHECK(xuiTreeViewGetSelected(pTree) == 50 && iSelectCount == 1, "row selects");
	XUI_TEST_CHECK(xuiGetFocusWidget(pContext) == pTree, "click focus");
	iRet = __xuiTreeViewRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "render focused tree");
	pCache = xuiWidgetGetCacheSurface(pTree, xuiWidgetGetStateId(pTree));
	XUI_TEST_CHECK((pCache != NULL) && (xuiTestSurfaceGetLastColor(pCache) == iBorderColor), "focused tree keeps border");

	tItem = xuiTreeViewGetItemRect(pTree, xuiTreeViewGetVisibleIndexOfId(pTree, 30));
	iRet = __xuiTreeViewClick(pContext, tTreeWorld.fX + tItem.fX + 66.0f, tTreeWorld.fY + tItem.fY + 11.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "click checkbox");
	XUI_TEST_CHECK(xuiTreeViewGetNodeChecked(pTree, 30) == 0, "checkbox toggles");

	tItem = xuiTreeViewGetItemRect(pTree, xuiTreeViewGetVisibleIndexOfId(pTree, 10));
	iRet = __xuiTreeViewClick(pContext, tTreeWorld.fX + tItem.fX + 12.0f, tTreeWorld.fY + tItem.fY + 11.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "click expander");
	XUI_TEST_CHECK(xuiTreeViewGetNodeExpanded(pTree, 10) == 0 && xuiTreeViewGetVisibleCount(pTree) == 1, "expander collapses");
	XUI_TEST_CHECK(xuiTreeViewGetSelected(pTree) == 10, "collapse fallback selected");

	iRet = xuiInputKeyDown(pContext, XUI_KEY_RIGHT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetNodeExpanded(pTree, 10) == 1, "keyboard right expands");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_DOWN, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetSelected(pTree) == 20, "keyboard down selects child");

	tItem = xuiTreeViewGetItemRect(pTree, xuiTreeViewGetVisibleIndexOfId(pTree, 70));
	iRet = __xuiTreeViewClickButton(pContext, tTreeWorld.fX + tItem.fX + 72.0f,
		tTreeWorld.fY + tItem.fY + 10.0f, XUI_POINTER_BUTTON_RIGHT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetSelected(pTree) == 70, "right click selects");
	XUI_TEST_CHECK(tEventState.iContextMenuCount == 1 && tEventState.iContextNode == 70,
		"right click semantic callback");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_CONTEXT_MENU, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tEventState.iContextMenuCount == 2 &&
		tEventState.iContextNode == 70 && tEventState.iContextVisible >= 0 &&
		tEventState.fContextX >= tTreeWorld.fX && tEventState.fContextY >= tTreeWorld.fY,
		"menu key selected node anchor");

	tItem = xuiTreeViewGetItemRect(pTree, xuiTreeViewGetVisibleIndexOfId(pTree, 50));
	XUI_TEST_CHECK(xuiTreeViewGetNodeExpanded(pTree, 50) == 0, "double click branch starts collapsed");
	iRet = __xuiTreeViewClickButton(pContext, tTreeWorld.fX + tItem.fX + 84.0f,
		tTreeWorld.fY + tItem.fY + 10.0f, XUI_POINTER_BUTTON_RIGHT);
	if ( iRet == XUI_OK ) iRet = __xuiTreeViewClickButton(pContext, tTreeWorld.fX + tItem.fX + 84.0f,
		tTreeWorld.fY + tItem.fY + 10.0f, XUI_POINTER_BUTTON_RIGHT);
	XUI_TEST_CHECK(iRet == XUI_OK && tEventState.iRightDoubleClickCount == 1 &&
		tEventState.iContextMenuCount == 4 && tEventState.iContextNode == 50 &&
		xuiTreeViewGetSelected(pTree) == 50, "right double click preserves pointer and context events");
	XUI_TEST_CHECK(xuiTreeViewGetNodeExpanded(pTree, 50) == 0, "right double click does not expand branch");

	iRet = __xuiTreeViewClick(pContext, tTreeWorld.fX + tItem.fX + 84.0f, tTreeWorld.fY + tItem.fY + 10.0f);
	if ( iRet == XUI_OK ) iRet = __xuiTreeViewClick(pContext, tTreeWorld.fX + tItem.fX + 84.0f, tTreeWorld.fY + tItem.fY + 10.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTreeViewGetNodeExpanded(pTree, 50) == 1 &&
		tEventState.iLeftDoubleClickCount >= 1, "left double click expands and notifies");

	for ( i = 0; i < 36; i++ ) {
		snprintf(arrText[i], sizeof(arrText[i]), "Generated item %02d", i + 1);
		iRet = xuiTreeViewAddNode(pTree, 1000 + i, 50, arrText[i]);
		XUI_TEST_CHECK(iRet == XUI_OK, "add scroll item");
	}
	iRet = xuiTreeViewEnsureVisible(pTree, 1035);
	XUI_TEST_CHECK(iRet == XUI_OK, "ensure visible");
	fScroll = xuiTreeViewGetScroll(pTree);
	XUI_TEST_CHECK(fScroll > 0.0f, "ensure scrolls");
	tItem = xuiTreeViewGetItemRect(pTree, xuiTreeViewGetVisibleIndexOfId(pTree, 1035));
	XUI_TEST_CHECK(tItem.fY + tItem.fH <= xuiTreeViewGetViewportRect(pTree).fY + xuiTreeViewGetViewportRect(pTree).fH + 0.01f, "item visible");
	XUI_TEST_CHECK(__xuiTreeViewIndexRegression(pTree), "indexed tree public API regressions");
	XUI_TEST_CHECK(__xuiTreeViewLargeRegression(pContext, pTree, pTarget, &iRenderCount), "large public tree regressions");
	XUI_TEST_CHECK(__xuiTreeViewPressedIndexRegression(pContext, pTree), "pressed row ID regressions");
	XUI_TEST_CHECK(__xuiTreeViewContractRegression(pContext, pRoot, pTree, pTarget),
		"tree contract regressions");
	{
		int bKeyboard = __xuiTreeViewKeyboardRegression(pContext, pTree);
		int bClipping = __xuiTreeViewClippingRegression(pContext, pRoot);
		XUI_TEST_CHECK(bKeyboard && bClipping, "tree keyboard and clipping regressions");
	}
	XUI_TEST_CHECK(__xuiTreeViewDecorationHitRegression(pContext, pTree), "tree decoration hit regressions");
	iRenderCount = 0;
	XUI_TEST_CHECK(__xuiTreeViewRender(pContext, pTarget) == XUI_OK && iRenderCount > 0,
		"paint only visible rows at their reported bounds");
	iRenderCount = 0;
	XUI_TEST_CHECK(xuiTreeViewSetScroll(pTree, 0) == XUI_OK && xuiUpdate(pContext, 0.016f) == XUI_OK &&
		__xuiTreeViewRender(pContext, pTarget) == XUI_OK && iRenderCount > 0,
		"programmatic scroll refreshes cached tree rows");
	iRenderCount = 0;
	XUI_TEST_CHECK(xuiTreeViewEnsureVisible(pTree, 4123) == XUI_OK &&
		__xuiTreeViewRender(pContext, pTarget) == XUI_OK && iRenderCount > 0,
		"revealing a row also refreshes the viewport");
	iRenderCount = 0;
	XUI_TEST_CHECK(xuiTreeViewSetScroll(pTree, xuiTreeViewGetScroll(pTree)) == XUI_OK &&
		xuiTreeViewEnsureVisible(pTree, 4123) == XUI_OK &&
		__xuiTreeViewRender(pContext, pTarget) == XUI_OK && iRenderCount == 0,
		"unchanged scroll and reveal reuse the viewport");

cleanup:
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_tree_view_test passed\n");
	return 0;
}
