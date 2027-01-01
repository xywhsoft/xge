#include "xui.h"

#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_input_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static int __xuiTestPoll(xui_context pContext, int iType, xui_widget pTarget, xui_event_t* pEvent)
{
	int iRet;

	iRet = xuiPollEvent(pContext, pEvent);
	return (iRet == 1) && (pEvent->iType == iType) && (pEvent->pTarget == pTarget);
}

static int __xuiTestRenderIndex(xui_context pContext, xui_widget pWidget)
{
	xui_render_node_t tNode;
	int i;

	for ( i = 0; i < xuiGetRenderNodeCount(pContext); i++ ) {
		memset(&tNode, 0, sizeof(tNode));
		tNode.iSize = sizeof(tNode);
		if ( (xuiGetRenderNode(pContext, i, &tNode) == XUI_OK) &&
		     (tNode.pWidget == pWidget) ) {
			return i;
		}
	}
	return -1;
}

typedef struct xui_input_dispatch_log_t {
	int iCount;
	xui_widget arrWidget[16];
	int arrPhase[16];
	int arrType[16];
	int arrKey[16];
	uint32_t arrModifiers[16];
	uint32_t arrCodepoint[16];
} xui_input_dispatch_log_t;

typedef struct xui_input_extended_log_t {
	int iDoubleClickCount;
	int iLastDoubleClickCount;
	int iPointerDownCount;
	int iLastPointerDownClickCount;
	int iContextMenuCount;
	int iDragBeginCount;
	int iDragMoveCount;
	int iDragEndCount;
	int iCommandCount;
	int iHotkeyCount;
	int iDefaultCount;
	int iCancelCount;
	int iImeCount;
	int iLastCommand;
	char sLastCommand[64];
} xui_input_extended_log_t;

typedef struct xui_input_hotkey_order_log_t {
	int iCount;
	int arrStep[8];
	int bConsume;
} xui_input_hotkey_order_log_t;

typedef struct xui_input_multi_pointer_log_t {
	xui_widget pA;
	xui_widget pB;
	int iDownA;
	int iDownB;
	int iMoveA;
	int iMoveB;
	int iUpA;
	int iUpB;
	int iCaptureLostA;
	int iCaptureLostB;
	int iLegacyCaptureOk;
	uint64_t iLastPointerId;
	int iLastPointerType;
} xui_input_multi_pointer_log_t;

typedef struct xui_input_tooltip_resolver_t {
	const char* sText;
	int bEnabled;
	int iResolveCount;
} xui_input_tooltip_resolver_t;

static int __xuiTestEventCallback(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_input_dispatch_log_t* pLog;
	int iIndex;

	pLog = (xui_input_dispatch_log_t*)pUser;
	if ( (pLog == NULL) || (pLog->iCount >= (int)(sizeof(pLog->arrWidget) / sizeof(pLog->arrWidget[0]))) ) {
		return XUI_OK;
	}
	iIndex = pLog->iCount++;
	pLog->arrWidget[iIndex] = pWidget;
	pLog->arrPhase[iIndex] = pEvent->iPhase;
	pLog->arrType[iIndex] = pEvent->iType;
	pLog->arrKey[iIndex] = pEvent->iKey;
	pLog->arrModifiers[iIndex] = pEvent->iModifiers;
	pLog->arrCodepoint[iIndex] = pEvent->iCodepoint;
	if ( pEvent->pCurrentTarget != pWidget ) {
		return XUI_ERROR;
	}
	return XUI_OK;
}

