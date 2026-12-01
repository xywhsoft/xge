#include "xui.h"
#include "xui_test_proxy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_statusbar_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_statusbar_test_events_t {
	int iSelectCount;
	int iLastIndex;
	int iLastValue;
	int bClearOnSelect;
	int iClearResult;
	int iContextCount;
	int iContextIndex;
	int iContextValue;
	float fContextX;
	float fContextY;
	int bClearOnContext;
	int iContextClearResult;
	xui_context pRestartContext;
	int iRestartX;
	int iRestartY;
	int iRestartResult;
} xui_statusbar_test_events_t;

typedef struct xui_statusbar_destroy_events_t {
	int iCount;
} xui_statusbar_destroy_events_t;

enum {
	STATUSBAR_MOUSE_CHORD,
	STATUSBAR_VISUAL_NAVIGATION,
	STATUSBAR_ACCESSIBLE_CLIP,
	STATUSBAR_ACCESSIBLE_ORDER,
	STATUSBAR_MEASURE_COUNT,
	STATUSBAR_CONTEXT_REENTRY,
	STATUSBAR_CAPTURE_REENTRY,
	STATUSBAR_PRESSED_PAINT,
	STATUSBAR_READ_ONLY,
	STATUSBAR_CAPTURE_LAYOUT_ERROR,
	STATUSBAR_FRACTIONAL_FLEX,
	STATUSBAR_CAPTURE_TRANSFER,
	STATUSBAR_MOUSE_RELEASE_MISSING,
	STATUSBAR_MOUSE_RELEASE_MISSING_RIGHT_HELD,
	STATUSBAR_VISIBLE_UPDATE,
	STATUSBAR_IGNORED_MEASURE,
	STATUSBAR_HOST_SHORTCUTS,
	STATUSBAR_CASE_COUNT
};

static int __xuiStatusBarNear(float fA, float fB)
{
	float fD = fA - fB;
	if ( fD < 0.0f ) fD = -fD;
	return fD < 0.05f;
}

static void __xuiStatusBarSelect(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	xui_statusbar_test_events_t* pEvents;

	pEvents = (xui_statusbar_test_events_t*)pUser;
	if ( pEvents != NULL ) {
		pEvents->iSelectCount++;
		pEvents->iLastIndex = iIndex;
		pEvents->iLastValue = iValue;
		if ( pEvents->bClearOnSelect ) {
			pEvents->iClearResult = xuiStatusBarClear(pWidget);
		}
		if ( pEvents->pRestartContext != NULL ) {
			xui_context pContext = pEvents->pRestartContext;
			xui_event_t tDown = {.iSize = sizeof(tDown), .iType = XUI_EVENT_POINTER_DOWN,
				.pTarget = pWidget, .iButton = XUI_POINTER_BUTTON_LEFT, .iButtons = XUI_POINTER_BUTTON_LEFT,
				.iPointerType = XUI_POINTER_TYPE_MOUSE, .fX = pEvents->iRestartX, .fY = pEvents->iRestartY};
			pEvents->pRestartContext = NULL;
			pEvents->iRestartResult = xuiDispatchEvent(pContext, &tDown);
		}
	}
}

static void __xuiStatusBarDestroySelect(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	xui_statusbar_destroy_events_t* pEvents = (xui_statusbar_destroy_events_t*)pUser;
	(void)iIndex;
	(void)iValue;
	if ( pEvents != NULL ) pEvents->iCount++;
	(void)xuiWidgetDestroy(pWidget);
}

static int __xuiStatusBarContext(xui_widget pWidget, int iIndex, int iValue,
	float fX, float fY, void* pUser)
{
	xui_statusbar_test_events_t* pEvents = (xui_statusbar_test_events_t*)pUser;
	if ( pEvents != NULL ) {
		pEvents->iContextCount++;
		pEvents->iContextIndex = iIndex;
		pEvents->iContextValue = iValue;
		pEvents->fContextX = fX;
		pEvents->fContextY = fY;
		if ( pEvents->bClearOnContext ) pEvents->iContextClearResult = xuiStatusBarClear(pWidget);
	}
	return XUI_OK;
}

