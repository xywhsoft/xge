#include "xui.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr, message) do { \
	if ( !(expr) ) { \
		printf("xui_drag_drop_test failed: %s\n", message); \
		iFailed = 1; \
		goto cleanup; \
	} \
} while ( 0 )

typedef struct drag_log_t {
	xui_context pContext;
	xui_data_object pData;
	int iEnter;
	int iOver;
	int iLeave;
	int iDrop;
	int iSourceBegin;
	int iSourceEnd;
	int iSourceCancel;
	int iCaptureLost;
	uint64_t iCancelPointer;
	uint64_t iLostPointer;
	int iCancelButton;
	xui_widget pLostTo;
	uint64_t iEndPointer;
	int iEndType;
	int iEndButton;
	uint32_t iEndButtons;
	int iEndX;
	int iEndY;
	char sText[32];
} drag_log_t;

static int __sourceEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	drag_log_t* pLog = (drag_log_t*)pUser;

	if ( pEvent->iType == XUI_EVENT_DRAG_BEGIN ) {
		pLog->iSourceBegin++;
		return xuiDragBegin(pLog->pContext, pWidget, pLog->pData,
			XUI_DRAG_EFFECT_COPY | XUI_DRAG_EFFECT_MOVE,
			XUI_DRAG_EFFECT_COPY);
	}
	if ( pEvent->iType == XUI_EVENT_DRAG_END ) {
		pLog->iSourceEnd++;
		pLog->iEndPointer = pEvent->iPointerId;
		pLog->iEndType = pEvent->iPointerType;
		pLog->iEndButton = pEvent->iButton;
		pLog->iEndButtons = pEvent->iButtons;
		pLog->iEndX = pEvent->fX;
		pLog->iEndY = pEvent->fY;
	}
	if ( pEvent->iType == XUI_EVENT_DRAG_CANCEL ) {
		pLog->iSourceCancel++;
		pLog->iCancelPointer = pEvent->iPointerId;
		pLog->iCancelButton = pEvent->iButton;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_CAPTURE_LOST ) {
		pLog->iCaptureLost++;
		pLog->iLostPointer = pEvent->iPointerId;
		pLog->pLostTo = pEvent->pRelated;
	}
	return XUI_OK;
}

static int __targetEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	drag_log_t* pLog = (drag_log_t*)pUser;
	xui_drag_event_data_t* pDrag;
	size_t iSize = 0u;

	(void)pWidget;
	pDrag = (xui_drag_event_data_t*)pEvent->pData;
	if ( pDrag == NULL || pDrag->iSize < sizeof(*pDrag) ||
		pDrag->pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pEvent->iType == XUI_EVENT_DRAG_ENTER ) pLog->iEnter++;
	if ( pEvent->iType == XUI_EVENT_DRAG_OVER ) pLog->iOver++;
	if ( pEvent->iType == XUI_EVENT_DRAG_LEAVE ) {
		pLog->iLeave++;
		return XUI_OK;
	}
	if ( pEvent->iType == XUI_EVENT_DROP ) {
		pLog->iDrop++;
		if ( xuiDataObjectGet(pDrag->pData, XUI_DATA_FORMAT_TEXT_UTF8,
			pLog->sText, sizeof(pLog->sText), &iSize) != XUI_OK ) {
			return XUI_ERROR;
		}
	}
	return xuiDragAccept(pLog->pContext, XUI_DRAG_EFFECT_COPY);
}

static int __dispatch(xui_context pContext)
{
	return xuiDispatchPendingEvents(pContext);
}

enum { CANCEL_RELEASE, CANCEL_TRANSFER, CANCEL_RECAPTURE, CANCEL_CROSS_POINTER, CANCEL_HIDE_SOURCE,
	CANCEL_DESTROY_RECIPIENT };

typedef struct drag_cancel_test_t {
	drag_log_t tLog;
	xui_widget pSource;
	xui_widget pTarget;
	xui_widget pOther;
	xui_widget pExpectedCapture;
	xui_widget pFoundBefore;
	xui_widget pFoundAfter;
	uint64_t iPointer;
	int iType;
	int iMode;
} drag_cancel_test_t;

