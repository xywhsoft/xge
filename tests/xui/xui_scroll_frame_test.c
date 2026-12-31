#include "xui.h"
#include "xui_test_recorder.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_scroll_frame_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static int __xuiScrollFrameNear(float fA, float fB)
{
	float fD;

	fD = fA - fB;
	if ( fD < 0.0f ) {
		fD = -fD;
	}
	return fD < 0.01f;
}

static int __xuiScrollFrameRectContained(xui_rect_t tOuter, xui_rect_t tInner)
{
	return tInner.fX >= tOuter.fX && tInner.fY >= tOuter.fY &&
	       tInner.fX + tInner.fW <= tOuter.fX + tOuter.fW &&
	       tInner.fY + tInner.fH <= tOuter.fY + tOuter.fH;
}

static void __xuiScrollFrameChanged(xui_widget pWidget, float fOffsetX, float fOffsetY, void* pUser)
{
	int* pCount;

	(void)pWidget;
	(void)fOffsetX;
	(void)fOffsetY;
	pCount = (int*)pUser;
	if ( pCount != NULL ) {
		(*pCount)++;
	}
}

typedef struct xui_scroll_frame_reset_state_t {
	float fNotifiedY;
	int iCount;
	int iResult;
} xui_scroll_frame_reset_state_t;

static void __xuiScrollFrameResetOnChange(xui_widget pWidget, float fOffsetX,
	float fOffsetY, void* pUser)
{
	xui_scroll_frame_reset_state_t* pState = pUser;
	pState->fNotifiedY = fOffsetY;
	pState->iCount++;
	pState->iResult = xuiScrollFrameSetOffset(pWidget, fOffsetX, 0.0f);
}

static int __xuiScrollFrameCheckBars(xui_widget pFrame, const char* sPhase)
{
	xui_widget pHBar = xuiScrollFrameGetHScrollBarWidget(pFrame);
	xui_widget pVBar = xuiScrollFrameGetVScrollBarWidget(pFrame);
	xui_scroll_model_t tModel;
	float fMaxX, fMaxY, fHMax, fVMax, fHPage, fVPage;
	if ( xuiScrollFrameGetScrollSnapshot(pFrame, &tModel) != XUI_OK ||
	     xuiScrollModelGetMaxOffset(&tModel, &fMaxX, &fMaxY) != XUI_OK ||
	     xuiScrollBarGetRange(pHBar, NULL, &fHMax, &fHPage) != XUI_OK ||
	     xuiScrollBarGetRange(pVBar, NULL, &fVMax, &fVPage) != XUI_OK ) {
		printf("%s: failed to read frame and bars\n", sPhase);
		return 0;
	}
	float fHValue = xuiScrollBarGetValue(pHBar);
	float fVValue = xuiScrollBarGetValue(pVBar);
	if ( fHMax == fMaxX && fVMax == fMaxY && fHPage == tModel.tViewportRect.fW &&
	     fVPage == tModel.tViewportRect.fH && fHValue == tModel.fScrollX &&
	     fVValue == tModel.fScrollY ) return 1;
	printf("%s: bars max=(%.9g, %.9g) value=(%.9g, %.9g), model max=(%.9g, %.9g) value=(%.9g, %.9g)\n",
		sPhase, fHMax, fVMax, fHValue, fVValue, fMaxX, fMaxY, tModel.fScrollX, tModel.fScrollY);
	return 0;
}

enum {
	XUI_TEST_SCROLL_DRAG_TRANSFER,
	XUI_TEST_SCROLL_DRAG_REPLACE_EXTENT,
	XUI_TEST_SCROLL_DRAG_REPLACE_OFFSET,
	XUI_TEST_SCROLL_DRAG_REPLACE_DURING_LAYOUT,
	XUI_TEST_SCROLL_DRAG_PLAIN
};

typedef struct xui_scroll_frame_drag_state_t {
	xui_context pContext;
	xui_widget pFrame;
	xui_data_object pObject;
	int iCase;
	int iLeaves;
	int iContentResult;
	int iOffsetResult;
	int bConsistentAtLeave;
} xui_scroll_frame_drag_state_t;

static int __xuiScrollFrameDragSource(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_scroll_frame_drag_state_t* pState = pUser;
	if ( pEvent->iType != XUI_EVENT_DRAG_BEGIN ) return XUI_OK;
	return xuiDragBegin(pState->pContext, pWidget, pState->pObject, XUI_DRAG_EFFECT_COPY, XUI_DRAG_EFFECT_COPY);
}

static int __xuiScrollFrameDropTarget(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_scroll_frame_drag_state_t* pState = pUser;
	(void)pWidget;
	if ( pEvent->iType == XUI_EVENT_DRAG_ENTER || pEvent->iType == XUI_EVENT_DRAG_OVER )
		return xuiDragAccept(pState->pContext, XUI_DRAG_EFFECT_COPY);
	if ( pEvent->iType == XUI_EVENT_DRAG_LEAVE ) {
		pState->iLeaves++;
		pState->bConsistentAtLeave = __xuiScrollFrameCheckBars(pState->pFrame, "drag leave");
		if ( pState->iCase == XUI_TEST_SCROLL_DRAG_REPLACE_EXTENT )
			pState->iContentResult = xuiScrollFrameSetContentSize(pState->pFrame, 360.0f, 370.0f);
		if ( pState->iCase == XUI_TEST_SCROLL_DRAG_REPLACE_EXTENT || pState->iCase == XUI_TEST_SCROLL_DRAG_REPLACE_OFFSET ||
		     pState->iCase == XUI_TEST_SCROLL_DRAG_REPLACE_DURING_LAYOUT )
			pState->iOffsetResult = xuiScrollFrameSetOffset(pState->pFrame, 125.0f, 135.0f);
	}
	return XUI_OK;
}

