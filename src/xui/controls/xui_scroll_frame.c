#include "xui_config.h"
#if XUI_ENABLE_SCROLL_FRAME
#include "xui_internal.h"
#include "xui_native_accessibility_internal.h"
#include "xui_slider_common.h"

#include <math.h>
#include <string.h>

#define XUI_SCROLL_FRAME_DEFAULT_VIEWPORT_WIDTH 240.0f
#define XUI_SCROLL_FRAME_DEFAULT_VIEWPORT_HEIGHT 160.0f

typedef struct xui_scroll_frame_data_t {
	xui_scroll_model_t tModel;
	xui_vec2_t tPendingOffset;
#if defined(_WIN32)
	xui_scroll_model_t tAccessibleBefore;
#endif
	uint64_t iModelRevision;
	xui_widget pViewport;
	xui_widget pHBar;
	xui_widget pVBar;
	xui_widget pCorner;
	xui_scroll_frame_change_proc onChange;
	void* pChangeUser;
	int iPolicyX;
	int iPolicyY;
	int iScrollbarMode;
	int iWheelAxis;
	int iCornerMode;
	int bContentDragEnabled;
	int bDraggingContent;
	uint64_t iDragPointerId;
	int iDragPointerType;
	int bShowH;
	int bShowV;
	int bShowCorner;
	int iChangeCount;
	float fScrollbarSize;
	float fMinThumbSize;
	float fButtonSize;
	float fWheelStep;
	float fViewportWidth;
	float fViewportHeight;
	float fDragX;
	float fDragY;
	float fDragOffsetX;
	float fDragOffsetY;
	uint32_t iBackgroundColor;
	uint32_t iTrackColor;
	uint32_t iThumbColor;
	uint32_t iHoverColor;
	uint32_t iActiveColor;
	uint32_t iFocusColor;
	uint32_t iDisabledColor;
	uint32_t iButtonColor;
	uint32_t iButtonIconColor;
	uint32_t iCornerColor;
	uint32_t iGripColor;
	xui_rect_t tViewportRect;
	xui_rect_t tHBarRect;
	xui_rect_t tVBarRect;
	xui_rect_t tCornerRect;
} xui_scroll_frame_data_t;

static int __xuiScrollFramePolicyValid(int iPolicy)
{
	return (iPolicy == XUI_SCROLLBAR_POLICY_AUTO) ||
	       (iPolicy == XUI_SCROLLBAR_POLICY_ALWAYS) ||
	       (iPolicy == XUI_SCROLLBAR_POLICY_HIDDEN);
}

static int __xuiScrollFrameModeValid(int iMode)
{
	return (iMode == XUI_SCROLLBAR_MODE_FULL) || (iMode == XUI_SCROLLBAR_MODE_COMPACT);
}

static float __xuiScrollFrameDefaultScrollbarSize(int iMode)
{
	return (iMode == XUI_SCROLLBAR_MODE_COMPACT) ? 8.0f : 16.0f;
}

static int __xuiScrollFrameDescWantsFullMode(const xui_scroll_frame_desc_t* pDesc)
{
	return (pDesc != NULL) &&
	       (pDesc->iScrollbarMode == XUI_SCROLLBAR_MODE_FULL) &&
	       (pDesc->fScrollbarSize > __xuiScrollFrameDefaultScrollbarSize(XUI_SCROLLBAR_MODE_COMPACT));
}

static int __xuiScrollFrameWheelAxisValid(int iAxis)
{
	return (iAxis == XUI_WHEEL_AXIS_VERTICAL) ||
	       (iAxis == XUI_WHEEL_AXIS_HORIZONTAL) ||
	       (iAxis == XUI_WHEEL_AXIS_BOTH);
}

static int __xuiScrollFrameCornerModeValid(int iMode)
{
	return (iMode == XUI_SCROLL_FRAME_CORNER_NONE) ||
	       (iMode == XUI_SCROLL_FRAME_CORNER_AUTO) ||
	       (iMode == XUI_SCROLL_FRAME_CORNER_GRIP);
}

static int __xuiScrollFrameDescValid(const xui_scroll_frame_desc_t* pDesc)
{
	if ( pDesc == NULL ) return 1;
	if ( pDesc->iSize != 0 && pDesc->iSize < sizeof(*pDesc) ) return 0;
	return __xuiScrollFramePolicyValid(pDesc->iPolicyX) &&
	       __xuiScrollFramePolicyValid(pDesc->iPolicyY) &&
	       __xuiScrollFrameModeValid(pDesc->iScrollbarMode) &&
	       __xuiScrollFrameWheelAxisValid(pDesc->iWheelAxis) &&
	       __xuiScrollFrameCornerModeValid(pDesc->iCornerMode) &&
	       isfinite(pDesc->fContentWidth) && pDesc->fContentWidth >= 0.0f && pDesc->fContentWidth <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fContentHeight) && pDesc->fContentHeight >= 0.0f && pDesc->fContentHeight <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fOffsetX) && pDesc->fOffsetX >= -XUI_LAYOUT_UNBOUNDED && pDesc->fOffsetX <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fOffsetY) && pDesc->fOffsetY >= -XUI_LAYOUT_UNBOUNDED && pDesc->fOffsetY <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fScrollbarSize) && pDesc->fScrollbarSize >= 0.0f && pDesc->fScrollbarSize <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fMinThumbSize) && pDesc->fMinThumbSize >= 0.0f && pDesc->fMinThumbSize <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fButtonSize) && pDesc->fButtonSize >= 0.0f && pDesc->fButtonSize <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fWheelStep) && pDesc->fWheelStep >= 0.0f && pDesc->fWheelStep <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fViewportWidth) && pDesc->fViewportWidth >= 0.0f && pDesc->fViewportWidth <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fViewportHeight) && pDesc->fViewportHeight >= 0.0f && pDesc->fViewportHeight <= XUI_LAYOUT_UNBOUNDED;
}

static float __xuiScrollFrameMaxFloat(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static float __xuiScrollFrameMinFloat(float fA, float fB)
{
	return (fA < fB) ? fA : fB;
}

static float __xuiScrollFrameReserveSize(const xui_scroll_frame_data_t* pData)
{
	float fSize;

	if ( pData == NULL ) {
		return 0.0f;
	}
	fSize = (pData->fScrollbarSize > 0.0f) ? pData->fScrollbarSize : __xuiScrollFrameDefaultScrollbarSize(pData->iScrollbarMode);
	if ( pData->iScrollbarMode == XUI_SCROLLBAR_MODE_COMPACT ) {
		fSize = __xuiScrollFrameMinFloat(fSize, 8.0f);
	}
	if ( fSize < 1.0f ) {
		fSize = 1.0f;
	}
	return fSize;
}

static float __xuiScrollFrameLayoutReserveSize(const xui_scroll_frame_data_t* pData,
	float fWidth, float fHeight)
{
	float fLimit;

	fLimit = __xuiScrollFrameMinFloat(__xuiScrollFrameMaxFloat(0.0f, fWidth),
		__xuiScrollFrameMaxFloat(0.0f, fHeight));
	return __xuiScrollFrameMinFloat(__xuiScrollFrameReserveSize(pData), fLimit);
}

static int __xuiScrollFrameNeedBar(int iPolicy, float fContent, float fViewport)
{
	if ( iPolicy == XUI_SCROLLBAR_POLICY_ALWAYS ) {
		return 1;
	}
	if ( iPolicy == XUI_SCROLLBAR_POLICY_HIDDEN ) {
		return 0;
	}
	return fContent > (fViewport + 0.01f);
}

static xui_scroll_frame_data_t* __xuiScrollFrameGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return NULL;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "scrollframe");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_scroll_frame_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiScrollFrameDataAlive(xui_widget pWidget,
	const xui_scroll_frame_data_t* pData)
{
	xui_context pContext;

	if ( (pData == NULL) || (__xuiScrollFrameGetData(pWidget) != pData) ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext);
}

static bool __xuiScrollFrameAccessibleAvailable(xui_widget pWidget)
{
	return pWidget->pInternalOwner == NULL;
}

static void __xuiScrollFramePublishModel(xui_widget pWidget, xui_scroll_frame_data_t* pData,
	const xui_scroll_model_t* pModel)
{
#if defined(_WIN32)
	if ( __xuiScrollFrameAccessibleAvailable(pWidget) &&
	     !xuiInternalScrollModelSameAccessibleMetrics(&pData->tModel, pModel) &&
	     xuiInternalAccessibilityQueueScrollChange(pWidget) )
		pData->tAccessibleBefore = pData->tModel;
#else
	(void)pWidget;
#endif
	pData->tModel = *pModel;
	pData->iModelRevision++;
}

static int __xuiScrollFramePointerMatches(const xui_scroll_frame_data_t* pData,
	const xui_event_t* pEvent)
{
	return pData != NULL && pEvent != NULL && pData->bDraggingContent &&
	       pData->iDragPointerId == pEvent->iPointerId &&
	       pData->iDragPointerType == pEvent->iPointerType;
}

