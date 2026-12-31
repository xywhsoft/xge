#include "xui_config.h"
#if XUI_ENABLE_SLIDER
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_slider_common.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <stdio.h>

typedef struct xui_slider_geometry_t {
	xui_slider_common_rect_t tTrack;
	xui_slider_common_rect_t tFill;
	xui_slider_common_rect_t tKnob;
} xui_slider_geometry_t;

typedef struct xui_slider_data_t {
	xui_slider_change_proc onChange;
	void* pChangeUser;
	float fMin;
	float fMax;
	float fValue;
	float fStep;
	float fPageStep;
	float fTrackSize;
	float fKnobSize;
	float fTrackRadius;
	xui_slider_colors_t tColors;
	int iOrientation;
	int bPointerActive;
	uint64_t iActivePointerId;
	int iActivePointerType;
	float fDragOffset;
	int bHasDragPoint;
	int iDragPoint;
	int iChangeCount;
} xui_slider_data_t;

/* The enclosing native input/accessibility operation protects all control
 * storage through the full callback return tail. The typed slot is unchanged. */
static void __xuiSliderInvokeOwnedChange(xui_widget widget,xui_slider_data_t* data,xui_slider_change_proc callback,void* user,float value)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings){callback(widget,value,user);return;}
    xui_callback_snapshot_t snapshot={0};
    if(xuiInternalCallbackSnapshotBeginReported(widget,&data->onChange,&user,&snapshot)!=XUI_OK)return;
    callback(widget,value,user);
    (void)xuiInternalCallbackSnapshotEnd(&snapshot,XUI_OK);
}


static int __xuiSliderOrientationValid(int iOrientation);

static int __xuiSliderDescValid(const xui_slider_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) return 0;
	if ( !isfinite(pDesc->fMin) || !isfinite(pDesc->fMax) || !isfinite(pDesc->fValue) ) return 0;
	if ( !isfinite(pDesc->fStep) || pDesc->fStep < 0.0f ||
	     !isfinite(pDesc->fPageStep) || pDesc->fPageStep < 0.0f ) return 0;
	if ( !xuiSliderCommonMetricValid(pDesc->fTrackSize, 0.0f) ||
	     !xuiSliderCommonMetricValid(pDesc->fKnobSize, 0.0f) ||
	     (!xuiInternalRadiusValid(pDesc->fTrackRadius) || !xuiSliderCommonMetricValid(pDesc->fTrackRadius, XUI_RADIUS_CAPSULE)) ) return 0;
	return __xuiSliderOrientationValid(pDesc->iOrientation);
}

static int __xuiSliderOrientationValid(int iOrientation)
{
	return (iOrientation == XUI_ORIENTATION_HORIZONTAL) || (iOrientation == XUI_ORIENTATION_VERTICAL);
}

static float __xuiSliderRateFromData(const xui_slider_data_t* pData)
{
	return pData != NULL ?
		xuiSliderCommonRate(pData->fMin, pData->fMax, pData->fValue) : 0.0f;
}

static float __xuiSliderSmallStep(const xui_slider_data_t* pData)
{
	return pData != NULL ? xuiSliderCommonStep(pData->fMin, pData->fMax,
		pData->fStep, 0.01) : 1.0f;
}

static float __xuiSliderPageStep(const xui_slider_data_t* pData)
{
	return pData != NULL ? xuiSliderCommonStep(pData->fMin, pData->fMax,
		pData->fPageStep, 0.10) : 1.0f;
}

static float __xuiSliderValueWithDelta(const xui_slider_data_t* pData, double fDelta)
{
	if ( pData == NULL ) return 0.0f;
	return xuiSliderCommonStepValue(pData->fValue, pData->fMin,
		pData->fMax, fDelta);
}

static XUI_NOINLINE xui_slider_data_t* __xuiSliderGetData(xui_widget pWidget)
{
	return xuiInternalWidgetDataAs(pWidget, "slider");
}

static int __xuiSliderDataAlive(xui_widget pWidget, const xui_slider_data_t* pData)
{
	xui_context pContext;

	if ( (pData == NULL) || (__xuiSliderGetData(pWidget) != pData) ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext);
}

static int __xuiSliderCanInteract(xui_widget pWidget)
{
	return xuiWidgetGetEffectiveEnabled(pWidget) &&
	       xuiWidgetGetEffectiveVisible(pWidget);
}

static void __xuiSliderIncrementCounter(int* pValue)
{
	if ( (pValue != NULL) && (*pValue < INT_MAX) ) {
		(*pValue)++;
	}
}

static int __xuiSliderPointerMatches(const xui_slider_data_t* pData,
	const xui_event_t* pEvent)
{
	return pData != NULL && pEvent != NULL && pData->bPointerActive &&
	       pData->iActivePointerId == pEvent->iPointerId &&
	       pData->iActivePointerType == pEvent->iPointerType;
}