static int __reentrantLeave(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	drag_cancel_test_t* p = pUser;
	xui_context pContext = p->tLog.pContext;
	int iRet;
	if ( pEvent->iType != XUI_EVENT_DRAG_LEAVE ) return __targetEvent(pWidget, pEvent, &p->tLog);
	if ( ++p->tLog.iLeave != 1 ) return XUI_ERROR_INVALID_STATE;
	p->pFoundBefore = xuiGetPointerCaptureEx(pContext, p->iPointer, p->iType);
	if ( p->iMode == CANCEL_DESTROY_RECIPIENT ) {
		xuiWidgetDestroy(p->pTarget);
	} else {
		iRet = xuiWidgetSetVisible(p->iMode == CANCEL_HIDE_SOURCE ? p->pSource : p->pOther, 0);
		if ( iRet != XUI_OK ) return iRet;
	}
	p->pFoundAfter = xuiGetPointerCaptureEx(pContext, p->iPointer, p->iType);
	if ( p->iMode == CANCEL_RECAPTURE ) return xuiSetPointerCaptureEx(pContext, p->iPointer, p->iType, p->pSource);
	if ( p->iMode == CANCEL_CROSS_POINTER ) return xuiSetPointerCaptureEx(pContext, 202, XUI_POINTER_TYPE_TOUCH, p->pTarget);
	return XUI_OK;
}

static int __captureCancelTest(int iMode)
{
	drag_cancel_test_t t = {.iMode = iMode, .iPointer = XUI_POINTER_ID_MOUSE, .iType = XUI_POINTER_TYPE_MOUSE};
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pFinalCapture;
	const uint32_t iLeft = XUI_POINTER_BUTTON_LEFT;
	const int bTransfer = iMode == CANCEL_TRANSFER || iMode == CANCEL_DESTROY_RECIPIENT;
	int iFailed = 0;
	if ( iMode == CANCEL_TRANSFER ) { t.iPointer = 101; t.iType = XUI_POINTER_TYPE_TOUCH; }
	CHECK(xuiCreate(&pContext) == XUI_OK, "capture cancel context");
	t.tLog.pContext = pContext;
	CHECK(xuiInputViewport(pContext, 280, 120) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetCreate(pContext, &t.pSource) == XUI_OK && xuiWidgetAddChild(pRoot, t.pSource) == XUI_OK &&
		xuiWidgetCreate(pContext, &t.pTarget) == XUI_OK && xuiWidgetAddChild(pRoot, t.pTarget) == XUI_OK &&
		xuiWidgetCreate(pContext, &t.pOther) == XUI_OK && xuiWidgetAddChild(pRoot, t.pOther) == XUI_OK &&
		xuiWidgetSetRect(t.pSource, (xui_rect_t){10, 10, 60, 50}) == XUI_OK &&
		xuiWidgetSetRect(t.pTarget, (xui_rect_t){130, 10, 80, 70}) == XUI_OK &&
		xuiWidgetSetRect(t.pOther, (xui_rect_t){235, 10, 28, 30}) == XUI_OK, "capture cancel fixture");
	CHECK(xuiWidgetSetDragEnabled(t.pSource, 1) == XUI_OK && xuiWidgetSetDropEnabled(t.pTarget, 1) == XUI_OK &&
		xuiWidgetSetEventCallback(t.pSource, __sourceEvent, &t.tLog) == XUI_OK &&
		xuiWidgetSetEventCallback(t.pTarget, __reentrantLeave, &t) == XUI_OK &&
		xuiDataObjectCreateOwned(&t.tLog.pData) == XUI_OK && xuiLayout(pContext) == XUI_OK, "capture cancel handlers");
	if ( bTransfer ) t.pExpectedCapture = t.pTarget;
	CHECK(xuiInputPointerDownEx(pContext, t.iPointer, t.iType, 20, 20, iLeft, iLeft) == XUI_OK &&
		__dispatch(pContext) == XUI_OK &&
		xuiSetPointerCaptureEx(pContext, t.iPointer, t.iType, t.pSource) == XUI_OK &&
		xuiInputPointerMoveEx(pContext, t.iPointer, t.iType, 145, 25, iLeft) == XUI_OK &&
		__dispatch(pContext) == XUI_OK && t.tLog.iEnter == 1 && xuiDragIsActive(pContext), "arm captured drag");
	if ( bTransfer ) {
		CHECK(xuiSetPointerCaptureEx(pContext, t.iPointer, t.iType, t.pTarget) == XUI_OK, "transfer capture during drag");
	} else {
		CHECK(xuiReleasePointerCaptureEx(pContext, t.iPointer, t.iType, t.pSource) == XUI_OK, "release during drag");
	}
	CHECK(__dispatch(pContext) == XUI_OK && !xuiDragIsActive(pContext) && t.tLog.iLeave == 1, "one drag leave");
	pFinalCapture = iMode == CANCEL_DESTROY_RECIPIENT ? NULL : t.pExpectedCapture;
	CHECK(t.pFoundBefore == t.pExpectedCapture && t.pFoundAfter == pFinalCapture, "capture visible before and after nested subtree update");
	CHECK(xuiGetPointerCaptureEx(pContext, t.iPointer, t.iType) == (iMode == CANCEL_RECAPTURE ? t.pSource : pFinalCapture),
		"nested change wins without reviving the old capture");
	CHECK(iMode != CANCEL_CROSS_POINTER || xuiGetPointerCaptureEx(pContext, 202, XUI_POINTER_TYPE_TOUCH) == t.pTarget,
		"other pointer's capture is independent");
	CHECK(t.tLog.iSourceCancel == 1 && t.tLog.iCancelPointer == t.iPointer && t.tLog.iCancelButton == (int)iLeft &&
		t.tLog.iCaptureLost == 1 && t.tLog.iLostPointer == t.iPointer && t.tLog.pLostTo == pFinalCapture,
		"cancel and capture-lost retain the original pointer and are delivered once");
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( t.tLog.pData != NULL ) xuiDataObjectRelease(t.tLog.pData);
	printf("capture cancel mode %d: %s\n", iMode, iFailed ? "FAIL" : "PASS");
	return iFailed;
}