static int __xuiStatusBarHostShortcut(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	(void)pWidget;
	(void)pEvent;
	++*(int*)pUser;
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiStatusBarLayoutRender(xui_context pContext, xui_surface pTarget)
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

static int __xuiStatusBarDispatchMove(xui_context pContext, float fX, float fY, uint32_t iButtons)
{
	int iRet;

	iRet = xuiInputPointerMove(pContext, fX, fY, iButtons);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiStatusBarDispatchDown(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiStatusBarDispatchUp(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiStatusBarClickItem(xui_context pContext, xui_widget pStatusBar, int iIndex)
{
	xui_rect_t tWorld;
	xui_rect_t tItem;
	float fX;
	float fY;
	int iRet;

	tWorld = xuiWidgetGetWorldRect(pStatusBar);
	tItem = xuiStatusBarGetItemRect(pStatusBar, iIndex);
	fX = tWorld.fX + tItem.fX + tItem.fW * 0.5f;
	fY = tWorld.fY + tItem.fY + tItem.fH * 0.5f;
	iRet = __xuiStatusBarDispatchMove(pContext, fX, fY, 0u);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiStatusBarDispatchDown(pContext, fX, fY);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiStatusBarDispatchUp(pContext, fX, fY);
}

static int __xuiStatusBarKey(xui_context pContext, int iKey)
{
	int iRet;

	iRet = xuiInputKeyDown(pContext, iKey, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiStatusBarExisting(void)
{
	xui_test_proxy_state_t tState;
	xui_statusbar_test_events_t tEvents;
	xui_statusbar_destroy_events_t tDestroy;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pStatusBar;
	xui_widget pChild;
	xui_widget pDestroyStatusBar;
	xui_surface pTarget;
	xui_font pFont;
	xui_statusbar_desc_t tDesc;
	xui_statusbar_metrics_t tMetrics;
	xui_statusbar_colors_t tColors;
	xui_statusbar_item_t arrItems[7];
	xui_statusbar_item_t arrEquivalent[7];
	xui_statusbar_item_t arrInvalid[2];
	xui_accessible_node_t tNode;
	xui_event_t tContextEvent;
	xui_event_t tEvent;
	const xui_statusbar_item_t* pFirstItem;
	xui_rect_t tItem0;
	xui_rect_t tItem1;
	xui_rect_t tFlex;
	xui_rect_t tCenter;
	xui_rect_t tRight;
	xui_rect_t tWorld;
	xui_vec2_t tMeasured;
	int iFailed;
	int iRet;
	int iBefore;
	int i;
	char sMutableText[32];

	pContext = NULL;
	pRoot = NULL;
	pStatusBar = NULL;
	pChild = NULL;
	pDestroyStatusBar = NULL;
	pTarget = NULL;
	pFont = NULL;
	iFailed = 0;
	memset(&tEvents, 0, sizeof(tEvents));
	memset(&tDestroy, 0, sizeof(tDestroy));
	tEvents.iLastIndex = -1;
	tEvents.iLastValue = -1;
	tEvents.iContextIndex = -1;
	memset(arrItems, 0, sizeof(arrItems));
	xuiTestProxyInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiSetProxy(pContext, &tState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 520.0f, 320.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");
	iRet = tState.tProxy.fontLoadFile(&tState.tProxy, &pFont, "test.ttf", 14.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font load");
	(void)xuiSetDefaultFont(pContext, pFont);

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	(void)xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 520.0f, 320.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");

	memset(&tMetrics, 0, sizeof(tMetrics));
	tMetrics.iSize = sizeof(tMetrics);
	tMetrics.fHeight = 28.0f;
	tMetrics.fPaddingX = 6.0f;
	tMetrics.fPaddingY = 2.0f;
	tMetrics.fGap = 4.0f;
	tMetrics.fItemPaddingX = 6.0f;
	tMetrics.fItemPaddingY = 3.0f;
	tMetrics.fProgressHeight = 8.0f;
	tMetrics.fBorderWidth = 1.0f;
	tMetrics.fTopBorderWidth = 1.0f;

	arrItems[0] = (xui_statusbar_item_t){"Ready", XUI_STATUSBAR_ITEM_TEXT, XUI_STATUSBAR_SECTION_LEFT, XUI_STATUSBAR_ITEM_ENABLED | XUI_STATUSBAR_ITEM_CLICKABLE, 10, 74.0f, 0.0f, 0.0f, 1.0f, 0.0f, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[1] = (xui_statusbar_item_t){"", XUI_STATUSBAR_ITEM_PROGRESS, XUI_STATUSBAR_SECTION_LEFT, XUI_STATUSBAR_ITEM_ENABLED, 0, 100.0f, 0.0f, 0.0f, 100.0f, 140.0f, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[2] = (xui_statusbar_item_t){"", XUI_STATUSBAR_ITEM_SPACER, XUI_STATUSBAR_SECTION_LEFT, 0, 0, 20.0f, 0.0f, 0.0f, 1.0f, 0.0f, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[3] = (xui_statusbar_item_t){"", XUI_STATUSBAR_ITEM_SPACER, XUI_STATUSBAR_SECTION_LEFT, 0, 0, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[4] = (xui_statusbar_item_t){"Center", XUI_STATUSBAR_ITEM_TEXT, XUI_STATUSBAR_SECTION_CENTER, XUI_STATUSBAR_ITEM_ENABLED | XUI_STATUSBAR_ITEM_CLICKABLE, 20, 82.0f, 0.0f, 0.0f, 1.0f, 0.0f, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[5] = (xui_statusbar_item_t){"UTF-8", XUI_STATUSBAR_ITEM_TEXT, XUI_STATUSBAR_SECTION_RIGHT, XUI_STATUSBAR_ITEM_ENABLED | XUI_STATUSBAR_ITEM_CLICKABLE, 30, 58.0f, 0.0f, 0.0f, 1.0f, 0.0f, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};
	arrItems[6] = (xui_statusbar_item_t){"Disabled", XUI_STATUSBAR_ITEM_TEXT, XUI_STATUSBAR_SECTION_RIGHT, XUI_STATUSBAR_ITEM_CLICKABLE, 40, 76.0f, 0.0f, 0.0f, 1.0f, 0.0f, {0.0f, 0.0f, 0.0f, 0.0f}, NULL};

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pItems = arrItems;
	tDesc.iItemCount = 7;
	tDesc.tMetrics = tMetrics;
	tDesc.bHasMetrics = 1;
	tDesc.pFont = pFont;
	iRet = xuiStatusBarCreate(pContext, &pStatusBar, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pStatusBar != NULL, "statusbar create");
	iRet = xuiWidgetMeasureContent(pStatusBar,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX > 100.0f && tMeasured.fY == 28.0f,
		"statusbar reports intrinsic content size");
	iRet = xuiWidgetMeasureContent(pStatusBar, (xui_vec2_t){100.0f, 12.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 100.0f && tMeasured.fY == 12.0f,
		"statusbar content measure respects finite constraints");
	iRet = xuiWidgetAddChild(pRoot, pStatusBar);
	XUI_TEST_CHECK(iRet == XUI_OK, "statusbar add");
	(void)xuiWidgetSetRect(pStatusBar, (xui_rect_t){20.0f, 260.0f, 460.0f, 28.0f});
	iRet = xuiStatusBarSetSelect(pStatusBar, __xuiStatusBarSelect, &tEvents);
	XUI_TEST_CHECK(iRet == XUI_OK, "select callback");
	iRet = xuiStatusBarSetContextMenu(pStatusBar, __xuiStatusBarContext, &tEvents);
	XUI_TEST_CHECK(iRet == XUI_OK, "context callback");

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 520, 320, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = __xuiStatusBarLayoutRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "initial render");
	XUI_TEST_CHECK(xuiStatusBarGetItemCount(pStatusBar) == 7, "item count");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pStatusBar, xuiWidgetGetStateId(pStatusBar)) != NULL, "cache surface");
	XUI_TEST_CHECK(xuiStatusBarGetProgress(pStatusBar, 1) == 100.0f, "progress clamp setitems");

	tItem0 = xuiStatusBarGetItemRect(pStatusBar, 0);
	tItem1 = xuiStatusBarGetItemRect(pStatusBar, 1);
	tFlex = xuiStatusBarGetItemRect(pStatusBar, 3);
	tCenter = xuiStatusBarGetItemRect(pStatusBar, 4);
	tRight = xuiStatusBarGetItemRect(pStatusBar, 5);
	XUI_TEST_CHECK(__xuiStatusBarNear(tItem0.fW, 74.0f) && tItem1.fX > tItem0.fX, "left layout");
	XUI_TEST_CHECK(tFlex.fW > 0.0f, "flex layout");
	XUI_TEST_CHECK(tCenter.fX >= 220.0f && tCenter.fX <= 235.0f, "center layout");
	XUI_TEST_CHECK(tItem1.fX + tItem1.fW <= tCenter.fX &&
		tCenter.fX + tCenter.fW <= tRight.fX, "statusbar sections do not overlap");
	XUI_TEST_CHECK(xuiStatusBarGetItemAt(pStatusBar, tCenter.fX + 2.0f, tCenter.fY + 2.0f) == 4, "item hit");
	XUI_TEST_CHECK(xuiStatusBarGetItemAt(pStatusBar, xuiStatusBarGetItemRect(pStatusBar, 6).fX + 2.0f, tCenter.fY + 2.0f) == -1, "disabled hit ignored");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pStatusBar) == 6 &&
		xuiWidgetGetAccessibleNode(pStatusBar, 0, &tNode) == XUI_OK &&
		tNode.iRole == XUI_ACCESSIBLE_ROLE_GROUP && tNode.iRowCount == 1 && tNode.iColumnCount == 5,
		"statusbar accessibility root");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pStatusBar, 2, &tNode) == XUI_OK &&
		tNode.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS && tNode.tRange.iSize == sizeof(tNode.tRange) &&
		tNode.tRange.fMin == 0.0 && tNode.tRange.fMax == 100.0 && tNode.tRange.fValue == 100.0,
		"progress accessibility range");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pStatusBar, 5, &tNode) == XUI_OK &&
		tNode.iRole == XUI_ACCESSIBLE_ROLE_BUTTON &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u && tNode.iActions == 0u,
		"disabled clickable item preserves button role without actions");

	iRet = xuiWidgetCreate(pContext, &pChild);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pStatusBar, pChild);
	XUI_TEST_CHECK(iRet == XUI_OK && pChild != NULL, "statusbar child create");
	tWorld = xuiWidgetGetWorldRect(pStatusBar);
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_POINTER_MOVE;
	tEvent.pTarget = pChild;
	tEvent.fX = tWorld.fX + tItem0.fX + 2.0f;
	tEvent.fY = tWorld.fY + tItem0.fY + 2.0f;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == -1,
		"descendant pointer move does not hover status item");
	XUI_TEST_CHECK(xuiStatusBarSetHoverIndex(pStatusBar, 0) == XUI_OK,
		"set hover before descendant leave");
	tEvent.iType = XUI_EVENT_POINTER_LEAVE;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == 0,
		"descendant pointer leave does not clear status hover");
	XUI_TEST_CHECK(xuiStatusBarSetHoverIndex(pStatusBar, -1) == XUI_OK &&
		xuiSetFocusWidget(pContext, pStatusBar) == XUI_OK,
		"prepare descendant key isolation");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_KEY_DOWN;
	tEvent.pTarget = pChild;
	tEvent.iKey = XUI_KEY_RIGHT;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == -1,
		"descendant key does not navigate status items");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_POINTER_DOWN;
	tEvent.pTarget = pChild;
	tEvent.fX = tWorld.fX + tItem0.fX + 2.0f;
	tEvent.fY = tWorld.fY + tItem0.fY + 2.0f;
	tEvent.iButton = XUI_POINTER_BUTTON_LEFT;
	tEvent.iButtons = XUI_POINTER_BUTTON_LEFT;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetActiveIndex(pStatusBar) == -1 &&
		xuiGetPointerCapture(pContext) == NULL,
		"descendant pointer down does not activate status item");
	xuiWidgetDestroy(pChild);
	pChild = NULL;

	memset(&tContextEvent, 0, sizeof(tContextEvent));
	tWorld = xuiWidgetGetWorldRect(pStatusBar);
	tContextEvent.iSize = sizeof(tContextEvent);
	tContextEvent.iType = XUI_EVENT_CONTEXT_MENU;
	tContextEvent.pTarget = pStatusBar;
	tContextEvent.iButton = XUI_POINTER_BUTTON_RIGHT;
	tContextEvent.fX = tWorld.fX + tItem1.fX + 2.0f;
	tContextEvent.fY = tWorld.fY + tItem1.fY + 2.0f;
	iRet = xuiDispatchEvent(pContext, &tContextEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iContextCount == 1 &&
		tEvents.iContextIndex == 1 && tEvents.iContextValue == 0,
		"context menu identifies non-clickable status item");

	iRet = __xuiStatusBarClickItem(pContext, pStatusBar, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == 1 && tEvents.iLastIndex == 0 && tEvents.iLastValue == 10, "click select");
	iBefore = tEvents.iSelectCount;
	iRet = __xuiStatusBarClickItem(pContext, pStatusBar, 6);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore, "disabled click ignored");

	tWorld = xuiWidgetGetWorldRect(pStatusBar);
	tItem0 = xuiStatusBarGetItemRect(pStatusBar, 0);
	tCenter = xuiStatusBarGetItemRect(pStatusBar, 4);
	iBefore = tEvents.iSelectCount;
	iRet = __xuiStatusBarDispatchMove(pContext,
		tWorld.fX + tItem0.fX + 2.0f, tWorld.fY + tItem0.fY + 2.0f, 0u);
	if ( iRet == XUI_OK ) iRet = __xuiStatusBarDispatchDown(pContext,
		tWorld.fX + tItem0.fX + 2.0f, tWorld.fY + tItem0.fY + 2.0f);
	if ( iRet == XUI_OK ) iRet = __xuiStatusBarDispatchMove(pContext,
		tWorld.fX + tCenter.fX + 2.0f, tWorld.fY + tCenter.fY + 2.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetActiveIndex(pStatusBar) == 0 &&
		xuiStatusBarGetHoverIndex(pStatusBar) == -1 && tEvents.iSelectCount == iBefore,
		"dragging outside pressed item clears pressed hover");
	iRet = __xuiStatusBarDispatchMove(pContext,
		tWorld.fX + tItem0.fX + 2.0f, tWorld.fY + tItem0.fY + 2.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetActiveIndex(pStatusBar) == 0 &&
		xuiStatusBarGetHoverIndex(pStatusBar) == 0,
		"dragging back into pressed item restores pressed hover");
	iRet = __xuiStatusBarDispatchUp(pContext,
		tWorld.fX + tItem0.fX + 2.0f, tWorld.fY + tItem0.fY + 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore + 1,
		"release after re-entry activates pressed item once");
	iBefore = tEvents.iSelectCount;
	iRet = __xuiStatusBarDispatchDown(pContext,
		tWorld.fX + tItem0.fX + 2.0f, tWorld.fY + tItem0.fY + 2.0f);
	if ( iRet == XUI_OK ) iRet = __xuiStatusBarDispatchMove(pContext,
		tWorld.fX + tCenter.fX + 2.0f, tWorld.fY + tCenter.fY + 2.0f, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = __xuiStatusBarDispatchUp(pContext,
		tWorld.fX + tCenter.fX + 2.0f, tWorld.fY + tCenter.fY + 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore &&
		xuiStatusBarGetActiveIndex(pStatusBar) == -1,
		"release over another item cancels original press");

	tWorld = xuiWidgetGetWorldRect(pStatusBar);
	tItem0 = xuiStatusBarGetItemRect(pStatusBar, 0);
	tCenter = xuiStatusBarGetItemRect(pStatusBar, 4);
	iBefore = tEvents.iSelectCount;
	iRet = xuiInputPointerDownEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tItem0.fX + tItem0.fW * 0.5f),
		(int)(tWorld.fY + tItem0.fY + tItem0.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pStatusBar &&
		xuiStatusBarGetActiveIndex(pStatusBar) == 0,
		"first touch owns statusbar item press");
	iRet = xuiInputPointerDownEx(pContext, 502u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tCenter.fX + tCenter.fW * 0.5f),
		(int)(tWorld.fY + tCenter.fY + tCenter.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 502u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tCenter.fX + tCenter.fW * 0.5f),
		(int)(tWorld.fY + tCenter.fY + tCenter.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 502u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tCenter.fX + tCenter.fW * 0.5f),
		(int)(tWorld.fY + tCenter.fY + tCenter.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pStatusBar &&
		xuiStatusBarGetActiveIndex(pStatusBar) == 0 &&
		xuiStatusBarGetHoverIndex(pStatusBar) == 0,
		"second touch cannot alter or commit statusbar item press");
	iRet = xuiInputPointerUpEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tItem0.fX + tItem0.fW * 0.5f),
		(int)(tWorld.fY + tItem0.fY + tItem0.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore + 1 &&
		tEvents.iLastValue == 10 &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == NULL &&
		xuiStatusBarGetActiveIndex(pStatusBar) == -1,
		"owning touch commits statusbar item exactly once");

	iRet = xuiSetFocusWidget(pContext, pStatusBar);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus statusbar");
	iRet = xuiStatusBarSetHoverIndex(pStatusBar, 4);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == 4, "hover set");
	for ( i = 0; i < 7; i++ ) arrEquivalent[i] = *xuiStatusBarGetItem(pStatusBar, i);
	iBefore = xuiStatusBarGetChangeCount(pStatusBar);
	iRet = xuiStatusBarSetItems(pStatusBar, arrEquivalent, 7);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == 4 &&
		xuiStatusBarGetChangeCount(pStatusBar) == iBefore,
		"repeated items preserve hover state and skip mutation");
	iBefore = tEvents.iSelectCount;
	iRet = __xuiStatusBarKey(pContext, XUI_KEY_SPACE);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore + 1 && tEvents.iLastValue == 20, "keyboard select");
	iRet = __xuiStatusBarKey(pContext, XUI_KEY_RIGHT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == 5, "keyboard next item");
	iRet = __xuiStatusBarKey(pContext, XUI_KEY_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == 4, "keyboard previous item");
	iRet = __xuiStatusBarKey(pContext, XUI_KEY_HOME);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == 0, "keyboard home");
	iRet = __xuiStatusBarKey(pContext, XUI_KEY_END);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == 5, "keyboard end");
	iBefore = tEvents.iSelectCount;
	iRet = xuiWidgetPerformAccessibleAction(pStatusBar, 2u, XUI_ACCESSIBLE_ACTION_FOCUS, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == 0, "accessibility focuses status item");
	iRet = xuiWidgetPerformAccessibleAction(pStatusBar, 2u, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iSelectCount == iBefore + 1 && tEvents.iLastValue == 10,
		"accessibility activates status item");

	iRet = xuiStatusBarSetProgress(pStatusBar, 1, -20.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetProgress(pStatusBar, 1) == 0.0f, "progress clamp low");
	iRet = xuiStatusBarSetItemEnabled(pStatusBar, 6, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarIsItemEnabled(pStatusBar, 6), "enable item");
	XUI_TEST_CHECK(xuiStatusBarSetItemEnabled(pStatusBar, 6, 0) == XUI_OK &&
		xuiStatusBarIsItemClickable(pStatusBar, 6),
		"clickable capability is independent from enabled state");
	XUI_TEST_CHECK(xuiStatusBarSetItemEnabled(pStatusBar, 6, 1) == XUI_OK,
		"restore enabled item");
	iRet = xuiStatusBarSetItemClickable(pStatusBar, 1, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarIsItemClickable(pStatusBar, 1), "progress clickable");
	strcpy(sMutableText, "Busy");
	iRet = xuiStatusBarSetItemText(pStatusBar, 0, sMutableText);
	sMutableText[0] = 'X';
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiStatusBarGetItem(pStatusBar, 0)->sText, "Busy") == 0, "set text");
	iRet = xuiStatusBarSetItemValue(pStatusBar, 0, 99);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetItemValue(pStatusBar, 0) == 99, "set value");
	iRet = xuiStatusBarSetItemWidth(pStatusBar, 0, 80.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiStatusBarNear(xuiStatusBarGetItemRect(pStatusBar, 0).fW, 80.0f), "set width");
	iRet = xuiStatusBarSetItemFlex(pStatusBar, 3, 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set flex");
	XUI_TEST_CHECK(xuiStatusBarSetItemFlex(pStatusBar, 4, 1.0f) == XUI_OK &&
		xuiStatusBarSetItemFlex(pStatusBar, 5, 1.0f) == XUI_OK &&
		xuiStatusBarGetItemRect(pStatusBar, 3).fW > 0 &&
		xuiStatusBarGetItemRect(pStatusBar, 4).fW > 0 &&
		xuiStatusBarGetItemRect(pStatusBar, 5).fW > 0,
		"flex items distribute remaining width in every section");
	XUI_TEST_CHECK(xuiStatusBarSetItemWidth(pStatusBar, 4, 82.0f) == XUI_OK &&
		xuiStatusBarSetItemWidth(pStatusBar, 5, 58.0f) == XUI_OK,
		"restore fixed section widths");
	iRet = xuiStatusBarSetItemWidth(pStatusBar, 0, NAN);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiStatusBarGetItem(pStatusBar, 0)->fWidth == 80.0f, "nan width rejected");
	iRet = xuiStatusBarSetItemFlex(pStatusBar, 3, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiStatusBarGetItem(pStatusBar, 3)->fFlex == 2.0f, "infinite flex rejected");
	iRet = xuiStatusBarSetProgress(pStatusBar, 1, NAN);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiStatusBarGetProgress(pStatusBar, 1) == 0.0f, "nan progress rejected");
	iRet = xuiStatusBarGetMetrics(pStatusBar, &tMetrics);
	XUI_TEST_CHECK(iRet == XUI_OK && tMetrics.fHeight == 28.0f, "metrics get");
	tMetrics.fGap = NAN;
	iRet = xuiStatusBarSetMetrics(pStatusBar, &tMetrics);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "nan metrics rejected");
	iRet = xuiStatusBarGetMetrics(pStatusBar, &tMetrics);
	XUI_TEST_CHECK(iRet == XUI_OK, "metrics restored for geometry validation");
	tMetrics.fGap = XUI_LAYOUT_UNBOUNDED;
	XUI_TEST_CHECK(xuiStatusBarSetMetrics(pStatusBar, &tMetrics) == XUI_ERROR_INVALID_ARGUMENT,
		"combined metric overflow rejected");
	XUI_TEST_CHECK(xuiStatusBarSetItemWidth(pStatusBar, 0,
		XUI_LAYOUT_UNBOUNDED * 2.0f) == XUI_ERROR_INVALID_ARGUMENT,
		"out-of-range item width rejected");
	iRet = xuiStatusBarGetColors(pStatusBar, &tColors);
	XUI_TEST_CHECK(iRet == XUI_OK && tColors.iTextColor != 0u, "colors get");
	XUI_TEST_CHECK((xuiStatusBarGetState(pStatusBar) & XUI_WIDGET_STATE_FOCUS) != 0u, "state focus");
	iRet = xuiWidgetSetEnabled(pRoot, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetEnabled(pStatusBar) &&
		!xuiWidgetGetEffectiveEnabled(pStatusBar) &&
		(xuiStatusBarGetState(pStatusBar) & XUI_WIDGET_STATE_DISABLED) != 0u,
		"state reflects inherited disable");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pStatusBar, 0, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u && tNode.iActions == 0u,
		"inherited disable removes statusbar accessibility actions");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	iBefore = tEvents.iSelectCount;
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pStatusBar, 1, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u && tNode.iActions == 0u,
		"inherited disable removes status item accessibility actions");
	iRet = xuiWidgetPerformAccessibleAction(pStatusBar, 2u,
		XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && tEvents.iSelectCount == iBefore,
		"inherited disable rejects status item accessibility activation");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiStatusBarGetState(pStatusBar) & XUI_WIDGET_STATE_DISABLED) == 0u,
		"state clears inherited disable");
	XUI_TEST_CHECK(xuiStatusBarGetSelectCount(pStatusBar) == tEvents.iSelectCount, "select count");
	XUI_TEST_CHECK(xuiStatusBarGetChangeCount(pStatusBar) > 0, "change count");

	arrInvalid[0] = *xuiStatusBarGetItem(pStatusBar, 0);
	arrInvalid[1] = *xuiStatusBarGetItem(pStatusBar, 1);
	arrInvalid[1].iType = 99;
	iRet = xuiStatusBarSetItems(pStatusBar, arrInvalid, 2);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiStatusBarGetItemCount(pStatusBar) == 7, "invalid setitems preserves prior items");
	arrInvalid[1] = *xuiStatusBarGetItem(pStatusBar, 1);
	arrInvalid[1].iState |= 0x80000000u;
	XUI_TEST_CHECK(xuiStatusBarSetItems(pStatusBar, arrInvalid, 2) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiStatusBarGetItemCount(pStatusBar) == 7, "unknown item state rejected");
	arrInvalid[1] = *xuiStatusBarGetItem(pStatusBar, 1);
	arrInvalid[1].iSection = 99;
	XUI_TEST_CHECK(xuiStatusBarSetItems(pStatusBar, arrInvalid, 2) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiStatusBarGetItemCount(pStatusBar) == 7, "invalid section rejected");
	iBefore = xuiStatusBarGetItemCount(pStatusBar);
	XUI_TEST_CHECK(xuiStatusBarAddProgress(pStatusBar, XUI_STATUSBAR_SECTION_LEFT, NAN, 1.0f, 0.0f, 20.0f) == -1 && xuiStatusBarGetItemCount(pStatusBar) == iBefore, "nan add progress rejected without mutation");
	XUI_TEST_CHECK(xuiStatusBarAddFlexibleSpacer(pStatusBar, XUI_STATUSBAR_SECTION_LEFT, INFINITY) == -1 && xuiStatusBarGetItemCount(pStatusBar) == iBefore, "infinite flex spacer rejected without mutation");
	XUI_TEST_CHECK(xuiStatusBarAddText(pStatusBar, 99, "Bad", 20.0f, 0, 0) == -1 &&
		xuiStatusBarGetItemCount(pStatusBar) == iBefore, "invalid add section rejected");

	(void)xuiWidgetSetRect(pStatusBar, (xui_rect_t){20.0f, 260.0f, 40.0f, 28.0f});
	(void)xuiStatusBarGetItemRect(pStatusBar, 4);
	iRet = xuiStatusBarSetHoverIndex(pStatusBar, 4);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetHoverIndex(pStatusBar) == -1,
		"programmatic hover ignores fully clipped item");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pStatusBar, 3, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0u && tNode.iActions == 0u &&
		xuiWidgetPerformAccessibleAction(pStatusBar, 6u,
			XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_ERROR_INVALID_STATE,
		"clipped item exposes no accessibility actions");
	(void)xuiWidgetSetRect(pStatusBar, (xui_rect_t){20.0f, 260.0f, 460.0f, 28.0f});
	iRet = __xuiStatusBarLayoutRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore layout after clipping test");

	tItem0 = xuiStatusBarGetItemRect(pStatusBar, 0);
	iRet = __xuiStatusBarDispatchDown(pContext, 20.0f + tItem0.fX + 2.0f, 260.0f + tItem0.fY + 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetActiveIndex(pStatusBar) == 0 && xuiGetPointerCapture(pContext) == pStatusBar, "pointer press captured");
	iRet = xuiWidgetSetEnabled(pRoot, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable statusbar ancestor during press");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetActiveIndex(pStatusBar) == -1 &&
		xuiStatusBarGetHoverIndex(pStatusBar) == -1 &&
		xuiGetPointerCapture(pContext) != pStatusBar,
		"ancestor disable cancels statusbar press and hover");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "reenable statusbar ancestor");
	iRet = __xuiStatusBarDispatchDown(pContext, 20.0f + tItem0.fX + 2.0f, 260.0f + tItem0.fY + 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetActiveIndex(pStatusBar) == 0 &&
		xuiGetPointerCapture(pContext) == pStatusBar,
		"pointer press recaptured after ancestor reenable");
	iRet = xuiWidgetSetEnabled(pStatusBar, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable during press");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetActiveIndex(pStatusBar) == -1 && xuiGetPointerCapture(pContext) != pStatusBar, "disable cancels press and capture");
	iRet = xuiWidgetSetEnabled(pStatusBar, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "reenable statusbar");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch reenable");

	iRet = xuiStatusBarCreate(pContext, &pDestroyStatusBar, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyStatusBar != NULL, "destroy callback statusbar create");
	XUI_TEST_CHECK(xuiWidgetAddChild(pRoot, pDestroyStatusBar) == XUI_OK, "destroy callback statusbar add");
	(void)xuiWidgetSetRect(pDestroyStatusBar, (xui_rect_t){20.0f, 210.0f, 180.0f, 28.0f});
	XUI_TEST_CHECK(xuiStatusBarAddText(pDestroyStatusBar, XUI_STATUSBAR_SECTION_LEFT,
		"Destroy", 90.0f, 1, 77) == 0 &&
		xuiStatusBarSetSelect(pDestroyStatusBar, __xuiStatusBarDestroySelect, &tDestroy) == XUI_OK,
		"destroy callback statusbar setup");
	XUI_TEST_CHECK(__xuiStatusBarClickItem(pContext, pDestroyStatusBar, 0) == XUI_OK &&
		tDestroy.iCount == 1, "select callback may destroy statusbar");
	pDestroyStatusBar = NULL;

	pFirstItem = xuiStatusBarGetItem(pStatusBar, 0);
	iRet = xuiStatusBarSetItems(pStatusBar, pFirstItem, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStatusBarGetItemCount(pStatusBar) == 1 && strcmp(xuiStatusBarGetItem(pStatusBar, 0)->sText, "Busy") == 0, "setitems supports self alias");
	tEvents.bClearOnSelect = 1;
	tEvents.iClearResult = XUI_ERROR_INVALID_STATE;
	iRet = __xuiStatusBarClickItem(pContext, pStatusBar, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iClearResult == XUI_OK, "select callback clear");
	XUI_TEST_CHECK(xuiStatusBarGetItemCount(pStatusBar) == 0 && xuiStatusBarGetHoverIndex(pStatusBar) == -1 && xuiStatusBarGetActiveIndex(pStatusBar) == -1, "select reentry preserves cleared state");

cleanup:
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pTarget != NULL ) tState.tProxy.surfaceDestroy(&tState.tProxy, pTarget);
	if ( pFont != NULL ) {
		tState.tProxy.fontDestroy(&tState.tProxy, pFont);
	}
	if ( iFailed ) {
		return 1;
	}
	return 0;
}

