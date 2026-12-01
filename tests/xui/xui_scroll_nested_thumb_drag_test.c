#include "xui.h"

#include <stdio.h>

#define CHECK(condition, message) \
	do { if ( !(condition) ) { puts("FAIL: " message); goto cleanup; } } while (0)

static int get_offset(xui_widget pView, int bHorizontal, float* pOffset)
{
	return xuiScrollViewGetOffset(pView, bHorizontal ? pOffset : NULL, bHorizontal ? NULL : pOffset);
}

static int run_case(int bHorizontal)
{
	const uint64_t iTouch = 1;
	const int iLeft = XUI_POINTER_BUTTON_LEFT;
	xui_context pContext = NULL;
	xui_widget pRoot, pOuter, pInner, pBar;
	xui_scroll_view_desc_t tDesc = {
		.iSize = sizeof(tDesc),
		.iPolicyX = bHorizontal ? XUI_SCROLLBAR_POLICY_AUTO : XUI_SCROLLBAR_POLICY_HIDDEN,
		.iPolicyY = bHorizontal ? XUI_SCROLLBAR_POLICY_HIDDEN : XUI_SCROLLBAR_POLICY_AUTO,
		.iWheelAxis = bHorizontal ? XUI_WHEEL_AXIS_HORIZONTAL : XUI_WHEEL_AXIS_VERTICAL,
		.fContentWidth = bHorizontal ? 500 : 200,
		.fContentHeight = bHorizontal ? 200 : 500,
		.fWheelStep = 20
	};
	xui_rect_t tBefore, tAfter, tThumb;
	float fMaxBefore, fPageBefore, fMaxAfter, fPageAfter, fOuter, fInner;
	int iX, iY, bCaptured, iResult = 1;

	CHECK(xuiCreate(&pContext) == XUI_OK && xuiInputViewport(pContext, 320, 280) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiScrollViewCreate(pContext, &pOuter, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pOuter) == XUI_OK &&
		xuiWidgetSetRect(pOuter, (xui_rect_t){10, 10, 240, 220}) == XUI_OK,
		"create outer scroll view");
	tDesc.fContentWidth = bHorizontal ? 360 : 100;
	tDesc.fContentHeight = bHorizontal ? 100 : 360;
	CHECK(xuiScrollViewCreate(pContext, &pInner, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(xuiScrollViewGetContentWidget(pOuter), pInner) == XUI_OK &&
		xuiWidgetSetRect(pInner, (xui_rect_t){60, 50, 140, 120}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK &&
		xuiScrollViewSetOffset(pInner, bHorizontal ? 60 : 0, bHorizontal ? 0 : 60) == XUI_OK,
		"create and scroll inner view");

	pBar = bHorizontal ? xuiScrollFrameGetHScrollBarWidget(xuiScrollViewGetFrameWidget(pInner)) :
		xuiScrollFrameGetVScrollBarWidget(xuiScrollViewGetFrameWidget(pInner));
	CHECK(pBar != NULL && xuiWidgetGetVisible(pBar) &&
		xuiScrollBarGetRange(pBar, NULL, &fMaxBefore, &fPageBefore) == XUI_OK &&
		xuiScrollBarGetValue(pBar) == 60, "inner bar starts at the model offset");
	tBefore = xuiWidgetGetWorldRect(pBar);
	tThumb = xuiScrollBarGetThumbRect(pBar);
	iX = (int)(tBefore.fX + tThumb.fX + tThumb.fW / 2);
	iY = (int)(tBefore.fY + tThumb.fY + tThumb.fH / 2);
	CHECK(xuiInputPointerDownEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH, iX, iY, iLeft, iLeft) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH) == pBar &&
		xuiScrollBarGetActivePart(pBar) == XUI_SCROLLBAR_PART_THUMB, "touch captures inner thumb");

	CHECK(xuiInputPointerWheel(pContext, 20, 30, bHorizontal ? -1 : 0, bHorizontal ? 0 : -1, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		get_offset(pOuter, bHorizontal, &fOuter) == XUI_OK && fOuter == 20,
		"mouse wheel scrolls the outer view during touch capture");
	tAfter = xuiWidgetGetWorldRect(pBar);
	CHECK((bHorizontal ? tBefore.fX - tAfter.fX : tBefore.fY - tAfter.fY) == fOuter &&
		xuiScrollBarGetRange(pBar, NULL, &fMaxAfter, &fPageAfter) == XUI_OK &&
		fMaxBefore == fMaxAfter && fPageBefore == fPageAfter &&
		get_offset(pInner, bHorizontal, &fInner) == XUI_OK &&
		fInner == 60 && xuiScrollBarGetValue(pBar) == 60,
		"wheel moves the bar origin without changing the inner range, page or offset");
	bCaptured = xuiGetPointerCaptureEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH) == pBar;
	CHECK(xuiInputPointerUpEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH, iX, iY, iLeft, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		get_offset(pInner, bHorizontal, &fInner) == XUI_OK, "release without moving the touch");
	printf("outer offset=%g; inner bar %c=%d -> %d, max=%g, page=%g; capture after wheel=%d; "
		"inner offset=%g, bar value=%g after stationary release\n",
		fOuter, bHorizontal ? 'x' : 'y', bHorizontal ? tBefore.fX : tBefore.fY,
		bHorizontal ? tAfter.fX : tAfter.fY, fMaxAfter, fPageAfter, bCaptured, fInner, xuiScrollBarGetValue(pBar));
	CHECK(fInner == 60 && xuiScrollBarGetValue(pBar) == 60, "stationary touch must not scroll the inner view");
	CHECK(!bCaptured && xuiScrollBarGetActivePart(pBar) == XUI_SCROLLBAR_PART_NONE,
		"translation cancels the stale drag");
	tThumb = xuiScrollBarGetThumbRect(pBar);
	iX = tAfter.fX + tThumb.fX + tThumb.fW / 2;
	iY = tAfter.fY + tThumb.fY + tThumb.fH / 2;
	CHECK(xuiInputPointerDownEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH, iX, iY, iLeft, iLeft) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH) == pBar,
		"a fresh press captures the translated thumb");
	CHECK(xuiInputPointerUpEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH,
		iX + (bHorizontal ? 12 : 0), iY + (bHorizontal ? 0 : 12), iLeft, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		get_offset(pInner, bHorizontal, &fInner) == XUI_OK &&
		fInner > 60 && xuiScrollBarGetValue(pBar) == fInner &&
		xuiGetPointerCaptureEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH) == NULL,
		"fresh drag scrolls the inner view and releases capture");
	printf("fresh drag: inner offset=%g, bar value=%g\n", fInner, xuiScrollBarGetValue(pBar));

	iResult = 0;
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iResult;
}

int main(void)
{
	int iVertical = run_case(0);
	int iHorizontal = run_case(1);
	return iVertical || iHorizontal;
}
