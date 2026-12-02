#include "xui.h"
#include "xui_test_proxy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_window_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_window_test_events_t {
	int iCloseCount;
	int bDestroyOnClose;
	int bObservedHidden;
	xui_widget* ppWindow;
} xui_window_test_events_t;

typedef struct xui_window_focus_events_t {
	int iFocusCount;
	int iBlurCount;
} xui_window_focus_events_t;

static int __xuiWindowNear(float fA, float fB)
{
	float fD;

	fD = fA - fB;
	if ( fD < 0.0f ) fD = -fD;
	return fD < 0.05f;
}

static int __xuiWindowDispatchMove(xui_context pContext, float fX, float fY, uint32_t iButtons)
{
	int iRet;

	iRet = xuiInputPointerMove(pContext, fX, fY, iButtons);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiWindowDispatchDown(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiWindowDispatchUp(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiWindowDispatchClick(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = __xuiWindowDispatchMove(pContext, fX, fY, 0);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiWindowDispatchDown(pContext, fX, fY);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiWindowDispatchUp(pContext, fX, fY);
}

static void __xuiWindowClosed(xui_widget pWidget, void* pUser)
{
	xui_window_test_events_t* pEvents;

	(void)pWidget;
	pEvents = (xui_window_test_events_t*)pUser;
	if ( pEvents != NULL ) {
		pEvents->iCloseCount++;
		pEvents->bObservedHidden = !xuiWindowIsOpen(pWidget) && !xuiWidgetGetEffectiveVisible(pWidget);
		if ( pEvents->bDestroyOnClose ) {
			xuiWidgetDestroy(pWidget);
			if ( pEvents->ppWindow != NULL ) *pEvents->ppWindow = NULL;
		}
	}
}

static int __xuiWindowChildFocusEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_window_focus_events_t* pEvents = (xui_window_focus_events_t*)pUser;

	if ( pWidget == NULL || pEvent == NULL || pEvents == NULL || pEvent->pTarget != pWidget ) {
		return XUI_OK;
	}
	if ( pEvent->iType == XUI_EVENT_FOCUS ) pEvents->iFocusCount++;
	else if ( pEvent->iType == XUI_EVENT_BLUR ) pEvents->iBlurCount++;
	return XUI_OK;
}

static int __xuiWindowAddFixedChild(xui_context pContext, xui_widget pWindow)
{
	xui_widget pChild;
	int iRet;

	iRet = xuiWidgetCreate(pContext, &pChild);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiWidgetSetSizeMode(pChild, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	(void)xuiWidgetSetPreferredSize(pChild, (xui_vec2_t){0.0f, 28.0f});
	(void)xuiWidgetSetAlign(pChild, XUI_ALIGN_STRETCH, XUI_ALIGN_START);
	iRet = xuiWindowAddChild(pWindow, pChild);
	if ( iRet != XUI_OK ) {
		xuiWidgetDestroy(pChild);
		return iRet;
	}
	return xuiWidgetGetParent(pChild) == xuiWindowGetClientWidget(pWindow) ? XUI_OK : XUI_ERROR;
}

static int __xuiWindowExistingTests(void)
{
	xui_test_proxy_state_t tState;
	xui_window_test_events_t tEvents;
	xui_window_focus_events_t tFocusEvents;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pInvalidWindow;
	xui_widget pMain;
	xui_widget pTop;
	xui_widget pCollapsed;
	xui_widget pFrameless;
	xui_widget pOrderWindow;
	xui_widget pDestroyWindow;
	xui_widget pOrderClient;
	xui_widget pOrderContent;
	xui_widget pOrderFooter;
	xui_widget pFocusChild;
	xui_widget pDragAdorner;
	xui_surface pTarget;
	xui_surface pCache;
	xui_font pFont;
	xui_window_desc_t tDesc;
	xui_event_t tEvent;
	xui_rect_t tRect;
	xui_rect_t tWorld;
	xui_rect_t tButton;
	xui_rect_t tContentRect;
	xui_rect_t tFooterRect;
	xui_rect_t tIconBefore;
	xui_rect_t tIconAfter;
	float fTitleBarHeight;
	float fBorderWidth;
	float fResizeGrip;
	float fButtonSize;
	float fMinWidth;
	float fMinHeight;
	float fIconSize;
	char sLongTitle[XUI_WINDOW_TITLE_CAPACITY + 4];
	int iLayerMain;
	int iZMain;
	int iLayerTop;
	int iZTop;
	int iFailed;
	int iChangeBefore;
	int iCloseBefore;
	int iRet;

	memset(&tEvents, 0, sizeof(tEvents));
	memset(&tFocusEvents, 0, sizeof(tFocusEvents));
	pContext = NULL;
	pRoot = NULL;
	pInvalidWindow = NULL;
	pMain = NULL;
	pTop = NULL;
	pCollapsed = NULL;
	pFrameless = NULL;
	pOrderWindow = NULL;
	pDestroyWindow = NULL;
	pOrderClient = NULL;
	pOrderContent = NULL;
	pOrderFooter = NULL;
	pFocusChild = NULL;
	pDragAdorner = NULL;
	pTarget = NULL;
	pCache = NULL;
	pFont = NULL;
	iFailed = 0;
	xuiTestProxyInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiSetProxy(pContext, &tState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 640.0f, 420.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");
	iRet = tState.tProxy.fontLoadMemory(&tState.tProxy, &pFont, "body", 4, 14.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "font default");
	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	(void)xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 640.0f, 420.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");

	pInvalidWindow = pRoot;
	iRet = xuiWindowCreate(NULL, &pInvalidWindow, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalidWindow == NULL,
		"invalid context clears create output");
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.fTitleBarHeight = NAN;
	pInvalidWindow = pRoot;
	iRet = xuiWindowCreate(pContext, &pInvalidWindow, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalidWindow == NULL,
		"invalid descriptor clears create output");
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.tIconSrc.fX = NAN;
	pInvalidWindow = pRoot;
	iRet = xuiWindowCreate(pContext, &pInvalidWindow, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalidWindow == NULL,
		"descriptor rejects NaN icon source");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sTitle = "Main Window";
	tDesc.pFont = pFont;
	iRet = xuiWindowCreate(pContext, &pMain, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pMain != NULL, "main create");
	(void)xuiWidgetSetRect(pMain, (xui_rect_t){80.0f, 70.0f, 260.0f, 180.0f});
	iRet = xuiWindowSetClose(pMain, __xuiWindowClosed, &tEvents);
	XUI_TEST_CHECK(iRet == XUI_OK, "close callback");
	memset(sLongTitle, 'a', sizeof(sLongTitle));
	memcpy(sLongTitle + XUI_WINDOW_TITLE_CAPACITY - 2, "\xE4\xB8\xAD", 4);
	iRet = xuiWindowSetTitle(pMain, sLongTitle);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strlen(xuiWindowGetTitle(pMain)) == XUI_WINDOW_TITLE_CAPACITY - 2u &&
		xuiWindowGetTitle(pMain)[XUI_WINDOW_TITLE_CAPACITY - 2] == '\0',
		"title truncation preserves UTF-8 boundary");
	memset(sLongTitle, 'a', XUI_WINDOW_TITLE_CAPACITY - 2u);
	memcpy(sLongTitle + XUI_WINDOW_TITLE_CAPACITY - 2u, "e\xCC\x81", 4u);
	iRet = xuiWindowSetTitle(pMain, sLongTitle);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strlen(xuiWindowGetTitle(pMain)) == XUI_WINDOW_TITLE_CAPACITY - 2u,
		"title truncation preserves grapheme boundary");
	iRet = xuiWindowSetTitle(pMain, "Main Window");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore title after UTF-8 truncation");
	iRet = xuiWidgetSetEnabled(pMain, 0);
	if ( iRet == XUI_OK ) iRet = xuiWindowSetOpen(pMain, 0);
	if ( iRet == XUI_OK ) iRet = xuiWindowSetOpen(pMain, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWidgetGetEnabled(pMain) &&
		!xuiWindowIsActive(pMain), "reopening preserves disabled state");
	iRet = xuiWidgetSetEnabled(pMain, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore main enabled state");
	iRet = xuiWindowBringToFront(pMain);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pMain, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWindowIsActive(pMain) &&
		xuiWindowGetActive(pContext) != pMain &&
		xuiWindowBringToFront(pMain) == XUI_ERROR_INVALID_STATE,
		"disabled window leaves active state");
	iRet = xuiWidgetSetEnabled(pMain, 1);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore enabled state after active-state test");
	iRet = __xuiWindowAddFixedChild(pContext, pMain);
	XUI_TEST_CHECK(iRet == XUI_OK, "add child to client");
	iRet = xuiWidgetCreate(pContext, &pFocusChild);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pFocusChild, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPreferredSize(pFocusChild, (xui_vec2_t){0.0f, 28.0f});
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pFocusChild, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pFocusChild, XUI_EVENT_FOCUS,
		__xuiWindowChildFocusEvent, &tFocusEvents);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pFocusChild, XUI_EVENT_BLUR,
		__xuiWindowChildFocusEvent, &tFocusEvents);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pMain, pFocusChild);
	XUI_TEST_CHECK(iRet == XUI_OK, "add focus child to client");
	iRet = xuiSetFocusWidget(pContext, pFocusChild);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) == pFocusChild &&
		tFocusEvents.iFocusCount == 1 && tFocusEvents.iBlurCount == 0,
		"window forwards descendant focus events");
	iRet = xuiWindowBringToFront(pMain);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) == pFocusChild &&
		tFocusEvents.iFocusCount == 1 && tFocusEvents.iBlurCount == 0,
		"window activation preserves descendant focus");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sTitle = "Top Most";
	tDesc.pFont = pFont;
	tDesc.bTopMost = 1;
	iRet = xuiWindowCreate(pContext, &pTop, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTop != NULL, "top create");
	(void)xuiWidgetSetRect(pTop, (xui_rect_t){220.0f, 110.0f, 220.0f, 150.0f});

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sTitle = "Collapsed";
	tDesc.pFont = pFont;
	tDesc.bCollapsed = 1;
	iRet = xuiWindowCreate(pContext, &pCollapsed, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pCollapsed != NULL, "collapsed create");
	(void)xuiWidgetSetRect(pCollapsed, (xui_rect_t){70.0f, 280.0f, 240.0f, 64.0f});

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sTitle = "Frameless";
	tDesc.pFont = pFont;
	tDesc.bNoTitleBar = 1;
	tDesc.bDragAnywhere = 1;
	tDesc.bHideCollapse = 1;
	tDesc.bHideMaximize = 1;
	tDesc.bHideClose = 1;
	iRet = xuiWindowCreate(pContext, &pFrameless, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pFrameless != NULL, "frameless create");
	(void)xuiWidgetSetRect(pFrameless, (xui_rect_t){390.0f, 275.0f, 160.0f, 96.0f});

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 640, 420, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");

	iRet = xuiWindowGetChrome(pMain, &fTitleBarHeight, &fBorderWidth, &fResizeGrip, &fButtonSize);
	XUI_TEST_CHECK(iRet == XUI_OK, "chrome get before invalid set");
	iRet = xuiWindowSetChrome(pMain, NAN, fBorderWidth, fResizeGrip, fButtonSize);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "chrome rejects NaN");
	iRet = xuiWindowSetChrome(pMain, fTitleBarHeight, fBorderWidth, INFINITY, fButtonSize);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "chrome rejects infinity");
	{
		float fTitleAfter;
		float fBorderAfter;
		float fGripAfter;
		float fButtonAfter;
		iRet = xuiWindowGetChrome(pMain, &fTitleAfter, &fBorderAfter, &fGripAfter, &fButtonAfter);
		XUI_TEST_CHECK(iRet == XUI_OK && fTitleAfter == fTitleBarHeight && fBorderAfter == fBorderWidth &&
			fGripAfter == fResizeGrip && fButtonAfter == fButtonSize, "invalid chrome preserves state");
	}

	fIconSize = xuiWindowGetIconSize(pMain);
	iRet = xuiWindowSetIconSize(pMain, NAN);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiWindowGetIconSize(pMain) == fIconSize,
		"icon size rejects NaN without mutation");
	iRet = xuiWindowSetIconSize(pMain, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiWindowGetIconSize(pMain) == fIconSize,
		"icon size rejects infinity without mutation");

	iRet = xuiWindowGetMinSize(pMain, &fMinWidth, &fMinHeight);
	XUI_TEST_CHECK(iRet == XUI_OK, "minimum size get before invalid set");
	iRet = xuiWindowSetMinSize(pMain, NAN, fMinHeight);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "minimum size rejects NaN");
	iRet = xuiWindowSetMinSize(pMain, fMinWidth, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "minimum size rejects infinity");
	{
		float fWidthAfter;
		float fHeightAfter;
		iRet = xuiWindowGetMinSize(pMain, &fWidthAfter, &fHeightAfter);
		XUI_TEST_CHECK(iRet == XUI_OK && fWidthAfter == fMinWidth && fHeightAfter == fMinHeight,
			"invalid minimum size preserves state");
	}

	iRet = xuiWindowSetIcon(pMain, pTarget, (xui_rect_t){1, 2, 16, 16});
	XUI_TEST_CHECK(iRet == XUI_OK, "valid icon source set");
	tIconBefore = xuiWindowGetIconSource(pMain);
	iRet = xuiWindowSetIcon(pMain, pTarget, (xui_rect_t){1, 2, -1, 16});
	tIconAfter = xuiWindowGetIconSource(pMain);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		memcmp(&tIconBefore, &tIconAfter, sizeof(tIconBefore)) == 0,
		"invalid icon source preserves state");
	iRet = xuiWindowSetIcon(pMain, pTarget, (xui_rect_t){NAN, 2, 16, 16});
	tIconAfter = xuiWindowGetIconSource(pMain);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		memcmp(&tIconBefore, &tIconAfter, sizeof(tIconBefore)) == 0,
		"NaN icon source preserves state");

	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare");
	pCache = xuiWidgetGetCacheSurface(pMain, xuiWidgetGetStateId(pMain));
	XUI_TEST_CHECK(pCache != NULL, "window cache surface");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetDrawCount(pCache) == 0,
		"unchanged borrowed window icon reuses cache");
	iRet = tState.tProxy.surfaceUpdateRGBA(&tState.tProxy, pTarget,
		(xui_rect_i_t){0, 0, 1, 1}, NULL, 0);
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetDrawCount(pCache) > 0,
		"borrowed window icon generation rebuilds cache");

	XUI_TEST_CHECK(xuiWindowGetClientWidget(pMain) != NULL, "client widget");
	XUI_TEST_CHECK(xuiWindowGetCloseButtonWidget(pMain) != NULL, "close button");
	XUI_TEST_CHECK(strcmp(xuiWindowGetTitle(pMain), "Main Window") == 0, "title getter");
	XUI_TEST_CHECK(xuiWidgetGetParent(pMain) == xuiOverlayRoot(pContext), "overlay parent");
	iRet = xuiWidgetGetLayer(pMain, &iLayerMain, &iZMain);
	XUI_TEST_CHECK(iRet == XUI_OK, "main layer get");
	iRet = xuiWidgetGetLayer(pTop, &iLayerTop, &iZTop);
	XUI_TEST_CHECK(iRet == XUI_OK, "top layer get");
	XUI_TEST_CHECK(iLayerMain == XUI_LAYER_FLOATING && iLayerTop == XUI_LAYER_FLOATING && iZTop > iZMain, "floating z groups");
	iRet = xuiWidgetGetLayer(xuiWindowGetClientWidget(pMain), &iLayerTop, &iZTop);
	XUI_TEST_CHECK(iRet == XUI_OK && iLayerTop == iLayerMain && iZTop == iZMain, "client follows window layer");
	XUI_TEST_CHECK(xuiWindowIsTopMost(pTop) && xuiWindowGetActive(pContext) == pFrameless, "active latest");
	XUI_TEST_CHECK(xuiWindowIsCollapsed(pCollapsed) && !xuiWidgetGetVisible(xuiWindowGetClientWidget(pCollapsed)), "collapsed hides client");
	XUI_TEST_CHECK(xuiWindowGetState(pTop) & XUI_WINDOW_STATE_TOPMOST, "state topmost");
	{
		xui_widget pMainClient = xuiWindowGetClientWidget(pMain);
		xui_widget pMainCollapse = xuiWindowGetCollapseButtonWidget(pMain);
		xui_widget pMainMaximize = xuiWindowGetMaximizeButtonWidget(pMain);
		xui_widget pMainClose = xuiWindowGetCloseButtonWidget(pMain);
		xui_widget pOldActiveClose = xuiWindowGetCloseButtonWidget(pFrameless);
		const uint32_t iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
		uint32_t iBackground;
		uint32_t iClient;
		uint32_t iTitleBar;
		uint32_t iTitleText;
		uint32_t iBorder;
		uint32_t iButtonNormal;
		uint32_t iButtonHover;
		uint32_t iButtonActive;
		uint32_t iInactiveTitleBar;
		uint32_t iInactiveTitleText;
		uint32_t iActiveBorder;
		uint32_t iCloseHover;
		uint32_t iCloseActive;

		xuiWidgetClearDirty(pMainClose, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pOldActiveClose, XUI_WIDGET_DIRTY_ALL);
		iRet = xuiWindowBringToFront(pMain);
		XUI_TEST_CHECK(iRet == XUI_OK &&
			(xuiWidgetGetDirtyFlags(pMainClose) & iPaintDirty) == iPaintDirty &&
			(xuiWidgetGetDirtyFlags(pOldActiveClose) & iPaintDirty) == iPaintDirty,
			"activation refreshes new and previous caption button caches");
		xuiWidgetClearDirty(pMainClose, XUI_WIDGET_DIRTY_ALL);
		iRet = xuiWindowBringToFront(pMain);
		XUI_TEST_CHECK(iRet == XUI_OK &&
			(xuiWidgetGetDirtyFlags(pMainClose) & iPaintDirty) == 0u,
			"repeated activation keeps caption button cache clean");

		iRet = xuiWindowGetColors(pMain, &iBackground, &iClient, &iTitleBar,
			&iTitleText, &iBorder, &iButtonNormal, &iButtonHover, &iButtonActive);
		if ( iRet == XUI_OK ) iRet = xuiWindowGetStateColors(pMain,
			&iInactiveTitleBar, &iInactiveTitleText, &iActiveBorder,
			&iCloseHover, &iCloseActive);
		XUI_TEST_CHECK(iRet == XUI_OK, "window colors snapshot");
		xuiWidgetClearDirty(pMain, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainClient, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainCollapse, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainMaximize, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainClose, XUI_WIDGET_DIRTY_ALL);
		iRet = xuiWindowSetColors(pMain, iBackground ^ 0x00000100u, iClient,
			iTitleBar, iTitleText, iBorder, iButtonNormal, iButtonHover, iButtonActive);
		XUI_TEST_CHECK(iRet == XUI_OK &&
			(xuiWidgetGetDirtyFlags(pMain) & iPaintDirty) == iPaintDirty &&
			(xuiWidgetGetDirtyFlags(pMainClient) & iPaintDirty) == iPaintDirty &&
			(xuiWidgetGetDirtyFlags(pMainCollapse) & iPaintDirty) == iPaintDirty &&
			(xuiWidgetGetDirtyFlags(pMainMaximize) & iPaintDirty) == iPaintDirty &&
			(xuiWidgetGetDirtyFlags(pMainClose) & iPaintDirty) == iPaintDirty,
			"base colors refresh frame, client, and caption button caches");
		xuiWidgetClearDirty(pMain, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainClient, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainCollapse, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainMaximize, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainClose, XUI_WIDGET_DIRTY_ALL);
		iRet = xuiWindowSetColors(pMain, iBackground ^ 0x00000100u, iClient,
			iTitleBar, iTitleText, iBorder, iButtonNormal, iButtonHover, iButtonActive);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetDirtyFlags(pMain) == 0u &&
			xuiWidgetGetDirtyFlags(pMainClient) == 0u &&
			xuiWidgetGetDirtyFlags(pMainCollapse) == 0u &&
			xuiWidgetGetDirtyFlags(pMainMaximize) == 0u &&
			xuiWidgetGetDirtyFlags(pMainClose) == 0u,
			"repeated base colors keep independent caches clean");
		iRet = xuiWindowSetColors(pMain, iBackground, iClient, iTitleBar,
			iTitleText, iBorder, iButtonNormal, iButtonHover, iButtonActive);
		XUI_TEST_CHECK(iRet == XUI_OK, "restore window base colors");
		xuiWidgetClearDirty(pMain, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainClient, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainCollapse, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainMaximize, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainClose, XUI_WIDGET_DIRTY_ALL);
		iRet = xuiWindowSetStateColors(pMain, iInactiveTitleBar,
			iInactiveTitleText, iActiveBorder, iCloseHover ^ 0x00000100u,
			iCloseActive);
		XUI_TEST_CHECK(iRet == XUI_OK &&
			(xuiWidgetGetDirtyFlags(pMain) & iPaintDirty) == iPaintDirty &&
			xuiWidgetGetDirtyFlags(pMainClient) == 0u &&
			(xuiWidgetGetDirtyFlags(pMainCollapse) & iPaintDirty) == iPaintDirty &&
			(xuiWidgetGetDirtyFlags(pMainMaximize) & iPaintDirty) == iPaintDirty &&
			(xuiWidgetGetDirtyFlags(pMainClose) & iPaintDirty) == iPaintDirty,
			"state colors refresh frame and caption button caches only");
		xuiWidgetClearDirty(pMain, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainClient, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainCollapse, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainMaximize, XUI_WIDGET_DIRTY_ALL);
		xuiWidgetClearDirty(pMainClose, XUI_WIDGET_DIRTY_ALL);
		iRet = xuiWindowSetStateColors(pMain, iInactiveTitleBar,
			iInactiveTitleText, iActiveBorder, iCloseHover ^ 0x00000100u,
			iCloseActive);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetDirtyFlags(pMain) == 0u &&
			xuiWidgetGetDirtyFlags(pMainClient) == 0u &&
			xuiWidgetGetDirtyFlags(pMainCollapse) == 0u &&
			xuiWidgetGetDirtyFlags(pMainMaximize) == 0u &&
			xuiWidgetGetDirtyFlags(pMainClose) == 0u,
			"repeated state colors keep independent caches clean");
		iRet = xuiWindowSetStateColors(pMain, iInactiveTitleBar,
			iInactiveTitleText, iActiveBorder, iCloseHover, iCloseActive);
		XUI_TEST_CHECK(iRet == XUI_OK, "restore window state colors");
	}
	tRect = xuiWidgetGetRect(pMain);
	iRet = xuiWindowSetMaximized(pMain, 1);
	if ( iRet == XUI_OK ) iRet = xuiInputViewport(pContext, 700, 460);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	tWorld = xuiWidgetGetRect(pMain);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiWindowNear(tWorld.fW, 700.0f) &&
		__xuiWindowNear(tWorld.fH, 460.0f), "maximized window follows viewport growth");
	iRet = xuiInputViewport(pContext, 640, 420);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiWindowSetMaximized(pMain, 0);
	tWorld = xuiWidgetGetRect(pMain);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiWindowNear(tWorld.fX, tRect.fX) &&
		__xuiWindowNear(tWorld.fY, tRect.fY) && __xuiWindowNear(tWorld.fW, tRect.fW) &&
		__xuiWindowNear(tWorld.fH, tRect.fH), "viewport resize preserves maximize restore rect");

	/* Window Z changes must not affect Column order when only one child resyncs. */
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sTitle = "Layout Order";
	tDesc.pFont = pFont;
	tDesc.bClosed = 1;
	iRet = xuiWindowCreate(pContext, &pOrderWindow, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pOrderWindow != NULL, "layout order window create");
	(void)xuiWidgetSetRect(pOrderWindow, (xui_rect_t){360.0f, 40.0f, 220.0f, 180.0f});
	pOrderClient = xuiWindowGetClientWidget(pOrderWindow);
	XUI_TEST_CHECK(pOrderClient != NULL, "layout order client");
	iRet = xuiWidgetSetLayoutType(pOrderClient, XUI_LAYOUT_COLUMN);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order column");
	iRet = xuiWidgetSetGap(pOrderClient, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order gap");
	iRet = xuiWidgetCreate(pContext, &pOrderContent);
	XUI_TEST_CHECK(iRet == XUI_OK && pOrderContent != NULL, "layout order content create");
	iRet = xuiWidgetSetSizeMode(pOrderContent, XUI_SIZE_FILL, XUI_SIZE_FILL);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order content fill");
	iRet = xuiWidgetCreate(pContext, &pOrderFooter);
	XUI_TEST_CHECK(iRet == XUI_OK && pOrderFooter != NULL, "layout order footer create");
	iRet = xuiWidgetSetSizeMode(pOrderFooter, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order footer mode");
	iRet = xuiWidgetSetPreferredSize(pOrderFooter, (xui_vec2_t){0.0f, 32.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order footer preferred");
	iRet = xuiWidgetSetMinSize(pOrderFooter, (xui_vec2_t){0.0f, 32.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order footer minimum");
	iRet = xuiWindowAddChild(pOrderWindow, pOrderContent);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order add content");
	iRet = xuiWindowAddChild(pOrderWindow, pOrderFooter);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order add footer");
	iRet = xuiWindowSetOpen(pOrderWindow, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order open");
	iRet = xuiWindowBringToFront(pOrderWindow);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order bring front");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order initial layout");
	tContentRect = xuiWidgetGetRect(pOrderContent);
	tFooterRect = xuiWidgetGetRect(pOrderFooter);
	XUI_TEST_CHECK(tContentRect.fY < tFooterRect.fY && tFooterRect.fH >= 32.0f, "layout order initial child order");
	iRet = xuiWindowSetTopMost(pOrderWindow, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order topmost");
	/* This mirrors SplitLayout drag: only the fill child requests a layout sync. */
	iRet = xuiWidgetSetPreferredSize(pOrderContent, (xui_vec2_t){0.0f, 1.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order content relayout");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout order relayout");
	tContentRect = xuiWidgetGetRect(pOrderContent);
	tFooterRect = xuiWidgetGetRect(pOrderFooter);
	XUI_TEST_CHECK(tContentRect.fY < tFooterRect.fY && tFooterRect.fH >= 32.0f,
		"window Z changed Column child order");

	tWorld = xuiWidgetGetWorldRect(pMain);
	iRet = __xuiWindowDispatchDown(pContext, tWorld.fX + 60.0f, tWorld.fY + 15.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "cancel drag down");
	iRet = __xuiWindowDispatchMove(pContext, tWorld.fX + 75.0f, tWorld.fY + 30.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "cancel drag move");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	tRect = xuiWidgetGetRect(pMain);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		__xuiWindowNear(tRect.fX, 80.0f) && __xuiWindowNear(tRect.fY, 70.0f), "escape cancels deferred drag");
	(void)xuiInputPointerUp(pContext, tWorld.fX + 75.0f, tWorld.fY + 30.0f, XUI_POINTER_BUTTON_LEFT, 0);
	(void)xuiDispatchPendingEvents(pContext);

	tWorld = xuiWidgetGetWorldRect(pMain);
	iRet = __xuiWindowDispatchDown(pContext, tWorld.fX + 60.0f, tWorld.fY + 15.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag down");
	iRet = __xuiWindowDispatchMove(pContext, tWorld.fX + 90.0f, tWorld.fY + 35.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag move");
	tRect = xuiWidgetGetRect(pMain);
	XUI_TEST_CHECK(__xuiWindowNear(tRect.fX, 80.0f) && __xuiWindowNear(tRect.fY, 70.0f), "drag move remains deferred");
	pDragAdorner = xuiOverlayTop(pContext);
	XUI_TEST_CHECK(pDragAdorner != NULL && pDragAdorner != pMain &&
		xuiOverlayGetOwner(pDragAdorner) == pMain &&
		xuiWidgetGetFlowMode(pDragAdorner) == XUI_FLOW_ABSOLUTE,
		"drag adorner is an absolute overlay");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout moving drag adorner");
	tRect = xuiWidgetGetWorldRect(pDragAdorner);
	XUI_TEST_CHECK(tRect.fX > 100.0f && tRect.fY > 80.0f,
		"drag adorner follows the deferred window position");
	iRet = __xuiWindowDispatchUp(pContext, tWorld.fX + 90.0f, tWorld.fY + 35.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag up");
	tRect = xuiWidgetGetRect(pMain);
	XUI_TEST_CHECK(__xuiWindowNear(tRect.fX, 110.0f) && __xuiWindowNear(tRect.fY, 90.0f), "drag updates rect");
	XUI_TEST_CHECK(xuiWindowGetActive(pContext) == pMain && xuiWindowIsActive(pMain), "drag activates");
	iRet = xuiWidgetGetLayer(pMain, &iLayerMain, &iZMain);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag layer get");
	iRet = xuiWidgetGetLayer(xuiWindowGetClientWidget(pMain), &iLayerTop, &iZTop);
	XUI_TEST_CHECK(iRet == XUI_OK && iLayerTop == iLayerMain && iZTop == iZMain, "client follows raised window layer");

	/* A second touch must not steal, move, or release the owning drag. */
	tWorld = xuiWidgetGetWorldRect(pMain);
	tRect = xuiWidgetGetRect(pMain);
	iRet = xuiInputPointerDownEx(pContext, 101u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 60.0f), (int)(tWorld.fY + 15.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 101u, XUI_POINTER_TYPE_TOUCH) == pMain,
		"first touch owns window drag");
	iRet = xuiInputPointerDownEx(pContext, 102u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 90.0f), (int)(tWorld.fY + 15.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 102u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 150.0f), (int)(tWorld.fY + 45.0f), XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 102u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 150.0f), (int)(tWorld.fY + 45.0f), XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 101u, XUI_POINTER_TYPE_TOUCH) == pMain &&
		xuiGetPointerCaptureEx(pContext, 102u, XUI_POINTER_TYPE_TOUCH) == NULL &&
		__xuiWindowNear(xuiWidgetGetRect(pMain).fX, tRect.fX),
		"second touch cannot steal window drag");
	iRet = xuiInputPointerMoveEx(pContext, 101u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 80.0f), (int)(tWorld.fY + 25.0f), XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 101u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 80.0f), (int)(tWorld.fY + 25.0f), XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		__xuiWindowNear(xuiWidgetGetRect(pMain).fX, tRect.fX + 20.0f) &&
		__xuiWindowNear(xuiWidgetGetRect(pMain).fY, tRect.fY + 10.0f),
		"owning touch commits window drag");

	/* Runtime interaction changes cancel a stale preview and release its owner. */
	tWorld = xuiWidgetGetWorldRect(pMain);
	tRect = xuiWidgetGetRect(pMain);
	iRet = __xuiWindowDispatchDown(pContext, tWorld.fX + 60.0f, tWorld.fY + 15.0f);
	if ( iRet == XUI_OK ) iRet = __xuiWindowDispatchMove(pContext,
		tWorld.fX + 90.0f, tWorld.fY + 35.0f, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiWindowSetMovable(pMain, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		(xuiWindowGetState(pMain) & XUI_WINDOW_STATE_DRAGGING) == 0u &&
		__xuiWindowNear(xuiWidgetGetRect(pMain).fX, tRect.fX) &&
		__xuiWindowNear(xuiWidgetGetRect(pMain).fY, tRect.fY),
		"disabling movement cancels deferred drag");
	(void)__xuiWindowDispatchUp(pContext, tWorld.fX + 90.0f, tWorld.fY + 35.0f);
	iRet = xuiWindowSetMovable(pMain, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore movable state");

	/* A click without movement is not a geometry change. */
	tWorld = xuiWidgetGetWorldRect(pMain);
	iChangeBefore = xuiWindowGetChangeCount(pMain);
	iRet = __xuiWindowDispatchDown(pContext, tWorld.fX + 100.0f, tWorld.fY + 15.0f);
	if ( iRet == XUI_OK ) iRet = __xuiWindowDispatchUp(pContext,
		tWorld.fX + 100.0f, tWorld.fY + 15.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWindowGetChangeCount(pMain) == iChangeBefore,
		"no-op drag does not increment change count");

	iRet = xuiWindowSetOpen(pTop, 0);
	if ( iRet == XUI_OK ) iRet = xuiWindowSetOpen(pOrderWindow, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "close overlapping top-most windows before resize");
	tWorld = xuiWidgetGetWorldRect(pMain);
	/* Keep the resize probe outside the overlapping top-most window. */
	iRet = __xuiWindowDispatchDown(pContext, tWorld.fX + tWorld.fW - 2.0f, tWorld.fY + 15.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "resize down");
	iRet = __xuiWindowDispatchMove(pContext, tWorld.fX + tWorld.fW + 42.0f, tWorld.fY + 15.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "resize move");
	tRect = xuiWidgetGetRect(pMain);
	XUI_TEST_CHECK(__xuiWindowNear(tRect.fW, 260.0f), "resize move remains deferred");
	pDragAdorner = xuiOverlayTop(pContext);
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiOverlayGetOwner(pDragAdorner) == pMain,
		"layout resizing drag adorner");
	tRect = xuiWidgetGetWorldRect(pDragAdorner);
	XUI_TEST_CHECK(tRect.fX > 100.0f && tRect.fY > 80.0f && tRect.fW > 295.0f,
		"resize adorner keeps position while following size");
	iRet = __xuiWindowDispatchUp(pContext, tWorld.fX + tWorld.fW + 42.0f, tWorld.fY + 15.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "resize up");
	tRect = xuiWidgetGetRect(pMain);
	XUI_TEST_CHECK(tRect.fW > 295.0f, "resize updates width");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout after deferred resize");

	tWorld = xuiWidgetGetWorldRect(pMain);
	tButton = xuiWindowGetCollapseButtonRect(pMain);
	iRet = __xuiWindowDispatchClick(pContext, tWorld.fX + tButton.fX + tButton.fW * 0.5f, tWorld.fY + tButton.fY + tButton.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWindowIsCollapsed(pMain), "collapse button");
	iRet = __xuiWindowDispatchClick(pContext, tWorld.fX + tButton.fX + tButton.fW * 0.5f, tWorld.fY + tButton.fY + tButton.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWindowIsCollapsed(pMain), "expand button");

	iRet = xuiWindowSetMaximized(pMain, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWindowIsMaximized(pMain), "maximize set");
	tRect = xuiWidgetGetRect(pMain);
	XUI_TEST_CHECK(tRect.fW >= 639.0f && tRect.fH >= 419.0f, "maximized rect");
	iRet = xuiWindowSetMaximized(pMain, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWindowIsMaximized(pMain), "restore set");

	/* A maximized window still treats its title bar as a double-click target. */
	tRect = xuiWidgetGetRect(pMain);
	tWorld = xuiWidgetGetWorldRect(pMain);
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_POINTER_DOUBLE_CLICK;
	tEvent.pTarget = pMain;
	tEvent.fX = tWorld.fX + 100.0f;
	tEvent.fY = tWorld.fY + 15.0f;
	tEvent.iButton = XUI_POINTER_BUTTON_LEFT;
	tEvent.iClickCount = 2;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWindowIsMaximized(pMain),
		"title double click maximizes window");
	tWorld = xuiWidgetGetWorldRect(pMain);
	tEvent.fX = tWorld.fX + 100.0f;
	tEvent.fY = tWorld.fY + 15.0f;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	tWorld = xuiWidgetGetRect(pMain);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWindowIsMaximized(pMain) &&
		__xuiWindowNear(tWorld.fX, tRect.fX) && __xuiWindowNear(tWorld.fY, tRect.fY) &&
		__xuiWindowNear(tWorld.fW, tRect.fW) && __xuiWindowNear(tWorld.fH, tRect.fH),
		"title double click restores maximized window");

	tWorld = xuiWidgetGetWorldRect(pFrameless);
	XUI_TEST_CHECK((xuiWindowGetResizeEdges(pFrameless) & XUI_WINDOW_EDGE_TOP) == 0u, "frameless drag-anywhere omits top resize edge");
	XUI_TEST_CHECK(xuiWindowGetResizeEdgesAt(pFrameless, tWorld.fX + tWorld.fW * 0.5f, tWorld.fY + 2.0f) == 0u, "frameless top strip is not resize");
	iRet = __xuiWindowDispatchDown(pContext, tWorld.fX + tWorld.fW * 0.5f, tWorld.fY + 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "frameless top down");
	iRet = __xuiWindowDispatchMove(pContext, tWorld.fX + tWorld.fW * 0.5f + 15.0f, tWorld.fY + 18.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "frameless top drag move");
	iRet = __xuiWindowDispatchUp(pContext, tWorld.fX + tWorld.fW * 0.5f + 15.0f, tWorld.fY + 18.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "frameless top up");
	tRect = xuiWidgetGetRect(pFrameless);
	XUI_TEST_CHECK(__xuiWindowNear(tRect.fX, 405.0f) && __xuiWindowNear(tRect.fY, 291.0f) &&
		__xuiWindowNear(tRect.fW, 160.0f) && __xuiWindowNear(tRect.fH, 96.0f), "frameless top drag moves without resize");

	tWorld = xuiWidgetGetWorldRect(pFrameless);
	iRet = __xuiWindowDispatchDown(pContext, tWorld.fX + 20.0f, tWorld.fY + 20.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "frameless down");
	iRet = __xuiWindowDispatchMove(pContext, tWorld.fX + 45.0f, tWorld.fY + 34.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "frameless drag move");
	iRet = __xuiWindowDispatchUp(pContext, tWorld.fX + 45.0f, tWorld.fY + 34.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "frameless up");
	tRect = xuiWidgetGetRect(pFrameless);
	XUI_TEST_CHECK(tRect.fX > 410.0f && tRect.fY > 285.0f, "frameless drag anywhere");

	/* Hiding a pressed caption button releases its pointer capture. */
	tWorld = xuiWidgetGetWorldRect(pMain);
	tButton = xuiWindowGetCloseButtonRect(pMain);
	iRet = __xuiWindowDispatchDown(pContext,
		tWorld.fX + tButton.fX + tButton.fW * 0.5f,
		tWorld.fY + tButton.fY + tButton.fH * 0.5f);
	if ( iRet == XUI_OK ) iRet = xuiWindowSetShowClose(pMain, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiWindowGetActivePart(pMain) == XUI_WINDOW_PART_NONE,
		"hiding pressed close button cancels capture");
	if ( iRet == XUI_OK ) iRet = xuiWindowSetShowClose(pMain, 1);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	(void)__xuiWindowDispatchUp(pContext,
		tWorld.fX + tButton.fX + tButton.fW * 0.5f,
		tWorld.fY + tButton.fY + tButton.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore close button after capture cancellation");

	iCloseBefore = tEvents.iCloseCount;
	iRet = xuiWindowBringToFront(pMain);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyDown(pContext, XUI_KEY_F4, XUI_MOD_ALT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWindowIsOpen(pMain) &&
		tEvents.iCloseCount == iCloseBefore + 1 &&
		xuiWindowGetCloseCount(pMain) == iCloseBefore + 1,
		"alt-f4 closes active window");
	iRet = xuiWindowSetOpen(pMain, 1);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "reopen after alt-f4");

	tWorld = xuiWidgetGetWorldRect(pMain);
	tButton = xuiWindowGetCloseButtonRect(pMain);
	iCloseBefore = tEvents.iCloseCount;
	iRet = __xuiWindowDispatchClick(pContext, tWorld.fX + tButton.fX + tButton.fW * 0.5f, tWorld.fY + tButton.fY + tButton.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWindowIsOpen(pMain) &&
		tEvents.iCloseCount == iCloseBefore + 1 &&
		xuiWindowGetCloseCount(pMain) == iCloseBefore + 1, "close button");
	iRet = xuiWindowSetOpen(pMain, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWindowIsOpen(pMain), "reopen");
	XUI_TEST_CHECK(xuiWindowGetChangeCount(pMain) >= 5, "change count");

	/* Closing callback may synchronously destroy the window. */
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sTitle = "Destroy on close";
	tDesc.pFont = pFont;
	tDesc.bHideCollapse = 1;
	tDesc.bHideMaximize = 1;
	iRet = xuiWindowCreate(pContext, &pDestroyWindow, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyWindow != NULL, "destroy-on-close window create");
	(void)xuiWidgetSetRect(pDestroyWindow, (xui_rect_t){360.0f, 240.0f, 220.0f, 120.0f});
	tEvents.iCloseCount = 0;
	tEvents.bDestroyOnClose = 1;
	tEvents.ppWindow = &pDestroyWindow;
	iRet = xuiWindowSetClose(pDestroyWindow, __xuiWindowClosed, &tEvents);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) {
		tWorld = xuiWidgetGetWorldRect(pDestroyWindow);
		tButton = xuiWindowGetCloseButtonRect(pDestroyWindow);
		iRet = __xuiWindowDispatchClick(pContext,
			tWorld.fX + tButton.fX + tButton.fW * 0.5f,
			tWorld.fY + tButton.fY + tButton.fH * 0.5f);
	}
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyWindow == NULL && tEvents.iCloseCount == 1,
		"close callback may destroy window");

cleanup:
	if ( pTarget != NULL ) {
		tState.tProxy.surfaceDestroy(&tState.tProxy, pTarget);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pFont != NULL ) {
		tState.tProxy.fontDestroy(&tState.tProxy, pFont);
	}
	if ( iFailed ) {
		return 1;
	}
	return 0;
}

