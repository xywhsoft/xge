#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>

#define XUI_TEST_OK(call) \
	do { \
		int iResult = (call); \
		if ( iResult != XUI_OK ) { \
			printf("%s returned %d\n", #call, iResult); \
			return 2; \
		} \
	} while ( 0 )

static float __xuiCaptureValue(xui_widget pSlider, int bRange)
{
	return bRange ? xuiRangeSliderGetStart(pSlider) : xuiSliderGetValue(pSlider);
}

static int __xuiCaptureActive(xui_widget pSlider, int bRange)
{
	return ((bRange ? xuiRangeSliderGetState(pSlider) : xuiSliderGetState(pSlider)) &
		XUI_WIDGET_STATE_ACTIVE) != 0;
}

static int __xuiCaptureCase(xui_context pContext, xui_widget pSlider, int bRange,
	int iY, uint32_t iButtons)
{
	const char* sName = bRange ? "RangeSlider" : "Slider";
	float fBefore;
	float fAfter;
	float fAfterUp;
	int bCapture;
	int bActive;
	int bUpCleared;

	if ( bRange ) {
		XUI_TEST_OK(xuiRangeSliderSetValues(pSlider, 25.0f, 75.0f));
	} else {
		XUI_TEST_OK(xuiSliderSetValue(pSlider, 25.0f));
	}
	XUI_TEST_OK(xuiInputPointerDown(pContext, 75, iY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	if ( xuiGetPointerCapture(pContext) != pSlider || !__xuiCaptureActive(pSlider, bRange) ||
	     __xuiCaptureValue(pSlider, bRange) != 25.0f ) {
		printf("%s: failed to grab the thumb without changing its value\n", sName);
		return 2;
	}

	XUI_TEST_OK(xuiInputPointerMove(pContext, 95, iY,
		XUI_POINTER_BUTTON_LEFT | XUI_POINTER_BUTTON_RIGHT));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	fBefore = __xuiCaptureValue(pSlider, bRange);
	if ( fBefore <= 25.0f || fBefore >= 75.0f ||
	     xuiGetPointerCapture(pContext) != pSlider || !__xuiCaptureActive(pSlider, bRange) ) {
		printf("%s: failed to drag with left still held\n", sName);
		return 2;
	}

	/* The backend did not deliver left-up; the next move is outside the viewport. */
	XUI_TEST_OK(xuiInputPointerMove(pContext, 280, iY, iButtons));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	fAfter = __xuiCaptureValue(pSlider, bRange);
	bCapture = xuiGetPointerCapture(pContext) != NULL;
	bActive = __xuiCaptureActive(pSlider, bRange);

	XUI_TEST_OK(xuiInputPointerUp(pContext, 0, iY, XUI_POINTER_BUTTON_LEFT, iButtons));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	fAfterUp = __xuiCaptureValue(pSlider, bRange);
	bUpCleared = xuiGetPointerCapture(pContext) == NULL && !__xuiCaptureActive(pSlider, bRange);
	XUI_TEST_OK(xuiInputPointerCancelEx(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));

	printf("%s buttons=%u: before=%g move=%g capture=%d active=%d late_up=%g\n",
		sName, (unsigned int)iButtons, fBefore, fAfter, bCapture, bActive, fAfterUp);
	return fAfter != fBefore || bCapture || bActive || fAfterUp != fBefore || !bUpCleared;
}

static int __xuiNonMouseCaptureCase(xui_context pContext, xui_widget pSlider, int bRange,
	int iY, int iPointerType, int bCancel)
{
	const uint64_t iOwner = 31, iOther = 32;
	float fDragged;
	if ( bRange ) {
		XUI_TEST_OK(xuiRangeSliderSetValues(pSlider, 25.0f, 75.0f));
	} else {
		XUI_TEST_OK(xuiSliderSetValue(pSlider, 25.0f));
	}
	XUI_TEST_OK(xuiInputPointerDownEx(pContext, iOwner, iPointerType, 75, iY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	if ( xuiGetPointerCaptureEx(pContext, iOwner, iPointerType) != pSlider || !__xuiCaptureActive(pSlider, bRange) )
		return 1;
	XUI_TEST_OK(xuiInputPointerMoveEx(pContext, iOther, iPointerType, 130, iY, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	if ( __xuiCaptureValue(pSlider, bRange) != 25.0f ||
	     xuiGetPointerCaptureEx(pContext, iOwner, iPointerType) != pSlider ) return 1;
	XUI_TEST_OK(xuiInputPointerMoveEx(pContext, iOwner, iPointerType, 100, iY, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	fDragged = __xuiCaptureValue(pSlider, bRange);
	if ( fDragged <= 25.0f || fDragged >= 75.0f ||
	     xuiGetPointerCaptureEx(pContext, iOwner, iPointerType) != pSlider || !__xuiCaptureActive(pSlider, bRange) )
		return 1;
	if ( bCancel ) {
		XUI_TEST_OK(xuiInputPointerCancelEx(pContext, iOwner, iPointerType));
	} else {
		XUI_TEST_OK(xuiInputPointerUpEx(pContext, iOwner, iPointerType, 100, iY, XUI_POINTER_BUTTON_LEFT, 0));
	}
	XUI_TEST_OK(xuiInputPointerCancelEx(pContext, iOther, iPointerType));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	int bPass = xuiGetPointerCaptureEx(pContext, iOwner, iPointerType) == NULL &&
		!__xuiCaptureActive(pSlider, bRange) && __xuiCaptureValue(pSlider, bRange) == fDragged;
	printf("%s %s %s: %s (value=%g)\n", bRange ? "RangeSlider" : "Slider",
		iPointerType == XUI_POINTER_TYPE_PEN ? "pen" : "touch", bCancel ? "cancel" : "release",
		bPass ? "PASS" : "FAIL", __xuiCaptureValue(pSlider, bRange));
	return !bPass;
}

static int __xuiCaptureRun(xui_context pContext, xui_test_hooks hooks)
{
	xui_widget pRoot = NULL;
	xui_widget pSlider = NULL;
	xui_widget pRange = NULL;
	xui_slider_desc_t tSlider = {.iSize = sizeof(tSlider), .fMax = 100.0f, .fValue = 25.0f};
	xui_range_slider_desc_t tRange = {.iSize = sizeof(tRange), .fMax = 100.0f,
		.fStart = 25.0f, .fEnd = 75.0f};
	int iFailed = 0;

	XUI_TEST_OK(xuiTestRecord(pContext, hooks));
	XUI_TEST_OK(xuiInputViewport(pContext, 240, 160));
	XUI_TEST_OK(xuiWidgetCreate(pContext, &pRoot));
	XUI_TEST_OK(xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 240, 160}));
	XUI_TEST_OK(xuiSetRootWidget(pContext, pRoot));
	XUI_TEST_OK(xuiSliderCreate(pContext, &pSlider, &tSlider));
	XUI_TEST_OK(xuiRangeSliderCreate(pContext, &pRange, &tRange));
	XUI_TEST_OK(xuiWidgetAddChild(pRoot, pSlider));
	XUI_TEST_OK(xuiWidgetAddChild(pRoot, pRange));
	XUI_TEST_OK(xuiWidgetSetRect(pSlider, (xui_rect_t){20, 20, 200, 30}));
	XUI_TEST_OK(xuiWidgetSetRect(pRange, (xui_rect_t){20, 70, 200, 30}));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));

	iFailed |= __xuiCaptureCase(pContext, pSlider, 0, 35, 0);
	iFailed |= __xuiCaptureCase(pContext, pSlider, 0, 35, XUI_POINTER_BUTTON_RIGHT);
	iFailed |= __xuiCaptureCase(pContext, pRange, 1, 85, 0);
	iFailed |= __xuiCaptureCase(pContext, pRange, 1, 85, XUI_POINTER_BUTTON_RIGHT);
	const int arrPointerTypes[] = {XUI_POINTER_TYPE_TOUCH, XUI_POINTER_TYPE_PEN};
	for ( int i = 0; i < 2; ++i ) {
		for ( int bCancel = 0; bCancel < 2; ++bCancel ) {
			iFailed |= __xuiNonMouseCaptureCase(pContext, pSlider, 0, 35, arrPointerTypes[i], bCancel);
			iFailed |= __xuiNonMouseCaptureCase(pContext, pRange, 1, 85, arrPointerTypes[i], bCancel);
		}
	}
	XUI_TEST_OK(xuiRenderPrepare(pContext));
	int iWarmCacheUpdates = 0;
	for ( int i = 0; i < 128; ++i ) {
		xui_render_stats_t tStats = {.iSize = sizeof(tStats)};
		XUI_TEST_OK(xuiSliderSetValue(pSlider, xuiSliderGetValue(pSlider)));
		XUI_TEST_OK(xuiRangeSliderSetValues(pRange, xuiRangeSliderGetStart(pRange), xuiRangeSliderGetEnd(pRange)));
		XUI_TEST_OK(xuiRenderPrepare(pContext));
		XUI_TEST_OK(xuiGetRenderStats(pContext, &tStats));
		iWarmCacheUpdates += tStats.iUpdatedCaches;
	}
	printf("Slider and RangeSlider: %d cache updates in 128 unchanged frames\n", iWarmCacheUpdates);
	iFailed |= iWarmCacheUpdates != 0;
	return iFailed;
}

int main(void)
{
	xui_test_recorder_t hooks;
	xui_context pContext = NULL;
	int iResult;

	xuiTestRecorderInit(&hooks);
	XUI_TEST_OK(xuiCreate(&pContext));
	iResult = __xuiCaptureRun(pContext, &hooks.hooks);
	xuiDestroy(pContext);
	return iResult;
}