static int __xuiTestStopEventCallback(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	int iRet;

	iRet = __xuiTestEventCallback(pWidget, pEvent, pUser);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiTestExtendedEventCallback(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_input_extended_log_t* pLog;

	(void)pWidget;
	pLog = (xui_input_extended_log_t*)pUser;
	if ( pLog == NULL ) {
		return XUI_OK;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_DOWN:
		pLog->iPointerDownCount++;
		pLog->iLastPointerDownClickCount = pEvent->iClickCount;
		break;
	case XUI_EVENT_POINTER_DOUBLE_CLICK:
		pLog->iDoubleClickCount++;
		pLog->iLastDoubleClickCount = pEvent->iClickCount;
		break;
	case XUI_EVENT_CONTEXT_MENU:
		pLog->iContextMenuCount++;
		break;
	case XUI_EVENT_DRAG_BEGIN:
		pLog->iDragBeginCount++;
		break;
	case XUI_EVENT_DRAG_MOVE:
		pLog->iDragMoveCount++;
		break;
	case XUI_EVENT_DRAG_END:
		pLog->iDragEndCount++;
		break;
	case XUI_EVENT_COMMAND:
		pLog->iCommandCount++;
		pLog->iLastCommand = pEvent->iCommand;
		if ( pEvent->sCommand != NULL ) {
			snprintf(pLog->sLastCommand, sizeof(pLog->sLastCommand), "%s", pEvent->sCommand);
		}
		break;
	case XUI_EVENT_HOTKEY:
		pLog->iHotkeyCount++;
		break;
	case XUI_EVENT_IME_COMPOSITION:
		pLog->iImeCount++;
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiTestHotkeyOrderTarget(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_input_hotkey_order_log_t* pLog = (xui_input_hotkey_order_log_t*)pUser;
	(void)pWidget;
	if ( (pLog != NULL) && (pEvent->iType == XUI_EVENT_KEY_DOWN) &&
	     (pEvent->iPhase == XUI_EVENT_PHASE_TARGET) ) {
		pLog->arrStep[pLog->iCount++] = 1;
	}
	return XUI_OK;
}

static int __xuiTestHotkeyOrderBubble(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_input_hotkey_order_log_t* pLog = (xui_input_hotkey_order_log_t*)pUser;
	(void)pWidget;
	if ( (pLog != NULL) && (pEvent->iType == XUI_EVENT_KEY_DOWN) &&
	     (pEvent->iPhase == XUI_EVENT_PHASE_BUBBLE) ) {
		pLog->arrStep[pLog->iCount++] = 3;
	}
	return XUI_OK;
}

static int __xuiTestHotkeyOrderHandler(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_input_hotkey_order_log_t* pLog = (xui_input_hotkey_order_log_t*)pUser;
	(void)pWidget;
	(void)pEvent;
	if ( pLog != NULL ) {
		pLog->arrStep[pLog->iCount++] = 2;
		return pLog->bConsume ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
	}
	return XUI_OK;
}

static int __xuiTestMultiPointerCallback(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_input_multi_pointer_log_t* pLog;
	xui_context pContext;

	pLog = (xui_input_multi_pointer_log_t*)pUser;
	if ( (pLog == NULL) || (pEvent == NULL) ) {
		return XUI_OK;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pLog->iLastPointerId = pEvent->iPointerId;
	pLog->iLastPointerType = pEvent->iPointerType;
	if ( pEvent->iType == XUI_EVENT_POINTER_DOWN ) {
		if ( pWidget == pLog->pA ) pLog->iDownA++;
		if ( pWidget == pLog->pB ) pLog->iDownB++;
		if ( xuiSetPointerCapture(pContext, pWidget) == XUI_OK && xuiGetPointerCapture(pContext) == pWidget ) {
			pLog->iLegacyCaptureOk++;
		}
	} else if ( pEvent->iType == XUI_EVENT_POINTER_MOVE ) {
		if ( pWidget == pLog->pA ) pLog->iMoveA++;
		if ( pWidget == pLog->pB ) pLog->iMoveB++;
	} else if ( pEvent->iType == XUI_EVENT_POINTER_UP ) {
		if ( pWidget == pLog->pA ) pLog->iUpA++;
		if ( pWidget == pLog->pB ) pLog->iUpB++;
		(void)xuiReleasePointerCapture(pContext, pWidget);
	} else if ( pEvent->iType == XUI_EVENT_POINTER_CAPTURE_LOST ) {
		if ( pWidget == pLog->pA ) pLog->iCaptureLostA++;
		if ( pWidget == pLog->pB ) pLog->iCaptureLostB++;
	}
	return XUI_OK;
}

static void __xuiTestActionCallback(xui_widget pWidget, void* pUser)
{
	int* pCount;

	(void)pWidget;
	pCount = (int*)pUser;
	if ( pCount != NULL ) {
		(*pCount)++;
	}
}

static xui_rect_t __xuiTestImeRectCallback(xui_widget pWidget, void* pUser)
{
	xui_rect_t* pRect;

	(void)pWidget;
	pRect = (xui_rect_t*)pUser;
	return (pRect != NULL) ? *pRect : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

static int __xuiTestTooltipResolve(xui_context pContext, xui_widget pWidget, xui_tooltip_desc_t* pDesc, void* pUser)
{
	xui_input_tooltip_resolver_t* pResolver;

	(void)pContext;
	(void)pWidget;
	if ( (pDesc == NULL) || (pUser == NULL) ) {
		return 0;
	}
	pResolver = (xui_input_tooltip_resolver_t*)pUser;
	if ( !pResolver->bEnabled || (pResolver->sText == NULL) ) {
		return 0;
	}
	pResolver->iResolveCount++;
	memset(pDesc, 0, sizeof(*pDesc));
	pDesc->iSize = sizeof(*pDesc);
	pDesc->iType = XUI_TOOLTIP_TEXT;
	pDesc->sText = pResolver->sText;
	pDesc->iAnchor = XUI_TOOLTIP_ANCHOR_CURSOR;
	pDesc->fOffsetX = 4.0f;
	pDesc->fOffsetY = 5.0f;
	pDesc->fDelay = 0.0f;
	pDesc->bFollowCursor = 1;
	return 1;
}

typedef struct xui_input_tooltip_measure_t {
	int iCalls;
	int iStatus;
	int iAction;
} xui_input_tooltip_measure_t;

enum {
	TOOLTIP_MEASURE_CLEAR,
	TOOLTIP_MEASURE_REPLACE,
	TOOLTIP_MEASURE_UPDATE,
};

static xui_vec2_t __xuiTestTooltipMeasure(xui_context pContext, xui_widget pWidget, void* pUser)
{
	xui_input_tooltip_measure_t* pMeasure = pUser;
	if ( ++pMeasure->iCalls == 1 ) {
		if ( pMeasure->iAction == TOOLTIP_MEASURE_CLEAR ) {
			pMeasure->iStatus = xuiWidgetClearTooltip(pWidget);
		} else if ( pMeasure->iAction == TOOLTIP_MEASURE_REPLACE ) {
			xui_tooltip_placement_t tPlacement = xuiTooltipPlacementDefault();
			tPlacement.fDelay = 0.0f;
			pMeasure->iStatus = xuiWidgetSetTextTooltip(pWidget, "R", &tPlacement);
		} else {
			pMeasure->iStatus = xuiUpdate(pContext, 0.0f);
		}
	}
	return (xui_vec2_t){96.0f, 64.0f};
}

static int __xuiTestTooltipPaint(xui_context pContext, xui_widget pWidget, xui_draw_context pDraw,
	xui_rect_t tRect, void* pUser)
{
	(void)pContext;
	(void)pWidget;
	(void)pDraw;
	(void)tRect;
	(void)pUser;
	return XUI_OK;
}

typedef struct xui_input_chord_log_t {
	int arrClick[5];
	int arrDown[5];
	int arrClickCount[5];
	int iMiddleMoves;
	xui_widget arrUpTarget[5];
	int iContextMenu;
	int iDragBegin;
	int iDragEnd;
	int iDragCancel;
	int iDragButton;
} xui_input_chord_log_t;

static void __xuiTestReadChord(xui_context pContext, xui_input_chord_log_t* pLog)
{
	xui_event_t tEvent;
	while ( xuiPollEvent(pContext, &tEvent) == 1 ) {
		int iButton = tEvent.iButton;
		if ( tEvent.iType == XUI_EVENT_POINTER_MOVE && (tEvent.iButtons & XUI_POINTER_BUTTON_MIDDLE) )
			pLog->iMiddleMoves++;
		if ( iButton < 1 || iButton > 4 ) continue;
		switch ( tEvent.iType ) {
		case XUI_EVENT_POINTER_DOWN: pLog->arrDown[iButton]++; break;
		case XUI_EVENT_POINTER_UP: pLog->arrUpTarget[iButton] = tEvent.pTarget; break;
		case XUI_EVENT_POINTER_CLICK:
			pLog->arrClick[iButton]++;
			pLog->arrClickCount[iButton] = tEvent.iClickCount;
			break;
		case XUI_EVENT_CONTEXT_MENU: pLog->iContextMenu++; break;
		case XUI_EVENT_DRAG_BEGIN: pLog->iDragBegin++; break;
		case XUI_EVENT_DRAG_END: pLog->iDragEnd++; pLog->iDragButton = iButton; break;
		case XUI_EVENT_DRAG_CANCEL: pLog->iDragCancel++; break;
		default: break;
		}
	}
}

static int __xuiTestMouseChords(void)
{
	const int left = XUI_POINTER_BUTTON_LEFT, right = XUI_POINTER_BUTTON_RIGHT;
	const int middle = XUI_POINTER_BUTTON_MIDDLE;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pA = NULL, pB = NULL;
	xui_input_chord_log_t tLog = {0};
	xui_interaction_policy_t tPolicy;
	int iFailed = 0;

	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK && xuiInputViewport(pContext, 200, 110) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetCreate(pContext, &pA) == XUI_OK && xuiWidgetCreate(pContext, &pB) == XUI_OK &&
		xuiWidgetSetRect(pA, (xui_rect_t){10, 10, 75, 85}) == XUI_OK &&
		xuiWidgetSetRect(pB, (xui_rect_t){100, 10, 85, 85}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pA) == XUI_OK && xuiWidgetAddChild(pRoot, pB) == XUI_OK, "chord fixture");
	xuiInteractionPolicyDefault(&tPolicy);
	tPolicy.fDoubleClickSeconds = 10.0f;
	XUI_TEST_CHECK(xuiSetInteractionPolicy(pContext, &tPolicy) == XUI_OK, "chord interaction policy");
	for ( int reverse = 0; reverse < 2; reverse++ ) {
		int first = reverse ? left : right, last = reverse ? right : left;
		int y = 20 + 20 * reverse;
		memset(&tLog, 0, sizeof(tLog));
		XUI_TEST_CHECK(xuiInputPointerDown(pContext, 25, y, left, left) == XUI_OK &&
			xuiInputPointerDown(pContext, 25, y, right, left | right) == XUI_OK &&
			xuiInputPointerDown(pContext, 25, y, middle, left | right | middle) == XUI_OK &&
			xuiInputPointerUp(pContext, 25, y, middle, left | right) == XUI_OK &&
			xuiInputPointerUp(pContext, 25, y, first, last) == XUI_OK, "chord press and two releases");
		XUI_TEST_CHECK(xuiGetActiveWidget(pContext) == pA &&
			(xuiWidgetGetInputState(pA) & XUI_WIDGET_STATE_ACTIVE) != 0, "remaining button keeps widget active");
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, 25, y, last, 0) == XUI_OK &&
			xuiGetActiveWidget(pContext) == NULL &&
			(xuiWidgetGetInputState(pA) & XUI_WIDGET_STATE_ACTIVE) == 0, "last button clears active state");
		__xuiTestReadChord(pContext, &tLog);
		XUI_TEST_CHECK(tLog.arrClick[left] == 1 && tLog.arrClick[right] == 1 &&
			tLog.arrClick[middle] == 1 && tLog.iContextMenu == 1, "each button completes its own click");
	}
	memset(&tLog, 0, sizeof(tLog));
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 70, 20, left, left) == XUI_OK &&
		xuiInputPointerUp(pContext, 70, 20, left, 0) == XUI_OK &&
		xuiInputPointerDown(pContext, 70, 20, right, right) == XUI_OK &&
		xuiInputPointerDown(pContext, 70, 20, left, left | right) == XUI_OK &&
		xuiInputPointerUp(pContext, 70, 20, right, left) == XUI_OK &&
		xuiInputPointerUp(pContext, 70, 20, left, 0) == XUI_OK, "interleave distinct click sequences");
	__xuiTestReadChord(pContext, &tLog);
	XUI_TEST_CHECK(tLog.arrClick[left] == 2 && tLog.arrClickCount[left] == 2 &&
		tLog.arrClick[right] == 1 && tLog.arrClickCount[right] == 1, "click counts belong to the completed button");

	memset(&tLog, 0, sizeof(tLog));
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 25, 60, left, left) == XUI_OK &&
		xuiInputPointerDown(pContext, 120, 60, right, left | right) == XUI_OK &&
		(xuiWidgetGetInputState(pA) & XUI_WIDGET_STATE_ACTIVE) &&
		(xuiWidgetGetInputState(pB) & XUI_WIDGET_STATE_ACTIVE), "each chord button has its own active target");
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, 120, 60, left, right) == XUI_OK &&
		xuiGetActiveWidget(pContext) == pB && xuiInputPointerUp(pContext, 120, 60, right, 0) == XUI_OK,
		"release outside left target leaves right pressed");
	__xuiTestReadChord(pContext, &tLog);
	XUI_TEST_CHECK(tLog.arrUpTarget[left] == pA && tLog.arrUpTarget[right] == pB &&
		tLog.arrClick[left] == 0 && tLog.arrClick[right] == 1, "release routes to the matching press target");

	memset(&tLog, 0, sizeof(tLog));
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 25, 60, left, left) == XUI_OK &&
		xuiSetPointerCapture(pContext, pA) == XUI_OK &&
		xuiInputPointerDown(pContext, 25, 60, right, left | right) == XUI_OK &&
		xuiReleasePointerCapture(pContext, pA) == XUI_OK &&
		xuiInputPointerUp(pContext, 25, 60, left, right) == XUI_OK &&
		xuiInputPointerUp(pContext, 25, 60, right, 0) == XUI_OK, "capture loss during the chord");
	__xuiTestReadChord(pContext, &tLog);
	XUI_TEST_CHECK(tLog.arrClick[left] == 0 && tLog.arrClick[right] == 1, "capture loss cancels only the owning press");

	memset(&tLog, 0, sizeof(tLog));
	XUI_TEST_CHECK(xuiWidgetSetDragEnabled(pA, 1) == XUI_OK &&
		xuiInputPointerDown(pContext, 25, 70, left, left) == XUI_OK &&
		xuiInputPointerMove(pContext, 47, 70, left) == XUI_OK &&
		xuiInputPointerDown(pContext, 47, 70, right, left | right) == XUI_OK &&
		xuiInputPointerUp(pContext, 47, 70, right, left) == XUI_OK, "chord while left drag is active");
	__xuiTestReadChord(pContext, &tLog);
	XUI_TEST_CHECK(tLog.iDragBegin == 1 && tLog.iDragEnd == 0 && tLog.iDragCancel == 0,
		"secondary release does not end the active drag");
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, 47, 70, left, 0) == XUI_OK, "release the owner of the drag");
	__xuiTestReadChord(pContext, &tLog);
	XUI_TEST_CHECK(tLog.iDragEnd == 1 && tLog.iDragButton == left && tLog.arrClick[left] == 0 &&
		tLog.arrClick[right] == 1, "drag end and secondary click have independent buttons");

	memset(&tLog, 0, sizeof(tLog));
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 60, 84, left, left) == XUI_OK &&
		xuiInputPointerDown(pContext, 120, 84, right, left | right) == XUI_OK &&
		xuiWidgetDestroyChecked(pB) == XUI_OK && xuiGetActiveWidget(pContext) == pA &&
		xuiInputPointerUp(pContext, 120, 84, right, left) == XUI_OK &&
		xuiInputPointerUp(pContext, 60, 84, left, 0) == XUI_OK, "destroy only one press target");
	__xuiTestReadChord(pContext, &tLog);
	XUI_TEST_CHECK(tLog.arrClick[left] == 1 && tLog.arrClick[right] == 0, "other press survives subtree destruction");

	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 60, 84, left, left) == XUI_OK &&
		xuiInputPointerDown(pContext, 60, 84, right, left | right) == XUI_OK &&
		xuiInputCancelAllPointers(pContext) == XUI_OK && xuiGetActiveWidget(pContext) == NULL,
		"cancel all clears both pressed buttons");
	memset(&tLog, 0, sizeof(tLog));
	__xuiTestReadChord(pContext, &tLog);
	XUI_TEST_CHECK(tLog.arrDown[left] == 0 && tLog.arrDown[right] == 0, "unread chord presses do not survive cancellation");
	memset(&tLog, 0, sizeof(tLog));
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 30, 50, left, left) == XUI_OK &&
		xuiInputPointerUp(pContext, 30, 50, left, 0) == XUI_OK &&
		xuiInputPointerDown(pContext, 30, 50, left, left) == XUI_OK &&
		xuiInputPointerDown(pContext, 30, 50, middle, left | middle) == XUI_OK &&
		xuiInputPointerMove(pContext, 31, 50, left | middle) == XUI_OK &&
		xuiInputPointerMove(pContext, 30, 50, middle) == XUI_OK &&
		xuiInputPointerUp(pContext, 30, 50, left, middle) == XUI_OK &&
		xuiInputPointerUp(pContext, 30, 50, middle, 0) == XUI_OK, "missed release before polling");
	__xuiTestReadChord(pContext, &tLog);
	XUI_TEST_CHECK(tLog.arrDown[left] == 1 && tLog.arrClick[left] == 1 &&
		tLog.arrDown[middle] == 1 && tLog.arrClick[middle] == 1 && !xuiGetActiveWidget(pContext),
		"only the unfinished press is discarded, even if the release arrives late");
	XUI_TEST_CHECK(tLog.iMiddleMoves == 2, "held button retains both moves across a missed release");

	memset(&tLog, 0, sizeof(tLog));
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 25, 70, left, left) == XUI_OK &&
		xuiInputPointerMove(pContext, 47, 70, left) == XUI_OK, "begin drag before missed release");
	__xuiTestReadChord(pContext, &tLog);
	XUI_TEST_CHECK(xuiInputPointerMove(pContext, 48, 70, 0) == XUI_OK &&
		xuiInputPointerUp(pContext, 48, 70, left, 0) == XUI_OK, "late drag release");
	__xuiTestReadChord(pContext, &tLog);
	XUI_TEST_CHECK(tLog.iDragBegin == 1 && tLog.iDragCancel == 1 && !tLog.iDragEnd &&
		!tLog.arrClick[left] && !xuiGetActiveWidget(pContext), "lost drag cancels once without commit");
	puts("mixed mouse button regression passed");
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