static void __xuiScrollFrameCancelContentDrag(xui_widget pWidget,
	xui_scroll_frame_data_t* pData, int bReleaseCapture)
{
	xui_context pContext;
	uint64_t iPointerId;
	int iPointerType;

	if ( pWidget == NULL || pData == NULL || !pData->bDraggingContent ) return;
	pContext = xuiWidgetGetContext(pWidget);
	iPointerId = pData->iDragPointerId;
	iPointerType = pData->iDragPointerType;
	pData->bDraggingContent = 0;
	pData->iDragPointerId = 0;
	pData->iDragPointerType = XUI_POINTER_TYPE_MOUSE;
	if ( bReleaseCapture && xuiInternalContextIsValid(pContext) &&
	     xuiGetPointerCaptureEx(pContext, iPointerId, iPointerType) == pWidget ) {
		(void)xuiReleasePointerCaptureEx(pContext, iPointerId, iPointerType, pWidget);
	}
}

static void __xuiScrollFrameCancelAction(xui_widget pWidget, void* pUser)
{
	(void)pUser;
	__xuiScrollFrameCancelContentDrag(pWidget, __xuiScrollFrameGetData(pWidget), 1);
}

static int __xuiScrollFramePointInRect(xui_rect_t tRect, float fX, float fY)
{
	return (fX >= tRect.fX) && (fY >= tRect.fY) &&
	       (fX < (tRect.fX + tRect.fW)) && (fY < (tRect.fY + tRect.fH));
}

static int __xuiScrollFrameAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static uint32_t __xuiScrollFrameStyleColor(xui_widget pWidget, const char* sName,
	const char* sViewName, uint32_t iBase)
{
	xui_style_property_t tProperty;
	if ( xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty) == XUI_OK &&
	     tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) iBase = tProperty.tValue.iColor;
	/* Inherited owner paint properties participate in normal child invalidation. */
	if ( xuiWidgetGetResolvedStyleProperty(pWidget, sViewName, &tProperty) == XUI_OK &&
	     tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) iBase = tProperty.tValue.iColor;
	return iBase;
}

static void __xuiScrollFrameRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	static const char* arrNames[] = {
		"scrollframe.background.color", "scrollframe.corner.color", "scrollframe.grip.color"
	};
	xui_style_property_info_t tInfo;
	size_t i;
	for ( i = 0; i < sizeof(arrNames) / sizeof(arrNames[0]); ++i ) {
		if ( xuiStyleFindProperty(pContext, arrNames[i]) != 0 ) continue;
		memset(&tInfo, 0, sizeof(tInfo));
		tInfo.iSize = sizeof(tInfo);
		tInfo.sName = arrNames[i];
		tInfo.pWidgetType = pType;
		tInfo.iValueType = XUI_STYLE_VALUE_COLOR;
		tInfo.iDirtyFlags = XUI_STYLE_DIRTY_DEFAULT;
		(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
	}
}

static void __xuiScrollFrameComputeShow(const xui_scroll_frame_data_t* pData, float fWidth, float fHeight, int* pShowH, int* pShowV)
{
	float fReserve;
	float fViewportW;
	float fViewportH;
	int bShowH;
	int bShowV;
	int bNextH;
	int bNextV;
	int i;

	fReserve = __xuiScrollFrameLayoutReserveSize(pData, fWidth, fHeight);
	bShowH = (pData->iPolicyX == XUI_SCROLLBAR_POLICY_ALWAYS);
	bShowV = (pData->iPolicyY == XUI_SCROLLBAR_POLICY_ALWAYS);
	for ( i = 0; i < 4; i++ ) {
		fViewportW = __xuiScrollFrameMaxFloat(0.0f, fWidth - (bShowV ? fReserve : 0.0f));
		fViewportH = __xuiScrollFrameMaxFloat(0.0f, fHeight - (bShowH ? fReserve : 0.0f));
		bNextH = __xuiScrollFrameNeedBar(pData->iPolicyX, pData->tModel.fContentWidth, fViewportW);
		bNextV = __xuiScrollFrameNeedBar(pData->iPolicyY, pData->tModel.fContentHeight, fViewportH);
		if ( (bNextH == bShowH) && (bNextV == bShowV) ) {
			break;
		}
		bShowH = bNextH;
		bShowV = bNextV;
	}
	if ( pShowH != NULL ) *pShowH = bShowH;
	if ( pShowV != NULL ) *pShowV = bShowV;
}

static void __xuiScrollFrameComputeRects(const xui_scroll_frame_data_t* pData, xui_rect_t tContent, xui_rect_t* pViewport, xui_rect_t* pHBar, xui_rect_t* pVBar, xui_rect_t* pCorner, int* pShowH, int* pShowV, int* pShowCorner)
{
	float fReserve;
	float fViewportW;
	float fViewportH;
	int bShowH;
	int bShowV;
	int bShowCorner;
	xui_rect_t tViewport;
	xui_rect_t tHBar;
	xui_rect_t tVBar;
	xui_rect_t tCorner;

	memset(&tHBar, 0, sizeof(tHBar));
	memset(&tVBar, 0, sizeof(tVBar));
	memset(&tCorner, 0, sizeof(tCorner));
	fReserve = __xuiScrollFrameLayoutReserveSize(pData, tContent.fW, tContent.fH);
	__xuiScrollFrameComputeShow(pData, tContent.fW, tContent.fH, &bShowH, &bShowV);
	fViewportW = __xuiScrollFrameMaxFloat(0.0f, tContent.fW - (bShowV ? fReserve : 0.0f));
	fViewportH = __xuiScrollFrameMaxFloat(0.0f, tContent.fH - (bShowH ? fReserve : 0.0f));
	tViewport = xuiInternalRectFromFloatNearest(tContent.fX, tContent.fY, fViewportW, fViewportH);
	if ( bShowH ) {
		tHBar = xuiInternalRectFromFloatNearest(tContent.fX, tContent.fY + fViewportH,
			fViewportW, fReserve);
	}
	if ( bShowV ) {
		tVBar = xuiInternalRectFromFloatNearest(tContent.fX + fViewportW, tContent.fY,
			fReserve, fViewportH);
	}
	bShowCorner = bShowH && bShowV && (pData->iCornerMode != XUI_SCROLL_FRAME_CORNER_NONE);
	if ( bShowCorner ) {
		tCorner = xuiInternalRectFromFloatNearest(tContent.fX + fViewportW,
			tContent.fY + fViewportH, fReserve, fReserve);
	}
	if ( pViewport != NULL ) *pViewport = tViewport;
	if ( pHBar != NULL ) *pHBar = tHBar;
	if ( pVBar != NULL ) *pVBar = tVBar;
	if ( pCorner != NULL ) *pCorner = tCorner;
	if ( pShowH != NULL ) *pShowH = bShowH;
	if ( pShowV != NULL ) *pShowV = bShowV;
	if ( pShowCorner != NULL ) *pShowCorner = bShowCorner;
}

static int __xuiScrollFrameApplyBarStyle(xui_scroll_frame_data_t* pData)
{
	float fReserve;
	float fThickness;
	int iRet;

	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fReserve = __xuiScrollFrameReserveSize(pData);
	fThickness = (pData->iScrollbarMode == XUI_SCROLLBAR_MODE_COMPACT) ? __xuiScrollFrameMinFloat(fReserve, 8.0f) : fReserve;
	iRet = xuiScrollBarSetMode(pData->pHBar, pData->iScrollbarMode);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetMode(pData->pVBar, pData->iScrollbarMode);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetButtonMode(pData->pHBar, (pData->iScrollbarMode == XUI_SCROLLBAR_MODE_FULL) ? XUI_SCROLLBAR_BUTTONS_AUTO : XUI_SCROLLBAR_BUTTONS_OFF);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetButtonMode(pData->pVBar, (pData->iScrollbarMode == XUI_SCROLLBAR_MODE_FULL) ? XUI_SCROLLBAR_BUTTONS_AUTO : XUI_SCROLLBAR_BUTTONS_OFF);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetMetrics(pData->pHBar, fThickness, pData->fMinThumbSize, pData->fButtonSize);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetMetrics(pData->pVBar, fThickness, pData->fMinThumbSize, pData->fButtonSize);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetColors(pData->pHBar, pData->iTrackColor, pData->iThumbColor, pData->iHoverColor, pData->iActiveColor, pData->iFocusColor, pData->iDisabledColor);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetColors(pData->pVBar, pData->iTrackColor, pData->iThumbColor, pData->iHoverColor, pData->iActiveColor, pData->iFocusColor, pData->iDisabledColor);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetButtonColors(pData->pHBar, pData->iButtonColor, pData->iButtonIconColor);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetButtonColors(pData->pVBar, pData->iButtonColor, pData->iButtonIconColor);
	return iRet;
}

static int __xuiScrollFrameBarHasActiveCapture(xui_context pContext, xui_widget pBar)
{
	int bPressed = xuiScrollBarGetActivePart(pBar) != XUI_SCROLLBAR_PART_NONE;
	if ( !bPressed && !xuiDragIsActive(pContext) ) return 0;
	for ( int i = 0; i < XUI_POINTER_MAX; ++i ) {
		const xui_pointer_state_t* pPointer = &pContext->arrPointerStates[i];
		if ( pPointer->bAllocated && pPointer->pPointerCaptureWidget == pBar &&
		     (bPressed || (pPointer->bDragActive && pPointer->pDragWidget == pBar)) ) return 1;
	}
	return 0;
}