static int __xuiWindowTestContext(xui_context* ppContext, xui_test_proxy_state_t* pProxy)
{
	xui_widget pRoot;
	xuiTestProxyInit(pProxy);
	return xuiCreate(ppContext) == XUI_OK && xuiSetProxy(*ppContext, &pProxy->tProxy) == XUI_OK &&
		xuiSetViewportSize(*ppContext, 640, 480) == XUI_OK &&
		xuiWidgetCreate(*ppContext, &pRoot) == XUI_OK && xuiSetRootWidget(*ppContext, pRoot) == XUI_OK;
}

typedef struct xui_window_context_test_t {
	int iCalls;
	float fX, fY;
} xui_window_context_test_t;

static int __xuiWindowContextMenu(xui_widget pWidget, int iPart, float fX, float fY, void* pUser)
{
	xui_window_context_test_t* pState = (xui_window_context_test_t*)pUser;
	if ( pWidget != NULL && iPart == XUI_WINDOW_PART_TITLE_BAR ) ++pState->iCalls;
	pState->fX = fX;
	pState->fY = fY;
	return XUI_EVENT_DISPATCH_STOP;
}

#define XUI_TITLE_EXPECT(expr, msg) \
	do { if ( !(expr) ) { printf("xui_window_test failed: %s\n", (msg)); iFailed = 1; } } while ( 0 )

