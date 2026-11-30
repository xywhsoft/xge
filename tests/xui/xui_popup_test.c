#include "xui.h"
#include "xui_test_proxy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_popup_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static int __xuiPopupNear(float fA, float fB)
{
	float fD;

	fD = fA - fB;
	if ( fD < 0.0f ) {
		fD = -fD;
	}
	return fD < 0.01f;
}

static void __xuiPopupChanged(xui_widget pWidget, int bOpen, void* pUser)
{
	int* pCount;

	(void)pWidget;
	(void)bOpen;
	pCount = (int*)pUser;
	if ( pCount != NULL ) {
		(*pCount)++;
	}
}

static void __xuiPopupDestroyChanged(xui_widget pWidget, int bOpen, void* pUser)
{
	int* pCount = (int*)pUser;
	(void)bOpen;
	if ( pCount != NULL ) (*pCount)++;
	xuiWidgetDestroy(pWidget);
}

static int __xuiPopupOwnerEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	int* pCount = (int*)pUser;
	(void)pWidget;
	if ( pEvent != NULL && pEvent->iType == XUI_EVENT_POINTER_DOWN &&
	     pEvent->iPhase == XUI_EVENT_PHASE_TARGET && pCount != NULL ) (*pCount)++;
	return XUI_OK;
}

static int __xuiPopupRender(xui_context pContext, xui_surface pTarget)
{
	xui_rect_i_t tFullRect;

	tFullRect = (xui_rect_i_t){0, 0, 360, 260};
	return xuiRender(pContext, pTarget, &tFullRect, 1);
}

