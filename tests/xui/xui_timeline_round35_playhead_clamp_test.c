#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>

typedef struct scrub_step_t {
	int iEvent;
	float fX;
	int iFrame;
	const char* sLabel;
} scrub_step_t;

static int dispatch_step(xui_context pContext, const scrub_step_t* pStep)
{
	const float fRulerY = 28.0f;
	int iRet;
	switch ( pStep->iEvent ) {
	case XUI_EVENT_POINTER_DOWN:
		iRet = xuiInputPointerDown(pContext, pStep->fX, fRulerY,
			XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
		break;
	case XUI_EVENT_POINTER_MOVE:
		iRet = xuiInputPointerMove(pContext, pStep->fX, fRulerY, XUI_POINTER_BUTTON_LEFT);
		break;
	default:
		iRet = xuiInputPointerUp(pContext, pStep->fX, fRulerY, XUI_POINTER_BUTTON_LEFT, 0);
		break;
	}
	return iRet == XUI_OK ? xuiDispatchPendingEvents(pContext) : iRet;
}

int main(void)
{
	const xui_timeline_view_desc_t tDesc = {
		.iSize = sizeof(tDesc), .iFrameCount = 60, .fLayerHeaderWidth = 80.0f,
		.fFrameWidth = 10.0f, .fRowHeight = 24.0f, .fRulerHeight = 20.0f,
		.iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT
	};
	/* Frame zero is at world x=70 after the 40-pixel scroll. */
	const scrub_step_t arrSteps[] = {
		{XUI_EVENT_POINTER_DOWN, 125.0f,  5, "begin first scrub"},
		{XUI_EVENT_POINTER_MOVE, 305.0f, 23, "valid content beyond widget"},
		{XUI_EVENT_POINTER_MOVE,  35.0f,  0, "move before frame zero"},
		{XUI_EVENT_POINTER_MOVE,  85.0f,  1, "reenter content under layer header"},
		{XUI_EVENT_POINTER_UP,  710.0f, 59, "release past the last frame"},
		{XUI_EVENT_POINTER_DOWN, 125.0f,  5, "begin second scrub"},
		{XUI_EVENT_POINTER_MOVE, 710.0f, 59, "move past the last frame"},
		{XUI_EVENT_POINTER_MOVE, 135.0f,  6, "reenter content in ruler"},
		{XUI_EVENT_POINTER_UP,   35.0f,  0, "release before frame zero"}
	};
	const scrub_step_t tBlankDown = {XUI_EVENT_POINTER_DOWN, 235.0f, 3, "blank ruler press"};
	const scrub_step_t tBlankUp = {XUI_EVENT_POINTER_UP, 235.0f, 3, "blank ruler release"};
	xui_test_recorder_t hooks;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pTimeline = NULL;
	xui_timeline_hit_t tHit;
	float fOffset = 0.0f;
	int iFailures = 0;
	int iRet;
	size_t i;

	xuiTestRecorderInit(&hooks);
	iRet = xuiCreate(&pContext);
	if ( iRet == XUI_OK ) iRet = xuiTestRecord(pContext, &hooks.hooks);
	if ( iRet == XUI_OK ) iRet = xuiInputViewport(pContext, 800.0f, 160.0f);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(pContext, &pRoot);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 800, 160});
	if ( iRet == XUI_OK ) iRet = xuiSetRootWidget(pContext, pRoot);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewCreate(pContext, &pTimeline, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pTimeline, (xui_rect_t){30, 20, 220, 100});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pTimeline);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddLayer(pTimeline, "Scrub", NULL);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 40.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewGetOffset(pTimeline, &fOffset, NULL);
	if ( iRet != XUI_OK || fOffset != 40.0f ) {
		printf("fixture setup failed (status %d, offset %.1f)\n", iRet, fOffset);
		iFailures++;
		goto cleanup;
	}

	for ( i = 0; i < sizeof(arrSteps) / sizeof(arrSteps[0]); ++i ) {
		const scrub_step_t* pStep = &arrSteps[i];
		xui_widget pExpectedCapture = pStep->iEvent == XUI_EVENT_POINTER_UP ? NULL : pTimeline;
		int iActualFrame;
		iRet = dispatch_step(pContext, pStep);
		iActualFrame = xuiTimeLineViewGetCurrentFrame(pTimeline);
		if ( iRet != XUI_OK || iActualFrame != pStep->iFrame || xuiGetPointerCapture(pContext) != pExpectedCapture ) {
			printf("%s: expected frame %d, got %d (status %d, capture %s)\n", pStep->sLabel,
				pStep->iFrame, iActualFrame, iRet,
				xuiGetPointerCapture(pContext) == pExpectedCapture ? "correct" : "wrong");
			iFailures++;
		}
	}

	iRet = xuiTimeLineViewSetFrameCount(pTimeline, 12);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetCurrentFrame(pTimeline, 3);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewHitTest(pTimeline, tBlankDown.fX - 30.0f, 8.0f, &tHit);
	if ( iRet != XUI_OK || tHit.iType != XUI_TIMELINE_HIT_RULER || tHit.iFrame != -1 ) {
		printf("blank ruler must not hit a frame (status %d)\n", iRet);
		iFailures++;
	}
	iRet = dispatch_step(pContext, &tBlankDown);
	if ( iRet != XUI_OK || xuiGetPointerCapture(pContext) != NULL ||
	     xuiTimeLineViewGetCurrentFrame(pTimeline) != tBlankDown.iFrame ) {
		printf("blank ruler press must not seek or capture (status %d)\n", iRet);
		iFailures++;
	}
	iRet = dispatch_step(pContext, &tBlankUp);
	if ( iRet != XUI_OK || xuiGetPointerCapture(pContext) != NULL ||
	     xuiTimeLineViewGetCurrentFrame(pTimeline) != tBlankUp.iFrame ) {
		printf("blank ruler release must not seek or capture (status %d)\n", iRet);
		iFailures++;
	}

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( iFailures != 0 ) return 1;
	puts("TimelineView captured playhead clamp passed");
	return 0;
}