static int __xuiWindowTitleTest(void)
{
	xui_context pContext = NULL;
	xui_test_proxy_state_t tProxy;
	xui_widget pWindow;
	xui_event_t tEvent = { .iSize = sizeof(tEvent), .iType = XUI_EVENT_POINTER_DOUBLE_CLICK,
		.iButton = XUI_POINTER_BUTTON_LEFT };
	xui_rect_t tWorld, tTitle, tButton;
	xui_window_context_test_t tMenu = {0};
	int bCaptured;
	int iFailed = 0;

	XUI_TEST_CHECK(__xuiWindowTestContext(&pContext, &tProxy), "title test context");
	XUI_TEST_CHECK(xuiWindowCreate(pContext, &pWindow, NULL) == XUI_OK &&
		xuiWidgetSetRect(pWindow, (xui_rect_t){30, 40, 280, 230}) == XUI_OK &&
		xuiWindowSetChrome(pWindow, 30, 8, 55, 20) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"title test setup");
	tWorld = xuiWidgetGetWorldRect(pWindow);
	tTitle = xuiWindowGetTitleBarRect(pWindow);
	tButton = xuiWindowGetCloseButtonRect(pWindow);
	XUI_TITLE_EXPECT(xuiWindowGetResizeEdgesAt(pWindow, tWorld.fX + tButton.fX + 2,
		tWorld.fY + tButton.fY + 2) == 0u &&
		xuiQueryCursor(pContext, tWorld.fX + tButton.fX + 2, tWorld.fY + tButton.fY + 2) != XUI_CURSOR_RESIZE_EW,
		"caption button takes priority over an overlapping resize grip");
	tEvent.pTarget = pWindow;
	tEvent.fX = tWorld.fX + 90;
	tEvent.fY = tWorld.fY + 4;
	XUI_TEST_CHECK(__xuiWindowDispatchDown(pContext, tEvent.fX, tEvent.fY) == XUI_OK, "border pointer down");
	bCaptured = xuiGetPointerCapture(pContext) != NULL;
	XUI_TEST_CHECK(__xuiWindowDispatchUp(pContext, tEvent.fX, tEvent.fY) == XUI_OK, "border pointer up");
	XUI_TITLE_EXPECT(!bCaptured, "top border below the resize strip is not a title drag");
	XUI_TITLE_EXPECT(xuiDispatchEvent(pContext, &tEvent) == XUI_OK && !xuiWindowIsMaximized(pWindow),
		"top border is not a title double-click");
	XUI_TEST_CHECK(xuiWindowSetMaximized(pWindow, 0) == XUI_OK && xuiLayout(pContext) == XUI_OK, "reset border double-click state");
	tEvent.fY = tWorld.fY + tTitle.fY + 5;
	XUI_TITLE_EXPECT(xuiWindowSetShowMaximize(pWindow, 0) == XUI_OK &&
		xuiDispatchEvent(pContext, &tEvent) == XUI_OK && xuiWindowIsMaximized(pWindow),
		"hiding the maximize button keeps the title double-click command");
	XUI_TEST_CHECK(xuiWindowSetMaximized(pWindow, 0) == XUI_OK && xuiLayout(pContext) == XUI_OK, "reset hidden maximize state");
	XUI_TITLE_EXPECT(xuiWindowSetShowMaximize(pWindow, 1) == XUI_OK && xuiWindowSetMovable(pWindow, 0) == XUI_OK &&
		xuiDispatchEvent(pContext, &tEvent) == XUI_OK && xuiWindowIsMaximized(pWindow),
		"title double-click maximizes a resizable but non-movable window");
	XUI_TEST_CHECK(xuiWindowSetMaximized(pWindow, 0) == XUI_OK && xuiWindowSetDragAnywhere(pWindow, 1) == XUI_OK &&
		xuiWindowSetMovable(pWindow, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"drag-anywhere setup");
	tEvent.pTarget = xuiWindowGetClientWidget(pWindow);
	tEvent.fY = tWorld.fY + tTitle.fY + tTitle.fH + 5;
	XUI_TITLE_EXPECT(xuiDispatchEvent(pContext, &tEvent) == XUI_OK && !xuiWindowIsMaximized(pWindow),
		"drag-anywhere does not turn a client double-click into a maximize command");
	XUI_TEST_CHECK(xuiWindowSetMaximized(pWindow, 0) == XUI_OK && xuiLayout(pContext) == XUI_OK, "reset client double-click state");
	XUI_TEST_CHECK(xuiWindowSetContextMenu(pWindow, __xuiWindowContextMenu, &tMenu) == XUI_OK,
		"register title context callback");
	tEvent.pTarget = pWindow;
	tEvent.iType = XUI_EVENT_CONTEXT_MENU;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK && tMenu.iCalls == 0, "client point does not open title menu");
	tEvent.fY = tWorld.fY + tTitle.fY;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK && tMenu.iCalls == 1 &&
		tMenu.fX == tEvent.fX && tMenu.fY == tEvent.fY, "title top pixel anchors title menu at pointer");
	tEvent.iKey = XUI_KEY_CONTEXT_MENU;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK && tMenu.iCalls == 2 &&
		tMenu.fX == tWorld.fX + tTitle.fX && tMenu.fY == tWorld.fY + tTitle.fY + tTitle.fH,
		"keyboard title menu anchors to the title rectangle");
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}
#undef XUI_TITLE_EXPECT