static int __xuiScrollFramePrepareBarUpdate(xui_widget pWidget, xui_scroll_frame_data_t* pData,
	const xui_widget arrBars[2], const int arrChanged[2])
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	uint64_t iRevision = pData->iModelRevision;
	/* Cancel while the old model and both bars still agree. Drag leave can
	 * commit another model, in which case this update must not publish or roll back. */
	for ( int i = 0; i < 2; ++i ) {
		if ( !arrChanged[i] || !__xuiScrollFrameBarHasActiveCapture(pContext, arrBars[i]) ) continue;
		if ( arrBars[i]->onCancelAction == NULL ) return XUI_ERROR_INVALID_STATE;
		int iRet = xuiInternalInvokeCancelAction(arrBars[i]);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiScrollFrameDataAlive(pWidget, pData) || pData->iModelRevision != iRevision )
			return XUI_ERROR_INVALID_STATE;
	}
	/* A callback can also replace the outgoing capture without changing the model. */
	for ( int i = 0; i < 2; ++i ) {
		if ( arrChanged[i] && __xuiScrollFrameBarHasActiveCapture(pContext, arrBars[i]) )
			return XUI_ERROR_INVALID_STATE;
	}
	return XUI_OK;
}

static int __xuiScrollFrameSyncBarModel(xui_widget pWidget, xui_scroll_frame_data_t* pData,
	const xui_scroll_model_t* pModel, int bSyncRange)
{
	const xui_widget arrBars[] = {pData->pHBar, pData->pVBar};
	const float arrPage[] = {pModel->tViewportRect.fW, pModel->tViewportRect.fH};
	const float arrValue[] = {pModel->fScrollX, pModel->fScrollY};
	const int arrOriginChanged[] = {
		pModel->tViewportRect.fX != pData->tModel.tViewportRect.fX,
		pModel->tViewportRect.fY != pData->tModel.tViewportRect.fY
	};
	struct {
		float fMin, fMax, fPage, fValue;
	} arrOld[2];
	float arrMax[2] = {0};
	int arrChanged[2];
	int arrCancel[2];
	int i;
	int iRet;

	if ( bSyncRange ) {
		iRet = xuiScrollModelGetMaxOffset(pModel, &arrMax[0], &arrMax[1]);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 0; i < 2; ++i ) {
		iRet = xuiScrollBarGetRange(arrBars[i], &arrOld[i].fMin, &arrOld[i].fMax, &arrOld[i].fPage);
		if ( iRet != XUI_OK ) return iRet;
		arrOld[i].fValue = xuiScrollBarGetValue(arrBars[i]);
		arrChanged[i] = arrOld[i].fValue != arrValue[i] ||
			(bSyncRange && (arrOld[i].fMin != 0.0f || arrOld[i].fMax != arrMax[i] || arrOld[i].fPage != arrPage[i]));
		/* Each bar shares the viewport's origin along its drag axis. */
		arrCancel[i] = arrChanged[i] || (bSyncRange && arrOriginChanged[i]);
	}
	iRet = __xuiScrollFramePrepareBarUpdate(pWidget, pData, arrBars, arrCancel);
	if ( iRet != XUI_OK ) return iRet;
	if ( arrChanged[0] && arrChanged[1] ) {
		/* Reserve both damage rectangles before either bar can publish a change.
		 * The setters reuse that damage and cannot need another rectangle. */
		for ( i = 0; i < 2; ++i ) {
			iRet = xuiWidgetInvalidate(arrBars[i], XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	for ( i = 0; i < 2; ++i ) {
		if ( !arrChanged[i] ) continue;
		iRet = bSyncRange ? xuiScrollBarSetRange(arrBars[i], 0.0f, arrMax[i], arrPage[i]) : XUI_OK;
		if ( iRet == XUI_OK ) iRet = xuiScrollBarSetValue(arrBars[i], arrValue[i]);
		if ( iRet != XUI_OK ) {
			xerror* pFirstError = xrtTakeError();
			/* Restoring a range can clamp the value, so restore the value last. */
			for ( ; i >= 0; --i ) {
				if ( !arrChanged[i] ) continue;
				if ( bSyncRange ) (void)xuiScrollBarSetRange(arrBars[i], arrOld[i].fMin, arrOld[i].fMax, arrOld[i].fPage);
				(void)xuiScrollBarSetValue(arrBars[i], arrOld[i].fValue);
			}
			xrtErrorFree(xrtTakeError());
			xrtSetErrorTake(pFirstError);
			return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiScrollFrameSyncBars(xui_widget pWidget, xui_scroll_frame_data_t* pData,
	const xui_scroll_model_t* pModel)
{
	uint64_t iRevision = pData->iModelRevision;
	int iRet = __xuiScrollFrameApplyBarStyle(pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiScrollFrameDataAlive(pWidget, pData) || pData->iModelRevision != iRevision )
		return XUI_ERROR_INVALID_STATE;
	iRet = __xuiScrollFrameSyncBarModel(pWidget, pData, pModel, 1);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetSteps(pData->pHBar, pData->fWheelStep, pModel->tViewportRect.fW);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetSteps(pData->pVBar, pData->fWheelStep, pModel->tViewportRect.fH);
	return iRet;
}

static int __xuiScrollFrameSyncChromeVisibility(xui_scroll_frame_data_t* pData)
{
	int bOldH;
	int bOldV;
	int bOldCorner;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bOldH = xuiWidgetGetVisible(pData->pHBar);
	bOldV = xuiWidgetGetVisible(pData->pVBar);
	bOldCorner = xuiWidgetGetVisible(pData->pCorner);
	iRet = xuiWidgetSetVisible(pData->pHBar, pData->bShowH);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetVisible(pData->pVBar, pData->bShowV);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetVisible(pData->pCorner, pData->bShowCorner);
	if ( iRet != XUI_OK ) {
		(void)xuiWidgetSetVisible(pData->pHBar, bOldH);
		(void)xuiWidgetSetVisible(pData->pVBar, bOldV);
		(void)xuiWidgetSetVisible(pData->pCorner, bOldCorner);
	}
	return iRet;
}

static int __xuiScrollFrameLayoutChildren(xui_widget pWidget, xui_rect_t tContent, void* pUser)
{
	xui_scroll_frame_data_t* pData = (xui_scroll_frame_data_t*)pUser;
	int iRet;
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiScrollFrameComputeRects(pData, tContent, &pData->tViewportRect, &pData->tHBarRect, &pData->tVBarRect, &pData->tCornerRect, &pData->bShowH, &pData->bShowV, &pData->bShowCorner);
	iRet = xuiLayoutArrangeChild(pWidget, pData->pViewport, pData->tViewportRect);
	if ( iRet == XUI_OK ) iRet = xuiLayoutArrangeChild(pWidget, pData->pHBar, pData->tHBarRect);
	if ( iRet == XUI_OK ) iRet = xuiLayoutArrangeChild(pWidget, pData->pVBar, pData->tVBarRect);
	if ( iRet == XUI_OK ) iRet = xuiLayoutArrangeChild(pWidget, pData->pCorner, pData->tCornerRect);
	return iRet;
}

static void __xuiScrollFrameNotify(xui_widget pWidget, xui_scroll_frame_data_t* pData)
{
	xui_scroll_frame_change_proc onChange;
	float fOffsetX;
	float fOffsetY;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return;
	}
	pData->iChangeCount++;
	onChange = pData->onChange;
	fOffsetX = pData->tModel.fScrollX;
	fOffsetY = pData->tModel.fScrollY;
	if ( onChange != NULL ) XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onChange, xui_scroll_frame_change_proc, pData->pChangeUser, pWidget, fOffsetX, fOffsetY);
}

enum {
	XUI_SCROLL_FRAME_OFFSET_SILENT,
	XUI_SCROLL_FRAME_OFFSET_NOTIFY,
	XUI_SCROLL_FRAME_OFFSET_CANCEL_DRAG,
	XUI_SCROLL_FRAME_OFFSET_REQUEST
};

static void __xuiScrollFrameSetPendingOffset(xui_scroll_frame_data_t* pData, xui_vec2_t tOffset)
{
	if ( pData->tPendingOffset.fX == tOffset.fX && pData->tPendingOffset.fY == tOffset.fY ) return;
	pData->tPendingOffset = tOffset;
	/* An offset-only request must also supersede an enclosing layout update. */
	pData->iModelRevision++;
}

static int __xuiScrollFrameApplyOffset(xui_widget pWidget, xui_scroll_frame_data_t* pData,
	const xui_scroll_model_t* pModel, int iAction, xui_vec2_t tPendingOffset)
{
	xui_context pContext;
	int iRet;

	if ( pModel->fScrollX == pData->tModel.fScrollX && pModel->fScrollY == pData->tModel.fScrollY ) {
		__xuiScrollFrameSetPendingOffset(pData, tPendingOffset);
		return XUI_OK;
	}
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = __xuiScrollFrameSyncBarModel(pWidget, pData, pModel, 0);
	if ( iRet == XUI_OK ) {
		__xuiScrollFramePublishModel(pWidget, pData, pModel);
		__xuiScrollFrameSetPendingOffset(pData, tPendingOffset);
		if ( iAction == XUI_SCROLL_FRAME_OFFSET_NOTIFY ) __xuiScrollFrameNotify(pWidget, pData);
		if ( iAction == XUI_SCROLL_FRAME_OFFSET_CANCEL_DRAG ) __xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiScrollFrameSetOffsetInternal(xui_widget pWidget, xui_scroll_frame_data_t* pData,
	float fOffsetX, float fOffsetY, int iAction)
{
	xui_scroll_model_t tModel;
	xui_vec2_t tPendingOffset = {0};
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tModel = pData->tModel;
	iRet = xuiScrollModelSetOffset(&tModel, fOffsetX, fOffsetY);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( iAction == XUI_SCROLL_FRAME_OFFSET_REQUEST ) {
		/* Preserve the requested offset when the current viewport is stale or absent. */
		if ( !xuiWidgetGetEffectiveVisible(pWidget) || pData->pViewport == NULL || !pData->pViewport->bArrangeValid ||
		     tModel.tViewportRect.fW <= 0.0f || tModel.tViewportRect.fH <= 0.0f ) {
			tPendingOffset.fX = __xuiScrollFrameMaxFloat(fOffsetX, 0.0f);
			tPendingOffset.fY = __xuiScrollFrameMaxFloat(fOffsetY, 0.0f);
		}
		iAction = XUI_SCROLL_FRAME_OFFSET_CANCEL_DRAG;
	}
	return __xuiScrollFrameApplyOffset(pWidget, pData, &tModel, iAction, tPendingOffset);
}

static int __xuiScrollFrameAccessibleSetOffset(xui_widget pWidget, float fX, float fY)
{
	return __xuiScrollFrameSetOffsetInternal(pWidget, __xuiScrollFrameGetData(pWidget),
		fX, fY, XUI_SCROLL_FRAME_OFFSET_NOTIFY);
}

static int __xuiScrollFrameAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	if ( __xuiScrollFrameAccessibleAvailable(pWidget) && pWidget != pWidget->pContext->pRoot )
		pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
	return XUI_OK;
}

#if defined(_WIN32)
static const xui_scroll_model_t* __xuiScrollFrameAccessiblePrevious(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return pData && pData->tAccessibleBefore.iSize ? &pData->tAccessibleBefore : NULL;
}
#endif

static const xui_internal_accessible_scroll_t g_xuiScrollFrameAccessibleScroll = {
	.snapshot = xuiScrollFrameGetScrollSnapshot,
	.lineStep = xuiScrollFrameGetWheelStep,
	.setOffset = __xuiScrollFrameAccessibleSetOffset,
#if defined(_WIN32)
	.previous = __xuiScrollFrameAccessiblePrevious,
#endif
	/* The caller owns content movement, so the frame cannot promise ScrollItem. */
	.available = __xuiScrollFrameAccessibleAvailable
};

static const xui_internal_accessibility_adapter_t g_xuiScrollFrameAccessible = {
	.getNode = __xuiScrollFrameAccessibleNode,
	.pScroll = &g_xuiScrollFrameAccessibleScroll
};

static int __xuiScrollFrameSetOffsetDelta(xui_widget pWidget,
	xui_scroll_frame_data_t* pData, float fBaseX, float fBaseY,
	double fDeltaX, double fDeltaY, int iAction)
{
	float fMaxX;
	float fMaxY;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiScrollModelGetMaxOffset(&pData->tModel, &fMaxX, &fMaxY);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiScrollFrameSetOffsetInternal(pWidget, pData,
		xuiSliderCommonValueWithDelta(fBaseX, 0.0f, fMaxX, fDeltaX),
		xuiSliderCommonValueWithDelta(fBaseY, 0.0f, fMaxY, fDeltaY),
		iAction);
}

static void __xuiScrollFrameHBarChanged(xui_widget pBar, float fValue, void* pUser)
{
	xui_widget pWidget;
	xui_scroll_frame_data_t* pData;

	(void)pBar;
	pWidget = (xui_widget)pUser;
	pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) {
		return;
	}
	(void)__xuiScrollFrameSetOffsetInternal(pWidget, pData, fValue, pData->tModel.fScrollY, XUI_SCROLL_FRAME_OFFSET_NOTIFY);
}

static void __xuiScrollFrameVBarChanged(xui_widget pBar, float fValue, void* pUser)
{
	xui_widget pWidget;
	xui_scroll_frame_data_t* pData;

	(void)pBar;
	pWidget = (xui_widget)pUser;
	pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) {
		return;
	}
	(void)__xuiScrollFrameSetOffsetInternal(pWidget, pData, pData->tModel.fScrollX, fValue, XUI_SCROLL_FRAME_OFFSET_NOTIFY);
}

static int __xuiScrollFrameCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_scroll_frame_data_t* pData;
	xui_scroll_frame_data_t tResolved;
	xui_proxy pProxy;
	xui_rect_t tRect;
	xui_rect_t tGrip;
	float fStep;
	int i;
	int iRet;

	(void)iStateId;
	pData = (xui_scroll_frame_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tResolved = *pData;
	tResolved.iBackgroundColor = __xuiScrollFrameStyleColor(pWidget, "scrollframe.background.color", "scrollview.background.color", pData->iBackgroundColor);
	tResolved.iCornerColor = __xuiScrollFrameStyleColor(pWidget, "scrollframe.corner.color", "scrollview.corner.color", pData->iCornerColor);
	tResolved.iGripColor = __xuiScrollFrameStyleColor(pWidget, "scrollframe.grip.color", "scrollview.grip.color", pData->iGripColor);
	pData = &tResolved;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	tRect = xuiWidgetGetContentRect(pWidget);
	if ( __xuiScrollFrameAlpha(pData->iBackgroundColor) != 0 ) {
		iRet = xuiInternalDrawRectFill(pProxy, pDraw, tRect, pData->iBackgroundColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pData->bShowCorner && (__xuiScrollFrameAlpha(pData->iCornerColor) != 0) ) {
		iRet = xuiInternalDrawRectFill(pProxy, pDraw, pData->tCornerRect, pData->iCornerColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pData->bShowCorner && (pData->iCornerMode == XUI_SCROLL_FRAME_CORNER_GRIP) && (__xuiScrollFrameAlpha(pData->iGripColor) != 0) ) {
		fStep = __xuiScrollFrameMinFloat(pData->tCornerRect.fW, pData->tCornerRect.fH) / 4.0f;
		if ( fStep < 2.0f ) {
			fStep = 2.0f;
		}
		for ( i = 1; i <= 3; i++ ) {
			tGrip = xuiInternalRectFromFloatNearest(
				pData->tCornerRect.fX + pData->tCornerRect.fW - fStep * (float)i - 2.0f,
				pData->tCornerRect.fY + pData->tCornerRect.fH - (float)i * 3.0f - 1.0f,
				fStep * (float)i, 1.0f);
			iRet = xuiInternalDrawRectFill(pProxy, pDraw, tGrip, pData->iGripColor);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiScrollFrameContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_scroll_frame_data_t* pData;

	(void)pWidget;
	pData = (xui_scroll_frame_data_t*)pUser;
	if ( (pData == NULL) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSize->fX = pData->fViewportWidth;
	pSize->fY = pData->fViewportHeight;
	if ( (tConstraint.fX >= 0.0f) &&
	     (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) &&
	     (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static int __xuiScrollFrameLayoutComplete(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	xui_scroll_frame_data_t* pData = (xui_scroll_frame_data_t*)pUser;
	xui_scroll_model_t tOldModel;
	xui_scroll_model_t tNewModel;
	xui_rect_t tViewportWorld;
	uint64_t iRevision;
	int bApplyPending;
	int iRet;
	(void)tContentRect;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	tOldModel = pData->tModel;
	tNewModel = pData->tModel;
	tViewportWorld = xuiWidgetGetWorldRect(pData->pViewport);
	iRet = xuiScrollModelSetViewport(&tNewModel, tViewportWorld);
	bApplyPending = (pData->tPendingOffset.fX > 0.0f || pData->tPendingOffset.fY > 0.0f) &&
		tViewportWorld.fW > 0.0f && tViewportWorld.fH > 0.0f && xuiWidgetGetEffectiveVisible(pWidget);
	if ( iRet == XUI_OK && bApplyPending )
		iRet = xuiScrollModelSetOffset(&tNewModel, pData->tPendingOffset.fX, pData->tPendingOffset.fY);
	if ( iRet != XUI_OK ) return iRet;
	if ( tOldModel.fScrollX != tNewModel.fScrollX ||
	     tOldModel.fScrollY != tNewModel.fScrollY ) {
		iRet = xuiInternalWidgetInvalidateArrange(pData->pViewport, XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
	}
	iRevision = pData->iModelRevision;
	iRet = __xuiScrollFrameSyncBars(pWidget, pData, &tNewModel);
	if ( iRet != XUI_OK ) {
		/* The engine already arranged the children. Retry with the nested model
		 * so its offset wins without leaving the old viewport size published. */
		if ( iRet == XUI_ERROR_INVALID_STATE && __xuiScrollFrameDataAlive(pWidget, pData) &&
		     pData->iModelRevision != iRevision )
			return xuiInternalWidgetInvalidateArrange(pWidget, XUI_WIDGET_DIRTY_RENDER);
		return iRet;
	}
	if ( !__xuiScrollFrameDataAlive(pWidget, pData) ) return XUI_ERROR_INVALID_STATE;
	__xuiScrollFramePublishModel(pWidget, pData, &tNewModel);
	iRevision = pData->iModelRevision;
	iRet = __xuiScrollFrameSyncChromeVisibility(pData);
	if ( __xuiScrollFrameDataAlive(pWidget, pData) && pData->iModelRevision == iRevision ) {
		if ( iRet == XUI_OK && bApplyPending ) __xuiScrollFrameSetPendingOffset(pData, (xui_vec2_t){0});
		if ( iRet != XUI_OK && __xuiScrollFrameSyncBars(pWidget, pData, &tOldModel) == XUI_OK )
			__xuiScrollFramePublishModel(pWidget, pData, &tOldModel);
	}
	return iRet;
}

static int __xuiScrollFrameEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_scroll_frame_data_t* pData;
	xui_rect_t tViewportWorld;
	float fDX;
	float fDY;
	float fOldX;
	float fOldY;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) &&
	     (pEvent->iType != XUI_EVENT_POINTER_MOVE) &&
	     (pEvent->iType != XUI_EVENT_POINTER_UP) &&
	     (pEvent->iType != XUI_EVENT_POINTER_CAPTURE_LOST) ) {
		return XUI_OK;
	}
	tViewportWorld = xuiWidgetGetWorldRect(pData->pViewport);
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_WHEEL:
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			return XUI_OK;
		}
		if ( pEvent->pTarget == pData->pHBar || pEvent->pTarget == pData->pVBar ) {
			if ( !xuiWidgetGetEffectiveEnabled(pEvent->pTarget) ||
			     !xuiWidgetGetEffectiveVisible(pEvent->pTarget) ) return XUI_OK;
		} else if ( !__xuiScrollFramePointInRect(tViewportWorld, pEvent->fX, pEvent->fY) ) {
			return XUI_OK;
		}
		fDX = 0.0f;
		fDY = 0.0f;
		if ( (pEvent->iModifiers & XUI_MOD_SHIFT) != 0 ) {
			/* The normal input pump swaps Shift+wheelY into wheelX before dispatch.
			 * Keep wheelY as a fallback for hosts that dispatch events directly. */
			fDX = -((pEvent->fWheelX != 0.0f) ? pEvent->fWheelX : pEvent->fWheelY) *
				pData->fWheelStep;
		} else {
			if ( (pData->iWheelAxis == XUI_WHEEL_AXIS_HORIZONTAL) || (pData->iWheelAxis == XUI_WHEEL_AXIS_BOTH) ) {
				fDX = (pEvent->fWheelX != 0.0f) ? (-pEvent->fWheelX * pData->fWheelStep) : 0.0f;
			}
			if ( (pData->iWheelAxis == XUI_WHEEL_AXIS_VERTICAL) || (pData->iWheelAxis == XUI_WHEEL_AXIS_BOTH) ) {
				fDY = (pEvent->fWheelY != 0.0f) ? (-pEvent->fWheelY * pData->fWheelStep) : 0.0f;
			}
			if ( (pData->iWheelAxis == XUI_WHEEL_AXIS_HORIZONTAL) && (fDX == 0.0f) && (pEvent->fWheelY != 0.0f) ) {
				fDX = -pEvent->fWheelY * pData->fWheelStep;
			}
		}
		fOldX = pData->tModel.fScrollX;
		fOldY = pData->tModel.fScrollY;
		iRet = __xuiScrollFrameSetOffsetDelta(pWidget, pData,
			pData->tModel.fScrollX, pData->tModel.fScrollY,
			(double)fDX, (double)fDY, XUI_SCROLL_FRAME_OFFSET_SILENT);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		if ( !__xuiScrollFrameDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		if ( (pData->tModel.fScrollX != fOldX) || (pData->tModel.fScrollY != fOldY) ) {
			/* The callback can undo the offset without undoing event consumption. */
			__xuiScrollFrameNotify(pWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		return XUI_OK;
	case XUI_EVENT_POINTER_DOWN:
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ||
		     !pData->bContentDragEnabled || (pEvent->iButton != XUI_POINTER_BUTTON_LEFT) ||
		     !__xuiScrollFramePointInRect(tViewportWorld, pEvent->fX, pEvent->fY) ) {
			return XUI_OK;
		}
		if ( pData->bDraggingContent ) {
			return __xuiScrollFramePointerMatches(pData, pEvent) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
		}
		iRet = xuiSetPointerCaptureEx(xuiWidgetGetContext(pWidget), pEvent->iPointerId,
			pEvent->iPointerType, pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiScrollFrameDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ||
		     xuiGetPointerCaptureEx(xuiWidgetGetContext(pWidget), pEvent->iPointerId,
		      pEvent->iPointerType) != pWidget ) {
			if ( xuiGetPointerCaptureEx(xuiWidgetGetContext(pWidget), pEvent->iPointerId,
			     pEvent->iPointerType) == pWidget ) {
				(void)xuiReleasePointerCaptureEx(xuiWidgetGetContext(pWidget),
					pEvent->iPointerId, pEvent->iPointerType, pWidget);
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		pData->bDraggingContent = 1;
		pData->iDragPointerId = pEvent->iPointerId;
		pData->iDragPointerType = pEvent->iPointerType;
		pData->fDragX = pEvent->fX;
		pData->fDragY = pEvent->fY;
		pData->fDragOffsetX = pData->tModel.fScrollX;
		pData->fDragOffsetY = pData->tModel.fScrollY;
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_MOVE:
		if ( !__xuiScrollFramePointerMatches(pData, pEvent) ) {
			return XUI_OK;
		}
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( xuiGetPointerCaptureEx(xuiWidgetGetContext(pWidget), pEvent->iPointerId,
		     pEvent->iPointerType) != pWidget ) {
			__xuiScrollFrameCancelContentDrag(pWidget, pData, 0);
			return XUI_OK;
		}
		fDX = pData->fDragX - pEvent->fX;
		fDY = pData->fDragY - pEvent->fY;
		iRet = __xuiScrollFrameSetOffsetDelta(pWidget, pData,
			pData->fDragOffsetX, pData->fDragOffsetY,
			(double)fDX, (double)fDY, XUI_SCROLL_FRAME_OFFSET_NOTIFY);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_UP:
		if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ||
		     !__xuiScrollFramePointerMatches(pData, pEvent) ) {
			return XUI_OK;
		}
		if ( xuiGetPointerCaptureEx(xuiWidgetGetContext(pWidget), pEvent->iPointerId,
		     pEvent->iPointerType) == pWidget &&
		     xuiWidgetGetEffectiveEnabled(pWidget) &&
		     xuiWidgetGetEffectiveVisible(pWidget) ) {
			fDX = pData->fDragX - pEvent->fX;
			fDY = pData->fDragY - pEvent->fY;
			iRet = __xuiScrollFrameSetOffsetDelta(pWidget, pData,
				pData->fDragOffsetX, pData->fDragOffsetY,
				(double)fDX, (double)fDY, XUI_SCROLL_FRAME_OFFSET_NOTIFY);
			if ( iRet != XUI_OK ) {
				__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
				return iRet;
			}
			if ( !__xuiScrollFrameDataAlive(pWidget, pData) ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( __xuiScrollFramePointerMatches(pData, pEvent) ) {
			__xuiScrollFrameCancelContentDrag(pWidget, pData, 0);
		}
		return XUI_OK;
	case XUI_EVENT_BLUR:
		__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
		return XUI_OK;
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
		}
		return XUI_OK;
	default:
		break;
	}
	return XUI_OK;
}

static void __xuiScrollFrameDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_OVERLAY;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_CLIP;
	pLayout->iMeasureContainment = XUI_MEASURE_CONTAIN_BOTH;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiScrollFrameDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiScrollFrameInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetCancelAction(pWidget, __xuiScrollFrameCancelAction, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_WHEEL, __xuiScrollFrameEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiScrollFrameEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiScrollFrameEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiScrollFrameEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiScrollFrameEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiScrollFrameEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiScrollFrameEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiScrollFrameEvent, NULL);
	return iRet;
}

static int __xuiScrollFrameInitDefaults(xui_scroll_frame_data_t* pData, const xui_scroll_frame_desc_t* pDesc)
{
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pData, 0, sizeof(*pData));
	xuiScrollModelInit(&pData->tModel);
	pData->iPolicyX = (pDesc != NULL && __xuiScrollFramePolicyValid(pDesc->iPolicyX)) ? pDesc->iPolicyX : XUI_SCROLLBAR_POLICY_AUTO;
	pData->iPolicyY = (pDesc != NULL && __xuiScrollFramePolicyValid(pDesc->iPolicyY)) ? pDesc->iPolicyY : XUI_SCROLLBAR_POLICY_AUTO;
	/* FULL is zero, so zero-initialized descs must still resolve to the compact default. */
	pData->iScrollbarMode = __xuiScrollFrameDescWantsFullMode(pDesc) ? XUI_SCROLLBAR_MODE_FULL : XUI_SCROLLBAR_MODE_COMPACT;
	pData->iWheelAxis = (pDesc != NULL && __xuiScrollFrameWheelAxisValid(pDesc->iWheelAxis)) ? pDesc->iWheelAxis : XUI_WHEEL_AXIS_VERTICAL;
	pData->iCornerMode = (pDesc != NULL) ? pDesc->iCornerMode : XUI_SCROLL_FRAME_CORNER_AUTO;
	pData->bContentDragEnabled = (pDesc != NULL) ? (pDesc->bContentDragEnabled != 0) : 0;
	pData->fScrollbarSize = (pDesc != NULL && pDesc->fScrollbarSize > 0.0f) ? pDesc->fScrollbarSize : __xuiScrollFrameDefaultScrollbarSize(pData->iScrollbarMode);
	pData->fMinThumbSize = (pDesc != NULL && pDesc->fMinThumbSize > 0.0f) ? pDesc->fMinThumbSize : 18.0f;
	pData->fButtonSize = (pDesc != NULL && pDesc->fButtonSize > 0.0f) ? pDesc->fButtonSize : 0.0f;
	pData->fWheelStep = (pDesc != NULL && pDesc->fWheelStep > 0.0f) ? pDesc->fWheelStep : 48.0f;
	pData->fViewportWidth = (pDesc != NULL && pDesc->fViewportWidth > 0.0f) ? pDesc->fViewportWidth : XUI_SCROLL_FRAME_DEFAULT_VIEWPORT_WIDTH;
	pData->fViewportHeight = (pDesc != NULL && pDesc->fViewportHeight > 0.0f) ? pDesc->fViewportHeight : XUI_SCROLL_FRAME_DEFAULT_VIEWPORT_HEIGHT;
	pData->iBackgroundColor = (pDesc != NULL && pDesc->iBackgroundColor != 0) ? pDesc->iBackgroundColor : XUI_COLOR_RGBA(0, 0, 0, 0);
	pData->iTrackColor = (pDesc != NULL && pDesc->iTrackColor != 0) ? pDesc->iTrackColor : XUI_COLOR_RGBA(222, 232, 243, 255);
	pData->iThumbColor = (pDesc != NULL && pDesc->iThumbColor != 0) ? pDesc->iThumbColor : XUI_COLOR_RGBA(126, 161, 196, 245);
	pData->iHoverColor = (pDesc != NULL && pDesc->iHoverColor != 0) ? pDesc->iHoverColor : XUI_COLOR_RGBA(76, 136, 204, 250);
	pData->iActiveColor = (pDesc != NULL && pDesc->iActiveColor != 0) ? pDesc->iActiveColor : XUI_COLOR_RGBA(47, 128, 237, 255);
	pData->iFocusColor = (pDesc != NULL && pDesc->iFocusColor != 0) ? pDesc->iFocusColor : XUI_COLOR_RGBA(47, 128, 237, 180);
	pData->iDisabledColor = (pDesc != NULL && pDesc->iDisabledColor != 0) ? pDesc->iDisabledColor : XUI_COLOR_RGBA(181, 190, 204, 135);
	pData->iButtonColor = (pDesc != NULL && pDesc->iButtonColor != 0) ? pDesc->iButtonColor : XUI_COLOR_RGBA(244, 248, 253, 255);
	pData->iButtonIconColor = (pDesc != NULL && pDesc->iButtonIconColor != 0) ? pDesc->iButtonIconColor : XUI_COLOR_RGBA(88, 114, 145, 255);
	pData->iCornerColor = (pDesc != NULL && pDesc->iCornerColor != 0) ? pDesc->iCornerColor : XUI_COLOR_RGBA(232, 239, 248, 255);
	pData->iGripColor = (pDesc != NULL && pDesc->iGripColor != 0) ? pDesc->iGripColor : XUI_COLOR_RGBA(128, 154, 184, 180);
	iRet = xuiScrollModelSetContentSize(&pData->tModel,
		(pDesc != NULL && pDesc->fContentWidth > 0.0f) ? pDesc->fContentWidth : 0.0f,
		(pDesc != NULL && pDesc->fContentHeight > 0.0f) ? pDesc->fContentHeight : 0.0f);
	if ( iRet == XUI_OK ) {
		iRet = xuiScrollModelSetOffset(&pData->tModel,
			(pDesc != NULL) ? pDesc->fOffsetX : 0.0f,
			(pDesc != NULL) ? pDesc->fOffsetY : 0.0f);
	}
	return iRet;
}

static int __xuiScrollFrameCreateChildren(xui_widget pWidget, xui_scroll_frame_data_t* pData)
{
	xui_scrollbar_desc_t tBarDesc;
	int iRet;
	iRet = xuiInternalWidgetCreatePart(pWidget,NULL,&pData->pViewport,NULL);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pData->pViewport,NULL);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetLayoutType(pData->pViewport, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pData->pViewport, XUI_FLOW_ABSOLUTE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pData->pViewport, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pData->pViewport, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pData->pViewport, 0);
	if ( iRet != XUI_OK ) return iRet;

	memset(&tBarDesc, 0, sizeof(tBarDesc));
	tBarDesc.iSize = sizeof(tBarDesc);
	tBarDesc.fMin = 0.0f;
	tBarDesc.fMax = 1.0f;
	tBarDesc.fValue = 0.0f;
	tBarDesc.fPage = 1.0f;
	tBarDesc.fSmallStep = pData->fWheelStep;
	tBarDesc.iOrientation = XUI_ORIENTATION_HORIZONTAL;
	tBarDesc.iMode = pData->iScrollbarMode;
	tBarDesc.iButtonMode = (pData->iScrollbarMode == XUI_SCROLLBAR_MODE_FULL) ? XUI_SCROLLBAR_BUTTONS_AUTO : XUI_SCROLLBAR_BUTTONS_OFF;
	tBarDesc.fThickness = __xuiScrollFrameReserveSize(pData);
	tBarDesc.fMinThumbSize = pData->fMinThumbSize;
	tBarDesc.fButtonSize = pData->fButtonSize;
	tBarDesc.iTrackColor = pData->iTrackColor;
	tBarDesc.iThumbColor = pData->iThumbColor;
	tBarDesc.iHoverColor = pData->iHoverColor;
	tBarDesc.iActiveColor = pData->iActiveColor;
	tBarDesc.iFocusColor = pData->iFocusColor;
	tBarDesc.iDisabledColor = pData->iDisabledColor;
	tBarDesc.iButtonColor = pData->iButtonColor;
	tBarDesc.iButtonIconColor = pData->iButtonIconColor;
	iRet = xuiInternalScrollBarCreatePart(pWidget,&pData->pHBar,&tBarDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pData->pHBar,NULL);
	if ( iRet != XUI_OK ) return iRet;
	tBarDesc.iOrientation = XUI_ORIENTATION_VERTICAL;
	iRet = xuiInternalScrollBarCreatePart(pWidget,&pData->pVBar,&tBarDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pData->pVBar,NULL);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalWidgetCreatePart(pWidget,NULL,&pData->pCorner,NULL);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pData->pCorner,NULL);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetHitTestVisible(pData->pCorner, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayoutType(pData->pCorner, XUI_LAYOUT_MANUAL);
	if ( iRet != XUI_OK ) return iRet;
	/* Wheel input on either owned bar uses the frame's two-axis policy and chaining. */
	iRet = xuiWidgetSetEventHandler(pData->pHBar, XUI_EVENT_POINTER_WHEEL, NULL, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pData->pVBar, XUI_EVENT_POINTER_WHEEL, NULL, NULL);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetChange(pData->pHBar, __xuiScrollFrameHBarChanged, pWidget);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarSetChange(pData->pVBar, __xuiScrollFrameVBarChanged, pWidget);
	return iRet;
}

static int __xuiScrollFrameInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_scroll_frame_data_t* pData;
	const xui_scroll_frame_desc_t* pDesc;
	int iRet;

	(void)pUser;
	pData = (xui_scroll_frame_data_t*)pTypeData;
	pDesc = (const xui_scroll_frame_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiScrollFrameDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiScrollFrameInitDefaults(pData, pDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = __xuiScrollFrameCreateChildren(pWidget, pData);
	if ( iRet == XUI_OK ) iRet = __xuiScrollFrameSyncBarModel(pWidget, pData, &pData->tModel, 1);
	if ( iRet == XUI_OK ) iRet = __xuiScrollFrameInitEvents(pWidget);
	if ( iRet != XUI_OK ) {
		xerror* pFirstError = xrtTakeError();
		if ( pData->pViewport != NULL ) (void)xuiInternalWidgetDestroyPart(pWidget,pData->pViewport);
		if ( pData->pHBar != NULL ) (void)xuiInternalWidgetDestroyPart(pWidget,pData->pHBar);
		if ( pData->pVBar != NULL ) (void)xuiInternalWidgetDestroyPart(pWidget,pData->pVBar);
		if ( pData->pCorner != NULL ) (void)xuiInternalWidgetDestroyPart(pWidget,pData->pCorner);
		xrtErrorFree(xrtTakeError());
		xrtSetErrorTake(pFirstError);
	}
	return iRet;
}

static void __xuiScrollFrameDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_scroll_frame_data_t* pData;

	(void)pWidget;
	(void)pUser;
	pData = (xui_scroll_frame_data_t*)pTypeData;
	if ( pData != NULL ) {
		__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
		memset(pData, 0, sizeof(*pData));
	}
}

XUI_API xui_widget_type xuiScrollFrameGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "scrollframe");
	if ( pType != NULL ) {
		__xuiScrollFrameRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "scrollframe";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_scroll_frame_data_t);
	tDesc.onInit = __xuiScrollFrameInit;
	tDesc.onDestroy = __xuiScrollFrameDestroy;
	tDesc.onContentMeasure = __xuiScrollFrameContentMeasure;
	tDesc.onLayoutChildren = __xuiScrollFrameLayoutChildren;
	tDesc.onLayoutComplete = __xuiScrollFrameLayoutComplete;
	tDesc.onCacheRender = __xuiScrollFrameCacheRender;
	__xuiScrollFrameDefaultLayout(&tDesc.tLayout);
	__xuiScrollFrameDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiScrollFrameRegisterStyleProperties(pContext, pType);
	pType->pAccessibleAdapter = &g_xuiScrollFrameAccessible;
	return pType;
}

static int __xuiScrollFrameCreateWithOwner(xui_context pContext, xui_widget* ppWidget, const xui_scroll_frame_desc_t* pDesc,xui_widget pNativeOwner)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) ||
	     !__xuiScrollFrameDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiScrollFrameGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return (pNativeOwner ? xuiInternalWidgetCreatePart(pNativeOwner,pType,ppWidget,pDesc) : xuiWidgetCreateTyped(pContext,pType,ppWidget,pDesc));
}

XUI_API int xuiScrollFrameCreate(xui_context pContext, xui_widget* ppWidget, const xui_scroll_frame_desc_t* pDesc)
{return __xuiScrollFrameCreateWithOwner(pContext,ppWidget,pDesc,NULL);}
int xuiInternalScrollFrameCreatePart(xui_widget pOwner,xui_widget* ppWidget,const xui_scroll_frame_desc_t* pDesc)
{
    if(ppWidget)*ppWidget=NULL;
    if(!xuiInternalWidgetIsValid(pOwner) || !ppWidget)return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=xuiWidgetGetContext(pOwner);
    xuiInternalOperationEnter(context);
    int status=__xuiScrollFrameCreateWithOwner(context,ppWidget,pDesc,pOwner);
    xuiInternalOperationLeave(context);
    return status;
}


XUI_API int xuiScrollFrameSetChangeOwned(xui_widget pWidget, xui_scroll_frame_change_proc onChange, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onChange, onChange != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiScrollFrameSetChange(xui_widget pWidget, xui_scroll_frame_change_proc onChange, void* pUser)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onChange) )
		return xuiScrollFrameSetChangeOwned(pWidget, onChange, pUser, NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API xui_scroll_model_t* xuiScrollFrameGetModel(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? &pData->tModel : NULL;
}

XUI_API int xuiScrollFrameGetScrollSnapshot(xui_widget pWidget, xui_scroll_model_t* pSnapshot)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL || pSnapshot == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pSnapshot = pData->tModel;
	return XUI_OK;
}

XUI_API xui_widget xuiScrollFrameGetViewportWidget(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->pViewport : NULL;
}

XUI_API xui_widget xuiScrollFrameGetHScrollBarWidget(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->pHBar : NULL;
}

XUI_API xui_widget xuiScrollFrameGetVScrollBarWidget(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->pVBar : NULL;
}

XUI_API xui_widget xuiScrollFrameGetCornerWidget(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->pCorner : NULL;
}

XUI_API int xuiScrollFrameSetContentSize(xui_widget pWidget, float fWidth, float fHeight)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	xui_context pContext;
	xui_scroll_model_t tModel;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tModel.fContentWidth == fWidth && pData->tModel.fContentHeight == fHeight ) return XUI_OK;
	tModel = pData->tModel;
	iRet = xuiScrollModelSetContentSize(&tModel, fWidth, fHeight);
	if ( iRet != XUI_OK ) return iRet;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = xuiInternalWidgetInvalidateArrange(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = __xuiScrollFrameSyncBarModel(pWidget, pData, &tModel, 1);
	if ( iRet == XUI_OK ) {
		if ( __xuiScrollFrameDataAlive(pWidget, pData) ) {
			__xuiScrollFramePublishModel(pWidget, pData, &tModel);
			__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
		} else {
			iRet = XUI_ERROR_INVALID_STATE;
		}
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiScrollFrameGetContentSize(xui_widget pWidget, float* pWidth, float* pHeight)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollModelGetContentSize(&pData->tModel, pWidth, pHeight);
}

XUI_API int xuiScrollFrameSetViewportHint(xui_widget pWidget, float fWidth, float fHeight)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	int iRet;
	if ( pData == NULL || fWidth <= 0.0f || fHeight <= 0.0f ||
	     fWidth > XUI_LAYOUT_UNBOUNDED || fHeight > XUI_LAYOUT_UNBOUNDED ||
	     fWidth != fWidth || fHeight != fHeight ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->fViewportWidth == fWidth && pData->fViewportHeight == fHeight ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
	pData->fViewportWidth = fWidth;
	pData->fViewportHeight = fHeight;
	return XUI_OK;
}

XUI_API int xuiScrollFrameGetViewportHint(xui_widget pWidget, float* pWidth, float* pHeight)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pWidth != NULL ) *pWidth = pData->fViewportWidth;
	if ( pHeight != NULL ) *pHeight = pData->fViewportHeight;
	return XUI_OK;
}

XUI_API int xuiScrollFrameSetOffset(xui_widget pWidget, float fOffsetX, float fOffsetY)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return __xuiScrollFrameSetOffsetInternal(pWidget, pData, fOffsetX, fOffsetY,
		XUI_SCROLL_FRAME_OFFSET_REQUEST);
}

