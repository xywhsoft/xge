#include "xui.h"
#include "xui_test_proxy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_toolbar_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_toolbar_test_events_t {
	int iSelectCount;
	int iOverflowCount;
	int iLastIndex;
	int iLastValue;
	int iOverflowFirst;
	int iOverflowItems;
} xui_toolbar_test_events_t;

typedef struct xui_toolbar_test_destroy_t {
	int iCount;
} xui_toolbar_test_destroy_t;

static int __xuiToolbarNear(float fA, float fB)
{
	float fD = fA - fB;
	if ( fD < 0.0f ) fD = -fD;
	return fD < 0.05f;
}

static xui_draw_surface_proc g_xuiToolbarDrawSurface;
static int g_iToolbarDrawSurfaceCount;

static int __xuiToolbarDrawSurface(xui_proxy pProxy, xui_draw_context pDraw,
	xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst,
	uint32_t iColor, uint32_t iFlags)
{
	g_iToolbarDrawSurfaceCount++;
	return g_xuiToolbarDrawSurface(pProxy, pDraw, pSurface, tSrc, tDst,
		iColor, iFlags);
}

static void __xuiToolbarSelect(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	xui_toolbar_test_events_t* pEvents;

	(void)pWidget;
	pEvents = (xui_toolbar_test_events_t*)pUser;
	if ( pEvents != NULL ) {
		pEvents->iSelectCount++;
		pEvents->iLastIndex = iIndex;
		pEvents->iLastValue = iValue;
	}
}

static void __xuiToolbarOverflow(xui_widget pWidget, int iFirst, int iCount, void* pUser)
{
	xui_toolbar_test_events_t* pEvents;

	(void)pWidget;
	pEvents = (xui_toolbar_test_events_t*)pUser;
	if ( pEvents != NULL ) {
		pEvents->iOverflowCount++;
		pEvents->iOverflowFirst = iFirst;
		pEvents->iOverflowItems = iCount;
	}
}

typedef struct xui_toolbar_overflow_probe_t {
	size_t iRefs;
	int iCalls;
	int iFirst;
	int iCount;
	int iClearResult;
} xui_toolbar_overflow_probe_t;

static bool __xuiToolbarOverflowRefCount(const void* pRef, size_t* pCount)
{
	*pCount = ((const xui_toolbar_overflow_probe_t*)pRef)->iRefs;
	return true;
}

static bool __xuiToolbarOverflowTrace(const void* pRef, xrtownershipvisitor onVisit, void* pUser)
{
	(void)pRef;
	(void)onVisit;
	(void)pUser;
	return true;
}

static bool __xuiToolbarOverflowHold(const void* pRef)
{
	++((xui_toolbar_overflow_probe_t*)pRef)->iRefs;
	return true;
}

static bool __xuiToolbarOverflowDrop(const void* pRef)
{
	--((xui_toolbar_overflow_probe_t*)pRef)->iRefs;
	return true;
}

static void __xuiToolbarOverflowClearSelf(xui_widget pWidget, int iFirst, int iCount, void* pUser)
{
	xui_toolbar_overflow_probe_t* pProbe = pUser;
	if ( pProbe->iRefs != 3u ) return;
	pProbe->iClearResult = xuiToolbarSetOverflow(pWidget, 1, 24.0f, NULL, NULL);
	if ( pProbe->iRefs != 2u ) return;
	pProbe->iFirst = iFirst;
	pProbe->iCount = iCount;
	++pProbe->iCalls;
}

