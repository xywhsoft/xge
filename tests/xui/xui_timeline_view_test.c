#include "xui.h"
#include "xui_test_recorder.h"

#ifdef _WIN32
#include "xge.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_timeline_view_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct timeline_test_data_t {
	int iCurrentChanging;
	int iCurrentChanged;
	int iLayerChanging;
	int iLayerChanged;
	int iLastLayerChanging;
	int iLastLayerChanged;
	int bAllowLayerSelect;
	int iFrameChanging;
	int iFrameChanged;
	int iSpanChanging;
	int iSpanChanged;
	int iLayerSelected;
	int iContextOpen;
	int iContextCommand;
	int iFrameClick;
	int iFrameDoubleClick;
	int iSelectionChanged;
	int iRenderFrame;
	int iRenderLayer;
} timeline_test_data_t;

typedef struct timeline_destroy_data_t {
	xui_widget* ppWidget;
	int iCalls;
} timeline_destroy_data_t;

typedef struct timeline_mutate_render_data_t {
	int iCalls;
	int iMutationResult;
} timeline_mutate_render_data_t;

static int __xuiTimelineDestroyChanging(xui_widget pWidget, int iLayer, int iChange, void* pUser)
{
	timeline_destroy_data_t* pData = (timeline_destroy_data_t*)pUser;
	(void)iLayer;
	(void)iChange;
	if ( pData != NULL ) {
		pData->iCalls++;
		(void)xuiWidgetDestroy(pWidget);
		if ( pData->ppWidget != NULL ) *pData->ppWidget = NULL;
	}
	return 1;
}

static int __xuiTimelineDestroyRender(xui_widget pWidget, int iLayer,
	const xui_timeline_layer_t* pLayer, xui_draw_context pDraw, xui_rect_t tRect,
	int iState, void* pUser)
{
	timeline_destroy_data_t* pData = (timeline_destroy_data_t*)pUser;
	(void)iLayer;
	(void)pLayer;
	(void)pDraw;
	(void)tRect;
	(void)iState;
	if ( pData != NULL ) {
		pData->iCalls++;
		(void)xuiWidgetDestroy(pWidget);
		if ( pData->ppWidget != NULL ) *pData->ppWidget = NULL;
	}
	return 1;
}

static int __xuiTimelineMutateLayerRender(xui_widget pWidget, int iLayer,
	const xui_timeline_layer_t* pLayer, xui_draw_context pDraw, xui_rect_t tRect,
	int iState, void* pUser)
{
	timeline_mutate_render_data_t* pData = (timeline_mutate_render_data_t*)pUser;
	(void)pLayer;
	(void)pDraw;
	(void)tRect;
	(void)iState;
	if ( pData != NULL ) {
		pData->iCalls++;
		if ( pData->iCalls == 1 ) {
			pData->iMutationResult = xuiTimeLineViewSetLayerColor(pWidget, iLayer,
				XUI_COLOR_RGBA(17, 34, 51, 255));
		}
	}
	return 0;
}

static int __xuiTimelineTestRender(xui_context pContext, xui_surface pTarget)
{
	xui_rect_i_t tFullRect;
	tFullRect = (xui_rect_i_t){0, 0, 760, 420};
	return xuiRender(pContext, pTarget, &tFullRect, 1);
}

static int __xuiTimelineTestClickEx(xui_context pContext, float fX, float fY, uint32_t iModifiers);

static int __xuiTimelineTestClick(xui_context pContext, float fX, float fY)
{
	return __xuiTimelineTestClickEx(pContext, fX, fY, 0u);
}

static int __xuiTimelineTestRightClick(xui_context pContext, float fX, float fY)
{
	int iRet;
	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_RIGHT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_RIGHT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	return iRet;
}

static int __xuiTimelineTestClickEx(xui_context pContext, float fX, float fY, uint32_t iModifiers)
{
	int iRet;
	int iReset;
	iRet = xuiInputSetModifiers(pContext, iModifiers);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	iReset = xuiInputSetModifiers(pContext, 0u);
	if ( iRet == XUI_OK ) iRet = iReset;
	return iRet;
}

static int __xuiTimelineTestDrag(xui_context pContext, float fX0, float fY0, float fX1, float fY1, uint32_t iModifiers)
{
	int iRet;
	int iReset;
	iRet = xuiInputSetModifiers(pContext, iModifiers);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerMove(pContext, fX0, fY0, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerDown(pContext, fX0, fY0, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMove(pContext, fX1, fY1, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext, fX1, fY1, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	iReset = xuiInputSetModifiers(pContext, 0u);
	if ( iRet == XUI_OK ) iRet = iReset;
	return iRet;
}

static int __xuiTimelineCurrentChanging(xui_widget pWidget, int iOldFrame, int iNewFrame, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iOldFrame;
	(void)iNewFrame;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iCurrentChanging++;
	return 1;
}

static void __xuiTimelineCurrentChanged(xui_widget pWidget, int iOldFrame, int iNewFrame, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iOldFrame;
	(void)iNewFrame;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iCurrentChanged++;
}

static void __xuiTimelineTrimOnCurrentChanged(xui_widget pWidget, int iOldFrame, int iNewFrame, void* pUser)
{
	(void)iOldFrame;
	(void)iNewFrame;
	*(int*)pUser = xuiTimeLineViewSetFrameCount(pWidget, 179);
}

static int __xuiTimelineLayerChanging(xui_widget pWidget, int iLayer, int iChange, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iLayer;
	(void)iChange;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) {
		pData->iLayerChanging++;
		pData->iLastLayerChanging = iChange;
		if ( iChange == XUI_TIMELINE_LAYER_CHANGE_SELECT && !pData->bAllowLayerSelect ) return 0;
	}
	return 1;
}

static void __xuiTimelineLayerChanged(xui_widget pWidget, int iLayer, int iChange, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iLayer;
	(void)iChange;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) {
		pData->iLayerChanged++;
		pData->iLastLayerChanged = iChange;
	}
}

static int __xuiTimelineFrameChanging(xui_widget pWidget, int iLayer, int iFrame, int iOldType, int iNewType, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iLayer;
	(void)iFrame;
	(void)iOldType;
	(void)iNewType;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iFrameChanging++;
	return 1;
}

static void __xuiTimelineFrameChanged(xui_widget pWidget, int iLayer, int iFrame, int iOldType, int iNewType, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iLayer;
	(void)iFrame;
	(void)iOldType;
	(void)iNewType;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iFrameChanged++;
}

static int __xuiTimelineSpanChanging(xui_widget pWidget, int iSpanId, int iChange, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iSpanId;
	(void)iChange;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iSpanChanging++;
	return 1;
}

static void __xuiTimelineSpanChanged(xui_widget pWidget, int iSpanId, int iChange, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iSpanId;
	(void)iChange;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iSpanChanged++;
}

static void __xuiTimelineLayerSelected(xui_widget pWidget, int iLayer, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iLayer;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iLayerSelected++;
}

static int __xuiTimelineContextOpening(xui_widget pWidget, const xui_timeline_hit_t* pHit, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)pHit;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iContextOpen++;
	return 1;
}

static void __xuiTimelineContextCommand(xui_widget pWidget, int iCommand, const xui_timeline_hit_t* pHit, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iCommand;
	(void)pHit;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iContextCommand++;
}

static void __xuiTimelineFrameClick(xui_widget pWidget, int iLayer, int iFrame, int iButton, int iModifiers, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iLayer;
	(void)iFrame;
	(void)iButton;
	(void)iModifiers;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iFrameClick++;
}

static void __xuiTimelineFrameDoubleClick(xui_widget pWidget, int iLayer, int iFrame, int iButton, int iModifiers, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iLayer;
	(void)iFrame;
	(void)iButton;
	(void)iModifiers;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iFrameDoubleClick++;
}

static void __xuiTimelineSelectionChanged(xui_widget pWidget, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iSelectionChanged++;
}

static int __xuiTimelineLayerRender(xui_widget pWidget, int iLayer, const xui_timeline_layer_t* pLayer, xui_draw_context pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iLayer;
	(void)pLayer;
	(void)pDraw;
	(void)tRect;
	(void)iState;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iRenderLayer++;
	return 0;
}

static int __xuiTimelineFrameRender(xui_widget pWidget, int iLayer, int iFrame, const xui_timeline_frame_t* pFrame, xui_draw_context pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	timeline_test_data_t* pData;
	(void)pWidget;
	(void)iLayer;
	(void)iFrame;
	(void)pFrame;
	(void)pDraw;
	(void)tRect;
	(void)iState;
	pData = (timeline_test_data_t*)pUser;
	if ( pData != NULL ) pData->iRenderFrame++;
	return 0;
}

typedef struct timeline_audit_data_t {
	xui_test_hooks hooks;
	xui_rect_t tPaintCell, tPaintLayer;
	xui_timeline_hit_t tContextHit;
	int iSeenClips;
	int iFrames;
	int iUnexpectedFrames;
	int iSelectedFrames, iSelectionMismatches;
	int iCalls;
	int iClicks;
	int iResult;
} timeline_audit_data_t;

static xui_draw_line_proc onAuditDrawLine;
static int iAuditLines;
static int bAuditDense;

static int __xuiTimelineAuditLine(xui_test_hooks hooks, xui_draw_context pDraw,
	float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	if ( bAuditDense && ++iAuditLines > 2048 ) return XUI_ERROR_INVALID_STATE;
	return onAuditDrawLine(hooks, pDraw, fX0, fY0, fX1, fY1, fWidth, iColor);
}

static int __xuiTimelineAuditLayer(xui_widget pWidget, int iLayer, const xui_timeline_layer_t* pLayer,
	xui_draw_context pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	timeline_audit_data_t* pData = pUser;
	if ( iLayer == 1 ) pData->tPaintLayer = tRect;
	xui_rect_t tClip;
	int bClip;
	if ( pData->hooks->drawClipGet(pData->hooks, pDraw, &tClip, &bClip) == XUI_OK && bClip &&
	     tClip.fX == 0.0f && tClip.fY == 24.0f && tClip.fW == 100.0f ) pData->iSeenClips |= 1;
	return 0;
}

static int __xuiTimelineAuditRuler(xui_widget pWidget, int iFrame,
	xui_draw_context pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	timeline_audit_data_t* pData = pUser;
	xui_rect_t tClip;
	int bClip;
	if ( pData->hooks->drawClipGet(pData->hooks, pDraw, &tClip, &bClip) == XUI_OK && bClip &&
	     tClip.fX == 100.0f && tClip.fY == 0.0f && tClip.fH == 24.0f ) pData->iSeenClips |= 2;
	return 0;
}

static int __xuiTimelineAuditFrame(xui_widget pWidget, int iLayer, int iFrame,
	const xui_timeline_frame_t* pFrame, xui_draw_context pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	timeline_audit_data_t* pData = pUser;
	pData->iFrames++;
	pData->tPaintCell = tRect;
	if ( iLayer != 0 || iFrame != 2 ) pData->iUnexpectedFrames++;
	int selected = (iState & XUI_TIMELINE_STATE_SELECTED) != 0;
	pData->iSelectedFrames += selected;
	if ( selected != xuiTimeLineViewIsFrameSelected(pWidget, iLayer, iFrame) ) pData->iSelectionMismatches++;
	return 0;
}

static int __xuiTimelineAuditContext(xui_widget pWidget, const xui_timeline_hit_t* pHit, void* pUser)
{
	timeline_audit_data_t* pData = pUser;
	pData->tContextHit = *pHit;
	return 0;
}

static int __xuiTimelineAuditTrim(xui_widget pWidget, int iOldFrame, int iNewFrame, void* pUser)
{
	timeline_audit_data_t* pData = pUser;
	pData->iCalls++;
	pData->iResult = xuiTimeLineViewSetFrameCount(pWidget, 8);
	return 1;
}