XUI_API int xuiScrollFrameScrollBy(xui_widget pWidget, float fDeltaX, float fDeltaY)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL || !isfinite(fDeltaX) || !isfinite(fDeltaY) ||
	     fDeltaX < -XUI_LAYOUT_UNBOUNDED || fDeltaX > XUI_LAYOUT_UNBOUNDED ||
	     fDeltaY < -XUI_LAYOUT_UNBOUNDED || fDeltaY > XUI_LAYOUT_UNBOUNDED ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiScrollFrameSetOffsetDelta(pWidget, pData,
		pData->tModel.fScrollX, pData->tModel.fScrollY,
		(double)fDeltaX, (double)fDeltaY, XUI_SCROLL_FRAME_OFFSET_CANCEL_DRAG);
}

XUI_API int xuiScrollFrameGetOffset(xui_widget pWidget, float* pOffsetX, float* pOffsetY)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollModelGetOffset(&pData->tModel, pOffsetX, pOffsetY);
}

XUI_API int xuiScrollFrameEnsureRectVisible(xui_widget pWidget, xui_rect_t tContentRect)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	xui_scroll_model_t tModel;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	tModel = pData->tModel;
	iRet = xuiScrollModelEnsureRectVisible(&tModel, tContentRect);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiScrollFrameApplyOffset(pWidget, pData, &tModel, XUI_SCROLL_FRAME_OFFSET_CANCEL_DRAG, (xui_vec2_t){0});
}