static int __xuiScrollFrameCheckDragReentry(int iCase)
{
	xui_scroll_frame_drag_state_t tState = {.iCase = iCase};
	xui_scroll_frame_desc_t tDesc = {.iSize = sizeof(tDesc), .fContentWidth = 450, .fContentHeight = 460};
	xui_widget pRoot, pBar, pTarget;
	xui_rect_t tThumb, tWorld;
	xui_scroll_model_t tModel;
	const int iLeft = XUI_POINTER_BUTTON_LEFT;
	int bTransfer = iCase != XUI_TEST_SCROLL_DRAG_PLAIN;
	int bReplaceExtent = iCase == XUI_TEST_SCROLL_DRAG_REPLACE_EXTENT;
	int bReplaceOffset = iCase == XUI_TEST_SCROLL_DRAG_REPLACE_OFFSET;
	int bLayout = iCase == XUI_TEST_SCROLL_DRAG_REPLACE_DURING_LAYOUT;
	int iX, iY, iRet;
	int iFailed = 0;

	XUI_TEST_CHECK(xuiCreate(&tState.pContext) == XUI_OK &&
		xuiInputViewport(tState.pContext, 400, 240) == XUI_OK &&
		xuiWidgetCreate(tState.pContext, &pRoot) == XUI_OK && xuiSetRootWidget(tState.pContext, pRoot) == XUI_OK &&
		xuiScrollFrameCreate(tState.pContext, &tState.pFrame, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pRoot, tState.pFrame) == XUI_OK &&
		xuiWidgetSetRect(tState.pFrame, (xui_rect_t){10, 10, 140, 120}) == XUI_OK &&
		xuiWidgetCreate(tState.pContext, &pTarget) == XUI_OK && xuiWidgetAddChild(pRoot, pTarget) == XUI_OK &&
		xuiWidgetSetRect(pTarget, (xui_rect_t){220, 10, 100, 150}) == XUI_OK &&
		xuiLayout(tState.pContext) == XUI_OK, "scrollbar drag fixture");
	pBar = xuiScrollFrameGetHScrollBarWidget(tState.pFrame);
	XUI_TEST_CHECK(xuiWidgetSetDragEnabled(pBar, bTransfer) == XUI_OK && xuiWidgetSetDropEnabled(pTarget, 1) == XUI_OK &&
		xuiWidgetSetEventCallback(pBar, __xuiScrollFrameDragSource, &tState) == XUI_OK &&
		xuiWidgetSetEventCallback(pTarget, __xuiScrollFrameDropTarget, &tState) == XUI_OK &&
		xuiDataObjectCreateOwned(&tState.pObject) == XUI_OK, "install scrollbar drag callbacks");
	tThumb = xuiScrollBarGetThumbRect(pBar);
	tWorld = xuiWidgetGetWorldRect(pBar);
	iX = (int)(tWorld.fX + tThumb.fX + tThumb.fW / 2);
	iY = (int)(tWorld.fY + tThumb.fY + tThumb.fH / 2);
	XUI_TEST_CHECK(xuiInputPointerDown(tState.pContext, iX, iY, iLeft, iLeft) == XUI_OK &&
		xuiDispatchPendingEvents(tState.pContext) == XUI_OK && xuiGetPointerCapture(tState.pContext) == pBar &&
		xuiScrollBarGetActivePart(pBar) == XUI_SCROLLBAR_PART_THUMB, "press and capture scrollbar thumb");
	XUI_TEST_CHECK(xuiScrollFrameSetContentSize(tState.pFrame, 450.0f, 460.0f) == XUI_OK &&
		xuiGetPointerCapture(tState.pContext) == pBar, "unchanged content does not cancel capture");
	if ( bTransfer ) {
		XUI_TEST_CHECK(xuiInputPointerMove(tState.pContext, 240, 40, iLeft) == XUI_OK &&
			xuiDispatchPendingEvents(tState.pContext) == XUI_OK && xuiDragIsActive(tState.pContext),
			"start real drag transfer from captured scrollbar");
	}
	if ( bLayout ) {
		iRet = xuiWidgetSetRect(tState.pFrame, (xui_rect_t){10, 10, 180, 150});
		if ( iRet == XUI_OK ) iRet = xuiLayout(tState.pContext);
	} else {
		iRet = bReplaceOffset ? xuiScrollFrameSetOffset(tState.pFrame, 20.0f, 30.0f) :
			xuiScrollFrameSetContentSize(tState.pFrame, 500.0f, 520.0f);
	}
	XUI_TEST_CHECK(xuiScrollFrameGetScrollSnapshot(tState.pFrame, &tModel) == XUI_OK, "read frame after drag cancellation");
	printf("scrollbar drag case %d: status=%d leaves=%d consistent-at-leave=%d nested=(%d, %d) final=(%g, %g; %g, %g)\n",
		iCase, iRet, tState.iLeaves, tState.bConsistentAtLeave, tState.iContentResult, tState.iOffsetResult,
		tModel.fContentWidth, tModel.fContentHeight, tModel.fScrollX, tModel.fScrollY);
	XUI_TEST_CHECK(tState.iLeaves == bTransfer && !xuiDragIsActive(tState.pContext) && !xuiGetPointerCapture(tState.pContext) &&
		xuiScrollBarGetActivePart(pBar) == XUI_SCROLLBAR_PART_NONE, "drag and thumb capture cancel exactly once");
	XUI_TEST_CHECK(__xuiScrollFrameCheckBars(tState.pFrame, "after drag cancellation") && (!bTransfer || tState.bConsistentAtLeave),
		"drag callback observes coherent state and leaves both bars coherent");
	if ( !bReplaceExtent && !bReplaceOffset && !bLayout ) {
		XUI_TEST_CHECK(iRet == XUI_OK && tModel.fContentWidth == 500.0f && tModel.fContentHeight == 520.0f,
			"ordinary drag cancellation commits the new extent");
	} else {
		XUI_TEST_CHECK(iRet == (bLayout ? XUI_OK : XUI_ERROR_INVALID_STATE) &&
			tState.iContentResult == XUI_OK && tState.iOffsetResult == XUI_OK &&
			tModel.fContentWidth == (bReplaceExtent ? 360.0f : 450.0f) &&
			tModel.fContentHeight == (bReplaceExtent ? 370.0f : 460.0f) &&
			tModel.fScrollX == 125.0f && tModel.fScrollY == 135.0f,
			"nested scroll update wins over superseded outer update");
		if ( bLayout ) {
			tWorld = xuiWidgetGetWorldRect(xuiScrollFrameGetViewportWidget(tState.pFrame));
			XUI_TEST_CHECK(tWorld.fW == 172.0f && tWorld.fH == 142.0f &&
				tModel.tViewportRect.fW == tWorld.fW && tModel.tViewportRect.fH == tWorld.fH,
				"superseded layout retries with the new viewport and nested offset");
		}
		xui_scroll_model_t tAfterLayout;
		XUI_TEST_CHECK(xuiLayout(tState.pContext) == XUI_OK &&
			xuiScrollFrameGetScrollSnapshot(tState.pFrame, &tAfterLayout) == XUI_OK &&
			tAfterLayout.fContentWidth == tModel.fContentWidth && tAfterLayout.fContentHeight == tModel.fContentHeight &&
			tAfterLayout.fScrollX == tModel.fScrollX && tAfterLayout.fScrollY == tModel.fScrollY &&
			__xuiScrollFrameCheckBars(tState.pFrame, "layout after nested scroll"),
			"layout preserves the nested winner and both bar ranges");
	}
cleanup:
	if ( tState.pContext ) xuiDestroy(tState.pContext);
	if ( tState.pObject ) xuiDataObjectRelease(tState.pObject);
	return iFailed;
}

typedef struct xui_scroll_frame_destroy_state_t {
	xui_widget* ppWidget;
	int iCount;
} xui_scroll_frame_destroy_state_t;

static void __xuiScrollFrameDestroyOnChange(xui_widget pWidget, float fOffsetX,
	float fOffsetY, void* pUser)
{
	xui_scroll_frame_destroy_state_t* pState = (xui_scroll_frame_destroy_state_t*)pUser;

	(void)fOffsetX;
	(void)fOffsetY;
	if ( pState != NULL ) {
		pState->iCount++;
		xuiWidgetDestroy(pWidget);
		if ( pState->ppWidget != NULL ) *pState->ppWidget = NULL;
	}
}