static void __xuiTimelineAuditRemove(xui_widget pWidget, int iOldFrame, int iNewFrame, void* pUser)
{
	timeline_audit_data_t* pData = pUser;
	pData->iCalls++;
	pData->iResult = xuiTimeLineViewRemoveLayer(pWidget, 0);
}

static void __xuiTimelineAuditClick(xui_widget pWidget, int iLayer, int iFrame,
	int iButton, int iModifiers, void* pUser)
{
	timeline_audit_data_t* pData = pUser;
	pData->iClicks++;
}

static void __xuiTimelineAuditHide(xui_widget pWidget, int iLayer, int iFrame,
	int iButton, int iModifiers, void* pUser)
{
	timeline_audit_data_t* pData = pUser;
	pData->iClicks++;
	pData->iResult = xuiWidgetSetVisible(pWidget, 0);
}

static int __xuiTimelineRunAudit(void)
{
	const int iParityFrame = 10000003;
	const xui_timeline_view_desc_t tDesc = {.iSize=sizeof(tDesc), .iFrameCount=1000,
		.fLayerHeaderWidth=100, .fFrameWidth=10, .fRowHeight=20, .fRulerHeight=24,
		.iScrollbarMode=XUI_SCROLLBAR_MODE_FULL};
	xui_test_recorder_t tState;
	timeline_audit_data_t tAudit = {0};
	xui_timeline_hit_t tHit;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pTimeline = NULL;
	xui_surface pTarget = NULL;
	int iFailed = 0;
	int iRet;
	int i;
	int iMiddleLines;
	float fOffset;

#define AUDIT_EXPECT(expr, msg) do { \
	if ( !(expr) ) { printf("timeline audit failed: %s\n", (msg)); iFailed++; } \
} while ( 0 )

	xuiTestRecorderInit(&tState);
	onAuditDrawLine = tState.hooks.drawLine;
	tState.hooks.drawLine = __xuiTimelineAuditLine;
	tAudit.hooks = &tState.hooks;
	iRet = xuiCreate(&pContext);
	if ( iRet == XUI_OK ) iRet = xuiTestRecord(pContext, &tState.hooks);
	if ( iRet == XUI_OK ) iRet = xuiInputViewport(pContext, 760, 420);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(pContext, &pRoot);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 760, 420});
	if ( iRet == XUI_OK ) iRet = xuiSetRootWidget(pContext, pRoot);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewCreate(pContext, &pTimeline, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pTimeline, (xui_rect_t){20, 20, 320, 130});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pTimeline);
	for ( i = 0; i < 12 && iRet == XUI_OK; ++i ) iRet = xuiTimeLineViewAddLayer(pTimeline, "audit", NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrame(pTimeline, 0, 2, XUI_TIMELINE_FRAME_KEY, NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrame(pTimeline, 8, 2, XUI_TIMELINE_FRAME_KEY, NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrame(pTimeline, 0, 0, XUI_TIMELINE_FRAME_KEY, NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetRenderers(pTimeline, __xuiTimelineAuditLayer,
		__xuiTimelineAuditRuler, __xuiTimelineAuditFrame, NULL, &tAudit);
	if ( iRet == XUI_OK ) iRet = xuiTestSurfaceCreate(&tState, &pTarget, 760, 420, XUI_SURFACE_USAGE_TARGET);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 15, 10);
	XUI_TEST_CHECK(iRet == XUI_OK, "timeline audit fixture");
	iRet = __xuiTimelineTestRender(pContext, pTarget);
	AUDIT_EXPECT(iRet == XUI_OK && tAudit.iSeenClips == 3, "fixed headers clip their callbacks to separate regions");
	AUDIT_EXPECT(iRet == XUI_OK && tAudit.iFrames == 1 && tAudit.iUnexpectedFrames == 0,
		"only intersecting sparse records invoke frame renderers");
	/* The marker initially on layer zero moves with its custom height. */
	iRet = xuiTimeLineViewSetFrameWidth(pTimeline, 10.5f);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetLayerHeight(pTimeline, 0, 20.25f);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetLayerHeight(pTimeline, 1, 20.5f);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewMoveLayer(pTimeline, 0, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewSetLayerHeight(pTimeline, 0, XUI_LAYOUT_UNBOUNDED)
		== XUI_ERROR_INVALID_ARGUMENT, "reject overflowing layer height after reorder");
	iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 10.75f, 2.25f);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	xui_rect_t cell = tAudit.tPaintCell;
	AUDIT_EXPECT(iRet == XUI_OK && cell.fX == 10 && cell.fW == 11 && cell.fY == 18 && cell.fH == 21 &&
		tAudit.tPaintLayer.fY == 24 + cell.fY && tAudit.tPaintLayer.fH == cell.fH,
		"fractional layer and frame renderers share cumulative pixel edges");
	AUDIT_EXPECT(xuiTimeLineViewHitTest(pTimeline, 110, 42, &tHit) == XUI_OK &&
		tHit.iLayer == 1 && tHit.iFrame == 2 && tHit.tRect.fW == cell.fW && tHit.tRect.fH == cell.fH &&
		xuiTimeLineViewHitTest(pTimeline, 109.75f, 41.75f, &tHit) == XUI_OK &&
		tHit.iLayer == 0 && tHit.iFrame == 1 &&
		xuiTimeLineViewHitTest(pTimeline, 35, 42, &tHit) == XUI_OK && tHit.iLayer == 1,
		"fractional frame and header boundaries belong to the painted layer");
	AUDIT_EXPECT(__xuiTimelineTestClick(pContext, 130, 28) == XUI_OK && xuiTimeLineViewGetCurrentFrame(pTimeline) == 2,
		"stationary ruler release stays on the painted frame");
	tAudit.iFrames = 0;
	iRet = xuiTimeLineViewSetOffset(pTimeline, 10.25f, 2.25f);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	AUDIT_EXPECT(iRet == XUI_OK && tAudit.iFrames == 1 && tAudit.tPaintCell.fX == 11,
		"skip a frame whose rounded right edge ends at the viewport origin");
	iRet = xuiTimeLineViewMoveLayer(pTimeline, 1, 0);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetLayerHeight(pTimeline, 0, 20);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetLayerHeight(pTimeline, 1, 20);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrameWidth(pTimeline, 10);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 15, 10);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore timeline metrics");
	iRet = xuiTimeLineViewHitTest(pTimeline, 101, 24, &tHit);
	AUDIT_EXPECT(iRet == XUI_OK && tHit.iType == XUI_TIMELINE_HIT_FRAME && tHit.iLayer == 0 && tHit.iFrame == 1,
		"ruler bottom belongs to the frame grid");
	iRet = xuiTimeLineViewHitTest(pTimeline, 100, 40, &tHit);
	AUDIT_EXPECT(iRet == XUI_OK && tHit.iType == XUI_TIMELINE_HIT_FRAME && tHit.iLayer == 1 && tHit.iFrame == 1,
		"layer header right edge belongs to the frame grid");
	iRet = xuiTimeLineViewHitTest(pTimeline, 318, 128, &tHit);
	AUDIT_EXPECT(iRet == XUI_OK && tHit.iType == XUI_TIMELINE_HIT_NONE,
		"reserved scrollbar corner is not a frame cell");
	iRet = xuiTimeLineViewSelectFrame(pTimeline, 0, 2, 1);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRightClick(pContext, 155, 28);
	AUDIT_EXPECT(iRet == XUI_OK && xuiTimeLineViewIsFrameSelected(pTimeline, 0, 2) && xuiOverlayTop(pContext) == NULL,
		"right-clicking the ruler does not discard the frame selection");

	iRet = xuiTimeLineViewSetCurrentFrame(pTimeline, 0);
	if ( iRet == XUI_OK ) iRet = xuiSetFocusWidget(pContext, pTimeline);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetCurrentFrameCallbacks(pTimeline, __xuiTimelineAuditTrim, NULL, &tAudit);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyDown(pContext, XUI_KEY_END, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	AUDIT_EXPECT(iRet == XUI_OK && tAudit.iCalls == 1 && tAudit.iResult == XUI_OK &&
		xuiTimeLineViewGetFrameCount(pTimeline) == 8 && xuiTimeLineViewGetCurrentFrame(pTimeline) == 0,
		"keyboard End does not publish a frame removed by its changing callback");

	iRet = xuiTimeLineViewSetCurrentFrameCallbacks(pTimeline, NULL, NULL, NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrameCount(pTimeline, 1000);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetCurrentFrame(pTimeline, 0);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewClearSelection(pTimeline);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 0, 0);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetCurrentFrameCallbacks(pTimeline, NULL, __xuiTimelineAuditRemove, &tAudit);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrameClick(pTimeline, __xuiTimelineAuditClick, NULL, &tAudit);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerDown(pContext, 145, 52, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	AUDIT_EXPECT(iRet == XUI_OK && tAudit.iCalls == 2 && tAudit.iResult == XUI_OK && tAudit.iClicks == 0 &&
		xuiTimeLineViewGetSelectionCount(pTimeline) == 0 && xuiGetPointerCapture(pContext) == NULL,
		"removing the pressed layer in a callback does not select/click its replacement or capture");
	(void)xuiInputPointerUp(pContext, 145, 52, XUI_POINTER_BUTTON_LEFT, 0);
	(void)xuiDispatchPendingEvents(pContext);

	tAudit.iClicks = 0;
	iRet = xuiTimeLineViewSetCurrentFrameCallbacks(pTimeline, NULL, NULL, NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrameClick(pTimeline, __xuiTimelineAuditHide, NULL, &tAudit);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerDown(pContext, 155, 52, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	AUDIT_EXPECT(iRet == XUI_OK && tAudit.iClicks == 1 && tAudit.iResult == XUI_OK &&
		xuiGetPointerCapture(pContext) == NULL, "frame click hiding the timeline does not acquire capture");
	(void)xuiInputPointerUp(pContext, 155, 52, XUI_POINTER_BUTTON_LEFT, 0);
	(void)xuiDispatchPendingEvents(pContext);

	iRet = xuiWidgetSetVisible(pTimeline, 1);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetRenderers(pTimeline, NULL, NULL, NULL, NULL, NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrameWidthRange(pTimeline, 0x1p-20f, 40);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrameWidth(pTimeline, 0x1p-20f);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrameCount(pTimeline, INT_MAX);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 1500, 0);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewGetOffset(pTimeline, &fOffset, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && fOffset == 1500, "dense timeline accepts subpixel width and a large offset");
	iRet = xuiTimeLineViewHitTest(pTimeline, 228, 34, &tHit);
	AUDIT_EXPECT(iRet == XUI_OK && tHit.iType == XUI_TIMELINE_HIT_FRAME && tHit.iFrame == 1707081728 && tHit.tRect.fX == 228 && tHit.tRect.fW == 1,
		"dense hit test resolves a frame at a large offset");
	bAuditDense = 1;
	iRet = xuiWidgetInvalidate(pTimeline, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	AUDIT_EXPECT(iRet == XUI_OK && iAuditLines > 500 && iAuditLines <= 2048,
		"dense rendering emits visible grid lines within a pixel-scale budget");
	iMiddleLines = iAuditLines;
	iAuditLines = 0;
	iRet = xuiTimeLineViewSetOffset(pTimeline, 3000, 0);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewGetOffset(pTimeline, &fOffset, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && fOffset == 1836, "dense timeline scrolls to the last viewport");
	iRet = __xuiTimelineTestRender(pContext, pTarget);
	AUDIT_EXPECT(iRet == XUI_OK && iAuditLines > 500 && iAuditLines <= 2048,
		"programmatic offset repaints the dense grid at the INT_MAX end");
	printf("timeline audit: dense line calls=%d middle, %d end\n", iMiddleLines, iAuditLines);
	iAuditLines = 0;
	iRet = xuiTimeLineViewEnsureFrameVisible(pTimeline, 0, 0);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewGetOffset(pTimeline, &fOffset, NULL);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	AUDIT_EXPECT(iRet == XUI_OK && fOffset == 0 && iAuditLines > 500 && iAuditLines <= 2048,
		"ensure-frame-visible repaints the dense grid at the start");
	printf("timeline audit: dense line calls=%d start\n", iAuditLines);

	bAuditDense = 0;
	tAudit.iSelectedFrames = 0;
	iRet = xuiTimeLineViewClearSelection(pTimeline);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSelectRange(pTimeline, 0, 63, 0, 64, 1);
	for ( int frame = 63; iRet == XUI_OK && frame <= 128; frame += 64 ) {
		iRet = xuiTimeLineViewSetFrame(pTimeline, 0, frame, XUI_TIMELINE_FRAME_KEY, NULL);
		if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrame(pTimeline, 0, frame + 1, XUI_TIMELINE_FRAME_KEY, NULL);
	}
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetRenderers(pTimeline, NULL, NULL, __xuiTimelineAuditFrame, NULL, &tAudit);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	AUDIT_EXPECT(iRet == XUI_OK && tAudit.iSelectedFrames == 2 && !tAudit.iSelectionMismatches,
		"selected frames across column 64 do not alias later markers in a dense view");
	tAudit.iFrames = 0;
	iRet = xuiTimeLineViewSetFrameCount(pTimeline, 12000000);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrameWidth(pTimeline, 10);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrame(pTimeline, 0, iParityFrame, XUI_TIMELINE_FRAME_KEY, NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetCurrentFrame(pTimeline, iParityFrame);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetRenderers(pTimeline, NULL, NULL, __xuiTimelineAuditFrame, NULL, &tAudit);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetContextMenu(pTimeline, __xuiTimelineAuditContext, NULL, &tAudit);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 100000000, 0);
	if ( iRet == XUI_OK ) iRet = xuiSetFocusWidget(pContext, pTimeline);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewHitTest(pTimeline, 135, 34, &tHit);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyDown(pContext, XUI_KEY_CONTEXT_MENU, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	AUDIT_EXPECT(iRet == XUI_OK && tAudit.iFrames == 1 && tHit.iLayer == 0 &&
		tHit.iFrame == iParityFrame && tAudit.tContextHit.iLayer == 0 && tAudit.tContextHit.iFrame == iParityFrame &&
		tHit.tRect.fX == 130 && tHit.tRect.fX == 100 + tAudit.tPaintCell.fX &&
		tHit.tRect.fY == 24 + tAudit.tPaintCell.fY &&
		tHit.tRect.fW == tAudit.tPaintCell.fW && tHit.tRect.fH == tAudit.tPaintCell.fH &&
		tAudit.tContextHit.tRect.fX == tHit.tRect.fX && tAudit.tContextHit.tRect.fY == tHit.tRect.fY &&
		tAudit.tContextHit.tRect.fW == tHit.tRect.fW && tAudit.tContextHit.tRect.fH == tHit.tRect.fH,
		"keyboard context anchor, hit rect, and frame paint agree at a large offset");
	printf("timeline audit: %d failing checks\n", iFailed);

cleanup:
	if ( pTarget != NULL ) tState.hooks.surfaceDestroy(&tState.hooks, pTarget);
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed != 0;
#undef AUDIT_EXPECT
}

typedef struct timeline_span_hit_audit_t {
	int arrIds[2];
	int iPainted;
	int iHovered;
	int iSelected;
	int iContextCalls;
	xui_rect_t arrPaint[2];
	xui_timeline_hit_t tContextHit;
} timeline_span_hit_audit_t;

static const uint32_t arrLargeSpanColors[] = {0x123456ffu, 0x654321ffu};
static xui_rect_t arrLargeSpanFills[2];
static int iLargeSpanFillMask;
static xui_draw_rect_fill_proc onSpanAuditFill;

static int __xuiTimelineSpanHitFill(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	for ( int i = 0; i < 2; ++i ) {
		if ( iColor != arrLargeSpanColors[i] ) continue;
		arrLargeSpanFills[i] = tRect;
		iLargeSpanFillMask |= 1 << i;
	}
	return onSpanAuditFill(hooks, pDraw, tRect, iColor);
}

static int __xuiTimelineSpanHitPaint(xui_widget pWidget, int iLayer, int iSpanId,
	const xui_timeline_span_t* pSpan, xui_draw_context pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	timeline_span_hit_audit_t* pAudit = pUser;
	for ( int i = 0; i < 2; ++i ) {
		if ( pAudit->arrIds[i] != iSpanId ) continue;
		pAudit->arrPaint[i] = tRect;
		pAudit->iPainted |= 1 << i;
		if ( iState & XUI_TIMELINE_STATE_HOVER ) pAudit->iHovered |= 1 << i;
		else pAudit->iHovered &= ~(1 << i);
		if ( iState & XUI_TIMELINE_STATE_SELECTED ) pAudit->iSelected |= 1 << i;
		else pAudit->iSelected &= ~(1 << i);
	}
	return 0;
}

static int __xuiTimelineHover(xui_context context, int x, int y)
{
	return xuiInputPointerMove(context, x, y, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK && xuiRenderPrepare(context) == XUI_OK;
}

static int __xuiTimelineSpanHitContext(xui_widget pWidget, const xui_timeline_hit_t* pHit, void* pUser)
{
	timeline_span_hit_audit_t* pAudit = pUser;
	pAudit->iContextCalls++;
	pAudit->tContextHit = *pHit;
	return 0;
}

static int __xuiTimelineSpanHitRightClick(xui_context pContext, void* pNativeWindow, float fX, float fY)
{
#ifdef _WIN32
	if ( pNativeWindow != NULL ) {
		HWND pWindow = pNativeWindow;
		const LPARAM iPoint = MAKELPARAM((int)fX, (int)fY);
		const xui_rect_t tClient = {0, 0, 600, 340};
		int iRet;
		SendMessageW(pWindow, WM_RBUTTONDOWN, MK_RBUTTON, iPoint);
		iRet = xuiPumpInputRect(pContext, tClient);
		if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
		SendMessageW(pWindow, WM_RBUTTONUP, 0, iPoint);
		if ( iRet == XUI_OK ) iRet = xuiPumpInputRect(pContext, tClient);
		return iRet == XUI_OK ? xuiDispatchPendingEvents(pContext) : iRet;
	}
#endif
	return __xuiTimelineTestRightClick(pContext, fX, fY);
}

static int __xuiTimelineRunSpanHitAudit(void* pNativeWindow)
{
	const xui_timeline_view_desc_t tDesc = {.iSize=sizeof(tDesc), .iFrameCount=100,
		.fLayerHeaderWidth=100, .fFrameWidth=10, .fRowHeight=20, .fRulerHeight=24,
		.iScrollbarMode=XUI_SCROLLBAR_MODE_FULL};
	xui_test_recorder_t tState;
	timeline_span_hit_audit_t tAudit = {0};
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pTimeline = NULL;
	xui_surface pTarget = NULL;
	xui_rect_t tViewport;
	xui_rect_t tTop;
	xui_timeline_hit_t tHit;
	xui_timeline_span_t tSpan;
	float fX, fY;
	int iChecks = 0;
	int iFailed = 0;
	int iRet;

#define SPAN_EXPECT(expr, msg) do { \
	iChecks++; \
	if ( !(expr) ) { printf("timeline span hit failed: %s\n", (msg)); iFailed++; } \
} while ( 0 )

	xuiTestRecorderInit(&tState);
	onSpanAuditFill = tState.hooks.drawRectFill;
	tState.hooks.drawRectFill = __xuiTimelineSpanHitFill;
	iRet = xuiCreate(&pContext);
	if ( iRet == XUI_OK ) iRet = xuiTestRecord(pContext, &tState.hooks);
	if ( iRet == XUI_OK ) iRet = xuiInputViewport(pContext, 600, 340);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(pContext, &pRoot);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 600, 340});
	if ( iRet == XUI_OK ) iRet = xuiSetRootWidget(pContext, pRoot);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewCreate(pContext, &pTimeline, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pTimeline, (xui_rect_t){20, 20, 320, 130});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pTimeline);
	for ( int i = 0; i < 8 && iRet == XUI_OK; ++i ) iRet = xuiTimeLineViewAddLayer(pTimeline, "span audit", NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddSpan(pTimeline, 1, 2, 8, XUI_TIMELINE_SPAN_HOLD, "lower", &tAudit.arrIds[0]);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddSpan(pTimeline, 1, 4, 6, XUI_TIMELINE_SPAN_HOLD, "upper", &tAudit.arrIds[1]);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetRenderers(pTimeline, NULL, NULL, NULL, __xuiTimelineSpanHitPaint, &tAudit);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetContextMenu(pTimeline, __xuiTimelineSpanHitContext, NULL, &tAudit);
	if ( iRet == XUI_OK ) iRet = xuiTestSurfaceCreate(&tState, &pTarget, 600, 340, XUI_SURFACE_USAGE_TARGET);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 25.5f, 9.5f);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSelectFrame(pTimeline, 1, 5, 1);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && tAudit.iPainted == 3 && tAudit.arrPaint[0].fX < 0.0f, "scrolled span hit fixture");
	tViewport = xuiWidgetGetWorldRect(xuiTimeLineViewGetViewportWidget(pTimeline));
	tTop = tAudit.arrPaint[1];
	tTop.fX += tViewport.fX - 20.0f;
	tTop.fY += tViewport.fY - 20.0f;
	fX = tTop.fX + tTop.fW / 2;
	fY = tTop.fY + tTop.fH / 2;
	SPAN_EXPECT(xuiTimeLineViewHitTest(pTimeline, tTop.fX - 1, fY, &tHit) == XUI_OK &&
		tHit.iType == XUI_TIMELINE_HIT_SPAN && tHit.iSpanId == tAudit.arrIds[0] && tHit.iFrame == 4,
		"left inset hits the visible lower span, not the unpainted upper span");
	SPAN_EXPECT(xuiTimeLineViewHitTest(pTimeline, tTop.fX, fY, &tHit) == XUI_OK &&
		tHit.iType == XUI_TIMELINE_HIT_SPAN && tHit.iSpanId == tAudit.arrIds[1] && tHit.iFrame == 4,
		"left edge hits the topmost painted span");
	SPAN_EXPECT(tHit.tRect.fX == tTop.fX && tHit.tRect.fY == tTop.fY &&
		tHit.tRect.fW == tTop.fW && tHit.tRect.fH == tTop.fH, "reported span bounds match its renderer");
	SPAN_EXPECT(xuiTimeLineViewHitTest(pTimeline, tTop.fX + tTop.fW, fY, &tHit) == XUI_OK &&
		tHit.iType == XUI_TIMELINE_HIT_SPAN && tHit.iSpanId == tAudit.arrIds[0] && tHit.iFrame == 6,
		"right edge excludes the upper span");
	SPAN_EXPECT(xuiTimeLineViewHitTest(pTimeline, fX, tTop.fY - 1, &tHit) == XUI_OK &&
		tHit.iType == XUI_TIMELINE_HIT_SELECTION && tHit.iSpanId == -1 && tHit.iFrame == 5,
		"unpainted row top preserves the selected-cell hit");
	SPAN_EXPECT(xuiTimeLineViewHitTest(pTimeline, fX, tTop.fY + tTop.fH, &tHit) == XUI_OK &&
		tHit.iType == XUI_TIMELINE_HIT_SELECTION && tHit.iSpanId == -1 && tHit.iFrame == 5,
		"bottom edge excludes the span");
	SPAN_EXPECT(xuiTimeLineViewHitTest(pTimeline, tViewport.fX - 20, fY, &tHit) == XUI_OK &&
		tHit.iType == XUI_TIMELINE_HIT_SPAN && tHit.iSpanId == tAudit.arrIds[0], "left-clipped span stays hittable inside the viewport");
	SPAN_EXPECT(xuiTimeLineViewHitTest(pTimeline, tViewport.fX - 21, fY, &tHit) == XUI_OK &&
		tHit.iSpanId == -1 && tHit.iFrame == -1, "left-clipped span is not hittable in the fixed header");
	SPAN_EXPECT(__xuiTimelineHover(pContext, 20 + fX, 20 + fY) && tAudit.iHovered == 2,
		"the middle of an overlap hovers only the top span");
	tAudit.iPainted = 0;
	SPAN_EXPECT(__xuiTimelineHover(pContext, 20 + tTop.fX, 20 + fY) &&
		tAudit.iHovered == 2 && tAudit.iPainted == 0, "same span reuses its cache across frames");
	SPAN_EXPECT(__xuiTimelineHover(pContext, 20 + tTop.fX - 1, 20 + fY) && tAudit.iHovered == 1,
		"moving one pixel within frame 4 switches hover to the exposed lower span");
	SPAN_EXPECT(__xuiTimelineHover(pContext, 20 + tTop.fX, 20 + tTop.fY - 1) && !tAudit.iHovered,
		"unpainted inset is outside both spans even at their start frame");
	SPAN_EXPECT(__xuiTimelineTestDrag(pContext, 20 + fX, 20 + fY, 20 + tTop.fX - 1, 20 + fY, 0) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK && tAudit.iHovered == 1 && !xuiGetPointerCapture(pContext),
		"drag release restores hover at the final span without another move");
	SPAN_EXPECT(xuiInputPointerDownEx(pContext, 91, XUI_POINTER_TYPE_TOUCH, 20 + fX, 20 + fY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 91, XUI_POINTER_TYPE_TOUCH) == pTimeline &&
		xuiInputPointerUpEx(pContext, 91, XUI_POINTER_TYPE_TOUCH, 20 + fX, 20 + fY,
			XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK && !tAudit.iHovered &&
		!xuiGetPointerCaptureEx(pContext, 91, XUI_POINTER_TYPE_TOUCH), "touch release leaves no hover or capture");
	iRet = __xuiTimelineSpanHitRightClick(pContext, pNativeWindow, 20 + tTop.fX - 1, 20 + fY);
	SPAN_EXPECT(iRet == XUI_OK && tAudit.iContextCalls == 1 && tAudit.tContextHit.iSpanId == tAudit.arrIds[0],
		"right-click context targets the visible lower span");
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewRunContextCommand(pTimeline, XUI_TIMELINE_MENU_SPAN_CLEAR);
	SPAN_EXPECT(iRet == XUI_OK && xuiTimeLineViewGetSpan(pTimeline, tAudit.arrIds[0], &tSpan) != XUI_OK &&
		xuiTimeLineViewGetSpan(pTimeline, tAudit.arrIds[1], &tSpan) == XUI_OK, "clear removes only the visibly targeted span");

	tAudit.iPainted = 0;
	iRet = xuiTimeLineViewSetFrameWidthRange(pTimeline, 0.5f, 40);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrameWidth(pTimeline, 0.5f);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddSpan(pTimeline, 1, 99, 99, XUI_TIMELINE_SPAN_HOLD, "last", &tAudit.arrIds[0]);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 0, 0);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && (tAudit.iPainted & 1) && tAudit.arrPaint[0].fX >= 50.0f, "minimum-width span paint fixture");
	fX = tViewport.fX - 20 + tAudit.arrPaint[0].fX;
	fY = tViewport.fY - 20 + tAudit.arrPaint[0].fY + tAudit.arrPaint[0].fH / 2;
	SPAN_EXPECT(xuiTimeLineViewHitTest(pTimeline, fX, fY, &tHit) == XUI_OK &&
		tHit.iType == XUI_TIMELINE_HIT_SPAN && tHit.iSpanId == tAudit.arrIds[0] && tHit.iFrame == 99,
		"the minimum-width span can be hit past the logical end of the last frame");
	SPAN_EXPECT(xuiTimeLineViewHitTest(pTimeline, fX + tAudit.arrPaint[0].fW, fY, &tHit) == XUI_OK &&
		tHit.iType == XUI_TIMELINE_HIT_NONE, "blank space beyond that painted span is still blank");

	/* The far-left origin and width round independently at this offset. The
	 * two visible right edges must land two pixels before 20 and 50. */
	iRet = xuiTimeLineViewSetFrameWidth(pTimeline, 10);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetFrameCount(pTimeline, 100000000);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewRemoveSpan(pTimeline, tAudit.arrIds[0]);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewRemoveSpan(pTimeline, tAudit.arrIds[1]);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddSpan(pTimeline, 1, 0, 75000004, XUI_TIMELINE_SPAN_HOLD, "lower", &tAudit.arrIds[0]);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddSpan(pTimeline, 1, 0, 75000001, XUI_TIMELINE_SPAN_HOLD, "upper", &tAudit.arrIds[1]);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetSpanColor(pTimeline, tAudit.arrIds[0], arrLargeSpanColors[0]);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetSpanColor(pTimeline, tAudit.arrIds[1], arrLargeSpanColors[1]);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetOffset(pTimeline, 750000000, 0);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSelectFrame(pTimeline, 1, 0, 1);
	tAudit.iPainted = 0;
	iLargeSpanFillMask = 0;
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "large-span projection fixture");
	SPAN_EXPECT(tAudit.iSelected == 3, "clipped spans retain selection at their offscreen start frame");
	tViewport = xuiWidgetGetWorldRect(xuiTimeLineViewGetViewportWidget(pTimeline));
	fX = tViewport.fX - 20.0f;
	fY = tViewport.fY - 20.0f + 30.0f;
	printf("timeline span projection: paint mask=%d, right edges=%d, %d; fill mask=%d\n", tAudit.iPainted,
		tAudit.iPainted & 1 ? tAudit.arrPaint[0].fX + tAudit.arrPaint[0].fW : -1,
		tAudit.iPainted & 2 ? tAudit.arrPaint[1].fX + tAudit.arrPaint[1].fW : -1, iLargeSpanFillMask);
	SPAN_EXPECT((tAudit.iPainted & 1) && tAudit.arrPaint[0].fX + tAudit.arrPaint[0].fW == 48,
		"large lower span paints to its exact right edge");
	SPAN_EXPECT((tAudit.iPainted & 2) && tAudit.arrPaint[1].fX + tAudit.arrPaint[1].fW == 18,
		"large upper span does not disappear at the left clip");
	SPAN_EXPECT(iLargeSpanFillMask == 3 && arrLargeSpanFills[0].fX == 0 && arrLargeSpanFills[0].fW == 48 &&
		arrLargeSpanFills[1].fX == 0 && arrLargeSpanFills[1].fW == 18,
		"built-in fills submit only the visible strips to the raster backend");
	const struct { int iX, iSpan, iFrame; } arrHits[] = {
		{0, 1, 75000000}, {17, 1, 75000001}, {18, 0, 75000001},
		{47, 0, 75000004}, {48, -1, 75000004}, {63, -1, 75000006}
	};
	const int iChangeCount = xuiTimeLineViewGetChangeCount(pTimeline);
	int iMismatches = 0;
	for ( int i = 0; i < 128; ++i ) {
		for ( size_t j = 0; j < sizeof(arrHits) / sizeof(arrHits[0]); ++j ) {
			const int iSpan = arrHits[j].iSpan;
			if ( xuiTimeLineViewHitTest(pTimeline, fX + arrHits[j].iX, fY, &tHit) != XUI_OK ||
			     tHit.iLayer != 1 || tHit.iFrame != arrHits[j].iFrame ||
			     (iSpan < 0 ? tHit.iType != XUI_TIMELINE_HIT_FRAME || tHit.iSpanId != -1 :
			      tHit.iType != XUI_TIMELINE_HIT_SPAN || tHit.iSpanId != tAudit.arrIds[iSpan] ||
			      tHit.tRect.fX + tHit.tRect.fW != fX + (iSpan == 0 ? 48 : 18)) ) iMismatches++;
		}
	}
	printf("timeline span projection: %d/768 hit mismatches\n", iMismatches);
	SPAN_EXPECT(iMismatches == 0, "repeated hit queries respect paint order and both exclusive right edges");
	SPAN_EXPECT(xuiTimeLineViewGetChangeCount(pTimeline) == iChangeCount &&
		xuiTimeLineViewHitTest(pTimeline, fX - 1, fY, &tHit) == XUI_OK && tHit.iSpanId == -1,
		"geometry queries do not mutate state or hit spans through the fixed header");
	tAudit.iContextCalls = 0;
	iRet = __xuiTimelineSpanHitRightClick(pContext, pNativeWindow, 20 + fX + 17, 20 + fY);
	SPAN_EXPECT(iRet == XUI_OK && tAudit.iContextCalls == 1 && tAudit.tContextHit.iSpanId == tAudit.arrIds[1],
		"right-click targets the topmost long span inside its visible sliver");
	printf("timeline span hit (%s): %d/%d checks passed\n", pNativeWindow ? "Win32" : "offscreen", iChecks - iFailed, iChecks);

cleanup:
	if ( pTarget != NULL ) tState.hooks.surfaceDestroy(&tState.hooks, pTarget);
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed != 0;
#undef SPAN_EXPECT
}

