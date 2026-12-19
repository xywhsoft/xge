#include "xui.h"
#include "xui_test_recorder.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XUI_MSGTIP_TEST_FRACTIONAL_TEXT "ADB \xE8\xBF\x9E\xE6\x8E\xA5\xE5\xA4\xB1\xE8\xB4\xA5"
#define XUI_MSGTIP_TEST_EDGE_TEXT "12345678"

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_msgtip_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_msgtip_test_close_t {
	int iCount;
	int iExpired;
} xui_msgtip_test_close_t;

typedef struct xui_msgtip_test_destroy_t {
	xui_msgtip* ppTip;
	int iCount;
} xui_msgtip_test_destroy_t;

typedef struct xui_msgtip_test_reopen_t {
	size_t iReferences;
	int iCount;
	int bReopened;
} xui_msgtip_test_reopen_t;

static int __xuiMsgTipDispatchMove(xui_context pContext, float fX, float fY, uint32_t iButtons)
{
	int iRet;

	iRet = xuiInputPointerMove(pContext, fX, fY, iButtons);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiMsgTipDispatchDown(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiMsgTipDispatchClick(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = __xuiMsgTipDispatchMove(pContext, fX, fY, 0);
	if ( iRet == XUI_OK ) iRet = __xuiMsgTipDispatchDown(pContext, fX, fY);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	return iRet == XUI_OK ? xuiDispatchPendingEvents(pContext) : iRet;
}

static void __xuiMsgTipClose(xui_msgtip pTip, int bExpired, void* pUser)
{
	xui_msgtip_test_close_t* pClose;

	(void)pTip;
	pClose = (xui_msgtip_test_close_t*)pUser;
	if ( pClose != NULL ) {
		pClose->iCount++;
		pClose->iExpired = bExpired ? 1 : 0;
	}
}

static void __xuiMsgTipDestroyClose(xui_msgtip pTip, int bExpired, void* pUser)
{
	xui_msgtip_test_destroy_t* pDestroy = (xui_msgtip_test_destroy_t*)pUser;
	(void)bExpired;
	if ( pDestroy == NULL ) return;
	pDestroy->iCount++;
	xuiMsgTipDestroy(pTip);
	if ( pDestroy->ppTip != NULL ) *pDestroy->ppTip = NULL;
}

static bool __xuiMsgTipOwnerHold(const void* pOwner)
{
	++((xui_msgtip_test_reopen_t*)pOwner)->iReferences;
	return true;
}

static bool __xuiMsgTipOwnerDrop(const void* pOwner)
{
	--((xui_msgtip_test_reopen_t*)pOwner)->iReferences;
	return true;
}

static bool __xuiMsgTipOwnerCount(const void* pOwner, size_t* pCount)
{
	*pCount = ((const xui_msgtip_test_reopen_t*)pOwner)->iReferences;
	return true;
}

static bool __xuiMsgTipOwnerTrace(const void* pOwner, xrtownershipvisitor pVisit, void* pUser)
{
	(void)pOwner;
	(void)pVisit;
	(void)pUser;
	return true;
}

static void __xuiMsgTipReopenClose(xui_msgtip pTip, int bExpired, void* pUser)
{
	xui_msgtip_test_reopen_t* pReopen = pUser;
	++pReopen->iCount;
	pReopen->bReopened = !bExpired && !xuiMsgTipIsOpen(pTip) && pReopen->iReferences == 3 &&
		xuiMsgTipSetClose(pTip, NULL, NULL) == XUI_OK && pReopen->iReferences == 2 &&
		xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_INFO, "Reopened from pointer close", 0) == XUI_OK;
}

static int __xuiMsgTipTestUtf8Count(const char* sText)
{
	const unsigned char* p;
	int iCount;

	if ( sText == NULL ) {
		return 0;
	}
	p = (const unsigned char*)sText;
	iCount = 0;
	while ( *p != 0 ) {
		if ( (*p & 0xc0u) != 0x80u ) {
			iCount++;
		}
		p++;
	}
	return iCount;
}

static int __xuiMsgTipTestPrefixOfFractionalText(const char* sText)
{
	size_t iLen;

	if ( sText == NULL ) {
		return 0;
	}
	iLen = strlen(sText);
	if ( iLen > strlen(XUI_MSGTIP_TEST_FRACTIONAL_TEXT) ) {
		return 0;
	}
	return memcmp(XUI_MSGTIP_TEST_FRACTIONAL_TEXT, sText, iLen) == 0;
}

static int __xuiMsgTipTestFractionalMeasure(xui_test_hooks hooks, const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	static const float arrPrefixW[] = {
		0.0f, 7.498f, 15.498f, 21.997f, 29.993f, 43.993f, 57.632f, 71.270f, 84.908f
	};
	int iCount;

	(void)hooks;
	(void)pFont;
	if ( pSize == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSize->fX = 0.0f;
	pSize->fY = 18.0f;
	if ( __xuiMsgTipTestPrefixOfFractionalText(sText) ) {
		iCount = __xuiMsgTipTestUtf8Count(sText);
		if ( iCount >= 0 && iCount < (int)(sizeof(arrPrefixW) / sizeof(arrPrefixW[0])) ) {
			pSize->fX = arrPrefixW[iCount];
			return XUI_OK;
		}
	}
	pSize->fX = (sText != NULL) ? ((float)strlen(sText) * 7.0f) : 0.0f;
	return XUI_OK;
}

static xui_text_shape_proc g_xuiMsgTipTestShape;

static int __xuiMsgTipTestEdgeShape(xui_test_hooks hooks, const xui_text_item_t* pItem, xui_text_shape_t* pShape)
{
	int iRet = g_xuiMsgTipTestShape(hooks, pItem, pShape);
	if ( iRet == XUI_OK && pShape->iTextSize == sizeof(XUI_MSGTIP_TEST_EDGE_TEXT) - 1 &&
	     memcmp(pItem->sText, XUI_MSGTIP_TEST_EDGE_TEXT, pShape->iTextSize) == 0 ) {
		pShape->fWidth = 0.0f;
		for ( int i = 0; i < pShape->iClusterCount; ++i ) {
			pShape->pClusters[i].fAdvance = 10.6125f;
			pShape->fWidth += pShape->pClusters[i].fAdvance;
		}
	}
	return iRet;
}

static int __xuiMsgTipRectSame(xui_rect_t tA, xui_rect_t tB)
{
	return tA.fX == tB.fX && tA.fY == tB.fY && tA.fW == tB.fW && tA.fH == tB.fH;
}

static int __xuiMsgTipNarrowViewport(xui_context pContext, xui_widget pRoot, xui_msgtip pTip)
{
	static const struct { int iViewport, iMinTip, iMaxTip; } arrWidths[] = {
		{1, 1, 1}, {24, 24, 24}, {25, 25, 25}, {80, 80, 80},
		{92, 92, 92}, {116, 92, 92}, {140, 116, 116}, {640, 117, 140}
	};
	xui_msgtip_metrics_t tMetrics;
	int bPassed = 1;

	if ( xuiMsgTipGetMetrics(pTip, &tMetrics) != XUI_OK ) return 0;
	tMetrics.fMinWidth = 92;
	tMetrics.fMaxWidth = 140;
	tMetrics.fPaddingX = 16;
	if ( xuiMsgTipSetMetrics(pTip, &tMetrics) != XUI_OK ||
	     xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_INFO,
		"Narrow viewport text should still be drawn with its icon.", 0.0f) != XUI_OK ) return 0;
	for ( size_t i = 0; i < sizeof(arrWidths) / sizeof(arrWidths[0]); ++i ) {
		int iWidth = arrWidths[i].iViewport;
		xui_widget pWidget = xuiMsgTipGetWidget(pTip);
		if ( xuiInputViewport(pContext, iWidth, 420) != XUI_OK ||
		     (pRoot && xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, iWidth, 420}) != XUI_OK) ||
		     xuiUpdate(pContext, 0.0f) != XUI_OK || xuiRenderPrepare(pContext) != XUI_OK ) return 0;
		xui_rect_t tTip = xuiMsgTipGetTipRect(pTip);
		xui_rect_t tText = xuiMsgTipGetTextRect(pTip);
		xui_surface pCache = xuiWidgetGetCacheSurface(pWidget, xuiWidgetGetStateId(pWidget));
		int iTextDraws = pCache ? xuiTestSurfaceGetTextDrawCount(pCache) : 0;
		if ( tTip.fW < arrWidths[i].iMinTip || tTip.fW > arrWidths[i].iMaxTip ||
		     tTip.fX < 0 || tTip.fX + tTip.fW > iWidth ||
		     !__xuiMsgTipRectSame(tTip, xuiWidgetGetRect(pWidget)) ||
		     xuiHitTest(pContext, tTip.fX + tTip.fW * 0.5f, tTip.fY + tTip.fH * 0.5f,
			XUI_WIDGET_HIT_DEFAULT) != pWidget ||
		     (iWidth >= 80 && (tText.fW <= 0 || iTextDraws <= 0)) ) {
			printf("%s viewport %d: tip x %d, width %d (expected %d..%d), text width %d, text draws %d\n",
				pRoot ? "rooted" : "rootless", iWidth, tTip.fX, tTip.fW,
				arrWidths[i].iMinTip, arrWidths[i].iMaxTip, tText.fW, iTextDraws);
			bPassed = 0;
		}
	}
	return bPassed;
}

