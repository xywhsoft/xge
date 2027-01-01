#include "xui.h"
#include "xui_test_recorder.h"

#include <float.h>
#include <math.h>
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

/* The input step is smaller than one float spacing at this magnitude. */
static int __xuiSliderPrecision(xui_context pContext, xui_widget w, int bRange)
{
	const float base = 16777216.0f;
	if ( bRange ) {
		XUI_TEST_OK(xuiRangeSliderSetRange(w, base, base + 8));
		XUI_TEST_OK(xuiRangeSliderSetValues(w, base, base + 8));
		XUI_TEST_OK(xuiRangeSliderSetStep(w, 0.25f, 1));
		XUI_TEST_OK(xuiWidgetPerformAccessibleAction(w, 2, XUI_ACCESSIBLE_ACTION_FOCUS, NULL));
	} else {
		XUI_TEST_OK(xuiSliderSetRange(w, base, base + 8));
		XUI_TEST_OK(xuiSliderSetValue(w, base));
		XUI_TEST_OK(xuiSliderSetStep(w, 0.25f, 1));
		XUI_TEST_OK(xuiSetFocusWidget(pContext, w));
	}
	int before = bRange ? xuiRangeSliderGetChangeCount(w) : xuiSliderGetChangeCount(w);
	XUI_TEST_OK(xuiInputKeyDown(pContext, XUI_KEY_RIGHT, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	float key = __xuiCaptureValue(w, bRange);
	XUI_TEST_OK(xuiInputPointerWheel(pContext, 80, bRange ? 85 : 35, 0, 1, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	float wheel = __xuiCaptureValue(w, bRange);
	XUI_TEST_OK(xuiWidgetPerformAccessibleAction(w, bRange ? 2 : 0, XUI_ACCESSIBLE_ACTION_DECREMENT, NULL));
	float accessible = __xuiCaptureValue(w, bRange);
	XUI_TEST_OK(xuiInputKeyDown(pContext, XUI_KEY_PAGE_DOWN, 0));
	XUI_TEST_OK(xuiInputKeyDown(pContext, XUI_KEY_LEFT, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	int changes = (bRange ? xuiRangeSliderGetChangeCount(w) : xuiSliderGetChangeCount(w)) - before;
	printf("range=%d precision offsets: %g %g %g, changes=%d\n", bRange, key-base, wheel-base, accessible-base, changes);
	return key != base + 2 || wheel != base + 4 || accessible != base + 2 ||
		__xuiCaptureValue(w, bRange) != base || changes != 4 || (bRange && xuiRangeSliderGetEnd(w) != base + 8);
}

static int __xuiSliderEndpoints(xui_context pContext, xui_widget pSlider, xui_widget pRange)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	XUI_TEST_OK(xuiSliderSetRange(pSlider, -FLT_MAX, 7));
	XUI_TEST_OK(xuiSliderSetValue(pSlider, -FLT_MAX));
	XUI_TEST_OK(xuiInputPointerDown(pContext, 215, 35, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	XUI_TEST_OK(xuiInputPointerUp(pContext, 215, 35, XUI_POINTER_BUTTON_LEFT, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	XUI_TEST_OK(xuiRangeSliderSetRange(pRange, -FLT_MAX, 7));
	XUI_TEST_OK(xuiRangeSliderSetValues(pRange, -FLT_MAX, 0));
	XUI_TEST_OK(xuiWidgetGetAccessibleNode(pRange, 2, &node));
	XUI_TEST_OK(xuiWidgetPerformAccessibleAction(pRange, node.iId, XUI_ACCESSIBLE_ACTION_FOCUS, NULL));
	XUI_TEST_OK(xuiInputKeyDown(pContext, XUI_KEY_END, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	printf("asymmetric maxima: %g %g %g\n", xuiSliderGetValue(pSlider), node.tRange.fMax, xuiRangeSliderGetEnd(pRange));
	int failed = xuiSliderGetValue(pSlider) != 7 || node.tRange.fMax != 7 || xuiRangeSliderGetEnd(pRange) != 7;
	XUI_TEST_OK(xuiRangeSliderSetRange(pRange, -7, FLT_MAX));
	XUI_TEST_OK(xuiRangeSliderSetValues(pRange, 0, FLT_MAX));
	XUI_TEST_OK(xuiWidgetGetAccessibleNode(pRange, 1, &node));
	XUI_TEST_OK(xuiWidgetPerformAccessibleAction(pRange, node.iId, XUI_ACCESSIBLE_ACTION_FOCUS, NULL));
	XUI_TEST_OK(xuiInputKeyDown(pContext, XUI_KEY_HOME, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
	failed |= node.tRange.fMin != -7 || xuiRangeSliderGetStart(pRange) != -7;
	float tiny = nextafterf(0, 1);
	XUI_TEST_OK(xuiSliderSetRange(pSlider, 0, tiny));
	XUI_TEST_OK(xuiSliderSetValue(pSlider, 0));
	XUI_TEST_OK(xuiSliderSetStep(pSlider, 0, 0));
	XUI_TEST_OK(xuiWidgetPerformAccessibleAction(pSlider, 0, XUI_ACCESSIBLE_ACTION_INCREMENT, NULL));
	return failed || xuiSliderGetValue(pSlider) != tiny;
}

static int __xuiRangeTrackSides(xui_context pContext, xui_widget w)
{
	XUI_TEST_OK(xuiRangeSliderSetRange(w, 0, 100));
	for ( int vertical = 0; vertical <= 1; ++vertical ) {
		XUI_TEST_OK(xuiRangeSliderSetOrientation(w, vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL));
		XUI_TEST_OK(xuiWidgetSetRect(w, vertical ? (xui_rect_t){20, 60, 30, 98} : (xui_rect_t){20, 70, 200, 30}));
		for ( int end = 0; end <= 1; ++end ) {
			int x = vertical ? 35 : (end ? 215 : 25);
			int y = vertical ? (end ? 63 : 155) : 85;
			XUI_TEST_OK(xuiRangeSliderSetValues(w, 50, 50));
			XUI_TEST_OK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
			XUI_TEST_OK(xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0));
			XUI_TEST_OK(xuiDispatchPendingEvents(pContext));
			if ( xuiRangeSliderGetStart(w) != (end ? 50 : 0) || xuiRangeSliderGetEnd(w) != (end ? 100 : 50) ||
			     xuiRangeSliderGetActiveThumb(w) != (end ? XUI_RANGE_SLIDER_THUMB_END : XUI_RANGE_SLIDER_THUMB_START) ) {
				printf("overlap track failed: vertical=%d end=%d\n", vertical, end);
				return 1;
			}
		}
	}
	return 0;
}

/* A second finger may drag another slider without taking the first one's focus. */
static int __xuiTwoSliderTouches(xui_context c, xui_widget first, xui_widget second, int range)
{
	int y = range ? 85 : 35, otherY = 120 - y;
	const int touch = XUI_POINTER_TYPE_TOUCH, left = XUI_POINTER_BUTTON_LEFT;
	XUI_TEST_OK(xuiSliderSetValue(range ? second : first, 25));
	XUI_TEST_OK(xuiRangeSliderSetValues(range ? first : second, 25, 75));
	XUI_TEST_OK(xuiInputPointerDownEx(c, 41, touch, 75, y, left, left));
	XUI_TEST_OK(xuiDispatchPendingEvents(c));
	/* Contact survives a move without a button mask. A second touch must not steal focus. */
	XUI_TEST_OK(xuiInputPointerMoveEx(c, 41, touch, 75, y, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(c));
	XUI_TEST_OK(xuiInputPointerDownEx(c, 42, touch, 75, otherY, left, left));
	XUI_TEST_OK(xuiDispatchPendingEvents(c));
	int both = xuiGetPointerCaptureEx(c, 41, touch) == first &&
		xuiGetPointerCaptureEx(c, 42, touch) == second && xuiGetFocusWidget(c) == first;
	XUI_TEST_OK(xuiInputPointerMoveEx(c, 41, touch, 95, y, 0));
	XUI_TEST_OK(xuiInputPointerMoveEx(c, 42, touch, 115, otherY, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(c));
	float a = __xuiCaptureValue(first, range), b = __xuiCaptureValue(second, !range);
	XUI_TEST_OK(xuiInputPointerCancelEx(c, 42, touch));
	XUI_TEST_OK(xuiDispatchPendingEvents(c));
	int single = xuiGetPointerCaptureEx(c, 41, touch) == first && !__xuiCaptureActive(second, !range);
	XUI_TEST_OK(xuiInputPointerUpEx(c, 41, touch, 95, y, left, 0));
	XUI_TEST_OK(xuiDispatchPendingEvents(c));
	printf("two sliders range first=%d: both=%d first=%g second=%g remaining=%d\n", range, both, a, b, single);
	return !both || !single || a <= 25 || b <= a || __xuiCaptureActive(first, range);
}

/* The new down is already queued when the old capture is transferred away. */
static int __xuiSliderQueuedTransfer(xui_context c, xui_widget w, xui_widget other, int range)
{
	int y = range ? 85 : 35;
	const int touch = XUI_POINTER_TYPE_TOUCH, left = XUI_POINTER_BUTTON_LEFT;
	XUI_TEST_OK(xuiInputPointerDownEx(c, 61, touch, 75, y, left, left));
	XUI_TEST_OK(xuiDispatchPendingEvents(c));
	XUI_TEST_OK(xuiInputPointerDownEx(c, 62, touch, 95, y, left, left));
	XUI_TEST_OK(xuiSetPointerCaptureEx(c, 61, touch, other));
	XUI_TEST_OK(xuiDispatchPendingEvents(c));
	int kept = xuiGetPointerCaptureEx(c, 61, touch) == other &&
		xuiGetPointerCaptureEx(c, 62, touch) == w && __xuiCaptureActive(w, range);
	XUI_TEST_OK(xuiInputPointerCancelEx(c, 61, touch));
	XUI_TEST_OK(xuiInputPointerCancelEx(c, 62, touch));
	XUI_TEST_OK(xuiDispatchPendingEvents(c));
	printf("queued capture transfer range=%d: second grab=%d\n", range, kept);
	return !kept || __xuiCaptureActive(w, range);
}

static void countRangeChange(xui_widget w, float start, float end, void* user)
{
	++*(int*)user;
}

static int __xuiRangeFractionalLimits(xui_context c, xui_widget w)
{
	int failed = 0, calls = 0;
	XUI_TEST_OK(xuiRangeSliderSetChange(w, countRangeChange, &calls));
	XUI_TEST_OK(xuiRangeSliderSetOrientation(w, XUI_ORIENTATION_HORIZONTAL));
	XUI_TEST_OK(xuiWidgetSetRect(w, (xui_rect_t){20, 70, 200, 30}));
	for ( int start = 0; start <= 1; ++start ) {
		for ( int limit = 0; limit < 3; ++limit ) {
			/* The nearest float to anchor + gap lies just outside the allowed interval. */
			float gap = (float[]){.3f, .2f, 10000000.f}[limit];
			float far = limit == 2 ? 20000000.f : 1.f;
			float moving = limit == 1 ? .2f : far;
			float expected = nextafterf(.1f + gap, limit == 1 ? 0 : far);
			int high = start != (limit == 1);
			int index = start ? 1 : 2;
			XUI_TEST_OK(xuiRangeSliderSetIntervalLimits(w, 0, 0));
			XUI_TEST_OK(xuiRangeSliderSetRange(w, -far, far));
			XUI_TEST_OK(xuiRangeSliderSetValues(w, start ? -moving : .1f, start ? -.1f : moving));
			XUI_TEST_OK(xuiRangeSliderSetIntervalLimits(w, limit == 1 ? 0 : gap, limit == 1 ? gap : 0));
			XUI_TEST_OK(xuiWidgetPerformAccessibleAction(w, index + 1, XUI_ACCESSIBLE_ACTION_FOCUS, NULL));
			calls = 0;
			int before = xuiRangeSliderGetChangeCount(w);
			XUI_TEST_OK(xuiInputKeyDown(c, high ? XUI_KEY_END : XUI_KEY_HOME, 0));
			XUI_TEST_OK(xuiInputKeyUp(c, high ? XUI_KEY_END : XUI_KEY_HOME, 0));
			XUI_TEST_OK(xuiDispatchPendingEvents(c));
			xui_accessible_node_t node = {.iSize = sizeof(node)};
			XUI_TEST_OK(xuiWidgetGetAccessibleNode(w, index, &node));
			XUI_TEST_OK(xuiWidgetPerformAccessibleAction(w, node.iId, high ?
				XUI_ACCESSIBLE_ACTION_INCREMENT : XUI_ACCESSIBLE_ACTION_DECREMENT, NULL));
			xui_rect_t knob = start ? xuiRangeSliderGetStartKnobRect(w) : xuiRangeSliderGetEndKnobRect(w);
			XUI_TEST_OK(xuiInputPointerDown(c, 20 + knob.fX + knob.fW / 2, 85,
				XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
			XUI_TEST_OK(xuiInputPointerUp(c, high ? 240 : 0, 85, XUI_POINTER_BUTTON_LEFT, 0));
			XUI_TEST_OK(xuiDispatchPendingEvents(c));
			float a = xuiRangeSliderGetStart(w), b = xuiRangeSliderGetEnd(w);
			int count = xuiRangeSliderGetChangeCount(w) - before;
			if ( a != (start ? -expected : .1f) || b != (start ? -.1f : expected) || count != 1 || calls != 1 ||
			     node.tRange.fValue != (high ? node.tRange.fMax : node.tRange.fMin) ||
			     node.tRange.fValue != (start ? a : b) ) {
				printf("fractional limits: start=%d gap=%g values=%.9g,%.9g changes=%d\n", start, gap, a, b, count);
				failed++;
			}
		}
	}
	/* A fixed fractional gap may have no exactly representable pair near the requested center. */
	XUI_TEST_OK(xuiRangeSliderSetIntervalLimits(w, .3f, .3f));
	XUI_TEST_OK(xuiRangeSliderSetValues(w, .1f, .4f));
	float a = xuiRangeSliderGetStart(w), b = xuiRangeSliderGetEnd(w);
	int count = xuiRangeSliderGetChangeCount(w);
	XUI_TEST_OK(xuiRangeSliderSetValues(w, a, b));
	XUI_TEST_OK(xuiWidgetPerformAccessibleAction(w, 2, XUI_ACCESSIBLE_ACTION_DECREMENT, NULL));
	XUI_TEST_OK(xuiWidgetPerformAccessibleAction(w, 3, XUI_ACCESSIBLE_ACTION_INCREMENT, NULL));
	failed += xuiRangeSliderGetChangeCount(w) != count;
	XUI_TEST_OK(xuiRangeSliderSetChange(w, NULL, NULL));
	return failed;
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
	iFailed |= __xuiSliderQueuedTransfer(pContext, pSlider, pRange, 0);
	iFailed |= __xuiSliderQueuedTransfer(pContext, pRange, pSlider, 1);
	iFailed |= __xuiTwoSliderTouches(pContext, pSlider, pRange, 0);
	iFailed |= __xuiTwoSliderTouches(pContext, pRange, pSlider, 1);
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
	iFailed |= __xuiSliderPrecision(pContext, pSlider, 0);
	iFailed |= __xuiSliderPrecision(pContext, pRange, 1);
	iFailed |= __xuiSliderEndpoints(pContext, pSlider, pRange);
	iFailed |= __xuiRangeTrackSides(pContext, pRange);
	iFailed |= __xuiRangeFractionalLimits(pContext, pRange);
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