#ifdef _WIN32
static int __xuiTimelineSpanHitWin32Frame(void* pUser)
{
	HWND pWindow = xgePlatformNativeHandle();
	if ( pWindow != NULL && IsWindow(pWindow) ) {
		ShowWindow(pWindow, SW_HIDE);
		*(int*)pUser = __xuiTimelineRunSpanHitAudit(pWindow);
	}
	xgeQuit();
	return XGE_OK;
}

static int __xuiTimelineRunSpanHitWin32Audit(void)
{
	const xge_desc_t tDesc = {.iWidth=600, .iHeight=340, .iFlags=XGE_INIT_OFFSCREEN,
		.iRunMode=XGE_RUN_GAME_LOOP, .sTitle="TimelineView span hit test"};
	char sName[64];
	HDESK pDesktop;
	int iRet;
	int iResult = 2;

	/* This one-shot process keeps its desktop until exit; it never switches input desktops. */
	snprintf(sName, sizeof(sName), "XUI-TimelineView-SpanHit-%lu", GetCurrentProcessId());
	pDesktop = CreateDesktopA(sName, NULL, NULL, 0, GENERIC_ALL, NULL);
	if ( pDesktop == NULL || !SetThreadDesktop(pDesktop) ) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if ( pDesktop != NULL ) CloseDesktop(pDesktop);
		return 2;
	}
	iRet = xgeInit(&tDesc);
	if ( iRet == XGE_OK ) {
		iRet = xgeRun(__xuiTimelineSpanHitWin32Frame, &iResult);
		xgeUnit();
	}
	if ( iRet != XGE_OK ) fprintf(stderr, "Win32 TimelineView host failed (%d)\n", iRet);
	return iRet == XGE_OK ? iResult : 2;
}
#endif