XUI_API int xuiScrollFrameSetScrollbarPolicy(xui_widget pWidget, int iPolicyX, int iPolicyY)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiScrollFramePolicyValid(iPolicyX) || !__xuiScrollFramePolicyValid(iPolicyY) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iPolicyX == iPolicyX && pData->iPolicyY == iPolicyY ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
	pData->iPolicyX = iPolicyX;
	pData->iPolicyY = iPolicyY;
	return XUI_OK;
}

XUI_API int xuiScrollFrameGetScrollbarPolicy(xui_widget pWidget, int* pPolicyX, int* pPolicyY)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pPolicyX != NULL ) *pPolicyX = pData->iPolicyX;
	if ( pPolicyY != NULL ) *pPolicyY = pData->iPolicyY;
	return XUI_OK;
}

XUI_API int xuiScrollFrameSetScrollbarMode(xui_widget pWidget, int iMode)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	float fOldDefaultSize;
	float fOldSize;
	int iOldMode;
	int iRet;
	if ( (pData == NULL) || !__xuiScrollFrameModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iScrollbarMode == iMode ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	iOldMode = pData->iScrollbarMode;
	fOldSize = pData->fScrollbarSize;
	fOldDefaultSize = __xuiScrollFrameDefaultScrollbarSize(pData->iScrollbarMode);
	if ( pData->fScrollbarSize <= 0.0f || pData->fScrollbarSize == fOldDefaultSize ) {
		pData->fScrollbarSize = __xuiScrollFrameDefaultScrollbarSize(iMode);
	}
	pData->iScrollbarMode = iMode;
	iRet = __xuiScrollFrameApplyBarStyle(pData);
	if ( iRet != XUI_OK ) {
		pData->iScrollbarMode = iOldMode;
		pData->fScrollbarSize = fOldSize;
		(void)__xuiScrollFrameApplyBarStyle(pData);
		return iRet;
	}
	__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
	return XUI_OK;
}