static inline xui_slider_metrics_t __xuiSliderMetrics(xui_widget pWidget, const xui_slider_data_t* pData)
{
	return xuiSliderCommonMetrics(pWidget, false, pData->fTrackSize, pData->fKnobSize);
}

static uint32_t __xuiSliderBaseState(xui_widget pWidget, const xui_slider_data_t* pData)
{
	uint32_t iState;

	iState = xuiWidgetGetInputState(pWidget);
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		iState |= XUI_WIDGET_STATE_DISABLED;
	}
	if ( (iState & XUI_WIDGET_STATE_DISABLED) != 0 ) {
		return XUI_WIDGET_STATE_DISABLED;
	}
	iState &= (XUI_WIDGET_STATE_HOVER | XUI_WIDGET_STATE_FOCUS);
	if ( (pData != NULL) && pData->bPointerActive ) {
		iState |= XUI_WIDGET_STATE_ACTIVE;
	}
	return iState;
}

static uint32_t __xuiSliderStateId(xui_widget pWidget, const xui_slider_data_t* pData)
{
	uint32_t iState;

	iState = __xuiSliderBaseState(pWidget, pData);
	if ( (iState & XUI_WIDGET_STATE_DISABLED) != 0 ) {
		return XUI_WIDGET_STATE_DISABLED;
	}
	if ( (iState & XUI_WIDGET_STATE_ACTIVE) != 0 ) {
		return XUI_WIDGET_STATE_ACTIVE;
	}
	if ( (iState & XUI_WIDGET_STATE_HOVER) != 0 ) {
		return XUI_WIDGET_STATE_HOVER;
	}
	if ( (iState & XUI_WIDGET_STATE_FOCUS) != 0 ) {
		return XUI_WIDGET_STATE_FOCUS;
	}
	return 0;
}

static int __xuiSliderSyncState(xui_widget pWidget, xui_slider_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiWidgetSetStateId(pWidget, __xuiSliderStateId(pWidget, pData));
}

static void __xuiSliderComputeGeometry(xui_widget pWidget,
	const xui_slider_data_t* pData, xui_slider_geometry_t* pGeometry)
{
	xui_rect_t tContent = xuiWidgetGetContentRect(pWidget);
	xui_slider_metrics_t sizes = __xuiSliderMetrics(pWidget, pData);
	int iOrientation = pData->iOrientation;
	xui_slider_common_rect_t tTrack = xuiSliderCommonTrackRect(tContent,
		sizes.fTrackSize, sizes.fKnobSize, iOrientation);
	pGeometry->tTrack = tTrack;
	pGeometry->tFill = tTrack;
	float fRate = __xuiSliderRateFromData(pData);
	if ( iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		pGeometry->tFill.fW *= fRate;
	} else {
		pGeometry->tFill.fH *= fRate;
		pGeometry->tFill.fY = tTrack.fY + tTrack.fH - pGeometry->tFill.fH;
	}
	pGeometry->tKnob = xuiSliderCommonKnobRect(tContent, tTrack, sizes.fKnobSize, iOrientation, fRate);
}

static int __xuiSliderSetValueInternal(xui_widget pWidget, xui_slider_data_t* pData, float fValue, int bNotify)
{
	xui_slider_change_proc onChange;
	void* pChangeUser;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || !isfinite(fValue) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fValue = xuiSliderCommonClamp(fValue, pData->fMin, pData->fMax);
	if ( pData->fValue == fValue ) {
		return XUI_OK;
	}
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fValue = fValue;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	__xuiSliderIncrementCounter(&pData->iChangeCount);
	onChange = pData->onChange;
	pChangeUser = pData->pChangeUser;
	if ( bNotify && (onChange != NULL) ) {
		__xuiSliderInvokeOwnedChange(pWidget,pData,onChange,pChangeUser,fValue);
	}
	return XUI_OK;
}

static int __xuiSliderDragValue(xui_widget pWidget, xui_slider_data_t* pData,
	const xui_event_t* pEvent, float* pValue)
{
	int iPoint = pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ? pEvent->fX : pEvent->fY;
	/* Reproject only axis motion; rounded knob geometry cannot recover the exact value. */
	if ( pData->bHasDragPoint && pData->iDragPoint == iPoint ) return 0;
	pData->bHasDragPoint = 1;
	pData->iDragPoint = iPoint;
	*pValue = xuiSliderCommonDragValue(pWidget, pEvent, __xuiSliderMetrics(pWidget, pData),
		pData->iOrientation, pData->fDragOffset, pData->fValue, pData->fMin, pData->fMax);
	return 1;
}