typedef struct {
	xui_widget pTimeline;
	int iFocus, iSelection, iValue;
} timeline_accessibility_events;

static void __xuiTimelineCountAccessibleEvent(xui_context pContext, xui_widget pWidget,
	const xui_accessibility_event_t* pEvent, void* pUser)
{
	timeline_accessibility_events* pEvents = pUser;
	(void)pContext;
	if ( pWidget != pEvents->pTimeline ) return;
	if ( pEvent->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED ) pEvents->iFocus++;
	if ( pEvent->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED ) pEvents->iSelection++;
	if ( pEvent->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED ) pEvents->iValue++;
}

static int __xuiTimelineRunAccessibilityEvents(void)
{
	const int iTail = 100000002;
	const xui_context_desc_t tContext = {.iSize=sizeof(tContext), .iSystemFontPolicy=XUI_SYSTEM_FONT_DISABLED};
	const xui_timeline_view_desc_t tDesc = {.iSize=sizeof(tDesc), .iFrameCount=iTail + 1,
		.fLayerHeaderWidth=100, .fFrameWidth=10, .fRowHeight=20, .fRulerHeight=24};
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pTimeline = NULL, pOther = NULL;
	xui_test_recorder_t hooks;
	timeline_accessibility_events tEvents;
	xui_accessible_node_t tTrack = {.iSize=sizeof(tTrack)}, tCell = {.iSize=sizeof(tCell)};
	int iFailed = 0, iChecked = 0;

#define TIMELINE_EVENT_STEP(expr, focus, selection, value, msg) do { \
	XUI_TEST_CHECK((expr) == XUI_OK && xuiUpdate(pContext, 0) == XUI_OK, msg " update"); \
	XUI_TEST_CHECK(tEvents.iFocus == (focus) && tEvents.iSelection == (selection) && \
		tEvents.iValue == (value), msg " events"); \
	tEvents.iFocus = tEvents.iSelection = tEvents.iValue = 0; \
	iChecked++; \
} while (0)

	xuiTestRecorderInit(&hooks);
	XUI_TEST_CHECK(xuiTestCreate(&hooks.hooks, &tContext, &pContext) == XUI_OK &&
		xuiSetViewportSize(pContext, 420, 180) == XUI_OK && xuiWidgetCreate(pContext, &pRoot) == XUI_OK &&
		xuiSetRootWidget(pContext, pRoot) == XUI_OK && xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiWidgetCreate(pContext, &pOther) == XUI_OK && xuiWidgetSetFocusable(pOther, 1) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pOther) == XUI_OK && xuiWidgetSetRect(pOther, (xui_rect_t){16, 8, 90, 24}) == XUI_OK &&
		xuiTimeLineViewCreate(pContext, &pTimeline, &tDesc) == XUI_OK && xuiWidgetAddChild(pRoot, pTimeline) == XUI_OK &&
		xuiWidgetSetRect(pTimeline, (xui_rect_t){20, 40, 320, 108}) == XUI_OK &&
		xuiTimeLineViewAddLayer(pTimeline, "Track A", NULL) == XUI_OK &&
		xuiTimeLineViewAddLayer(pTimeline, "Track B", NULL) == XUI_OK && xuiSetFocusWidget(pContext, pOther) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiUpdate(pContext, 0) == XUI_OK, "accessibility event fixture");
	tEvents = (timeline_accessibility_events){.pTimeline=pTimeline};
	XUI_TEST_CHECK(xuiSetAccessibilityEventCallback(pContext, __xuiTimelineCountAccessibleEvent, &tEvents) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pTimeline, 2, &tTrack) == XUI_OK && !(tTrack.iState & XUI_ACCESSIBLE_STATE_SELECTED),
		"observe the inactive track");
	TIMELINE_EVENT_STEP(xuiSetFocusWidget(pContext, pTimeline), 1, 0, 0, "enter TimelineView");
	TIMELINE_EVENT_STEP(xuiWidgetPerformAccessibleAction(pTimeline, tTrack.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL),
		1, 1, 0, "select Track B");
	TIMELINE_EVENT_STEP(xuiWidgetPerformAccessibleAction(pTimeline, tTrack.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL),
		0, 0, 0, "select same track");
	TIMELINE_EVENT_STEP(xuiTimeLineViewSetCurrentFrame(pTimeline, iTail), 1, 0, 1, "scrub to distant tail");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pTimeline) == 4 &&
		xuiWidgetGetAccessibleNode(pTimeline, 3, &tCell) == XUI_OK && tCell.iParentId == tTrack.iId &&
		tCell.iColumn == iTail && (tCell.iState & XUI_ACCESSIBLE_STATE_FOCUSED), "only active tail is materialized");
	TIMELINE_EVENT_STEP(xuiWidgetPerformAccessibleAction(pTimeline, tCell.iId, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL),
		0, 0, 0, "reveal active tail");
	TIMELINE_EVENT_STEP(xuiTimeLineViewSelectRange(pTimeline, 1, iTail - 2, 1, iTail, 1), 0, 0, 0, "select frame range");
	XUI_TEST_CHECK(xuiTimeLineViewGetSelectionCount(pTimeline) == 3, "three model frames selected");
	TIMELINE_EVENT_STEP(xuiTimeLineViewMoveLayer(pTimeline, 1, 0), 0, 0, 0, "reorder active track");
	TIMELINE_EVENT_STEP(xuiTimeLineViewSetFrameCount(pTimeline, 8), 1, 0, 1, "clamp shortened playback");
	XUI_TEST_CHECK(xuiTimeLineViewGetCurrentFrame(pTimeline) == 7 && xuiTimeLineViewGetSelectionCount(pTimeline) == 0 &&
		xuiWidgetPerformAccessibleAction(pTimeline, tCell.iId, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL) == XUI_ERROR_NOT_FOUND,
		"clamp retires the old frame and trims model selection");
	TIMELINE_EVENT_STEP(xuiTimeLineViewSetFrameCount(pTimeline, iTail + 1), 0, 0, 0, "regrow frame range");
	TIMELINE_EVENT_STEP(xuiTimeLineViewRemoveLayer(pTimeline, 0), 1, 1, 0, "remove active track");
	TIMELINE_EVENT_STEP(xuiTimeLineViewRemoveLayer(pTimeline, 0), 1, 1, 0, "remove last track");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pTimeline) == 1 && xuiGetFocusWidget(pContext) == pTimeline,
		"empty timeline keeps widget focus");
	TIMELINE_EVENT_STEP(xuiTimeLineViewAddLayer(pTimeline, "New track", NULL), 1, 1, 0, "add first track again");
	TIMELINE_EVENT_STEP(xuiUpdate(pContext, 0), 0, 0, 0, "repeat warm update");

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	printf("TimelineView model accessibility events: %d/13 transitions passed\n", iChecked);
	return iFailed;
