#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

#define CHECK(expr) do { \
	if ( !(expr) ) { \
		printf("line %d: %s\n", __LINE__, #expr); \
		goto cleanup; \
	} \
} while ( 0 )

static int check_focus(xui_context pContext, xui_widget pOuter, xui_widget pInner,
	xui_widget pTarget, const char* sCase, float fExpectedOuter, float fExpectedInner, int bVisible)
{
	float fOuter;
	float fInner;
	xui_rect_t tProbe;
	int bHit;
	int iRet = xuiSetFocusWidget(pContext, pTarget);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK || xuiGetFocusWidget(pContext) != pTarget ||
	     xuiScrollViewGetOffset(pOuter, &fOuter, NULL) != XUI_OK ||
	     xuiScrollViewGetOffset(pInner, &fInner, NULL) != XUI_OK ) {
		printf("%s: could not focus target or read offsets (status %d)\n", sCase, iRet);
		return 0;
	}
	tProbe = xuiWidgetGetWorldRect(xuiScrollViewGetViewportWidget(pInner));
	bHit = xuiHitTest(pContext, tProbe.fX + tProbe.fW - 4, tProbe.fY + 8,
		XUI_WIDGET_HIT_DEFAULT) == pTarget;
	printf("%s: outer=%g (want %g), inner=%g (want %g), hit=%d (want %d)\n",
		sCase, fOuter, fExpectedOuter, fInner, fExpectedInner, bHit, bVisible);
	return fOuter == fExpectedOuter && fInner == fExpectedInner && bHit == bVisible;
}

int main(void)
{
	xui_test_proxy_state_t tProxy;
	xui_context pContext = NULL;
	xui_widget pRoot, pOuter, pInner, pWide, pClip, pOverflow;
	xui_scroll_view_desc_t tDesc = {0};
	int bPassed;
	int iExit = 1;

	xuiTestProxyInit(&tProxy);
	CHECK(xuiCreate(&pContext) == XUI_OK);
	CHECK(xuiSetProxy(pContext, &tProxy.tProxy) == XUI_OK);
	CHECK(xuiInputViewport(pContext, 360, 160) == XUI_OK);
	CHECK(xuiWidgetCreate(pContext, &pRoot) == XUI_OK);
	CHECK(xuiSetRootWidget(pContext, pRoot) == XUI_OK);
	tDesc.iSize = sizeof(tDesc);
	tDesc.iPolicyX = XUI_SCROLLBAR_POLICY_HIDDEN;
	tDesc.iPolicyY = XUI_SCROLLBAR_POLICY_HIDDEN;
	tDesc.fContentWidth = 320;
	tDesc.fContentHeight = 50;
	CHECK(xuiScrollViewCreate(pContext, &pOuter, &tDesc) == XUI_OK);
	CHECK(xuiScrollViewCreate(pContext, &pInner, &tDesc) == XUI_OK);
	CHECK(xuiWidgetAddChild(pRoot, pOuter) == XUI_OK);
	CHECK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(pOuter), pInner) == XUI_OK);
	CHECK(xuiWidgetSetRect(pOuter, (xui_rect_t){12, 10, 100, 50}) == XUI_OK);
	CHECK(xuiWidgetSetRect(pInner, (xui_rect_t){120, 0, 80, 50}) == XUI_OK);
	CHECK(xuiWidgetCreate(pContext, &pWide) == XUI_OK);
	CHECK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(pInner), pWide) == XUI_OK);
	CHECK(xuiWidgetSetRect(pWide, (xui_rect_t){120, 4, 180, 20}) == XUI_OK);
	CHECK(xuiWidgetSetFocusable(pWide, 1) == XUI_OK);
	CHECK(xuiWidgetCreate(pContext, &pClip) == XUI_OK);
	CHECK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(pInner), pClip) == XUI_OK);
	CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){220, 0, 20, 40}) == XUI_OK);
	CHECK(xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_HIDDEN) == XUI_OK);
	CHECK(xuiWidgetCreate(pContext, &pOverflow) == XUI_OK);
	CHECK(xuiWidgetAddChild(pClip, pOverflow) == XUI_OK);
	CHECK(xuiWidgetSetRect(pOverflow, (xui_rect_t){40, 4, 24, 20}) == XUI_OK);
	CHECK(xuiWidgetSetFocusable(pOverflow, 1) == XUI_OK);
	CHECK(xuiLayout(pContext) == XUI_OK);
	CHECK(xuiScrollViewGetViewportRect(pOuter).fW == 100);
	CHECK(xuiScrollViewGetViewportRect(pInner).fW == 80);

	/* The inner view reveals the leading edge; the rest of the target is clipped. */
	CHECK(xuiScrollViewSetOffset(pInner, 150, 0) == XUI_OK);
	bPassed = check_focus(pContext, pOuter, pInner, pWide, "nested viewport clip", 100, 120, 1);
	CHECK(xuiScrollViewSetOffset(pOuter, 0, 0) == XUI_OK);
	CHECK(xuiScrollViewSetOffset(pInner, 0, 0) == XUI_OK);
	bPassed &= check_focus(pContext, pOuter, pInner, pOverflow, "fully clipped child", 0, 0, 0);
	CHECK(xuiSetFocusWidget(pContext, NULL) == XUI_OK);
	CHECK(xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_VISIBLE) == XUI_OK);
	CHECK(xuiLayout(pContext) == XUI_OK);
	CHECK(xuiScrollViewSetOffset(pOuter, 0, 0) == XUI_OK);
	CHECK(xuiScrollViewSetOffset(pInner, 0, 0) == XUI_OK);
	bPassed &= check_focus(pContext, pOuter, pInner, pOverflow, "visible overflow", 100, 204, 1);
	iExit = !bPassed;

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iExit;
}