static int __xuiSliderGrabOffset(xui_widget pWidget,
	const xui_slider_data_t* pData, const xui_event_t* pEvent, float* pOffset)
{
	xui_slider_geometry_t tGeometry;
	xui_rect_t tWorld;
	float fLocalX;
	float fLocalY;

	__xuiSliderComputeGeometry(pWidget, pData, &tGeometry);
	tWorld = xuiWidgetGetWorldRect(pWidget);
	fLocalX = (float)((double)pEvent->fX - tWorld.fX);
	fLocalY = (float)((double)pEvent->fY - tWorld.fY);
	*pOffset = 0.0f;
	if ( !xuiSliderCommonRectContains(xuiSliderCommonOutputRect(tGeometry.tKnob), fLocalX, fLocalY) ) return 0;
	*pOffset = pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ?
		fLocalX - (tGeometry.tKnob.fX + tGeometry.tKnob.fW * 0.5f) :
		fLocalY - (tGeometry.tKnob.fY + tGeometry.tKnob.fH * 0.5f);
	return 1;
}

static int __xuiSliderCancelDrag(xui_widget pWidget, xui_slider_data_t* pData)
{
	xui_context pContext;
	uint64_t iPointerId;
	int iPointerType;
	int bPointerActive;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	iPointerId = pData->iActivePointerId;
	iPointerType = pData->iActivePointerType;
	bPointerActive = pData->bPointerActive;
	pData->bPointerActive = 0;
	pData->iActivePointerId = 0;
	pData->iActivePointerType = XUI_POINTER_TYPE_MOUSE;
	pData->fDragOffset = 0.0f;
	pData->bHasDragPoint = 0;
	iRet = __xuiSliderSyncState(pWidget, pData);
	if ( bPointerActive && xuiInternalContextIsValid(pContext) &&
	     xuiGetPointerCaptureEx(pContext, iPointerId, iPointerType) == pWidget ) {
		int iRelease = xuiReleasePointerCaptureEx(pContext, iPointerId, iPointerType, pWidget);
		if ( iRet == XUI_OK ) iRet = iRelease;
	}
	return iRet;
}