typedef struct xui_input_layout_probe_t {
	xui_widget pDirtyChild;
	int bHide;
} xui_input_layout_probe_t;

static int __xuiTestHideChildOnLayout(xui_widget pWidget, void* pUser)
{
	(void)pWidget;
	xui_input_layout_probe_t* pProbe = pUser;
	if ( !pProbe->bHide ) return XUI_OK;
	pProbe->bHide = 0;
	return xuiWidgetSetVisible(pProbe->pDirtyChild, 0);
}

static int __xuiTestLayoutPointerSample(int iType, int iPointerType)
{
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pTarget = NULL;
	xui_input_layout_probe_t tProbe = {0};
	const uint64_t iId = iPointerType == XUI_POINTER_TYPE_MOUSE ? XUI_POINTER_ID_MOUSE : 81;
	const uint32_t iLeft = XUI_POINTER_BUTTON_LEFT;
	const uint32_t iButtons = iType == XUI_EVENT_POINTER_UP ? 0 : iLeft;
	xui_event_t tEvent;
	int iRet, iFailed = 0, bFound = 0;

	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK && xuiInputViewport(pContext, 200, 80) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetSetLayoutPrepareCallback(pRoot, __xuiTestHideChildOnLayout, &tProbe) == XUI_OK &&
		xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_MANUAL) == XUI_OK && xuiWidgetCreate(pContext, &pTarget) == XUI_OK &&
		xuiWidgetCreate(pContext, &tProbe.pDirtyChild) == XUI_OK && xuiWidgetAddChild(pRoot, pTarget) == XUI_OK &&
		xuiWidgetAddChild(pRoot, tProbe.pDirtyChild) == XUI_OK && xuiWidgetSetRect(pTarget, (xui_rect_t){10, 10, 90, 54}) == XUI_OK &&
		xuiWidgetSetRect(tProbe.pDirtyChild, (xui_rect_t){120, 10, 48, 54}) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"create pointer fixture with a layout callback");
	iRet = iType == XUI_EVENT_POINTER_DOWN ? xuiInputPointerMoveEx(pContext, iId, iPointerType, 14, 20, 0)
		: xuiInputPointerDownEx(pContext, iId, iPointerType, 14, 20, iLeft, iLeft);
	XUI_TEST_CHECK(iRet == XUI_OK, "seed old pointer sample");
	xuiClearEvents(pContext);
	tProbe.bHide = 1;
	XUI_TEST_CHECK(xuiWidgetInvalidate(pRoot, XUI_WIDGET_DIRTY_LAYOUT) == XUI_OK, "defer layout until the next pointer sample");
	switch ( iType ) {
	case XUI_EVENT_POINTER_DOWN: iRet = xuiInputPointerDownEx(pContext, iId, iPointerType, 52, 33, iLeft, iButtons); break;
	case XUI_EVENT_POINTER_UP: iRet = xuiInputPointerUpEx(pContext, iId, iPointerType, 52, 33, iLeft, iButtons); break;
	case XUI_EVENT_POINTER_MOVE: iRet = xuiInputPointerMoveEx(pContext, iId, iPointerType, 52, 33, iButtons); break;
	default: iRet = xuiInputPointerWheelEx(pContext, iId, iPointerType, 52, 33, 0, -1, iButtons); break;
	}
	XUI_TEST_CHECK(iRet == XUI_OK && !tProbe.bHide && !xuiWidgetGetEffectiveVisible(tProbe.pDirtyChild),
		"hit test runs the layout and hides the unrelated child");
	while ( xuiPollEvent(pContext, &tEvent) == 1 ) {
		if ( tEvent.iType != iType || tEvent.pTarget != pTarget ) continue;
		bFound = 1;
		printf("layout pointer event=%d type=%d xy=(%d,%d) buttons=%u\n", iType, iPointerType,
			tEvent.fX, tEvent.fY, (unsigned)tEvent.iButtons);
		break;
	}
	XUI_TEST_CHECK(bFound && tEvent.fX == 52 && tEvent.fY == 33 && tEvent.iButtons == iButtons &&
		tEvent.iPointerId == iId && tEvent.iPointerType == iPointerType, "nested layout preserves the admitted pointer sample");
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

static int __xuiTestLayoutPointerSamples(void)
{
	int iFailed = 0;
	iFailed |= __xuiTestLayoutPointerSample(XUI_EVENT_POINTER_DOWN, XUI_POINTER_TYPE_MOUSE);
	iFailed |= __xuiTestLayoutPointerSample(XUI_EVENT_POINTER_MOVE, XUI_POINTER_TYPE_MOUSE);
	iFailed |= __xuiTestLayoutPointerSample(XUI_EVENT_POINTER_UP, XUI_POINTER_TYPE_MOUSE);
	iFailed |= __xuiTestLayoutPointerSample(XUI_EVENT_POINTER_WHEEL, XUI_POINTER_TYPE_MOUSE);
	iFailed |= __xuiTestLayoutPointerSample(XUI_EVENT_POINTER_MOVE, XUI_POINTER_TYPE_TOUCH);
	iFailed |= __xuiTestLayoutPointerSample(XUI_EVENT_POINTER_UP, XUI_POINTER_TYPE_TOUCH);
	return iFailed;
}

typedef struct {
	xui_widget root, branch, target;
	int phases;
} dispatch_path_t;

static int change_route(xui_widget widget, const xui_event_t* event, void* user)
{
	dispatch_path_t* p = user;
	if ( event->pTarget != p->target || event->pCurrentTarget != widget ) return XUI_ERROR_INVALID_STATE;
	if ( widget == p->root && event->iPhase == XUI_EVENT_PHASE_CAPTURE ) {
		if ( xuiWidgetRemoveFromParent(p->target) != XUI_OK ||
		     xuiWidgetAddChild(p->root, p->target) != XUI_OK ||
		     xuiWidgetSetEventHandler(p->branch, XUI_EVENT_COMMAND, change_route, p) != XUI_OK )
			return XUI_ERROR_INVALID_STATE;
	}
	p->phases = 10 * p->phases + event->iPhase;
	return XUI_OK;
}

static int check_dispatch_path(int depth)
{
	xui_context context = NULL;
	dispatch_path_t p = {0};
	int iFailed = 0;
	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK && xuiWidgetCreate(context, &p.root) == XUI_OK &&
		xuiSetRootWidget(context, p.root) == XUI_OK, "dispatch root");
	xui_widget parent = p.root;
	for (int i = 1; i < depth; ++i) {
		xui_widget child = NULL;
		XUI_TEST_CHECK(xuiWidgetCreate(context, &child) == XUI_OK &&
			xuiWidgetAddChild(parent, child) == XUI_OK, "dispatch depth");
		if (i == 1) p.branch = child;
		parent = child;
	}
	p.target = parent;
	XUI_TEST_CHECK(xuiWidgetSetEventHandler(p.root, XUI_EVENT_COMMAND, change_route, &p) == XUI_OK &&
		xuiWidgetSetEventHandler(p.target, XUI_EVENT_COMMAND, change_route, &p) == XUI_OK, "dispatch listeners");
	xui_event_t event = {.iSize = sizeof(event), .iType = XUI_EVENT_COMMAND, .pTarget = p.target};
	/* Freeze ancestry, not handlers. The old branch receives capture and bubble. */
	XUI_TEST_CHECK(xuiDispatchEvent(context, &event) == XUI_OK && p.phases ==
		11000 * XUI_EVENT_PHASE_CAPTURE + 100 * XUI_EVENT_PHASE_TARGET + 11 * XUI_EVENT_PHASE_BUBBLE &&
		!event.iPhase && !event.pCurrentTarget, "reparent during capture and install a listener");
cleanup:
	if (context) xuiDestroy(context);
	return iFailed;
}