static int __xuiMsgTipViewportTransition(xui_context pContext, xui_widget pRoot, xui_msgtip pTip)
{
	xui_widget pWidget = xuiMsgTipGetWidget(pTip);
	int bPassed = 1;
	if ( xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_INFO, "Resize before the root is laid out", 0) != XUI_OK ||
	     xuiInputViewport(pContext, 8, 10) != XUI_OK || xuiUpdate(pContext, 0) != XUI_OK ) return 0;
	xui_rect_t tTip = xuiMsgTipGetTipRect(pTip);
	if ( tTip.fX < 0 || tTip.fY < 0 || tTip.fW != 8 || tTip.fH <= 0 || tTip.fY + tTip.fH > 10 ||
	     !__xuiMsgTipRectSame(tTip, xuiWidgetGetRect(pWidget)) ||
	     xuiHitTest(pContext, 4, tTip.fY, XUI_WIDGET_HIT_DEFAULT) != pWidget ) {
		printf("viewport resize with stale root: tip (%d,%d %dx%d)\n", tTip.fX, tTip.fY, tTip.fW, tTip.fH);
		bPassed = 0;
	}
	if ( xuiWidgetSetRect(pRoot, (xui_rect_t){100, 0, 400, 420}) != XUI_OK ||
	     xuiUpdate(pContext, 0) != XUI_OK ) return 0;
	tTip = xuiMsgTipGetTipRect(pTip);
	if ( tTip.fW != 0 || tTip.fH != 0 || !__xuiMsgTipRectSame(tTip, xuiWidgetGetRect(pWidget)) ||
	     !xuiMsgTipIsOpen(pTip) || xuiHitTest(pContext, 4, 4, XUI_WIDGET_HIT_DEFAULT) == pWidget ) {
		printf("root outside viewport: tip (%d,%d %dx%d)\n", tTip.fX, tTip.fY, tTip.fW, tTip.fH);
		bPassed = 0;
	}
	if ( xuiSetViewportSize(pContext, 0, 0) != XUI_OK || xuiUpdate(pContext, 0) != XUI_OK ) return 0;
	tTip = xuiMsgTipGetTipRect(pTip);
	if ( tTip.fW != 0 || tTip.fH != 0 || !xuiMsgTipIsOpen(pTip) ) {
		printf("empty viewport preserves open state but not geometry\n");
		bPassed = 0;
	}
	if ( xuiWidgetSetRect(pRoot, (xui_rect_t){40, 20, 400, 300}) != XUI_OK ||
	     xuiInputViewport(pContext, 300, 220) != XUI_OK || xuiUpdate(pContext, 0) != XUI_OK ) return 0;
	tTip = xuiMsgTipGetTipRect(pTip);
	if ( tTip.fX < 40 || tTip.fY < 20 || tTip.fX + tTip.fW > 300 || tTip.fY + tTip.fH > 220 ||
	     abs((tTip.fX * 2 + tTip.fW) - 340) > 1 ) {
		printf("root partially inside viewport: tip (%d,%d %dx%d)\n", tTip.fX, tTip.fY, tTip.fW, tTip.fH);
		bPassed = 0;
	}
	int iExpireCount = xuiMsgTipGetExpireCount(pTip);
	if ( xuiSetViewportSize(pContext, 0, 0) != XUI_OK ||
	     xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_INFO, "Open while view is empty", 0.25f) != XUI_OK ||
	     xuiUpdate(pContext, 0.375f) != XUI_OK ) return 0;
	tTip = xuiMsgTipGetTipRect(pTip);
	if ( xuiMsgTipIsOpen(pTip) || xuiMsgTipGetExpireCount(pTip) != iExpireCount + 1 || tTip.fW != 0 || tTip.fH != 0 ) {
		printf("tip opened in empty viewport: open=%d rect %dx%d\n", xuiMsgTipIsOpen(pTip), tTip.fW, tTip.fH);
		bPassed = 0;
	}
	return xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 640, 420}) == XUI_OK &&
		xuiInputViewport(pContext, 640, 420) == XUI_OK && xuiUpdate(pContext, 0) == XUI_OK && bPassed;
}