static int __xuiWindowModalTest(void)
{
	xui_context pContext = NULL;
	xui_test_proxy_state_t tProxy;
	xui_msgbox pBox = NULL, pNested = NULL;
	xui_widget pWindow, pChild, pModal, pModalButton, pNestedWindow;
	xui_msgbox_desc_t tDesc = { .iSize = sizeof(tDesc), .sTitle = "Modal", .sMessage = "Focus",
		.bHasModal = 1, .bModal = 1 };
	int iFailed = 0;

	XUI_TEST_CHECK(__xuiWindowTestContext(&pContext, &tProxy), "modal test context");
	XUI_TEST_CHECK(xuiWindowCreate(pContext, &pWindow, NULL) == XUI_OK &&
		xuiWidgetCreate(pContext, &pChild) == XUI_OK && xuiWidgetSetFocusable(pChild, 1) == XUI_OK &&
		xuiWindowAddChild(pWindow, pChild) == XUI_OK && xuiSetFocusWidget(pContext, pChild) == XUI_OK,
		"background window focus");
	XUI_TEST_CHECK(xuiMsgBoxCreate(pContext, &pBox, &tDesc) == XUI_OK && xuiMsgBoxSetOpen(pBox, 1) == XUI_OK,
		"open modal Window wrapper");
	pModal = xuiMsgBoxGetWindowWidget(pBox);
	pModalButton = xuiMsgBoxGetButtonWidget(pBox, 0);
	XUI_TEST_CHECK(pModalButton != NULL && xuiGetFocusWidget(pContext) == pModalButton && xuiWindowGetActive(pContext) == pModal,
		"modal owns focus and active Window");
	XUI_TEST_CHECK(xuiWindowBringToFront(pWindow) == XUI_ERROR_INVALID_STATE && !xuiWindowIsActive(pWindow) &&
		xuiWindowGetActive(pContext) == pModal && xuiGetFocusWidget(pContext) == pModalButton,
		"blocked raise cannot replace modal active Window or focus");
	XUI_TEST_CHECK(xuiMsgBoxCreate(pContext, &pNested, &tDesc) == XUI_OK && xuiMsgBoxSetOpen(pNested, 1) == XUI_OK,
		"open nested modal Window wrapper");
	pNestedWindow = xuiMsgBoxGetWindowWidget(pNested);
	XUI_TEST_CHECK(xuiWindowBringToFront(pModal) == XUI_ERROR_INVALID_STATE && xuiWindowGetActive(pContext) == pNestedWindow &&
		xuiFocusNext(pContext, 1) == XUI_OK && xuiGetFocusWidget(pContext) == xuiMsgBoxGetButtonWidget(pNested, 0),
		"nested modal blocks lower modal raise and confines Tab focus");
	XUI_TEST_CHECK(xuiMsgBoxSetOpen(pNested, 0) == XUI_OK && xuiSetFocusWidget(pContext, pModalButton) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiWindowGetActive(pContext) == pModal,
		"focusing a child in the remaining modal reactivates its Window");
	XUI_TEST_CHECK(xuiMsgBoxSetOpen(pBox, 0) == XUI_OK && xuiSetFocusWidget(pContext, pChild) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiWindowGetActive(pContext) == pWindow,
		"focusing a background child after modal close reactivates its Window");
cleanup:
	if ( pNested != NULL ) xuiMsgBoxDestroy(pNested);
	if ( pBox != NULL ) xuiMsgBoxDestroy(pBox);
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

typedef struct xui_window_hide_test_t {
	xui_context pContext;
	xui_widget pWindow;
	int iCalls;
	int bWasClosed;
	int bDestroyContext;
} xui_window_hide_test_t;

static int __xuiWindowCaptureLost(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_window_hide_test_t* pState = (xui_window_hide_test_t*)pUser;
	if ( pEvent->pTarget != pWidget ) return XUI_OK;
	pState->iCalls++;
	pState->bWasClosed = !xuiWindowIsOpen(pState->pWindow) && !xuiWidgetGetEffectiveVisible(pState->pWindow);
	if ( pState->bDestroyContext ) {
		xuiDestroy(pState->pContext);
		pState->pContext = NULL;
	} else {
		xuiWidgetDestroy(pState->pWindow);
	}
	return XUI_OK;
}

static int __xuiWindowHideTest(int bDestroyContext)
{
	xui_window_hide_test_t tState = { .bDestroyContext = bDestroyContext };
	xui_test_proxy_state_t tProxy;
	xui_widget pChild;
	int iFailed = 0;

	XUI_TEST_CHECK(__xuiWindowTestContext(&tState.pContext, &tProxy), "hide test context");
	XUI_TEST_CHECK(xuiWindowCreate(tState.pContext, &tState.pWindow, NULL) == XUI_OK &&
		xuiWidgetCreate(tState.pContext, &pChild) == XUI_OK && xuiWindowAddChild(tState.pWindow, pChild) == XUI_OK &&
		xuiWidgetSetEventHandler(pChild, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiWindowCaptureLost, &tState) == XUI_OK &&
		xuiSetPointerCapture(tState.pContext, pChild) == XUI_OK,
		"capture child before hiding window");
	XUI_TEST_CHECK(xuiWindowSetOpen(tState.pWindow, 0) == XUI_OK && tState.iCalls == 1 && tState.bWasClosed &&
		(tState.pContext == NULL || (xuiGetPointerCapture(tState.pContext) == NULL && xuiWindowGetActive(tState.pContext) == NULL)),
		"hiding sends one synchronous child capture loss and tolerates destruction");
cleanup:
	if ( tState.pContext != NULL ) xuiDestroy(tState.pContext);
	return iFailed;
}

static int __xuiWindowAccessibilityTest(void)
{
	xui_context pContext = NULL;
	xui_test_proxy_state_t tProxy;
	xui_window_test_events_t tEvents = {0};
	xui_accessible_node_t tNode = { .iSize = sizeof(tNode) };
	xui_widget pWindow;
	uint32_t iCloseMask = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_CLOSE);
	int iFailed = 0;

	XUI_TEST_CHECK(__xuiWindowTestContext(&pContext, &tProxy), "accessibility test context");
	XUI_TEST_CHECK(xuiWindowCreate(pContext, &pWindow, NULL) == XUI_OK && xuiWindowSetTitle(pWindow, "Named Window") == XUI_OK &&
		xuiWindowSetClose(pWindow, __xuiWindowClosed, &tEvents) == XUI_OK && xuiWindowSetCollapsed(pWindow, 1) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiWidgetGetAccessibleNode(pWindow, 0, &tNode) == XUI_OK &&
		tNode.iRole == XUI_ACCESSIBLE_ROLE_WINDOW && tNode.sName != NULL && strcmp(tNode.sName, "Named Window") == 0 &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_COLLAPSED) != 0 && (tNode.iActions & iCloseMask) != 0,
		"accessible window name, collapsed state and Close action");
	XUI_TEST_CHECK(xuiWindowSetShowClose(pWindow, 0) == XUI_OK && xuiWidgetGetAccessibleNode(pWindow, 0, &tNode) == XUI_OK &&
		(tNode.iActions & iCloseMask) == 0 &&
	xuiWidgetPerformAccessibleAction(pWindow, tNode.iId, XUI_ACCESSIBLE_ACTION_CLOSE, NULL) == XUI_ERROR_UNSUPPORTED &&
		xuiWindowIsOpen(pWindow) && tEvents.iCloseCount == 0, "disabled Close command is unavailable to accessibility");
	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_F4, XUI_MOD_ALT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiWindowIsOpen(pWindow) && tEvents.iCloseCount == 0, "disabled Close command ignores Alt+F4");
	XUI_TEST_CHECK(xuiWindowSetShowClose(pWindow, 1) == XUI_OK &&
		xuiWidgetPerformAccessibleAction(pWindow, tNode.iId, XUI_ACCESSIBLE_ACTION_CLOSE, NULL) == XUI_OK &&
		!xuiWindowIsOpen(pWindow) && !xuiWidgetGetVisible(pWindow) && xuiWindowGetCloseCount(pWindow) == 1 &&
		tEvents.iCloseCount == 1 && tEvents.bObservedHidden, "accessible Close hides the window and notifies exactly once");
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