static int __xuiScrollFrameDispatchWheel(xui_context pContext, float fX, float fY, float fWheelY)
{
	int iRet;

	iRet = xuiInputPointerWheel(pContext, fX, fY, 0.0f, fWheelY, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static void resetWheelValue(xui_widget widget, float value, void* user)
{
	int* calls = user;
	++*calls;
	if (value == 95) xuiScrollBarSetValue(widget, 100);
	else if (value == 5) xuiSliderSetValue(widget, 0);
	else if (value == 7) xuiNumericInputSetValue(widget, 0);
	else *calls = -1;
}

static void resetWheelRange(xui_widget widget, float start, float end, void* user)
{
	int* calls = user;
	++*calls;
	if (start == 30 && end == 75) xuiRangeSliderSetValues(widget, 25, 75);
	else *calls = -1;
}

static int checkWheelControls(xui_context context, xui_widget frame)
{
	xui_widget child[4];
	int calls[4] = {0}, iFailed = 0;
	xui_numeric_input_desc_t numeric = {.iSize=sizeof(numeric), .fMax=100, .fStep=7};
	xui_slider_desc_t slider = {.iSize=sizeof(slider), .fMax=100, .fStep=5};
	xui_range_slider_desc_t range = {.iSize=sizeof(range), .fMax=100, .fStep=5,
		.fStart=25, .fEnd=75, .fMaxInterval=50};
	xui_scrollbar_desc_t bar = {.iSize=sizeof(bar), .fMax=100, .fValue=100, .fSmallStep=5};
	XUI_TEST_CHECK(xuiSliderCreate(context, &child[0], &slider) == XUI_OK &&
		xuiRangeSliderCreate(context, &child[1], &range) == XUI_OK &&
		xuiScrollBarCreate(context, &child[2], &bar) == XUI_OK &&
		xuiNumericInputCreate(context, &child[3], &numeric) == XUI_OK, "nested wheel controls");
	for (int i = 0; i < 4; ++i) {
		XUI_TEST_CHECK(xuiWidgetAddChild(xuiScrollFrameGetViewportWidget(frame), child[i]) == XUI_OK &&
			xuiWidgetSetRect(child[i], (xui_rect_t){4, 4 + 26*i, 96, 22}) == XUI_OK, "wheel child");
	}
	XUI_TEST_CHECK(xuiLayout(context) == XUI_OK &&
		xuiSliderSetChange(child[0], resetWheelValue, &calls[0]) == XUI_OK &&
		xuiRangeSliderSetChange(child[1], resetWheelRange, &calls[1]) == XUI_OK &&
		xuiScrollBarSetChange(child[2], resetWheelValue, &calls[2]) == XUI_OK &&
		xuiNumericInputSetChange(child[3], resetWheelValue, &calls[3]) == XUI_OK, "wheel callbacks");

	/* An interval limit blocks a thumb just like a numeric endpoint. A callback
	 * that restores the previous value must not send the same notch to the parent. */
	for (int i = 0; i < 4; ++i) {
		for (int consumed = 0; consumed <= 1; ++consumed) {
			float offset;
			XUI_TEST_CHECK(xuiScrollFrameSetOffset(frame, 0, 20) == XUI_OK, "reset scroll");
			xui_rect_t r = xuiWidgetGetWorldRect(child[i]);
			XUI_TEST_CHECK(__xuiScrollFrameDispatchWheel(context, r.fX+10, r.fY+10, consumed ? 1 : -1) == XUI_OK &&
				xuiScrollFrameGetOffset(frame, NULL, &offset) == XUI_OK, "dispatch child wheel");
			if (offset != (consumed ? 20 : 40) || calls[i] != consumed) {
				printf("wheel control=%d consumed=%d parent=%g calls=%d\n", i, consumed, offset, calls[i]);
				iFailed = 1;
			}
		}
	}
cleanup:
	return iFailed;
}

static int __xuiScrollFrameDispatchDrag(xui_context pContext, float fStartX, float fStartY, float fEndX, float fEndY)
{
	int iRet;

	iRet = xuiInputPointerMove(pContext, fStartX, fStartY, 0);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerDown(pContext, fStartX, fStartY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerMove(pContext, fEndX, fEndY, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerUp(pContext, fEndX, fEndY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiScrollFrameRender(xui_context pContext, xui_surface pTarget)
{
	xui_rect_i_t tFullRect;

	tFullRect = (xui_rect_i_t){0, 0, 320, 260};
	return xuiRender(pContext, pTarget, &tFullRect, 1);
}

static int __xuiScrollFrameCheckHiddenOffset(void)
{
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pHost = NULL;
	xui_widget pFrame = NULL;
	xui_scroll_frame_desc_t tDesc = {.iSize=sizeof(tDesc), .fContentWidth=300, .fContentHeight=270};
	float fX = 0, fY = 0;
	int iFailed = 0;

	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK && xuiSetViewportSize(pContext, 500, 380) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetCreate(pContext, &pHost) == XUI_OK && xuiWidgetAddChild(pRoot, pHost) == XUI_OK &&
		xuiWidgetSetRect(pHost, (xui_rect_t){0,0,450,350}) == XUI_OK &&
		xuiScrollFrameCreate(pContext, &pFrame, &tDesc) == XUI_OK && xuiWidgetAddChild(pHost, pFrame) == XUI_OK &&
		xuiWidgetSetSizeMode(pFrame, XUI_SIZE_FIXED, XUI_SIZE_FIXED) == XUI_OK &&
		xuiWidgetSetPreferredSize(pFrame, (xui_vec2_t){400,330}) == XUI_OK &&
		xuiWidgetSetRect(pFrame, (xui_rect_t){0,0,400,330}) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiWidgetGetRect(pFrame).fW == 400 && xuiWidgetGetRect(pFrame).fH == 330, "initialize wide viewport");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pHost, 0) == XUI_OK &&
		xuiWidgetSetPreferredSize(pFrame, (xui_vec2_t){200,110}) == XUI_OK &&
		xuiWidgetSetRect(pFrame, (xui_rect_t){0,0,200,110}) == XUI_OK &&
		xuiScrollFrameSetOffset(pFrame, 80, 90) == XUI_OK &&
		xuiScrollFrameGetOffset(pFrame, &fX, &fY) == XUI_OK && fX == 0 && fY == 0 &&
		xuiScrollFrameSetOffset(pFrame, NAN, 0) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiWidgetSetVisible(pHost, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiScrollFrameGetOffset(pFrame, &fX, &fY) == XUI_OK && fX == 80 && fY == 90,
		"hidden resize restores the latest valid absolute offset");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pHost, 0) == XUI_OK &&
		xuiScrollFrameSetOffset(pFrame, 90, 110) == XUI_OK && xuiScrollFrameSetOffset(pFrame, 0, 0) == XUI_OK &&
		xuiWidgetSetVisible(pHost, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiScrollFrameGetOffset(pFrame, &fX, &fY) == XUI_OK && fX == 0 && fY == 0,
		"explicit zero supersedes the deferred offset");
	XUI_TEST_CHECK(xuiScrollFrameGetChangeCount(pFrame) == 0, "arranging pending offsets is silent");

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

int main(void)
{
	xui_test_recorder_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pFrame;
	xui_widget pHBar;
	xui_widget pVBar;
	xui_widget pFooter;
	xui_widget pInvalid;
	xui_widget pOuter;
	xui_widget pInner;
	xui_widget pDestroyFrame;
	xui_surface pTarget;
	xui_scroll_frame_desc_t tDesc;
	xui_scroll_frame_desc_t tAuxDesc;
	xui_scroll_frame_destroy_state_t tDestroy;
	xui_event_t tEvent;
	xui_accessible_node_t tNode = {0};
	xui_layout_stats_t tLayoutStats;
	xui_rect_t tViewport;
	xui_rect_t tHBar;
	xui_rect_t tVBar;
	xui_rect_t tCorner;
	xui_rect_t tFrameContent;
	xui_rect_t tViewportWorld;
	xui_rect_t tFooterBefore;
	xui_rect_t tFooterAfter;
	xui_vec2_t tMeasured;
	float fOffsetX;
	float fOffsetY;
	float fHintWidth;
	float fHintHeight;
	float fMaxX;
	float fMaxY;
	float fBeforeX;
	float fBeforeY;
	float fMetricA;
	float fMetricB;
	float fMetricC;
	int iChanged;
	int iFailed;
	int iAuditFailures = 0;
	int iReset;
	int iRet;

	pContext = NULL;
	pRoot = NULL;
	pFrame = NULL;
	pFooter = NULL;
	pInvalid = NULL;
	pOuter = NULL;
	pInner = NULL;
	pDestroyFrame = NULL;
	pTarget = NULL;
	iChanged = 0;
	iFailed = 0;
	memset(&tDestroy, 0, sizeof(tDestroy));
	xuiTestRecorderInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 320.0f, 260.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 320.0f, 260.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.fContentWidth = 240.0f;
	tDesc.fContentHeight = 220.0f;
	tDesc.iPolicyX = XUI_SCROLLBAR_POLICY_AUTO;
	tDesc.iPolicyY = XUI_SCROLLBAR_POLICY_AUTO;
	tDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_FULL;
	tDesc.iWheelAxis = XUI_WHEEL_AXIS_VERTICAL;
	tDesc.iCornerMode = XUI_SCROLL_FRAME_CORNER_GRIP;
	tDesc.bContentDragEnabled = 1;
	tDesc.fScrollbarSize = 16.0f;
	tDesc.fWheelStep = 20.0f;
	tDesc.fViewportWidth = 120.0f;
	tDesc.fViewportHeight = 100.0f;
	tDesc.fOffsetX = 7.0f;
	tDesc.fOffsetY = 11.0f;
	pInvalid = (xui_widget)(void*)1;
	iRet = xuiScrollFrameCreate(NULL, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject invalid context");
	iRet = xuiScrollFrameCreate(pContext, &pFrame, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pFrame != NULL, "frame create");
	iAuditFailures += !__xuiScrollFrameCheckBars(pFrame, "new frame before first layout");
	XUI_TEST_CHECK(xuiScrollFrameSetOffset(pFrame, 0.0f, 0.0f) == XUI_OK,
		"reset descriptor offset before remaining frame tests");
	tAuxDesc = tDesc;
	tAuxDesc.fContentWidth = INFINITY;
	pInvalid = (xui_widget)(void*)1;
	iRet = xuiScrollFrameCreate(pContext, &pInvalid, &tAuxDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"invalid descriptor clears frame output");
	tAuxDesc = tDesc;
	tAuxDesc.iPolicyX = 99;
	pInvalid = (xui_widget)(void*)1;
	iRet = xuiScrollFrameCreate(pContext, &pInvalid, &tAuxDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"invalid frame policy is rejected");
	iRet = xuiScrollFrameSetWheelStep(pFrame, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && __xuiScrollFrameNear(xuiScrollFrameGetWheelStep(pFrame), 20.0f),
		"reject infinite wheel step without mutation");
	iRet = xuiScrollFrameGetMetrics(pFrame, &fMetricA, &fMetricB, &fMetricC);
	XUI_TEST_CHECK(iRet == XUI_OK, "get initial metrics");
	iRet = xuiScrollFrameSetMetrics(pFrame, NAN, fMetricB, fMetricC);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject nan frame metrics");
	iRet = xuiScrollFrameGetMetrics(pFrame, &fBeforeX, &fBeforeY, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && fBeforeX == fMetricA && fBeforeY == fMetricB,
		"invalid frame metrics preserve state");
	iRet = xuiWidgetMeasure(pFrame, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(tMeasured.fX, 120.0f) && __xuiScrollFrameNear(tMeasured.fY, 100.0f), "content extent does not define desired viewport");
	iRet = xuiWidgetMeasure(pFrame, (xui_vec2_t){80.0f, 60.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(tMeasured.fX, 80.0f) &&
		__xuiScrollFrameNear(tMeasured.fY, 60.0f),
		"frame desired viewport honors finite constraints");
	iRet = xuiScrollFrameGetViewportHint(pFrame, &fHintWidth, &fHintHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(fHintWidth, 120.0f) && __xuiScrollFrameNear(fHintHeight, 100.0f), "viewport hint get");
	iRet = xuiScrollFrameSetContentSize(pFrame, 2400.0f, 2200.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "large content extent");
	iRet = xuiWidgetMeasure(pFrame, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(tMeasured.fX, 120.0f) && __xuiScrollFrameNear(tMeasured.fY, 100.0f), "large extent keeps desired viewport");
	iRet = xuiScrollFrameSetContentSize(pFrame, 240.0f, 220.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore content extent");
	iRet = xuiWidgetAddChild(pRoot, pFrame);
	XUI_TEST_CHECK(iRet == XUI_OK, "add frame");
	xuiWidgetSetRect(pFrame, (xui_rect_t){10.0f, 10.0f, 120.0f, 100.0f});
	iRet = xuiScrollFrameSetChange(pFrame, __xuiScrollFrameChanged, &iChanged);
	XUI_TEST_CHECK(iRet == XUI_OK, "change callback");

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 320, 260, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "update");
	iRet = __xuiScrollFrameRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "render");

	XUI_TEST_CHECK(xuiScrollFrameIsHScrollBarVisible(pFrame), "hbar visible");
	XUI_TEST_CHECK(xuiScrollFrameIsVScrollBarVisible(pFrame), "vbar visible");
	XUI_TEST_CHECK(xuiScrollFrameIsCornerVisible(pFrame), "corner visible");
	tViewport = xuiScrollFrameGetViewportRect(pFrame);
	tHBar = xuiScrollFrameGetHScrollBarRect(pFrame);
	tVBar = xuiScrollFrameGetVScrollBarRect(pFrame);
	tCorner = xuiScrollFrameGetCornerRect(pFrame);
	XUI_TEST_CHECK(__xuiScrollFrameNear(tViewport.fW, 104.0f) && __xuiScrollFrameNear(tViewport.fH, 84.0f), "viewport reserve");
	XUI_TEST_CHECK(__xuiScrollFrameNear(tHBar.fH, 16.0f) && __xuiScrollFrameNear(tVBar.fW, 16.0f), "bar thickness");
	XUI_TEST_CHECK(__xuiScrollFrameNear(tCorner.fW, 16.0f) && __xuiScrollFrameNear(tCorner.fH, 16.0f), "corner size");
	iRet = xuiScrollFrameSetMetrics(pFrame, XUI_LAYOUT_UNBOUNDED, fMetricB, fMetricC);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	tFrameContent = xuiWidgetGetContentRect(pFrame);
	tViewport = xuiScrollFrameGetViewportRect(pFrame);
	tHBar = xuiScrollFrameGetHScrollBarRect(pFrame);
	tVBar = xuiScrollFrameGetVScrollBarRect(pFrame);
	tCorner = xuiScrollFrameGetCornerRect(pFrame);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		__xuiScrollFrameRectContained(tFrameContent, tViewport) &&
		__xuiScrollFrameRectContained(tFrameContent, tHBar) &&
		__xuiScrollFrameRectContained(tFrameContent, tVBar) &&
		__xuiScrollFrameRectContained(tFrameContent, tCorner),
		"maximum legal scrollbar thickness stays inside frame geometry");
	iRet = xuiScrollFrameSetMetrics(pFrame, fMetricA, fMetricB, fMetricC);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	tViewport = xuiScrollFrameGetViewportRect(pFrame);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(tViewport.fW, 104.0f) &&
		__xuiScrollFrameNear(tViewport.fH, 84.0f), "restore ordinary frame metrics");
	iRet = xuiScrollModelGetMaxOffset(xuiScrollFrameGetModel(pFrame), &fMaxX, &fMaxY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(fMaxX, 136.0f) && __xuiScrollFrameNear(fMaxY, 136.0f), "model max offset");
	xui_scroll_model_t tFrameSnapshot;
	iRet = xuiScrollFrameGetScrollSnapshot(pFrame, &tFrameSnapshot);
	XUI_TEST_CHECK(iRet == XUI_OK && tFrameSnapshot.tViewportRect.fW == tViewport.fW &&
		tFrameSnapshot.fContentWidth == 240.0f && tFrameSnapshot.fContentHeight == 220.0f,
		"snapshot contains the arranged frame and content extent");
	iRet = xuiScrollFrameSetContentSize(pFrame, XUI_LAYOUT_UNBOUNDED,
		XUI_LAYOUT_UNBOUNDED);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetOffset(pFrame,
		XUI_LAYOUT_UNBOUNDED - 512.0f, XUI_LAYOUT_UNBOUNDED - 512.0f);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameScrollBy(pFrame,
		XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED);
	if ( iRet == XUI_OK ) iRet = xuiScrollModelGetMaxOffset(
		xuiScrollFrameGetModel(pFrame), &fMaxX, &fMaxY);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame,
		&fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && fOffsetX == fMaxX && fOffsetY == fMaxY,
		"wide relative scroll saturates at the content boundary");
	iAuditFailures += !__xuiScrollFrameCheckBars(pFrame, "content growth before layout");
	XUI_TEST_CHECK(tFrameSnapshot.fContentHeight == 220.0f && tFrameSnapshot.fScrollY != fOffsetY,
		"frame changes do not modify the earlier snapshot");
	iRet = xuiScrollFrameSetContentSize(pFrame, 180.0f, 150.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "shrink content before layout");
	XUI_TEST_CHECK(xuiScrollFrameSetContentSize(pFrame, 200.0f, INFINITY) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiScrollFrameGetScrollSnapshot(pFrame, &tFrameSnapshot) == XUI_OK &&
		tFrameSnapshot.fContentWidth == 180.0f && tFrameSnapshot.fContentHeight == 150.0f &&
		tFrameSnapshot.fScrollX == 76.0f && tFrameSnapshot.fScrollY == 66.0f,
		"invalid content extent leaves both axes unchanged");
	iAuditFailures += !__xuiScrollFrameCheckBars(pFrame, "content shrink before layout");
	iRet = xuiScrollFrameSetContentSize(pFrame, 240.0f, 220.0f);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetOffset(pFrame, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore ordinary frame after wide scroll");
	XUI_TEST_CHECK(__xuiScrollFrameCheckBars(pFrame, "restored frame after layout"),
		"layout keeps bars and model in sync");

	tViewportWorld = xuiWidgetGetWorldRect(xuiScrollFrameGetViewportWidget(pFrame));
	iRet = xuiScrollFrameSetWheelStep(pFrame, 12.0f);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarGetSteps(
		xuiScrollFrameGetHScrollBarWidget(pFrame), &fBeforeX, &fBeforeY);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarGetSteps(
		xuiScrollFrameGetVScrollBarWidget(pFrame), &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(fBeforeX, 12.0f) &&
		__xuiScrollFrameNear(fBeforeY, tViewport.fW) &&
		__xuiScrollFrameNear(fOffsetX, 12.0f) && __xuiScrollFrameNear(fOffsetY, tViewport.fH),
		"wheel step synchronizes both scrollbars immediately");
	iRet = xuiScrollFrameSetWheelStep(pFrame, 20.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore wheel step");

	pHBar = xuiScrollFrameGetHScrollBarWidget(pFrame);
	pVBar = xuiScrollFrameGetVScrollBarWidget(pFrame);
	XUI_TEST_CHECK(!xuiWidgetGetTabStop(pFrame) &&
		!xuiWidgetGetTabStop(xuiScrollFrameGetViewportWidget(pFrame)),
		"frame and viewport are not tab stops");
	iRet = xuiSetFocusWidget(pContext, pHBar);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyDown(pContext, XUI_KEY_TAB, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) == pVBar,
		"Tab reaches the frame's vertical scrollbar from its horizontal scrollbar");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_DOWN, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && fOffsetX == 0.0f && fOffsetY == 20.0f,
		"vertical scrollbar keyboard step changes only the frame's Y offset");
	iRet = xuiWidgetGetAccessibleNode(pVBar, 0, &tNode);
	XUI_TEST_CHECK(iRet == XUI_OK && tNode.iRole == XUI_ACCESSIBLE_ROLE_SCROLLBAR &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_VERTICAL) != 0 &&
		tNode.tRange.fMin == 0.0f && tNode.tRange.fMax == 136.0f &&
		tNode.tRange.fValue == 20.0f && tNode.tRange.fStep == 20.0f,
		"vertical scrollbar exposes the frame's accessible range and current value");
	iRet = xuiWidgetPerformAccessibleAction(pVBar, tNode.iId, XUI_ACCESSIBLE_ACTION_INCREMENT, NULL);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame, NULL, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && fOffsetY == 40.0f,
		"scrollbar accessible increment updates the frame offset");
	iRet = xuiSetFocusWidget(pContext, NULL);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiGetLayoutStats(pContext, &tLayoutStats);
	XUI_TEST_CHECK(iRet == XUI_OK && tLayoutStats.bStabilized, "stable layout before offset-only update");
	{
		const uint32_t iLayoutGeneration = tLayoutStats.iGeneration;
		const int iBeforeChange = xuiScrollFrameGetChangeCount(pFrame);
		iRet = xuiScrollFrameSetOffset(pFrame, 10.0f, 30.0f);
		if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetOffset(pFrame, 10.0f, 30.0f);
		if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
		if ( iRet == XUI_OK ) iRet = xuiGetLayoutStats(pContext, &tLayoutStats);
		XUI_TEST_CHECK(iRet == XUI_OK && tLayoutStats.iGeneration == iLayoutGeneration &&
			xuiScrollFrameGetChangeCount(pFrame) == iBeforeChange,
			"programmatic offset and no-op do not lay out the frame again or notify changes");
	}

	iRet = xuiScrollFrameSetOffset(pFrame, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiInputSetModifiers(pContext, XUI_MOD_SHIFT);
	if ( iRet == XUI_OK ) iRet = __xuiScrollFrameDispatchWheel(pContext,
		tViewportWorld.fX + 4.0f, tViewportWorld.fY + 4.0f, -1.0f);
	iReset = xuiInputSetModifiers(pContext, 0u);
	if ( iRet == XUI_OK ) iRet = iReset;
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(fOffsetX, 20.0f) &&
		__xuiScrollFrameNear(fOffsetY, 0.0f), "shift wheel scrolls horizontally");
	iRet = xuiScrollFrameSetOffset(pFrame, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "reset offset after shift wheel");

	iRet = __xuiScrollFrameDispatchWheel(pContext, tViewportWorld.fX + 4.0f, tViewportWorld.fY + 4.0f, -1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "wheel dispatch");
	iRet = xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(fOffsetY, 20.0f) && iChanged > 0, "wheel offset");
	XUI_TEST_CHECK(__xuiScrollFrameNear(xuiScrollBarGetValue(xuiScrollFrameGetVScrollBarWidget(pFrame)), fOffsetY), "vbar sync");

	iRet = xuiScrollFrameSetOffset(pFrame, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pRoot, 0);
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_POINTER_WHEEL;
	tEvent.pTarget = pFrame;
	tEvent.iPointerType = XUI_POINTER_TYPE_MOUSE;
	tEvent.fX = tViewportWorld.fX + 4.0f;
	tEvent.fY = tViewportWorld.fY + 4.0f;
	tEvent.fWheelY = -1.0f;
	if ( iRet == XUI_OK ) iRet = xuiDispatchEvent(pContext, &tEvent);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(fOffsetX, 0.0f) &&
		__xuiScrollFrameNear(fOffsetY, 0.0f),
		"inherited disabled state blocks directly dispatched wheel input");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetOffset(pFrame, 0.0f, 20.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore enabled root and drag baseline");

	iRet = __xuiScrollFrameDispatchDrag(pContext, tViewportWorld.fX + 30.0f, tViewportWorld.fY + 30.0f, tViewportWorld.fX + 20.0f, tViewportWorld.fY + 10.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag dispatch");
	iRet = xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && fOffsetX > 0.0f && fOffsetY > 20.0f, "drag offset");

	{
		const int iX = (int)tViewportWorld.fX;
		const int iY = (int)tViewportWorld.fY;
		const uint32_t iBoth = XUI_POINTER_BUTTON_LEFT | XUI_POINTER_BUTTON_RIGHT;
		const int iBeforeChange = xuiScrollFrameGetChangeCount(pFrame);

		iRet = xuiScrollFrameSetOffset(pFrame, 0.0f, 0.0f);
		if ( iRet == XUI_OK ) iRet = xuiInputPointerDown(pContext, iX + 70, iY + 60,
			XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
		if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pFrame,
			"left mouse press captures the frame");
		iRet = xuiInputPointerDown(pContext, iX + 70, iY + 60, XUI_POINTER_BUTTON_RIGHT, iBoth);
		if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
		if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext, iX + 60, iY + 50,
			XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_LEFT);
		if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
		if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY);
		if ( iRet == XUI_OK && (xuiGetPointerCapture(pContext) != pFrame || fOffsetX != 0.0f || fOffsetY != 0.0f) ) {
			printf("right release: frame captured=%d, offsets=(%g, %g)\n",
				xuiGetPointerCapture(pContext) == pFrame, (double)fOffsetX, (double)fOffsetY);
		}
		XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pFrame &&
			fOffsetX == 0.0f && fOffsetY == 0.0f && xuiScrollFrameGetChangeCount(pFrame) == iBeforeChange,
			"right mouse release neither samples nor ends a left content drag");
		iRet = xuiInputPointerMove(pContext, iX + 50, iY + 40, XUI_POINTER_BUTTON_LEFT);
		if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
		if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY);
		XUI_TEST_CHECK(iRet == XUI_OK && fOffsetX == 20.0f && fOffsetY == 20.0f &&
			xuiGetPointerCapture(pContext) == pFrame, "left drag continues after right release");
		iRet = xuiInputPointerUp(pContext, iX - 4, iY - 5, XUI_POINTER_BUTTON_LEFT, 0);
		if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
		if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY);
		XUI_TEST_CHECK(iRet == XUI_OK && fOffsetX == 74.0f && fOffsetY == 65.0f &&
			xuiGetPointerCapture(pContext) == NULL && xuiScrollFrameGetChangeCount(pFrame) == iBeforeChange + 2,
			"left release outside viewport samples once and releases capture");
	}

	iRet = xuiScrollFrameSetOffset(pFrame, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerDownEx(pContext, 705u,
		XUI_POINTER_TYPE_TOUCH, (int)(tViewportWorld.fX + 30.0f),
		(int)(tViewportWorld.fY + 30.0f), XUI_POINTER_BUTTON_LEFT,
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 705u,
		XUI_POINTER_TYPE_TOUCH, (int)(tViewportWorld.fX + 10.0f),
		(int)(tViewportWorld.fY + 5.0f), XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(fOffsetX, 20.0f) &&
		__xuiScrollFrameNear(fOffsetY, 25.0f) &&
		xuiGetPointerCaptureEx(pContext, 705u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"pointer-up position supplies the final content-drag sample");

	iRet = xuiScrollFrameSetOffset(pFrame, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "reset offset before multi-pointer drag");
	iRet = xuiInputPointerDownEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + 30.0f), (int)(tViewportWorld.fY + 30.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH) == pFrame,
		"first touch owns frame content drag");
	iRet = xuiInputPointerMoveEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + 20.0f), (int)(tViewportWorld.fY + 15.0f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame, &fBeforeX, &fBeforeY);
	XUI_TEST_CHECK(iRet == XUI_OK && fBeforeX > 0.0f && fBeforeY > 0.0f,
		"owning touch moves frame content");
	iRet = xuiInputPointerDownEx(pContext, 702u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + 30.0f), (int)(tViewportWorld.fY + 30.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 702u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + 5.0f), (int)(tViewportWorld.fY + 5.0f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 702u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + 5.0f), (int)(tViewportWorld.fY + 5.0f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(fOffsetX, fBeforeX) &&
		__xuiScrollFrameNear(fOffsetY, fBeforeY) &&
		xuiGetPointerCaptureEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH) == pFrame &&
		xuiGetPointerCaptureEx(pContext, 702u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"unrelated touch cannot move or release frame drag");
	iRet = xuiInputPointerUpEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + 20.0f), (int)(tViewportWorld.fY + 15.0f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"owning touch releases frame drag");
	iRet = xuiInputPointerDownEx(pContext, 703u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + 30.0f), (int)(tViewportWorld.fY + 30.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetContentDragEnabled(pFrame, 0);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 703u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"disabling content drag releases exact capture");
	iRet = xuiScrollFrameSetContentDragEnabled(pFrame, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore content drag");
	(void)xuiInputPointerUpEx(pContext, 703u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + 30.0f), (int)(tViewportWorld.fY + 30.0f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	(void)xuiDispatchPendingEvents(pContext);
	iRet = xuiInputPointerDownEx(pContext, 704u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + 30.0f), (int)(tViewportWorld.fY + 30.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 704u, XUI_POINTER_TYPE_TOUCH) == pFrame,
		"touch owns frame drag before disable");
	iRet = xuiWidgetSetEnabled(pFrame, 0);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 704u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"disabling frame releases exact capture");
	iRet = xuiWidgetSetEnabled(pFrame, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore enabled frame");
	(void)xuiInputPointerUpEx(pContext, 704u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + 30.0f), (int)(tViewportWorld.fY + 30.0f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	(void)xuiDispatchPendingEvents(pContext);

	memset(&tAuxDesc, 0, sizeof(tAuxDesc));
	tAuxDesc.iSize = sizeof(tAuxDesc);
	tAuxDesc.fContentWidth = 300.0f;
	tAuxDesc.fContentHeight = 300.0f;
	tAuxDesc.iPolicyX = XUI_SCROLLBAR_POLICY_HIDDEN;
	tAuxDesc.iPolicyY = XUI_SCROLLBAR_POLICY_AUTO;
	tAuxDesc.iWheelAxis = XUI_WHEEL_AXIS_VERTICAL;
	tAuxDesc.iCornerMode = XUI_SCROLL_FRAME_CORNER_NONE;
	tAuxDesc.fWheelStep = 20.0f;
	tAuxDesc.fViewportWidth = 140.0f;
	tAuxDesc.fViewportHeight = 100.0f;
	iRet = xuiScrollFrameCreate(pContext, &pOuter, &tAuxDesc);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiScrollFrameGetCornerMode(pOuter) == XUI_SCROLL_FRAME_CORNER_NONE,
		"frame creation preserves explicit no-corner mode");
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pOuter);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pOuter, (xui_rect_t){150.0f, 130.0f, 140.0f, 100.0f});
	tAuxDesc.fContentWidth = 200.0f;
	tAuxDesc.fContentHeight = 200.0f;
	tAuxDesc.fWheelStep = 10.0f;
	tAuxDesc.fViewportWidth = 80.0f;
	tAuxDesc.fViewportHeight = 60.0f;
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameCreate(pContext, &pInner, &tAuxDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(xuiScrollFrameGetViewportWidget(pOuter), pInner);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pInner, (xui_rect_t){10.0f, 10.0f, 80.0f, 60.0f});
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "nested frames prepare");
	iRet = xuiScrollModelGetMaxOffset(xuiScrollFrameGetModel(pInner), NULL, &fMaxY);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetOffset(pInner, 0.0f, fMaxY);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetOffset(pOuter, 0.0f, 0.0f);
	tViewportWorld = xuiWidgetGetWorldRect(xuiScrollFrameGetViewportWidget(pInner));
	if ( iRet == XUI_OK ) iRet = __xuiScrollFrameDispatchWheel(pContext,
		tViewportWorld.fX + 4.0f, tViewportWorld.fY + 4.0f, -1.0f);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pOuter, NULL, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(fOffsetY, 20.0f),
		"wheel chains to parent when inner frame is at edge");
	iRet = xuiScrollFrameSetOffset(pInner, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetOffset(pOuter, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = __xuiScrollFrameDispatchWheel(pContext,
		tViewportWorld.fX + 4.0f, tViewportWorld.fY + 4.0f, -1.0f);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pInner, NULL, &fOffsetY);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pOuter, NULL, &fBeforeY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiScrollFrameNear(fOffsetY, 10.0f) &&
		__xuiScrollFrameNear(fBeforeY, 0.0f),
		"inner frame consumes wheel while it can scroll");
	xui_scroll_frame_reset_state_t tWheelReset = {0};
	iRet = xuiScrollFrameSetOffset(pInner, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetChange(pInner,
		__xuiScrollFrameResetOnChange, &tWheelReset);
	if ( iRet == XUI_OK ) iRet = __xuiScrollFrameDispatchWheel(pContext,
		tViewportWorld.fX + 4.0f, tViewportWorld.fY + 4.0f, -1.0f);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pInner, NULL, &fOffsetY);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameGetOffset(pOuter, NULL, &fBeforeY);
	XUI_TEST_CHECK(iRet == XUI_OK && tWheelReset.iCount == 1 && tWheelReset.iResult == XUI_OK &&
		tWheelReset.fNotifiedY == 10.0f && fOffsetY == 0.0f, "wheel callback resets inner offset");
	if ( fBeforeY != 0.0f ) {
		printf("wheel callback reset: parent unexpectedly moved to %g\n", fBeforeY);
		iAuditFailures++;
	}
	xuiWidgetDestroy(pInner);
	iAuditFailures += checkWheelControls(pContext, pOuter);
	xuiWidgetDestroy(pOuter);
	pOuter = NULL;
	pInner = NULL;

	tAuxDesc.fContentWidth = 200.0f;
	tAuxDesc.fContentHeight = 200.0f;
	tAuxDesc.fViewportWidth = 80.0f;
	tAuxDesc.fViewportHeight = 60.0f;
	iRet = xuiScrollFrameCreate(pContext, &pDestroyFrame, &tAuxDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pDestroyFrame);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pDestroyFrame, (xui_rect_t){180.0f, 10.0f, 80.0f, 60.0f});
	tDestroy.ppWidget = &pDestroyFrame;
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetChange(pDestroyFrame,
		__xuiScrollFrameDestroyOnChange, &tDestroy);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy-on-change frame prepare");
	tViewportWorld = xuiWidgetGetWorldRect(xuiScrollFrameGetViewportWidget(pDestroyFrame));
	iRet = __xuiScrollFrameDispatchWheel(pContext, tViewportWorld.fX + 4.0f,
		tViewportWorld.fY + 4.0f, -1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyFrame == NULL && tDestroy.iCount == 1,
		"change callback may destroy frame without stale access");

	iRet = xuiScrollFrameSetScrollbarPolicy(pFrame, XUI_SCROLLBAR_POLICY_HIDDEN, XUI_SCROLLBAR_POLICY_HIDDEN);
	XUI_TEST_CHECK(iRet == XUI_OK, "hidden policy");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "hidden layout");
	XUI_TEST_CHECK(!xuiScrollFrameIsHScrollBarVisible(pFrame) && !xuiScrollFrameIsVScrollBarVisible(pFrame), "bars hidden");
	XUI_TEST_CHECK(!xuiWidgetGetVisible(xuiScrollFrameGetHScrollBarWidget(pFrame)) &&
		!xuiWidgetGetVisible(xuiScrollFrameGetVScrollBarWidget(pFrame)) &&
		!xuiWidgetGetVisible(xuiScrollFrameGetCornerWidget(pFrame)),
		"hidden chrome widgets are not visible");
	iRet = xuiWidgetGetAccessibleNode(pVBar, 0, &tNode);
	XUI_TEST_CHECK(iRet == XUI_OK && (tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0,
		"direct accessible queries mark the hidden scrollbar offscreen");
	iRet = xuiGetLayoutStats(pContext, &tLayoutStats);
	XUI_TEST_CHECK(iRet == XUI_OK && tLayoutStats.bStabilized,
		"hidden chrome visibility stabilizes layout");

	iRet = xuiScrollFrameSetContentSize(pFrame, 20.0f, 20.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "small content");
	iRet = xuiScrollFrameSetScrollbarPolicy(pFrame, XUI_SCROLLBAR_POLICY_AUTO,
		XUI_SCROLLBAR_POLICY_AUTO);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		!xuiWidgetGetVisible(xuiScrollFrameGetHScrollBarWidget(pFrame)) &&
		!xuiWidgetGetVisible(xuiScrollFrameGetVScrollBarWidget(pFrame)) &&
		!xuiWidgetGetVisible(xuiScrollFrameGetCornerWidget(pFrame)),
		"auto policy hides chrome when content fits");
	iRet = xuiScrollFrameSetScrollbarPolicy(pFrame, XUI_SCROLLBAR_POLICY_ALWAYS, XUI_SCROLLBAR_POLICY_ALWAYS);
	XUI_TEST_CHECK(iRet == XUI_OK, "always policy");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "always layout");
	XUI_TEST_CHECK(xuiScrollFrameIsHScrollBarVisible(pFrame) && xuiScrollFrameIsVScrollBarVisible(pFrame), "always bars");
	XUI_TEST_CHECK(xuiWidgetGetVisible(xuiScrollFrameGetHScrollBarWidget(pFrame)) &&
		xuiWidgetGetVisible(xuiScrollFrameGetVScrollBarWidget(pFrame)) &&
		xuiWidgetGetVisible(xuiScrollFrameGetCornerWidget(pFrame)),
		"always policy makes chrome widgets visible");
	XUI_TEST_CHECK(__xuiScrollFrameCheckBars(pFrame, "always-visible bars with fitting content"),
		"both visible bars have a zero range when content fits");
	iRet = xuiGetLayoutStats(pContext, &tLayoutStats);
	XUI_TEST_CHECK(iRet == XUI_OK && tLayoutStats.bStabilized,
		"visible chrome restoration stabilizes layout");
	iRet = xuiScrollFrameSetCornerMode(pFrame, XUI_SCROLL_FRAME_CORNER_NONE);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiWidgetGetVisible(xuiScrollFrameGetHScrollBarWidget(pFrame)) &&
		xuiWidgetGetVisible(xuiScrollFrameGetVScrollBarWidget(pFrame)) &&
		!xuiWidgetGetVisible(xuiScrollFrameGetCornerWidget(pFrame)),
		"corner-none hides only the corner widget");
	iRet = xuiScrollFrameSetCornerMode(pFrame, XUI_SCROLL_FRAME_CORNER_GRIP);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore grip corner");

	iRet = xuiWidgetCreate(pContext, &pFooter);
	XUI_TEST_CHECK(iRet == XUI_OK && pFooter != NULL, "footer create");
	iRet = xuiWidgetAddChild(pRoot, pFooter);
	XUI_TEST_CHECK(iRet == XUI_OK, "footer add");
	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_COLUMN);
	XUI_TEST_CHECK(iRet == XUI_OK, "column layout");
	iRet = xuiWidgetSetSizeMode(pFrame, XUI_SIZE_FILL, XUI_SIZE_CONTENT);
	XUI_TEST_CHECK(iRet == XUI_OK, "frame viewport sizing");
	iRet = xuiWidgetSetFlex(pFrame, 1.0f, 1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "frame flex");
	iRet = xuiWidgetSetSizeMode(pFooter, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "footer sizing");
	iRet = xuiWidgetSetPreferredSize(pFooter, (xui_vec2_t){0.0f, 40.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "footer size");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "column baseline layout");
	tFooterBefore = xuiWidgetGetRect(pFooter);
	iRet = xuiScrollFrameSetContentSize(pFrame, 2000.0f, 20000.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "huge extent in column");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "column layout after extent change");
	tFooterAfter = xuiWidgetGetRect(pFooter);
	XUI_TEST_CHECK(tFooterAfter.fY == tFooterBefore.fY && tFooterAfter.fH == tFooterBefore.fH,
		"content extent does not move or shrink sibling controls");

	xui_widget pCanvas = NULL;
	XUI_TEST_CHECK(xuiCanvasCreate(pContext, &pCanvas, NULL) == XUI_OK &&
		xuiSetRootWidget(pContext, pCanvas) == XUI_OK, "canvas for scroll snapshot");
	XUI_TEST_CHECK(xuiSetViewportSize(pContext, 160, 100) == XUI_OK &&
		xuiCanvasSetCanvasSize(pCanvas, 640.0f, 480.0f) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiCanvasSetOffset(pCanvas, 20.0f, 60.0f) == XUI_OK,
		"arrange and scroll canvas");
	xui_scroll_model_t tCanvasSnapshot;
	XUI_TEST_CHECK(xuiCanvasGetScrollSnapshot(pCanvas, &tCanvasSnapshot) == XUI_OK &&
		tCanvasSnapshot.fContentHeight == 480.0f && tCanvasSnapshot.fScrollX == 20.0f &&
		tCanvasSnapshot.fScrollY == 60.0f, "canvas copies committed scroll state");
	XUI_TEST_CHECK(xuiCanvasSetOffset(pCanvas, 0.0f, 0.0f) == XUI_OK &&
		xuiCanvasGetScrollSnapshot(NULL, &tCanvasSnapshot) == XUI_ERROR_INVALID_ARGUMENT &&
		tCanvasSnapshot.fScrollY == 60.0f, "canvas snapshot remains independent on error");

cleanup:
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	for ( int i = XUI_TEST_SCROLL_DRAG_TRANSFER; i <= XUI_TEST_SCROLL_DRAG_PLAIN; ++i )
		iAuditFailures += __xuiScrollFrameCheckDragReentry(i);
	iAuditFailures += __xuiScrollFrameCheckHiddenOffset();
	if ( iFailed || iAuditFailures ) {
		return 1;
	}
	printf("xui_scroll_frame_test passed\n");
	return 0;
}