static int __xuiMsgTipIndependentPresses(xui_context pContext, xui_msgtip pTip)
{
	const int touch = XUI_POINTER_TYPE_TOUCH;
	const int left = XUI_POINTER_BUTTON_LEFT;
	xui_widget pWidget = xuiMsgTipGetWidget(pTip);
	int iCloseCount = xuiMsgTipGetCloseCount(pTip);
	if ( xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_INFO, "A valid release should close", 0) != XUI_OK ) return 0;
	xui_rect_t tTip = xuiMsgTipGetTipRect(pTip);
	int iX = tTip.fX + tTip.fW / 2, iY = tTip.fY + tTip.fH / 2;
	if ( xuiInputPointerDownEx(pContext, 41, touch, iX, iY, left, left) != XUI_OK ||
	     xuiInputPointerDownEx(pContext, 42, touch, iX + 1, iY, left, left) != XUI_OK ||
	     xuiDispatchPendingEvents(pContext) != XUI_OK ||
	     xuiSetPointerCaptureEx(pContext, 42, touch, pWidget) != XUI_OK ||
	     xuiInputPointerCancelEx(pContext, 42, touch) != XUI_OK ||
	     xuiDispatchPendingEvents(pContext) != XUI_OK ||
	     xuiGetPointerCaptureEx(pContext, 42, touch) != NULL ||
	     xuiInputPointerUpEx(pContext, 41, touch, iX, iY, left, 0) != XUI_OK ||
	     xuiDispatchPendingEvents(pContext) != XUI_OK ) return 0;
	int bPassed = !xuiMsgTipIsOpen(pTip) && xuiMsgTipGetCloseCount(pTip) == iCloseCount + 1;
	printf("independent tip contacts: valid release %s\n", bPassed ? "dismissed" : "ignored");
	return bPassed;
}