static int __xuiStatusBarRegression(int iCase)
{
	xui_test_proxy_state_t tState;
	xui_statusbar_test_events_t tEvents = {0};
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pBar = NULL;
	xui_font pFont = NULL;
	xui_surface pTarget = NULL;
	xui_surface pCache;
	xui_statusbar_metrics_t tMetrics;
	xui_rect_t tWorld;
	xui_rect_t tItem;
	xui_rect_t tPaint;
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	xui_vec2_t tSize;
	uint32_t iResult = 0;
	int iFailed = 0;
	int iRet;
	int iX, iY;

	xuiTestProxyInit(&tState);
	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK &&
		xuiSetProxy(pContext, &tState.tProxy) == XUI_OK &&
		xuiInputViewport(pContext, 520, 320) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK &&
		xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 520, 320}) == XUI_OK &&
		xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		tState.tProxy.fontLoadFile(&tState.tProxy, &pFont, "test.ttf", 14.0f, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		xuiSetDefaultFont(pContext, pFont) == XUI_OK &&
		xuiStatusBarCreate(pContext, &pBar, NULL) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pBar) == XUI_OK &&
		xuiWidgetSetRect(pBar, (xui_rect_t){20, 100, 270, 28}) == XUI_OK &&
		xuiStatusBarSetSelect(pBar, __xuiStatusBarSelect, &tEvents) == XUI_OK &&
		xuiStatusBarSetContextMenu(pBar, __xuiStatusBarContext, &tEvents) == XUI_OK,
		"regression fixture");
	XUI_TEST_CHECK(xuiStatusBarAddText(pBar, XUI_STATUSBAR_SECTION_RIGHT, "Right", 54, 1, 30) == 0 &&
		xuiStatusBarAddText(pBar, XUI_STATUSBAR_SECTION_LEFT, "Left", 0, 1, 10) == 1 &&
		xuiStatusBarAddText(pBar, XUI_STATUSBAR_SECTION_CENTER, "Center", 70, 1, 20) == 2,
		"interleaved section fixture");
	tWorld = xuiWidgetGetWorldRect(pBar);

	switch ( iCase ) {
	case STATUSBAR_MOUSE_CHORD:
		tItem = xuiStatusBarGetItemRect(pBar, 1);
		iX = tWorld.fX + tItem.fX + tItem.fW / 2;
		iY = tWorld.fY + tItem.fY + tItem.fH / 2;
		XUI_TEST_CHECK(__xuiStatusBarDispatchDown(pContext, iX, iY) == XUI_OK &&
			xuiStatusBarGetActiveIndex(pBar) == 1 && xuiGetPointerCapture(pContext) == pBar,
			"left button owns press before right chord");
		XUI_TEST_CHECK(xuiInputPointerDown(pContext, iX, iY, XUI_POINTER_BUTTON_RIGHT,
			XUI_POINTER_BUTTON_LEFT | XUI_POINTER_BUTTON_RIGHT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiInputPointerUp(pContext, iX, iY, XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK, "dispatch right chord");
		printf("statusbar right-up: active=%d capture=%d selects=%d context=%d\n",
			xuiStatusBarGetActiveIndex(pBar), xuiGetPointerCapture(pContext) == pBar,
			tEvents.iSelectCount, tEvents.iContextCount);
		XUI_TEST_CHECK(xuiStatusBarGetActiveIndex(pBar) == 1 && xuiGetPointerCapture(pContext) == pBar &&
			tEvents.iSelectCount == 0 && tEvents.iContextCount == 1 && tEvents.iContextValue == 10,
			"right release runs context command without committing left press");
		XUI_TEST_CHECK(__xuiStatusBarDispatchUp(pContext, iX, iY) == XUI_OK &&
			xuiStatusBarGetActiveIndex(pBar) == -1 && xuiGetPointerCapture(pContext) == NULL &&
			tEvents.iSelectCount == 1 && tEvents.iLastIndex == 1 && tEvents.iLastValue == 10,
			"left release commits exactly once");
		break;
	case STATUSBAR_VISUAL_NAVIGATION:
		XUI_TEST_CHECK(xuiSetFocusWidget(pContext, pBar) == XUI_OK &&
			__xuiStatusBarKey(pContext, XUI_KEY_HOME) == XUI_OK, "dispatch Home");
		printf("statusbar Home: index=%d (visual left=1)\n", xuiStatusBarGetHoverIndex(pBar));
		XUI_TEST_CHECK(xuiStatusBarGetHoverIndex(pBar) == 1 &&
			__xuiStatusBarKey(pContext, XUI_KEY_RIGHT) == XUI_OK && xuiStatusBarGetHoverIndex(pBar) == 2 &&
			__xuiStatusBarKey(pContext, XUI_KEY_END) == XUI_OK && xuiStatusBarGetHoverIndex(pBar) == 0 &&
			__xuiStatusBarKey(pContext, XUI_KEY_RIGHT) == XUI_OK && xuiStatusBarGetHoverIndex(pBar) == 1 &&
			__xuiStatusBarKey(pContext, XUI_KEY_LEFT) == XUI_OK && xuiStatusBarGetHoverIndex(pBar) == 0 &&
			__xuiStatusBarKey(pContext, XUI_KEY_ENTER) == XUI_OK && tEvents.iLastValue == 30,
			"keyboard navigation uses visual section order and preserves command index/value");
		break;
	case STATUSBAR_ACCESSIBLE_CLIP:
		XUI_TEST_CHECK(xuiStatusBarSetHoverIndex(pBar, 2) == XUI_OK && xuiStatusBarGetHoverIndex(pBar) == 2 &&
			xuiWidgetSetRect(pBar, (xui_rect_t){20, 100, 70, 28}) == XUI_OK, "clip previously hovered item");
		iRet = XUI_ERROR_NOT_FOUND;
		for ( int i = 1; i < xuiWidgetGetAccessibleNodeCount(pBar); i++ ) {
			iRet = xuiWidgetGetAccessibleNode(pBar, i, &tNode);
			if ( iRet != XUI_OK || tNode.iId == 4 ) break;
		}
		printf("statusbar first clipped node: result=%d state=%u\n", iRet, (unsigned)tNode.iState);
		XUI_TEST_CHECK(iRet == XUI_OK && tNode.iId == 4 && tNode.iActions == 0 &&
			(tNode.iState & (XUI_ACCESSIBLE_STATE_OFFSCREEN | XUI_ACCESSIBLE_STATE_SELECTED)) ==
			XUI_ACCESSIBLE_STATE_OFFSCREEN, "first accessibility query returns clipped child without invalidating itself");
		XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(pBar, 4, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) ==
			XUI_ERROR_INVALID_STATE && tEvents.iSelectCount == 0, "clipped action rejected");
		XUI_TEST_CHECK(xuiStatusBarGetItemRect(pBar, 2).fW == 0 && xuiStatusBarGetHoverIndex(pBar) == -1,
			"regular geometry update clears offscreen hover");
		break;
	case STATUSBAR_ACCESSIBLE_ORDER: {
		const uint64_t arrIds[] = {3, 6, 4, 2};
		const char* arrNames[] = {"Left", "Left second", "Center", "Right"};
		xui_accessible_node_t arrNodes[4] = {0};
		XUI_TEST_CHECK(xuiStatusBarAddSpacer(pBar, XUI_STATUSBAR_SECTION_LEFT, 8) == 3 &&
			xuiStatusBarAddText(pBar, XUI_STATUSBAR_SECTION_LEFT, "Left second", 38, 1, 40) == 4 &&
			xuiWidgetGetAccessibleNodeCount(pBar) == 5, "interleave accessible children and a spacer");
		for ( int i = 0; i < 4; i++ ) {
			arrNodes[i].iSize = sizeof(arrNodes[i]);
			XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pBar, i + 1, &arrNodes[i]) == XUI_OK,
				"query status child by ordinal");
		}
		printf("statusbar accessible child order: %s, %s, %s, %s\n",
			arrNodes[0].sName, arrNodes[1].sName, arrNodes[2].sName, arrNodes[3].sName);
		for ( int i = 0; i < 4; i++ ) {
			XUI_TEST_CHECK(arrNodes[i].iId == arrIds[i] && arrNodes[i].iParentId == 1 &&
				arrNodes[i].iColumn == i && strcmp(arrNodes[i].sName, arrNames[i]) == 0 &&
				(i == 0 || arrNodes[i - 1].tBounds.fX < arrNodes[i].tBounds.fX),
				"accessible children and columns follow visual order without changing item IDs");
		}
		XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(pBar, arrNodes[1].iId,
			XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_OK && tEvents.iSelectCount == 1 &&
			tEvents.iLastIndex == 4 && tEvents.iLastValue == 40,
			"accessible node ID still activates the descriptor index and value");
		break;
	}
	case STATUSBAR_MEASURE_COUNT:
		xuiTestProxyResetTextCounters(&tState);
		tItem = xuiStatusBarGetItemRect(pBar, 1);
		printf("statusbar one geometry query: textMeasure=%d\n", xuiTestProxyGetTextMeasureCount(&tState));
		XUI_TEST_CHECK(tItem.fW == 44 && xuiTestProxyGetTextMeasureCount(&tState) == 1,
			"automatic label measured once per geometry pass");
		XUI_TEST_CHECK(xuiWidgetMeasureContent(pBar, (xui_vec2_t){520, 320}, &tSize) == XUI_OK &&
			tSize.fX == 196 && tSize.fY == 26, "intrinsic width uses the same section totals");
		XUI_TEST_CHECK(xuiStatusBarSetItemText(pBar, 1, "Longer label") == XUI_OK &&
			xuiStatusBarGetItemRect(pBar, 1).fW > tItem.fW, "text update changes auto width");
		break;
	case STATUSBAR_CONTEXT_REENTRY:
		XUI_TEST_CHECK(xuiStatusBarSetHoverIndex(pBar, 2) == XUI_OK &&
			xuiSetFocusWidget(pContext, pBar) == XUI_OK, "focus keyboard context target");
		tItem = xuiStatusBarGetItemRect(pBar, 2);
		tEvents.bClearOnContext = 1;
		XUI_TEST_CHECK(xuiInputKeyDownEx(pContext, XUI_KEY_CONTEXT_MENU, 0, &iResult) == XUI_OK &&
			tEvents.iContextCount == 1 && tEvents.iContextIndex == 2 && tEvents.iContextValue == 20 &&
			tEvents.fContextX == tWorld.fX + tItem.fX && tEvents.fContextY == tWorld.fY + tItem.fY + tItem.fH &&
			tEvents.iContextClearResult == XUI_OK && xuiStatusBarGetItemCount(pBar) == 0,
			"keyboard context callback receives item anchor and may clear the bar");
		break;
	case STATUSBAR_CAPTURE_REENTRY:
		tItem = xuiStatusBarGetItemRect(pBar, 1);
		iX = tWorld.fX + tItem.fX + tItem.fW / 2;
		iY = tWorld.fY + tItem.fY + tItem.fH / 2;
		XUI_TEST_CHECK(__xuiStatusBarDispatchDown(pContext, iX, iY) == XUI_OK &&
			xuiStatusBarGetActiveIndex(pBar) == 1, "start press before reentrant select");
		tEvents.pRestartContext = pContext;
		tEvents.iRestartX = iX;
		tEvents.iRestartY = iY;
		XUI_TEST_CHECK(__xuiStatusBarDispatchUp(pContext, iX, iY) == XUI_OK &&
			tEvents.iSelectCount == 1 && tEvents.iRestartResult == XUI_OK, "select callback starts a new press");
		printf("statusbar reentrant press after old capture loss: active=%d capture=%d\n",
			xuiStatusBarGetActiveIndex(pBar), xuiGetPointerCapture(pContext) == pBar);
		XUI_TEST_CHECK(xuiStatusBarGetActiveIndex(pBar) == 1 && xuiGetPointerCapture(pContext) == pBar &&
			__xuiStatusBarDispatchUp(pContext, iX, iY) == XUI_OK && tEvents.iSelectCount == 2 &&
			xuiStatusBarGetActiveIndex(pBar) == -1 && xuiGetPointerCapture(pContext) == NULL,
			"old capture-loss event cannot erase reentrant press");
		break;
	case STATUSBAR_PRESSED_PAINT:
		XUI_TEST_CHECK(xuiStatusBarClear(pBar) == XUI_OK &&
			xuiStatusBarAddText(pBar, XUI_STATUSBAR_SECTION_LEFT, "Long text", 150, 1, 10) == 0 &&
			xuiStatusBarGetMetrics(pBar, &tMetrics) == XUI_OK, "prepare clipped paint fixture");
		tMetrics.fItemPaddingY = 0;
		XUI_TEST_CHECK(xuiStatusBarSetMetrics(pBar, &tMetrics) == XUI_OK &&
			xuiWidgetSetRect(pBar, (xui_rect_t){20, 100, 70, 28}) == XUI_OK &&
			xuiTestSurfaceCreate(&tState, &pTarget, 520, 320, XUI_SURFACE_USAGE_TARGET) == XUI_OK,
			"set narrow width and create target");
		tItem = xuiStatusBarGetItemRect(pBar, 0);
		iX = tWorld.fX + tItem.fX + tItem.fW / 2;
		iY = tWorld.fY + tItem.fY + tItem.fH / 2;
		XUI_TEST_CHECK(tItem.fW == 54 && __xuiStatusBarDispatchDown(pContext, iX, iY) == XUI_OK &&
			__xuiStatusBarLayoutRender(pContext, pTarget) == XUI_OK &&
			xuiStatusBarGetActiveIndex(pBar) == 0, "render pressed, horizontally truncated item");
		pCache = xuiWidgetGetCacheSurface(pBar, xuiWidgetGetStateId(pBar));
		XUI_TEST_CHECK(pCache != NULL && xuiTestSurfaceGetTextDrawCount(pCache) > 0,
			"pressed text recorded on widget cache");
		tPaint = xuiTestSurfaceGetLastTextRect(pCache);
		printf("statusbar pressed text: bottom=%d itemBottom=%d\n",
			tPaint.fY + tPaint.fH, tItem.fY + tItem.fH);
		XUI_TEST_CHECK(tPaint.fX >= tItem.fX && tPaint.fX + tPaint.fW <= tItem.fX + tItem.fW &&
			tPaint.fY == tItem.fY + 1 && tPaint.fY + tPaint.fH == tItem.fY + tItem.fH,
			"pressed text draw clip stays within visible part of the cell");
		break;
	case STATUSBAR_READ_ONLY:
		XUI_TEST_CHECK(xuiStatusBarClear(pBar) == XUI_OK &&
			xuiStatusBarAddText(pBar, XUI_STATUSBAR_SECTION_LEFT, "Read only", 50, 0, 10) == 0 &&
			xuiSetFocusWidget(pContext, pBar) == XUI_OK, "focus read-only bar");
		XUI_TEST_CHECK(xuiInputKeyDownEx(pContext, XUI_KEY_RIGHT, 0, &iResult) == XUI_OK,
			"send arrow to read-only bar");
		printf("statusbar read-only ArrowRight: consumed=%d\n", (iResult & XUI_INPUT_RESULT_CONSUMED) != 0u);
		XUI_TEST_CHECK((iResult & XUI_INPUT_RESULT_CONSUMED) == 0u && xuiStatusBarGetHoverIndex(pBar) == -1,
			"read-only status bar does not intercept navigation key");
		break;
	case STATUSBAR_CAPTURE_LAYOUT_ERROR:
		tItem = xuiStatusBarGetItemRect(pBar, 1);
		iX = tWorld.fX + tItem.fX + tItem.fW / 2;
		iY = tWorld.fY + tItem.fY + tItem.fH / 2;
		XUI_TEST_CHECK(__xuiStatusBarDispatchDown(pContext, iX, iY) == XUI_OK &&
			xuiStatusBarGetActiveIndex(pBar) == 1 && xuiGetPointerCapture(pContext) == pBar &&
			xuiStatusBarGetMetrics(pBar, &tMetrics) == XUI_OK, "start press before layout fails");
		tMetrics.fItemPaddingX = XUI_LAYOUT_UNBOUNDED / 2;
		XUI_TEST_CHECK(xuiStatusBarSetMetrics(pBar, &tMetrics) == XUI_OK &&
			xuiWidgetMeasureContent(pBar, (xui_vec2_t){520, 320}, &tSize) == XUI_ERROR_INVALID_ARGUMENT,
			"auto width exceeds layout bound");
		XUI_TEST_CHECK(xuiReleasePointerCapture(pContext, pBar) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK, "deliver capture loss with invalid geometry");
		printf("statusbar capture loss with invalid layout: active=%d\n", xuiStatusBarGetActiveIndex(pBar));
		XUI_TEST_CHECK(xuiStatusBarGetActiveIndex(pBar) == -1 && xuiGetPointerCapture(pContext) == NULL &&
			tEvents.iSelectCount == 0, "capture-loss cleanup is independent of layout");
		break;
	case STATUSBAR_FRACTIONAL_FLEX: {
		xui_rect_t tNext;
		xui_rect_t tLast;
		XUI_TEST_CHECK(xuiStatusBarClear(pBar) == XUI_OK &&
			xuiStatusBarGetMetrics(pBar, &tMetrics) == XUI_OK, "prepare fractional flex");
		tMetrics.fPaddingX = 0.84f;
		tMetrics.fGap = 0;
		XUI_TEST_CHECK(xuiStatusBarSetMetrics(pBar, &tMetrics) == XUI_OK &&
			xuiWidgetSetRect(pBar, (xui_rect_t){20, 100, 310, 28}) == XUI_OK &&
			xuiStatusBarAddSpacer(pBar, XUI_STATUSBAR_SECTION_LEFT, 67.6f) == 0 &&
			xuiStatusBarAddText(pBar, XUI_STATUSBAR_SECTION_LEFT, "A", 0, 1, 11) == 1 &&
			xuiStatusBarAddText(pBar, XUI_STATUSBAR_SECTION_LEFT, "B", 0, 1, 22) == 2 &&
			xuiStatusBarAddText(pBar, XUI_STATUSBAR_SECTION_LEFT, "C", 0, 1, 33) == 3 &&
			xuiStatusBarSetItemFlex(pBar, 1, 1) == XUI_OK &&
			xuiStatusBarSetItemFlex(pBar, 2, 2) == XUI_OK &&
			xuiStatusBarSetItemFlex(pBar, 3, 9) == XUI_OK, "set weighted cells with a fractional origin");
		tItem = xuiStatusBarGetItemRect(pBar, 1);
		tNext = xuiStatusBarGetItemRect(pBar, 2);
		tLast = xuiStatusBarGetItemRect(pBar, 3);
		printf("statusbar flex boundary: end=%d next=%d hit=%d\n",
			tItem.fX + tItem.fW, tNext.fX, xuiStatusBarGetItemAt(pBar, 88, 10));
		XUI_TEST_CHECK(tItem.fX == 68 && tItem.fW == 20 && tNext.fX == 88 && tNext.fW == 41 &&
			tLast.fX == 129 && tLast.fW == 180 &&
			xuiStatusBarGetItemAt(pBar, 87, 10) == 1 && xuiStatusBarGetItemAt(pBar, 88, 10) == 2 &&
			xuiStatusBarGetItemAt(pBar, 129, 10) == 3 && xuiStatusBarGetItemAt(pBar, 309, 10) == -1,
			"weighted cells share snapped edges and half-open hits");
		break;
	}
	case STATUSBAR_CAPTURE_TRANSFER:
		tItem = xuiStatusBarGetItemRect(pBar, 1);
		iX = tWorld.fX + tItem.fX + tItem.fW / 2;
		iY = tWorld.fY + tItem.fY + tItem.fH / 2;
		XUI_TEST_CHECK(__xuiStatusBarDispatchDown(pContext, iX, iY) == XUI_OK &&
			xuiStatusBarGetActiveIndex(pBar) == 1 && xuiGetPointerCapture(pContext) == pBar,
			"capture transfer starts with a pressed item");
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiSetPointerCapture(pContext, pRoot) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK, "transfer capture before queued up is dispatched");
		printf("statusbar stale up after capture transfer: selects=%d\n", tEvents.iSelectCount);
		XUI_TEST_CHECK(tEvents.iSelectCount == 0 && xuiStatusBarGetActiveIndex(pBar) == -1 &&
			xuiGetPointerCapture(pContext) == pRoot, "stale release neither selects nor releases new capture");
		XUI_TEST_CHECK(xuiReleasePointerCapture(pContext, pRoot) == XUI_OK &&
			__xuiStatusBarClickItem(pContext, pBar, 1) == XUI_OK && tEvents.iSelectCount == 1,
			"normal press can start again after capture transfer");
		break;
	case STATUSBAR_MOUSE_RELEASE_MISSING:
	case STATUSBAR_MOUSE_RELEASE_MISSING_RIGHT_HELD: {
		const uint32_t iButtons = iCase == STATUSBAR_MOUSE_RELEASE_MISSING ? 0u : XUI_POINTER_BUTTON_RIGHT;
		int iBefore = tEvents.iSelectCount;
		int iActiveAfterMove, bCapturedAfterMove;
		tItem = xuiStatusBarGetItemRect(pBar, 1);
		iX = tWorld.fX + tItem.fX + tItem.fW / 2;
		iY = tWorld.fY + tItem.fY + tItem.fH / 2;
		XUI_TEST_CHECK(__xuiStatusBarDispatchDown(pContext, iX, iY) == XUI_OK &&
			xuiStatusBarGetActiveIndex(pBar) == 1 && xuiGetPointerCapture(pContext) == pBar,
			"press before an undelivered mouse release");
		XUI_TEST_CHECK(__xuiStatusBarDispatchMove(pContext, iX, iY, iButtons) == XUI_OK,
			"move after an undelivered mouse release");
		iActiveAfterMove = xuiStatusBarGetActiveIndex(pBar);
		bCapturedAfterMove = xuiGetPointerCapture(pContext) == pBar;
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, iButtons) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK, "deliver stale release");
		printf("statusbar missing mouse release: buttons=%u active=%d captured=%d stale selections=%d\n",
			(unsigned)iButtons, iActiveAfterMove, bCapturedAfterMove, tEvents.iSelectCount - iBefore);
		XUI_TEST_CHECK(iActiveAfterMove == -1 && !bCapturedAfterMove &&
			tEvents.iSelectCount == iBefore, "missing release cancels press without activating even if up arrives late");
		XUI_TEST_CHECK(__xuiStatusBarDispatchDown(pContext, iX, iY) == XUI_OK &&
			__xuiStatusBarDispatchUp(pContext, iX, iY) == XUI_OK &&
			tEvents.iSelectCount == iBefore + 1 && tEvents.iLastIndex == 1,
			"fresh mouse click activates once after recovery");
		break;
	}
	case STATUSBAR_VISIBLE_UPDATE: {
		xui_statusbar_colors_t tColors;
		xui_rect_t tFill;
		uint32_t iFirstColor;
		XUI_TEST_CHECK(xuiStatusBarClear(pBar) == XUI_OK &&
			xuiStatusBarAddProgress(pBar, XUI_STATUSBAR_SECTION_LEFT, 0, 100, 25, 98) == 0 &&
			xuiStatusBarAddText(pBar, XUI_STATUSBAR_SECTION_RIGHT, "Ready", 72, 1, 1) == 1 &&
			xuiStatusBarGetColors(pBar, &tColors) == XUI_OK &&
			xuiTestSurfaceCreate(&tState, &pTarget, 520, 320, XUI_SURFACE_USAGE_TARGET) == XUI_OK &&
			__xuiStatusBarLayoutRender(pContext, pTarget) == XUI_OK, "render initial status and progress");
		pCache = xuiWidgetGetCacheSurface(pBar, xuiWidgetGetStateId(pBar));
		XUI_TEST_CHECK(pCache != NULL && strcmp(xuiTestSurfaceGetLastText(pCache), "Ready") == 0 &&
			xuiTestSurfaceGetLastTextColor(pCache) == tColors.iTextColor &&
			xuiTestSurfaceGetLastRectFillColorRect(pCache, tColors.iProgressFillColor).fW == 20,
			"initial render records normal label and 25 percent fill");
		XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 0) == XUI_OK &&
			__xuiStatusBarLayoutRender(pContext, pTarget) == XUI_OK, "render after disabling without a status change");
		pCache = xuiWidgetGetCacheSurface(pBar, xuiWidgetGetStateId(pBar));
		XUI_TEST_CHECK(pCache != NULL, "disabled status cache exists");
		iFirstColor = xuiTestSurfaceGetLastTextColor(pCache);
		XUI_TEST_CHECK((xuiWidgetGetDirtyFlags(pBar) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
			xuiStatusBarSetItemText(pBar, 1, "Busy") == XUI_OK, "update fixed-width status label after layout");
		uint32_t iTextDirty = xuiWidgetGetDirtyFlags(pBar);
		XUI_TEST_CHECK(xuiStatusBarSetProgress(pBar, 0, 75) == XUI_OK &&
			__xuiStatusBarLayoutRender(pContext, pTarget) == XUI_OK, "render changed status while ancestor is disabled");
		pCache = xuiWidgetGetCacheSurface(pBar, xuiWidgetGetStateId(pBar));
		XUI_TEST_CHECK(pCache != NULL, "updated status cache exists");
		tFill = xuiTestSurfaceGetLastRectFillColorRect(pCache, tColors.iProgressFillColor);
		printf("statusbar disabled label: color=%08x expected=%08x updated fill=%d text layout dirty=%d\n",
			(unsigned)iFirstColor, (unsigned)tColors.iDisabledTextColor, tFill.fW,
			(iTextDirty & XUI_WIDGET_DIRTY_LAYOUT) != 0u);
		XUI_TEST_CHECK(strcmp(xuiTestSurfaceGetLastText(pCache), "Busy") == 0 && tFill.fW == 60 &&
			iFirstColor == tColors.iDisabledTextColor &&
			xuiTestSurfaceGetLastTextColor(pCache) == tColors.iDisabledTextColor,
			"disabled label repaints without mutation, and updated label and progress remain visible");
		XUI_TEST_CHECK((iTextDirty & XUI_WIDGET_DIRTY_LAYOUT) == 0u,
			"fixed-width label invalidates paint without invalidating layout");
		XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 1) == XUI_OK &&
			__xuiStatusBarLayoutRender(pContext, pTarget) == XUI_OK, "render re-enabled status");
		pCache = xuiWidgetGetCacheSurface(pBar, xuiWidgetGetStateId(pBar));
		XUI_TEST_CHECK(pCache != NULL && xuiTestSurfaceGetLastTextColor(pCache) == tColors.iTextColor,
			"ancestor re-enable restores normal text paint without a status change");
		break;
	}
	case STATUSBAR_IGNORED_MEASURE: {
		xui_widget pChild = NULL;
		xui_event_t tEvent = {.iSize = sizeof(tEvent), .iType = XUI_EVENT_POINTER_MOVE,
			.fX = tWorld.fX + 10, .fY = tWorld.fY + 10};
		int iIgnored;
		int iRoot;
		XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pChild) == XUI_OK &&
			xuiWidgetAddChild(pBar, pChild) == XUI_OK && xuiSetFocusWidget(pContext, pBar) == XUI_OK &&
			xuiStatusBarSetContextMenu(pBar, NULL, NULL) == XUI_OK, "prepare events without a status command");
		xuiTestProxyResetTextCounters(&tState);
		tEvent.pTarget = pChild;
		XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK, "unowned descendant move");
		tEvent.pTarget = pBar;
		tEvent.iType = XUI_EVENT_POINTER_DOWN;
		tEvent.iButton = XUI_POINTER_BUTTON_RIGHT;
		XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK, "right down is not a press");
		tEvent.iType = XUI_EVENT_POINTER_UP;
		tEvent.iButton = XUI_POINTER_BUTTON_LEFT;
		XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK, "unowned left release");
		tEvent.iType = XUI_EVENT_CONTEXT_MENU;
		XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK, "context with no callback");
		tEvent.iType = XUI_EVENT_KEY_DOWN;
		tEvent.iKey = XUI_KEY_ESCAPE;
		XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK, "unhandled status key");
		iIgnored = xuiTestProxyGetTextMeasureCount(&tState);
		xuiTestProxyResetTextCounters(&tState);
		XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pBar, 0, &tNode) == XUI_OK && tNode.iId == 1 &&
			tNode.iColumnCount == 3, "status group uses the widget bounds and item count");
		iRoot = xuiTestProxyGetTextMeasureCount(&tState);
		printf("statusbar textMeasure: ignored events=%d group node=%d\n", iIgnored, iRoot);
		XUI_TEST_CHECK(iIgnored == 0 && iRoot == 0, "non-item paths skip natural-width measurement");
		break;
	}
	case STATUSBAR_HOST_SHORTCUTS: {
		const int arrKeys[] = {XUI_KEY_LEFT, XUI_KEY_RIGHT, XUI_KEY_HOME, XUI_KEY_END, XUI_KEY_ENTER, XUI_KEY_SPACE};
		const uint32_t arrModifiers[] = {XUI_MOD_CTRL, XUI_MOD_ALT, XUI_MOD_SUPER, XUI_MOD_SHIFT};
		const int iChordCount = (sizeof(arrKeys) / sizeof(*arrKeys)) * (sizeof(arrModifiers) / sizeof(*arrModifiers));
		int iHostCalls = 0;
		int iRouted = 0;
		int iUnchanged = 0;
		int iMeasures = 0;
		int iSelectBefore;
		XUI_TEST_CHECK(xuiSetFocusWidget(pContext, pBar) == XUI_OK, "focus statusbar before host shortcuts");
		for ( size_t i = 0; i < sizeof(arrKeys) / sizeof(*arrKeys); ++i ) {
			for ( size_t j = 0; j < sizeof(arrModifiers) / sizeof(*arrModifiers); ++j ) {
				int iHostBefore = iHostCalls;
				iSelectBefore = tEvents.iSelectCount;
				XUI_TEST_CHECK(xuiHotKeyRegister(pContext, pRoot, arrKeys[i], arrModifiers[j],
					__xuiStatusBarHostShortcut, &iHostCalls) == XUI_OK && xuiStatusBarSetHoverIndex(pBar, 2) == XUI_OK,
					"register host shortcut and target middle status item");
				xuiTestProxyResetTextCounters(&tState);
				XUI_TEST_CHECK(xuiInputKeyDownEx(pContext, arrKeys[i], arrModifiers[j], &iResult) == XUI_OK,
					"dispatch modified statusbar key");
				iRouted += iHostCalls == iHostBefore + 1 &&
					(iResult & (XUI_INPUT_RESULT_HOTKEY | XUI_INPUT_RESULT_CONSUMED)) ==
					(XUI_INPUT_RESULT_HOTKEY | XUI_INPUT_RESULT_CONSUMED);
				iUnchanged += xuiStatusBarGetHoverIndex(pBar) == 2 && tEvents.iSelectCount == iSelectBefore;
				iMeasures += xuiTestProxyGetTextMeasureCount(&tState);
			}
		}
		printf("statusbar modified keys: host=%d/%d status unchanged=%d/%d textMeasure=%d\n",
			iRouted, iChordCount, iUnchanged, iChordCount, iMeasures);
		iSelectBefore = tEvents.iSelectCount;
		XUI_TEST_CHECK(__xuiStatusBarKey(pContext, XUI_KEY_HOME) == XUI_OK && xuiStatusBarGetHoverIndex(pBar) == 1 &&
			__xuiStatusBarKey(pContext, XUI_KEY_RIGHT) == XUI_OK && xuiStatusBarGetHoverIndex(pBar) == 2 &&
			__xuiStatusBarKey(pContext, XUI_KEY_END) == XUI_OK && xuiStatusBarGetHoverIndex(pBar) == 0 &&
			__xuiStatusBarKey(pContext, XUI_KEY_LEFT) == XUI_OK && xuiStatusBarGetHoverIndex(pBar) == 2 &&
			__xuiStatusBarKey(pContext, XUI_KEY_ENTER) == XUI_OK && tEvents.iSelectCount == iSelectBefore + 1 &&
			__xuiStatusBarKey(pContext, XUI_KEY_SPACE) == XUI_OK && tEvents.iSelectCount == iSelectBefore + 2 &&
			tEvents.iLastIndex == 2 && tEvents.iLastValue == 20,
			"unmodified keys still rove and activate the visible item");
		XUI_TEST_CHECK(iRouted == iChordCount && iUnchanged == iChordCount && iMeasures == 0,
			"modified navigation and activation go to the host without changing or measuring status items");
		break;
	}
	}

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pTarget != NULL ) tState.tProxy.surfaceDestroy(&tState.tProxy, pTarget);
	if ( pFont != NULL ) tState.tProxy.fontDestroy(&tState.tProxy, pFont);
	return iFailed;
}