static int __xuiWindowCaptionCaptureTest(int bMaximize)
{
	xui_context pContext = NULL;
	xui_test_proxy_state_t tProxy;
	xui_window_test_events_t tEvents = {0};
	xui_widget pWindow, pButton;
	xui_rect_t tButton;
	int iX, iY;
	int iPart = bMaximize ? XUI_WINDOW_PART_MAXIMIZE : XUI_WINDOW_PART_CLOSE;
	int iFailed = 0;

	XUI_TEST_CHECK(__xuiWindowTestContext(&pContext, &tProxy), "caption capture test context");
	XUI_TEST_CHECK(xuiWindowCreate(pContext, &pWindow, NULL) == XUI_OK &&
		xuiWidgetSetRect(pWindow, (xui_rect_t){60, 60, 300, 200}) == XUI_OK &&
		xuiWindowSetClose(pWindow, __xuiWindowClosed, &tEvents) == XUI_OK &&
		xuiWindowSetShowMaximize(pWindow, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"caption capture test window");
	pButton = bMaximize ? xuiWindowGetMaximizeButtonWidget(pWindow) : xuiWindowGetCloseButtonWidget(pWindow);
	tButton = xuiWidgetGetWorldRect(pButton);
	iX = tButton.fX + tButton.fW / 2;
	iY = tButton.fY + tButton.fH / 2;

	XUI_TEST_CHECK(__xuiWindowDispatchDown(pContext, iX, iY) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pButton && xuiWindowGetActivePart(pWindow) == iPart,
		"first caption press owns capture");
	XUI_TEST_CHECK(xuiSetPointerCapture(pContext, pWindow) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pWindow &&
		xuiWindowGetActivePart(pWindow) == XUI_WINDOW_PART_NONE &&
		xuiReleasePointerCapture(pContext, pWindow) == XUI_OK &&
		__xuiWindowDispatchUp(pContext, iX, iY) == XUI_OK && xuiWindowIsOpen(pWindow) &&
		!xuiWindowIsMaximized(pWindow) && tEvents.iCloseCount == 0,
		"genuine caption capture loss cancels without activating");

	XUI_TEST_CHECK(__xuiWindowDispatchDown(pContext, iX, iY) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pButton, "caption press recovers after capture transfer");
	/* The outside up releases capture during dispatch. Its loss notification
	 * is queued behind the next down, which captures the same button again. */
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, 10, 10, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiInputPointerDown(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiWindowIsOpen(pWindow) &&
		!xuiWindowIsMaximized(pWindow) && tEvents.iCloseCount == 0 && xuiGetPointerCapture(pContext) == pButton,
		"queued outside release and next caption down leave the button captured");
	XUI_TEST_CHECK(xuiWindowGetActivePart(pWindow) == iPart,
		bMaximize ? "stale capture loss must not disarm Maximize" : "stale capture loss must not disarm Close");
	XUI_TEST_CHECK(__xuiWindowDispatchUp(pContext, iX, iY) == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiWindowGetActivePart(pWindow) == XUI_WINDOW_PART_NONE &&
		(bMaximize ? xuiWindowIsOpen(pWindow) && xuiWindowIsMaximized(pWindow) && tEvents.iCloseCount == 0 :
			!xuiWindowIsOpen(pWindow) && tEvents.iCloseCount == 1 && tEvents.bObservedHidden),
		bMaximize ? "fresh Maximize release activates once" : "fresh Close release activates once");
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

static int __xuiWindowConstructorQuota(size_t iLimit, int bReject, size_t* pPeak)
{
	xui_context pContext = NULL;
	xui_test_proxy_state_t tProxy;
	xui_widget pWindow = NULL;
	xallocationbudget* pBudget = NULL;
	xallocationscope tScope = {0};
	xallocationbudgetinfo tInfo = {.Size = sizeof(tInfo)};
	int iRet, iFailed = 0;

	XUI_TEST_CHECK(__xuiWindowTestContext(&pContext, &tProxy) &&
		xuiWindowCreate(pContext, &pWindow, NULL) == XUI_OK &&
		xuiWidgetDestroyChecked(pWindow) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK,
		"warm Window constructor and context");
	xui_widget pFocus = xuiGetFocusWidget(pContext);
	xui_widget pActive = xuiWindowGetActive(pContext);
	pWindow = xuiGetRootWidget(pContext);
	XUI_TEST_CHECK(xrtAllocationBudgetCreate(iLimit, &pBudget) &&
		xrtAllocationBudgetEnter(pBudget, &tScope), "enter Window constructor quota");
	iRet = xuiWindowCreate(pContext, &pWindow, NULL);
	XUI_TEST_CHECK(xrtAllocationBudgetLeave(&tScope), "leave Window constructor quota");
	xrtErrorFree(xrtTakeError());
	XUI_TEST_CHECK(xrtAllocationBudgetInfo(pBudget, &tInfo), "read Window constructor quota");
	*pPeak = tInfo.PeakBytes;
	printf("Window constructor limit=%zu: result=%d peak=%zu live=%zu bytes/%zu blocks rejects=%llu\n",
		iLimit, iRet, tInfo.PeakBytes, tInfo.LiveBytes, tInfo.LiveCount,
		(unsigned long long)tInfo.Rejections);
	if ( bReject ) {
		XUI_TEST_CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY && pWindow == NULL && tInfo.Rejections > 0 &&
			tInfo.LiveBytes == 0 && tInfo.LiveCount == 0 && xuiGetFocusWidget(pContext) == pFocus &&
			xuiWindowGetActive(pContext) == pActive,
			"quota rejection leaves no allocation, Window, focus or activation");
		XUI_TEST_CHECK(xuiWindowCreate(pContext, &pWindow, NULL) == XUI_OK && pWindow,
			"constructor retry succeeds");
	} else {
		XUI_TEST_CHECK(iRet == XUI_OK && pWindow && pWindow != xuiGetRootWidget(pContext) &&
			tInfo.Rejections == 0, "constructor fits quota");
	}
	XUI_TEST_CHECK(xuiWidgetDestroyChecked(pWindow) == XUI_OK && xuiDestroyChecked(pContext) == XUI_OK,
		"retire constructed Window and Context");
	pContext = NULL;
	XUI_TEST_CHECK(xrtAllocationBudgetInfo(pBudget, &tInfo), "read retired Window constructor quota");
	printf("Window constructor limit=%zu retired: %zu bytes/%zu blocks\n", iLimit, tInfo.LiveBytes, tInfo.LiveCount);
	XUI_TEST_CHECK(tInfo.LiveBytes == 0 && tInfo.LiveCount == 0, "constructor quota fully retires");
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pBudget != NULL ) xrtAllocationBudgetFree(pBudget);
	return iFailed;
}