typedef struct xui_msgtip_test_timer_t {
	xui_context pContext;
	int iCallbacks;
	int iShowResult;
	int iUpdateResult;
} xui_msgtip_test_timer_t;

static void __xuiMsgTipExpireReopen(xui_msgtip pTip, int bExpired, void* pUser)
{
	xui_msgtip_test_timer_t* pTimer = pUser;
	if ( ++pTimer->iCallbacks == 1 && bExpired ) {
		pTimer->iShowResult = xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_INFO, "A newly opened tip", 0.25f);
		pTimer->iUpdateResult = xuiUpdate(pTimer->pContext, 1.0f);
	}
}

static int __xuiMsgTipNestedTimer(xui_context pContext, xui_msgtip pTip)
{
	xui_msgtip_test_timer_t tTimer = {pContext, 0, XUI_ERROR_INVALID_STATE, XUI_ERROR_INVALID_STATE};
	int iExpireCount = xuiMsgTipGetExpireCount(pTip);
	if ( xuiMsgTipSetClose(pTip, __xuiMsgTipExpireReopen, &tTimer) != XUI_OK ) return 0;
	int bSetup = xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_INFO, "Expires on first update", 0.25f) == XUI_OK;
	int iStatus = bSetup ? xuiUpdate(pContext, 1.0f) : XUI_ERROR_INVALID_STATE;
	int bPassed = iStatus == XUI_OK && tTimer.iCallbacks == 1 && tTimer.iShowResult == XUI_OK &&
		tTimer.iUpdateResult == XUI_OK && xuiMsgTipIsOpen(pTip) &&
		xuiMsgTipGetExpireCount(pTip) == iExpireCount + 1;
	printf("nested update: outer=%d nested=%d callbacks=%d open=%d\n",
		iStatus, tTimer.iUpdateResult, tTimer.iCallbacks, xuiMsgTipIsOpen(pTip));
	return xuiMsgTipSetClose(pTip, NULL, NULL) == XUI_OK && bPassed &&
		xuiUpdate(pContext, 0.375f) == XUI_OK && !xuiMsgTipIsOpen(pTip) &&
		xuiMsgTipGetExpireCount(pTip) == iExpireCount + 2;
}

static int __xuiMsgTipLayoutOomPreserves(xui_msgtip pTip)
{
	xallocationbudget* pBudget;
	xallocationscope tScope;
	xui_rect_t tTip;
	xui_rect_t tIcon;
	xui_rect_t tText;
	xui_rect_t tWidget;
	int iType;
	int iWrapLineCount;
	int iChangeCount;
	int iRet;
	int bResult;

	if ( pTip == NULL ) return 0;
	pBudget = NULL;
	memset(&tScope, 0, sizeof(tScope));
	tTip = xuiMsgTipGetTipRect(pTip);
	tIcon = xuiMsgTipGetIconRect(pTip);
	tText = xuiMsgTipGetTextRect(pTip);
	tWidget = xuiWidgetGetRect(xuiMsgTipGetWidget(pTip));
	iType = xuiMsgTipGetType(pTip);
	iWrapLineCount = xuiMsgTipGetWrapLineCount(pTip);
	iChangeCount = xuiMsgTipGetChangeCount(pTip);
	if ( iWrapLineCount <= 0 || !xrtAllocationBudgetCreate(1u, &pBudget) ) return 0;
	if ( !xrtAllocationBudgetEnter(pBudget, &tScope) ) {
		xrtAllocationBudgetFree(pBudget);
		return 0;
	}
	iRet = xuiMsgTipSetType(pTip,
		iType == XUI_MSGTIP_ICON_ERROR ? XUI_MSGTIP_ICON_INFO : XUI_MSGTIP_ICON_ERROR);
	(void)xrtAllocationBudgetLeave(&tScope);
	xrtAllocationBudgetFree(pBudget);
	bResult = iRet == XUI_ERROR_OUT_OF_MEMORY && xuiMsgTipGetType(pTip) == iType &&
		xuiMsgTipGetWrapLineCount(pTip) == iWrapLineCount &&
		xuiMsgTipGetChangeCount(pTip) == iChangeCount &&
		__xuiMsgTipRectSame(xuiMsgTipGetTipRect(pTip), tTip) &&
		__xuiMsgTipRectSame(xuiMsgTipGetIconRect(pTip), tIcon) &&
		__xuiMsgTipRectSame(xuiMsgTipGetTextRect(pTip), tText) &&
		__xuiMsgTipRectSame(xuiWidgetGetRect(xuiMsgTipGetWidget(pTip)), tWidget);
	return bResult;
}