static bool __xuiToolbarCheckOwnedOverflow(xui_widget pWidget)
{
	static const xrtownershipops tOps = {__xuiToolbarOverflowRefCount, __xuiToolbarOverflowTrace};
	xui_toolbar_overflow_probe_t tProbe = {.iRefs = 1u, .iClearResult = XUI_ERROR_INVALID_STATE};
	const xui_callback_owner_t tOwner = {{&tProbe, &tOps}, __xuiToolbarOverflowHold, __xuiToolbarOverflowDrop};
	const uint64_t iOverflow = (uint64_t)XUI_TOOLBAR_ITEM_CAPACITY + 2u;
	int iFirst = xuiToolbarGetOverflowFirst(pWidget);
	int iCount = xuiToolbarGetOverflowCount(pWidget);
	bool bPassed = false;
	if ( xuiToolbarSetOverflowOwned(pWidget, 1, 24.0f, __xuiToolbarOverflowClearSelf, &tProbe, &tOwner) == XUI_OK &&
	     tProbe.iRefs == 2u ) {
		int iResult = xuiWidgetPerformAccessibleAction(pWidget, iOverflow, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL);
		bPassed = iResult == XUI_OK && tProbe.iCalls == 1 && tProbe.iClearResult == XUI_OK &&
			tProbe.iRefs == 1u && tProbe.iFirst == iFirst && tProbe.iCount == iCount &&
			xuiWidgetPerformAccessibleAction(pWidget, iOverflow, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_ERROR_UNSUPPORTED;
	}
	(void)xuiToolbarSetOverflow(pWidget, 1, 24.0f, NULL, NULL);
	return bPassed;
}

static void __xuiToolbarDestroySelect(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	xui_toolbar_test_destroy_t* pDestroy = (xui_toolbar_test_destroy_t*)pUser;
	(void)iIndex;
	(void)iValue;
	pDestroy->iCount++;
	xuiWidgetDestroy(pWidget);
}

static void __xuiToolbarDestroyOverflow(xui_widget pWidget, int iFirst, int iCount, void* pUser)
{
	xui_toolbar_test_destroy_t* pDestroy = (xui_toolbar_test_destroy_t*)pUser;
	(void)iFirst;
	(void)iCount;
	pDestroy->iCount++;
	xuiWidgetDestroy(pWidget);
}

static int __xuiToolbarLayoutRender(xui_context pContext, xui_surface pTarget)
{
	xui_rect_i_t tFullRect;
	int iRet;

	iRet = xuiLayout(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiUpdate(pContext, 0.016f);
	if ( iRet != XUI_OK ) return iRet;
	tFullRect = (xui_rect_i_t){0, 0, 520, 320};
	return xuiRender(pContext, pTarget, &tFullRect, 1);
}

static int __xuiToolbarDispatchMove(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerMove(pContext, fX, fY, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiToolbarDispatchDragMove(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerMove(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiToolbarDispatchDown(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiToolbarDispatchUp(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiToolbarClickItem(xui_context pContext, xui_widget pToolbar, int iIndex)
{
	xui_rect_t tWorld;
	xui_rect_t tItem;
	float fX;
	float fY;
	int iRet;

	tWorld = xuiWidgetGetWorldRect(pToolbar);
	tItem = xuiToolbarGetItemRect(pToolbar, iIndex);
	fX = tWorld.fX + tItem.fX + tItem.fW * 0.5f;
	fY = tWorld.fY + tItem.fY + tItem.fH * 0.5f;
	iRet = __xuiToolbarDispatchMove(pContext, fX, fY);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiToolbarDispatchDown(pContext, fX, fY);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiToolbarDispatchUp(pContext, fX, fY);
}

static int __xuiToolbarKey(xui_context pContext, int iKey)
{
	int iRet;

	iRet = xuiInputKeyDown(pContext, iKey, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiToolbarInputRegressions(xui_context pContext, xui_widget pRoot, xui_surface pTarget)
{
	static const xui_toolbar_item_t arrItems[] = {
		{.sText = "First", .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 1},
		{.sText = "Second", .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 2},
		{.sText = "Third", .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 3},
		{.sText = "Fourth", .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 4}
	};
	const xui_toolbar_desc_t tDesc = {
		.iSize = sizeof(tDesc), .pItems = arrItems, .iItemCount = 4
	};
	xui_toolbar_test_events_t tEvents = {0};
	xui_widget pClip = NULL;
	xui_widget pBar = NULL;
	xui_rect_t tWorld;
	xui_rect_t arrRegions[2];
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	int iFailed = 0;
	int i;

	XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pClip) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pClip) == XUI_OK &&
		xuiWidgetSetRect(pClip, (xui_rect_t){320, 120, 180, 19}) == XUI_OK &&
		xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_HIDDEN) == XUI_OK &&
		xuiToolbarCreate(pContext, &pBar, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pClip, pBar) == XUI_OK &&
		xuiWidgetSetRect(pBar, (xui_rect_t){0, 0, 164, 36}) == XUI_OK &&
		xuiToolbarSetSelect(pBar, __xuiToolbarSelect, &tEvents) == XUI_OK &&
		xuiToolbarSetOverflow(pBar, 1, 24, __xuiToolbarOverflow, &tEvents) == XUI_OK &&
		__xuiToolbarLayoutRender(pContext, pTarget) == XUI_OK, "input regression fixture");
	tWorld = xuiWidgetGetWorldRect(pBar);
	arrRegions[0] = xuiToolbarGetItemRect(pBar, 0);
	arrRegions[1] = xuiToolbarGetOverflowRect(pBar);
	XUI_TEST_CHECK(xuiToolbarGetItemRect(pBar, 1).fW > 0 && arrRegions[1].fW > 0,
		"input fixture has two visible commands and More");

#define CHECK_INPUT(expr, caseName) \
	do { if ( !(expr) ) { \
		printf("Toolbar input regression [%s]: %s\n", i ? "More" : "item", (caseName)); \
		++iFailed; \
	} } while ( 0 )
	for ( i = 0; i < 2; ++i ) {
		int x = tWorld.fX + arrRegions[i].fX + arrRegions[i].fW / 2;
		int y = tWorld.fY + arrRegions[i].fY + 2;
		int clippedY = tWorld.fY + arrRegions[i].fY + arrRegions[i].fH - 2;
		int* pCalls = i ? &tEvents.iOverflowCount : &tEvents.iSelectCount;
		int before = *pCalls;
		uint32_t button;
		XUI_TEST_CHECK(xuiHitTest(pContext, x, y, XUI_WIDGET_HIT_DEFAULT) == pBar &&
			xuiHitTest(pContext, x, clippedY, XUI_WIDGET_HIT_DEFAULT) != pBar,
			"visible and clipped points lie in the same toolbar region");
		for ( button = XUI_POINTER_BUTTON_RIGHT; button <= XUI_POINTER_BUTTON_MIDDLE; button <<= 1 ) {
			before = *pCalls;
			CHECK_INPUT(__xuiToolbarDispatchDown(pContext, x, y) == XUI_OK &&
				xuiGetPointerCapture(pContext) == pBar, "left down captures");
			CHECK_INPUT(xuiInputPointerDown(pContext, x, y, button, XUI_POINTER_BUTTON_LEFT | button) == XUI_OK &&
				xuiInputPointerUp(pContext, x, y, button, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
				xuiDispatchPendingEvents(pContext) == XUI_OK &&
				xuiGetPointerCapture(pContext) == pBar && *pCalls == before,
				"another mouse button cannot release or activate left press");
			before = *pCalls;
			CHECK_INPUT(__xuiToolbarDispatchUp(pContext, x, y) == XUI_OK &&
				xuiGetPointerCapture(pContext) == NULL && *pCalls == before + 1,
				"matching left up activates once and releases capture");
		}

		before = *pCalls;
		CHECK_INPUT(__xuiToolbarDispatchDown(pContext, x, y) == XUI_OK &&
			__xuiToolbarDispatchDragMove(pContext, x, clippedY) == XUI_OK &&
			xuiGetPointerCapture(pContext) == pBar &&
			(i ? (xuiToolbarGetState(pBar) & XUI_TOOLBAR_STATE_OVERFLOW_ACTIVE) == 0 :
				xuiToolbarGetHoverIndex(pBar) == -1), "clipped point disarms press visual");
		CHECK_INPUT(__xuiToolbarDispatchUp(pContext, x, clippedY) == XUI_OK &&
			xuiGetPointerCapture(pContext) == NULL && *pCalls == before,
			"clipped release cancels without callback");

		for ( button = 0u; button <= XUI_POINTER_BUTTON_RIGHT; button += XUI_POINTER_BUTTON_RIGHT ) {
			int bCaptured, bActive;
			before = *pCalls;
			CHECK_INPUT(__xuiToolbarDispatchDown(pContext, x, y) == XUI_OK &&
				xuiGetPointerCapture(pContext) == pBar &&
				xuiInputPointerMove(pContext, x, y, button) == XUI_OK &&
				xuiDispatchPendingEvents(pContext) == XUI_OK, "move after an undelivered left release");
			bCaptured = xuiGetPointerCapture(pContext) == pBar;
			bActive = i ? (xuiToolbarGetState(pBar) & XUI_TOOLBAR_STATE_OVERFLOW_ACTIVE) != 0u :
				xuiToolbarGetActiveIndex(pBar) >= 0;
			CHECK_INPUT(xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, button) == XUI_OK &&
				xuiDispatchPendingEvents(pContext) == XUI_OK, "deliver stale release after its move");
			printf("toolbar %s missing mouse release: buttons=%u active=%d captured=%d stale actions=%d\n",
				i ? "More" : "item", (unsigned)button, bActive, bCaptured, *pCalls - before);
			CHECK_INPUT(!bActive && !bCaptured && *pCalls == before,
				"missing mouse release cancels without command or overflow activation");
			before = *pCalls;
			CHECK_INPUT(__xuiToolbarDispatchDown(pContext, x, y) == XUI_OK &&
				__xuiToolbarDispatchUp(pContext, x, y) == XUI_OK && *pCalls == before + 1,
				"fresh press after missing release activates once");
		}

		before = *pCalls;
		CHECK_INPUT(__xuiToolbarDispatchDown(pContext, x, y) == XUI_OK &&
			xuiReleasePointerCapture(pContext, pBar) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			__xuiToolbarDispatchUp(pContext, x, y) == XUI_OK &&
			xuiGetPointerCapture(pContext) == NULL && *pCalls == before,
			"capture loss cancels without callback");

		before = *pCalls;
		CHECK_INPUT(__xuiToolbarDispatchDown(pContext, x, y) == XUI_OK &&
			xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiGetPointerCapture(pContext) == pBar && *pCalls == before + 1,
			"previous capture loss does not cancel the next queued press");
		CHECK_INPUT(__xuiToolbarDispatchUp(pContext, x, y) == XUI_OK &&
			xuiGetPointerCapture(pContext) == NULL && *pCalls == before + 2,
			"next queued press completes independently");
		if ( xuiGetPointerCapture(pContext) == pBar ) {
			XUI_TEST_CHECK(xuiReleasePointerCapture(pContext, pBar) == XUI_OK &&
				xuiDispatchPendingEvents(pContext) == XUI_OK, "reset capture after failed assertion");
		}

		before = *pCalls;
		CHECK_INPUT(__xuiToolbarDispatchDown(pContext, x, y) == XUI_OK &&
			xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiReleasePointerCapture(pContext, pBar) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiGetPointerCapture(pContext) == NULL && *pCalls == before,
			"queued release cannot activate after capture is gone");

		before = *pCalls;
		CHECK_INPUT(__xuiToolbarDispatchDown(pContext, x, y) == XUI_OK &&
			xuiSetPointerCapture(pContext, pRoot) == XUI_OK &&
			xuiSetPointerCapture(pContext, pBar) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			__xuiToolbarDispatchUp(pContext, x, y) == XUI_OK && *pCalls == before,
			"capture transfer and reassignment do not revive the old press");
		XUI_TEST_CHECK(xuiReleasePointerCapture(pContext, pBar) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK, "clear explicitly reassigned capture");
	}

	for ( i = 0; i < 2; ++i ) {
		const int x = tWorld.fX + arrRegions[0].fX + 2;
		const int y = tWorld.fY + arrRegions[0].fY + 2;
		const int node = i ? 5 : 2;
		int before = i ? tEvents.iOverflowCount : tEvents.iSelectCount;
		CHECK_INPUT(xuiSetFocusWidget(pContext, pBar) == XUI_OK &&
			__xuiToolbarKey(pContext, i ? XUI_KEY_END : XUI_KEY_HOME) == XUI_OK &&
			(i || __xuiToolbarKey(pContext, XUI_KEY_RIGHT) == XUI_OK) &&
			__xuiToolbarDispatchMove(pContext, x, y) == XUI_OK &&
			xuiWidgetGetAccessibleNode(pBar, node, &tNode) == XUI_OK &&
			(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED) != 0u,
			"mouse hover does not move keyboard or accessibility focus");
		CHECK_INPUT(__xuiToolbarKey(pContext, XUI_KEY_ENTER) == XUI_OK &&
			(i ? tEvents.iOverflowCount == before + 1 :
				tEvents.iSelectCount == before + 1 && tEvents.iLastValue == 2),
			"Enter activates keyboard target, not hovered item");
	}

	XUI_TEST_CHECK(xuiWidgetSetFocusable(pBar, 0) == XUI_OK, "make toolbar non-focusable");
	i = 0;
	CHECK_INPUT(xuiWidgetGetAccessibleNode(pBar, 1, &tNode) == XUI_OK &&
		(tNode.iState & (XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_DISABLED)) == 0u &&
		(tNode.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS)) == 0u &&
		(tNode.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE)) != 0u,
		"non-focusable command still exposes activation but not Focus");
	CHECK_INPUT(xuiWidgetPerformAccessibleAction(pBar, tNode.iId, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) ==
		XUI_ERROR_INVALID_STATE, "non-focusable command rejects accessible Focus");
	for ( i = 0; i < 2; ++i ) {
		int x = tWorld.fX + arrRegions[i].fX + 2;
		int y = tWorld.fY + arrRegions[i].fY + 2;
		int* pCalls = i ? &tEvents.iOverflowCount : &tEvents.iSelectCount;
		int before = *pCalls;
		int status = __xuiToolbarDispatchDown(pContext, x, y);
		CHECK_INPUT(status == XUI_OK && xuiGetPointerCapture(pContext) == pBar &&
			xuiGetFocusWidget(pContext) != pBar, "pointer can capture without focus");
		CHECK_INPUT(__xuiToolbarDispatchUp(pContext, x, y) == XUI_OK &&
			xuiGetPointerCapture(pContext) == NULL && *pCalls == before + 1 &&
			xuiGetFocusWidget(pContext) != pBar, "pointer activates without taking focus");
	}
	i = 0;
	{
		xui_event_t tDown = {
			.iSize = sizeof(tDown), .iType = XUI_EVENT_POINTER_DOWN, .pTarget = pBar,
			.fX = tWorld.fX + arrRegions[0].fX + 2, .fY = tWorld.fY + arrRegions[0].fY + 2,
			.iButton = XUI_POINTER_BUTTON_LEFT, .iButtons = XUI_POINTER_BUTTON_LEFT,
			.iPointerType = XUI_POINTER_TYPE_MOUSE
		};
		int before = tEvents.iSelectCount;
		CHECK_INPUT(xuiWidgetSetFocusable(pBar, 1) == XUI_OK &&
			xuiDispatchEvent(pContext, &tDown) == XUI_OK &&
			xuiGetFocusWidget(pContext) == pBar && xuiGetPointerCapture(pContext) == pBar &&
			__xuiToolbarDispatchUp(pContext, tDown.fX, tDown.fY) == XUI_OK &&
			xuiGetPointerCapture(pContext) == NULL && tEvents.iSelectCount == before + 1,
			"direct mouse down keeps focus and activation for a focusable toolbar");
	}
#undef CHECK_INPUT
cleanup:
	if ( pBar != NULL ) xuiWidgetDestroy(pBar);
	if ( pClip != NULL ) xuiWidgetDestroy(pClip);
	return iFailed;
}

int main(void)
{
	xui_test_proxy_state_t tState;
	xui_toolbar_test_events_t tEvents;
	xui_toolbar_test_destroy_t tDestroy;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pToolbar;
	xui_widget pChild;
	xui_widget pOwnedToolbar;
	xui_widget pDestroyToolbar;
	xui_widget pOverflowDestroyToolbar;
	xui_surface pTarget;
	xui_surface pIcon;
	xui_toolbar_desc_t tDesc;
	xui_toolbar_metrics_t tMetrics;
	xui_toolbar_metrics_t tBadMetrics;
	xui_toolbar_colors_t tColors;
	xui_toolbar_item_t arrItems[7];
	xui_toolbar_item_t tOwnedItem;
	xui_toolbar_item_t arrDestroyItems[3];
	xui_accessible_node_t tNode;
	xui_event_t tEvent;
	xui_rect_t tItem0;
	xui_rect_t tItem1;
	xui_rect_t tItem4;
	xui_rect_t tOverflow;
	xui_rect_t tWorld;
	xui_vec2_t tMeasured;
	int iFailed;
	int iRet;
	int iFirst;
	int iCount;
	int iChangeCount;
	int iBefore;
	char sOwnedText[220];
	char sOwnedTooltip[64];

	pContext = NULL;
	pRoot = NULL;
	pToolbar = NULL;
	pChild = NULL;
	pOwnedToolbar = NULL;
	pDestroyToolbar = NULL;
	pOverflowDestroyToolbar = NULL;
	pTarget = NULL;
	pIcon = NULL;
	iFailed = 0;
	memset(&tEvents, 0, sizeof(tEvents));
	memset(&tDestroy, 0, sizeof(tDestroy));
	tEvents.iLastIndex = -1;
	tEvents.iLastValue = -1;
	tEvents.iOverflowFirst = -1;
	tEvents.iOverflowItems = 0;
	memset(arrItems, 0, sizeof(arrItems));
	xuiTestProxyInit(&tState);
	g_xuiToolbarDrawSurface = tState.tProxy.drawSurface;
	tState.tProxy.drawSurface = __xuiToolbarDrawSurface;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiSetProxy(pContext, &tState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 520.0f, 320.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	(void)xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 520.0f, 320.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");

	memset(&tMetrics, 0, sizeof(tMetrics));
	tMetrics.iSize = sizeof(tMetrics);
	tMetrics.iOrientation = XUI_ORIENTATION_HORIZONTAL;
	tMetrics.fItemWidth = 52.0f;
	tMetrics.fItemHeight = 26.0f;
	tMetrics.fSeparatorSize = 10.0f;
	tMetrics.fGroupGap = 8.0f;
	tMetrics.fPaddingX = 4.0f;
	tMetrics.fPaddingY = 3.0f;
	tMetrics.fOverflowSize = 24.0f;
	tMetrics.fBorderWidth = 1.0f;
	tMetrics.fIconSize = 14.0f;
	tMetrics.fIconGap = 4.0f;

	arrItems[0] = (xui_toolbar_item_t){"New", "Create scene", XUI_TOOLBAR_ITEM_BUTTON, XUI_TOOLBAR_ITEM_ENABLED, 10, 0, NULL, {0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[1] = (xui_toolbar_item_t){"Pin", "Toggle pin", XUI_TOOLBAR_ITEM_TOGGLE, XUI_TOOLBAR_ITEM_ENABLED, 11, 0, NULL, {0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[2] = (xui_toolbar_item_t){"", "", XUI_TOOLBAR_ITEM_SEPARATOR, 0, 0, 0, NULL, {0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[3] = (xui_toolbar_item_t){"Save", "Disabled", XUI_TOOLBAR_ITEM_BUTTON, 0, 12, 1, NULL, {0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[4] = (xui_toolbar_item_t){"Run", "Run command", XUI_TOOLBAR_ITEM_BUTTON, XUI_TOOLBAR_ITEM_ENABLED, 13, 1, NULL, {0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[5] = (xui_toolbar_item_t){"Preview", "Preview", XUI_TOOLBAR_ITEM_BUTTON, XUI_TOOLBAR_ITEM_ENABLED, 14, 2, NULL, {0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[6] = (xui_toolbar_item_t){"Export", "Export", XUI_TOOLBAR_ITEM_BUTTON, XUI_TOOLBAR_ITEM_ENABLED, 15, 2, NULL, {0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pItems = arrItems;
	tDesc.iItemCount = 7;
	tDesc.tMetrics = tMetrics;
	tDesc.bHasMetrics = 1;
	iRet = xuiToolbarCreate(pContext, &pToolbar, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pToolbar != NULL, "toolbar create");
	iRet = xuiWidgetMeasureContent(pToolbar,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX > 90.0f && tMeasured.fY > 12.0f,
		"toolbar reports intrinsic content size");
	iRet = xuiWidgetMeasureContent(pToolbar, (xui_vec2_t){90.0f, 12.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 90.0f && tMeasured.fY == 12.0f,
		"toolbar content measure respects finite constraints");
	iRet = xuiWidgetAddChild(pRoot, pToolbar);
	XUI_TEST_CHECK(iRet == XUI_OK, "toolbar add");
	(void)xuiWidgetSetRect(pToolbar, (xui_rect_t){20.0f, 20.0f, 390.0f, 34.0f});
	iRet = xuiToolbarSetSelect(pToolbar, __xuiToolbarSelect, &tEvents);
	XUI_TEST_CHECK(iRet == XUI_OK, "select callback");

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 520, 320, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiTestSurfaceCreate(&tState, &pIcon, 16, 16, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && pIcon != NULL, "icon create");
	iRet = xuiToolbarSetItemIcon(pToolbar, 0, pIcon,
		(xui_rect_t){0.0f, 0.0f, 16.0f, 16.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set borrowed toolbar icon");
	iRet = __xuiToolbarLayoutRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "initial render");
	XUI_TEST_CHECK(xuiToolbarGetItemCount(pToolbar) == 7, "item count");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pToolbar, xuiWidgetGetStateId(pToolbar)) != NULL, "cache surface");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "prepare borrowed icon dependency");
	iRet = __xuiToolbarLayoutRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "consume prepared toolbar cache");
	xuiWidgetClearDirty(pToolbar, XUI_WIDGET_DIRTY_ALL);
	xuiWidgetClearDirty(pRoot, XUI_WIDGET_DIRTY_ALL);
	g_iToolbarDrawSurfaceCount = 0;
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && g_iToolbarDrawSurfaceCount == 0,
		"unchanged borrowed icon reuses toolbar cache");
	iRet = tState.tProxy.surfaceUpdateRGBA(&tState.tProxy, pIcon,
		(xui_rect_i_t){0, 0, 1, 1}, NULL, 0);
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	if ( iRet == XUI_OK ) iRet = __xuiToolbarLayoutRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && g_iToolbarDrawSurfaceCount > 0,
		"borrowed icon generation rebuilds toolbar cache");

	tItem0 = xuiToolbarGetItemRect(pToolbar, 0);
	tItem1 = xuiToolbarGetItemRect(pToolbar, 1);
	tItem4 = xuiToolbarGetItemRect(pToolbar, 4);
	XUI_TEST_CHECK(__xuiToolbarNear(tItem0.fW, 52.0f) && tItem1.fX > tItem0.fX, "horizontal layout");
	XUI_TEST_CHECK(tItem4.fX > xuiToolbarGetItemRect(pToolbar, 3).fX, "group layout");
	XUI_TEST_CHECK(strcmp(xuiToolbarGetItemTooltip(pToolbar, 0), "Create scene") == 0, "tooltip metadata");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pToolbar) == 8 &&
		xuiWidgetGetAccessibleNode(pToolbar, 0, &tNode) == XUI_OK &&
		tNode.iRole == XUI_ACCESSIBLE_ROLE_TOOLBAR &&
		tNode.iRowCount == 1 && tNode.iColumnCount == 7, "toolbar accessibility root");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pToolbar, 1, &tNode) == XUI_OK &&
		tNode.iRole == XUI_ACCESSIBLE_ROLE_BUTTON && strcmp(tNode.sName, "New") == 0 &&
		tNode.iRow == 0 && tNode.iColumn == 0 && tNode.iRowCount == 1 && tNode.iColumnCount == 1,
		"toolbar accessibility item");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pToolbar, 4, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) == 0u && tNode.iActions == 0u,
		"disabled item exposes no accessibility action");

	tWorld = xuiWidgetGetWorldRect(pToolbar);
	iRet = xuiWidgetCreate(pContext, &pChild);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pToolbar, pChild);
	XUI_TEST_CHECK(iRet == XUI_OK && pChild != NULL, "toolbar child create");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_POINTER_MOVE;
	tEvent.pTarget = pChild;
	tEvent.fX = tWorld.fX + tItem0.fX + 2.0f;
	tEvent.fY = tWorld.fY + tItem0.fY + 2.0f;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == -1,
		"descendant pointer move does not hover toolbar item");
	XUI_TEST_CHECK(xuiToolbarSetHoverIndex(pToolbar, 0) == XUI_OK,
		"set toolbar hover before descendant leave");
	tEvent.iType = XUI_EVENT_POINTER_LEAVE;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == 0,
		"descendant pointer leave does not clear toolbar hover");
	XUI_TEST_CHECK(xuiToolbarSetHoverIndex(pToolbar, -1) == XUI_OK &&
		xuiSetFocusWidget(pContext, pToolbar) == XUI_OK,
		"prepare toolbar descendant key isolation");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_KEY_DOWN;
	tEvent.pTarget = pChild;
	tEvent.iKey = XUI_KEY_RIGHT;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == -1,
		"descendant key does not navigate toolbar items");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_POINTER_DOWN;
	tEvent.pTarget = pChild;
	tEvent.fX = tWorld.fX + tItem0.fX + 2.0f;
	tEvent.fY = tWorld.fY + tItem0.fY + 2.0f;
	tEvent.iButton = XUI_POINTER_BUTTON_LEFT;
	tEvent.iButtons = XUI_POINTER_BUTTON_LEFT;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetActiveIndex(pToolbar) == -1 &&
		xuiGetPointerCapture(pContext) == NULL,
		"descendant pointer down does not activate toolbar item");
	xuiWidgetDestroy(pChild);
	pChild = NULL;
	XUI_TEST_CHECK(xuiHitTest(pContext,
		tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f,
		XUI_WIDGET_HIT_DEFAULT) == pToolbar,
		"toolbar item remains direct hit target after child destroy");
	iRet = xuiInputPointerMove(pContext,
		tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == 0,
		"toolbar item hover prepares tooltip");
	XUI_TEST_CHECK(xuiWidgetTooltipGetOwner(pContext) == pToolbar,
		"toolbar item hover binds tooltip owner");
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetTooltipIsOpen(pContext) &&
		xuiWidgetTooltipGetOwner(pContext) == pToolbar,
		"toolbar item tooltip opens from hover");
	iRet = xuiToolbarSetItemEnabled(pToolbar, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == -1 &&
		!xuiWidgetTooltipIsOpen(pContext),
		"disabling hovered toolbar item closes tooltip");
	XUI_TEST_CHECK(xuiToolbarSetItemEnabled(pToolbar, 0, 1) == XUI_OK,
		"restore tooltip test item");
	iRet = xuiInputPointerMove(pContext, 2, 2, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMove(pContext,
		tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetTooltipIsOpen(pContext) &&
		xuiWidgetTooltipGetOwner(pContext) == pToolbar,
		"toolbar tooltip resolver survives item disable and re-enable");
	iRet = xuiToolbarSetItemTooltip(pToolbar, 0, "Create scene updated");
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWidgetTooltipIsOpen(pContext) &&
		strcmp(xuiToolbarGetItemTooltip(pToolbar, 0), "Create scene updated") == 0,
		"changing toolbar item tooltip closes stale content");
	iRet = xuiInputPointerMove(pContext, 2, 2, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMove(pContext,
		tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetTooltipIsOpen(pContext) &&
		xuiWidgetTooltipGetOwner(pContext) == pToolbar,
		"toolbar tooltip resolver survives tooltip text update");
	XUI_TEST_CHECK(xuiToolbarSetItemTooltip(pToolbar, 0, "Create scene") == XUI_OK &&
		!xuiWidgetTooltipIsOpen(pContext),
		"restore toolbar tooltip metadata");

	iRet = __xuiToolbarClickItem(pContext, pToolbar, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetItemChecked(pToolbar, 1) && tEvents.iSelectCount == 1 && tEvents.iLastValue == 11, "toggle click");
	iRet = __xuiToolbarClickItem(pContext, pToolbar, 3);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == 1, "disabled ignored");
	tWorld = xuiWidgetGetWorldRect(pToolbar);
	tItem0 = xuiToolbarGetItemRect(pToolbar, 0);
	tItem1 = xuiToolbarGetItemRect(pToolbar, 1);
	iBefore = tEvents.iSelectCount;
	iRet = __xuiToolbarDispatchDown(pContext,
		tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetActiveIndex(pToolbar) == 0 &&
		xuiToolbarGetHoverIndex(pToolbar) == 0, "item drag starts pressed");
	iRet = __xuiToolbarDispatchDragMove(pContext,
		tWorld.fX + tItem1.fX + tItem1.fW * 0.5f,
		tWorld.fY + tItem1.fY + tItem1.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetActiveIndex(pToolbar) == 0 &&
		xuiToolbarGetHoverIndex(pToolbar) == -1,
		"dragging away preserves origin without hovering another item");
	iRet = __xuiToolbarDispatchDragMove(pContext,
		tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == 0,
		"dragging back restores pressed target");
	iRet = __xuiToolbarDispatchDragMove(pContext,
		tWorld.fX + tItem1.fX + tItem1.fW * 0.5f,
		tWorld.fY + tItem1.fY + tItem1.fH * 0.5f);
	if ( iRet == XUI_OK ) iRet = __xuiToolbarDispatchUp(pContext,
		tWorld.fX + tItem1.fX + tItem1.fW * 0.5f,
		tWorld.fY + tItem1.fY + tItem1.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore &&
		xuiToolbarGetActiveIndex(pToolbar) == -1 && xuiGetPointerCapture(pContext) == NULL,
		"release away cancels item activation");
	iBefore = tEvents.iSelectCount;
	iRet = xuiInputPointerDownEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tItem0.fX + tItem0.fW * 0.5f),
		(int)(tWorld.fY + tItem0.fY + tItem0.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pToolbar &&
		xuiToolbarGetActiveIndex(pToolbar) == 0,
		"first touch owns toolbar item press");
	tItem1 = xuiToolbarGetItemRect(pToolbar, 1);
	iRet = xuiInputPointerDownEx(pContext, 502u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tItem1.fX + tItem1.fW * 0.5f),
		(int)(tWorld.fY + tItem1.fY + tItem1.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 502u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tItem1.fX + tItem1.fW * 0.5f),
		(int)(tWorld.fY + tItem1.fY + tItem1.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 502u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tItem1.fX + tItem1.fW * 0.5f),
		(int)(tWorld.fY + tItem1.fY + tItem1.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pToolbar &&
		xuiToolbarGetActiveIndex(pToolbar) == 0,
		"second touch cannot alter or commit toolbar item press");
	iRet = xuiInputPointerUpEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tItem0.fX + tItem0.fW * 0.5f),
		(int)(tWorld.fY + tItem0.fY + tItem0.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore + 1 &&
		tEvents.iLastValue == 10 &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == NULL &&
		xuiToolbarGetActiveIndex(pToolbar) == -1,
		"owning touch commits toolbar item exactly once");
	iRet = __xuiToolbarDispatchDown(pContext, tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pToolbar, "item captures pointer");
	iBefore = tEvents.iSelectCount;
	iRet = xuiWidgetSetEnabled(pRoot, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiToolbarGetActiveIndex(pToolbar) == -1 &&
		(xuiToolbarGetState(pToolbar) & XUI_WIDGET_STATE_DISABLED) != 0u,
		"ancestor disable cancels toolbar press");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_KEY_DOWN;
	tEvent.pTarget = pToolbar;
	tEvent.iKey = XUI_KEY_ENTER;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore,
		"ancestor-disabled toolbar rejects injected activation");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	iRet = xuiWidgetGetAccessibleNode(pToolbar, 1, &tNode);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u && tNode.iActions == 0u,
		"ancestor-disabled toolbar removes item accessibility actions");
	XUI_TEST_CHECK(__xuiToolbarDispatchUp(pContext,
		tWorld.fX + tItem0.fX, tWorld.fY + tItem0.fY) == XUI_OK,
		"release after ancestor disable");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiToolbarGetState(pToolbar) & XUI_WIDGET_STATE_DISABLED) == 0u,
		"ancestor re-enable restores toolbar state");
	iRet = __xuiToolbarDispatchDown(pContext, tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pToolbar,
		"re-enabled item captures pointer");
	iRet = xuiToolbarSetItemEnabled(pToolbar, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiToolbarGetActiveIndex(pToolbar) == -1, "disabling pressed item releases capture");
	XUI_TEST_CHECK(__xuiToolbarDispatchUp(pContext, tWorld.fX + tItem0.fX, tWorld.fY + tItem0.fY) == XUI_OK,
		"release after disabled press");
	XUI_TEST_CHECK(xuiToolbarSetItemEnabled(pToolbar, 0, 1) == XUI_OK, "re-enable pressed item");

	iRet = xuiSetFocusWidget(pContext, pToolbar);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus toolbar");
	iRet = xuiToolbarSetHoverIndex(pToolbar, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiToolbarGetHoverTooltip(pToolbar), "Create scene") == 0, "hover tooltip");
	iBefore = tEvents.iSelectCount;
	iRet = __xuiToolbarKey(pContext, XUI_KEY_SPACE);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore + 1 && tEvents.iLastValue == 10, "keyboard select");
	iRet = __xuiToolbarKey(pContext, XUI_KEY_RIGHT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == 1, "keyboard move");
	iRet = __xuiToolbarKey(pContext, XUI_KEY_END);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == 6, "keyboard end");
	iRet = __xuiToolbarKey(pContext, XUI_KEY_HOME);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == 0, "keyboard home");

	iRet = xuiToolbarSetOrientation(pToolbar, XUI_ORIENTATION_VERTICAL);
	XUI_TEST_CHECK(iRet == XUI_OK, "vertical set");
	(void)xuiWidgetSetRect(pToolbar, (xui_rect_t){20.0f, 70.0f, 72.0f, 230.0f});
	iRet = __xuiToolbarLayoutRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "vertical render");
	XUI_TEST_CHECK(xuiToolbarGetItemRect(pToolbar, 1).fY > xuiToolbarGetItemRect(pToolbar, 0).fY, "vertical layout");
	XUI_TEST_CHECK(__xuiToolbarKey(pContext, XUI_KEY_HOME) == XUI_OK &&
		__xuiToolbarKey(pContext, XUI_KEY_DOWN) == XUI_OK &&
		__xuiToolbarKey(pContext, XUI_KEY_RIGHT) == XUI_OK &&
		xuiToolbarGetHoverIndex(pToolbar) == 1, "vertical keyboard navigation uses its main axis");

	iRet = xuiToolbarSetOrientation(pToolbar, XUI_ORIENTATION_HORIZONTAL);
	XUI_TEST_CHECK(iRet == XUI_OK, "horizontal reset");
	(void)xuiWidgetSetRect(pToolbar, (xui_rect_t){20.0f, 20.0f, 350.0f, 34.0f});
	iRet = xuiToolbarSetOverflow(pToolbar, 1, 24.0f, __xuiToolbarOverflow, &tEvents);
	XUI_TEST_CHECK(iRet == XUI_OK, "overflow set");
	iRet = __xuiToolbarLayoutRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetOverflowCount(pToolbar) == 0,
		"overflow button does not reserve space when all items fit");
	XUI_TEST_CHECK(xuiToolbarSetHoverIndex(pToolbar, 6) == XUI_OK &&
		xuiToolbarGetHoverIndex(pToolbar) == 6, "focus last item before overflow resize");
	(void)xuiWidgetSetRect(pToolbar, (xui_rect_t){20.0f, 20.0f, 210.0f, 34.0f});
	iRet = __xuiToolbarLayoutRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == -1,
		"overflow resize clears hidden focus");
	iFirst = xuiToolbarGetOverflowFirst(pToolbar);
	iCount = xuiToolbarGetOverflowCount(pToolbar);
	tOverflow = xuiToolbarGetOverflowRect(pToolbar);
	XUI_TEST_CHECK(iFirst > 0 && iCount > 0 && tOverflow.fW > 0.0f, "overflow query");
	XUI_TEST_CHECK(xuiToolbarSetHoverIndex(pToolbar, 6) == XUI_OK &&
		xuiToolbarGetHoverIndex(pToolbar) == -1,
		"hidden overflow item cannot be focused directly");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pToolbar, 7, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0u && tNode.iActions == 0u &&
		xuiWidgetPerformAccessibleAction(pToolbar, tNode.iId,
			XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_ERROR_INVALID_STATE,
		"overflowed item exposes no direct accessibility action");
	iRet = __xuiToolbarKey(pContext, XUI_KEY_END);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == -1,
		"keyboard end targets overflow button");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pToolbar, 8, &tNode) == XUI_OK &&
		tNode.iId == (uint64_t)XUI_TOOLBAR_ITEM_CAPACITY + 2u &&
		tNode.iRole == XUI_ACCESSIBLE_ROLE_BUTTON &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_SELECTED) != 0u &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED) != 0u &&
		tNode.iRow == 0 && tNode.iColumn == 7,
		"overflow accessibility node tracks keyboard focus");
	iRet = __xuiToolbarKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iOverflowCount == 1 &&
		tEvents.iOverflowFirst == iFirst && tEvents.iOverflowItems == iCount,
		"keyboard activates overflow");
	iRet = __xuiToolbarKey(pContext, XUI_KEY_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) >= 0 &&
		xuiToolbarGetHoverIndex(pToolbar) < iFirst &&
		xuiToolbarGetItemRect(pToolbar, xuiToolbarGetHoverIndex(pToolbar)).fW > 0.0f,
		"keyboard leaves overflow for last visible item");
	iRet = xuiWidgetPerformAccessibleAction(pToolbar,
		(uint64_t)XUI_TOOLBAR_ITEM_CAPACITY + 2u, XUI_ACCESSIBLE_ACTION_FOCUS, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetHoverIndex(pToolbar) == -1,
		"accessibility focuses overflow");
	iRet = xuiWidgetPerformAccessibleAction(pToolbar,
		(uint64_t)XUI_TOOLBAR_ITEM_CAPACITY + 2u, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iOverflowCount == 2,
		"accessibility activates overflow");
	tWorld = xuiWidgetGetWorldRect(pToolbar);
	iBefore = tEvents.iOverflowCount;
	iRet = xuiInputPointerDownEx(pContext, 511u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tOverflow.fX + tOverflow.fW * 0.5f),
		(int)(tWorld.fY + tOverflow.fY + tOverflow.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 511u, XUI_POINTER_TYPE_TOUCH) == pToolbar &&
		(xuiToolbarGetState(pToolbar) & XUI_TOOLBAR_STATE_OVERFLOW_ACTIVE) != 0u,
		"first touch owns toolbar overflow press");
	iRet = xuiInputPointerDownEx(pContext, 512u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tOverflow.fX + tOverflow.fW * 0.5f),
		(int)(tWorld.fY + tOverflow.fY + tOverflow.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 512u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tOverflow.fX + tOverflow.fW * 0.5f),
		(int)(tWorld.fY + tOverflow.fY + tOverflow.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iOverflowCount == iBefore &&
		xuiGetPointerCaptureEx(pContext, 511u, XUI_POINTER_TYPE_TOUCH) == pToolbar &&
		(xuiToolbarGetState(pToolbar) & XUI_TOOLBAR_STATE_OVERFLOW_ACTIVE) != 0u,
		"second touch cannot commit or release toolbar overflow");
	iRet = xuiInputPointerUpEx(pContext, 511u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tOverflow.fX + tOverflow.fW * 0.5f),
		(int)(tWorld.fY + tOverflow.fY + tOverflow.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iOverflowCount == iBefore + 1 &&
		xuiGetPointerCaptureEx(pContext, 511u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"owning touch commits toolbar overflow exactly once");
	iRet = __xuiToolbarDispatchDown(pContext, tWorld.fX + tOverflow.fX + tOverflow.fW * 0.5f, tWorld.fY + tOverflow.fY + tOverflow.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && (xuiToolbarGetState(pToolbar) & XUI_TOOLBAR_STATE_OVERFLOW_ACTIVE) != 0u, "overflow active");
	iBefore = tEvents.iOverflowCount;
	iRet = __xuiToolbarDispatchDragMove(pContext,
		tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiToolbarGetState(pToolbar) & XUI_TOOLBAR_STATE_OVERFLOW_ACTIVE) == 0u &&
		xuiGetPointerCapture(pContext) == pToolbar,
		"overflow press visual clears while dragged away");
	iRet = __xuiToolbarDispatchDragMove(pContext,
		tWorld.fX + tOverflow.fX + tOverflow.fW * 0.5f,
		tWorld.fY + tOverflow.fY + tOverflow.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiToolbarGetState(pToolbar) & XUI_TOOLBAR_STATE_OVERFLOW_ACTIVE) != 0u,
		"overflow press visual restores on reentry");
	iRet = __xuiToolbarDispatchDragMove(pContext,
		tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f);
	if ( iRet == XUI_OK ) iRet = __xuiToolbarDispatchUp(pContext,
		tWorld.fX + tItem0.fX + tItem0.fW * 0.5f,
		tWorld.fY + tItem0.fY + tItem0.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iOverflowCount == iBefore,
		"release away cancels overflow activation");
	iRet = __xuiToolbarDispatchDown(pContext, tWorld.fX + tOverflow.fX + tOverflow.fW * 0.5f, tWorld.fY + tOverflow.fY + tOverflow.fH * 0.5f);
	if ( iRet == XUI_OK ) iRet = __xuiToolbarDispatchUp(pContext, tWorld.fX + tOverflow.fX + tOverflow.fW * 0.5f, tWorld.fY + tOverflow.fY + tOverflow.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iOverflowCount == iBefore + 1 &&
		tEvents.iOverflowFirst == iFirst && tEvents.iOverflowItems == iCount,
		"overflow callback");

	iRet = xuiToolbarGetMetrics(pToolbar, &tMetrics);
	XUI_TEST_CHECK(iRet == XUI_OK && tMetrics.fItemWidth >= 1.0f, "metrics get");
	iRet = xuiToolbarGetColors(pToolbar, &tColors);
	XUI_TEST_CHECK(iRet == XUI_OK && tColors.iTextColor != 0u, "colors get");
	iChangeCount = xuiToolbarGetChangeCount(pToolbar);
	iRet = xuiToolbarSetMetrics(pToolbar, &tMetrics);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiToolbarGetChangeCount(pToolbar) == iChangeCount,
		"idempotent metrics do not change state");
	tBadMetrics = tMetrics;
	tBadMetrics.fItemWidth = NAN;
	XUI_TEST_CHECK(xuiToolbarSetMetrics(pToolbar, &tBadMetrics) == XUI_ERROR_INVALID_ARGUMENT,
		"nan metrics rejected");
	tBadMetrics = tMetrics;
	tBadMetrics.fItemWidth = XUI_LAYOUT_UNBOUNDED;
	iChangeCount = xuiToolbarGetChangeCount(pToolbar);
	XUI_TEST_CHECK(xuiToolbarSetMetrics(pToolbar, &tBadMetrics) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiToolbarGetChangeCount(pToolbar) == iChangeCount,
		"combined geometry overflow rejected transactionally");
	XUI_TEST_CHECK(xuiToolbarSetOverflow(pToolbar, 1, NAN, __xuiToolbarOverflow, &tEvents) == XUI_ERROR_INVALID_ARGUMENT,
		"nan overflow size rejected");
	tOwnedItem = arrItems[0];
	tOwnedItem.iState |= 0x80000000u;
	iChangeCount = xuiToolbarGetChangeCount(pToolbar);
	XUI_TEST_CHECK(xuiToolbarSetItems(pToolbar, &tOwnedItem, 1) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiToolbarGetItemCount(pToolbar) == 7 && xuiToolbarGetChangeCount(pToolbar) == iChangeCount,
		"unknown item state rejected transactionally");
	XUI_TEST_CHECK(xuiToolbarSetItemChecked(pToolbar, 2, 1) == XUI_ERROR_INVALID_ARGUMENT,
		"separator cannot be checked");
	tOwnedItem = arrItems[0];
	tOwnedItem.sText = sOwnedText;
	tOwnedItem.sTooltip = sOwnedTooltip;
	memset(sOwnedText, 'L', sizeof(sOwnedText) - 1u);
	sOwnedText[sizeof(sOwnedText) - 1u] = '\0';
	strcpy(sOwnedTooltip, "Owned tooltip");
	iRet = xuiToolbarCreate(pContext, &pOwnedToolbar, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && pOwnedToolbar != NULL, "owned toolbar create");
	iRet = xuiToolbarSetItems(pOwnedToolbar, &tOwnedItem, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "owned toolbar items");
	sOwnedText[0] = 'X';
	sOwnedTooltip[0] = 'X';
	XUI_TEST_CHECK(xuiToolbarGetItem(pOwnedToolbar, 0)->sText[0] == 'L' &&
		xuiToolbarGetItemTooltip(pOwnedToolbar, 0)[0] == 'O', "toolbar owns item strings");

	memset(arrDestroyItems, 0, sizeof(arrDestroyItems));
	arrDestroyItems[0] = (xui_toolbar_item_t){"Destroy", "", XUI_TOOLBAR_ITEM_BUTTON,
		XUI_TOOLBAR_ITEM_ENABLED, 77, 0, NULL, {0}, {0}, NULL};
	iRet = xuiToolbarCreate(pContext, &pDestroyToolbar, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyToolbar != NULL, "destroy callback toolbar create");
	XUI_TEST_CHECK(xuiWidgetAddChild(pRoot, pDestroyToolbar) == XUI_OK, "destroy callback toolbar add");
	(void)xuiWidgetSetRect(pDestroyToolbar, (xui_rect_t){20.0f, 120.0f, 100.0f, 34.0f});
	XUI_TEST_CHECK(xuiToolbarSetItems(pDestroyToolbar, arrDestroyItems, 1) == XUI_OK &&
		xuiToolbarSetSelect(pDestroyToolbar, __xuiToolbarDestroySelect, &tDestroy) == XUI_OK,
		"destroy callback toolbar setup");
	XUI_TEST_CHECK(__xuiToolbarClickItem(pContext, pDestroyToolbar, 0) == XUI_OK && tDestroy.iCount == 1,
		"select callback may destroy toolbar");
	pDestroyToolbar = NULL;

	arrDestroyItems[1] = (xui_toolbar_item_t){"Two", "", XUI_TOOLBAR_ITEM_BUTTON,
		XUI_TOOLBAR_ITEM_ENABLED, 78, 0, NULL, {0}, {0}, NULL};
	arrDestroyItems[2] = (xui_toolbar_item_t){"Three", "", XUI_TOOLBAR_ITEM_BUTTON,
		XUI_TOOLBAR_ITEM_ENABLED, 79, 0, NULL, {0}, {0}, NULL};
	iRet = xuiToolbarCreate(pContext, &pOverflowDestroyToolbar, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && pOverflowDestroyToolbar != NULL, "overflow destroy toolbar create");
	XUI_TEST_CHECK(xuiWidgetAddChild(pRoot, pOverflowDestroyToolbar) == XUI_OK, "overflow destroy toolbar add");
	(void)xuiWidgetSetRect(pOverflowDestroyToolbar, (xui_rect_t){140.0f, 120.0f, 90.0f, 34.0f});
	XUI_TEST_CHECK(xuiToolbarSetItems(pOverflowDestroyToolbar, arrDestroyItems, 3) == XUI_OK &&
		xuiToolbarSetOverflow(pOverflowDestroyToolbar, 1, 24.0f, __xuiToolbarDestroyOverflow, &tDestroy) == XUI_OK,
		"overflow destroy toolbar setup");
	iRet = __xuiToolbarLayoutRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "overflow destroy toolbar render");
	tOverflow = xuiToolbarGetOverflowRect(pOverflowDestroyToolbar);
	tWorld = xuiWidgetGetWorldRect(pOverflowDestroyToolbar);
	XUI_TEST_CHECK(__xuiToolbarDispatchDown(pContext, tWorld.fX + tOverflow.fX + tOverflow.fW * 0.5f,
		tWorld.fY + tOverflow.fY + tOverflow.fH * 0.5f) == XUI_OK, "overflow destroy down");
	XUI_TEST_CHECK(__xuiToolbarDispatchUp(pContext, tWorld.fX + tOverflow.fX + tOverflow.fW * 0.5f,
		tWorld.fY + tOverflow.fY + tOverflow.fH * 0.5f) == XUI_OK && tDestroy.iCount == 2,
		"overflow callback may destroy toolbar");
	pOverflowDestroyToolbar = NULL;
	XUI_TEST_CHECK(xuiToolbarGetSelectCount(pToolbar) == tEvents.iSelectCount, "select count");
	XUI_TEST_CHECK(xuiToolbarGetOverflowSelectCount(pToolbar) == tEvents.iOverflowCount, "overflow count");
	XUI_TEST_CHECK(xuiToolbarGetChangeCount(pToolbar) > 0, "change count");
	XUI_TEST_CHECK(__xuiToolbarCheckOwnedOverflow(pToolbar), "owned overflow can clear itself while pinned");
	XUI_TEST_CHECK(__xuiToolbarInputRegressions(pContext, pRoot, pTarget) == 0, "toolbar input regressions");

cleanup:
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pIcon != NULL ) {
		tState.tProxy.surfaceDestroy(&tState.tProxy, pIcon);
	}
	if ( pTarget != NULL ) {
		tState.tProxy.surfaceDestroy(&tState.tProxy, pTarget);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_toolbar_test passed\n");
	return 0;
}