enum { STATUSBAR_MEASURE_NORMAL, STATUSBAR_MEASURE_FAILURE, STATUSBAR_MEASURE_REPLACE, STATUSBAR_MEASURE_DESTROY };

static struct {
	int (*onMeasure)(xui_proxy, const xui_text_item_t*, xui_vec2_t*);
	xui_widget pBar;
	int iMode;
	int iReplaceResult;
	bool bRetained;
} g_tStatusBarMeasureTest;

static int __xuiStatusBarTestMeasure(xui_proxy pProxy, const xui_text_item_t* pItem, xui_vec2_t* pSize)
{
	int iMode = g_tStatusBarMeasureTest.iMode;
	g_tStatusBarMeasureTest.iMode = STATUSBAR_MEASURE_NORMAL;
	if ( iMode == STATUSBAR_MEASURE_FAILURE ) return XUI_ERROR_UNSUPPORTED;
	if ( iMode == STATUSBAR_MEASURE_REPLACE ) {
		g_tStatusBarMeasureTest.iReplaceResult = xuiStatusBarSetItemText(g_tStatusBarMeasureTest.pBar, 0,
			"a much longer replacement made during proxy measurement");
		g_tStatusBarMeasureTest.bRetained = strcmp(pItem->sText, "replace me") == 0;
	} else if ( iMode == STATUSBAR_MEASURE_DESTROY ) {
		xuiWidgetDestroy(g_tStatusBarMeasureTest.pBar);
		g_tStatusBarMeasureTest.pBar = NULL;
		g_tStatusBarMeasureTest.bRetained = strcmp(pItem->sText, "destroy me") == 0;
	}
	return g_tStatusBarMeasureTest.onMeasure(pProxy, pItem, pSize);
}