XUI_API int xuiScrollFrameGetScrollbarMode(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->iScrollbarMode : XUI_SCROLLBAR_MODE_COMPACT;
}

XUI_API int xuiScrollFrameSetWheelAxis(xui_widget pWidget, int iAxis)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( (pData == NULL) || !__xuiScrollFrameWheelAxisValid(iAxis) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iWheelAxis == iAxis ) return XUI_OK;
	pData->iWheelAxis = iAxis;
	return XUI_OK;
}

XUI_API int xuiScrollFrameGetWheelAxis(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->iWheelAxis : XUI_WHEEL_AXIS_VERTICAL;
}

XUI_API int xuiScrollFrameSetWheelStep(xui_widget pWidget, float fStep)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	float fOldHSmall;
	float fOldHLarge;
	float fOldVSmall;
	float fOldVLarge;
	int iRet;
	if ( (pData == NULL) || !isfinite(fStep) || (fStep <= 0.0f) ||
	     (fStep > XUI_LAYOUT_UNBOUNDED) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fWheelStep == fStep ) return XUI_OK;
	iRet = xuiScrollBarGetSteps(pData->pHBar, &fOldHSmall, &fOldHLarge);
	if ( iRet == XUI_OK ) iRet = xuiScrollBarGetSteps(pData->pVBar, &fOldVSmall, &fOldVLarge);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiScrollBarSetSteps(pData->pHBar, fStep, pData->tViewportRect.fW);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiScrollBarSetSteps(pData->pVBar, fStep, pData->tViewportRect.fH);
	if ( iRet != XUI_OK ) {
		(void)xuiScrollBarSetSteps(pData->pHBar, fOldHSmall, fOldHLarge);
		(void)xuiScrollBarSetSteps(pData->pVBar, fOldVSmall, fOldVLarge);
		return iRet;
	}
	pData->fWheelStep = fStep;
	return XUI_OK;
}