#undef TIMELINE_EVENT_STEP
}

int main(int argc, char** argv)
{
	xui_test_recorder_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pTimeline;
	xui_widget pScratch;
	xui_widget pDestroyChanging;
	xui_widget pDestroyRender;
	xui_surface pTarget;
	xui_surface pTimelineCache;
	xui_font pFont;
	xui_timeline_view_desc_t tDesc;
	xui_timeline_view_desc_t tScratchDesc;
	xui_timeline_view_colors_t tColors;
	xui_timeline_frame_t tFrame;
	xui_timeline_span_t tSpan;
	xui_timeline_layer_t tLayer;
	xui_timeline_selection_t tSelection;
	xui_timeline_hit_t tHit;
	xui_event_t tEvent;
	xui_vec2_t tNatural;
	xui_vec2_t tMeasured;
	timeline_test_data_t tData;
	timeline_destroy_data_t tDestroyChanging;
	timeline_destroy_data_t tDestroyRender;
	timeline_mutate_render_data_t tMutateRender;
	int iLayerBg;
	int iLayerFx;
	int iLayerCam;
	int iSpan;
	int iContextOpenBefore;
	int iContextCommandBefore;
	int iCurrentChangedBefore;
	int iLayerChangingBefore;
	int iLayerChangedBefore;
	int iLayerSelectedBefore;
	int iSelectionChangedBefore;
	int iSelectionBefore;
	int iSpanChangeBefore;
	int iOwnerFrame;
	int iReleaseFailures = 0;
	int i;
	int iFailed;
	int iRet;
	float fFrameWidthBefore;
	float fOffsetX;
	char sLongUtf8[128];

	if ( argc == 2 && strcmp(argv[1], "--audit") == 0 ) return __xuiTimelineRunAudit();
	if ( argc == 2 && strcmp(argv[1], "--accessibility-events") == 0 ) return __xuiTimelineRunAccessibilityEvents();
	if ( argc == 2 && strcmp(argv[1], "--span-hit-audit") == 0 ) return __xuiTimelineRunSpanHitAudit(NULL);
#ifdef _WIN32
	if ( argc == 2 && strcmp(argv[1], "--span-hit-win32-audit") == 0 ) return __xuiTimelineRunSpanHitWin32Audit();
#endif

	pContext = NULL;
	pRoot = NULL;
	pTimeline = NULL;
	pScratch = NULL;
	pDestroyChanging = NULL;
	pDestroyRender = NULL;
	pTarget = NULL;
	pTimelineCache = NULL;
	pFont = NULL;
	iFailed = 0;
	memset(&tData, 0, sizeof(tData));
	tData.bAllowLayerSelect = 1;
	memset(&tDestroyChanging, 0, sizeof(tDestroyChanging));
	memset(&tDestroyRender, 0, sizeof(tDestroyRender));
	memset(&tMutateRender, 0, sizeof(tMutateRender));
	xuiTestRecorderInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = tState.hooks.fontLoadMemory(&tState.hooks, &pFont, "timeline", 8, 13.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");
	iRet = xuiInputViewport(pContext, 760.0f, 420.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");
	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 760.0f, 420.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.iFrameCount = 180;
	tDesc.fFrameRate = 24.0f;
	tDesc.fLayerHeaderWidth = 150.0f;
	tDesc.fFrameWidth = 10.0f;
	tDesc.fRowHeight = 24.0f;
	tDesc.fRulerHeight = 26.0f;
	tDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	tScratchDesc = tDesc;
	tScratchDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_FULL;
	iRet = xuiTimeLineViewCreate(pContext, &pScratch, &tScratchDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pScratch != NULL &&
		xuiTimeLineViewGetScrollbarMode(pScratch) == XUI_SCROLLBAR_MODE_FULL,
		"descriptor full scrollbar mode");
	(void)xuiWidgetDestroy(pScratch);
	pScratch = pRoot;
	tScratchDesc.fFrameRate = NAN;
	iRet = xuiTimeLineViewCreate(pContext, &pScratch, &tScratchDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pScratch == NULL,
		"invalid descriptor clears output");
	iRet = xuiTimeLineViewCreate(pContext, &pTimeline, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTimeline != NULL, "timeline create");
	iRet = xuiWidgetMeasure(pTimeline,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tNatural);
	XUI_TEST_CHECK(iRet == XUI_OK && tNatural.fX > 140.0f && tNatural.fY > 90.0f,
		"timeline intrinsic measure exceeds finite constraint");
	iRet = xuiWidgetMeasure(pTimeline, (xui_vec2_t){140.0f, 90.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 140.0f && tMeasured.fY == 90.0f,
		"timeline finite measure constraint");
	iRet = xuiWidgetMeasure(pTimeline,
		(xui_vec2_t){140.0f, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 140.0f &&
		tMeasured.fY == tNatural.fY, "timeline single-axis measure constraint");
	xuiWidgetSetRect(pTimeline, (xui_rect_t){20.0f, 20.0f, 700.0f, 260.0f});
	iRet = xuiWidgetAddChild(pRoot, pTimeline);
	XUI_TEST_CHECK(iRet == XUI_OK, "timeline add");

	iRet = xuiTimeLineViewSetCurrentFrameCallbacks(pTimeline, __xuiTimelineCurrentChanging, __xuiTimelineCurrentChanged, &tData);
	XUI_TEST_CHECK(iRet == XUI_OK, "current callbacks");
	iRet = xuiTimeLineViewSetLayerCallbacks(pTimeline, __xuiTimelineLayerChanging, __xuiTimelineLayerChanged, &tData);
	XUI_TEST_CHECK(iRet == XUI_OK, "layer callbacks");
	iRet = xuiTimeLineViewSetFrameCallbacks(pTimeline, __xuiTimelineFrameChanging, __xuiTimelineFrameChanged, &tData);
	XUI_TEST_CHECK(iRet == XUI_OK, "frame callbacks");
	iRet = xuiTimeLineViewSetSpanCallbacks(pTimeline, __xuiTimelineSpanChanging, __xuiTimelineSpanChanged, &tData);
	XUI_TEST_CHECK(iRet == XUI_OK, "span callbacks");
	iRet = xuiTimeLineViewSetLayerSelected(pTimeline, __xuiTimelineLayerSelected, &tData);
	XUI_TEST_CHECK(iRet == XUI_OK, "layer selected callback");
	iRet = xuiTimeLineViewSetContextMenu(pTimeline, __xuiTimelineContextOpening, __xuiTimelineContextCommand, &tData);
	XUI_TEST_CHECK(iRet == XUI_OK, "context callbacks");
	iRet = xuiTimeLineViewSetFrameClick(pTimeline, __xuiTimelineFrameClick, __xuiTimelineFrameDoubleClick, &tData);
	XUI_TEST_CHECK(iRet == XUI_OK, "click callbacks");
	iRet = xuiTimeLineViewSetSelectionChange(pTimeline, __xuiTimelineSelectionChanged, &tData);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection callback");
	iRet = xuiTimeLineViewSetRenderers(pTimeline, __xuiTimelineLayerRender, NULL, __xuiTimelineFrameRender, NULL, &tData);
	XUI_TEST_CHECK(iRet == XUI_OK, "render callbacks");

	iRet = xuiTimeLineViewAddLayer(pTimeline, "Background", &iLayerBg);
	XUI_TEST_CHECK(iRet == XUI_OK && iLayerBg == 0, "layer bg");
	iRet = xuiTimeLineViewAddLayer(pTimeline, "Effects", &iLayerFx);
	XUI_TEST_CHECK(iRet == XUI_OK && iLayerFx == 1, "layer fx");
	iRet = xuiTimeLineViewAddLayer(pTimeline, "Camera", &iLayerCam);
	XUI_TEST_CHECK(iRet == XUI_OK && iLayerCam == 2, "layer camera");
	XUI_TEST_CHECK(xuiTimeLineViewGetLayerCount(pTimeline) == 3, "layer count");

	iRet = xuiTimeLineViewSetLayerColor(pTimeline, iLayerFx, XUI_COLOR_RGBA(36, 173, 118, 255));
	XUI_TEST_CHECK(iRet == XUI_OK, "layer color");
	iRet = xuiTimeLineViewSetLayerVisible(pTimeline, iLayerFx, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetLayerVisible(pTimeline, iLayerFx) == 0, "layer visible toggle");
	iRet = xuiTimeLineViewSetLayerLocked(pTimeline, iLayerCam, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetLayerLocked(pTimeline, iLayerCam) == 1, "layer lock toggle");
	iRet = xuiTimeLineViewGetLayer(pTimeline, iLayerFx, &tLayer);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(tLayer.sName, "Effects") == 0, "get layer");
	{
		xui_timeline_layer_desc_t tSnapshot = {0};
		iRet = xuiTimeLineViewGetLayerDescriptor(pTimeline, iLayerFx, &tSnapshot);
		XUI_TEST_CHECK(iRet == XUI_OK && tSnapshot.iId == tLayer.iId && tSnapshot.bVisible == 0 &&
			strcmp(tSnapshot.sName, "Effects") == 0 && tSnapshot.iColor == tLayer.iColor, "get layer descriptor");
		XUI_TEST_CHECK(xuiTimeLineViewGetLayerDescriptor(pTimeline, -1, &tSnapshot) == XUI_ERROR_INVALID_ARGUMENT &&
			tSnapshot.iId == tLayer.iId && strcmp(tSnapshot.sName, "Effects") == 0, "invalid descriptor preserves layer output");
	}
	sLongUtf8[0] = 'a';
	for ( i = 0; i < 40; i++ ) memcpy(sLongUtf8 + 1 + i * 3, "\xE4\xB8\xAD", 3u);
	sLongUtf8[121] = '\0';
	iRet = xuiTimeLineViewSetLayerName(pTimeline, iLayerFx, sLongUtf8);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewGetLayer(pTimeline, iLayerFx, &tLayer);
	XUI_TEST_CHECK(iRet == XUI_OK && strlen(tLayer.sName) == 94u,
		"layer name truncates at utf8 boundary");
	iRet = xuiTimeLineViewSetLayerName(pTimeline, iLayerFx, "Effects");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore layer name");

	iRet = xuiTimeLineViewSetFrame(pTimeline, iLayerBg, 0, XUI_TIMELINE_FRAME_KEY, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "frame key");
	iRet = xuiTimeLineViewSetFrame(pTimeline, iLayerBg, 8, XUI_TIMELINE_FRAME_NORMAL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "frame normal");
	iRet = xuiTimeLineViewSetFrame(pTimeline, iLayerFx, 12, XUI_TIMELINE_FRAME_BLANK_KEY, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "frame blank key");
	iRet = xuiTimeLineViewSetFrame(pTimeline, iLayerFx, 12, 999, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "frame rejects invalid type");
	iRet = xuiTimeLineViewGetFrame(pTimeline, iLayerFx, 12, &tFrame);
	XUI_TEST_CHECK(iRet == XUI_OK && tFrame.iType == XUI_TIMELINE_FRAME_BLANK_KEY, "get frame");
	iRet = xuiTimeLineViewSetFrameUserData(pTimeline, iLayerCam, 17, &tData);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "empty frame rejects user data");

	iRet = xuiTimeLineViewAddSpan(pTimeline, iLayerBg, 0, 20, XUI_TIMELINE_SPAN_HOLD, "intro", &iSpan);
	XUI_TEST_CHECK(iRet == XUI_OK && iSpan > 0, "add span");
	iRet = xuiTimeLineViewSetSpanColor(pTimeline, iSpan, XUI_COLOR_RGBA(85, 133, 219, 210));
	XUI_TEST_CHECK(iRet == XUI_OK, "span color");
	iRet = xuiTimeLineViewSetSpanCustomType(pTimeline, iSpan, "clip");
	XUI_TEST_CHECK(iRet == XUI_OK, "span custom type");
	iRet = xuiTimeLineViewGetSpan(pTimeline, iSpan, &tSpan);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(tSpan.sLabel, "intro") == 0 && strcmp(tSpan.sCustomType, "clip") == 0, "get span");
	{
		xui_timeline_span_desc_t tSnapshot = {0};
		iRet = xuiTimeLineViewGetSpanDescriptor(pTimeline, iSpan, &tSnapshot);
		XUI_TEST_CHECK(iRet == XUI_OK && tSnapshot.iLayer == iLayerBg && tSnapshot.iId == iSpan &&
			tSnapshot.iStartFrame == 0 && tSnapshot.iEndFrame == 20 && tSnapshot.iType == XUI_TIMELINE_SPAN_HOLD &&
			strcmp(tSnapshot.sLabel, "intro") == 0 && strcmp(tSnapshot.sCustomType, "clip") == 0 &&
			tSnapshot.iColor == tSpan.iColor, "get span descriptor");
		XUI_TEST_CHECK(xuiTimeLineViewGetSpanDescriptor(pTimeline, -1, &tSnapshot) == XUI_ERROR_INVALID_ARGUMENT &&
			tSnapshot.iId == iSpan && strcmp(tSnapshot.sLabel, "intro") == 0, "invalid descriptor preserves span output");
	}
	iSpanChangeBefore = xuiTimeLineViewGetSpanChangeCount(pTimeline);
	iRet = xuiTimeLineViewSetSpanCustomType(pTimeline, iSpan, sLongUtf8);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetSpanCustomType(pTimeline, iSpan, sLongUtf8);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiTimeLineViewGetSpanChangeCount(pTimeline) == iSpanChangeBefore + 1,
		"truncated span custom type repeat is idempotent");
	iRet = xuiTimeLineViewSetSpanCustomType(pTimeline, iSpan, "clip");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore span custom type");
	iRet = xuiTimeLineViewSetSpan(pTimeline, iSpan, 0, 20, 999, "invalid");
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "span rejects invalid type");
	iRet = xuiTimeLineViewGetSpan(pTimeline, iSpan, &tSpan);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(tSpan.sLabel, "intro") == 0 && tSpan.iType == XUI_TIMELINE_SPAN_HOLD,
		"invalid span type does not mutate span");

	iRet = xuiTimeLineViewSetCurrentFrame(pTimeline, 8);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetCurrentFrame(pTimeline) == 8, "current frame");
	iRet = xuiTimeLineViewSelectRange(pTimeline, iLayerBg, 2, iLayerFx, 4, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetSelectionCount(pTimeline) == 6, "range selection");
	iRet = xuiTimeLineViewGetSelection(pTimeline, 0, &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iLayer >= 0, "get selection");
	XUI_TEST_CHECK(xuiTimeLineViewIsFrameSelected(pTimeline, iLayerBg, 2) == 1, "selection contains");

	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "update");
	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 760, 420, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "surface create");
	iRet = __xuiTimelineTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && tData.iRenderFrame > 0 && tData.iRenderLayer > 0, "render callbacks fire");
	iLayerChangingBefore = tData.iLayerChanging;
	iLayerChangedBefore = tData.iLayerChanged;
	iLayerSelectedBefore = tData.iLayerSelected;
	tData.bAllowLayerSelect = 0;
	iRet = __xuiTimelineTestClick(pContext, 20.0f + 40.0f,
		20.0f + 26.0f + (float)iLayerFx * 24.0f + 12.0f);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewGetLayer(pTimeline, iLayerFx, &tLayer);
	XUI_TEST_CHECK(iRet == XUI_OK && !tLayer.bSelected &&
		tData.iLayerChanging == iLayerChangingBefore + 1 &&
		tData.iLayerChanged == iLayerChangedBefore &&
		tData.iLayerSelected == iLayerSelectedBefore &&
		tData.iLastLayerChanging == XUI_TIMELINE_LAYER_CHANGE_SELECT,
		"layer select changing callback can veto activation");
	tData.bAllowLayerSelect = 1;
	iRet = __xuiTimelineTestClick(pContext, 20.0f + 40.0f,
		20.0f + 26.0f + (float)iLayerFx * 24.0f + 12.0f);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewGetLayer(pTimeline, iLayerFx, &tLayer);
	XUI_TEST_CHECK(iRet == XUI_OK && tLayer.bSelected &&
		tData.iLayerChanging == iLayerChangingBefore + 2 &&
		tData.iLayerChanged == iLayerChangedBefore + 1 &&
		tData.iLayerSelected == iLayerSelectedBefore + 1 &&
		tData.iLastLayerChanged == XUI_TIMELINE_LAYER_CHANGE_SELECT,
		"layer select callbacks wrap activation");
	fFrameWidthBefore = xuiTimeLineViewGetFrameWidth(pTimeline);
	iRet = xuiInputSetModifiers(pContext, XUI_MOD_CTRL);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerWheel(pContext, 25.0f, 25.0f, 1.0f, 0.0f, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( xuiInputSetModifiers(pContext, 0u) != XUI_OK && iRet == XUI_OK ) iRet = XUI_ERROR;
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetFrameWidth(pTimeline) == fFrameWidthBefore,
		"ctrl horizontal wheel does not zoom timeline");
	XUI_TEST_CHECK(xuiQueryCursor(pContext, 20 + 150 + 8 * 10, 20 + 8) == XUI_CURSOR_RESIZE_EW,
		"playhead uses horizontal drag cursor");

	iRet = xuiTimeLineViewHitTest(pTimeline, 150.0f + 8.0f * 10.0f + 5.0f, 26.0f + 12.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && (tHit.iType == XUI_TIMELINE_HIT_SPAN || tHit.iType == XUI_TIMELINE_HIT_FRAME || tHit.iType == XUI_TIMELINE_HIT_SELECTION) && tHit.iFrame == 8, "hit frame");
	iRet = xuiTimeLineViewHitTest(pTimeline, 114.0f, 26.0f + 24.0f + 12.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iType == XUI_TIMELINE_HIT_LAYER_LOCK && tHit.iLayer == iLayerFx, "hit lock icon");
	iRet = xuiTimeLineViewSetFeatureFlags(pTimeline, 0, 0);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewHitTest(pTimeline, 134.0f, 26.0f + 24.0f + 12.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iType == XUI_TIMELINE_HIT_LAYER_NAME && tHit.iLayer == iLayerFx,
		"disabled layer tools release name space");
	iRet = xuiTimeLineViewSetFeatureFlags(pTimeline, 0, 1);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewHitTest(pTimeline, 135.0f, 26.0f + 24.0f + 12.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iType == XUI_TIMELINE_HIT_LAYER_LOCK && tHit.iLayer == iLayerFx,
		"lock tool occupies trailing slot when visibility is hidden");
	iRet = xuiTimeLineViewSetFeatureFlags(pTimeline, 1, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore layer tools");

	iRet = __xuiTimelineTestClick(pContext, 20.0f + 150.0f + 5.0f * 10.0f + 5.0f, 20.0f + 26.0f + 24.0f + 12.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetCurrentFrame(pTimeline) == 5 && tData.iFrameClick > 0, "click frame");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_RIGHT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetCurrentFrame(pTimeline) == 6, "keyboard right");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_CONTEXT_MENU, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tData.iContextOpen > 0 && xuiOverlayTop(pContext) != NULL, "keyboard context menu opening");
	iContextCommandBefore = tData.iContextCommand;
	iRet = xuiTimeLineViewRunContextCommand(pTimeline, XUI_TIMELINE_MENU_FRAME_KEY);
	XUI_TEST_CHECK(iRet == XUI_OK && tData.iContextCommand > iContextCommandBefore, "context command");
	iRet = xuiTimeLineViewGetFrame(pTimeline, iLayerFx, 6, &tFrame);
	XUI_TEST_CHECK(iRet == XUI_OK && tFrame.iType == XUI_TIMELINE_FRAME_KEY, "context command applies frame");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "keyboard context menu close");
	iContextOpenBefore = tData.iContextOpen;
	iRet = xuiInputKeyDown(pContext, XUI_KEY_F10, XUI_MOD_SHIFT);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyUp(pContext, XUI_KEY_F10, XUI_MOD_SHIFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tData.iContextOpen == iContextOpenBefore + 1 &&
		xuiOverlayTop(pContext) != NULL, "Shift+F10 opens the same timeline context menu once");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "Shift+F10 context menu close");
	iContextOpenBefore = tData.iContextOpen;
	iRet = __xuiTimelineTestRightClick(pContext, 20.0f + 150.0f + 7.0f * 10.0f + 5.0f, 20.0f + 26.0f + (float)iLayerFx * 24.0f + 12.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && tData.iContextOpen > iContextOpenBefore && xuiOverlayTop(pContext) != NULL, "right click context menu opening");
	iContextCommandBefore = tData.iContextCommand;
	iRet = xuiTimeLineViewRunContextCommand(pTimeline, XUI_TIMELINE_MENU_FRAME_BLANK_KEY);
	XUI_TEST_CHECK(iRet == XUI_OK && tData.iContextCommand > iContextCommandBefore, "right click context command");
	iRet = xuiTimeLineViewGetFrame(pTimeline, iLayerFx, 7, &tFrame);
	XUI_TEST_CHECK(iRet == XUI_OK && tFrame.iType == XUI_TIMELINE_FRAME_BLANK_KEY, "right click command applies frame");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "right click context menu close");

	iRet = __xuiTimelineTestClickEx(pContext, 20.0f + 150.0f + 8.0f * 10.0f + 5.0f, 20.0f + 26.0f + (float)iLayerFx * 24.0f + 12.0f, XUI_MOD_SHIFT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetSelectionCount(pTimeline) == 4 &&
		xuiTimeLineViewIsFrameSelected(pTimeline, iLayerFx, 5) == 1 &&
		xuiTimeLineViewIsFrameSelected(pTimeline, iLayerFx, 8) == 1, "shift click range selection");
	iRet = __xuiTimelineTestClickEx(pContext, 20.0f + 150.0f + 2.0f * 10.0f + 5.0f, 20.0f + 26.0f + (float)iLayerCam * 24.0f + 12.0f, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetSelectionCount(pTimeline) == 5 &&
		xuiTimeLineViewIsFrameSelected(pTimeline, iLayerCam, 2) == 1, "ctrl click adds selection");
	iRet = __xuiTimelineTestClickEx(pContext, 20.0f + 150.0f + 2.0f * 10.0f + 5.0f, 20.0f + 26.0f + (float)iLayerCam * 24.0f + 12.0f, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetSelectionCount(pTimeline) == 4 &&
		xuiTimeLineViewIsFrameSelected(pTimeline, iLayerCam, 2) == 0, "ctrl click removes selection");
	iRet = __xuiTimelineTestDrag(pContext,
		20.0f + 150.0f + 1.0f * 10.0f + 5.0f, 20.0f + 26.0f + (float)iLayerBg * 24.0f + 12.0f,
		20.0f + 150.0f + 4.0f * 10.0f + 5.0f, 20.0f + 26.0f + (float)iLayerBg * 24.0f + 12.0f, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetSelectionCount(pTimeline) == 4 &&
		xuiTimeLineViewIsFrameSelected(pTimeline, iLayerBg, 1) == 1 &&
		xuiTimeLineViewIsFrameSelected(pTimeline, iLayerBg, 4) == 1 &&
		xuiTimeLineViewIsFrameSelected(pTimeline, iLayerFx, 5) == 0, "drag range selection");
	iRet = __xuiTimelineTestDrag(pContext,
		20.0f + 150.0f + 10.0f * 10.0f + 5.0f, 20.0f + 26.0f + (float)iLayerFx * 24.0f + 12.0f,
		20.0f + 150.0f + 12.0f * 10.0f + 5.0f, 20.0f + 26.0f + (float)iLayerFx * 24.0f + 12.0f, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetSelectionCount(pTimeline) == 7 &&
		xuiTimeLineViewIsFrameSelected(pTimeline, iLayerBg, 1) == 1 &&
		xuiTimeLineViewIsFrameSelected(pTimeline, iLayerFx, 10) == 1 &&
		xuiTimeLineViewIsFrameSelected(pTimeline, iLayerFx, 12) == 1, "ctrl drag adds range selection");

	iRet = xuiTimeLineViewEnsureFrameVisible(pTimeline, iLayerBg, 90);
	XUI_TEST_CHECK(iRet == XUI_OK, "ensure visible");
	iRet = xuiTimeLineViewSetOffset(pTimeline, 30.0f, 10.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set offset");
	iRet = xuiTimeLineViewGetOffset(pTimeline, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "get offset accepts nulls");
	iRet = xuiTimeLineViewGetOffset(pTimeline, &fOffsetX, NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetCurrentFrame(pTimeline, 8);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerDown(pContext,
		20.0f + 150.0f + 8.0f * 10.0f - fOffsetX + 0.5f, 20.0f + 8.0f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMove(pContext,
		20.0f + 150.0f + 10.0f * 10.0f - fOffsetX + 0.5f, 290.0f,
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetCurrentFrame(pTimeline) == 10,
		"captured playhead drag keeps scrolled content coordinates outside widget");
	iRet = xuiInputPointerUp(pContext,
		20.0f + 150.0f + 12.0f * 10.0f - fOffsetX + 0.5f, 290.0f,
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"captured playhead drag releases after outside move");
	if ( xuiTimeLineViewGetCurrentFrame(pTimeline) != 12 ) {
		printf("playhead release expected frame 12, got %d\n",
			xuiTimeLineViewGetCurrentFrame(pTimeline));
		iReleaseFailures++;
	}

	iRet = xuiTimeLineViewSetFrameRate(pTimeline, NAN);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiTimeLineViewGetFrameRate(pTimeline) == 24.0f,
		"frame rate rejects nan");
	iRet = xuiTimeLineViewSetFrameWidth(pTimeline, NAN);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiTimeLineViewGetFrameWidth(pTimeline) == 10.0f,
		"frame width rejects nan");
	iRet = xuiTimeLineViewSetMetrics(pTimeline, NAN, 0.0f, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "metrics reject nan");
	iRet = xuiTimeLineViewSetLayerHeight(pTimeline, iLayerBg, NAN);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "layer height rejects nan");
	iRet = xuiTimeLineViewHitTest(pTimeline, NAN, 10.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "hit test rejects nan");
	iRet = xuiTimeLineViewSetOffset(pTimeline, NAN, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "offset rejects nan");

	iSelectionBefore = xuiTimeLineViewGetSelectionCount(pTimeline);
	iRet = xuiTimeLineViewSetFrameCount(pTimeline, 100000);
	XUI_TEST_CHECK(iRet == XUI_OK, "large valid frame count");
	iRet = xuiTimeLineViewSelectRange(pTimeline, 0, 0, 2, 99999, 1);
	XUI_TEST_CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY &&
		xuiTimeLineViewGetSelectionCount(pTimeline) == iSelectionBefore,
		"oversized selection is fast and transactional");
	iRet = xuiTimeLineViewClearSelection(pTimeline);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSelectRange(pTimeline, 0, 0, 0,
		XUI_TIMELINE_SELECTION_CAPACITY - 1, 1);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiTimeLineViewGetSelectionCount(pTimeline) == XUI_TIMELINE_SELECTION_CAPACITY,
		"selection reaches exact capacity");
	iSelectionChangedBefore = tData.iSelectionChanged;
	iRet = xuiTimeLineViewSelectRange(pTimeline, 0, XUI_TIMELINE_SELECTION_CAPACITY - 1, 0, 0, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && tData.iSelectionChanged == iSelectionChangedBefore,
		"reversed full selection is a no-op");
	iRet = xuiTimeLineViewSelectRange(pTimeline, 0, XUI_TIMELINE_SELECTION_CAPACITY, 0, 63, 1);
	XUI_TEST_CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY && tData.iSelectionChanged == iSelectionChangedBefore &&
		!xuiTimeLineViewIsFrameSelected(pTimeline, 0, XUI_TIMELINE_SELECTION_CAPACITY),
		"partial overlap beyond capacity leaves selection intact");
	iRet = xuiTimeLineViewSelectFrame(pTimeline, 0, 64, 0);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSelectRange(pTimeline, 0, 65, 0, 63, 1);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewGetSelection(pTimeline, XUI_TIMELINE_SELECTION_CAPACITY - 1, &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iLayer == 0 && tSelection.iFrame == 64 &&
		tData.iSelectionChanged == iSelectionChangedBefore + 2, "overlap appends the missing frame in order");
	iRet = xuiTimeLineViewSelectFrame(pTimeline, 1, 0, 1);
	XUI_TEST_CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY &&
		xuiTimeLineViewGetSelectionCount(pTimeline) == XUI_TIMELINE_SELECTION_CAPACITY &&
		xuiTimeLineViewIsFrameSelected(pTimeline, 1, 0) == 0,
		"single frame selection reports capacity exhaustion");
	iRet = xuiTimeLineViewClearSelection(pTimeline);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear capacity selection");
	iRet = xuiTimeLineViewSetFrameCount(pTimeline, 180);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore frame count");
	iRet = xuiTimeLineViewSetCurrentFrame(pTimeline, 179);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSelectFrame(pTimeline, 0, 179, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "prepare frame count trim");
	iCurrentChangedBefore = tData.iCurrentChanged;
	iSelectionChangedBefore = tData.iSelectionChanged;
	iRet = xuiTimeLineViewSetFrameCount(pTimeline, 100);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetCurrentFrame(pTimeline) == 99 &&
		xuiTimeLineViewGetSelectionCount(pTimeline) == 0 &&
		tData.iCurrentChanged == iCurrentChangedBefore + 1 &&
		tData.iSelectionChanged == iSelectionChangedBefore + 1,
		"frame count trim notifies current frame and selection changes");
	iRet = xuiTimeLineViewSetFrameCount(pTimeline, 180);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore frame count after trim");

	iRet = xuiTimeLineViewGetColors(pTimeline, &tColors);
	XUI_TEST_CHECK(iRet == XUI_OK, "get colors for alpha regression");
	tColors.iBackgroundColor = XUI_COLOR_RGBA(0, 220, 0, 255);
	iRet = xuiTimeLineViewSetColors(pTimeline, &tColors);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	pTimelineCache = xuiWidgetGetCacheSurface(pTimeline, xuiWidgetGetStateId(pTimeline));
	XUI_TEST_CHECK(iRet == XUI_OK && pTimelineCache != NULL &&
		xuiTestSurfaceGetRectFillColorCount(pTimelineCache, tColors.iBackgroundColor) > 0,
		"rgba low byte controls timeline alpha");

	iRet = xuiInputPointerDownEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		195, 28, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	iOwnerFrame = xuiTimeLineViewGetCurrentFrame(pTimeline);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pTimeline,
		"timeline owner touch captures pointer");
	iRet = xuiInputPointerDownEx(pContext, 502u, XUI_POINTER_TYPE_TOUCH,
		245, 28, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 502u,
		XUI_POINTER_TYPE_TOUCH, 295, 28, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 502u,
		XUI_POINTER_TYPE_TOUCH, 295, 28, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiTimeLineViewGetCurrentFrame(pTimeline) == iOwnerFrame &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pTimeline &&
		xuiGetPointerCaptureEx(pContext, 502u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"unrelated touch cannot move playhead or end owner capture");
	iRet = xuiInputPointerMoveEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		295, 28, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiTimeLineViewGetCurrentFrame(pTimeline) != iOwnerFrame,
		"timeline owner touch moves playhead");
	iRet = xuiInputPointerUpEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		295, 28, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"timeline owner touch releases capture");

	iRet = xuiInputPointerDown(pContext, 20.0f + 150.0f + 25.0f, 20.0f + 8.0f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pTimeline,
		"ruler drag captures pointer");
	iRet = xuiWidgetSetEnabled(pRoot, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"ancestor disable releases timeline capture");
	iOwnerFrame = xuiTimeLineViewGetCurrentFrame(pTimeline);
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_POINTER_DOWN;
	tEvent.pTarget = pTimeline;
	tEvent.iButton = XUI_POINTER_BUTTON_LEFT;
	tEvent.iButtons = XUI_POINTER_BUTTON_LEFT;
	tEvent.fX = 20.0f + 150.0f + 45.0f;
	tEvent.fY = 20.0f + 8.0f;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiTimeLineViewGetCurrentFrame(pTimeline) == iOwnerFrame,
		"disabled ancestor blocks direct timeline interaction");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "reenable timeline ancestor");

	tScratchDesc = tDesc;
	iRet = xuiTimeLineViewCreate(pContext, &pScratch, &tScratchDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pScratch != NULL, "create interaction timeline");
	xuiWidgetSetRect(pScratch, (xui_rect_t){20.0f, 300.0f, 500.0f, 100.0f});
	iRet = xuiWidgetAddChild(pRoot, pScratch);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddLayer(pScratch, "A", NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddLayer(pScratch, "B", NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddLayer(pScratch, "C", NULL);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout interaction timeline");
	iRet = xuiTimeLineViewSetSelectionChange(pScratch, __xuiTimelineSelectionChanged, &tData);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerDown(pContext, 205, 338,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pScratch &&
		xuiTimeLineViewGetSelectionCount(pScratch) == 1,
		"range drag begins on layer 0, frame 3");
	iSelectionChangedBefore = tData.iSelectionChanged;
	iRet = xuiInputPointerUp(pContext, 225, 362, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"range drag releases pointer without an intermediate move");
	if ( xuiTimeLineViewGetSelectionCount(pScratch) != 6 ||
	     !xuiTimeLineViewIsFrameSelected(pScratch, 0, 3) ||
	     !xuiTimeLineViewIsFrameSelected(pScratch, 1, 5) ||
	     tData.iSelectionChanged != iSelectionChangedBefore + 1 ) {
		printf("range release expected 6 cells and 1 notification, got %d cells and %d notifications\n",
			xuiTimeLineViewGetSelectionCount(pScratch), tData.iSelectionChanged - iSelectionChangedBefore);
		iReleaseFailures++;
	}
	iSelectionChangedBefore = tData.iSelectionChanged;
	iRet = __xuiTimelineTestDrag(pContext, 205, 338, 225, 362, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiTimeLineViewGetSelectionCount(pScratch) == 6,
		"range drag with a matching final move reaches the same selection");
	if ( tData.iSelectionChanged != iSelectionChangedBefore + 2 ) {
		printf("range with final move expected 2 notifications, got %d\n",
			tData.iSelectionChanged - iSelectionChangedBefore);
		iReleaseFailures++;
	}
	/* Extending a Ctrl drag across cells already in the requested state must
	 * not publish the restored snapshot as a second selection change. */
	iSelectionChangedBefore = tData.iSelectionChanged;
	iRet = __xuiTimelineTestDrag(pContext, 195, 338, 225, 338, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && tData.iSelectionChanged == iSelectionChangedBefore + 1 &&
		xuiTimeLineViewGetSelectionCount(pScratch) == 7 && xuiTimeLineViewIsFrameSelected(pScratch, 0, 2),
		"Ctrl drag across selected frames adds only the anchor");
	iRet = __xuiTimelineTestDrag(pContext, 195, 338, 185, 338, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && tData.iSelectionChanged == iSelectionChangedBefore + 2 &&
		xuiTimeLineViewGetSelectionCount(pScratch) == 6 && !xuiTimeLineViewIsFrameSelected(pScratch, 0, 2),
		"Ctrl drag across unselected frames removes only the anchor");
	{
		int iTrimResult = XUI_ERROR_INVALID_STATE;
		iRet = xuiTimeLineViewSetCurrentFrame(pScratch, 3);
		if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetCurrentFrameCallbacks(pScratch,
			NULL, __xuiTimelineTrimOnCurrentChanged, &iTrimResult);
		if ( iRet == XUI_OK ) iRet = xuiInputPointerDown(pContext, 205, 308,
			XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
		if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pScratch,
			"playhead drag captures before a release callback cancels it");
		iRet = xuiInputPointerUp(pContext, 225, 308, XUI_POINTER_BUTTON_LEFT, 0);
		if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
		if ( iRet != XUI_OK || iTrimResult != XUI_OK ||
		     xuiTimeLineViewGetFrameCount(pScratch) != 179 || xuiGetPointerCapture(pContext) != NULL ) {
			printf("release callback failed to trim timeline and cancel capture (dispatch %d, trim %d)\n",
				iRet, iTrimResult);
			iReleaseFailures++;
		}
		XUI_TEST_CHECK(xuiTimeLineViewSetCurrentFrameCallbacks(pScratch, NULL, NULL, NULL) == XUI_OK &&
			xuiTimeLineViewSetFrameCount(pScratch, 180) == XUI_OK,
			"restore interaction timeline after release callback");
	}
	if ( iReleaseFailures != 0 ) printf("timeline release: %d/4 failed\n", iReleaseFailures);
	XUI_TEST_CHECK(iReleaseFailures == 0, "timeline release position and notifications (4 cases)");
	iRet = __xuiTimelineTestClick(pContext,
		20.0f + 150.0f + 3.0f * 10.0f + 5.0f,
		300.0f + 26.0f + 12.0f);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyDown(pContext, XUI_KEY_DOWN, XUI_MOD_SHIFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTimeLineViewGetSelectionCount(pScratch) == 2 &&
		xuiTimeLineViewIsFrameSelected(pScratch, 0, 3) == 1 &&
		xuiTimeLineViewIsFrameSelected(pScratch, 1, 3) == 1,
		"shift down extends selection across layers");
	iRet = xuiTimeLineViewRemoveLayer(pScratch, 0);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewGetLayer(pScratch, 0, &tLayer);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(tLayer.sName, "B") == 0 && tLayer.bSelected &&
		xuiTimeLineViewGetSelectionCount(pScratch) == 1 &&
		xuiTimeLineViewIsFrameSelected(pScratch, 0, 3) == 1,
		"removing preceding layer preserves active layer and remaps selection");
	iRet = __xuiTimelineTestRightClick(pContext,
		20.0f + 150.0f + 3.0f * 10.0f + 5.0f,
		300.0f + 26.0f + 24.0f + 12.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiOverlayTop(pContext) != NULL,
		"interaction timeline context menu opens");
	iRet = xuiTimeLineViewMoveLayer(pScratch, 0, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiOverlayTop(pContext) == NULL,
		"structural mutation closes stale context menu");
	iRet = xuiInputPointerDown(pContext,
		20.0f + 150.0f + 4.0f * 10.0f + 5.0f,
		300.0f + 26.0f + 12.0f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pScratch,
		"interaction timeline captures pointer");
	iRet = xuiTimeLineViewSetFrameCount(pScratch, 179);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"structural mutation cancels pointer interaction");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch cancelled interaction");
	(void)xuiWidgetDestroy(pScratch);
	pScratch = NULL;

	tScratchDesc = tDesc;
	iRet = xuiTimeLineViewCreate(pContext, &pScratch, &tScratchDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pScratch != NULL, "create mutation render timeline");
	xuiWidgetSetRect(pScratch, (xui_rect_t){20.0f, 300.0f, 500.0f, 100.0f});
	iRet = xuiWidgetAddChild(pRoot, pScratch);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddLayer(pScratch, "A", NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddLayer(pScratch, "B", NULL);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetRenderers(pScratch,
		__xuiTimelineMutateLayerRender, NULL, NULL, NULL, &tMutateRender);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && tMutateRender.iMutationResult == XUI_OK &&
		tMutateRender.iCalls == 1,
		"render mutation aborts stale layer traversal");
	(void)xuiWidgetDestroy(pScratch);
	pScratch = NULL;

	tScratchDesc = tDesc;
	iRet = xuiTimeLineViewCreate(pContext, &pDestroyChanging, &tScratchDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyChanging != NULL, "create callback destroy timeline");
	iRet = xuiTimeLineViewAddLayer(pDestroyChanging, "destroy", NULL);
	tDestroyChanging.ppWidget = &pDestroyChanging;
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetLayerCallbacks(pDestroyChanging,
		__xuiTimelineDestroyChanging, NULL, &tDestroyChanging);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetLayerVisible(pDestroyChanging, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyChanging == NULL && tDestroyChanging.iCalls == 1,
		"changing callback may destroy control");

	iRet = xuiTimeLineViewCreate(pContext, &pDestroyRender, &tScratchDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyRender != NULL, "create render destroy timeline");
	xuiWidgetSetRect(pDestroyRender, (xui_rect_t){20.0f, 300.0f, 300.0f, 100.0f});
	iRet = xuiWidgetAddChild(pRoot, pDestroyRender);
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewAddLayer(pDestroyRender, "render", NULL);
	tDestroyRender.ppWidget = &pDestroyRender;
	if ( iRet == XUI_OK ) iRet = xuiTimeLineViewSetRenderers(pDestroyRender,
		__xuiTimelineDestroyRender, NULL, NULL, NULL, &tDestroyRender);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = __xuiTimelineTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyRender == NULL && tDestroyRender.iCalls == 1,
		"render callback may destroy control");

	XUI_TEST_CHECK(tData.iCurrentChanging > 0 && tData.iCurrentChanged > 0, "current callbacks fired");
	XUI_TEST_CHECK(tData.iLayerChanging >= 2 && tData.iLayerChanged >= 2, "layer callbacks fired");
	XUI_TEST_CHECK(tData.iFrameChanging >= 3 && tData.iFrameChanged >= 3, "frame callbacks fired");
	XUI_TEST_CHECK(tData.iSpanChanging >= 1 && tData.iSpanChanged >= 1, "span callbacks fired");
	XUI_TEST_CHECK(tData.iSelectionChanged > 0, "selection callback fired");
	XUI_TEST_CHECK(xuiTimeLineViewGetChangeCount(pTimeline) > 0, "change count");

cleanup:
	if ( pTarget != NULL ) tState.hooks.surfaceDestroy(&tState.hooks, pTarget);
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pFont != NULL ) tState.hooks.fontDestroy(&tState.hooks, pFont);
	if ( iFailed ) return 1;
	printf("xui_timeline_view_test passed\n");
	return 0;
}