int main(void)
{
	static const xrtownershipops tOwnerOps = {__xuiMsgTipOwnerCount, __xuiMsgTipOwnerTrace};
	xui_test_recorder_t tState;
	xui_msgtip_test_close_t tClose;
	xui_msgtip_test_destroy_t tDestroy;
	xui_msgtip_test_reopen_t tReopen = {1, 0, 0};
	const xui_callback_owner_t tCloseOwner = {{&tReopen, &tOwnerOps}, __xuiMsgTipOwnerHold, __xuiMsgTipOwnerDrop};
	xui_context pContext;
	xui_widget pRoot;
	xui_msgtip pTip;
	xui_msgtip pInvalidTip;
	xui_surface pCache;
	xui_surface pCustomIcon;
	xui_font pFont;
	xui_msgtip_desc_t tDesc;
	xui_msgtip_desc_t tInvalidDesc;
	xui_msgtip_metrics_t tMetrics;
	xui_msgtip_colors_t tColors;
	xui_rect_t tTip;
	xui_rect_t tIcon;
	xui_rect_t tText;
	int iLayer;
	int iZ;
	int iChangeBefore;
	int iFailed;
	int iRet;

	memset(&tClose, 0, sizeof(tClose));
	memset(&tDestroy, 0, sizeof(tDestroy));
	pContext = NULL;
	pRoot = NULL;
	pTip = NULL;
	pCache = NULL;
	pCustomIcon = NULL;
	pFont = NULL;
	iFailed = 0;
	xuiTestRecorderInit(&tState);
	g_xuiMsgTipTestShape = tState.hooks.textShape;
	tState.hooks.textShape = __xuiMsgTipTestEdgeShape;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 640.0f, 420.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");
	iRet = tState.hooks.fontLoadMemory(&tState.hooks, &pFont, "body", 4, 14.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");
	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	(void)xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 640.0f, 420.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = "Saved successfully. This intentionally long message wraps to validate the compact tip layout.";
	tDesc.pFont = pFont;
	tDesc.iType = XUI_MSGTIP_ICON_INFO;
	tDesc.fDuration = 0.0f;
	tInvalidDesc = tDesc;
	tInvalidDesc.iType = XUI_MSGTIP_ICON_ERROR + 1;
	pInvalidTip = (xui_msgtip)&tState;
	iRet = xuiMsgTipCreate(pContext, &pInvalidTip, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalidTip == NULL, "invalid create clears output");
	tInvalidDesc = tDesc;
	tInvalidDesc.bHasCustomIcon = 1;
	tInvalidDesc.pIconSurface = (xui_surface)&tState;
	tInvalidDesc.tIconSrc = (xui_rect_t){0, 0, 0, 16};
	pInvalidTip = (xui_msgtip)&tState;
	iRet = xuiMsgTipCreate(pContext, &pInvalidTip, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalidTip == NULL,
		"invalid custom icon create clears output");
	tInvalidDesc = tDesc;
	tInvalidDesc.tIconSrc.fX = INFINITY;
	pInvalidTip = (xui_msgtip)&tState;
	iRet = xuiMsgTipCreate(pContext, &pInvalidTip, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalidTip == NULL,
		"nonfinite icon source is rejected at creation");
	iRet = xuiMsgTipCreate(pContext, &pTip, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTip != NULL, "msgtip create");
	iRet = xuiMsgTipSetClose(pTip, __xuiMsgTipClose, &tClose);
	XUI_TEST_CHECK(iRet == XUI_OK, "close callback");
	XUI_TEST_CHECK(!xuiMsgTipIsOpen(pTip), "closed initially");
	XUI_TEST_CHECK(strcmp(xuiMsgTipGetText(pTip), tDesc.sText) == 0, "text getter");
	XUI_TEST_CHECK(xuiMsgTipGetDuration(pTip) == 0.0f, "zero descriptor duration stays sticky");
	iRet = xuiMsgTipGetColors(pTip, &tColors);
	XUI_TEST_CHECK(iRet == XUI_OK && tColors.iShadowColor == 0, "default shadow disabled");
	iRet = xuiMsgTipGetMetrics(pTip, &tMetrics);
	XUI_TEST_CHECK(iRet == XUI_OK, "default metrics get");
	{
		xui_msgtip_metrics_t tInvalidMetrics = tMetrics;
		tInvalidMetrics.fMaxWidth = tInvalidMetrics.fMinWidth - 1.0f;
		iRet = xuiMsgTipSetMetrics(pTip, &tInvalidMetrics);
		XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject inverted metrics");
	}
	iRet = xuiMsgTipSetDuration(pTip, -1.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject negative duration");
	iRet = xuiMsgTipSetDuration(pTip, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject infinite duration");
	iRet = xuiMsgTipSetType(pTip, XUI_MSGTIP_ICON_ERROR + 1);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject invalid type");
	iRet = xuiMsgTipSetIconSurface(pTip, NULL, (xui_rect_t){0, 0, -1, 1});
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject negative icon source");
	iRet = xuiMsgTipSetIconSurface(pTip, NULL, (xui_rect_t){NAN, 0, 1, 1});
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject nonfinite icon source");
	iChangeBefore = xuiMsgTipGetChangeCount(pTip);
	iRet = xuiMsgTipSetText(pTip, xuiMsgTipGetText(pTip));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipGetChangeCount(pTip) == iChangeBefore, "same text is no-op");
	XUI_TEST_CHECK(__xuiMsgTipLayoutOomPreserves(pTip),
	               "layout allocation failure preserves geometry and counters");

	iRet = xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_INFO, tDesc.sText, 0.1f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipIsOpen(pTip), "show");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	tTip = xuiMsgTipGetTipRect(pTip);
	tIcon = xuiMsgTipGetIconRect(pTip);
	tText = xuiMsgTipGetTextRect(pTip);
	XUI_TEST_CHECK(tTip.fW >= 92.0f && tTip.fW <= 360.0f && tTip.fH >= 40.0f, "tip rect");
	XUI_TEST_CHECK(tIcon.fW > 0.0f && tIcon.fH > 0.0f, "icon rect");
	XUI_TEST_CHECK(tText.fW > 40.0f && tText.fH > 12.0f, "text rect");
	XUI_TEST_CHECK(xuiMsgTipGetWrapLineCount(pTip) >= 1, "wrap line count");
	iRet = xuiInputViewport(pContext, 16.0f, 16.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tiny viewport");
	iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 16, 16});
	XUI_TEST_CHECK(iRet == XUI_OK, "tiny root");
	iRet = xuiUpdate(pContext, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tiny root sync");
	tTip = xuiMsgTipGetTipRect(pTip);
	tIcon = xuiMsgTipGetIconRect(pTip);
	tText = xuiMsgTipGetTextRect(pTip);
	XUI_TEST_CHECK(tTip.fX >= 0 && tTip.fY >= 0 &&
		tTip.fX + tTip.fW <= 16 && tTip.fY + tTip.fH <= 16,
		"tiny tip remains inside root");
	XUI_TEST_CHECK(tIcon.fX >= 0 && tIcon.fY >= 0 &&
		tIcon.fX + tIcon.fW <= tTip.fW && tIcon.fY + tIcon.fH <= tTip.fH &&
		tText.fX >= 0 && tText.fY >= 0 &&
		tText.fX + tText.fW <= tTip.fW && tText.fY + tText.fH <= tTip.fH,
		"tiny tip content remains bounded");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "tiny tip render");
	iRet = xuiInputViewport(pContext, 640.0f, 420.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore viewport");
	iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 640, 420});
	XUI_TEST_CHECK(iRet == XUI_OK, "restore root");
	iRet = xuiUpdate(pContext, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore root sync");
	tTip = xuiMsgTipGetTipRect(pTip);
	XUI_TEST_CHECK(tTip.fW >= 92 && tTip.fW <= 360,
		"restored tip uses normal width");
	iRet = xuiWidgetGetLayer(xuiMsgTipGetWidget(pTip), &iLayer, &iZ);
	XUI_TEST_CHECK(iRet == XUI_OK && iLayer == XUI_LAYER_TOOLTIP && iZ >= 100, "tooltip layer");
	XUI_TEST_CHECK(xuiWidgetGetVisible(xuiMsgTipGetWidget(pTip)) &&
		!xuiWidgetGetFocusable(xuiMsgTipGetWidget(pTip)) && !xuiWidgetGetTabStop(xuiMsgTipGetWidget(pTip)),
		"shown tip is visible but not a focus or tab target");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare");
	pCache = xuiWidgetGetCacheSurface(xuiMsgTipGetWidget(pTip), xuiWidgetGetStateId(xuiMsgTipGetWidget(pTip)));
	XUI_TEST_CHECK(pCache != NULL, "cache exists");
	XUI_TEST_CHECK(xuiTestSurfaceGetDrawCount(pCache) > 0, "tip rendered");
	XUI_TEST_CHECK(xuiTestSurfaceGetTextDrawCount(pCache) > 0, "text rendered");
	xuiTestRecorderResetTextCounters(&tState);
	iRet = xuiWidgetInvalidate(xuiMsgTipGetWidget(pTip), XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	XUI_TEST_CHECK(iRet == XUI_OK, "invalidate tip text");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tState.iLastTextDrawSize > 0, "tip lines use bounded text lengths");

	iRet = xuiUpdate(pContext, 0.05f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipIsOpen(pTip), "duration stays open");
	iRet = xuiUpdate(pContext, 0.06f);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiMsgTipIsOpen(pTip), "duration expires");
	XUI_TEST_CHECK(xuiMsgTipGetExpireCount(pTip) == 1 && tClose.iCount == 1 && tClose.iExpired == 1, "expire count");
	XUI_TEST_CHECK(!xuiWidgetGetVisible(xuiMsgTipGetWidget(pTip)) &&
		xuiHitTest(pContext, tTip.fX + tTip.fW / 2, tTip.fY + tTip.fH / 2, XUI_WIDGET_HIT_DEFAULT) == pRoot,
		"expired tip is hidden and does not intercept hits");

	iRet = xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_WAR, "Manual close", 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipIsOpen(pTip), "show sticky");
	iRet = xuiUpdate(pContext, 10.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipIsOpen(pTip), "sticky remains");
	tTip = xuiMsgTipGetTipRect(pTip);
	iRet = __xuiMsgTipDispatchDown(pContext, tTip.fX + tTip.fW * 0.5f, tTip.fY + tTip.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipIsOpen(pTip), "pointer down does not dismiss the tip");
	iRet = __xuiMsgTipDispatchMove(pContext, 0, 0, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext, 0, 0, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipIsOpen(pTip), "dragging out cancels tip dismissal");
	iRet = __xuiMsgTipDispatchDown(pContext, tTip.fX + tTip.fW * 0.5f, tTip.fY + tTip.fH * 0.5f);
	if ( iRet == XUI_OK ) iRet = xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_WAR, "Replacement", 0.0f);
	tTip = xuiMsgTipGetTipRect(pTip);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext, tTip.fX + tTip.fW * 0.5f,
		tTip.fY + tTip.fH * 0.5f, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipIsOpen(pTip), "old press cannot dismiss a replacement tip");
	iRet = __xuiMsgTipDispatchClick(pContext, tTip.fX + tTip.fW * 0.5f, tTip.fY + tTip.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiMsgTipIsOpen(pTip), "click closes");
	XUI_TEST_CHECK(xuiMsgTipGetCloseCount(pTip) == 1 && tClose.iCount == 2 && tClose.iExpired == 0, "close count");

	iRet = xuiTestSurfaceCreate(&tState, &pCustomIcon, 16, 16, XUI_SURFACE_ALPHA_PREMULTIPLIED);
	XUI_TEST_CHECK(iRet == XUI_OK && pCustomIcon != NULL, "custom icon create");
	iRet = xuiMsgTipSetIconSurface(pTip, pCustomIcon, (xui_rect_t){0, 0, 0, 16});
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT,
		"custom icon requires nonempty source");
	iRet = xuiMsgTipSetIconSurface(pTip, pCustomIcon, (xui_rect_t){0.0f, 0.0f, 16.0f, 16.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "custom icon set");
	iRet = xuiMsgTipGetMetrics(pTip, &tMetrics);
	XUI_TEST_CHECK(iRet == XUI_OK, "metrics get");
	tMetrics.fMinWidth = 160.0f;
	tMetrics.fMaxWidth = 280.0f;
	tMetrics.fOffsetY = -40.0f;
	iRet = xuiMsgTipSetMetrics(pTip, &tMetrics);
	XUI_TEST_CHECK(iRet == XUI_OK, "metrics set");
	iRet = xuiMsgTipGetColors(pTip, &tColors);
	XUI_TEST_CHECK(iRet == XUI_OK, "colors get");
	tColors.iBackgroundColor = XUI_COLOR_RGBA(28, 92, 70, 225);
	tColors.iIconColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	iRet = xuiMsgTipSetColors(pTip, &tColors);
	XUI_TEST_CHECK(iRet == XUI_OK, "colors set");
	iRet = xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_NONE, "Custom icon", 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipGetType(pTip) == XUI_MSGTIP_ICON_NONE, "custom show");
	tTip = xuiMsgTipGetTipRect(pTip);
	tIcon = xuiMsgTipGetIconRect(pTip);
	XUI_TEST_CHECK(tTip.fW >= 160.0f && tTip.fW <= 280.0f && tIcon.fW > 0.0f, "custom layout");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "custom icon render");
	pCache = xuiWidgetGetCacheSurface(xuiMsgTipGetWidget(pTip),
		xuiWidgetGetStateId(xuiMsgTipGetWidget(pTip)));
	XUI_TEST_CHECK(pCache != NULL, "custom icon cache");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetDrawCount(pCache) == 0,
		"unchanged borrowed msgtip icon reuses cache");
	{
		xui_layout_stats_t tWarm = {.iSize = sizeof(tWarm)};
		xui_layout_stats_t tAfter = {.iSize = sizeof(tAfter)};
		int iMeasureCount = xuiTestRecorderGetTextMeasureCount(&tState);
		XUI_TEST_CHECK(xuiGetLayoutStats(pContext, &tWarm) == XUI_OK, "read warm tip layout generation");
		for ( int i = 0; i < 128; ++i ) {
			XUI_TEST_CHECK(xuiMsgTipSetText(pTip, "Custom icon") == XUI_OK &&
				xuiUpdate(pContext, 0.0f) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK,
				"stable tip update");
		}
		XUI_TEST_CHECK(xuiGetLayoutStats(pContext, &tAfter) == XUI_OK && tAfter.iGeneration == tWarm.iGeneration &&
			xuiTestRecorderGetTextMeasureCount(&tState) == iMeasureCount && xuiTestSurfaceGetDrawCount(pCache) == 0,
			"128 unchanged tip updates do not remeasure, relayout or repaint");
	}
	iRet = tState.hooks.surfaceUpdateRGBA(&tState.hooks, pCustomIcon,
		(xui_rect_i_t){0, 0, 1, 1}, NULL, 0);
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetDrawCount(pCache) > 0,
		"borrowed msgtip icon generation rebuilds cache");
	iRet = xuiMsgTipSetDuration(pTip, 0.25f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipGetDuration(pTip) > 0.2f, "duration setter");
	iRet = xuiMsgTipUseBuiltinIcon(pTip);
	XUI_TEST_CHECK(iRet == XUI_OK, "builtin icon");
	XUI_TEST_CHECK(xuiMsgTipGetShowCount(pTip) == 4, "show count includes replacement");
	XUI_TEST_CHECK(xuiMsgTipGetChangeCount(pTip) > 0, "change count");

	tState.hooks.textMeasure = __xuiMsgTipTestFractionalMeasure;
	iRet = xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_ERROR, XUI_MSGTIP_TEST_FRACTIONAL_TEXT, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMsgTipIsOpen(pTip), "fractional show");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "fractional layout");
	tTip = xuiMsgTipGetTipRect(pTip);
	tText = xuiMsgTipGetTextRect(pTip);
	XUI_TEST_CHECK(tTip.fW >= 145.0f, "fractional tip width");
	XUI_TEST_CHECK(tText.fW >= 85.0f, "fractional text width");
	XUI_TEST_CHECK(xuiMsgTipGetWrapLineCount(pTip) == 1, "fractional no wrap");

	XUI_TEST_CHECK(xuiMsgTipGetMetrics(pTip, &tMetrics) == XUI_OK, "fractional wrap metrics get");
	tMetrics.fMinWidth = 118.0f;
	tMetrics.fMaxWidth = 118.0f;
	tMetrics.fPaddingX = 16.51f;
	XUI_TEST_CHECK(xuiMsgTipSetMetrics(pTip, &tMetrics) == XUI_OK &&
		xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_NONE, XUI_MSGTIP_TEST_EDGE_TEXT, 0.0f) == XUI_OK,
		"fractional wrap setup");
	tText = xuiMsgTipGetTextRect(pTip);
	XUI_TEST_CHECK(tText.fW == 84, "fractional padding leaves 84 drawable pixels");
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK, "fractional wrap render");
	pCache = xuiWidgetGetCacheSurface(xuiMsgTipGetWidget(pTip),
		xuiWidgetGetStateId(xuiMsgTipGetWidget(pTip)));
	if ( xuiMsgTipGetWrapLineCount(pTip) != 2 || pCache == NULL ||
	     xuiTestSurfaceGetTextDrawCount(pCache) != 2 ) {
		printf("xui_msgtip_test failed: measure and draw must wrap at the same snapped width (layout: %d, draw: %d)\n",
			xuiMsgTipGetWrapLineCount(pTip), xuiTestSurfaceGetTextDrawCount(pCache));
		iFailed = 1;
	}

	if ( !__xuiMsgTipNarrowViewport(pContext, pRoot, pTip) ) {
		printf("xui_msgtip_test failed: narrow viewport geometry\n");
		iFailed = 1;
	}
	XUI_TEST_CHECK(xuiSetRootWidget(pContext, NULL) == XUI_OK, "detach main root for overlay-only layout");
	int bRootlessViewport = __xuiMsgTipNarrowViewport(pContext, NULL, pTip);
	XUI_TEST_CHECK(xuiSetRootWidget(pContext, pRoot) == XUI_OK, "reattach main root");
	if ( !bRootlessViewport ) {
		printf("xui_msgtip_test failed: rootless viewport geometry\n");
		iFailed = 1;
	}

	iRet = xuiMsgTipSetCloseOwned(pTip, __xuiMsgTipReopenClose, &tReopen, &tCloseOwner);
	XUI_TEST_CHECK(iRet == XUI_OK && tReopen.iReferences == 2, "owned callback registration holds one reference");
	tTip = xuiMsgTipGetTipRect(pTip);
	iRet = __xuiMsgTipDispatchClick(pContext, tTip.fX + tTip.fW / 2, tTip.fY + tTip.fH / 2);
	XUI_TEST_CHECK(iRet == XUI_OK && tReopen.iCount == 1 && tReopen.bReopened && tReopen.iReferences == 1 &&
		xuiMsgTipIsOpen(pTip) && strcmp(xuiMsgTipGetText(pTip), "Reopened from pointer close") == 0,
		"pointer close retains its cleared callback through return and preserves the reentrant show");
	tTip = xuiMsgTipGetTipRect(pTip);
	iRet = __xuiMsgTipDispatchClick(pContext, tTip.fX + tTip.fW / 2, tTip.fY + tTip.fH / 2);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiMsgTipIsOpen(pTip) && tReopen.iCount == 1 && tReopen.iReferences == 1,
		"next pointer click closes the reopened tip without invoking the cleared callback");

	if ( !__xuiMsgTipViewportTransition(pContext, pRoot, pTip) ) iFailed = 1;
	if ( !__xuiMsgTipIndependentPresses(pContext, pTip) ) iFailed = 1;
	if ( !__xuiMsgTipNestedTimer(pContext, pTip) ) iFailed = 1;

	iRet = xuiMsgTipShow(pTip, XUI_MSGTIP_ICON_INFO, "Close then destroy", 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "show for destruction on close");
	tDestroy.ppTip = &pTip;
	iRet = xuiMsgTipSetClose(pTip, __xuiMsgTipDestroyClose, &tDestroy);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroying close callback set");
	iRet = xuiMsgTipClose(pTip);
	XUI_TEST_CHECK(iRet == XUI_OK && pTip == NULL && tDestroy.iCount == 1,
		"close callback may destroy msgtip");

cleanup:
	if ( pCustomIcon != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pCustomIcon);
	}
	if ( pTip != NULL ) {
		xuiMsgTipDestroy(pTip);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pFont != NULL ) {
		tState.hooks.fontDestroy(&tState.hooks, pFont);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_msgtip_test passed\n");
	return 0;
}