XUI_API float xuiScrollFrameGetWheelStep(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->fWheelStep : 0.0f;
}

XUI_API int xuiScrollFrameSetContentDragEnabled(xui_widget pWidget, int bEnabled)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	int bValue;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bValue = bEnabled ? 1 : 0;
	if ( pData->bContentDragEnabled == bValue ) return XUI_OK;
	pData->bContentDragEnabled = bValue;
	if ( !bValue ) __xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
	return XUI_OK;
}

XUI_API int xuiScrollFrameIsContentDragEnabled(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->bContentDragEnabled : 0;
}

XUI_API int xuiScrollFrameSetCornerMode(xui_widget pWidget, int iMode)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiScrollFrameCornerModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iCornerMode == iMode ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
	pData->iCornerMode = iMode;
	return XUI_OK;
}

XUI_API int xuiScrollFrameGetCornerMode(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->iCornerMode : XUI_SCROLL_FRAME_CORNER_AUTO;
}

XUI_API int xuiScrollFrameSetMetrics(xui_widget pWidget, float fScrollbarSize, float fMinThumbSize, float fButtonSize)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	float fOldScrollbarSize;
	float fOldMinThumbSize;
	float fOldButtonSize;
	int iRet;
	if ( (pData == NULL) || !isfinite(fScrollbarSize) || !isfinite(fMinThumbSize) ||
	     !isfinite(fButtonSize) || (fScrollbarSize < 0.0f) || (fMinThumbSize < 0.0f) ||
	     (fButtonSize < 0.0f) || (fScrollbarSize > XUI_LAYOUT_UNBOUNDED) ||
	     (fMinThumbSize > XUI_LAYOUT_UNBOUNDED) || (fButtonSize > XUI_LAYOUT_UNBOUNDED) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fScrollbarSize = (fScrollbarSize > 0.0f) ? fScrollbarSize : __xuiScrollFrameDefaultScrollbarSize(pData->iScrollbarMode);
	fMinThumbSize = (fMinThumbSize > 0.0f) ? fMinThumbSize : 18.0f;
	if ( pData->fScrollbarSize == fScrollbarSize && pData->fMinThumbSize == fMinThumbSize &&
	     pData->fButtonSize == fButtonSize ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	fOldScrollbarSize = pData->fScrollbarSize;
	fOldMinThumbSize = pData->fMinThumbSize;
	fOldButtonSize = pData->fButtonSize;
	pData->fScrollbarSize = fScrollbarSize;
	pData->fMinThumbSize = fMinThumbSize;
	pData->fButtonSize = fButtonSize;
	iRet = __xuiScrollFrameApplyBarStyle(pData);
	if ( iRet != XUI_OK ) {
		pData->fScrollbarSize = fOldScrollbarSize;
		pData->fMinThumbSize = fOldMinThumbSize;
		pData->fButtonSize = fOldButtonSize;
		(void)__xuiScrollFrameApplyBarStyle(pData);
		return iRet;
	}
	__xuiScrollFrameCancelContentDrag(pWidget, pData, 1);
	return XUI_OK;
}

XUI_API int xuiScrollFrameGetMetrics(xui_widget pWidget, float* pScrollbarSize, float* pMinThumbSize, float* pButtonSize)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pScrollbarSize != NULL ) *pScrollbarSize = pData->fScrollbarSize;
	if ( pMinThumbSize != NULL ) *pMinThumbSize = pData->fMinThumbSize;
	if ( pButtonSize != NULL ) *pButtonSize = pData->fButtonSize;
	return XUI_OK;
}