static int __xuiWindowClientArranged(xui_widget pClient, xui_rect_t tContent, void* pUser)
{
	(void)pClient;
	(void)tContent;
	++*(int*)pUser;
	return XUI_OK;
}

static int __xuiWindowChromeCaptureTest(int iPart, int bMetrics, int bReject)
{
	xui_context pContext = NULL;
	xui_test_proxy_state_t tProxy;
	xui_widget pWindow, pButton, pOwner, pPreview = NULL;
	xallocationbudget* pBudget = NULL;
	xallocationbudgetinfo tInfo = {.Size = sizeof(tInfo)};
	const xui_rect_t tInitial = {60, 60, 300, 200};
	xui_rect_t tTitle, tButton, tAfter;
	float fTitle, fBorder, fGrip, fButton, fAfter;
	float fX, fY, fEndX, fEndY;
	int iBefore, iRet, iFailed = 0;
	uint32_t iEdges;
	const char* sPart = iPart == XUI_WINDOW_PART_MAXIMIZE ? "maximize" :
		iPart == XUI_WINDOW_PART_RESIZE ? "resize" : "title drag";

	XUI_TEST_CHECK(__xuiWindowTestContext(&pContext, &tProxy) &&
		xuiWindowCreate(pContext, &pWindow, NULL) == XUI_OK &&
		xuiWidgetSetRect(pWindow, tInitial) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiWindowGetChrome(pWindow, &fTitle, &fBorder, &fGrip, &fButton) == XUI_OK,
		"create Window chrome capture fixture");
	pButton = xuiWindowGetMaximizeButtonWidget(pWindow);
	tTitle = xuiWindowGetTitleBarRect(pWindow);
	tButton = xuiWidgetGetWorldRect(pButton);
	iEdges = xuiWindowGetResizeEdges(pWindow);
	iBefore = xuiWindowGetChangeCount(pWindow);
	pOwner = iPart == XUI_WINDOW_PART_MAXIMIZE ? pButton : pWindow;
	fX = iPart == XUI_WINDOW_PART_MAXIMIZE ? tButton.fX + tButton.fW / 2 :
		iPart == XUI_WINDOW_PART_RESIZE ? tInitial.fX + tInitial.fW - 2 : tInitial.fX + 50;
	fY = iPart == XUI_WINDOW_PART_MAXIMIZE ? tButton.fY + tButton.fH / 2 :
		iPart == XUI_WINDOW_PART_RESIZE ? tInitial.fY + 100 : tInitial.fY + 15;
	fEndX = iPart == XUI_WINDOW_PART_MAXIMIZE ? fX : fX + 25;
	fEndY = iPart == XUI_WINDOW_PART_TITLE_BAR ? fY + 12 : fY;
	XUI_TEST_CHECK(__xuiWindowDispatchDown(pContext, fX, fY) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pOwner && xuiWindowGetActivePart(pWindow) == iPart,
		"expected Window chrome part owns capture");
	if ( pOwner == pWindow ) {
		XUI_TEST_CHECK(__xuiWindowDispatchMove(pContext, fEndX, fEndY, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiLayout(pContext) == XUI_OK, "establish deferred Window preview");
		pPreview = xuiOverlayTop(pContext);
		XUI_TEST_CHECK(pPreview != NULL && xuiOverlayGetOwner(pPreview) == pWindow,
			"move or resize has an owned preview");
	}
	XUI_TEST_CHECK(xuiWindowSetShowTitleBar(pWindow, 1) == XUI_OK &&
		xuiWindowSetChrome(pWindow, fTitle, fBorder, fGrip, fButton) == XUI_OK &&
		xuiWindowSetChrome(pWindow, NAN, fBorder, fGrip, fButton) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiGetPointerCapture(pContext) == pOwner && xuiWindowGetActivePart(pWindow) == iPart &&
		xuiWindowGetChangeCount(pWindow) == iBefore, "no-op or invalid chrome keeps the press armed");

	if ( bReject ) {
		/* Fill the inline damage list away from both the Window and its preview. */
		xuiClearDamage(pContext);
		for ( int i = 0; i < 8; ++i ) {
			XUI_TEST_CHECK(xuiInvalidateRect(pContext, (xui_rect_i_t){600, 400 + 4 * i, 1, 1}) == XUI_OK,
				"fill Window damage list");
		}
		XUI_TEST_CHECK(xuiGetDamageRects(pContext, NULL, 0) == 8 &&
			xrtAllocationBudgetCreate(1, &pBudget), "prepare real damage growth failure");
	}
	xallocationscope tScope = {0};
	XUI_TEST_CHECK(!bReject || xrtAllocationBudgetEnter(pBudget, &tScope), "enter damage growth quota");
	iRet = bMetrics ? xuiWindowSetChrome(pWindow, fTitle + 12, fBorder, fGrip, fButton) :
		xuiWindowSetShowTitleBar(pWindow, 0);
	XUI_TEST_CHECK(!bReject || xrtAllocationBudgetLeave(&tScope), "leave damage growth quota");
	XUI_TEST_CHECK(!bReject || xrtAllocationBudgetInfo(pBudget, &tInfo), "read damage growth quota");
	printf("Window %s %s during %s: status=%d, title=%d, same capture=%d, active=%d, changes=%d, rejects=%llu\n",
		bMetrics ? "metrics" : "title visibility", bReject ? "rejected" : "changed", sPart,
		iRet, xuiWindowGetShowTitleBar(pWindow), xuiGetPointerCapture(pContext) == pOwner,
		xuiWindowGetActivePart(pWindow), xuiWindowGetChangeCount(pWindow) - iBefore,
		(unsigned long long)tInfo.Rejections);
	if ( bReject ) {
		XUI_TEST_CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY && tInfo.Rejections > 0 &&
			xuiGetDamageRects(pContext, NULL, 0) == 8,
			"chrome setter reports actual damage allocation failure");
		XUI_TEST_CHECK(xuiWindowGetShowTitleBar(pWindow) && xuiWindowGetResizeEdges(pWindow) == iEdges &&
			xuiWindowGetChangeCount(pWindow) == iBefore && xuiGetPointerCapture(pContext) == pOwner &&
			xuiWindowGetActivePart(pWindow) == iPart && xuiWindowGetChrome(pWindow, &fAfter, NULL, NULL, NULL) == XUI_OK &&
			fAfter == fTitle && (pPreview == NULL || (xuiOverlayTop(pContext) == pPreview &&
				xuiOverlayGetOwner(pPreview) == pWindow && xuiWidgetGetEffectiveVisible(pPreview))),
			"rejected chrome must preserve visibility, edges, change count, capture and preview");
		XUI_TEST_CHECK(xuiLayout(pContext) == XUI_OK && xuiWidgetGetEffectiveVisible(pButton) &&
			xuiWindowGetTitleBarRect(pWindow).fH == tTitle.fH, "rejected chrome keeps the old layout");
	} else {
		XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
			xuiWindowGetActivePart(pWindow) == XUI_WINDOW_PART_NONE &&
			(pPreview == NULL || !xuiWidgetGetEffectiveVisible(pPreview)) &&
			xuiWindowGetShowTitleBar(pWindow) == bMetrics &&
			xuiWindowGetChangeCount(pWindow) == iBefore + !bMetrics && xuiLayout(pContext) == XUI_OK &&
			xuiWidgetGetEffectiveVisible(pButton) == bMetrics &&
			xuiWindowGetTitleBarRect(pWindow).fH == (bMetrics ? tTitle.fH + 12 : 0),
			"changed chrome cancels capture and lays out the new title");
	}
	XUI_TEST_CHECK(__xuiWindowDispatchUp(pContext, fEndX, fEndY) == XUI_OK &&
		xuiGetPointerCapture(pContext) == NULL && xuiWindowGetActivePart(pWindow) == XUI_WINDOW_PART_NONE,
		"pointer-up retires the chrome interaction");
	tAfter = xuiWidgetGetRect(pWindow);
	XUI_TEST_CHECK(xuiWindowIsMaximized(pWindow) == (bReject && iPart == XUI_WINDOW_PART_MAXIMIZE),
		"only pointer-up after a rejected change activates Maximize");
	if ( !xuiWindowIsMaximized(pWindow) ) {
		XUI_TEST_CHECK(tAfter.fX == tInitial.fX + (bReject && iPart == XUI_WINDOW_PART_TITLE_BAR ? 25 : 0) &&
			tAfter.fY == tInitial.fY + (bReject && iPart == XUI_WINDOW_PART_TITLE_BAR ? 12 : 0) &&
			tAfter.fW == tInitial.fW + (bReject && iPart == XUI_WINDOW_PART_RESIZE ? 25 : 0) && tAfter.fH == tInitial.fH,
			"only pointer-up after a rejected change commits preview geometry");
	}
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pBudget != NULL ) xrtAllocationBudgetFree(pBudget);
	return iFailed;
}