static int __xuiStatusBarMeasurementTraversal(void)
{
	xui_test_proxy_state_t tState;
	const xui_context_desc_t tDesc = {.iSize=sizeof(tDesc), .iSystemFontPolicy=XUI_SYSTEM_FONT_DISABLED};
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pBar = NULL;
	xui_font pFont = NULL;
	xui_font pSecondFont = NULL;
	xui_statusbar_item_t arrItems[XUI_STATUSBAR_ITEM_CAPACITY] = {0};
	xui_accessible_node_t tNode = {.iSize=sizeof(tNode)};
	int iMeasured;
	int iFailed = 0;

	xuiTestProxyInit(&tState);
	g_tStatusBarMeasureTest.onMeasure = tState.tProxy.textMeasure;
	tState.tProxy.textMeasure = __xuiStatusBarTestMeasure;
	XUI_TEST_CHECK(xuiCreateEx(&tDesc, &pContext) == XUI_OK &&
		xuiSetProxy(pContext, &tState.tProxy) == XUI_OK &&
		xuiSetViewportSize(pContext, 2200, 100) == XUI_OK &&
		tState.tProxy.fontLoadMemory(&tState.tProxy, &pFont, "body", 4, 16,
			XUI_FONT_FORMAT_TTF) == XUI_OK &&
		xuiSetDefaultFont(pContext, pFont) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK &&
		xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiStatusBarCreate(pContext, &pBar, NULL) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pBar) == XUI_OK &&
		xuiWidgetSetRect(pBar, (xui_rect_t){0, 40, 2200, 28}) == XUI_OK, "measurement traversal setup");
	for ( int i = 0; i < XUI_STATUSBAR_ITEM_CAPACITY; ++i ) {
		arrItems[i].sText = "abcdef";
		arrItems[i].iType = XUI_STATUSBAR_ITEM_TEXT;
		arrItems[i].iSection = XUI_STATUSBAR_SECTION_LEFT;
		arrItems[i].iState = XUI_STATUSBAR_ITEM_ENABLED;
	}
	XUI_TEST_CHECK(xuiStatusBarSetItems(pBar, arrItems, XUI_STATUSBAR_ITEM_CAPACITY) == XUI_OK &&
		xuiWidgetGetAccessibleNodeCount(pBar) == 1 + XUI_STATUSBAR_ITEM_CAPACITY,
		"populate all automatic-width status bar items");
	xuiTestProxyResetTextCounters(&tState);
	for ( int i = 1; i <= XUI_STATUSBAR_ITEM_CAPACITY; ++i ) {
		XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pBar, i, &tNode) == XUI_OK &&
			tNode.tBounds.fW > 0 && tNode.tBounds.fX < 2200, "walk automatic-width status items");
	}
	iMeasured = xuiTestProxyGetTextMeasureCount(&tState);
	printf("StatusBar 32-node traversal: %d proxy measurements\n", iMeasured);
	XUI_TEST_CHECK(iMeasured == XUI_STATUSBAR_ITEM_CAPACITY, "one batch of text measurements for the whole traversal");
	xuiTestProxyResetTextCounters(&tState);
	for ( int i = 1; i <= XUI_STATUSBAR_ITEM_CAPACITY; ++i ) {
		XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pBar, i, &tNode) == XUI_OK, "repeat status item traversal");
	}
	printf("StatusBar warm 32-node traversal: %d proxy measurements\n",
		xuiTestProxyGetTextMeasureCount(&tState));
	XUI_TEST_CHECK(xuiTestProxyGetTextMeasureCount(&tState) == 0, "warm traversal performs no proxy measurements");
	{
		xui_rect_t tBefore = xuiStatusBarGetItemRect(pBar, 0);
		XUI_TEST_CHECK(xuiStatusBarSetItemText(pBar, 0, "longer status text") == XUI_OK &&
			xuiStatusBarGetItemRect(pBar, 0).fW > tBefore.fW &&
			xuiTestProxyGetTextMeasureCount(&tState) == XUI_STATUSBAR_ITEM_CAPACITY,
			"automatic-width text replacement invalidates the measurements");
	}
	xuiTestProxyResetTextCounters(&tState);
	XUI_TEST_CHECK(xuiInputDpi(pContext, 1.5f) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pBar, 1, &tNode) == XUI_OK &&
		xuiTestProxyGetTextMeasureCount(&tState) == XUI_STATUSBAR_ITEM_CAPACITY,
		"DPI change invalidates cached measurements");
	XUI_TEST_CHECK(tState.tProxy.fontLoadMemory(&tState.tProxy, &pSecondFont, "second", 6, 20,
		XUI_FONT_FORMAT_TTF) == XUI_OK, "alternate default status font");
	xuiTestProxyResetTextCounters(&tState);
	XUI_TEST_CHECK(xuiSetDefaultFont(pContext, NULL) == XUI_OK &&
		xuiStatusBarGetItemRect(pBar, 0).fW > 0 && xuiTestProxyGetTextMeasureCount(&tState) == 0,
		"missing font retains fallback geometry without invoking the proxy");
	XUI_TEST_CHECK(xuiSetDefaultFont(pContext, pSecondFont) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pBar, 1, &tNode) == XUI_OK &&
		xuiTestProxyGetTextMeasureCount(&tState) == XUI_STATUSBAR_ITEM_CAPACITY,
		"dynamic default font replacement invalidates cached measurements");
	XUI_TEST_CHECK(xuiStatusBarSetItemText(pBar, 0, "retry after temporary proxy measurement error") == XUI_OK,
		"rebuild after a transient measurement error");
	g_tStatusBarMeasureTest.iMode = STATUSBAR_MEASURE_FAILURE;
	XUI_TEST_CHECK(xuiStatusBarGetItemRect(pBar, 0).fW > 0, "transient failure still falls back to visible geometry");
	xuiTestProxyResetTextCounters(&tState);
	XUI_TEST_CHECK(xuiStatusBarGetItemRect(pBar, 0).fW > 0 &&
		xuiTestProxyGetTextMeasureCount(&tState) == XUI_STATUSBAR_ITEM_CAPACITY,
		"transient fallback is retried rather than cached");
	xuiTestProxyResetTextCounters(&tState);
	XUI_TEST_CHECK(xuiStatusBarGetItemRect(pBar, 0).fW > 0 && xuiTestProxyGetTextMeasureCount(&tState) == 0,
		"successful retry is cached");
	XUI_TEST_CHECK(xuiStatusBarSetItemText(pBar, 0, "replace me") == XUI_OK, "prepare reentrant replacement");
	g_tStatusBarMeasureTest.pBar = pBar;
	g_tStatusBarMeasureTest.iMode = STATUSBAR_MEASURE_REPLACE;
	g_tStatusBarMeasureTest.bRetained = false;
	XUI_TEST_CHECK(xuiStatusBarGetItemRect(pBar, 0).fW == 0 && g_tStatusBarMeasureTest.bRetained &&
		g_tStatusBarMeasureTest.iReplaceResult == XUI_OK &&
		xuiStatusBarGetItemRect(pBar, 0).fW > 120, "replacement retires text after the callback and discards stale widths");
	XUI_TEST_CHECK(xuiStatusBarSetItemText(pBar, 0, "destroy me") == XUI_OK, "prepare reentrant destruction");
	g_tStatusBarMeasureTest.iMode = STATUSBAR_MEASURE_DESTROY;
	g_tStatusBarMeasureTest.bRetained = false;
	XUI_TEST_CHECK(xuiStatusBarGetItemRect(pBar, 0).fW == 0 && g_tStatusBarMeasureTest.bRetained &&
		g_tStatusBarMeasureTest.pBar == NULL, "destruction during measurement does not publish stale geometry");

cleanup:
	g_tStatusBarMeasureTest.iMode = STATUSBAR_MEASURE_NORMAL;
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pFont != NULL ) tState.tProxy.fontDestroy(&tState.tProxy, pFont);
	if ( pSecondFont != NULL ) tState.tProxy.fontDestroy(&tState.tProxy, pSecondFont);
	return iFailed;
}

int main(void)
{
	int iFailed = __xuiStatusBarExisting();
	int i;
	for ( i = 0; i < STATUSBAR_CASE_COUNT; i++ ) iFailed |= __xuiStatusBarRegression(i);
	iFailed |= __xuiStatusBarMeasurementTraversal();
	if ( !iFailed ) printf("xui_statusbar_test passed\n");
	return iFailed;
}