XUI_API int xuiScrollFrameSetBackgroundColor(xui_widget pWidget, uint32_t iColor)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iBackgroundColor == iColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iBackgroundColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiScrollFrameGetBackgroundColor(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->iBackgroundColor : 0u;
}

XUI_API int xuiScrollFrameSetColors(xui_widget pWidget, uint32_t iTrack, uint32_t iThumb, uint32_t iHover, uint32_t iActive, uint32_t iFocus, uint32_t iDisabled)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	uint32_t iOldTrack;
	uint32_t iOldThumb;
	uint32_t iOldHover;
	uint32_t iOldActive;
	uint32_t iOldFocus;
	uint32_t iOldDisabled;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iTrackColor == iTrack && pData->iThumbColor == iThumb &&
	     pData->iHoverColor == iHover && pData->iActiveColor == iActive &&
	     pData->iFocusColor == iFocus && pData->iDisabledColor == iDisabled ) return XUI_OK;
	iRet = xuiInternalWidgetInvalidatePaintIfNeeded(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	iOldTrack = pData->iTrackColor;
	iOldThumb = pData->iThumbColor;
	iOldHover = pData->iHoverColor;
	iOldActive = pData->iActiveColor;
	iOldFocus = pData->iFocusColor;
	iOldDisabled = pData->iDisabledColor;
	pData->iTrackColor = iTrack;
	pData->iThumbColor = iThumb;
	pData->iHoverColor = iHover;
	pData->iActiveColor = iActive;
	pData->iFocusColor = iFocus;
	pData->iDisabledColor = iDisabled;
	iRet = __xuiScrollFrameApplyBarStyle(pData);
	if ( iRet != XUI_OK ) {
		pData->iTrackColor = iOldTrack;
		pData->iThumbColor = iOldThumb;
		pData->iHoverColor = iOldHover;
		pData->iActiveColor = iOldActive;
		pData->iFocusColor = iOldFocus;
		pData->iDisabledColor = iOldDisabled;
		(void)__xuiScrollFrameApplyBarStyle(pData);
	}
	return iRet;
}

XUI_API int xuiScrollFrameGetColors(xui_widget pWidget, uint32_t* pTrack, uint32_t* pThumb, uint32_t* pHover, uint32_t* pActive, uint32_t* pFocus, uint32_t* pDisabled)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pTrack != NULL ) *pTrack = pData->iTrackColor;
	if ( pThumb != NULL ) *pThumb = pData->iThumbColor;
	if ( pHover != NULL ) *pHover = pData->iHoverColor;
	if ( pActive != NULL ) *pActive = pData->iActiveColor;
	if ( pFocus != NULL ) *pFocus = pData->iFocusColor;
	if ( pDisabled != NULL ) *pDisabled = pData->iDisabledColor;
	return XUI_OK;
}

XUI_API int xuiScrollFrameSetButtonColors(xui_widget pWidget, uint32_t iButton, uint32_t iIcon)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	uint32_t iOldButton;
	uint32_t iOldIcon;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iButtonColor == iButton && pData->iButtonIconColor == iIcon ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	iOldButton = pData->iButtonColor;
	iOldIcon = pData->iButtonIconColor;
	pData->iButtonColor = iButton;
	pData->iButtonIconColor = iIcon;
	iRet = __xuiScrollFrameApplyBarStyle(pData);
	if ( iRet != XUI_OK ) {
		pData->iButtonColor = iOldButton;
		pData->iButtonIconColor = iOldIcon;
		(void)__xuiScrollFrameApplyBarStyle(pData);
	}
	return iRet;
}

XUI_API int xuiScrollFrameGetButtonColors(xui_widget pWidget, uint32_t* pButton, uint32_t* pIcon)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pButton != NULL ) *pButton = pData->iButtonColor;
	if ( pIcon != NULL ) *pIcon = pData->iButtonIconColor;
	return XUI_OK;
}

XUI_API int xuiScrollFrameSetCornerColors(xui_widget pWidget, uint32_t iCorner, uint32_t iGrip)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iCornerColor == iCorner && pData->iGripColor == iGrip ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iCornerColor = iCorner;
	pData->iGripColor = iGrip;
	return XUI_OK;
}

XUI_API int xuiScrollFrameGetCornerColors(xui_widget pWidget, uint32_t* pCorner, uint32_t* pGrip)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pCorner != NULL ) *pCorner = pData->iCornerColor;
	if ( pGrip != NULL ) *pGrip = pData->iGripColor;
	return XUI_OK;
}

XUI_API xui_rect_t xuiScrollFrameGetViewportRect(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->tViewportRect : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API xui_rect_t xuiScrollFrameGetHScrollBarRect(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->tHBarRect : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API xui_rect_t xuiScrollFrameGetVScrollBarRect(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->tVBarRect : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API xui_rect_t xuiScrollFrameGetCornerRect(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->tCornerRect : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API int xuiScrollFrameIsHScrollBarVisible(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->bShowH : 0;
}

XUI_API int xuiScrollFrameIsVScrollBarVisible(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->bShowV : 0;
}

XUI_API int xuiScrollFrameIsCornerVisible(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->bShowCorner : 0;
}

XUI_API int xuiScrollFrameGetChangeCount(xui_widget pWidget)
{
	xui_scroll_frame_data_t* pData = __xuiScrollFrameGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