static int __xuiWindowWarmChromeTest(void)
{
	enum { FRAMES = 128 };
	xui_context pContext = NULL;
	xui_test_proxy_state_t tProxy;
	xui_widget pWindow;
	xallocationbudget* pBudget = NULL;
	xallocationbudgetinfo tInfo = {.Size = sizeof(tInfo)};
	xui_layout_stats_t tLayout = {.iSize = sizeof(tLayout)};
	xui_render_stats_t tRender = {.iSize = sizeof(tRender)};
	float fTitle, fBorder, fGrip, fButton;
	int iArranged = 0, iFailed = 0;

	XUI_TEST_CHECK(__xuiWindowTestContext(&pContext, &tProxy) &&
		xuiWindowCreate(pContext, &pWindow, NULL) == XUI_OK &&
		xuiWindowSetShowCollapse(pWindow, 1) == XUI_OK && xuiWindowSetShowMaximize(pWindow, 1) == XUI_OK &&
		xuiWidgetSetRect(pWindow, (xui_rect_t){60, 60, 300, 200}) == XUI_OK &&
		xuiWidgetSetLayoutCompleteCallback(xuiWindowGetClientWidget(pWindow),
			__xuiWindowClientArranged, &iArranged) == XUI_OK &&
		xuiWindowGetChrome(pWindow, &fTitle, &fBorder, &fGrip, &fButton) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK && iArranged > 0,
		"warm Window chrome and client arrangement probe");
	XUI_TEST_CHECK(xrtAllocationBudgetCreate(1, &pBudget), "create one-byte Chrome setter quota");
	for ( int bChange = 0; bChange < 2; ++bChange ) {
		int iRepaints = 0;
		iArranged = 0;
		XUI_TEST_CHECK(xuiGetLayoutStats(pContext, &tLayout) == XUI_OK, "read initial Window layout generation");
		uint32_t iGeneration = tLayout.iGeneration;
		for ( int i = 0; i < FRAMES; ++i ) {
			xallocationscope tScope = {0};
			float fHeight = bChange && i % 2 == 0 ? fTitle + 4 : fTitle;
			XUI_TEST_CHECK(xrtAllocationBudgetEnter(pBudget, &tScope), "enter Chrome setter quota");
			int iRet = xuiWindowSetChrome(pWindow, fHeight, fBorder, fGrip, fButton);
			XUI_TEST_CHECK(xrtAllocationBudgetLeave(&tScope) && iRet == XUI_OK,
				"Chrome setter succeeds within one-byte quota");
			XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK &&
				xuiGetRenderStats(pContext, &tRender) == XUI_OK && tRender.iRecoveredErrors == 0,
				"prepare Chrome frame outside setter quota");
			iRepaints += tRender.iUpdatedCaches;
		}
		XUI_TEST_CHECK(xrtAllocationBudgetInfo(pBudget, &tInfo) &&
			xuiGetLayoutStats(pContext, &tLayout) == XUI_OK && tLayout.bStabilized,
			"read Chrome quota and render work");
		printf("Window Chrome %s x%d: setter peak=%zu live=%zu/%zu rejects=%llu; layout=%u client arrange=%d repaints=%d\n",
			bChange ? "alternating" : "unchanged", FRAMES, tInfo.PeakBytes, tInfo.LiveBytes,
			tInfo.LiveCount, (unsigned long long)tInfo.Rejections,
			(unsigned)(tLayout.iGeneration - iGeneration), iArranged, iRepaints);
		XUI_TEST_CHECK(tInfo.PeakBytes == 0 && tInfo.LiveBytes == 0 && tInfo.LiveCount == 0 &&
			tInfo.Rejections == 0, "warm Chrome setter does not allocate");
		XUI_TEST_CHECK(bChange ? tLayout.iGeneration > iGeneration && iArranged > 0 && iRepaints > 0 :
			tLayout.iGeneration == iGeneration && iArranged == 0 && iRepaints == 0,
			"unchanged Chrome remains idle; changed Chrome exercises the counters");
		/* One layout and client completion; frame, client and three caption caches. */
		XUI_TEST_CHECK(tLayout.iGeneration - iGeneration <= FRAMES && iArranged <= FRAMES &&
			iRepaints <= FRAMES * 5, "changing Chrome stays within its per-frame layout and repaint budget");
	}
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pBudget != NULL ) xrtAllocationBudgetFree(pBudget);
	return iFailed;
}