static int __xuiSliderPointerDown(xui_widget pWidget, xui_slider_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	float fDragOffset;
	float fValue;
	int bKnobHit;
	int iRet;

	if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) {
		return XUI_OK;
	}
	if ( !__xuiSliderCanInteract(pWidget) ||
	     !xuiSliderCommonPointerInside(pWidget, pEvent) ) {
		return XUI_OK;
	}
	if ( pData->bPointerActive ) {
		return __xuiSliderPointerMatches(pData, pEvent) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
	}
	pContext = xuiWidgetGetContext(pWidget);
	iRet = xuiSetFocusWidget(pContext, pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiSliderDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
	if ( !__xuiSliderCanInteract(pWidget) ) {
		return XUI_EVENT_DISPATCH_STOP;
	}
	bKnobHit = __xuiSliderGrabOffset(pWidget, pData, pEvent, &fDragOffset);
	iRet = xuiSetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType, pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiSliderDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
	pData->bPointerActive = 1;
	pData->iActivePointerId = pEvent->iPointerId;
	pData->iActivePointerType = pEvent->iPointerType;
	pData->fDragOffset = fDragOffset;
	pData->bHasDragPoint = bKnobHit;
	pData->iDragPoint = pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ? pEvent->fX : pEvent->fY;
	if ( !__xuiSliderCanInteract(pWidget) ) {
		__xuiSliderCancelDrag(pWidget, pData);
		return XUI_EVENT_DISPATCH_STOP;
	}
	iRet = __xuiSliderSyncState(pWidget, pData);
	if ( iRet != XUI_OK ) {
		__xuiSliderCancelDrag(pWidget, pData);
		return iRet;
	}
	if ( !__xuiSliderDragValue(pWidget, pData, pEvent, &fValue) ) return XUI_EVENT_DISPATCH_STOP;
	iRet = __xuiSliderSetValueInternal(pWidget, pData, fValue, 1);
	if ( iRet != XUI_OK ) {
		__xuiSliderCancelDrag(pWidget, pData);
		return iRet;
	}
	if ( !__xuiSliderDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
	if ( !__xuiSliderCanInteract(pWidget) ) {
		__xuiSliderCancelDrag(pWidget, pData);
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiSliderPointerMove(xui_widget pWidget, xui_slider_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	float fValue;
	int iRet;

	if ( pData->bPointerActive && !__xuiSliderPointerMatches(pData, pEvent) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->bPointerActive &&
	     (xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) == pWidget) ) {
		if ( pEvent->iPointerType == XUI_POINTER_TYPE_MOUSE &&
		     (pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) == 0u ) {
			iRet = __xuiSliderCancelDrag(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( !__xuiSliderCanInteract(pWidget) ) {
			__xuiSliderCancelDrag(pWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( !__xuiSliderDragValue(pWidget, pData, pEvent, &fValue) ) return XUI_EVENT_DISPATCH_STOP;
		iRet = __xuiSliderSetValueInternal(pWidget, pData, fValue, 1);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiSliderDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		if ( !__xuiSliderCanInteract(pWidget) ) {
			__xuiSliderCancelDrag(pWidget, pData);
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	return __xuiSliderSyncState(pWidget, pData);
}

static int __xuiSliderPointerUp(xui_widget pWidget, xui_slider_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	float fValue;
	int bCommit;
	int iRet;

	if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) {
		return XUI_OK;
	}
	if ( !__xuiSliderPointerMatches(pData, pEvent) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	bCommit = xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) == pWidget &&
		__xuiSliderCanInteract(pWidget) && __xuiSliderDragValue(pWidget, pData, pEvent, &fValue);
	/* The callback may destroy the widget or start a new gesture. */
	iRet = __xuiSliderCancelDrag(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( bCommit ) {
		iRet = __xuiSliderSetValueInternal(pWidget, pData, fValue, 1);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiSliderWheel(xui_widget pWidget, xui_slider_data_t* pData, const xui_event_t* pEvent)
{
	float fDelta;
	int iRet;

	if ( !__xuiSliderCanInteract(pWidget) ) {
		return XUI_OK;
	}
	fDelta = (xuiSliderCommonAbs(pEvent->fWheelY) >= xuiSliderCommonAbs(pEvent->fWheelX)) ? pEvent->fWheelY : pEvent->fWheelX;
	if ( !isfinite(fDelta) || fDelta == 0.0f ) {
		return XUI_OK;
	}
	iRet = __xuiSliderSetValueInternal(pWidget, pData,
		__xuiSliderValueWithDelta(pData,
			(double)fDelta * (double)__xuiSliderSmallStep(pData)), 1);
	if ( iRet != XUI_OK ) return iRet;
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiSliderKeyDown(xui_widget pWidget, xui_slider_data_t* pData, const xui_event_t* pEvent)
{
	float fValue = pData->fValue;
	int iRet;

	if ( !__xuiSliderCanInteract(pWidget) ) {
		return XUI_OK;
	}
	if ( pEvent->iKey == XUI_KEY_ESCAPE ) {
		if ( !pData->bPointerActive ) return XUI_OK;
		iRet = __xuiSliderCancelDrag(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( !xuiSliderCommonKeyValue(pEvent->iKey, pData->fMin, pData->fMax,
	     pData->fStep, pData->fPageStep, &fValue) ) return XUI_OK;
	iRet = __xuiSliderSetValueInternal(pWidget, pData, fValue, 1);
	if ( iRet != XUI_OK ) return iRet;
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiSliderEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_slider_data_t* pData;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiSliderGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_LEAVE:
		return pEvent->pTarget == pWidget ? __xuiSliderSyncState(pWidget, pData) : XUI_OK;
	case XUI_EVENT_POINTER_MOVE:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		return __xuiSliderPointerMove(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_DOWN:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		return __xuiSliderPointerDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_UP:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		return __xuiSliderPointerUp(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_CLICK:
		if ( (pEvent->pTarget == pWidget) && (pEvent->iButton == XUI_POINTER_BUTTON_LEFT) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_WHEEL:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		return __xuiSliderWheel(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( pEvent->pTarget == pWidget && __xuiSliderPointerMatches(pData, pEvent) &&
		     xuiGetPointerCaptureEx(xuiWidgetGetContext(pWidget), pEvent->iPointerId, pEvent->iPointerType) != pWidget ) {
			return __xuiSliderCancelDrag(pWidget, pData);
		}
		return XUI_OK;
	case XUI_EVENT_FOCUS:
		return pEvent->pTarget == pWidget ? __xuiSliderSyncState(pWidget, pData) : XUI_OK;
	case XUI_EVENT_BLUR:
		return pEvent->pTarget == pWidget ? __xuiSliderCancelDrag(pWidget, pData) : XUI_OK;
	case XUI_EVENT_KEY_DOWN:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		return __xuiSliderKeyDown(pWidget, pData, pEvent);
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( !__xuiSliderCanInteract(pWidget) ) {
			__xuiSliderCancelDrag(pWidget, pData);
		}
		iRet = __xuiSliderSyncState(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiSliderDrawCircleFill(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	float fRadius;

	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (xuiSliderCommonColorAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	fRadius = xuiSliderCommonMin(tRect.fW, tRect.fH) * 0.5f;
	return xuiInternalDrawCircleFill(pDraw, tRect.fX + tRect.fW * 0.5f, tRect.fY + tRect.fH * 0.5f, fRadius, iColor);
}

static int __xuiSliderDrawCircleStroke(xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	float fRadius;

	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (fWidth <= 0.0f) || (xuiSliderCommonColorAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	fRadius = xuiSliderCommonMin(tRect.fW, tRect.fH) * 0.5f - fWidth * 0.5f;
	if ( fRadius <= 0.0f ) {
		return XUI_OK;
	}
	return xuiInternalDrawCircleStroke(pDraw, tRect.fX + tRect.fW * 0.5f, tRect.fY + tRect.fH * 0.5f, fRadius, fWidth, iColor);
}

static int __xuiSliderCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_slider_data_t* pData;
	xui_slider_geometry_t tGeometry;
	xui_rect_t tContent;
	xui_rect_t tFocus;
	xui_rect_t tTrack;
	xui_rect_t tFill;
	xui_rect_t tKnob;
	float fTrackRadius;
	int iRet;

	(void)pUser;
	pData = __xuiSliderGetData(pWidget);
	if ( (pData == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiSliderComputeGeometry(pWidget, pData, &tGeometry);
	tTrack = xuiSliderCommonOutputRect(tGeometry.tTrack);
	tFill = xuiSliderCommonOutputRect(tGeometry.tFill);
	tKnob = xuiSliderCommonOutputRect(tGeometry.tKnob);
	tContent = xuiWidgetGetContentRect(pWidget);
	xui_slider_paint_t paint = xuiSliderCommonPaint(pWidget, false, &pData->tColors, iStateId);
	fTrackRadius = xuiInternalStyleRadius(pWidget, "slider.track.radius", pData->fTrackRadius);
	iRet = xuiInternalDrawBox(pDraw, tTrack, fTrackRadius, paint.iTrack, 0, 0);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalFillBoxPart(pDraw, tTrack, tFill, fTrackRadius, paint.iFill);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiSliderDrawCircleFill(pDraw, tKnob, paint.iKnob);
	if ( iRet == XUI_OK ) {
		iRet = __xuiSliderDrawCircleStroke(pDraw, tKnob, 1.0f, paint.iBorder);
	}
	if ( iRet != XUI_OK ) return iRet;
	if ( ((iStateId & XUI_WIDGET_STATE_FOCUS) != 0) && ((iStateId & XUI_WIDGET_STATE_DISABLED) == 0) ) {
		tFocus = xuiInternalInsetRect(tContent, 1.0f);
		iRet = xuiSliderCommonDrawRectStroke(pDraw, tFocus, 1.5f, paint.iFocus);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiSliderContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	(void)pUser;
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	if ( !pData || !pSize ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiSliderCommonMeasure(__xuiSliderMetrics(pWidget, pData), pData->iOrientation, tConstraint, pSize);
}

static void __xuiSliderDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_CLIP;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiSliderDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiSliderInitCacheStates(xui_widget pWidget)
{
	static const uint32_t arrState[] = {
		0,
		XUI_WIDGET_STATE_HOVER,
		XUI_WIDGET_STATE_ACTIVE,
		XUI_WIDGET_STATE_FOCUS,
		XUI_WIDGET_STATE_DISABLED
	};
	int i;
	int iRet;

	iRet = xuiWidgetSetCacheStateCount(pWidget, (int)(sizeof(arrState) / sizeof(arrState[0])));
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < (int)(sizeof(arrState) / sizeof(arrState[0])); i++ ) {
		iRet = xuiWidgetSetCacheStateId(pWidget, i, 0x79000000u + (uint32_t)i);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 0; i < (int)(sizeof(arrState) / sizeof(arrState[0])); i++ ) {
		iRet = xuiWidgetSetCacheStateId(pWidget, i, arrState[i]);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiSliderInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_slider_data_t* pData;
	const xui_slider_desc_t* pDesc;
	float fMin;
	float fMax;
	uint32_t iFill;
	int iRet;

	(void)pUser;
	pData = (xui_slider_data_t*)pTypeData;
	pDesc = (const xui_slider_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiSliderDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pData, 0, sizeof(*pData));
	pData->iActivePointerType = XUI_POINTER_TYPE_MOUSE;
	fMin = (pDesc != NULL) ? pDesc->fMin : 0.0f;
	fMax = (pDesc != NULL) ? pDesc->fMax : 1.0f;
	if ( (pDesc == NULL) || (fMin == 0.0f && fMax == 0.0f) ) {
		fMax = 1.0f;
	}
	xuiSliderCommonNormalizeRange(&fMin, &fMax);
	iFill = (pDesc != NULL && pDesc->iFillColor != 0) ? pDesc->iFillColor : XUI_COLOR_RGBA(47, 128, 237, 255);
	pData->fMin = fMin;
	pData->fMax = fMax;
	pData->fValue = xuiSliderCommonClamp((pDesc != NULL) ? pDesc->fValue : fMin, fMin, fMax);
	pData->fStep = (pDesc != NULL && pDesc->fStep > 0.0f) ? pDesc->fStep : 0.0f;
	pData->fPageStep = (pDesc != NULL && pDesc->fPageStep > 0.0f) ? pDesc->fPageStep : 0.0f;
	pData->fTrackSize = (pDesc != NULL && pDesc->fTrackSize > 0.0f) ? pDesc->fTrackSize : 4.0f;
	pData->fKnobSize = (pDesc != NULL && pDesc->fKnobSize > 0.0f) ? pDesc->fKnobSize : 14.0f;
	pData->fTrackRadius = pDesc != NULL ? pDesc->fTrackRadius : 0.0f;
	pData->tColors.iTrackColor = (pDesc != NULL && pDesc->iTrackColor != 0) ? pDesc->iTrackColor : XUI_COLOR_RGBA(218, 230, 242, 255);
	pData->tColors.iFillColor = iFill;
	pData->tColors.iFillHoverColor = xuiSliderCommonLighten(iFill, 12);
	pData->tColors.iFillActiveColor = xuiSliderCommonLighten(iFill, -18);
	pData->tColors.iKnobColor = (pDesc != NULL && pDesc->iKnobColor != 0) ? pDesc->iKnobColor : XUI_COLOR_RGBA(255, 255, 255, 255);
	pData->tColors.iKnobBorderColor = (pDesc != NULL && pDesc->iKnobBorderColor != 0) ? pDesc->iKnobBorderColor : XUI_COLOR_RGBA(146, 169, 196, 255);
	pData->tColors.iFocusColor = (pDesc != NULL && pDesc->iFocusColor != 0) ? pDesc->iFocusColor : XUI_COLOR_RGBA(47, 128, 237, 130);
	pData->tColors.iDisabledColor = (pDesc != NULL && pDesc->iDisabledColor != 0) ? pDesc->iDisabledColor : XUI_COLOR_RGBA(172, 184, 200, 150);
	pData->iOrientation = (pDesc != NULL && __xuiSliderOrientationValid(pDesc->iOrientation)) ? pDesc->iOrientation : XUI_ORIENTATION_HORIZONTAL;
	iRet = xuiWidgetSetPadding(pWidget, (xui_thickness_t){0.0f, 0.0f, 0.0f, 0.0f});
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiSliderInitCacheStates(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalWidgetInitPressEvents(pWidget, __xuiSliderEvent, XUI_EVENT_POINTER_WHEEL);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiSliderSyncState(pWidget, pData);
}

static void __xuiSliderDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_slider_data_t* pData;

	(void)pUser;
	pData = (xui_slider_data_t*)pTypeData;
	if ( pData != NULL ) {
		__xuiSliderCancelDrag(pWidget, pData);
		memset(pData, 0, sizeof(*pData));
	}
}

static void __xuiSliderRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
{
	xui_style_property_info_t tInfo;

	if ( xuiStyleFindProperty(pContext, sName) != 0 ) {
		return;
	}
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.sName = sName;
	tInfo.iValueType = iValueType;
	tInfo.iDirtyFlags = iDirtyFlags;
	tInfo.iFlags = iFlags;
	tInfo.pWidgetType = pType;
	(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
}

static void __xuiSliderRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.track.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.fill.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.fill.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.fill.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.knob.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.knob.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.knob.border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.focus.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.disabled.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.track.size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.knob.size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiSliderRegisterStyleProperty(pContext, pType, "slider.track.radius", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
}

static int __xuiSliderAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	if ( (pData == NULL) || (pNode == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_SLIDER;
	pNode->tBounds = xuiInternalWidgetVisibleWorldRect(pWidget, pNode->tBounds);
	if ( pNode->tBounds.fW <= 0 || pNode->tBounds.fH <= 0 ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	(void)snprintf(pWidget->sAccessibleValue, sizeof(pWidget->sAccessibleValue), "%.9g", (double)pData->fValue);
	pNode->sValue = pWidget->sAccessibleValue;
	pNode->tRange.iSize = sizeof(pNode->tRange);
	pNode->tRange.fValue = pData->fValue;
	pNode->tRange.fMin = pData->fMin;
	pNode->tRange.fMax = pData->fMax;
	pNode->tRange.fStep = __xuiSliderSmallStep(pData);
	pNode->tRange.fPageStep = __xuiSliderPageStep(pData);
	if ( pData->iOrientation == XUI_ORIENTATION_VERTICAL ) pNode->iState |= XUI_ACCESSIBLE_STATE_VERTICAL;
	pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_INCREMENT) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_DECREMENT);
	return XUI_OK;
}

static int __xuiSliderAccessibleAction(xui_widget pWidget, int iAction, const void* pPayload)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	double fValue;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_VALUE ) {
		const xui_accessible_value_t* pValue = (const xui_accessible_value_t*)pPayload;
		if ( pValue == NULL || pValue->iSize < sizeof(*pValue) || pValue->iType != XUI_ACCESSIBLE_VALUE_NUMBER )
			return XUI_ERROR_INVALID_ARGUMENT;
		fValue = pValue->fNumber;
		if ( !(fValue >= pData->fMin && fValue <= pData->fMax) ) return XUI_ERROR_INVALID_ARGUMENT;
	} else if ( iAction == XUI_ACCESSIBLE_ACTION_INCREMENT || iAction == XUI_ACCESSIBLE_ACTION_DECREMENT ) {
		fValue = __xuiSliderValueWithDelta(pData,
			(iAction == XUI_ACCESSIBLE_ACTION_INCREMENT ? 1.0 : -1.0) *
			(double)__xuiSliderSmallStep(pData));
	} else return XUI_ERROR_UNSUPPORTED;
	return __xuiSliderSetValueInternal(pWidget, pData, (float)fValue, 1);
}

static const xui_internal_accessibility_adapter_t g_xuiSliderAccessible = {
	.getNode = __xuiSliderAccessibleNode, .performAction = __xuiSliderAccessibleAction
};

XUI_API xui_widget_type xuiSliderGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "slider");
	if ( pType != NULL ) {
		__xuiSliderRegisterStyleProperties(pContext, pType);
		pType->pAccessibleAdapter = &g_xuiSliderAccessible;
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "slider";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_slider_data_t);
	tDesc.onInit = __xuiSliderInit;
	tDesc.onDestroy = __xuiSliderDestroy;
	tDesc.onContentMeasure = __xuiSliderContentMeasure;
	tDesc.onCacheRender = __xuiSliderCacheRender;
	__xuiSliderDefaultLayout(&tDesc.tLayout);
	__xuiSliderDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiSliderRegisterStyleProperties(pContext, pType);
	pType->pAccessibleAdapter = &g_xuiSliderAccessible;
	return pType;
}

XUI_API int xuiSliderCreate(xui_context pContext, xui_widget* ppWidget, const xui_slider_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiSliderDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pType = xuiSliderGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiSliderSetChangeOwned(xui_widget pWidget,xui_slider_change_proc onChange,void* pUser,const xui_callback_owner_t* pOwner)
{
    xui_slider_data_t* pData=__xuiSliderGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_update_t update={0};
    int result=xuiInternalCallbackUpdateBegin(pWidget,&pData->onChange,onChange!=NULL,pUser,pOwner,&update);
    if(result!=XUI_OK)return result;
    pData->onChange=onChange;pData->pChangeUser=pUser;
    xuiInternalCallbackUpdatePublish(&update);
    return xuiInternalCallbackUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiSliderSetChange(xui_widget pWidget, xui_slider_change_proc onChange, void* pUser)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onChange))return xuiSliderSetChangeOwned(pWidget,onChange,pUser,NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiSliderSetRange(xui_widget pWidget, float fMin, float fMax)
{
	xui_slider_data_t* pData;
	float fValue;
	int bValueChanged;
	int iRet;

	pData = __xuiSliderGetData(pWidget);
	if ( pData == NULL || !isfinite(fMin) || !isfinite(fMax) ) return XUI_ERROR_INVALID_ARGUMENT;
	xuiSliderCommonNormalizeRange(&fMin, &fMax);
	if ( pData->fMin == fMin && pData->fMax == fMax ) return XUI_OK;
	fValue = xuiSliderCommonClamp(pData->fValue, fMin, fMax);
	bValueChanged = pData->fValue != fValue;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	__xuiSliderCancelDrag(pWidget, pData);
	pData->fMin = fMin;
	pData->fMax = fMax;
	pData->fValue = fValue;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	if ( bValueChanged ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
		__xuiSliderIncrementCounter(&pData->iChangeCount);
	}
	return XUI_OK;
}

XUI_API int xuiSliderGetRange(xui_widget pWidget, float* pMin, float* pMax)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pMin != NULL ) *pMin = pData->fMin;
	if ( pMax != NULL ) *pMax = pData->fMax;
	return XUI_OK;
}

XUI_API int xuiSliderSetValue(xui_widget pWidget, float fValue)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	if ( pData == NULL || !isfinite(fValue) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiSliderSetValueInternal(pWidget, pData, fValue, 0);
}

XUI_API float xuiSliderGetValue(xui_widget pWidget)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	return (pData != NULL) ? pData->fValue : 0.0f;
}

XUI_API float xuiSliderGetRate(xui_widget pWidget)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	return __xuiSliderRateFromData(pData);
}

XUI_API int xuiSliderSetStep(xui_widget pWidget, float fStep, float fPageStep)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	if ( (pData == NULL) || !isfinite(fStep) || !isfinite(fPageStep) ||
	     (fStep < 0.0f) || (fPageStep < 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fStep == fStep && pData->fPageStep == fPageStep ) return XUI_OK;
	pData->fStep = fStep;
	pData->fPageStep = fPageStep;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiSliderGetStep(xui_widget pWidget, float* pStep, float* pPageStep)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pStep != NULL ) *pStep = pData->fStep;
	if ( pPageStep != NULL ) *pPageStep = pData->fPageStep;
	return XUI_OK;
}

XUI_API int xuiSliderSetOrientation(xui_widget pWidget, int iOrientation)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiSliderOrientationValid(iOrientation) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iOrientation == iOrientation ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	__xuiSliderCancelDrag(pWidget, pData);
	pData->iOrientation = iOrientation;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiSliderGetOrientation(xui_widget pWidget)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	return (pData != NULL) ? pData->iOrientation : XUI_ORIENTATION_HORIZONTAL;
}

XUI_API int xuiSliderSetMetrics(xui_widget pWidget, float fTrackSize, float fKnobSize, float fTrackRadius)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !xuiSliderCommonMetricValid(fTrackSize, 0.0f) ||
	     !xuiSliderCommonMetricValid(fKnobSize, 0.0f) ||
	     !xuiInternalRadiusValid(fTrackRadius) || !xuiSliderCommonMetricValid(fTrackRadius, XUI_RADIUS_CAPSULE) ) return XUI_ERROR_INVALID_ARGUMENT;
	fTrackSize = (fTrackSize > 0.0f) ? fTrackSize : 4.0f;
	fKnobSize = (fKnobSize > 0.0f) ? fKnobSize : 14.0f;
	if ( pData->fTrackSize == fTrackSize && pData->fKnobSize == fKnobSize ) {
		return xuiInternalSetRadius(pWidget, &pData->fTrackRadius, fTrackRadius);
	}
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	__xuiSliderCancelDrag(pWidget, pData);
	pData->fTrackSize = fTrackSize;
	pData->fKnobSize = fKnobSize;
	pData->fTrackRadius = fTrackRadius;
	return XUI_OK;
}

XUI_API int xuiSliderGetMetrics(xui_widget pWidget, float* pTrackSize, float* pKnobSize, float* pTrackRadius)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pTrackSize != NULL ) *pTrackSize = pData->fTrackSize;
	if ( pKnobSize != NULL ) *pKnobSize = pData->fKnobSize;
	if ( pTrackRadius != NULL ) *pTrackRadius = pData->fTrackRadius;
	return XUI_OK;
}

XUI_API int xuiSliderSetColors(xui_widget pWidget, uint32_t iTrack, uint32_t iFill, uint32_t iKnob, uint32_t iFocus, uint32_t iDisabled)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tColors.iTrackColor == iTrack && pData->tColors.iFillColor == iFill &&
	     pData->tColors.iKnobColor == iKnob && pData->tColors.iFocusColor == iFocus &&
	     pData->tColors.iDisabledColor == iDisabled ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tColors.iTrackColor = iTrack;
	pData->tColors.iFillColor = iFill;
	pData->tColors.iFillHoverColor = xuiSliderCommonLighten(iFill, 12);
	pData->tColors.iFillActiveColor = xuiSliderCommonLighten(iFill, -18);
	pData->tColors.iKnobColor = iKnob;
	pData->tColors.iFocusColor = iFocus;
	pData->tColors.iDisabledColor = iDisabled;
	return XUI_OK;
}

XUI_API int xuiSliderGetColors(xui_widget pWidget, uint32_t* pTrack, uint32_t* pFill, uint32_t* pKnob, uint32_t* pFocus, uint32_t* pDisabled)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pTrack != NULL ) *pTrack = pData->tColors.iTrackColor;
	if ( pFill != NULL ) *pFill = pData->tColors.iFillColor;
	if ( pKnob != NULL ) *pKnob = pData->tColors.iKnobColor;
	if ( pFocus != NULL ) *pFocus = pData->tColors.iFocusColor;
	if ( pDisabled != NULL ) *pDisabled = pData->tColors.iDisabledColor;
	return XUI_OK;
}

XUI_API int xuiSliderSetKnobBorderColor(xui_widget pWidget, uint32_t iColor)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tColors.iKnobBorderColor == iColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tColors.iKnobBorderColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiSliderGetKnobBorderColor(xui_widget pWidget)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	return (pData != NULL) ? pData->tColors.iKnobBorderColor : 0;
}

static xui_rect_t __xuiSliderGetComputedRect(xui_widget pWidget, int iWhich)
{
	xui_slider_data_t* pData;
	xui_slider_geometry_t tGeometry;
	xui_rect_t tZero;

	memset(&tZero, 0, sizeof(tZero));
	pData = __xuiSliderGetData(pWidget);
	if ( pData == NULL ) return tZero;
	__xuiSliderComputeGeometry(pWidget, pData, &tGeometry);
	if ( iWhich == 1 ) return xuiSliderCommonOutputRect(tGeometry.tTrack);
	if ( iWhich == 2 ) return xuiSliderCommonOutputRect(tGeometry.tFill);
	if ( iWhich == 3 ) return xuiSliderCommonOutputRect(tGeometry.tKnob);
	return tZero;
}

XUI_API xui_rect_t xuiSliderGetTrackRect(xui_widget pWidget)
{
	return __xuiSliderGetComputedRect(pWidget, 1);
}

XUI_API xui_rect_t xuiSliderGetFillRect(xui_widget pWidget)
{
	return __xuiSliderGetComputedRect(pWidget, 2);
}

XUI_API xui_rect_t xuiSliderGetKnobRect(xui_widget pWidget)
{
	return __xuiSliderGetComputedRect(pWidget, 3);
}

XUI_API uint32_t xuiSliderGetState(xui_widget pWidget)
{
	xui_slider_data_t* pData;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return 0;
	}
	pData = __xuiSliderGetData(pWidget);
	return __xuiSliderBaseState(pWidget, pData);
}

XUI_API int xuiSliderGetChangeCount(xui_widget pWidget)
{
	xui_slider_data_t* pData = __xuiSliderGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