static int __xuiPopupDispatchDown(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiPopupDispatchUp(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiPopupPointer(xui_context pContext, uint64_t iId, int iType, int iDown,
	int iX, int iY, int iButton, uint32_t iButtons)
{
	int iRet = iDown ? xuiInputPointerDownEx(pContext, iId, iType, iX, iY, iButton, iButtons) :
		xuiInputPointerUpEx(pContext, iId, iType, iX, iY, iButton, iButtons);
	return iRet == XUI_OK ? xuiDispatchPendingEvents(pContext) : iRet;
}

static int __xuiPopupCheckCaptureClose(xui_proxy pProxy)
{
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pOwner = NULL, pPopup = NULL, pPanel, pNested = NULL, pNestedPanel;
	xui_popup_desc_t tDesc = {.iSize = sizeof(tDesc), .iOutsidePolicy = XUI_POPUP_OUTSIDE_CLOSE,
		.iOwnerPolicy = XUI_POPUP_OWNER_TOGGLE, .iEscapePolicy = XUI_POPUP_ESCAPE_CLOSE};
	xui_rect_t tPanel;
	int iOwnerDown = 0, iX, iY, iFailed = 0;
	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK && xuiSetProxy(pContext, pProxy) == XUI_OK &&
		xuiSetViewportSize(pContext, 360, 260) == XUI_OK && xuiWidgetCreate(pContext, &pRoot) == XUI_OK &&
		xuiSetRootWidget(pContext, pRoot) == XUI_OK && xuiWidgetCreate(pContext, &pOwner) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pOwner) == XUI_OK &&
		xuiWidgetSetRect(pOwner, (xui_rect_t){36, 28, 80, 24}) == XUI_OK &&
		xuiWidgetSetEventHandler(pOwner, XUI_EVENT_POINTER_DOWN, __xuiPopupOwnerEvent, &iOwnerDown) == XUI_OK,
		"popup capture fixture");
	tDesc.pOwner = pOwner;
	XUI_TEST_CHECK(xuiPopupCreate(pContext, &pPopup, &tDesc) == XUI_OK &&
		xuiPopupSetContentSize(pPopup, 100, 60) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiPopupSetOpen(pPopup, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK, "open capture fixture");
	pPanel = xuiPopupGetPanelWidget(pPopup);
	XUI_TEST_CHECK(xuiWidgetSetFocusable(pPanel, 1) == XUI_OK, "focusable capture target");
	tPanel = xuiPopupGetPopupRect(pPopup);
	iX = tPanel.fX + tPanel.fW / 2;
	iY = tPanel.fY + tPanel.fH / 2;
#define BTN(id, type, down, x, y, button, buttons) (__xuiPopupPointer(pContext, id, type, down, x, y, button, buttons) == XUI_OK)
#define TOUCH(id, down, x, y) BTN(id, XUI_POINTER_TYPE_TOUCH, down, x, y, XUI_POINTER_BUTTON_LEFT, down)
	XUI_TEST_CHECK(TOUCH(21, 1, iX, iY) &&
		xuiSetPointerCaptureEx(pContext, 21, XUI_POINTER_TYPE_TOUCH, pPanel) == XUI_OK, "capture first touch");
	XUI_TEST_CHECK(TOUCH(22, 1, 300, 200) && TOUCH(22, 0, 300, 200) && xuiPopupIsOpen(pPopup) &&
		xuiGetPointerCaptureEx(pContext, 21, XUI_POINTER_TYPE_TOUCH) == pPanel,
		"outside second touch preserves the first capture");
	XUI_TEST_CHECK(TOUCH(23, 1, 40, 32) && TOUCH(23, 0, 40, 32) && xuiPopupIsOpen(pPopup) &&
		iOwnerDown == 0, "second touch over toggle owner neither closes nor activates it");
	XUI_TEST_CHECK(TOUCH(21, 0, iX, iY) &&
		xuiReleasePointerCaptureEx(pContext, 21, XUI_POINTER_TYPE_TOUCH, pPanel) == XUI_OK &&
		TOUCH(24, 1, 300, 200) && TOUCH(24, 0, 300, 200) && !xuiPopupIsOpen(pPopup),
		"new outside touch closes after capture ends");

	XUI_TEST_CHECK(xuiPopupSetOpen(pPopup, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		__xuiPopupDispatchDown(pContext, iX, iY) == XUI_OK &&
		xuiSetFocusWidget(pContext, pPanel) == XUI_OK &&
		xuiSetPointerCaptureEx(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE, pPanel) == XUI_OK,
		"capture left mouse button");
	XUI_TEST_CHECK(BTN(XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE, 1, 300, 200,
		XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_LEFT | XUI_POINTER_BUTTON_RIGHT) &&
		BTN(XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE, 0, 300, 200,
		XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_LEFT) &&
		xuiInputPointerWheel(pContext, 300, 200, 0, -1, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiPopupIsOpen(pPopup) &&
		xuiGetPointerCapture(pContext) == pPanel && xuiGetFocusWidget(pContext) == pPanel,
		"secondary mouse button and wheel preserve left drag and focus");
	XUI_TEST_CHECK(__xuiPopupDispatchUp(pContext, iX, iY) == XUI_OK &&
		xuiReleasePointerCaptureEx(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE, pPanel) == XUI_OK &&
		__xuiPopupDispatchDown(pContext, 40, 32) == XUI_OK && !xuiPopupIsOpen(pPopup) && iOwnerDown == 1,
		"owner toggle works after left drag ends");
	XUI_TEST_CHECK(__xuiPopupDispatchUp(pContext, 40, 32) == XUI_OK &&
		xuiPopupSetOpen(pPopup, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiSetPointerCaptureEx(pContext, 25, XUI_POINTER_TYPE_TOUCH, pPanel) == XUI_OK &&
		TOUCH(26, 1, 300, 200) && TOUCH(26, 0, 300, 200) && !xuiPopupIsOpen(pPopup),
		"buttonless capture does not block ordinary dismissal");

	XUI_TEST_CHECK(TOUCH(27, 1, 230, 130) &&
		xuiSetPointerCaptureEx(pContext, 27, XUI_POINTER_TYPE_TOUCH, pRoot) == XUI_OK &&
		xuiPopupSetOpen(pPopup, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		TOUCH(28, 1, 300, 200) && TOUCH(28, 0, 300, 200) && !xuiPopupIsOpen(pPopup) &&
		xuiGetPointerCaptureEx(pContext, 27, XUI_POINTER_TYPE_TOUCH) == pRoot &&
		TOUCH(27, 0, 230, 130) && xuiReleasePointerCaptureEx(pContext, 27, XUI_POINTER_TYPE_TOUCH, pRoot) == XUI_OK,
		"outside capture does not block dismissal or get released by the popup");

	tDesc.pOwner = pPanel;
	tDesc.iOutsidePolicy = XUI_POPUP_OUTSIDE_IGNORE;
	tDesc.iOwnerPolicy = XUI_POPUP_OWNER_PASSTHROUGH;
	XUI_TEST_CHECK(xuiPopupSetOpen(pPopup, 1) == XUI_OK && xuiPopupCreate(pContext, &pNested, &tDesc) == XUI_OK &&
		xuiPopupSetContentSize(pNested, 60, 40) == XUI_OK && xuiPopupSetOpen(pNested, 1) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "open logically owned popup");
	pNestedPanel = xuiPopupGetPanelWidget(pNested);
	tPanel = xuiPopupGetPopupRect(pNested);
	iX = tPanel.fX + tPanel.fW / 2;
	iY = tPanel.fY + tPanel.fH / 2;
	XUI_TEST_CHECK(TOUCH(29, 1, iX, iY) &&
		xuiSetPointerCaptureEx(pContext, 29, XUI_POINTER_TYPE_TOUCH, pNestedPanel) == XUI_OK &&
		TOUCH(30, 1, 300, 200) && TOUCH(30, 0, 300, 200) && xuiPopupIsOpen(pPopup) && xuiPopupIsOpen(pNested) &&
		xuiGetPointerCaptureEx(pContext, 29, XUI_POINTER_TYPE_TOUCH) == pNestedPanel,
		"capture in an owned overlay also protects the parent popup");
#undef TOUCH
#undef BTN
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return !iFailed;
}

static int __xuiPopupBenchmark(xui_proxy pProxy, int iCount)
{
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pOwner = NULL;
	xui_popup_desc_t tDesc = {.iSize = sizeof(tDesc), .iOutsidePolicy = XUI_POPUP_OUTSIDE_IGNORE,
		.iOwnerPolicy = XUI_POPUP_OWNER_TOGGLE};
	int iFailed = 0;
	const int iPresses = 512;
	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK && xuiSetProxy(pContext, pProxy) == XUI_OK &&
		xuiSetViewportSize(pContext, 360, 260) == XUI_OK && xuiWidgetCreate(pContext, &pRoot) == XUI_OK &&
		xuiSetRootWidget(pContext, pRoot) == XUI_OK && xuiWidgetCreate(pContext, &pOwner) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pOwner) == XUI_OK &&
		xuiWidgetSetRect(pOwner, (xui_rect_t){16, 16, 80, 24}) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"benchmark fixture");
	tDesc.pOwner = pOwner;
	for ( int i = 0; i < iCount; ++i ) {
		xui_widget pPopup = NULL;
		XUI_TEST_CHECK(xuiPopupCreate(pContext, &pPopup, &tDesc) == XUI_OK &&
			xuiPopupSetContentSize(pPopup, 50, 40) == XUI_OK && xuiPopupSetOpen(pPopup, 1) == XUI_OK &&
			xuiPopupIsOpen(pPopup) && xuiPopupSetOpen(pPopup, 0) == XUI_OK && !xuiPopupIsOpen(pPopup),
			"benchmark populate inactive popup shells");
	}
	XUI_TEST_CHECK(xuiLayout(pContext) == XUI_OK &&
		__xuiPopupDispatchDown(pContext, 300, 200) == XUI_OK &&
		__xuiPopupDispatchUp(pContext, 300, 200) == XUI_OK, "benchmark warmup");
	for ( int iRun = 0; iRun < 5; ++iRun ) {
		clock_t tStart = clock();
		for ( int i = 0; i < iPresses; ++i ) {
			XUI_TEST_CHECK(__xuiPopupDispatchDown(pContext, 300, 200) == XUI_OK &&
				__xuiPopupDispatchUp(pContext, 300, 200) == XUI_OK, "benchmark outside input");
		}
		printf("popup owner routing: %d inactive shells, %d clicks, run %d: %.3f ms\n",
			iCount, iPresses, iRun + 1, 1000.0 * (clock() - tStart) / CLOCKS_PER_SEC);
	}
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return !iFailed;
}

int main(int argc, char** argv)
{
	xui_test_proxy_state_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pOwner;
	xui_widget pPopup;
	xui_widget pAutoPopup;
	xui_widget pPanel;
	xui_widget pScrollView;
	xui_widget pFrame;
	xui_widget pContent;
	xui_widget pChild;
	xui_surface pTarget;
	xui_popup_desc_t tDesc;
	xui_popup_desc_t tAutoDesc;
	xui_popup_desc_t tInvalidDesc;
	xui_rect_t tPopup;
	xui_rect_t tPopupChanged;
	xui_rect_t tViewport;
	xui_rect_t tOwner;
	float fOffsetX;
	float fOffsetY;
	int iChanged;
	int iOwnerDown;
	int iFailed;
	int iRet;

	pContext = NULL;
	pRoot = NULL;
	pOwner = NULL;
	pPopup = NULL;
	pAutoPopup = NULL;
	pPanel = NULL;
	pScrollView = NULL;
	pFrame = NULL;
	pContent = NULL;
	pChild = NULL;
	pTarget = NULL;
	iChanged = 0;
	iOwnerDown = 0;
	iFailed = 0;
	xuiTestProxyInit(&tState);
	if ( argc == 2 && strcmp(argv[1], "--benchmark") == 0 ) {
		return __xuiPopupBenchmark(&tState.tProxy, 0) && __xuiPopupBenchmark(&tState.tProxy, 64) &&
			__xuiPopupBenchmark(&tState.tProxy, 512) ? 0 : 1;
	}

	XUI_TEST_CHECK(__xuiPopupCheckCaptureClose(&tState.tProxy), "popup capture ownership");
	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiSetProxy(pContext, &tState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 360.0f, 260.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 360.0f, 260.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root");

	iRet = xuiWidgetCreate(pContext, &pOwner);
	XUI_TEST_CHECK(iRet == XUI_OK && pOwner != NULL, "owner create");
	xuiWidgetSetRect(pOwner, (xui_rect_t){40.0f, 30.0f, 92.0f, 28.0f});
	xuiWidgetSetFocusable(pOwner, 1);
	iRet = xuiWidgetAddChild(pRoot, pOwner);
	XUI_TEST_CHECK(iRet == XUI_OK, "add owner");
	iRet = xuiWidgetSetEventCallback(pOwner, __xuiPopupOwnerEvent, &iOwnerDown);
	XUI_TEST_CHECK(iRet == XUI_OK, "owner event callback");

	memset(&tInvalidDesc, 0, sizeof(tInvalidDesc));
	tInvalidDesc.iSize = sizeof(tInvalidDesc);
	tInvalidDesc.fContentWidth = NAN;
	pPopup = pOwner;
	iRet = xuiPopupCreate(pContext, &pPopup, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pPopup == NULL,
		"reject NaN descriptor and clear stale output");
	tInvalidDesc.fContentWidth = 0.0f;
	tInvalidDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	tInvalidDesc.fScrollbarSize = 9.0f;
	iRet = xuiPopupCreate(pContext, &pPopup, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pPopup == NULL, "reject oversized compact scrollbar descriptor");
	memset(&tInvalidDesc, 0, sizeof(tInvalidDesc));
	tInvalidDesc.iSize = sizeof(tInvalidDesc);
	tInvalidDesc.fPadding = XUI_LAYOUT_UNBOUNDED * 0.5f;
	tInvalidDesc.fBorderWidth = XUI_LAYOUT_UNBOUNDED * 0.5f;
	iRet = xuiPopupCreate(pContext, &pPopup, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pPopup == NULL,
		"reject descriptor with overflowing combined metrics");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pOwner = pOwner;
	tDesc.fContentWidth = 120.0f;
	tDesc.fContentHeight = 260.0f;
	tDesc.fMaxWidth = 180.0f;
	tDesc.fMaxHeight = 140.0f;
	tDesc.fGap = 5.0f;
	tDesc.fMargin = 4.0f;
	tDesc.fPadding = 4.0f;
	tDesc.fBorderWidth = 1.0f;
	tDesc.iAnchor = XUI_POPUP_ANCHOR_BOTTOM_LEFT;
	tDesc.iDirection = XUI_POPUP_DIRECTION_RIGHT_DOWN;
	tDesc.iOutsidePolicy = XUI_POPUP_OUTSIDE_CLOSE;
	tDesc.iOwnerPolicy = XUI_POPUP_OWNER_PASSTHROUGH;
	tDesc.iEscapePolicy = XUI_POPUP_ESCAPE_CLOSE;
	tDesc.iFocusPolicy = XUI_POPUP_FOCUS_POPUP;
	tDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	tDesc.fScrollbarSize = 8.0f;
	iRet = xuiPopupCreate(pContext, &pPopup, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pPopup != NULL, "popup create");
	iRet = xuiPopupSetChange(pPopup, __xuiPopupChanged, &iChanged);
	XUI_TEST_CHECK(iRet == XUI_OK, "change callback");

	pPanel = xuiPopupGetPanelWidget(pPopup);
	pScrollView = xuiPopupGetScrollViewWidget(pPopup);
	pFrame = xuiPopupGetFrameWidget(pPopup);
	pContent = xuiPopupGetContentWidget(pPopup);
	XUI_TEST_CHECK(pPanel != NULL && pScrollView != NULL && pFrame != NULL && pContent != NULL, "popup internals");
	XUI_TEST_CHECK(xuiWidgetGetParent(pScrollView) == pPanel && xuiWidgetGetParent(pContent) == xuiPopupGetViewportWidget(pPopup), "popup tree");

	iRet = xuiWidgetCreate(pContext, &pChild);
	XUI_TEST_CHECK(iRet == XUI_OK && pChild != NULL, "content child create");
	xuiWidgetSetRect(pChild, (xui_rect_t){8.0f, 210.0f, 80.0f, 30.0f});
	iRet = xuiWidgetAddChild(pContent, pChild);
	XUI_TEST_CHECK(iRet == XUI_OK, "add popup child");

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 360, 260, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "initial layout");
	iRet = xuiSetFocusWidget(pContext, pOwner);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) == pOwner, "focus owner");
	iRet = xuiPopupSetOpen(pPopup, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiPopupIsOpen(pPopup), "open popup");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "open layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "update");
	iRet = __xuiPopupRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "render");

	tOwner = xuiWidgetGetWorldRect(pOwner);
	tPopup = xuiPopupGetPopupRect(pPopup);
	XUI_TEST_CHECK(__xuiPopupNear(tPopup.fX, tOwner.fX) && __xuiPopupNear(tPopup.fY, tOwner.fY + tOwner.fH + 5.0f), "anchored below owner");
	XUI_TEST_CHECK(tPopup.fW > 120.0f && tPopup.fW < 150.0f && __xuiPopupNear(tPopup.fH, 140.0f), "outer size with vertical reserve");
	tViewport = xuiPopupGetViewportRect(pPopup);
	XUI_TEST_CHECK(__xuiPopupNear(tViewport.fW, 120.0f), "viewport width preserved");
	XUI_TEST_CHECK(xuiScrollFrameIsVScrollBarVisible(pFrame), "vertical bar visible");
	XUI_TEST_CHECK(!xuiScrollFrameIsHScrollBarVisible(pFrame), "horizontal bar not chained");
	XUI_TEST_CHECK(xuiGetFocusWidget(pContext) == pPopup, "popup focused");
	xui_scroll_model_t tSnapshot;
	iRet = xuiPopupGetScrollSnapshot(pPopup, &tSnapshot);
	XUI_TEST_CHECK(iRet == XUI_OK && tSnapshot.fContentHeight == 260.0f &&
		tSnapshot.tViewportRect.fW == tViewport.fW, "popup uses its scroll view model");
	XUI_TEST_CHECK(xuiPopupGetScrollSnapshot(pPanel, &tSnapshot) == XUI_ERROR_INVALID_ARGUMENT &&
		tSnapshot.fContentHeight == 260.0f, "popup rejects a different widget without changing the output");
	xuiWidgetClearDirty(pPopup, XUI_WIDGET_DIRTY_ALL);
	xuiWidgetClearDirty(pPanel, XUI_WIDGET_DIRTY_ALL);
	xuiWidgetClearDirty(pScrollView, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiPopupSetContentSize(pPopup, 120.0f, 260.0f) == XUI_OK &&
	               xuiWidgetGetDirtyFlags(pPopup) == 0u &&
	               xuiWidgetGetDirtyFlags(pPanel) == 0u &&
	               xuiWidgetGetDirtyFlags(pScrollView) == 0u,
	               "same content size stays clean");
	xuiWidgetClearDirty(pPopup, XUI_WIDGET_DIRTY_ALL);
	xuiWidgetClearDirty(pPanel, XUI_WIDGET_DIRTY_ALL);
	xuiWidgetClearDirty(pScrollView, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiPopupSetScrollbarStyle(pPopup, XUI_SCROLLBAR_MODE_COMPACT, 8.0f) == XUI_OK &&
	               xuiWidgetGetDirtyFlags(pPopup) == 0u &&
	               xuiWidgetGetDirtyFlags(pPanel) == 0u &&
	               xuiWidgetGetDirtyFlags(pScrollView) == 0u,
	               "same scrollbar style stays clean");
	XUI_TEST_CHECK(xuiInputViewport(pContext, 240, 180) == XUI_OK &&
	               xuiDispatchPendingEvents(pContext) == XUI_OK &&
	               xuiLayout(pContext) == XUI_OK,
	               "shrink viewport while popup is open");
	tPopupChanged = xuiPopupGetPopupRect(pPopup);
	XUI_TEST_CHECK(tPopupChanged.fX >= 0.0f && tPopupChanged.fY >= 0.0f &&
	               tPopupChanged.fX + tPopupChanged.fW <= 240.0f &&
	               tPopupChanged.fY + tPopupChanged.fH <= 180.0f &&
	               __xuiPopupNear(xuiWidgetGetRect(pPopup).fW, 240.0f) &&
	               __xuiPopupNear(xuiWidgetGetRect(pPopup).fH, 180.0f),
	               "open popup follows the resized viewport");
	XUI_TEST_CHECK(xuiInputViewport(pContext, 360, 260) == XUI_OK &&
	               xuiDispatchPendingEvents(pContext) == XUI_OK &&
	               xuiLayout(pContext) == XUI_OK,
	               "restore viewport while popup is open");
	tPopup = xuiPopupGetPopupRect(pPopup);
	XUI_TEST_CHECK(xuiWidgetSetRect(pOwner, (xui_rect_t){72.0f, 46.0f, 92.0f, 28.0f}) == XUI_OK &&
	               xuiLayout(pContext) == XUI_OK,
	               "move popup owner while open");
	tOwner = xuiWidgetGetWorldRect(pOwner);
	tPopupChanged = xuiPopupGetPopupRect(pPopup);
	XUI_TEST_CHECK(__xuiPopupNear(tPopupChanged.fX, tOwner.fX) &&
	               __xuiPopupNear(tPopupChanged.fY, tOwner.fY + tOwner.fH + 5.0f),
	               "open popup follows owner layout");
	XUI_TEST_CHECK(xuiWidgetSetRect(pOwner, (xui_rect_t){40.0f, 30.0f, 92.0f, 28.0f}) == XUI_OK &&
	               xuiLayout(pContext) == XUI_OK,
	               "restore popup owner geometry");
	tOwner = xuiWidgetGetWorldRect(pOwner);
	tPopup = xuiPopupGetPopupRect(pPopup);
	XUI_TEST_CHECK(xuiPopupSetAnchorRect(pPopup, (xui_rect_t){0, 0, -1, 20}) == XUI_ERROR_INVALID_ARGUMENT,
		"reject negative anchor width");
	XUI_TEST_CHECK(xuiPopupSetScrollbarStyle(pPopup, XUI_SCROLLBAR_MODE_COMPACT, 9.0f) == XUI_ERROR_INVALID_ARGUMENT,
		"reject oversized compact scrollbar API");
	iRet = xuiPopupSetMetrics(pPopup, 8.0f, 2.0f, 4.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set open popup metrics");
	tPopupChanged = xuiPopupGetPopupRect(pPopup);
	XUI_TEST_CHECK(tPopupChanged.fW > tPopup.fW && __xuiPopupNear(tPopupChanged.fH, tPopup.fH),
		"open metrics immediately replace geometry");
	iRet = xuiPopupSetMetrics(pPopup, 4.0f, 1.0f, 4.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore popup metrics");
	tPopupChanged = xuiPopupGetPopupRect(pPopup);
	XUI_TEST_CHECK(__xuiPopupNear(tPopupChanged.fW, tPopup.fW) && __xuiPopupNear(tPopupChanged.fH, tPopup.fH),
		"restored metrics restore geometry");

	iRet = __xuiPopupDispatchDown(pContext, tOwner.fX + 5.0f, tOwner.fY + 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && iOwnerDown == 1 && xuiPopupIsOpen(pPopup), "owner passthrough reaches owner");
	iRet = __xuiPopupDispatchUp(pContext, tOwner.fX + 5.0f, tOwner.fY + 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiPopupIsOpen(pPopup), "owner passthrough release keeps popup open");

	iRet = xuiInputPointerWheel(pContext, tPopup.fX + 20.0f, tPopup.fY + 20.0f, 0.0f, -1.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "wheel input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "wheel dispatch");
	iRet = xuiPopupGetScroll(pPopup, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiPopupNear(fOffsetX, 0.0f) && fOffsetY > 0.0f, "popup scroll");

	iRet = __xuiPopupDispatchDown(pContext, 320.0f, 220.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiPopupIsOpen(pPopup), "outside closes popup");
	XUI_TEST_CHECK(xuiGetFocusWidget(pContext) == pOwner, "focus restored");
	XUI_TEST_CHECK(iChanged >= 2, "change callback open close");

	iRet = xuiPopupSetOpen(pPopup, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiPopupIsOpen(pPopup), "reopen popup");
	iRet = xuiPopupGetScroll(pPopup, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiPopupNear(fOffsetX, 0.0f) && fOffsetY > 0.0f,
		"generic popup preserves scroll across close and reopen");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "escape input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiPopupIsOpen(pPopup), "escape closes popup");

	memset(&tAutoDesc, 0, sizeof(tAutoDesc));
	tAutoDesc.iSize = sizeof(tAutoDesc);
	tAutoDesc.pOwner = pOwner;
	tAutoDesc.iOutsidePolicy = XUI_POPUP_OUTSIDE_IGNORE;
	tAutoDesc.iOwnerPolicy = XUI_POPUP_OWNER_PASSTHROUGH;
	tAutoDesc.iEscapePolicy = XUI_POPUP_ESCAPE_CLOSE;
	tAutoDesc.iFocusPolicy = XUI_POPUP_FOCUS_NONE;
	iRet = xuiPopupCreate(pContext, &pAutoPopup, &tAutoDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pAutoPopup != NULL, "auto-size popup create");
	pContent = xuiPopupGetContentWidget(pAutoPopup);
	iRet = xuiWidgetSetRect(pContent, (xui_rect_t){0, 0, 90, 50});
	XUI_TEST_CHECK(iRet == XUI_OK, "auto-size initial content rect");
	iRet = xuiPopupGetContentSize(pAutoPopup, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiPopupNear(fOffsetX, 0.0f) && __xuiPopupNear(fOffsetY, 0.0f),
		"auto-size request remains zero");
	iRet = xuiPopupSetOpen(pAutoPopup, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "open auto-size popup");
	tPopupChanged = xuiPopupGetContentRect(pAutoPopup);
	XUI_TEST_CHECK(__xuiPopupNear(tPopupChanged.fW, 90.0f) && __xuiPopupNear(tPopupChanged.fH, 50.0f),
		"auto-size resolves initial content rect");
	iRet = xuiWidgetSetRect(pContent, (xui_rect_t){0, 0, 150, 70});
	XUI_TEST_CHECK(iRet == XUI_OK, "auto-size changed content rect");
	iRet = xuiPopupApplyPlacement(pAutoPopup);
	XUI_TEST_CHECK(iRet == XUI_OK, "reapply auto-size placement");
	tPopupChanged = xuiPopupGetContentRect(pAutoPopup);
	XUI_TEST_CHECK(__xuiPopupNear(tPopupChanged.fW, 150.0f) && __xuiPopupNear(tPopupChanged.fH, 70.0f),
		"auto-size re-resolves changed content rect");
	iRet = xuiPopupGetContentSize(pAutoPopup, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiPopupNear(fOffsetX, 0.0f) && __xuiPopupNear(fOffsetY, 0.0f),
		"auto-size request stays declarative after placement");
	iRet = xuiPopupSetOpen(pAutoPopup, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "close auto-size popup");
	xuiWidgetDestroy(pAutoPopup);
	pAutoPopup = NULL;

	iRet = xuiPopupSetClosePolicy(pPopup, XUI_POPUP_OUTSIDE_IGNORE, XUI_POPUP_OWNER_CLOSE, XUI_POPUP_ESCAPE_CLOSE);
	XUI_TEST_CHECK(iRet == XUI_OK, "owner close policy");
	iRet = xuiPopupSetOpen(pPopup, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiPopupIsOpen(pPopup), "reopen owner policy");
	tOwner = xuiWidgetGetWorldRect(pOwner);
	iRet = __xuiPopupDispatchDown(pContext, tOwner.fX + 5.0f, tOwner.fY + 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiPopupIsOpen(pPopup), "owner closes popup");

	iRet = xuiPopupSetClosePolicy(pPopup, XUI_POPUP_OUTSIDE_CLOSE, XUI_POPUP_OWNER_PASSTHROUGH, XUI_POPUP_ESCAPE_CLOSE);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore close policy");
	iRet = xuiPopupSetContentSize(pPopup, 100.0f, 80.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "small content size");
	iRet = xuiPopupSetMaxSize(pPopup, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear max size");
	iRet = xuiPopupSetAnchorRect(pPopup, (xui_rect_t){50.0f, 220.0f, 80.0f, 30.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "fallback anchor");
	iRet = xuiPopupSetDirection(pPopup, XUI_POPUP_DIRECTION_RIGHT_DOWN);
	XUI_TEST_CHECK(iRet == XUI_OK, "fallback direction");
	iRet = xuiPopupSetOpen(pPopup, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiPopupIsOpen(pPopup), "open fallback popup");
	tPopup = xuiPopupGetPopupRect(pPopup);
	XUI_TEST_CHECK(tPopup.fY < 220.0f, "vertical fallback");
	iRet = xuiPopupSetClosePolicy(pPopup, XUI_POPUP_OUTSIDE_IGNORE, XUI_POPUP_OWNER_TOGGLE, XUI_POPUP_ESCAPE_CLOSE);
	XUI_TEST_CHECK(iRet == XUI_OK, "owner toggle policy");
	tOwner = xuiWidgetGetWorldRect(pOwner);
	iRet = __xuiPopupDispatchDown(pContext, tOwner.fX + 5.0f, tOwner.fY + 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiPopupIsOpen(pPopup) && iOwnerDown == 2,
		"owner toggle closes and reaches owner");
	iRet = __xuiPopupDispatchUp(pContext, tOwner.fX + 5.0f, tOwner.fY + 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "owner toggle release");
	iRet = xuiPopupSetOpen(pPopup, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiPopupIsOpen(pPopup), "reopen after owner toggle");

	XUI_TEST_CHECK(xuiPopupSetMetrics(pPopup, XUI_LAYOUT_UNBOUNDED * 0.5f,
		XUI_LAYOUT_UNBOUNDED * 0.5f, 0.0f) == XUI_ERROR_INVALID_ARGUMENT,
		"reject API metrics whose combined geometry exceeds context limit");
	iRet = xuiPopupSetMargin(pPopup, 1000.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set margin larger than viewport");
	iRet = xuiPopupSetMetrics(pPopup, 1000.0f, 1000.0f, 4.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set metrics larger than viewport");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout clamped popup metrics");
	tPopup = xuiPopupGetPopupRect(pPopup);
	tViewport = xuiPopupGetViewportRect(pPopup);
	XUI_TEST_CHECK(tPopup.fX >= 0.0f && tPopup.fY >= 0.0f &&
		tPopup.fX + tPopup.fW <= 360.0f && tPopup.fY + tPopup.fH <= 260.0f,
		"oversized margin and metrics keep popup inside viewport");
	XUI_TEST_CHECK(tViewport.fW >= 1.0f && tViewport.fH >= 1.0f &&
		tViewport.fW <= tPopup.fW && tViewport.fH <= tPopup.fH,
		"oversized metrics keep a bounded content viewport");
	iRet = xuiPopupSetMargin(pPopup, 4.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore popup margin");
	iRet = xuiPopupSetMetrics(pPopup, 4.0f, 1.0f, 4.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore popup metrics after clamp test");

	iRet = xuiPopupSetClosePolicy(pPopup, XUI_POPUP_OUTSIDE_IGNORE, XUI_POPUP_OWNER_CLOSE, XUI_POPUP_ESCAPE_CLOSE);
	XUI_TEST_CHECK(iRet == XUI_OK, "destructive owner close policy");
	iRet = xuiPopupSetChange(pPopup, __xuiPopupDestroyChanged, &iChanged);
	XUI_TEST_CHECK(iRet == XUI_OK, "destructive change callback");
	tOwner = xuiWidgetGetWorldRect(pOwner);
	iRet = __xuiPopupDispatchDown(pContext, tOwner.fX + 5.0f, tOwner.fY + 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "owner close callback may destroy popup");
	pPopup = NULL;

cleanup:
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_popup_test passed\n");
	return 0;
}