int main(int argc, char** argv)
{
	xui_input_dispatch_log_t tLog;
	xui_input_extended_log_t tExt;
	xui_input_hotkey_order_log_t tHotkeyOrder;
	xui_input_multi_pointer_log_t tMulti;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pA;
	xui_widget pB;
	xui_widget pC;
	xui_widget pOverflowParent;
	xui_widget pOverflowChild;
	xui_widget pOverlay;
	xui_event_t tEvent;
	xui_debug_widget_info_t tDebugInfo = { .iSize = sizeof(tDebugInfo) };
	xui_input_tooltip_resolver_t tTooltipResolver;
	xui_ime_composition_t tComposition;
	xui_widget_event_proc onEvent;
	void* pEventUser;
	xui_rect_t tImeRect;
	xui_rect_t tRect;
	char sDebug[2048];
	uint32_t iResult;
	int iRet;
	int iFailed;

	if ( argc > 1 && strcmp(argv[1], "--mouse-chord") == 0 ) return __xuiTestMouseChords();
	if ( argc > 1 && strcmp(argv[1], "--layout-pointer") == 0 ) return __xuiTestLayoutPointerSamples();
	if ( __xuiTestMouseChords() != 0 ) return 1;
	if ( __xuiTestLayoutPointerSamples() != 0 ) return 1;
	memset(&tLog, 0, sizeof(tLog));
	memset(&tExt, 0, sizeof(tExt));
	memset(&tHotkeyOrder, 0, sizeof(tHotkeyOrder));
	memset(&tMulti, 0, sizeof(tMulti));
	memset(&tTooltipResolver, 0, sizeof(tTooltipResolver));
	pContext = NULL;
	pRoot = NULL;
	pA = NULL;
	pB = NULL;
	pC = NULL;
	pOverflowParent = NULL;
	pOverflowChild = NULL;
	pOverlay = NULL;
	iFailed = 0;
	XUI_TEST_CHECK(!check_dispatch_path(64) && !check_dispatch_path(65), "event path boundary");
	XUI_TEST_CHECK(XUI_KEY_SPACE == ' ', "space key must retain its printable ASCII value");
	XUI_TEST_CHECK(XUI_KEY_SPECIAL_BASE > 126 && XUI_KEY_CONTEXT_MENU < XUI_KEY_F1,
		"special key namespace must not overlap printable ASCII");
	XUI_TEST_CHECK(XUI_KEY_DELETE != '.' && XUI_KEY_END != '#' &&
		XUI_KEY_HOME != '$' && XUI_KEY_CONTEXT_MENU != ']',
		"special keys must not collide with punctuation");
	XUI_TEST_CHECK(XUI_KEY_F3 != 'R' && XUI_KEY_F10 != 'Y' &&
		XUI_KEY_F25 == XUI_KEY_F1 + 24,
		"function keys must use the special key namespace");

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pContext != NULL), "xuiCreate failed");
	iRet = xuiInputViewport(pContext, 200.0f, 100.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "input viewport failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_VIEWPORT, NULL, &tEvent) && (tEvent.fX == 200.0f) && (tEvent.fY == 100.0f), "viewport event failed");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pRoot != NULL), "root create failed");
	iRet = xuiWidgetCreate(pContext, &pA);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pA != NULL), "A create failed");
	iRet = xuiWidgetCreate(pContext, &pB);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pB != NULL), "B create failed");
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root failed");
	iRet = xuiWidgetSetRect(pA, (xui_rect_t){10.0f, 10.0f, 50.0f, 40.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "A rect failed");
	iRet = xuiWidgetSetRect(pB, (xui_rect_t){20.0f, 20.0f, 50.0f, 40.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "B rect failed");
	iRet = xuiWidgetSetFocusable(pA, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "A focusable failed");
	iRet = xuiWidgetSetFocusable(pB, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "B focusable failed");
	iRet = xuiWidgetAddChild(pRoot, pA);
	XUI_TEST_CHECK(iRet == XUI_OK, "add A failed");
	iRet = xuiWidgetAddChild(pRoot, pB);
	XUI_TEST_CHECK(iRet == XUI_OK, "add B failed");
	xuiClearEvents(pContext);

	XUI_TEST_CHECK(xuiHitTest(pContext, 25.0f, 25.0f, XUI_WIDGET_HIT_DEFAULT) == pB, "z-order hit test failed");
	iRet = xuiWidgetSetLayer(pRoot, 9, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "root stacking layer failed");
	iRet = xuiWidgetSetLayer(pA, 0, 10);
	XUI_TEST_CHECK(iRet == XUI_OK, "A stacking layer failed");
	iRet = xuiWidgetSetLayer(pB, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "B stacking layer failed");
	XUI_TEST_CHECK(xuiHitTest(pContext, 25.0f, 25.0f, XUI_WIDGET_HIT_DEFAULT) == pA,
		"hit test must follow sibling layer and z order");
	iRet = xuiBuildRenderTree(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "stacking render tree failed");
	XUI_TEST_CHECK(__xuiTestRenderIndex(pContext, pRoot) < __xuiTestRenderIndex(pContext, pB) &&
		__xuiTestRenderIndex(pContext, pB) < __xuiTestRenderIndex(pContext, pA),
		"paint order must keep parent first and sort siblings by layer and z order");
	iRet = xuiWidgetSetLayer(pRoot, 0, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayer(pA, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore stacking layers failed");
	iRet = xuiWidgetCreate(pContext, &pOverflowParent);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(pContext, &pOverflowChild);
	XUI_TEST_CHECK(iRet == XUI_OK, "overflow hit widgets create failed");
	(void)xuiWidgetSetRect(pOverflowParent, (xui_rect_t){100, 0, 20, 20});
	(void)xuiWidgetSetRect(pOverflowChild, (xui_rect_t){30, 0, 20, 20});
	(void)xuiWidgetSetOverflow(pOverflowParent, XUI_OVERFLOW_VISIBLE);
	iRet = xuiWidgetAddChild(pOverflowParent, pOverflowChild);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pOverflowParent);
	XUI_TEST_CHECK(iRet == XUI_OK, "overflow hit widgets attach failed");
	XUI_TEST_CHECK(xuiHitTest(pContext, 135, 5, XUI_WIDGET_HIT_DEFAULT) == pOverflowChild,
		"visible overflow child must hit outside its parent");
	iRet = xuiWidgetSetOverflow(pOverflowParent, XUI_OVERFLOW_CLIP);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiHitTest(pContext, 135, 5, XUI_WIDGET_HIT_DEFAULT) != pOverflowChild,
		"clipped overflow child must not hit outside its parent");
	iRet = xuiWidgetSetOverflow(pOverflowParent, XUI_OVERFLOW_HIDDEN);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiHitTest(pContext, 135, 5, XUI_WIDGET_HIT_DEFAULT) != pOverflowChild,
		"hidden overflow child must obey the ancestor clip");
	iRet = xuiWidgetSetOverflow(pOverflowParent, XUI_OVERFLOW_REPORT);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiHitTest(pContext, 135, 5, XUI_WIDGET_HIT_DEFAULT) == pOverflowChild,
		"reported overflow child must retain visible hit semantics");
	(void)xuiWidgetSetRect(pOverflowParent, (xui_rect_t){190, 60, 10, 10});
	(void)xuiWidgetSetRect(pOverflowChild, (xui_rect_t){20, 0, 10, 10});
	XUI_TEST_CHECK(xuiHitTest(pContext, 215, 65, XUI_WIDGET_HIT_DEFAULT) == NULL,
		"visible overflow must remain clipped to the viewport");
	xuiWidgetDestroy(pOverflowParent);
	pOverflowParent = NULL;
	pOverflowChild = NULL;
	iRet = xuiWidgetSetEventCallback(pRoot, __xuiTestEventCallback, &tLog);
	XUI_TEST_CHECK(iRet == XUI_OK, "root event callback set failed");
	iRet = xuiWidgetSetEventCallback(pB, __xuiTestEventCallback, &tLog);
	XUI_TEST_CHECK(iRet == XUI_OK, "B event callback set failed");
	iRet = xuiWidgetGetEventCallback(pB, &onEvent, &pEventUser);
	XUI_TEST_CHECK((iRet == XUI_OK) && (onEvent == __xuiTestEventCallback) && (pEventUser == &tLog), "event callback getter failed");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_KEY_DOWN;
	tEvent.pTarget = pB;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK, "direct dispatch failed");
	XUI_TEST_CHECK((tLog.iCount == 2) &&
	               (tLog.arrWidget[0] == pB) && (tLog.arrPhase[0] == XUI_EVENT_PHASE_TARGET) &&
	               (tLog.arrWidget[1] == pRoot) && (tLog.arrPhase[1] == XUI_EVENT_PHASE_BUBBLE), "direct keyboard dispatch path failed");

	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_TEXT;
	tEvent.pTarget = pB;
	tEvent.iTextSize = XUI_EVENT_TEXT_CAPACITY;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_ERROR_INVALID_ARGUMENT,
		"direct text dispatch must reject oversized payloads");
	tEvent.iTextSize = -1;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_ERROR_INVALID_ARGUMENT,
		"direct text dispatch must reject negative payload lengths");
	tEvent.iTextSize = 3;
	memcpy(tEvent.sText, "abcX", 4u);
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_ERROR_INVALID_ARGUMENT,
		"direct text dispatch must require a terminator at its declared length");
	memcpy(tEvent.sText, "abc", 4u);
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK,
		"direct text dispatch must accept a valid inline payload");

	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_IME_COMPOSITION;
	tEvent.pTarget = pB;
	memcpy(tEvent.sText, "abc", 4u);
	tEvent.iTextSize = 3;
	tEvent.bCompositionActive = 1;
	tEvent.iCompositionCursor = 4;
	tEvent.iCompositionSelectionStart = 1;
	tEvent.iCompositionSelectionEnd = 2;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_ERROR_INVALID_ARGUMENT,
		"direct IME dispatch must reject out-of-range cursor offsets");
	tEvent.iCompositionCursor = 2;
	tEvent.iCompositionSelectionStart = 1;
	tEvent.iCompositionSelectionEnd = 3;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK,
		"direct IME dispatch must accept valid inline composition payloads");

	iRet = xuiInputPointerMove(pContext, 25.0f, 25.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer move failed");
	XUI_TEST_CHECK(xuiGetHoverWidget(pContext) == pB, "hover widget failed");
	XUI_TEST_CHECK((xuiWidgetGetInputState(pB) & XUI_WIDGET_STATE_HOVER) != 0, "hover state failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_ENTER, pB, &tEvent), "enter event failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_MOVE, pB, &tEvent), "move event failed");

	iRet = xuiInputPointerDown(pContext, 25.0f, 25.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer down failed");
	XUI_TEST_CHECK((xuiGetActiveWidget(pContext) == pB) && (xuiGetFocusWidget(pContext) == pB), "active/focus widget failed");
	XUI_TEST_CHECK((xuiWidgetGetInputState(pB) & (XUI_WIDGET_STATE_ACTIVE | XUI_WIDGET_STATE_FOCUS)) == (XUI_WIDGET_STATE_ACTIVE | XUI_WIDGET_STATE_FOCUS), "active/focus state failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_FOCUS, pB, &tEvent), "focus event failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_DOWN, pB, &tEvent) && (tEvent.iButton == XUI_POINTER_BUTTON_LEFT), "down event failed");

	memset(&tLog, 0, sizeof(tLog));
	iRet = xuiInputKeyDown(pContext, 65, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "key down failed");
	XUI_TEST_CHECK(xuiInputGetModifiers(pContext) == XUI_MOD_CTRL, "input modifiers failed");
	XUI_TEST_CHECK((tLog.iCount == 2) &&
	               (tLog.arrType[0] == XUI_EVENT_KEY_DOWN) &&
	               (tLog.arrWidget[0] == pB) &&
	               (tLog.arrPhase[0] == XUI_EVENT_PHASE_TARGET) &&
	               (tLog.arrKey[0] == 65) &&
	               (tLog.arrModifiers[0] == XUI_MOD_CTRL), "key event failed");
	memset(&tLog, 0, sizeof(tLog));
	iRet = xuiInputText(pContext, 'A');
	XUI_TEST_CHECK(iRet == XUI_OK, "text input failed");
	XUI_TEST_CHECK((tLog.iCount == 2) &&
	               (tLog.arrType[0] == XUI_EVENT_TEXT) &&
	               (tLog.arrWidget[0] == pB) &&
	               (tLog.arrPhase[0] == XUI_EVENT_PHASE_TARGET) &&
	               (tLog.arrCodepoint[0] == 'A') &&
	               (tLog.arrModifiers[0] == XUI_MOD_CTRL), "text event failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_KEY_DOWN, __xuiTestStopEventCallback, &tLog);
	XUI_TEST_CHECK(iRet == XUI_OK, "stop key handler set failed");
	iRet = xuiSetFocusWidget(pContext, pB);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus B before consumed key failed");
	memset(&tLog, 0, sizeof(tLog));
	iResult = 0;
	iRet = xuiInputKeyDownEx(pContext, XUI_KEY_BACKSPACE, 0, &iResult);
	XUI_TEST_CHECK((iRet == XUI_OK) &&
	               ((iResult & XUI_INPUT_RESULT_CONSUMED) != 0) &&
	               (tLog.iCount == 1) &&
	               (tLog.arrType[0] == XUI_EVENT_KEY_DOWN) &&
	               (tLog.arrWidget[0] == pB) &&
	               (tLog.arrPhase[0] == XUI_EVENT_PHASE_TARGET) &&
	               (tLog.arrKey[0] == XUI_KEY_BACKSPACE), "consumed backspace should not reach ancestors");
	memset(&tLog, 0, sizeof(tLog));
	iResult = 0;
	iRet = xuiInputKeyDownEx(pContext, XUI_KEY_TAB, 0, &iResult);
	XUI_TEST_CHECK((iRet == XUI_OK) &&
	               ((iResult & XUI_INPUT_RESULT_CONSUMED) != 0) &&
	               ((iResult & XUI_INPUT_RESULT_FOCUS_CHANGED) == 0) &&
	               (xuiGetFocusWidget(pContext) == pB) &&
	               (tLog.iCount == 1) &&
	               (tLog.arrType[0] == XUI_EVENT_KEY_DOWN) &&
	               (tLog.arrWidget[0] == pB) &&
	               (tLog.arrPhase[0] == XUI_EVENT_PHASE_TARGET) &&
	               (tLog.arrKey[0] == XUI_KEY_TAB), "consumed tab should not reach ancestors or move focus");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_KEY_DOWN, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "stop key handler clear failed");
	iRet = xuiInputSetModifiers(pContext, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInputGetModifiers(pContext) == 0u, "clear input modifiers failed");

	iRet = xuiInputPointerUp(pContext, 25.0f, 25.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer up failed");
	XUI_TEST_CHECK(xuiGetActiveWidget(pContext) == NULL, "active should clear on up");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_UP, pB, &tEvent), "up event failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_CLICK, pB, &tEvent), "click event failed");

	iRet = xuiInputPointerMove(pContext, 12.0f, 12.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer move to A failed");
	XUI_TEST_CHECK(xuiGetHoverWidget(pContext) == pA, "hover A failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_LEAVE, pB, &tEvent), "leave B failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_ENTER, pA, &tEvent), "enter A failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_MOVE, pA, &tEvent), "move A failed");

	iRet = xuiWidgetSetEnabled(pA, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable A failed");
	XUI_TEST_CHECK((xuiGetHoverWidget(pContext) == NULL) && ((xuiWidgetGetInputState(pA) & XUI_WIDGET_STATE_DISABLED) != 0), "disable should detach hover and set disabled state");
	XUI_TEST_CHECK(xuiHitTest(pContext, 12.0f, 12.0f, XUI_WIDGET_HIT_DEFAULT) != pA, "disabled widget should not hit");

	iRet = xuiInputDpi(pContext, 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "dpi input failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_DPI, NULL, &tEvent) && (tEvent.fX == 2.0f), "dpi event failed");

	iRet = xuiWidgetSetEnabled(pA, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "reenable A failed");

	iRet = xuiWidgetSetTooltipText(pA, "A tooltip");
	XUI_TEST_CHECK(iRet == XUI_OK, "tooltip text set failed");
	XUI_TEST_CHECK((xuiWidgetGetTooltip(pA) != NULL) &&
	               (xuiWidgetGetTooltip(pA)->iType == XUI_TOOLTIP_TEXT) &&
	               (strcmp(xuiWidgetGetTooltip(pA)->sText, "A tooltip") == 0) &&
	               ((xuiWidgetGetEventMask(pA) & XUI_EVENT_MASK_TOOLTIP) != 0), "tooltip text getter/mask failed");
	iRet = xuiInputPointerMove(pContext, 12.0f, 12.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "tooltip pointer move failed");
	iRet = xuiUpdate(pContext, 0.10f);
	XUI_TEST_CHECK((iRet == XUI_OK) && !xuiWidgetTooltipIsOpen(pContext), "tooltip should wait for delay");
	iRet = xuiUpdate(pContext, 0.30f);
	tRect = xuiWidgetTooltipGetRect(pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) && xuiWidgetTooltipIsOpen(pContext) &&
	               (xuiWidgetTooltipGetOwner(pContext) == pA) &&
	               (tRect.fW >= 12.0f) && (tRect.fH >= 18.0f) &&
	               (tRect.fY >= 50.0f), "tooltip delayed open failed");
	iRet = xuiBuildRenderTree(pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) &&
	               (xuiWidgetTooltipGetRect(pContext).fX == tRect.fX) &&
	               (xuiWidgetTooltipGetRect(pContext).fY == tRect.fY) &&
	               (xuiWidgetGetRect(xuiOverlayTop(pContext)).fX == tRect.fX) &&
	               (xuiWidgetGetRect(xuiOverlayTop(pContext)).fY == tRect.fY), "tooltip layout should keep resolved rect");
	iRet = xuiInputPointerDown(pContext, 12.0f, 12.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK((iRet == XUI_OK) && !xuiWidgetTooltipIsOpen(pContext), "tooltip should close on pointer down");
	iRet = xuiInputPointerUp(pContext, 12.0f, 12.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "tooltip pointer up cleanup failed");
	{
		xui_tooltip_placement_t placement = xuiTooltipPlacementDefault();
		xui_tooltip_info_t info = { .iSize = 1, .iType = -1 };
		XUI_TEST_CHECK(placement.iAnchor == XUI_TOOLTIP_ANCHOR_WIDGET_BOTTOM && placement.fDelay == -1.0f,
			"tooltip placement defaults failed");
		XUI_TEST_CHECK(xuiWidgetGetTooltipInfo(pA, &info) == XUI_ERROR_INVALID_ARGUMENT && info.iType == -1,
			"invalid tooltip output was changed");
		placement.iAnchor = XUI_TOOLTIP_ANCHOR_WIDGET_RIGHT;
		placement.bCustomAnchorRect = 1;
		placement.tAnchorRect = (xui_rect_t){30, 30, 20, 10};
		placement.fOffsetX = 7.0f;
		placement.fOffsetY = 3.0f;
		placement.fDelay = 0.25f;
		XUI_TEST_CHECK(xuiWidgetSetTextTooltip(pA, "Tip", &placement) == XUI_OK, "positioned tooltip failed");
		info.iSize = sizeof(info);
		XUI_TEST_CHECK(xuiWidgetGetTooltipInfo(pA, &info) == XUI_OK && info.iType == XUI_TOOLTIP_TEXT &&
			strcmp(info.sText, "Tip") == 0 && info.tPlacement.tAnchorRect.fW == 20 && info.tPlacement.fDelay == 0.25f,
			"positioned tooltip metadata failed");
		XUI_TEST_CHECK(xuiInputPointerMove(pContext, 12.0f, 12.0f, 0) == XUI_OK &&
			xuiUpdate(pContext, 0.10f) == XUI_OK && !xuiWidgetTooltipIsOpen(pContext), "positioned tooltip opened early");
		XUI_TEST_CHECK(xuiUpdate(pContext, 0.20f) == XUI_OK && xuiWidgetTooltipGetOwner(pContext) == pA &&
			xuiWidgetTooltipIsOpen(pContext), "positioned tooltip did not open");
		tRect = xuiWidgetTooltipGetRect(pContext);
		XUI_TEST_CHECK(tRect.fX == 57 && tRect.fY == 33, "custom tooltip anchor or offsets were lost");
		XUI_TEST_CHECK(xuiWidgetSetTextTooltip(pA, NULL, &placement) == XUI_OK && !xuiWidgetTooltipIsOpen(pContext),
			"clearing positioned tooltip failed");
	}
	tTooltipResolver.sText = "Dynamic tooltip";
	tTooltipResolver.bEnabled = 1;
	iRet = xuiWidgetSetTooltipResolver(pB, __xuiTestTooltipResolve, &tTooltipResolver);
	XUI_TEST_CHECK(iRet == XUI_OK, "tooltip resolver set failed");
	iRet = xuiInputPointerMove(pContext, 25.0f, 25.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "resolver tooltip move failed");
	iRet = xuiUpdate(pContext, 0.0f);
	tRect = xuiWidgetTooltipGetRect(pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) && xuiWidgetTooltipIsOpen(pContext) &&
	               (xuiWidgetTooltipGetOwner(pContext) == pB) &&
	               (tRect.fX >= 25.0f) && (tRect.fY >= 25.0f) &&
	               (tTooltipResolver.iResolveCount >= 1), "resolver tooltip open failed");
	iRet = xuiInputPointerMove(pContext, 35.0f, 35.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "follow tooltip move failed");
	iRet = xuiUpdate(pContext, 0.0f);
	tRect = xuiWidgetTooltipGetRect(pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) && xuiWidgetTooltipIsOpen(pContext) &&
	               (tRect.fX >= 35.0f) && (tRect.fY >= 35.0f), "follow tooltip rect failed");
	tTooltipResolver.sText = "Changed tooltip";
	iRet = xuiUpdate(pContext, 0.0f);
	XUI_TEST_CHECK((iRet == XUI_OK) && xuiWidgetTooltipIsOpen(pContext) &&
	               (xuiWidgetTooltipGetOwner(pContext) == pB), "resolver tooltip refresh failed");
	iRet = xuiWidgetSetVisible(pB, 0);
	XUI_TEST_CHECK((iRet == XUI_OK) && !xuiWidgetTooltipIsOpen(pContext) &&
	               (xuiWidgetTooltipGetOwner(pContext) == NULL), "tooltip should close when owner hides");
	iRet = xuiWidgetSetVisible(pB, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "tooltip owner show failed");
	iRet = xuiInputPointerMove(pContext, 25.0f, 25.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "tooltip visible restore move failed");
	iRet = xuiUpdate(pContext, 0.0f);
	XUI_TEST_CHECK((iRet == XUI_OK) && xuiWidgetTooltipIsOpen(pContext) &&
	               (xuiWidgetTooltipGetOwner(pContext) == pB), "tooltip should reopen after owner shows");
	iRet = xuiWidgetSetEnabled(pB, 0);
	XUI_TEST_CHECK((iRet == XUI_OK) && !xuiWidgetTooltipIsOpen(pContext) &&
	               (xuiWidgetTooltipGetOwner(pContext) == NULL), "tooltip should close when owner disables");
	iRet = xuiWidgetSetEnabled(pB, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "tooltip owner enable failed");
	tTooltipResolver.bEnabled = 0;
	iRet = xuiInputPointerMove(pContext, 25.0f, 25.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disabled resolver move failed");
	iRet = xuiUpdate(pContext, 0.0f);
	XUI_TEST_CHECK((iRet == XUI_OK) && !xuiWidgetTooltipIsOpen(pContext) &&
	               (xuiWidgetTooltipGetOwner(pContext) == NULL), "disabled resolver should not open tooltip");
	iRet = xuiWidgetClearTooltip(pB);
	XUI_TEST_CHECK((iRet == XUI_OK) && !xuiWidgetTooltipIsOpen(pContext) &&
	               ((xuiWidgetGetEventMask(pB) & XUI_EVENT_MASK_TOOLTIP) == 0), "tooltip clear failed");
	iRet = xuiWidgetClearTooltip(pA);
	XUI_TEST_CHECK((iRet == XUI_OK) && ((xuiWidgetGetEventMask(pA) & XUI_EVENT_MASK_TOOLTIP) == 0), "tooltip clear A failed");
	{
		xui_input_tooltip_measure_t tMeasure;
		const xui_tooltip_desc_t tCustom = {
			.iSize = sizeof(tCustom), .iType = XUI_TOOLTIP_CUSTOM, .iAnchor = XUI_TOOLTIP_ANCHOR_CURSOR,
			.onMeasure = __xuiTestTooltipMeasure, .onPaint = __xuiTestTooltipPaint, .pUser = &tMeasure,
		};
		for ( int iAction = TOOLTIP_MEASURE_CLEAR; iAction <= TOOLTIP_MEASURE_UPDATE; ++iAction ) {
			tMeasure = (xui_input_tooltip_measure_t){.iAction = iAction, .iStatus = XUI_ERROR};
			XUI_TEST_CHECK(xuiWidgetSetTooltip(pA, &tCustom) == XUI_OK &&
				xuiInputPointerMove(pContext, 12.0f, 12.0f, 0) == XUI_OK && xuiUpdate(pContext, 0.0f) == XUI_OK,
				"reentrant custom tooltip setup failed");
			XUI_TEST_CHECK(tMeasure.iCalls == 1 && tMeasure.iStatus == XUI_OK, "tooltip measurement was repeated or failed");
			if ( iAction == TOOLTIP_MEASURE_CLEAR ) {
				XUI_TEST_CHECK(!xuiWidgetTooltipIsOpen(pContext) && xuiWidgetTooltipGetOwner(pContext) == NULL,
					"cleared tooltip reopened after its measurement returned");
			} else if ( iAction == TOOLTIP_MEASURE_REPLACE ) {
				XUI_TEST_CHECK(!xuiWidgetTooltipIsOpen(pContext) && xuiUpdate(pContext, 0.0f) == XUI_OK &&
					xuiWidgetTooltipIsOpen(pContext), "replacement tooltip did not open on the next update");
				XUI_TEST_CHECK(xuiWidgetTooltipGetRect(pContext).fW < 96.0f, "replacement used the stale measured width");
			} else {
				XUI_TEST_CHECK(xuiWidgetTooltipIsOpen(pContext) && xuiWidgetTooltipGetRect(pContext).fW == 96.0f,
					"nested update lost the custom tooltip size");
				xui_widget pTooltip = xuiOverlayTop(pContext);
				XUI_TEST_CHECK(pTooltip != NULL && pTooltip != pA, "tooltip popup missing");
				xuiWidgetDestroy(pTooltip);
				XUI_TEST_CHECK(!xuiWidgetTooltipIsOpen(pContext) && xuiWidgetTooltipGetOwner(pContext) == NULL,
					"destroyed popup remained active");
				XUI_TEST_CHECK(xuiInputPointerMove(pContext, 12.0f, 12.0f, 0) == XUI_OK &&
					xuiUpdate(pContext, 0.0f) == XUI_OK && xuiWidgetTooltipIsOpen(pContext),
					"tooltip popup was not recreated after destruction");
			}
			XUI_TEST_CHECK(xuiWidgetClearTooltip(pA) == XUI_OK, "reentrant tooltip cleanup failed");
		}
	}
	iRet = xuiSetFocusWidget(pContext, pB);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetFocusWidget(pContext) == pB), "restore focus before capture failed");
	iRet = xuiInputPointerMove(pContext, 12.0f, 12.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetHoverWidget(pContext) == pA, "capture pre-hover setup failed");
	xuiClearEvents(pContext);
	iRet = xuiSetPointerCapture(pContext, pA);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetPointerCapture(pContext) == pA), "pointer capture set failed");
	iRet = xuiInputPointerLeave(pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetPointerCapture(pContext) == pA), "pointer leave should keep capture");
	xuiClearEvents(pContext);
	iRet = xuiInputPointerMove(pContext, 25.0f, 25.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "captured pointer move failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_ENTER, pB, &tEvent), "captured move should still update hover hit");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_MOVE, pA, &tEvent) && (tEvent.pRelated == pB), "captured move should target capture widget");
	iRet = xuiReleasePointerCapture(pContext, pB);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetPointerCapture(pContext) == pA), "unrelated capture release should be ignored");
	iRet = xuiReleasePointerCapture(pContext, pA);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetPointerCapture(pContext) == NULL), "pointer capture release failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_CAPTURE_LOST, pA, &tEvent), "capture lost event failed");

	for ( int bTransfer = 0; bTransfer <= 1; ++bTransfer ) {
		xui_widget pReleaseTarget = bTransfer ? pB : pA;
		xuiClearEvents(pContext);
		XUI_TEST_CHECK(xuiInputPointerDown(pContext, 12, 12, XUI_POINTER_BUTTON_LEFT,
			XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiSetPointerCapture(pContext, pA) == XUI_OK,
			"capture a pending press");
		xuiClearEvents(pContext);
		iRet = bTransfer ? xuiSetPointerCapture(pContext, pB) : xuiReleasePointerCapture(pContext, pA);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiInputPointerUp(pContext, 12, 12, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK,
			"release physical pointer after capture change");
		XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_POINTER_CAPTURE_LOST, pA, &tEvent) &&
			__xuiTestPoll(pContext, XUI_EVENT_POINTER_UP, pReleaseTarget, &tEvent) && tEvent.pRelated == pA &&
			xuiPollEvent(pContext, &tEvent) == 0,
			"capture loss routes pointer up without synthesizing a click");
		if ( bTransfer ) XUI_TEST_CHECK(xuiReleasePointerCapture(pContext, pB) == XUI_OK, "release transferred capture");
	}
	xuiClearEvents(pContext);
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 12, 12, XUI_POINTER_BUTTON_LEFT,
		XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiSetPointerCapture(pContext, pB) == XUI_OK &&
		xuiWidgetSetEnabled(pB, 0) == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"disabling a distinct capture owner revokes capture");
	xuiClearEvents(pContext);
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, 12, 12, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		__xuiTestPoll(pContext, XUI_EVENT_POINTER_UP, pA, &tEvent) &&
		xuiPollEvent(pContext, &tEvent) == 0,
		"disabling the capture owner cancels the active target's click");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pB, 1) == XUI_OK, "restore former capture owner");

	xuiClearEvents(pContext);
	XUI_TEST_CHECK(xuiInputPointerMoveEx(pContext, 71, XUI_POINTER_TYPE_PEN, 12, 12, 0) == XUI_OK &&
		__xuiTestPoll(pContext, XUI_EVENT_POINTER_ENTER, pA, &tEvent) && tEvent.iPointerType == XUI_POINTER_TYPE_PEN &&
		__xuiTestPoll(pContext, XUI_EVENT_POINTER_MOVE, pA, &tEvent), "pen joins mouse over A");
	XUI_TEST_CHECK(xuiInputPointerLeave(pContext) == XUI_OK &&
		__xuiTestPoll(pContext, XUI_EVENT_POINTER_LEAVE, pA, &tEvent) && tEvent.iPointerType == XUI_POINTER_TYPE_MOUSE &&
		(xuiWidgetGetInputState(pA) & XUI_WIDGET_STATE_HOVER), "mouse leaves without clearing pen hover");
	XUI_TEST_CHECK(xuiInputPointerMoveEx(pContext, 71, XUI_POINTER_TYPE_TOUCH, 65, 55, 0) == XUI_OK &&
		xuiInputPointerCancelEx(pContext, 71, XUI_POINTER_TYPE_PEN) == XUI_OK &&
		!(xuiWidgetGetInputState(pA) & XUI_WIDGET_STATE_HOVER) && (xuiWidgetGetInputState(pB) & XUI_WIDGET_STATE_HOVER),
		"a second pointer cannot recycle a hovering pen with the same id");
	XUI_TEST_CHECK(xuiInputPointerCancelEx(pContext, 71, XUI_POINTER_TYPE_TOUCH) == XUI_OK &&
		!(xuiWidgetGetInputState(pB) & XUI_WIDGET_STATE_HOVER), "last hover leaves independently");
	xuiClearEvents(pContext);
	memset(&tMulti, 0, sizeof(tMulti));
	tMulti.pA = pA;
	tMulti.pB = pB;
	iRet = xuiWidgetSetEventHandler(pA, XUI_EVENT_POINTER_DOWN, __xuiTestMultiPointerCallback, &tMulti);
	XUI_TEST_CHECK(iRet == XUI_OK, "multi pointer A down handler failed");
	iRet = xuiWidgetSetEventHandler(pA, XUI_EVENT_POINTER_MOVE, __xuiTestMultiPointerCallback, &tMulti);
	XUI_TEST_CHECK(iRet == XUI_OK, "multi pointer A move handler failed");
	iRet = xuiWidgetSetEventHandler(pA, XUI_EVENT_POINTER_UP, __xuiTestMultiPointerCallback, &tMulti);
	XUI_TEST_CHECK(iRet == XUI_OK, "multi pointer A up handler failed");
	iRet = xuiWidgetSetEventHandler(pA, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiTestMultiPointerCallback, &tMulti);
	XUI_TEST_CHECK(iRet == XUI_OK, "multi pointer A capture handler failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_POINTER_DOWN, __xuiTestMultiPointerCallback, &tMulti);
	XUI_TEST_CHECK(iRet == XUI_OK, "multi pointer B down handler failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_POINTER_MOVE, __xuiTestMultiPointerCallback, &tMulti);
	XUI_TEST_CHECK(iRet == XUI_OK, "multi pointer B move handler failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_POINTER_UP, __xuiTestMultiPointerCallback, &tMulti);
	XUI_TEST_CHECK(iRet == XUI_OK, "multi pointer B up handler failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiTestMultiPointerCallback, &tMulti);
	XUI_TEST_CHECK(iRet == XUI_OK, "multi pointer B capture handler failed");
	iRet = xuiInputPointerDownEx(pContext, 101, XUI_POINTER_TYPE_TOUCH, 12.0f, 12.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch A down failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch A down dispatch failed");
	XUI_TEST_CHECK((tMulti.iDownA == 1) && (tMulti.iLegacyCaptureOk == 1) &&
	               (xuiGetPointerCaptureEx(pContext, 101, XUI_POINTER_TYPE_TOUCH) == pA), "touch A capture failed");
	iRet = xuiInputPointerDownEx(pContext, 202, XUI_POINTER_TYPE_TOUCH, 65.0f, 55.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch B down failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch B down dispatch failed");
	XUI_TEST_CHECK((tMulti.iDownB == 1) && (tMulti.iLegacyCaptureOk == 2) &&
	               (xuiGetPointerCaptureEx(pContext, 101, XUI_POINTER_TYPE_TOUCH) == pA) &&
	               (xuiGetPointerCaptureEx(pContext, 202, XUI_POINTER_TYPE_TOUCH) == pB), "independent touch capture failed");
	iRet = xuiInputPointerMoveEx(pContext, 101, XUI_POINTER_TYPE_TOUCH, 150.0f, 90.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch A captured move failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch A move dispatch failed");
	XUI_TEST_CHECK((tMulti.iMoveA >= 1) && (tMulti.iLastPointerId == 101) &&
	               (tMulti.iLastPointerType == XUI_POINTER_TYPE_TOUCH), "touch A move target/id failed");
	iRet = xuiInputPointerUpEx(pContext, 101, XUI_POINTER_TYPE_TOUCH, 150.0f, 90.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch A up failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch A up dispatch failed");
	XUI_TEST_CHECK((tMulti.iUpA == 1) && (tMulti.iCaptureLostA == 1) &&
	               (xuiGetPointerCaptureEx(pContext, 101, XUI_POINTER_TYPE_TOUCH) == NULL) &&
	               (xuiGetPointerCaptureEx(pContext, 202, XUI_POINTER_TYPE_TOUCH) == pB), "touch A release should not affect B");
	iRet = xuiInputPointerCancelEx(pContext, 202, XUI_POINTER_TYPE_TOUCH);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch B cancel failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch B cancel dispatch failed");
	XUI_TEST_CHECK((tMulti.iCaptureLostB == 1) &&
	               (xuiGetPointerCaptureEx(pContext, 202, XUI_POINTER_TYPE_TOUCH) == NULL), "touch B cancel release failed");
	memset(&tMulti, 0, sizeof(tMulti));
	tMulti.pA = pA;
	tMulti.pB = pB;
	iRet = xuiInputPointerDownEx(pContext, 303, XUI_POINTER_TYPE_TOUCH,
		12.0f, 12.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerDownEx(pContext, 304,
		XUI_POINTER_TYPE_TOUCH, 12.0f, 12.0f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetInputState(pA) & XUI_WIDGET_STATE_ACTIVE) != 0,
		"two touches keep shared target active");
	iRet = xuiInputPointerUpEx(pContext, 304, XUI_POINTER_TYPE_TOUCH,
		12.0f, 12.0f, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetInputState(pA) & XUI_WIDGET_STATE_ACTIVE) != 0 &&
		(xuiWidgetGetInputState(pA) & XUI_WIDGET_STATE_HOVER) != 0 &&
		xuiGetPointerCaptureEx(pContext, 303, XUI_POINTER_TYPE_TOUCH) == pA,
		"releasing one touch preserves other touch active state");
	iRet = xuiInputPointerUpEx(pContext, 303, XUI_POINTER_TYPE_TOUCH,
		12.0f, 12.0f, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetInputState(pA) & (XUI_WIDGET_STATE_ACTIVE | XUI_WIDGET_STATE_HOVER)) == 0,
		"last touch release clears shared target active and hover states");
	{
		int iDown = 0, iUp = 0, iClick = 0, iDoubleClick = 0, iMove = 0, iPenDown = 0, iLaterDown = 0;
		const uint64_t iBatchedId = 707;
		XUI_TEST_CHECK(xuiInputPointerDownEx(pContext, iBatchedId, XUI_POINTER_TYPE_TOUCH, 12, 12,
			XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiInputPointerUpEx(pContext, iBatchedId, XUI_POINTER_TYPE_TOUCH, 12, 12,
				XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK, "enqueue a completed touch click");
		XUI_TEST_CHECK(xuiInputPointerDownEx(pContext, iBatchedId, XUI_POINTER_TYPE_TOUCH, 12, 12,
			XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiInputPointerMoveEx(pContext, iBatchedId, XUI_POINTER_TYPE_TOUCH, 24, 12,
				XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiInputPointerDownEx(pContext, iBatchedId, XUI_POINTER_TYPE_PEN, 65, 55,
				XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK,
			"enqueue unfinished touch and independent pen with the same id");
		XUI_TEST_CHECK(xuiInputPointerCancelEx(pContext, iBatchedId, XUI_POINTER_TYPE_TOUCH) == XUI_OK &&
			xuiInputPointerDownEx(pContext, iBatchedId, XUI_POINTER_TYPE_TOUCH, 12, 12,
				XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK, "cancel then restart before polling");
		while ( (iRet = xuiPollEvent(pContext, &tEvent)) == 1 ) {
			if ( tEvent.iPointerId != iBatchedId ) continue;
			if ( tEvent.iPointerType == XUI_POINTER_TYPE_PEN && tEvent.iType == XUI_EVENT_POINTER_DOWN ) ++iPenDown;
			if ( tEvent.iPointerType != XUI_POINTER_TYPE_TOUCH ) continue;
			if ( tEvent.iType == XUI_EVENT_POINTER_DOWN ) {
				++iDown;
				if ( iDown == 2 && tEvent.iClickCount == 1 ) ++iLaterDown;
			} else if ( tEvent.iType == XUI_EVENT_POINTER_UP ) ++iUp;
			else if ( tEvent.iType == XUI_EVENT_POINTER_CLICK ) ++iClick;
			else if ( tEvent.iType == XUI_EVENT_POINTER_DOUBLE_CLICK ) ++iDoubleClick;
			else if ( tEvent.iType == XUI_EVENT_POINTER_MOVE ) ++iMove;
		}
		XUI_TEST_CHECK(iRet == 0 && iDown == 2 && iUp == 1 && iClick == 1 && iDoubleClick == 0 && iMove == 0 &&
			iLaterDown == 1 && iPenDown == 1, "cancel discards only the unread unfinished touch press and move");
		XUI_TEST_CHECK(xuiInputPointerCancelEx(pContext, iBatchedId, XUI_POINTER_TYPE_TOUCH) == XUI_OK &&
			xuiInputPointerCancelEx(pContext, iBatchedId, XUI_POINTER_TYPE_PEN) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK, "clear batched cancel fixture");
	}
	(void)xuiWidgetSetEventHandler(pA, XUI_EVENT_POINTER_DOWN, NULL, NULL);
	(void)xuiWidgetSetEventHandler(pA, XUI_EVENT_POINTER_MOVE, NULL, NULL);
	(void)xuiWidgetSetEventHandler(pA, XUI_EVENT_POINTER_UP, NULL, NULL);
	(void)xuiWidgetSetEventHandler(pA, XUI_EVENT_POINTER_CAPTURE_LOST, NULL, NULL);
	(void)xuiWidgetSetEventHandler(pB, XUI_EVENT_POINTER_DOWN, NULL, NULL);
	(void)xuiWidgetSetEventHandler(pB, XUI_EVENT_POINTER_MOVE, NULL, NULL);
	(void)xuiWidgetSetEventHandler(pB, XUI_EVENT_POINTER_UP, NULL, NULL);
	(void)xuiWidgetSetEventHandler(pB, XUI_EVENT_POINTER_CAPTURE_LOST, NULL, NULL);

	xuiClearEvents(pContext);
	iRet = xuiSetFocusWidget(pContext, pB);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetFocusWidget(pContext) == pB), "restore focus before traversal failed");
	xuiClearEvents(pContext);
	iRet = xuiSetFocusWidget(pContext, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear focus before traversal failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_BLUR, pB, &tEvent), "clear focus before traversal event failed");
	iRet = xuiFocusNext(pContext, 1);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetFocusWidget(pContext) == pA), "focus next should select A");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_FOCUS, pA, &tEvent), "focus next A event failed");
	iRet = xuiFocusNext(pContext, 1);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetFocusWidget(pContext) == pB), "focus next should select B");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_BLUR, pA, &tEvent), "focus next blur A event failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_FOCUS, pB, &tEvent), "focus next B event failed");
	iRet = xuiFocusNext(pContext, 0);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetFocusWidget(pContext) == pA), "focus previous should select A");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_BLUR, pB, &tEvent), "focus previous blur B event failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_FOCUS, pA, &tEvent), "focus previous A event failed");

	iRet = xuiSetFocusWidget(pContext, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear focus failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_BLUR, pA, &tEvent), "blur event failed");
	iRet = xuiSetFocusWidget(pContext, pB);
	XUI_TEST_CHECK(iRet == XUI_OK, "set focus B failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_FOCUS, pB, &tEvent), "focus B event failed");
	xuiClearEvents(pContext);
	memset(&tLog, 0, sizeof(tLog));
	iRet = xuiInputKeyDown(pContext, 66, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "queued dispatch key failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch pending failed");
	XUI_TEST_CHECK((tLog.iCount == 2) &&
	               (tLog.arrType[0] == XUI_EVENT_KEY_DOWN) &&
	               (tLog.arrWidget[0] == pB) &&
	               (tLog.arrPhase[0] == XUI_EVENT_PHASE_TARGET) &&
	               (tLog.arrKey[0] == 66), "queued keyboard dispatch path failed");

	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_POINTER_DOUBLE_CLICK, __xuiTestExtendedEventCallback, &tExt);
	XUI_TEST_CHECK(iRet == XUI_OK, "double-click handler set failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_POINTER_DOWN, __xuiTestExtendedEventCallback, &tExt);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer-down click-count handler set failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_CONTEXT_MENU, __xuiTestExtendedEventCallback, &tExt);
	XUI_TEST_CHECK(iRet == XUI_OK, "context menu handler set failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_DRAG_BEGIN, __xuiTestExtendedEventCallback, &tExt);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag begin handler set failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_DRAG_MOVE, __xuiTestExtendedEventCallback, &tExt);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag move handler set failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_DRAG_END, __xuiTestExtendedEventCallback, &tExt);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag end handler set failed");
	XUI_TEST_CHECK((xuiWidgetGetEventMask(pB) & XUI_EVENT_MASK_DOUBLE_CLICK) != 0, "event handler mask failed");
	XUI_TEST_CHECK((xuiWidgetGetSubtreeEventMask(pRoot) & XUI_EVENT_MASK_DOUBLE_CLICK) != 0, "subtree event mask failed");

	xuiClearEvents(pContext);
	memset(&tExt, 0, sizeof(tExt));
	iRet = xuiInputPointerDown(pContext, 65.0f, 55.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "double click first down failed");
	iRet = xuiInputPointerUp(pContext, 65.0f, 55.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "double click first up failed");
	iRet = xuiInputPointerDown(pContext, 65.0f, 55.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "double click second down failed");
	iRet = xuiInputPointerUp(pContext, 65.0f, 55.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "double click second up failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "double click dispatch failed");
	XUI_TEST_CHECK(tExt.iDoubleClickCount == 1 && tExt.iLastDoubleClickCount == 2 &&
	               tExt.iLastPointerDownClickCount == 2, "double click handler failed");
	iRet = xuiInputPointerDown(pContext, 65.0f, 55.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "triple click down failed");
	iRet = xuiInputPointerUp(pContext, 65.0f, 55.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "triple click up failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tExt.iLastPointerDownClickCount == 3, "triple click count failed");

	xuiClearEvents(pContext);
	memset(&tExt, 0, sizeof(tExt));
	iRet = xuiInputPointerDown(pContext, 65.0f, 55.0f, XUI_POINTER_BUTTON_RIGHT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "context down failed");
	iRet = xuiInputPointerUp(pContext, 65.0f, 55.0f, XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_RIGHT);
	XUI_TEST_CHECK(iRet == XUI_OK, "context up failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "context dispatch failed");
	XUI_TEST_CHECK(tExt.iContextMenuCount == 1, "context menu handler failed");

	xuiClearEvents(pContext);
	memset(&tExt, 0, sizeof(tExt));
	iRet = xuiWidgetSetDragEnabled(pB, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag enable failed");
	iRet = xuiInputPointerDown(pContext, 30.0f, 30.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag down failed");
	iRet = xuiInputPointerMove(pContext, 42.0f, 42.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag move failed");
	iRet = xuiInputPointerUp(pContext, 42.0f, 42.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag up failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag dispatch failed");
	XUI_TEST_CHECK((tExt.iDragBeginCount == 1) && (tExt.iDragMoveCount >= 1) && (tExt.iDragEndCount == 1), "drag events failed");

	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_COMMAND, __xuiTestExtendedEventCallback, &tExt);
	XUI_TEST_CHECK(iRet == XUI_OK, "command handler set failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_HOTKEY, __xuiTestExtendedEventCallback, &tExt);
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey handler set failed");
	iRet = xuiHotKeyRegisterCommand(pContext, pB, 'S', XUI_MOD_CTRL, 100, "save", NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "command hotkey register failed");
	iRet = xuiHotKeyRegister(pContext, pB, 'H', XUI_MOD_CTRL, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey register failed");
	xuiClearEvents(pContext);
	memset(&tExt, 0, sizeof(tExt));
	iRet = xuiInputKeyDown(pContext, 'S', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "command hotkey keydown failed");
	iRet = xuiInputKeyDown(pContext, 'H', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey keydown failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey dispatch failed");
	XUI_TEST_CHECK((tExt.iCommandCount == 1) && (tExt.iLastCommand == 100) &&
	               (strcmp(tExt.sLastCommand, "save") == 0) &&
	               (tExt.iHotkeyCount == 1), "hotkey/command events failed");

	/* Key routing order: focused target -> hotkey table -> ancestor bubble. */
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_KEY_DOWN, __xuiTestHotkeyOrderTarget, &tHotkeyOrder);
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey order target handler set failed");
	iRet = xuiWidgetSetEventHandler(pRoot, XUI_EVENT_KEY_DOWN, __xuiTestHotkeyOrderBubble, &tHotkeyOrder);
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey order bubble handler set failed");
	iRet = xuiHotKeyRegister(pContext, pRoot, 'G', XUI_MOD_CTRL, __xuiTestHotkeyOrderHandler, &tHotkeyOrder);
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey order register failed");
	iRet = xuiSetFocusWidget(pContext, pB);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus B before hotkey order test failed");
	iResult = 0u;
	iRet = xuiInputKeyDownEx(pContext, 'G', XUI_MOD_CTRL, &iResult);
	XUI_TEST_CHECK((iRet == XUI_OK) && ((iResult & XUI_INPUT_RESULT_HOTKEY) != 0u) &&
	               ((iResult & XUI_INPUT_RESULT_CONSUMED) == 0u) &&
	               (tHotkeyOrder.iCount == 3) &&
	               (tHotkeyOrder.arrStep[0] == 1) && (tHotkeyOrder.arrStep[1] == 2) &&
	               (tHotkeyOrder.arrStep[2] == 3), "hotkey should run between target and bubble");
	memset(&tHotkeyOrder, 0, sizeof(tHotkeyOrder));
	tHotkeyOrder.bConsume = 1;
	iRet = xuiInputKeyDownEx(pContext, 'G', XUI_MOD_CTRL, &iResult);
	XUI_TEST_CHECK((iRet == XUI_OK) && ((iResult & XUI_INPUT_RESULT_CONSUMED) != 0u) &&
	               (tHotkeyOrder.iCount == 2) &&
	               (tHotkeyOrder.arrStep[0] == 1) && (tHotkeyOrder.arrStep[1] == 2), "consumed hotkey should not bubble");
	iRet = xuiHotKeyUnregister(pContext, pRoot, 'G', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey order unregister failed");
	iRet = xuiWidgetSetEventHandler(pB, XUI_EVENT_KEY_DOWN, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey order target handler clear failed");
	iRet = xuiWidgetSetEventHandler(pRoot, XUI_EVENT_KEY_DOWN, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey order bubble handler clear failed");

	iRet = xuiWidgetSetTabIndex(pA, 2);
	XUI_TEST_CHECK(iRet == XUI_OK, "A tab index failed");
	iRet = xuiWidgetSetTabIndex(pB, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "B tab index failed");
	xuiClearEvents(pContext);
	iRet = xuiSetFocusWidget(pContext, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear focus before tab key failed");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_TAB, 0);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetFocusWidget(pContext) == pB), "tab should follow tab index");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_TAB, XUI_MOD_SHIFT);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetFocusWidget(pContext) == pA), "shift tab should go backward");

	iRet = xuiWidgetCreate(pContext, &pC);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pC != NULL), "C create failed");
	iRet = xuiWidgetSetFocusable(pC, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "C focusable failed");
	iRet = xuiWidgetAddChild(pA, pC);
	XUI_TEST_CHECK(iRet == XUI_OK, "add C failed");
	iRet = xuiWidgetSetFocusScope(pA, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus scope set failed");
	iRet = xuiSetFocusWidget(pContext, pC);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus C failed");
	iRet = xuiFocusNext(pContext, 1);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetFocusWidget(pContext) == pA), "focus scope traversal failed");

	iRet = xuiWidgetSetDefaultAction(pRoot, __xuiTestActionCallback, &tExt.iDefaultCount);
	XUI_TEST_CHECK(iRet == XUI_OK, "default action set failed");
	iRet = xuiWidgetSetCancelAction(pRoot, __xuiTestActionCallback, &tExt.iCancelCount);
	XUI_TEST_CHECK(iRet == XUI_OK, "cancel action set failed");
	iRet = xuiSetFocusWidget(pContext, pB);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus B before action failed");
	XUI_TEST_CHECK(xuiInputKeyDownEx(pContext, XUI_KEY_ENTER, XUI_MOD_ALT, &iResult) == XUI_OK && !iResult &&
		xuiInputKeyDownEx(pContext, XUI_KEY_ESCAPE, XUI_MOD_SUPER, &iResult) == XUI_OK && !iResult &&
		!tExt.iDefaultCount && !tExt.iCancelCount, "unbound shortcuts do not run dialog actions");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_ENTER, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "enter action key failed");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "escape action key failed");
	XUI_TEST_CHECK((tExt.iDefaultCount == 1) && (tExt.iCancelCount == 1), "default/cancel action failed");

	tImeRect = (xui_rect_t){11.0f, 12.0f, 13.0f, 14.0f};
	iRet = xuiWidgetSetImeMode(pB, XUI_IME_ENABLED);
	XUI_TEST_CHECK(iRet == XUI_OK, "IME mode set failed");
	iRet = xuiWidgetSetImeCandidateRect(pB, __xuiTestImeRectCallback, &tImeRect);
	XUI_TEST_CHECK(iRet == XUI_OK, "IME rect callback set failed");
	iRet = xuiSetFocusWidget(pContext, pB);
	XUI_TEST_CHECK(iRet == XUI_OK, "IME focus failed");
	tRect = xuiGetImeCandidateRect(pContext);
	XUI_TEST_CHECK(xuiHasImeCandidateRect(pContext) &&
	               (tRect.fX == 11.0f) && (tRect.fY == 12.0f) &&
	               (tRect.fW == 13.0f) && (tRect.fH == 14.0f), "IME rect failed");
	xuiClearEvents(pContext);
	iRet = xuiInputImeComposition(pContext, "abc", -1, 1, 2);
	XUI_TEST_CHECK(iRet == XUI_OK, "IME composition input failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_IME_COMPOSITION, pB, &tEvent) &&
	               (strcmp(tEvent.sText, "abc") == 0) &&
	               (tEvent.iCompositionStart == 1) &&
	               (tEvent.iCompositionLength == 2), "IME composition event failed");
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK,
		"queued IME composition must satisfy the direct dispatch contract");
	memset(&tComposition, 0, sizeof(tComposition));
	tComposition.iSize = sizeof(tComposition);
	tComposition.sText = "nihao";
	tComposition.iTextSize = 5;
	tComposition.bActive = 1;
	tComposition.iCursor = 3;
	tComposition.iSelectionStart = 1;
	tComposition.iSelectionEnd = 3;
	tComposition.bReplacementRange = 1;
	tComposition.iReplacementStart = 10;
	tComposition.iReplacementEnd = 16;
	iRet = xuiInputImeCompositionEx(pContext, &tComposition);
	XUI_TEST_CHECK(iRet == XUI_OK, "IME composition Ex input failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_IME_COMPOSITION, pB, &tEvent) &&
	               (strcmp(tEvent.sText, "nihao") == 0) &&
	               tEvent.bCompositionActive &&
	               (tEvent.iCompositionCursor == 3) &&
	               (tEvent.iCompositionSelectionStart == 1) &&
	               (tEvent.iCompositionSelectionEnd == 3) &&
	               tEvent.bCompositionReplacementRange &&
	               (tEvent.iCompositionReplacementStart == 10) &&
	               (tEvent.iCompositionReplacementEnd == 16), "IME composition Ex event failed");
	tComposition.sText = "";
	tComposition.iTextSize = 0;
	tComposition.iCursor = 0;
	tComposition.iSelectionStart = 0;
	tComposition.iSelectionEnd = 0;
	iRet = xuiInputImeCompositionEx(pContext, &tComposition);
	XUI_TEST_CHECK(iRet == XUI_OK, "IME empty active composition input failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_IME_COMPOSITION, pB, &tEvent) &&
	               tEvent.bCompositionActive &&
	               (tEvent.iTextSize == 0), "IME empty active composition event failed");
	tComposition.bActive = 0;
	iRet = xuiInputImeCompositionEx(pContext, &tComposition);
	XUI_TEST_CHECK(iRet == XUI_OK, "IME composition end input failed");
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_IME_COMPOSITION, pB, &tEvent) &&
	               !tEvent.bCompositionActive &&
	               (tEvent.iTextSize == 0), "IME composition end event failed");

	iRet = xuiWidgetCreate(pContext, &pOverlay);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pOverlay != NULL), "overlay create failed");
	iRet = xuiWidgetSetPreferredSize(pOverlay, (xui_vec2_t){30.0f, 30.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "overlay preferred size failed");
	iRet = xuiOverlayAttach(pContext, pB, pOverlay, XUI_LAYER_POPUP, 10);
	XUI_TEST_CHECK(iRet == XUI_OK, "overlay attach failed");
	XUI_TEST_CHECK((xuiOverlayRoot(pContext) != NULL) &&
	               (xuiOverlayTop(pContext) == pOverlay) &&
	               (xuiOverlayGetOwner(pOverlay) == pB), "overlay root/top/owner failed");
	XUI_TEST_CHECK(xuiHitTest(pContext, 5.0f, 5.0f, XUI_WIDGET_HIT_DEFAULT) == pOverlay, "overlay hit failed");
	iRet = xuiOverlayBringToFront(pOverlay);
	XUI_TEST_CHECK(iRet == XUI_OK, "overlay bring front failed");
	iRet = xuiOverlayDetach(pOverlay);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiOverlayGetOwner(pOverlay) == NULL), "overlay detach failed");
	xuiWidgetDestroy(pOverlay);
	pOverlay = NULL;

	iRet = xuiDebugWidgetInspect(pB, &tDebugInfo);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tDebugInfo.pWidget == pB) &&
	               (tDebugInfo.bDragEnabled == 1) &&
	               ((tDebugInfo.iEventMask & XUI_EVENT_MASK_COMMAND) != 0), "debug inspect failed");
	XUI_TEST_CHECK(xuiDebugWidgetInspectAt(pContext, 25.0f, 25.0f, &tDebugInfo) == pB, "debug inspect at failed");
	iRet = xuiDebugWidgetTreeDump(pContext, NULL, sDebug, (int)sizeof(sDebug));
	XUI_TEST_CHECK((iRet == XUI_OK) && (strstr(sDebug, "root") != NULL), "debug tree dump failed");
	iRet = xuiDebugLayoutSnapshot(pContext, sDebug, (int)sizeof(sDebug));
	XUI_TEST_CHECK((iRet == XUI_OK) && (strstr(sDebug, "viewport") != NULL), "debug layout snapshot failed");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_COMMAND;
	tEvent.pTarget = pB;
	iRet = xuiDebugEventTrace(pContext, &tEvent, sDebug, (int)sizeof(sDebug));
	XUI_TEST_CHECK((iRet == XUI_OK) && (strstr(sDebug, "event type=") != NULL), "debug event trace failed");

	iRet = xuiSetFocusWidget(pContext, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear focus before scrub failed");
	xuiClearEvents(pContext);
	iRet = xuiSetFocusWidget(pContext, pB);
	XUI_TEST_CHECK(iRet == XUI_OK, "set focus B before destroy failed");
	xuiWidgetDestroy(pB);
	pB = NULL;
	XUI_TEST_CHECK(__xuiTestPoll(pContext, XUI_EVENT_FOCUS, NULL, &tEvent), "destroy should scrub queued target");

cleanup:
	if ( pOverlay != NULL ) {
		xuiWidgetDestroy(pOverlay);
	}
	if ( pB != NULL ) {
		xuiWidgetDestroy(pB);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_input_test passed\n");
	return 0;
}