int main(void)
{
	int iFailed = __xuiWindowExistingTests();
	iFailed += __xuiWindowTitleTest();
	iFailed += __xuiWindowModalTest();
	iFailed += __xuiWindowHideTest(0);
	iFailed += __xuiWindowHideTest(1);
	iFailed += __xuiWindowAccessibilityTest();
	iFailed += __xuiWindowCaptionCaptureTest(0);
	iFailed += __xuiWindowCaptionCaptureTest(1);
	const int arrParts[] = {XUI_WINDOW_PART_MAXIMIZE, XUI_WINDOW_PART_TITLE_BAR, XUI_WINDOW_PART_RESIZE};
	for ( size_t i = 0; i < sizeof(arrParts) / sizeof(arrParts[0]); ++i ) {
		for ( int bMetrics = 0; bMetrics <= 1; ++bMetrics ) {
			for ( int bReject = 0; bReject <= 1; ++bReject ) {
				iFailed += __xuiWindowChromeCaptureTest(arrParts[i], bMetrics, bReject);
			}
		}
	}
	size_t iPeak = 0, iProbe = 0;
	int iQuotaFailed = __xuiWindowConstructorQuota(512 * 1024, 0, &iPeak);
	if ( !iQuotaFailed && iPeak > 2 ) {
		iQuotaFailed += __xuiWindowConstructorQuota(1, 1, &iProbe);
		for ( size_t iLimit = 1024; iLimit < iPeak - 1; iLimit *= 2 )
			iQuotaFailed += __xuiWindowConstructorQuota(iLimit, 1, &iProbe);
		iQuotaFailed += __xuiWindowConstructorQuota(iPeak - 1, 1, &iProbe);
		iQuotaFailed += __xuiWindowConstructorQuota(iPeak, 0, &iProbe);
	} else {
		++iQuotaFailed;
	}
	iFailed += iQuotaFailed + __xuiWindowWarmChromeTest();
	if ( !iFailed ) printf("xui_window_test passed\n");
	return iFailed != 0;
}