enum { DROP_RELOAD, DROP_OTHER_POINTER, DROP_RESTART, DROP_RESTART_TOUCH, DROP_RETRY };

typedef struct drag_drop_reentry_t {
	drag_log_t tLog;
	xui_widget pSubtree;
	xui_widget pSeenActive;
	int iMode;
	int iCalls;
} drag_drop_reentry_t;

static int __reentrantDrop(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	drag_drop_reentry_t* p = pUser;
	xui_context pContext = p->tLog.pContext;
	int iRet;
	if ( pEvent->iType == XUI_EVENT_DRAG_LEAVE ) return XUI_OK;
	iRet = xuiDragAccept(pContext, XUI_DRAG_EFFECT_COPY);
	if ( iRet != XUI_OK || pEvent->iType != XUI_EVENT_DROP || ++p->iCalls != 1 ) return iRet;
	p->pSeenActive = xuiGetActiveWidget(pContext);
	if ( p->iMode == DROP_RETRY ) return XUI_ERROR_BUSY;
	if ( p->iMode == DROP_RELOAD ) return xuiWidgetSetVisible(p->pSubtree, 0);
	if ( p->iMode == DROP_OTHER_POINTER ) {
		iRet = xuiInputPointerMoveEx(pContext, 202, XUI_POINTER_TYPE_TOUCH, 210, 64, 0);
		if ( iRet != XUI_OK ) return iRet;
		return xuiSetPointerCaptureEx(pContext, 202, XUI_POINTER_TYPE_TOUCH, pWidget);
	}
	return xuiInputPointerDownEx(pContext, pEvent->iPointerId, pEvent->iPointerType, 25, 35,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
}

static int __dropReentryTest(int iMode)
{
	drag_drop_reentry_t t = {.iMode = iMode};
	xui_context pContext = NULL;
	xui_widget pRoot, pSource, pTarget;
	const int iType = iMode == DROP_RESTART_TOUCH ? XUI_POINTER_TYPE_TOUCH : XUI_POINTER_TYPE_MOUSE;
	const uint64_t iPointer = iMode == DROP_RESTART_TOUCH ? 101 : XUI_POINTER_ID_MOUSE;
	int iFailed = 0;
	const uint32_t iLeft = XUI_POINTER_BUTTON_LEFT;
	CHECK(xuiCreate(&pContext) == XUI_OK, "reentrant drop context");
	t.tLog.pContext = pContext;
	CHECK(xuiInputViewport(pContext, 260, 140) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetCreate(pContext, &pSource) == XUI_OK && xuiWidgetAddChild(pRoot, pSource) == XUI_OK &&
		xuiWidgetCreate(pContext, &pTarget) == XUI_OK && xuiWidgetAddChild(pRoot, pTarget) == XUI_OK &&
		xuiWidgetCreate(pContext, &t.pSubtree) == XUI_OK && xuiWidgetAddChild(pRoot, t.pSubtree) == XUI_OK &&
		xuiWidgetSetRect(pSource, (xui_rect_t){10, 10, 60, 50}) == XUI_OK &&
		xuiWidgetSetRect(pTarget, (xui_rect_t){125, 10, 100, 90}) == XUI_OK &&
		xuiWidgetSetRect(t.pSubtree, (xui_rect_t){230, 105, 20, 20}) == XUI_OK,
		"reentrant drop fixture");
	CHECK(xuiWidgetSetDragEnabled(pSource, 1) == XUI_OK && xuiWidgetSetDropEnabled(pTarget, 1) == XUI_OK &&
		xuiWidgetSetEventCallback(pSource, __sourceEvent, &t.tLog) == XUI_OK &&
		xuiWidgetSetEventCallback(pTarget, __reentrantDrop, &t) == XUI_OK &&
		xuiDataObjectCreateOwned(&t.tLog.pData) == XUI_OK && xuiLayout(pContext) == XUI_OK, "reentrant drop handlers");
	CHECK(xuiInputPointerDownEx(pContext, iPointer, iType, 20, 20, iLeft, iLeft) == XUI_OK && __dispatch(pContext) == XUI_OK &&
		xuiInputPointerMoveEx(pContext, iPointer, iType, 145, 25, iLeft) == XUI_OK && __dispatch(pContext) == XUI_OK &&
		xuiDragIsActive(pContext), "start reentrant drop");
	if ( iMode == DROP_RETRY ) {
		CHECK(xuiInputPointerUpEx(pContext, iPointer, iType, 162, 58, iLeft, 0) == XUI_ERROR_BUSY &&
			xuiDragIsActive(pContext) && t.tLog.iSourceEnd == 0, "failed drop keeps its session retryable");
	}
	CHECK(xuiInputPointerUpEx(pContext, iPointer, iType, 162, 58, iLeft, 0) == XUI_OK && __dispatch(pContext) == XUI_OK &&
		t.iCalls == (iMode == DROP_RETRY ? 2 : 1) && !xuiDragIsActive(pContext), "one completed drop");
	printf("drop snapshot mode %d: active=%d end=(%llu,%d,%u,%d,%d) next-press=%d\n", iMode,
		t.pSeenActive != NULL, (unsigned long long)t.tLog.iEndPointer, t.tLog.iEndButton,
		(unsigned)t.tLog.iEndButtons, t.tLog.iEndX, t.tLog.iEndY, xuiGetActiveWidget(pContext) == pSource);
	CHECK(t.pSeenActive == NULL, "drop callback sees the old press retired");
	CHECK(t.tLog.iSourceEnd == 1 && t.tLog.iSourceCancel == 0 &&
		t.tLog.iEndPointer == iPointer && t.tLog.iEndType == iType && t.tLog.iEndButton == (int)iLeft &&
		t.tLog.iEndButtons == 0 && t.tLog.iEndX == 162 && t.tLog.iEndY == 58,
		"drag end retains the actual release coordinates, buttons and pointer");
	if ( iMode == DROP_OTHER_POINTER ) {
		CHECK(xuiGetPointerCaptureEx(pContext, 202, XUI_POINTER_TYPE_TOUCH) == pTarget,
			"other pointer capture is preserved after drop");
	} else if ( iMode == DROP_RESTART || iMode == DROP_RESTART_TOUCH ) {
		CHECK(xuiGetActiveWidget(pContext) == pSource && xuiGetHoverWidget(pContext) == pSource &&
			xuiInputPointerMoveEx(pContext, iPointer, iType, 150, 55, iLeft) == XUI_OK && __dispatch(pContext) == XUI_OK &&
			t.tLog.iSourceBegin == 2 && xuiDragIsActive(pContext), "nested press can start the next drag");
	}
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( t.tLog.pData != NULL ) xuiDataObjectRelease(t.tLog.pData);
	printf("drop reentry mode %d: %s\n", iMode, iFailed ? "FAIL" : "PASS");
	return iFailed;
}

int main(void)
{
	drag_log_t tLog;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pSource = NULL;
	xui_widget pTarget = NULL;
	xui_data_object pExternal = NULL;
	uint32_t iEffect = 0u;
	const char sPayload[] = "drag payload";
	int iFailed = 0;
	int iRet;

	memset(&tLog, 0, sizeof(tLog));
	CHECK(xuiCreate(&pContext) == XUI_OK, "create context");
	tLog.pContext = pContext;
	CHECK(xuiInputViewport(pContext, 240, 120) == XUI_OK, "viewport");
	CHECK(xuiWidgetCreate(pContext, &pRoot) == XUI_OK, "create root");
	CHECK(xuiWidgetCreate(pContext, &pSource) == XUI_OK, "create source");
	CHECK(xuiWidgetCreate(pContext, &pTarget) == XUI_OK, "create target");
	CHECK(xuiSetRootWidget(pContext, pRoot) == XUI_OK, "set root");
	CHECK(xuiWidgetSetRect(pSource, (xui_rect_t){10, 10, 60, 50}) == XUI_OK,
		"source rect");
	CHECK(xuiWidgetSetRect(pTarget, (xui_rect_t){130, 10, 80, 70}) == XUI_OK,
		"target rect");
	CHECK(xuiWidgetAddChild(pRoot, pSource) == XUI_OK, "add source");
	CHECK(xuiWidgetAddChild(pRoot, pTarget) == XUI_OK, "add target");
	CHECK(xuiWidgetSetDragEnabled(pSource, 1) == XUI_OK, "enable drag");
	CHECK(xuiWidgetSetDropEnabled(pTarget, 1) == XUI_OK, "enable drop");
	CHECK(xuiWidgetSetEventCallback(pSource, __sourceEvent, &tLog) == XUI_OK,
		"source handler");
	CHECK(xuiWidgetSetEventCallback(pTarget, __targetEvent, &tLog) == XUI_OK,
		"target handler");
	CHECK(xuiDataObjectCreateOwned(&tLog.pData) == XUI_OK, "create data");
	CHECK(xuiDataObjectSet(tLog.pData, XUI_DATA_FORMAT_TEXT_UTF8,
		sPayload, sizeof(sPayload)) == XUI_OK, "set data");
	xuiClearEvents(pContext);

	CHECK(xuiInputPointerDown(pContext, 20, 20, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK,
		"pointer down");
	CHECK(__dispatch(pContext) == XUI_OK, "dispatch down");
	CHECK(xuiInputPointerMove(pContext, 145, 25, XUI_POINTER_BUTTON_LEFT) == XUI_OK,
		"drag move begin");
	CHECK(__dispatch(pContext) == XUI_OK, "dispatch drag begin");
	CHECK(tLog.iSourceBegin == 1 && tLog.iEnter == 1,
		"source begin and target enter");
	CHECK(xuiInputPointerMove(pContext, 160, 30, XUI_POINTER_BUTTON_LEFT) == XUI_OK,
		"drag over");
	CHECK(__dispatch(pContext) == XUI_OK, "dispatch over");
	CHECK(tLog.iOver >= 1, "target over");
	CHECK(xuiInputPointerUp(pContext, 160, 30, XUI_POINTER_BUTTON_LEFT,
		XUI_POINTER_BUTTON_LEFT) == XUI_OK, "pointer up");
	CHECK(__dispatch(pContext) == XUI_OK, "dispatch drop");
	CHECK(tLog.iDrop == 1 && tLog.iSourceEnd == 1, "drop and source end");
	CHECK(strcmp(tLog.sText, sPayload) == 0, "drop payload");
	CHECK(xuiDragGetEffect(pContext) == XUI_DRAG_EFFECT_COPY, "drop effect");
	CHECK(!xuiDragIsActive(pContext), "drag ended");

	CHECK(xuiDataObjectCreateOwned(&pExternal) == XUI_OK, "external data");
	CHECK(xuiDataObjectSet(pExternal, XUI_DATA_FORMAT_TEXT_UTF8,
		sPayload, sizeof(sPayload)) == XUI_OK, "external payload");
	iRet = xuiDragExternalEvent(pContext, XUI_DRAG_EXTERNAL_ENTER,
		150, 30, 0u, pExternal, XUI_DRAG_EFFECT_COPY,
		XUI_DRAG_EFFECT_COPY, &iEffect);
	CHECK(iRet == XUI_OK && iEffect == XUI_DRAG_EFFECT_COPY,
		"external enter acceptance");
	iRet = xuiDragExternalEvent(pContext, XUI_DRAG_EXTERNAL_DROP,
		150, 30, 0u, NULL, 0u, 0u, &iEffect);
	CHECK(iRet == XUI_OK && iEffect == XUI_DRAG_EFFECT_COPY,
		"external drop acceptance");
	CHECK(tLog.iDrop == 2, "external drop delivered");

cleanup:
	if ( pExternal != NULL ) xuiDataObjectRelease(pExternal);
	if ( tLog.pData != NULL ) xuiDataObjectRelease(tLog.pData);
	if ( pContext != NULL ) xuiDestroy(pContext);
	for ( int i = CANCEL_RELEASE; i <= CANCEL_DESTROY_RECIPIENT; ++i ) iFailed |= __captureCancelTest(i);
	for ( int i = DROP_RELOAD; i <= DROP_RETRY; ++i ) iFailed |= __dropReentryTest(i);
	if ( !iFailed ) printf("xui_drag_drop_test passed\n");
	return iFailed ? 1 : 0;
}
