#include "xui_config.h"
#if XUI_ENABLE_POPUP
#include "xui_internal.h"
#include "xui_box.h"

#include <limits.h>
#include <string.h>

typedef struct xui_popup_data_t {
	xui_widget pWidget;
	struct xui_popup_data_t* pNext;
	xui_widget pOwner;
	xui_widget pOwnerRestore;
	xui_widget pPanel;
	xui_widget pBackdropVisual;
	xui_widget pScrollView;
	xui_widget pContent;
	xui_widget pFocusRestore;
	xui_widget pCustomFocus;
	xui_popup_change_proc onChange;
	void* pChangeUser;
	xui_rect_t tAnchorRect;
	xui_rect_t tPopupRect;
	xui_rect_t tPanelLocalRect;
	xui_rect_t tAppliedAnchorRect;
	int bAnchorRectSet;
	int bOpen;
	int bModal;
	int bConsumeInside;
	int bMatchOwnerWidth;
	int bShield;
	int bFocusRestoreExplicit;
	int bFocusRestorePending;
	int bCloseOnDetach;
	int bPlacementValid;
	int iAppliedViewportWidth;
	int iAppliedViewportHeight;
	int iAnchor;
	int iDirection;
	int iOutsidePolicy;
	int iOwnerPolicy;
	int iEscapePolicy;
	int iFocusPolicy;
	int iScrollbarMode;
	int iChangeCount;
	uint64_t iOpenRevision;
	uint64_t iOwnerRevision;
	float fContentWidth;
	float fContentHeight;
	float fResolvedContentWidth;
	float fResolvedContentHeight;
	float fMaxWidth;
	float fMaxHeight;
	float fGap;
	float fOffsetX;
	float fOffsetY;
	float fMargin;
	float fPadding;
	float fBorderWidth;
	float fShadowSize;
	float fScrollbarSize;
	uint32_t iPanelColor;
	uint32_t iBorderColor;
	uint32_t iShadowColor;
	uint32_t iBackdropColor;
	uint32_t iTrackColor;
	uint32_t iThumbColor;
	uint32_t iHoverColor;
	uint32_t iActiveColor;
	uint32_t iFocusColor;
	uint32_t iDisabledColor;
	uint32_t arrScrollBase[10], arrScrollApplied[10];
	uint32_t iScrollStyleMask;
	int bColorPaintReady;
	uint32_t iColorStyleHash;
	float fRadius;
} xui_popup_data_t;

static int __xuiPopupSetOpenInternal(xui_widget pWidget, xui_popup_data_t* pData, int bOpen, int bNotify);
static void __xuiPopupSubtreeUnavailable(xui_context pContext, xui_widget pWidget);
static int __xuiPopupLayoutChanged(xui_context pContext);
static int __xuiPopupOperationCurrent(xui_context pContext, xui_widget pWidget,
	xui_popup_data_t* pData, uint64_t iRevision);
static int __xuiPopupFloatValid(float fValue);
static int __xuiPopupAnchorValid(int iAnchor);
static int __xuiPopupDirectionValid(int iDirection);
static int __xuiPopupOutsidePolicyValid(int iPolicy);
static int __xuiPopupOwnerPolicyValid(int iPolicy);
static int __xuiPopupEscapePolicyValid(int iPolicy);
static int __xuiPopupFocusPolicyValid(int iPolicy);
static int __xuiPopupScrollbarModeValid(int iMode);
static int __xuiPopupMetricsValid(float fPadding, float fBorderWidth, float fShadowSize);

static int __xuiPopupDescValid(const xui_popup_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( pDesc->iSize != 0 && pDesc->iSize < sizeof(*pDesc) ) return 0;
	if ( !__xuiPopupFloatValid(pDesc->fContentWidth) || pDesc->fContentWidth < 0.0f ||
	     !__xuiPopupFloatValid(pDesc->fContentHeight) || pDesc->fContentHeight < 0.0f ||
	     !__xuiPopupFloatValid(pDesc->fMaxWidth) || pDesc->fMaxWidth < 0.0f ||
	     !__xuiPopupFloatValid(pDesc->fMaxHeight) || pDesc->fMaxHeight < 0.0f ||
	     !__xuiPopupFloatValid(pDesc->fGap) || pDesc->fGap < 0.0f ||
	     !__xuiPopupFloatValid(pDesc->fOffsetX) || !__xuiPopupFloatValid(pDesc->fOffsetY) ||
	     !__xuiPopupFloatValid(pDesc->fMargin) || pDesc->fMargin < 0.0f ||
	     !__xuiPopupFloatValid(pDesc->fPadding) || pDesc->fPadding < 0.0f ||
	     !__xuiPopupFloatValid(pDesc->fBorderWidth) || pDesc->fBorderWidth < 0.0f ||
	     !__xuiPopupFloatValid(pDesc->fShadowSize) || pDesc->fShadowSize < 0.0f ||
	     !__xuiPopupFloatValid(pDesc->fScrollbarSize) || pDesc->fScrollbarSize < 0.0f ) return 0;
	if ( !__xuiPopupMetricsValid(pDesc->fPadding, pDesc->fBorderWidth,
	     pDesc->fShadowSize) ) return 0;
	if ( !__xuiPopupAnchorValid(pDesc->iAnchor) ||
	     !__xuiPopupDirectionValid(pDesc->iDirection) ||
	     !__xuiPopupOutsidePolicyValid(pDesc->iOutsidePolicy) ||
	     !__xuiPopupOwnerPolicyValid(pDesc->iOwnerPolicy) ||
	     !__xuiPopupEscapePolicyValid(pDesc->iEscapePolicy) ||
	     !__xuiPopupFocusPolicyValid(pDesc->iFocusPolicy) ||
	     !__xuiPopupScrollbarModeValid(pDesc->iScrollbarMode) ) return 0;
	return pDesc->iScrollbarMode != XUI_SCROLLBAR_MODE_COMPACT ||
	       pDesc->fScrollbarSize <= 8.0f;
}

static uint32_t __xuiPopupAlpha(uint32_t iColor)
{
	return iColor & 0xFFu;
}

static uint32_t __xuiPopupStyleColor(xui_widget pWidget, const char* sName, uint32_t iBase)
{
	xui_style_property_t tProperty;
	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	if ( xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty) == XUI_OK &&
		tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) return tProperty.tValue.iColor;
	return iBase;
}

static void __xuiPopupRegisterColors(xui_context pContext, xui_widget_type pType)
{
	xuiInternalRegisterRadius(pContext, pType, "popup.radius");
	static const char* arrNames[] = {
		"popup.panel.color", "popup.border.color", "popup.shadow.color", "popup.backdrop.color",
		"popup.scrollbar.track.color", "popup.scrollbar.thumb.color", "popup.scrollbar.hover.color",
		"popup.scrollbar.active.color", "popup.scrollbar.focus.color", "popup.scrollbar.disabled.color",
		"popup.scrollbar.button.color", "popup.scrollbar.button.icon_color", "popup.scrollbar.corner.color", "popup.scrollbar.grip.color"
	};
	xui_style_property_info_t tInfo;
	size_t i;
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.pWidgetType = pType;
	tInfo.iValueType = XUI_STYLE_VALUE_COLOR;
	tInfo.iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	/* Internal panel caches depend on the shell's paint properties. */
	tInfo.iFlags = XUI_STYLE_PROPERTY_INHERITED;
	for ( i = 0; i < sizeof(arrNames) / sizeof(arrNames[0]); ++i ) {
		tInfo.sName = arrNames[i];
		(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
	}
}

static float __xuiPopupMin(float fA, float fB)
{
	return (fA < fB) ? fA : fB;
}

static float __xuiPopupMax(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static float __xuiPopupClamp(float fValue, float fMin, float fMax)
{
	if ( fMax < fMin ) {
		return fMin;
	}
	if ( fValue < fMin ) {
		return fMin;
	}
	if ( fValue > fMax ) {
		return fMax;
	}
	return fValue;
}

static int __xuiPopupFloatValid(float fValue)
{
	return (fValue == fValue) && (fValue >= -XUI_CONTEXT_MAX_VIEWPORT) && (fValue <= XUI_CONTEXT_MAX_VIEWPORT);
}

static int __xuiPopupAnchorValid(int iAnchor)
{
	return (iAnchor >= XUI_POPUP_ANCHOR_BOTTOM_LEFT) && (iAnchor <= XUI_POPUP_ANCHOR_FIXED);
}

static int __xuiPopupDirectionValid(int iDirection)
{
	return (iDirection >= XUI_POPUP_DIRECTION_RIGHT_DOWN) && (iDirection <= XUI_POPUP_DIRECTION_LEFT_UP);
}

static int __xuiPopupOutsidePolicyValid(int iPolicy)
{
	return (iPolicy >= XUI_POPUP_OUTSIDE_CLOSE) && (iPolicy <= XUI_POPUP_OUTSIDE_CONSUME);
}

static int __xuiPopupOwnerPolicyValid(int iPolicy)
{
	return (iPolicy >= XUI_POPUP_OWNER_PASSTHROUGH) && (iPolicy <= XUI_POPUP_OWNER_CONSUME);
}

static int __xuiPopupEscapePolicyValid(int iPolicy)
{
	return (iPolicy >= XUI_POPUP_ESCAPE_CLOSE) && (iPolicy <= XUI_POPUP_ESCAPE_IGNORE);
}

static int __xuiPopupFocusPolicyValid(int iPolicy)
{
	return (iPolicy >= XUI_POPUP_FOCUS_POPUP) && (iPolicy <= XUI_POPUP_FOCUS_CUSTOM);
}

static int __xuiPopupScrollbarModeValid(int iMode)
{
	return (iMode == XUI_SCROLLBAR_MODE_FULL) || (iMode == XUI_SCROLLBAR_MODE_COMPACT);
}

static int __xuiPopupMetricsValid(float fPadding, float fBorderWidth, float fShadowSize)
{
	double fExtent;

	if ( !__xuiPopupFloatValid(fPadding) || !__xuiPopupFloatValid(fBorderWidth) ||
	     !__xuiPopupFloatValid(fShadowSize) || fPadding < 0.0f ||
	     fBorderWidth < 0.0f || fShadowSize < 0.0f ) return 0;
	fExtent = ((double)fPadding + (double)fBorderWidth) * 2.0 + (double)fShadowSize;
	return fExtent <= (double)XUI_CONTEXT_MAX_VIEWPORT;
}

static int __xuiPopupRectSame(xui_rect_t tA, xui_rect_t tB)
{
	return tA.fX == tB.fX && tA.fY == tB.fY &&
		tA.fW == tB.fW && tA.fH == tB.fH;
}

static xui_popup_data_t* __xuiPopupGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return NULL;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "popup");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_popup_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiPopupRectContains(xui_rect_t tRect, float fX, float fY)
{
	return (fX >= tRect.fX) &&
	       (fY >= tRect.fY) &&
	       (fX < (tRect.fX + tRect.fW)) &&
	       (fY < (tRect.fY + tRect.fH));
}

static int __xuiPopupRectFits(xui_rect_t tRect, float fWindowW, float fWindowH, float fMargin)
{
	return (tRect.fX >= fMargin) &&
	       (tRect.fY >= fMargin) &&
	       ((tRect.fX + tRect.fW) <= (fWindowW - fMargin)) &&
	       ((tRect.fY + tRect.fH) <= (fWindowH - fMargin));
}

static int __xuiPopupFlipVertical(int iDirection)
{
	switch ( iDirection ) {
	case XUI_POPUP_DIRECTION_RIGHT_DOWN: return XUI_POPUP_DIRECTION_RIGHT_UP;
	case XUI_POPUP_DIRECTION_RIGHT_UP: return XUI_POPUP_DIRECTION_RIGHT_DOWN;
	case XUI_POPUP_DIRECTION_LEFT_DOWN: return XUI_POPUP_DIRECTION_LEFT_UP;
	case XUI_POPUP_DIRECTION_LEFT_UP: return XUI_POPUP_DIRECTION_LEFT_DOWN;
	default: return XUI_POPUP_DIRECTION_RIGHT_DOWN;
	}
}

static int __xuiPopupFlipHorizontal(int iDirection)
{
	switch ( iDirection ) {
	case XUI_POPUP_DIRECTION_RIGHT_DOWN: return XUI_POPUP_DIRECTION_LEFT_DOWN;
	case XUI_POPUP_DIRECTION_RIGHT_UP: return XUI_POPUP_DIRECTION_LEFT_UP;
	case XUI_POPUP_DIRECTION_LEFT_DOWN: return XUI_POPUP_DIRECTION_RIGHT_DOWN;
	case XUI_POPUP_DIRECTION_LEFT_UP: return XUI_POPUP_DIRECTION_RIGHT_UP;
	default: return XUI_POPUP_DIRECTION_RIGHT_DOWN;
	}
}

static int __xuiPopupFlipAnchorVertical(int iAnchor)
{
	switch ( iAnchor ) {
	case XUI_POPUP_ANCHOR_BOTTOM_LEFT: return XUI_POPUP_ANCHOR_TOP_LEFT;
	case XUI_POPUP_ANCHOR_BOTTOM_RIGHT: return XUI_POPUP_ANCHOR_TOP_RIGHT;
	case XUI_POPUP_ANCHOR_TOP_LEFT: return XUI_POPUP_ANCHOR_BOTTOM_LEFT;
	case XUI_POPUP_ANCHOR_TOP_RIGHT: return XUI_POPUP_ANCHOR_BOTTOM_RIGHT;
	default: return iAnchor;
	}
}

static int __xuiPopupFlipAnchorHorizontal(int iAnchor)
{
	switch ( iAnchor ) {
	case XUI_POPUP_ANCHOR_BOTTOM_LEFT: return XUI_POPUP_ANCHOR_BOTTOM_RIGHT;
	case XUI_POPUP_ANCHOR_BOTTOM_RIGHT: return XUI_POPUP_ANCHOR_BOTTOM_LEFT;
	case XUI_POPUP_ANCHOR_TOP_LEFT: return XUI_POPUP_ANCHOR_TOP_RIGHT;
	case XUI_POPUP_ANCHOR_TOP_RIGHT: return XUI_POPUP_ANCHOR_TOP_LEFT;
	default: return iAnchor;
	}
}

static xui_vec2_t __xuiPopupAnchorPoint(xui_rect_t tAnchor, int iAnchor)
{
	xui_vec2_t tPoint;

	switch ( iAnchor ) {
	case XUI_POPUP_ANCHOR_BOTTOM_RIGHT:
		tPoint.fX = tAnchor.fX + tAnchor.fW;
		tPoint.fY = tAnchor.fY + tAnchor.fH;
		break;
	case XUI_POPUP_ANCHOR_TOP_LEFT:
		tPoint.fX = tAnchor.fX;
		tPoint.fY = tAnchor.fY;
		break;
	case XUI_POPUP_ANCHOR_TOP_RIGHT:
		tPoint.fX = tAnchor.fX + tAnchor.fW;
		tPoint.fY = tAnchor.fY;
		break;
	case XUI_POPUP_ANCHOR_CURSOR:
	case XUI_POPUP_ANCHOR_FIXED:
		tPoint.fX = tAnchor.fX;
		tPoint.fY = tAnchor.fY;
		break;
	case XUI_POPUP_ANCHOR_BOTTOM_LEFT:
	default:
		tPoint.fX = tAnchor.fX;
		tPoint.fY = tAnchor.fY + tAnchor.fH;
		break;
	}
	return tPoint;
}

static xui_rect_t __xuiPopupRectFrom(xui_vec2_t tPoint, float fWidth, float fHeight, float fGap, int iDirection)
{
	xui_rect_t tRect;

	tRect.fW = fWidth;
	tRect.fH = fHeight;
	switch ( iDirection ) {
	case XUI_POPUP_DIRECTION_RIGHT_UP:
		tRect.fX = tPoint.fX;
		tRect.fY = tPoint.fY - fGap - fHeight;
		break;
	case XUI_POPUP_DIRECTION_LEFT_DOWN:
		tRect.fX = tPoint.fX - fWidth;
		tRect.fY = tPoint.fY + fGap;
		break;
	case XUI_POPUP_DIRECTION_LEFT_UP:
		tRect.fX = tPoint.fX - fWidth;
		tRect.fY = tPoint.fY - fGap - fHeight;
		break;
	case XUI_POPUP_DIRECTION_RIGHT_DOWN:
	default:
		tRect.fX = tPoint.fX;
		tRect.fY = tPoint.fY + fGap;
		break;
	}
	return tRect;
}

static int __xuiPopupReferenceValid(xui_widget pWidget, xui_widget pOwner, int bOwner)
{
	xui_widget pScan;
	xui_widget pSlow = pOwner;
	xui_widget pFast = pOwner;

	for ( pScan = pOwner; pScan != NULL; pScan = xuiInternalInputFocusParent(pScan) ) {
		if ( !xuiInternalWidgetIsValid(pScan) || (bOwner && pScan == pWidget) || pScan->bInteractionCancelling ||
			pScan->pContext != pWidget->pContext ) return 0;
		pSlow = xuiInternalInputFocusParent(pSlow);
		pFast = xuiInternalInputFocusParent(xuiInternalInputFocusParent(pFast));
		if ( pSlow != NULL && pSlow == pFast ) return 0;
	}
	return 1;
}

static int __xuiPopupOwnerAvailable(const xui_popup_data_t* pData)
{
	xui_widget pScan;

	if ( pData == NULL || pData->pOwner == NULL ) {
		return 1;
	}
	if ( !__xuiPopupReferenceValid(pData->pWidget, pData->pOwner, 1) ) return 0;
	for ( pScan = pData->pOwner; pScan != NULL; pScan = xuiInternalInputFocusParent(pScan) ) {
		if ( !xuiWidgetGetEffectiveVisible(pScan) || !xuiWidgetGetEffectiveEnabled(pScan) ||
			pScan->bInteractionCancelling ) return 0;
	}
	return 1;
}

static xui_rect_t __xuiPopupResolveAnchor(xui_widget pWidget, const xui_popup_data_t* pData)
{
	xui_rect_t tAnchor;

	(void)pWidget;
	memset(&tAnchor, 0, sizeof(tAnchor));
	if ( pData == NULL ) {
		return tAnchor;
	}
	if ( pData->bAnchorRectSet ) {
		return pData->tAnchorRect;
	}
	if ( pData->pOwner != NULL && xuiInternalWidgetIsValid(pData->pOwner) ) {
		return xuiWidgetGetWorldRect(pData->pOwner);
	}
	return tAnchor;
}

static void __xuiPopupResolveContentSize(xui_widget pWidget, xui_popup_data_t* pData, xui_rect_t tAnchor, float* pWidth, float* pHeight)
{
	xui_rect_t tContent;
	float fInset;
	float fWidth;
	float fHeight;

	fWidth = (pData->fContentWidth > 0.0f) ? pData->fContentWidth : 0.0f;
	fHeight = (pData->fContentHeight > 0.0f) ? pData->fContentHeight : 0.0f;
	if ( pData->pContent != NULL ) {
		tContent = xuiWidgetGetRect(pData->pContent);
		if ( fWidth <= 0.0f ) {
			fWidth = tContent.fW;
		}
		if ( fHeight <= 0.0f ) {
			fHeight = tContent.fH;
		}
	}
	if ( pData->bMatchOwnerWidth && (tAnchor.fW > 0.0f) ) {
		fInset = (pData->fPadding + pData->fBorderWidth) * 2.0f;
		fWidth = __xuiPopupMax(1.0f, tAnchor.fW - fInset);
	}
	if ( pWidget != NULL && (fWidth <= 0.0f || fHeight <= 0.0f) ) {
		xui_rect_t tRect = xuiWidgetGetRect(pWidget);
		if ( fWidth <= 0.0f ) fWidth = tRect.fW;
		if ( fHeight <= 0.0f ) fHeight = tRect.fH;
	}
	if ( pWidth != NULL ) *pWidth = __xuiPopupMax(1.0f, fWidth);
	if ( pHeight != NULL ) *pHeight = __xuiPopupMax(1.0f, fHeight);
}

static float __xuiPopupScrollbarReserve(const xui_popup_data_t* pData)
{
	float fReserve;

	if ( pData == NULL ) {
		return 8.0f;
	}
	fReserve = pData->fScrollbarSize;
	if ( fReserve <= 0.0f ) {
		fReserve = (pData->iScrollbarMode == XUI_SCROLLBAR_MODE_FULL) ? 16.0f : 8.0f;
	}
	return __xuiPopupMax(1.0f, fReserve);
}

static float __xuiPopupEffectiveMargin(const xui_popup_data_t* pData,
	float fWindowW, float fWindowH)
{
	float fLimit;
	float fMargin;
	float fMinimumOuter;
	float fWindowMin;

	fWindowMin = __xuiPopupMin(fWindowW, fWindowH);
	fMinimumOuter = __xuiPopupMin(fWindowMin, __xuiPopupScrollbarReserve(pData) + 1.0f);
	fLimit = (fWindowMin - fMinimumOuter) * 0.5f;
	fLimit = __xuiPopupMax(0.0f, fLimit);
	fMargin = (pData != NULL) ? __xuiPopupMax(0.0f, pData->fMargin) : 0.0f;
	return __xuiPopupMin(fMargin, fLimit);
}

static int __xuiPopupApplyScrollStyleData(xui_popup_data_t* pData)
{
	uint64_t iRevision;
	int iRet;
	if ( (pData == NULL) || (pData->pScrollView == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRevision = pData->iOpenRevision;
	iRet = xuiScrollViewSetScrollbarMode(pData->pScrollView, pData->iScrollbarMode);
	if ( iRet != XUI_OK ||
	     !__xuiPopupOperationCurrent(pData->pWidget->pContext, pData->pWidget, pData, iRevision) ) return iRet;
	return xuiScrollViewSetMetrics(pData->pScrollView,
		pData->fScrollbarSize,
		18.0f,
		(pData->iScrollbarMode == XUI_SCROLLBAR_MODE_FULL) ? pData->fScrollbarSize : 0.0f);
}

static void __xuiPopupResolveOuterSize(xui_popup_data_t* pData, float fWindowW, float fWindowH, float fContentW, float fContentH, float* pOuterW, float* pOuterH)
{
	float fBaseW;
	float fBaseH;
	float fCapW;
	float fCapH;
	float fLimitW;
	float fLimitH;
	float fViewportW;
	float fViewportH;
	float fOuterW;
	float fOuterH;
	float fInset;
	float fMinimumInnerW;
	float fMinimumInnerH;
	float fReserve;
	float fMargin;
	int bNeedH;
	int bNeedV;
	int bNextH;
	int bNextV;
	int i;

	if ( pData == NULL ) {
		return;
	}
	fInset = (pData->fPadding + pData->fBorderWidth) * 2.0f;
	fReserve = __xuiPopupScrollbarReserve(pData);
	fMargin = __xuiPopupEffectiveMargin(pData, fWindowW, fWindowH);
	fCapW = fWindowW - fMargin * 2.0f;
	fCapH = fWindowH - fMargin * 2.0f;
	if ( pData->fMaxWidth > 0.0f ) {
		fCapW = __xuiPopupMin(fCapW, pData->fMaxWidth);
	}
	if ( pData->fMaxHeight > 0.0f ) {
		fCapH = __xuiPopupMin(fCapH, pData->fMaxHeight);
	}
	fCapW = __xuiPopupMax(1.0f, fCapW);
	fCapH = __xuiPopupMax(1.0f, fCapH);
	fMinimumInnerW = __xuiPopupMin(fCapW, fReserve + 1.0f);
	fMinimumInnerH = __xuiPopupMin(fCapH, fReserve + 1.0f);
	fInset = __xuiPopupMin(fInset, __xuiPopupMax(0.0f,
		__xuiPopupMin(fCapW - fMinimumInnerW, fCapH - fMinimumInnerH)));
	fBaseW = __xuiPopupMax(1.0f, fCapW - fInset);
	fBaseH = __xuiPopupMax(1.0f, fCapH - fInset);
	bNeedH = 0;
	bNeedV = 0;
	fViewportW = __xuiPopupMin(fContentW, fBaseW);
	fViewportH = __xuiPopupMin(fContentH, fBaseH);
	for ( i = 0; i < 4; i++ ) {
		fLimitW = fBaseW;
		fLimitH = fBaseH;
		if ( bNeedV && ((fContentW + fReserve) > fBaseW) ) {
			fLimitW = __xuiPopupMax(1.0f, fBaseW - fReserve);
		}
		if ( bNeedH && ((fContentH + fReserve) > fBaseH) ) {
			fLimitH = __xuiPopupMax(1.0f, fBaseH - fReserve);
		}
		fViewportW = __xuiPopupMin(fContentW, fLimitW);
		fViewportH = __xuiPopupMin(fContentH, fLimitH);
		bNextH = (fContentW > fViewportW);
		bNextV = (fContentH > fViewportH);
		if ( (bNextH == bNeedH) && (bNextV == bNeedV) ) {
			break;
		}
		bNeedH = bNextH;
		bNeedV = bNextV;
	}
	if ( pOuterW != NULL ) {
		fOuterW = fViewportW + fInset + (bNeedV ? fReserve : 0.0f);
		*pOuterW = xuiInternalSnapSize(__xuiPopupMin(fCapW, fOuterW));
	}
	if ( pOuterH != NULL ) {
		fOuterH = fViewportH + fInset + (bNeedH ? fReserve : 0.0f);
		*pOuterH = xuiInternalSnapSize(__xuiPopupMin(fCapH, fOuterH));
	}
}

static int __xuiPopupShouldUseShield(const xui_popup_data_t* pData)
{
	if ( pData == NULL ) {
		return 0;
	}
	if ( pData->bModal ) {
		return 1;
	}
	if ( pData->iOutsidePolicy != XUI_POPUP_OUTSIDE_IGNORE ) {
		return 1;
	}
	if ( pData->iOwnerPolicy != XUI_POPUP_OWNER_PASSTHROUGH ) {
		return 1;
	}
	return __xuiPopupAlpha(pData->iBackdropColor) != 0u;
}

static int __xuiPopupArrange(xui_widget pWidget, xui_popup_data_t* pData, float fWindowW, float fWindowH)
{
	xui_context pContext;
	uint64_t iRevision;
	xui_rect_t tShell;
	xui_rect_t tPanel;
	xui_rect_t tScroll;
	float fInset;
	float fInsetX;
	float fInsetY;
	float fMinimumInnerX;
	float fMinimumInnerY;
	float fReserve;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pPanel == NULL) || (pData->pScrollView == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = pWidget->pContext;
	iRevision = pData->iOpenRevision;
	pData->bShield = __xuiPopupShouldUseShield(pData);
	if ( pData->bShield ) {
		tShell.fX = 0.0f;
		tShell.fY = 0.0f;
		tShell.fW = fWindowW;
		tShell.fH = fWindowH;
		tPanel = pData->tPopupRect;
	} else {
		tShell = pData->tPopupRect;
		tPanel.fX = 0.0f;
		tPanel.fY = 0.0f;
		tPanel.fW = pData->tPopupRect.fW;
		tPanel.fH = pData->tPopupRect.fH;
	}
	pData->tPanelLocalRect = tPanel;
	iRet = xuiWidgetSetRect(pWidget, xuiInternalSnapRect(tShell));
	if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
	iRet = xuiWidgetSetRect(pData->pPanel, xuiInternalSnapRect(tPanel));
	if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
	iRet = xuiWidgetSetRect(pData->pBackdropVisual,
		xuiInternalSnapRect((xui_rect_t){-tShell.fX, -tShell.fY, fWindowW, fWindowH}));
	if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
	fInset = __xuiPopupMax(0.0f, pData->fPadding + pData->fBorderWidth);
	fReserve = __xuiPopupScrollbarReserve(pData);
	fMinimumInnerX = __xuiPopupMin((float)tPanel.fW, fReserve + 1.0f);
	fMinimumInnerY = __xuiPopupMin((float)tPanel.fH, fReserve + 1.0f);
	fInsetX = __xuiPopupMin(fInset, __xuiPopupMax(0.0f,
		((float)tPanel.fW - fMinimumInnerX) * 0.5f));
	fInsetY = __xuiPopupMin(fInset, __xuiPopupMax(0.0f,
		((float)tPanel.fH - fMinimumInnerY) * 0.5f));
	tScroll.fX = fInsetX;
	tScroll.fY = fInsetY;
	tScroll.fW = __xuiPopupMax(1.0f, tPanel.fW - fInsetX * 2.0f);
	tScroll.fH = __xuiPopupMax(1.0f, tPanel.fH - fInsetY * 2.0f);
	iRet = xuiWidgetSetRect(pData->pScrollView, xuiInternalSnapRect(tScroll));
	if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
	iRet = xuiWidgetArrangeChild(pData->pPanel, pData->pScrollView, xuiInternalSnapRect(tScroll));
	if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
	return xuiWidgetInvalidate(pData->pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiPopupApplyPlacementData(xui_widget pWidget, xui_popup_data_t* pData)
{
	xui_context pContext;
	uint64_t iRevision;
	xui_size_t tWindow;
	xui_rect_t tAnchor;
	xui_rect_t tRect;
	xui_rect_t arrCandidate[4];
	xui_vec2_t tPoint;
	float fContentW;
	float fContentH;
	float fOuterW;
	float fOuterH;
	float fMargin;
	int arrDirection[4];
	int arrAnchor[4];
	int i;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pScrollView == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( !__xuiPopupOwnerAvailable(pData) ) {
		return __xuiPopupSetOpenInternal(pWidget, pData, 0, 1);
	}
	pContext = xuiWidgetGetContext(pWidget);
	tWindow = xuiGetViewportSize(pContext);
	iRevision = pData->iOpenRevision;
	pData->bPlacementValid = 0;
	if ( tWindow.iW <= 0 ) tWindow.iW = 1;
	if ( tWindow.iH <= 0 ) tWindow.iH = 1;
	tAnchor = __xuiPopupResolveAnchor(pWidget, pData);
	__xuiPopupResolveContentSize(pWidget, pData, tAnchor, &fContentW, &fContentH);
	iRet = xuiScrollViewSetContentSize(pData->pScrollView, fContentW, fContentH);
	if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
	pData->fResolvedContentWidth = fContentW;
	pData->fResolvedContentHeight = fContentH;
	__xuiPopupResolveOuterSize(pData, (float)tWindow.iW, (float)tWindow.iH, fContentW, fContentH, &fOuterW, &fOuterH);
	fMargin = __xuiPopupEffectiveMargin(pData, (float)tWindow.iW, (float)tWindow.iH);
	arrDirection[0] = pData->iDirection;
	arrDirection[1] = __xuiPopupFlipVertical(pData->iDirection);
	arrDirection[2] = __xuiPopupFlipHorizontal(pData->iDirection);
	arrDirection[3] = __xuiPopupFlipHorizontal(arrDirection[1]);
	arrAnchor[0] = pData->iAnchor;
	arrAnchor[1] = __xuiPopupFlipAnchorVertical(pData->iAnchor);
	arrAnchor[2] = __xuiPopupFlipAnchorHorizontal(pData->iAnchor);
	arrAnchor[3] = __xuiPopupFlipAnchorHorizontal(arrAnchor[1]);
	for ( i = 0; i < 4; i++ ) {
		tPoint = __xuiPopupAnchorPoint(tAnchor, arrAnchor[i]);
		arrCandidate[i] = __xuiPopupRectFrom(tPoint, fOuterW, fOuterH, pData->fGap, arrDirection[i]);
		arrCandidate[i].fX += pData->fOffsetX;
		arrCandidate[i].fY += pData->fOffsetY;
		if ( __xuiPopupRectFits(arrCandidate[i], (float)tWindow.iW, (float)tWindow.iH, fMargin) ) {
			break;
		}
	}
	if ( i >= 4 ) {
		tRect = arrCandidate[0];
		tRect.fX = __xuiPopupClamp(tRect.fX, fMargin, (float)tWindow.iW - fOuterW - fMargin);
		tRect.fY = __xuiPopupClamp(tRect.fY, fMargin, (float)tWindow.iH - fOuterH - fMargin);
	} else {
		tRect = arrCandidate[i];
	}
	tRect.fW = fOuterW;
	tRect.fH = fOuterH;
	pData->tPopupRect = xuiInternalSnapRect(tRect);
	iRet = __xuiPopupArrange(pWidget, pData, (float)tWindow.iW, (float)tWindow.iH);
	if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
	pData->tAppliedAnchorRect = tAnchor;
	pData->iAppliedViewportWidth = tWindow.iW;
	pData->iAppliedViewportHeight = tWindow.iH;
	pData->bPlacementValid = 1;
	return XUI_OK;
}

static int __xuiPopupPlacementNeedsUpdate(xui_context pContext, xui_popup_data_t* pData)
{
	xui_size_t tWindow;
	xui_rect_t tAnchor;

	if ( pData == NULL || !pData->bOpen || !xuiInternalWidgetIsValid(pData->pWidget) ) return 0;
	if ( !pData->bPlacementValid || !__xuiPopupOwnerAvailable(pData) ) return 1;
	tWindow = xuiGetViewportSize(pContext);
	if ( tWindow.iW <= 0 ) tWindow.iW = 1;
	if ( tWindow.iH <= 0 ) tWindow.iH = 1;
	if ( pData->iAppliedViewportWidth != tWindow.iW ||
	     pData->iAppliedViewportHeight != tWindow.iH ) return 1;
	tAnchor = __xuiPopupResolveAnchor(pData->pWidget, pData);
	return !__xuiPopupRectSame(tAnchor, pData->tAppliedAnchorRect);
}

static int __xuiPopupLayoutChanged(xui_context pContext)
{
	xui_popup_data_t* pData;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) || pContext->bDestroying || pContext->bDestroyPending ) {
		return XUI_OK;
	}
	for ( ;; ) {
		pData = pContext->pPopupList;
		while ( pData != NULL && !__xuiPopupPlacementNeedsUpdate(pContext, pData) ) {
			pData = pData->pNext;
		}
		if ( pData == NULL ) return XUI_OK;
		iRet = __xuiPopupApplyPlacementData(pData->pWidget, pData);
		if ( xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
		if ( iRet != XUI_OK ) return iRet;
	}
}

static xui_widget __xuiPopupFindFirstFocusable(xui_widget pWidget)
{
	xui_widget pChild;
	xui_widget pResult;

	if ( pWidget == NULL ) {
		return NULL;
	}
	if ( xuiInternalInputFocusAllowed(pWidget->pContext, pWidget) ) {
		return pWidget;
	}
	for ( pChild = xuiWidgetGetFirstChild(pWidget); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
		pResult = __xuiPopupFindFirstFocusable(pChild);
		if ( pResult != NULL ) {
			return pResult;
		}
	}
	return NULL;
}

static int __xuiPopupFocusOpenTarget(xui_widget pWidget, xui_popup_data_t* pData)
{
	xui_widget pFocus;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_OK;
	}
	pFocus = NULL;
	switch ( pData->iFocusPolicy ) {
	case XUI_POPUP_FOCUS_NONE:
		if ( !pData->bModal ) return XUI_OK;
		pFocus = xuiGetFocusWidget(pWidget->pContext);
		if ( xuiInternalInputFocusAllowed(pWidget->pContext, pFocus) &&
			xuiInternalInputFocusContains(pWidget, pFocus) ) return XUI_OK;
		pFocus = __xuiPopupFindFirstFocusable(pData->pContent);
		break;
	case XUI_POPUP_FOCUS_FIRST_CHILD:
		pFocus = __xuiPopupFindFirstFocusable(pData->pContent);
		if ( pFocus == NULL ) {
			pFocus = pWidget;
		}
		break;
	case XUI_POPUP_FOCUS_CUSTOM:
		if ( xuiInternalInputFocusAllowed(pWidget->pContext, pData->pCustomFocus) ) {
			pFocus = pData->pCustomFocus;
		}
		if ( pFocus == NULL ) {
			pFocus = pWidget;
		}
		break;
	case XUI_POPUP_FOCUS_POPUP:
	default:
		pFocus = pWidget;
		break;
	}
	if ( !xuiInternalInputFocusAllowed(pWidget->pContext, pFocus) ) pFocus = pWidget;
	if ( !xuiInternalInputFocusAllowed(pWidget->pContext, pFocus) ) return XUI_OK;
	return xuiSetFocusWidget(pWidget->pContext, pFocus);
}

static int __xuiPopupRestoreFocus(xui_widget pWidget, xui_popup_data_t* pData)
{
	xui_context pContext;
	xui_widget arrRestore[3];
	xui_widget pRestore;
	xui_widget pSlow;
	xui_widget pFast;
	int i;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_OK;
	}
	pContext = pWidget->pContext;
	pData->bFocusRestorePending = 0;
	arrRestore[0] = pData->pFocusRestore;
	arrRestore[1] = pData->pOwner;
	arrRestore[2] = pData->pOwnerRestore;
	if ( !pData->bFocusRestoreExplicit ) {
		pData->pFocusRestore = NULL;
	}
	/* Closing an inactive popup must not steal focus from a newer modal. */
	pRestore = xuiGetFocusWidget(pContext);
	if ( xuiInternalInputFocusAllowed(pContext, pRestore) &&
		!xuiInternalInputFocusContains(pWidget, pRestore) ) return XUI_OK;
	for ( i = 0; i < 3; i++ ) {
		pSlow = pFast = arrRestore[i];
		for ( pRestore = arrRestore[i]; pRestore != NULL;
			pRestore = xuiInternalInputFocusParent(pRestore) ) {
			if ( !xuiInternalInputFocusContains(pWidget, pRestore) &&
				xuiInternalInputFocusAllowed(pContext, pRestore) ) {
				return xuiSetFocusWidget(pContext, pRestore);
			}
			pSlow = xuiInternalInputFocusParent(pSlow);
			pFast = xuiInternalInputFocusParent(xuiInternalInputFocusParent(pFast));
			if ( pSlow != NULL && pSlow == pFast ) break;
		}
	}
	pRestore = xuiInternalInputModalRoot(pContext);
	if ( pRestore != NULL && !xuiInternalInputFocusAllowed(pContext, pRestore) ) pRestore = NULL;
	return xuiSetFocusWidget(pContext, pRestore);
}

static int __xuiPopupContainsPhysical(xui_widget pRoot, xui_widget pWidget)
{
	for ( ; pWidget != NULL; pWidget = pWidget->pParent ) {
		if ( pRoot == pWidget ) return 1;
	}
	return 0;
}

static int __xuiPopupProtectsDismissal(const xui_popup_data_t* pData, int bOwner)
{
	xui_widget pPopup = pData->pWidget;
	xui_context pContext = pPopup->pContext;
	if ( bOwner ? (pData->iOwnerPolicy != XUI_POPUP_OWNER_CLOSE && pData->iOwnerPolicy != XUI_POPUP_OWNER_TOGGLE) :
	     pData->iOutsidePolicy != XUI_POPUP_OUTSIDE_CLOSE ) return 0;
	for ( int i = 0; i < XUI_POINTER_MAX; ++i ) {
		const xui_pointer_state_t* pState = &pContext->arrPointerStates[i];
		/* Keep the gesture through the queued release, but ignore buttonless capture. */
		if ( !pState->bAllocated || pState->iCaptureButton == 0 ) continue;
		xui_widget pCapture = pState == pContext->pInputPointerState ? pContext->pPointerCaptureWidget :
			pState->pPointerCaptureWidget;
		if ( xuiInternalInputFocusContains(pPopup, pCapture) ) return 1;
	}
	return 0;
}

int xuiInternalPopupBlocksDismissFocus(xui_widget pTarget, float fX, float fY)
{
	if ( !xuiInternalWidgetIsValid(pTarget) || pTarget->pParent == NULL ||
	     pTarget->pParent != pTarget->pContext->pOverlayRoot ) return 0;
	xui_popup_data_t* pData = __xuiPopupGetData(pTarget);
	if ( pData == NULL || !pData->bOpen || !pData->bShield ||
	     __xuiPopupRectContains(pData->tPopupRect, fX, fY) ) return 0;
	int bOwner = pData->pOwner != NULL && xuiInternalWidgetIsValid(pData->pOwner) &&
		__xuiPopupRectContains(xuiWidgetGetWorldRect(pData->pOwner), fX, fY);
	return __xuiPopupProtectsDismissal(pData, bOwner);
}

xui_widget xuiInternalPopupPointerPassthroughOwner(xui_context pContext,
	xui_widget pHit, float fX, float fY)
{
	if ( !xuiInternalContextIsValid(pContext) || pContext->pOverlayRoot == NULL ) return NULL;
	/* Open popup shells are direct overlay children; the hit has at most one physical shell. */
	xui_widget pShell = pHit;
	while ( pShell != NULL && pShell->pParent != pContext->pOverlayRoot ) pShell = pShell->pParent;
	xui_popup_data_t* pData = __xuiPopupGetData(pShell);
	if ( pData == NULL || pData->pWidget != pShell || !pData->bOpen || !pData->bShield ||
	     (pData->iOwnerPolicy != XUI_POPUP_OWNER_PASSTHROUGH && pData->iOwnerPolicy != XUI_POPUP_OWNER_TOGGLE) ||
	     __xuiPopupRectContains(pData->tPopupRect, fX, fY) || pData->pOwner == NULL ||
	     !__xuiPopupOwnerAvailable(pData) ||
	     !__xuiPopupRectContains(xuiWidgetGetWorldRect(pData->pOwner), fX, fY) ||
	     (pData->iOwnerPolicy == XUI_POPUP_OWNER_TOGGLE && __xuiPopupProtectsDismissal(pData, 1)) ) return NULL;
	return pData->pOwner;
}

int xuiInternalPopupPrepareOwnerPress(xui_context pContext,
	xui_widget pTarget, float fX, float fY)
{
	xui_popup_data_t* pData;
	const xui_widget* ppChildren;
	xui_widget_type pType;
	int iChildCount;
	int i;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) || pTarget == NULL ||
	     pContext->pOverlayRoot == NULL || pContext->pPopupList == NULL ) return XUI_OK;
	iRet = xuiInternalStackingChildren(pContext->pOverlayRoot, &ppChildren, &iChildCount);
	if ( iRet != XUI_OK ) return iRet;
	pType = xuiWidgetFindType(pContext, "popup");
	if ( pType == NULL ) return XUI_OK;
	for ( i = iChildCount - 1; i >= 0; i-- ) {
		xui_widget pShell = ppChildren[i];
		if ( !pShell->bVisible || !xuiWidgetIsType(pShell, pType) ) continue;
		pData = (xui_popup_data_t*)xuiWidgetGetTypeData(pShell);
		if ( pData == NULL || pData->pWidget != pShell || !pData->bOpen || !pData->bShield ||
		     pData->iOwnerPolicy != XUI_POPUP_OWNER_TOGGLE ||
		     __xuiPopupRectContains(pData->tPopupRect, fX, fY) || pData->pOwner == NULL ||
		     !__xuiPopupOwnerAvailable(pData) || !__xuiPopupContainsPhysical(pData->pOwner, pTarget) ||
		     !__xuiPopupRectContains(xuiWidgetGetWorldRect(pData->pOwner), fX, fY) ) continue;
		if ( __xuiPopupProtectsDismissal(pData, 1) ) return XUI_OK;
		return __xuiPopupSetOpenInternal(pShell, pData, 0, 1);
	}
	return XUI_OK;
}

static void __xuiPopupSubtreeUnavailable(xui_context pContext, xui_widget pWidget)
{
	xui_popup_data_t* pData;
	xui_popup_data_t* pNext;
	xui_widget pAncestor = pWidget->pParent;
	int bClose;
	int iRet;

	/* Clear all weak references before any close callback can remove another ancestor. */
	for ( pData = pContext->pPopupList; pData != NULL; pData = pData->pNext ) {
		if ( __xuiPopupContainsPhysical(pWidget, pData->pFocusRestore) ) pData->pFocusRestore = pAncestor;
		if ( __xuiPopupContainsPhysical(pWidget, pData->pCustomFocus) ) pData->pCustomFocus = NULL;
		if ( __xuiPopupContainsPhysical(pWidget, pData->pOwnerRestore) ) pData->pOwnerRestore = pAncestor;
		bClose = __xuiPopupContainsPhysical(pWidget, pData->pOwner);
		if ( bClose ) {
			++pData->iOwnerRevision;
			pData->pOwnerRestore = pAncestor;
			pData->pOwner = NULL;
			pData->pWidget->pOverlayOwner = NULL;
		}
		if ( __xuiPopupContainsPhysical(pWidget, pData->pWidget) &&
			(!pWidget->bVisible || (pWidget->bEnabled && pWidget->bHitTestVisible)) ) bClose = 1;
		if ( bClose ) pData->bCloseOnDetach = 1;
	}
	for ( pData = pContext->pPopupList; pData != NULL; pData = pNext ) {
		pNext = pData->pNext;
		bClose = pData->bCloseOnDetach;
		pData->bCloseOnDetach = 0;
		if ( bClose && pData->bOpen && xuiInternalWidgetIsValid(pData->pWidget) ) {
			iRet = __xuiPopupSetOpenInternal(pData->pWidget, pData, 0, 1);
			if ( iRet != XUI_OK && xuiInternalContextIsValid(pContext) ) {
				xuiInternalReportError(pContext, pData->pWidget, iRet,
					XUI_ERROR_STAGE_INPUT, 1, "popup.close_unavailable",
					"A popup could not close after its owner or subtree became unavailable.");
			}
		}
		if ( xuiInternalContextDestroyPending(pContext) ) return;
	}
}

static int __xuiPopupOperationCurrent(xui_context pContext, xui_widget pWidget,
	xui_popup_data_t* pData, uint64_t iRevision)
{
	return !xuiInternalContextDestroyPending(pContext) && xuiInternalWidgetIsValid(pWidget) &&
		pData->iOpenRevision == iRevision;
}

static int __xuiPopupEnsureModalFocus(xui_context pContext)
{
	xui_widget pModal;
	if ( !xuiInternalContextIsValid(pContext) || pContext->bDestroying || pContext->bDestroyPending ) return XUI_OK;
	pModal = xuiInternalInputModalRoot(pContext);
	if ( pModal == NULL || xuiInternalInputFocusAllowed(pContext, pContext->pFocusWidget) ) return XUI_OK;
	return __xuiPopupFocusOpenTarget(pModal, __xuiPopupGetData(pModal));
}

static void __xuiPopupNotify(xui_widget pWidget, xui_popup_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return;
	}
	if ( pData->iChangeCount < INT_MAX ) pData->iChangeCount++;
	if ( pData->onChange != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onChange, xui_popup_change_proc, pData->pChangeUser, pWidget, pData->bOpen);
	}
}

static int __xuiPopupSetOpenOperation(xui_widget pWidget, xui_popup_data_t* pData, int bOpen, int bNotify,
	int (*onPrepare)(xui_widget, xui_widget), xui_widget pPreparedOwner)
{
	xui_context pContext;
	uint64_t iRevision;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( pContext == NULL || pContext->bDestroyPending || pContext->bDestroying ) return XUI_OK;
	bOpen = bOpen ? 1 : 0;
	pData->bCloseOnDetach = 0;
	/* A close reentered while hiding the popup must not skip focus restoration. */
	if ( !bOpen && !pData->bOpen && pData->bFocusRestorePending ) return XUI_OK;
	iRevision = ++pData->iOpenRevision;
	if ( pData->bOpen == bOpen ) {
		if ( bOpen ) {
			if ( pContext->pOverlayRoot == NULL || pWidget->pParent != pContext->pOverlayRoot ) {
				iRet = (pWidget->pInternalOwner ? xuiInternalWidgetOverlayAttachPart((xui_widget)pWidget->pInternalOwner,pData->pOwner,pWidget,XUI_LAYER_POPUP, 0) : xuiOverlayAttach(pContext,pData->pOwner,pWidget,XUI_LAYER_POPUP, 0));
				if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
			}
			iRet = xuiOverlayBringToFront(pWidget);
			if ( iRet != XUI_OK ) return iRet;
			iRet = __xuiPopupApplyPlacementData(pWidget, pData);
			if ( iRet == XUI_OK && onPrepare != NULL && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) )
				iRet = onPrepare(pWidget, pPreparedOwner);
			return iRet;
		}
		return XUI_OK;
	}
	if ( bOpen ) {
		if ( !__xuiPopupOwnerAvailable(pData) ) {
			return XUI_OK;
		}
		if ( pContext->pOverlayRoot == NULL || pWidget->pParent != pContext->pOverlayRoot ) {
			iRet = (pWidget->pInternalOwner ? xuiInternalWidgetOverlayAttachPart((xui_widget)pWidget->pInternalOwner,pData->pOwner,pWidget,XUI_LAYER_POPUP, 0) : xuiOverlayAttach(pContext,pData->pOwner,pWidget,XUI_LAYER_POPUP, 0));
			if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
		}
		iRet = xuiOverlayBringToFront(pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( !pData->bFocusRestoreExplicit ) {
			pData->pFocusRestore = xuiGetFocusWidget(pContext);
		}
		pData->bOpen = 1;
		pData->bFocusRestorePending = 1;
		pWidget->bModalFocus = pData->bModal;
		iRet = xuiWidgetSetEnabled(pWidget, 1);
		if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) goto open_failed;
		iRet = xuiWidgetSetVisible(pWidget, 1);
		if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) goto open_failed;
		iRet = __xuiPopupApplyPlacementData(pWidget, pData);
		if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) goto open_failed;
		if ( onPrepare != NULL ) {
			iRet = onPrepare(pWidget, pPreparedOwner);
			if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) goto open_failed;
		}
		iRet = __xuiPopupFocusOpenTarget(pWidget, pData);
		if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) goto open_failed;
	} else {
		pData->bOpen = 0;
		pData->bPlacementValid = 0;
		pWidget->bModalFocus = 0;
		iRet = xuiWidgetSetVisible(pWidget, 0);
		if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
		iRet = __xuiPopupRestoreFocus(pWidget, pData);
		if ( iRet != XUI_OK || !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return XUI_OK;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	if ( bNotify ) {
		__xuiPopupNotify(pWidget, pData);
	}
	return XUI_OK;

open_failed:
	if ( !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return iRet;
	pData->bOpen = 0;
	pData->bPlacementValid = 0;
	pData->bFocusRestorePending = 0;
	pWidget->bModalFocus = 0;
	(void)xuiWidgetSetVisible(pWidget, 0);
	(void)__xuiPopupRestoreFocus(pWidget, pData);
	return iRet;
}

static int __xuiPopupSetOpenPrepared(xui_widget pWidget, xui_popup_data_t* pData, int bOpen, int bNotify,
	int (*onPrepare)(xui_widget, xui_widget), xui_widget pPreparedOwner)
{
	xui_context pContext = pWidget->pContext;
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiPopupSetOpenOperation(pWidget, pData, bOpen, bNotify, onPrepare, pPreparedOwner);
	if ( iRet == XUI_OK ) iRet = __xuiPopupEnsureModalFocus(pContext);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiPopupSetOpenInternal(xui_widget pWidget, xui_popup_data_t* pData, int bOpen, int bNotify)
{
	return __xuiPopupSetOpenPrepared(pWidget, pData, bOpen, bNotify, NULL, NULL);
}

int xuiInternalPopupOpenPrepared(xui_widget pWidget, int (*onPrepare)(xui_widget, xui_widget),
	xui_widget pOwner)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiPopupSetOpenPrepared(pWidget, pData, 1, 1, onPrepare, pOwner);
}

static int __xuiPopupPointerPress(int iType)
{
	return (iType == XUI_EVENT_POINTER_DOWN) || (iType == XUI_EVENT_POINTER_WHEEL);
}

static int __xuiPopupEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_popup_data_t* pData;
	xui_context pContext;
	xui_rect_t tOwnerRect;
	uint64_t iRevision;
	int bInside;
	int bOwner;
	int bPress;
	int iOwnerPolicy;
	int iRet;

	pData = (xui_popup_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) || (pEvent == NULL) || !pData->bOpen ) {
		return XUI_OK;
	}
	pContext = pWidget->pContext;
	if ( !__xuiPopupOwnerAvailable(pData) ) {
		iRet = __xuiPopupSetOpenInternal(pWidget, pData, 0, 1);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( pEvent->iType == XUI_EVENT_KEY_DOWN ) {
		if ( (pEvent->iKey == XUI_KEY_ESCAPE) && (pData->iEscapePolicy == XUI_POPUP_ESCAPE_CLOSE) ) {
			/* A held Escape must not dismiss a popup opened by the previous close callback. */
			if ( (pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) != 0u ) return XUI_EVENT_DISPATCH_STOP;
			iRet = __xuiPopupSetOpenInternal(pWidget, pData, 0, 1);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		return XUI_OK;
	}
	if ( (pEvent->iType != XUI_EVENT_POINTER_DOWN) &&
	     (pEvent->iType != XUI_EVENT_POINTER_UP) &&
	     (pEvent->iType != XUI_EVENT_POINTER_CLICK) &&
	     (pEvent->iType != XUI_EVENT_POINTER_WHEEL) ) {
		return XUI_OK;
	}
	bInside = __xuiPopupRectContains(pData->tPopupRect, pEvent->fX, pEvent->fY);
	if ( bInside ) {
		if ( pEvent->iType == XUI_EVENT_POINTER_DOWN ) {
			iRevision = pData->iOpenRevision;
			iRet = __xuiPopupFocusOpenTarget(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) return XUI_OK;
		}
		if ( pData->bConsumeInside && (pEvent->iPhase != XUI_EVENT_PHASE_CAPTURE) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		return XUI_OK;
	}
	/* A descendant may retain pointer capture while the pointer leaves the popup.
	 * Let its target-phase POINTER_UP run so it can release capture and cancel the
	 * pending activation; the shield still handles uncaptured outside presses. */
	if ( pEvent->iType == XUI_EVENT_POINTER_UP &&
	     pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE &&
	     __xuiPopupContainsPhysical(pWidget,
		 xuiGetPointerCaptureEx(pWidget->pContext, pEvent->iPointerId, pEvent->iPointerType)) ) {
		return XUI_OK;
	}
	bOwner = 0;
	if ( pData->pOwner != NULL && xuiInternalWidgetIsValid(pData->pOwner) ) {
		tOwnerRect = xuiWidgetGetWorldRect(pData->pOwner);
		bOwner = __xuiPopupRectContains(tOwnerRect, pEvent->fX, pEvent->fY);
	}
	bPress = __xuiPopupPointerPress(pEvent->iType);
	if ( bPress && __xuiPopupProtectsDismissal(pData, bOwner) ) return XUI_EVENT_DISPATCH_STOP;
	if ( bOwner ) {
		if ( bPress && ((pData->iOwnerPolicy == XUI_POPUP_OWNER_CLOSE) || (pData->iOwnerPolicy == XUI_POPUP_OWNER_TOGGLE)) ) {
			iOwnerPolicy = pData->iOwnerPolicy;
			iRet = __xuiPopupSetOpenInternal(pWidget, pData, 0, 1);
			if ( iRet != XUI_OK ) return iRet;
			return (iOwnerPolicy == XUI_POPUP_OWNER_CLOSE) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
		}
		return (pData->iOwnerPolicy == XUI_POPUP_OWNER_CONSUME) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
	}
	if ( bPress ) {
		if ( pData->iOutsidePolicy == XUI_POPUP_OUTSIDE_CLOSE ) {
			iRet = __xuiPopupSetOpenInternal(pWidget, pData, 0, 1);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( (pData->iOutsidePolicy == XUI_POPUP_OUTSIDE_CONSUME) || pData->bModal ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
	}
	return pData->bShield ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
}

static void __xuiPopupCancelAction(xui_widget pWidget, void* pUser)
{
	xui_popup_data_t* pData;

	pData = (xui_popup_data_t*)pUser;
	if ( (pWidget != NULL) && (pData != NULL) && pData->bOpen && (pData->iEscapePolicy == XUI_POPUP_ESCAPE_CLOSE) ) {
		(void)__xuiPopupSetOpenInternal(pWidget, pData, 0, 1);
	}
}

static int __xuiPopupPanelCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_popup_data_t* pData;
	xui_rect_t tRect;
	xui_rect_t tShadow;
	uint32_t iPanel, iBorder, iShadow;
	int iRet;

	(void)iStateId;
	pData = (xui_popup_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tRect = xuiWidgetGetContentRect(pWidget);
	float fRadius = xuiInternalStyleRadius(pData->pWidget, "popup.radius", pData->fRadius);
	iPanel = __xuiPopupStyleColor(pData->pWidget, "popup.panel.color", pData->iPanelColor);
	iBorder = __xuiPopupStyleColor(pData->pWidget, "popup.border.color", pData->iBorderColor);
	iShadow = __xuiPopupStyleColor(pData->pWidget, "popup.shadow.color", pData->iShadowColor);
	if ( (__xuiPopupAlpha(iShadow) != 0u) && (pData->fShadowSize > 0.0f) ) {
		tShadow = tRect;
		tShadow.fX += pData->fShadowSize;
		tShadow.fY += pData->fShadowSize;
		/* The shadow shares the panel cache. Keep its bottom arc inside it. */
		if ( fRadius != 0 ) {
			tShadow.fW -= pData->fShadowSize;
			tShadow.fH -= pData->fShadowSize;
		}
		iRet = xuiInternalDrawBox(pDraw, tShadow, fRadius, iShadow, 0, 0);
		if ( iRet != XUI_OK ) return iRet;
	}
	return xuiInternalDrawBox(pDraw, tRect, fRadius, iPanel, pData->fBorderWidth, iBorder);
}

static int __xuiPopupShellCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_popup_data_t* pData;
	xui_rect_t tRect;
	uint32_t iBackdrop;

	(void)iStateId;
	pData = (xui_popup_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) || (pDraw == NULL) || !pData->bOpen || pWidget != pData->pBackdropVisual ) {
		return XUI_OK;
	}
	iBackdrop = __xuiPopupStyleColor(pData->pWidget, "popup.backdrop.color", pData->iBackdropColor);
	if ( __xuiPopupAlpha(iBackdrop) == 0u ) return XUI_OK;
	tRect = xuiWidgetGetContentRect(pWidget);
	return xuiInternalDrawRectFill(pDraw, tRect, iBackdrop);
}

static int __xuiPopupPreparePaint(xui_widget pWidget)
{
	static const char* arrNames[] = {"popup.scrollbar.track.color", "popup.scrollbar.thumb.color",
		"popup.scrollbar.hover.color", "popup.scrollbar.active.color", "popup.scrollbar.focus.color",
		"popup.scrollbar.disabled.color", "popup.scrollbar.button.color", "popup.scrollbar.button.icon_color",
		"popup.scrollbar.corner.color", "popup.scrollbar.grip.color"};
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	uint32_t iHash = xuiWidgetGetStyleHash(pWidget);
	uint32_t arrColors[10], arrBase[10], iMask = 0;
	xui_cache_policy_t tBackdropPolicy;
	size_t i;
	int iRet;
	if ( pData == NULL || pData->pScrollView == NULL ) return XUI_OK;
	tBackdropPolicy = xuiWidgetGetCachePolicy(pData->pBackdropVisual);
	tBackdropPolicy.iPolicy = __xuiPopupAlpha(__xuiPopupStyleColor(pWidget, "popup.backdrop.color", pData->iBackdropColor)) != 0
		? XUI_CACHE_POLICY_SELF : XUI_CACHE_POLICY_NONE;
	iRet = xuiWidgetSetCachePolicy(pData->pBackdropVisual, &tBackdropPolicy);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiScrollViewGetColors(pData->pScrollView, &arrColors[0], &arrColors[1], &arrColors[2],
		&arrColors[3], &arrColors[4], &arrColors[5]);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiScrollViewGetButtonColors(pData->pScrollView, &arrColors[6], &arrColors[7]);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiScrollViewGetCornerColors(pData->pScrollView, &arrColors[8], &arrColors[9]);
	if ( iRet != XUI_OK ) return iRet;
	if ( pData->bColorPaintReady && pData->iColorStyleHash == iHash &&
		memcmp(arrColors, pData->arrScrollApplied, sizeof(arrColors)) == 0 ) return XUI_OK;
	for ( i = 0; i < sizeof(arrNames) / sizeof(arrNames[0]); ++i ) {
		xui_style_property_t tProperty;
		/* A direct child API edit becomes the new fallback, even while styled. */
		if ( (pData->iScrollStyleMask & (1u << i)) && arrColors[i] == pData->arrScrollApplied[i] )
			arrColors[i] = pData->arrScrollBase[i];
		arrBase[i] = arrColors[i];
		memset(&tProperty, 0, sizeof(tProperty));
		tProperty.iSize = sizeof(tProperty);
		if ( xuiWidgetGetResolvedStyleProperty(pWidget, arrNames[i], &tProperty) == XUI_OK &&
			tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) {
			arrColors[i] = tProperty.tValue.iColor;
			iMask |= 1u << i;
		}
	}
	iRet = xuiScrollViewSetColors(pData->pScrollView,
		arrColors[0], arrColors[1], arrColors[2], arrColors[3], arrColors[4], arrColors[5]);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiScrollViewSetButtonColors(pData->pScrollView, arrColors[6], arrColors[7]);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiScrollViewSetCornerColors(pData->pScrollView, arrColors[8], arrColors[9]);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetInvalidate(pData->pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetInvalidate(pData->pBackdropVisual, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iScrollStyleMask = iMask;
	pData->bColorPaintReady = 1;
	pData->iColorStyleHash = iHash;
	memcpy(pData->arrScrollBase, arrBase, sizeof(arrBase));
	memcpy(pData->arrScrollApplied, arrColors, sizeof(arrColors));
	return XUI_OK;
}

static void __xuiPopupDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_ABSOLUTE;
	pLayout->iOverflow = XUI_OVERFLOW_VISIBLE;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
	pLayout->iLayer = XUI_LAYER_POPUP;
}

static void __xuiPopupDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_NONE;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static void __xuiPopupInitDefaults(xui_popup_data_t* pData)
{
	memset(pData, 0, sizeof(*pData));
	pData->iAnchor = XUI_POPUP_ANCHOR_BOTTOM_LEFT;
	pData->iDirection = XUI_POPUP_DIRECTION_RIGHT_DOWN;
	pData->iOutsidePolicy = XUI_POPUP_OUTSIDE_CLOSE;
	pData->iOwnerPolicy = XUI_POPUP_OWNER_PASSTHROUGH;
	pData->iEscapePolicy = XUI_POPUP_ESCAPE_CLOSE;
	pData->iFocusPolicy = XUI_POPUP_FOCUS_POPUP;
	pData->iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	pData->fGap = 4.0f;
	pData->fMargin = 6.0f;
	pData->fPadding = 4.0f;
	pData->fBorderWidth = 1.0f;
	pData->fShadowSize = 4.0f;
	pData->fScrollbarSize = 8.0f;
	pData->iPanelColor = XUI_COLOR_RGBA(250, 253, 255, 255);
	pData->iBorderColor = XUI_COLOR_RGBA(166, 190, 218, 255);
	pData->iShadowColor = XUI_COLOR_RGBA(35, 63, 96, 40);
	pData->iBackdropColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	pData->iTrackColor = XUI_COLOR_RGBA(226, 238, 249, 255);
	pData->iThumbColor = XUI_COLOR_RGBA(91, 139, 190, 210);
	pData->iHoverColor = XUI_COLOR_RGBA(68, 128, 198, 235);
	pData->iActiveColor = XUI_COLOR_RGBA(40, 104, 174, 255);
	pData->iFocusColor = XUI_COLOR_RGBA(54, 148, 224, 255);
	pData->iDisabledColor = XUI_COLOR_RGBA(176, 190, 206, 150);
}

static void __xuiPopupApplyDesc(xui_popup_data_t* pData, const xui_popup_desc_t* pDesc)
{
	if ( (pData == NULL) || (pDesc == NULL) ) {
		return;
	}
	pData->pOwner = pDesc->pOwner;
	if ( __xuiPopupFloatValid(pDesc->fContentWidth) && pDesc->fContentWidth > 0.0f ) pData->fContentWidth = pDesc->fContentWidth;
	if ( __xuiPopupFloatValid(pDesc->fContentHeight) && pDesc->fContentHeight > 0.0f ) pData->fContentHeight = pDesc->fContentHeight;
	if ( __xuiPopupFloatValid(pDesc->fMaxWidth) && pDesc->fMaxWidth > 0.0f ) pData->fMaxWidth = pDesc->fMaxWidth;
	if ( __xuiPopupFloatValid(pDesc->fMaxHeight) && pDesc->fMaxHeight > 0.0f ) pData->fMaxHeight = pDesc->fMaxHeight;
	if ( __xuiPopupFloatValid(pDesc->fGap) && pDesc->fGap >= 0.0f ) pData->fGap = pDesc->fGap;
	if ( __xuiPopupFloatValid(pDesc->fOffsetX) ) pData->fOffsetX = pDesc->fOffsetX;
	if ( __xuiPopupFloatValid(pDesc->fOffsetY) ) pData->fOffsetY = pDesc->fOffsetY;
	if ( __xuiPopupFloatValid(pDesc->fMargin) && pDesc->fMargin >= 0.0f ) pData->fMargin = pDesc->fMargin;
	if ( __xuiPopupFloatValid(pDesc->fPadding) && pDesc->fPadding >= 0.0f ) pData->fPadding = pDesc->fPadding;
	if ( __xuiPopupFloatValid(pDesc->fBorderWidth) && pDesc->fBorderWidth >= 0.0f ) pData->fBorderWidth = pDesc->fBorderWidth;
	if ( __xuiPopupFloatValid(pDesc->fShadowSize) && pDesc->fShadowSize >= 0.0f ) pData->fShadowSize = pDesc->fShadowSize;
	if ( __xuiPopupAnchorValid(pDesc->iAnchor) ) pData->iAnchor = pDesc->iAnchor;
	if ( __xuiPopupDirectionValid(pDesc->iDirection) ) pData->iDirection = pDesc->iDirection;
	if ( __xuiPopupOutsidePolicyValid(pDesc->iOutsidePolicy) ) pData->iOutsidePolicy = pDesc->iOutsidePolicy;
	if ( __xuiPopupOwnerPolicyValid(pDesc->iOwnerPolicy) ) pData->iOwnerPolicy = pDesc->iOwnerPolicy;
	if ( __xuiPopupEscapePolicyValid(pDesc->iEscapePolicy) ) pData->iEscapePolicy = pDesc->iEscapePolicy;
	if ( __xuiPopupFocusPolicyValid(pDesc->iFocusPolicy) ) pData->iFocusPolicy = pDesc->iFocusPolicy;
	pData->bModal = pDesc->bModal ? 1 : 0;
	pData->bConsumeInside = pDesc->bConsumeInside ? 1 : 0;
	pData->bMatchOwnerWidth = pDesc->bMatchOwnerWidth ? 1 : 0;
	if ( __xuiPopupFloatValid(pDesc->fScrollbarSize) && pDesc->fScrollbarSize > 0.0f ) pData->fScrollbarSize = pDesc->fScrollbarSize;
	if ( __xuiPopupScrollbarModeValid(pDesc->iScrollbarMode) ) pData->iScrollbarMode = pDesc->iScrollbarMode;
	if ( __xuiPopupAlpha(pDesc->iPanelColor) != 0u ) pData->iPanelColor = pDesc->iPanelColor;
	if ( __xuiPopupAlpha(pDesc->iBorderColor) != 0u ) pData->iBorderColor = pDesc->iBorderColor;
	if ( pDesc->iShadowColor != 0u ) pData->iShadowColor = pDesc->iShadowColor;
	if ( pDesc->iBackdropColor != 0u ) pData->iBackdropColor = pDesc->iBackdropColor;
	if ( pDesc->iTrackColor != 0u ) pData->iTrackColor = pDesc->iTrackColor;
	if ( pDesc->iThumbColor != 0u ) pData->iThumbColor = pDesc->iThumbColor;
	if ( pDesc->iHoverColor != 0u ) pData->iHoverColor = pDesc->iHoverColor;
	if ( pDesc->iActiveColor != 0u ) pData->iActiveColor = pDesc->iActiveColor;
	if ( pDesc->iFocusColor != 0u ) pData->iFocusColor = pDesc->iFocusColor;
	if ( pDesc->iDisabledColor != 0u ) pData->iDisabledColor = pDesc->iDisabledColor;
}

static void __xuiPopupInitChildrenDestroy(xui_widget pWidget,xui_popup_data_t* pData)
{
	if ( pData == NULL ) return;
	if ( pData->pBackdropVisual != NULL ) (void)xuiInternalWidgetDestroyPart(pWidget,pData->pBackdropVisual);
	if ( pData->pPanel != NULL ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pPanel);
	} else if ( pData->pScrollView != NULL ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pScrollView);
	}
	pData->pBackdropVisual = NULL;
	pData->pScrollView = NULL;
	pData->pPanel = NULL;
	pData->pContent = NULL;
}

static int __xuiPopupInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_popup_data_t* pData;
	const xui_popup_desc_t* pDesc;
	xui_scroll_view_desc_t tScrollDesc;
	xui_cache_policy_t tPolicy;
	xui_popup_data_t** ppScan;
	int bOpen;
	int iRet;

	(void)pUser;
	pData = (xui_popup_data_t*)pTypeData;
	pDesc = (const xui_popup_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiPopupDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiPopupInitDefaults(pData);
	__xuiPopupApplyDesc(pData, pDesc);
	if ( !__xuiPopupReferenceValid(pWidget, pData->pOwner, 1) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->pWidget = pWidget;
	pWidget->pOverlayOwner = pData->pOwner;
	bOpen = (pDesc != NULL && pDesc->bOpen) ? 1 : 0;
	memset(&tScrollDesc, 0, sizeof(tScrollDesc));
	tScrollDesc.iSize = sizeof(tScrollDesc);
	tScrollDesc.fContentWidth = pData->fContentWidth;
	tScrollDesc.fContentHeight = pData->fContentHeight;
	tScrollDesc.iPolicyX = XUI_SCROLLBAR_POLICY_AUTO;
	tScrollDesc.iPolicyY = XUI_SCROLLBAR_POLICY_AUTO;
	tScrollDesc.iScrollbarMode = pData->iScrollbarMode;
	tScrollDesc.iWheelAxis = XUI_WHEEL_AXIS_VERTICAL;
	tScrollDesc.iCornerMode = XUI_SCROLL_FRAME_CORNER_AUTO;
	tScrollDesc.bContentDragEnabled = 0;
	tScrollDesc.fScrollbarSize = pData->fScrollbarSize;
	tScrollDesc.fMinThumbSize = 18.0f;
	tScrollDesc.fButtonSize = (pData->iScrollbarMode == XUI_SCROLLBAR_MODE_FULL) ? pData->fScrollbarSize : 0.0f;
	tScrollDesc.fWheelStep = 32.0f;
	tScrollDesc.iBackgroundColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	tScrollDesc.iTrackColor = pData->iTrackColor;
	tScrollDesc.iThumbColor = pData->iThumbColor;
	tScrollDesc.iHoverColor = pData->iHoverColor;
	tScrollDesc.iActiveColor = pData->iActiveColor;
	tScrollDesc.iFocusColor = pData->iFocusColor;
	tScrollDesc.iDisabledColor = pData->iDisabledColor;
	tScrollDesc.iCornerColor = XUI_COLOR_RGBA(229, 238, 248, 255);
	tScrollDesc.iGripColor = XUI_COLOR_RGBA(128, 153, 180, 180);
	iRet = xuiInternalWidgetCreatePart(pWidget,NULL,&pData->pPanel,NULL);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalScrollViewCreatePart(pWidget,&pData->pScrollView,&tScrollDesc);
	if ( iRet != XUI_OK ) {
		__xuiPopupInitChildrenDestroy(pWidget,pData);
		return iRet;
	}
	pData->pContent = xuiScrollViewGetContentWidget(pData->pScrollView);
	iRet = xuiInternalWidgetCreatePart(pWidget,NULL,&pData->pBackdropVisual,NULL);
	if ( iRet != XUI_OK ) {
		__xuiPopupInitChildrenDestroy(pWidget,pData);
		return iRet;
	}
	iRet = xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pWidget, XUI_FLOW_ABSOLUTE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_VISIBLE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayer(pWidget, XUI_LAYER_POPUP, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusScope(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventCallback(pWidget, __xuiPopupEvent, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCancelAction(pWidget, __xuiPopupCancelAction, pData);
	if ( iRet != XUI_OK ) goto init_failed;
	__xuiPopupDefaultCachePolicy(&tPolicy);
	/* A noninteractive full-viewport paint child keeps backdrop styles paint-only,
	 * including popups whose outside policy does not require an input shield. */
	iRet = xuiWidgetSetFlowMode(pData->pBackdropVisual, XUI_FLOW_ABSOLUTE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pData->pBackdropVisual, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pData->pBackdropVisual, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetHitTestVisible(pData->pBackdropVisual, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCachePolicy(pData->pBackdropVisual, &tPolicy);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCacheRenderCallback(pData->pBackdropVisual, __xuiPopupShellCacheRender, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCachePolicy(pWidget, &tPolicy);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCacheRenderCallback(pWidget, __xuiPopupShellCacheRender, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayoutType(pData->pPanel, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pData->pPanel, XUI_FLOW_ABSOLUTE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pData->pPanel, XUI_OVERFLOW_VISIBLE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pData->pPanel, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pData->pPanel, 0);
	tPolicy.iPolicy = XUI_CACHE_POLICY_SELF;
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCachePolicy(pData->pPanel, &tPolicy);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCacheRenderCallback(pData->pPanel, __xuiPopupPanelCacheRender, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pData->pScrollView, XUI_OVERFLOW_CLIP);
	if ( iRet != XUI_OK ) goto init_failed;
	iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pData->pBackdropVisual,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pData->pPanel,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pWidget,pData->pPanel,pData->pScrollView,NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetVisible(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pWidget, 1);
	if ( iRet != XUI_OK ) goto init_failed;
	pData->pNext = pWidget->pContext->pPopupList;
	pWidget->pContext->pPopupList = pData;
	pWidget->pContext->onPopupSubtreeUnavailable = __xuiPopupSubtreeUnavailable;
	pWidget->pContext->onPopupLayoutChanged = __xuiPopupLayoutChanged;
	if ( bOpen ) {
		iRet = __xuiPopupSetOpenInternal(pWidget, pData, 1, 0);
		if ( iRet != XUI_OK ) {
			for ( ppScan = &pWidget->pContext->pPopupList; *ppScan != NULL;
			      ppScan = &(*ppScan)->pNext ) {
				if ( *ppScan == pData ) {
					*ppScan = pData->pNext;
					break;
				}
			}
			pData->pNext = NULL;
			goto init_failed;
		}
	}
	return XUI_OK;

init_failed:
	__xuiPopupInitChildrenDestroy(pWidget,pData);
	return iRet;
}

static void __xuiPopupDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_popup_data_t* pData;
	xui_popup_data_t** ppScan;
	xui_context pContext = pWidget->pContext;

	(void)pWidget;
	(void)pUser;
	pData = (xui_popup_data_t*)pTypeData;
	if ( pData != NULL ) {
		pWidget->bModalFocus = 0;
		for ( ppScan = &pContext->pPopupList; *ppScan != NULL; ppScan = &(*ppScan)->pNext ) {
			if ( *ppScan == pData ) {
				*ppScan = pData->pNext;
				break;
			}
		}
		if ( !pContext->bDestroying && !pContext->bDestroyPending && pData->bFocusRestorePending ) {
			(void)__xuiPopupRestoreFocus(pWidget, pData);
		}
		memset(pData, 0, sizeof(*pData));
	}
}

static int __xuiPopupAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode->iRole = pData->bModal ? XUI_ACCESSIBLE_ROLE_DIALOG : XUI_ACCESSIBLE_ROLE_GROUP;
	if ( pData->bModal ) pNode->iState |= XUI_ACCESSIBLE_STATE_MODAL;
	pNode->iState |= pData->bOpen ? XUI_ACCESSIBLE_STATE_EXPANDED : XUI_ACCESSIBLE_STATE_COLLAPSED;
	if ( pData->bOpen ) pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_CLOSE);
	return XUI_OK;
}

static int __xuiPopupAccessibleAction(xui_widget pWidget, int iAction, const void* pPayload)
{
	(void)pPayload;
	return iAction == XUI_ACCESSIBLE_ACTION_CLOSE ? xuiPopupSetOpen(pWidget, 0) : XUI_ERROR_UNSUPPORTED;
}

static const xui_internal_accessibility_adapter_t g_xuiPopupAccessible = {
	.getNode = __xuiPopupAccessibleNode, .performAction = __xuiPopupAccessibleAction
};

XUI_API xui_widget_type xuiPopupGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "popup");
	if ( pType != NULL ) {
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "popup";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_popup_data_t);
	tDesc.onInit = __xuiPopupInit;
	tDesc.onDestroy = __xuiPopupDestroy;
	tDesc.onCacheRender = __xuiPopupShellCacheRender;
	__xuiPopupDefaultLayout(&tDesc.tLayout);
	__xuiPopupDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	pType->pAccessibleAdapter = &g_xuiPopupAccessible;
	pType->onPreparePaint = __xuiPopupPreparePaint;
	__xuiPopupRegisterColors(pContext, pType);
	return pType;
}

static int __xuiPopupCreateWithOwner(xui_context pContext, xui_widget* ppWidget, const xui_popup_desc_t* pDesc,xui_widget pNativeOwner)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppWidget = NULL;
	if ( !__xuiPopupDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pType = xuiPopupGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return (pNativeOwner ? xuiInternalWidgetCreatePart(pNativeOwner,pType,ppWidget,pDesc) : xuiWidgetCreateTyped(pContext,pType,ppWidget,pDesc));
}

XUI_API int xuiPopupCreate(xui_context pContext, xui_widget* ppWidget, const xui_popup_desc_t* pDesc)
{return __xuiPopupCreateWithOwner(pContext,ppWidget,pDesc,NULL);}
int xuiInternalPopupCreatePart(xui_widget pOwner,xui_widget* ppWidget,const xui_popup_desc_t* pDesc)
{
    if(ppWidget)*ppWidget=NULL;
    if(!xuiInternalWidgetIsValid(pOwner) || !ppWidget)return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=xuiWidgetGetContext(pOwner);
    xuiInternalOperationEnter(context);
    int status=__xuiPopupCreateWithOwner(context,ppWidget,pDesc,pOwner);
    xuiInternalOperationLeave(context);
    return status;
}

XUI_API int xuiPopupSetRadius(xui_widget pWidget, float fRadius)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return xuiInternalSetRadius(pData ? pData->pPanel : NULL, pData ? &pData->fRadius : NULL, fRadius);
}

XUI_API float xuiPopupGetRadius(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return pData ? pData->fRadius : 0.0f;
}


XUI_API int xuiPopupSetChangeOwned(xui_widget pWidget, xui_popup_change_proc onChange, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onChange, onChange != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiPopupSetChange(xui_widget pWidget, xui_popup_change_proc onChange, void* pUser)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onChange) )
		return xuiPopupSetChangeOwned(pWidget, onChange, pUser, NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiPopupSetOpen(xui_widget pWidget, int bOpen)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiPopupSetOpenInternal(pWidget, pData, bOpen, 1);
}

XUI_API int xuiPopupIsOpen(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->bOpen : 0;
}

XUI_API int xuiPopupToggle(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiPopupSetOpenInternal(pWidget, pData, !pData->bOpen, 1);
}

XUI_API int xuiPopupApplyPlacement(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiPopupApplyPlacementData(pWidget, pData);
	if ( iRet == XUI_OK ) iRet = __xuiPopupEnsureModalFocus(pContext);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiPopupPlacementFloatSet(xui_widget pWidget, xui_popup_data_t* pData,
	float* pField, float fValue)
{
	xui_context pContext = pWidget->pContext;
	uint64_t iRevision = pData->iOpenRevision;
	float fOld = *pField;
	int iRet;
	if ( fOld == fValue ) return XUI_OK;
	xuiInternalOperationEnter(pContext);
	*pField = fValue;
	iRet = pData->bOpen ? __xuiPopupApplyPlacementData(pWidget, pData) : XUI_OK;
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		*pField = fOld;
		if ( pData->bOpen ) (void)__xuiPopupApplyPlacementData(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiPopupPlacementIntSet(xui_widget pWidget, xui_popup_data_t* pData,
	int* pField, int iValue)
{
	xui_context pContext = pWidget->pContext;
	uint64_t iRevision = pData->iOpenRevision;
	int iOld = *pField;
	int iRet;
	if ( iOld == iValue ) return XUI_OK;
	xuiInternalOperationEnter(pContext);
	*pField = iValue;
	iRet = pData->bOpen ? __xuiPopupApplyPlacementData(pWidget, pData) : XUI_OK;
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		*pField = iOld;
		if ( pData->bOpen ) (void)__xuiPopupApplyPlacementData(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiPopupPlacementFloatPairSet(xui_widget pWidget, xui_popup_data_t* pData,
	float* pFieldA, float fValueA, float* pFieldB, float fValueB)
{
	xui_context pContext = pWidget->pContext;
	uint64_t iRevision = pData->iOpenRevision;
	float fOldA = *pFieldA;
	float fOldB = *pFieldB;
	int iRet;
	if ( fOldA == fValueA && fOldB == fValueB ) return XUI_OK;
	xuiInternalOperationEnter(pContext);
	*pFieldA = fValueA;
	*pFieldB = fValueB;
	iRet = pData->bOpen ? __xuiPopupApplyPlacementData(pWidget, pData) : XUI_OK;
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		*pFieldA = fOldA;
		*pFieldB = fOldB;
		if ( pData->bOpen ) (void)__xuiPopupApplyPlacementData(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPopupSetOwner(xui_widget pWidget, xui_widget pOwner)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	xui_widget pOldOwner;
	xui_widget pOldOwnerRestore;
	uint64_t iOpenRevision;
	uint64_t iOwnerRevision;
	int bOldOwnerAttached;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiPopupReferenceValid(pWidget, pOwner, 1) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	if ( pData->pOwner == pOwner ) {
		/* The previous owner may have retired during a failed handoff. */
		iRet = pData->bOpen ? __xuiPopupEnsureModalFocus(pContext) : XUI_OK;
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	pOldOwner = pData->pOwner;
	pOldOwnerRestore = pData->pOwnerRestore;
	bOldOwnerAttached = xuiWidgetIsAttachedToContext(pOldOwner);
	iOpenRevision = pData->iOpenRevision;
	iOwnerRevision = ++pData->iOwnerRevision;
	pData->pOwner = pOwner;
	pData->pOwnerRestore = NULL;
	pWidget->pOverlayOwner = pOwner;
	iRet = pData->bOpen ? __xuiPopupApplyPlacementData(pWidget, pData) : XUI_OK;
	if ( iRet == XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iOpenRevision) &&
	     pData->iOwnerRevision == iOwnerRevision && pData->bOpen ) {
		/* Rebinding can move a focused overlay out of the active modal's focus scope. */
		iRet = __xuiPopupEnsureModalFocus(pContext);
	}
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iOpenRevision) &&
	     pData->iOwnerRevision == iOwnerRevision && pWidget->pOverlayOwner == pOwner &&
	     __xuiPopupReferenceValid(pWidget, pOldOwner, 1) &&
	     (!bOldOwnerAttached || xuiWidgetIsAttachedToContext(pOldOwner)) ) {
		++pData->iOwnerRevision;
		pData->pOwner = pOldOwner;
		pData->pOwnerRestore = __xuiPopupReferenceValid(pWidget, pOldOwnerRestore, 0) ? pOldOwnerRestore : NULL;
		pWidget->pOverlayOwner = pOldOwner;
		if ( pData->bOpen ) (void)__xuiPopupApplyPlacementData(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API xui_widget xuiPopupGetOwner(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->pOwner : NULL;
}

XUI_API int xuiPopupSetAnchorRect(xui_widget pWidget, xui_rect_t tAnchor)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	xui_rect_t tOldAnchor;
	uint64_t iRevision;
	int bOldAnchorSet;
	int iRet;
	if ( pData == NULL || !__xuiPopupFloatValid(tAnchor.fX) || !__xuiPopupFloatValid(tAnchor.fY) ||
	     !__xuiPopupFloatValid(tAnchor.fW) || !__xuiPopupFloatValid(tAnchor.fH) ||
	     tAnchor.fW < 0.0f || tAnchor.fH < 0.0f ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->bAnchorRectSet && __xuiPopupRectSame(pData->tAnchorRect, tAnchor) ) return XUI_OK;
	pContext = pWidget->pContext;
	tOldAnchor = pData->tAnchorRect;
	bOldAnchorSet = pData->bAnchorRectSet;
	iRevision = pData->iOpenRevision;
	xuiInternalOperationEnter(pContext);
	pData->tAnchorRect = tAnchor;
	pData->bAnchorRectSet = 1;
	iRet = pData->bOpen ? __xuiPopupApplyPlacementData(pWidget, pData) : XUI_OK;
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		pData->tAnchorRect = tOldAnchor;
		pData->bAnchorRectSet = bOldAnchorSet;
		if ( pData->bOpen ) (void)__xuiPopupApplyPlacementData(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPopupClearAnchorRect(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	xui_rect_t tOldAnchor;
	uint64_t iRevision;
	int bOldAnchorSet;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !pData->bAnchorRectSet ) return XUI_OK;
	pContext = pWidget->pContext;
	tOldAnchor = pData->tAnchorRect;
	bOldAnchorSet = pData->bAnchorRectSet;
	iRevision = pData->iOpenRevision;
	xuiInternalOperationEnter(pContext);
	memset(&pData->tAnchorRect, 0, sizeof(pData->tAnchorRect));
	pData->bAnchorRectSet = 0;
	iRet = pData->bOpen ? __xuiPopupApplyPlacementData(pWidget, pData) : XUI_OK;
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		pData->tAnchorRect = tOldAnchor;
		pData->bAnchorRectSet = bOldAnchorSet;
		if ( pData->bOpen ) (void)__xuiPopupApplyPlacementData(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API xui_rect_t xuiPopupGetAnchorRect(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? __xuiPopupResolveAnchor(pWidget, pData) : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API int xuiPopupSetAnchor(xui_widget pWidget, int iAnchor)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL || !__xuiPopupAnchorValid(iAnchor) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiPopupPlacementIntSet(pWidget, pData, &pData->iAnchor, iAnchor);
}

XUI_API int xuiPopupGetAnchor(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->iAnchor : XUI_POPUP_ANCHOR_BOTTOM_LEFT;
}

XUI_API int xuiPopupSetDirection(xui_widget pWidget, int iDirection)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL || !__xuiPopupDirectionValid(iDirection) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiPopupPlacementIntSet(pWidget, pData, &pData->iDirection, iDirection);
}

XUI_API int xuiPopupGetDirection(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->iDirection : XUI_POPUP_DIRECTION_RIGHT_DOWN;
}

XUI_API int xuiPopupSetGap(xui_widget pWidget, float fGap)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL || !__xuiPopupFloatValid(fGap) || fGap < 0.0f ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiPopupPlacementFloatSet(pWidget, pData, &pData->fGap, fGap);
}

XUI_API float xuiPopupGetGap(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->fGap : 0.0f;
}

XUI_API int xuiPopupSetOffset(xui_widget pWidget, float fOffsetX, float fOffsetY)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL || !__xuiPopupFloatValid(fOffsetX) || !__xuiPopupFloatValid(fOffsetY) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiPopupPlacementFloatPairSet(pWidget, pData,
		&pData->fOffsetX, fOffsetX, &pData->fOffsetY, fOffsetY);
}

XUI_API int xuiPopupGetOffset(xui_widget pWidget, float* pOffsetX, float* pOffsetY)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pOffsetX != NULL ) *pOffsetX = pData->fOffsetX;
	if ( pOffsetY != NULL ) *pOffsetY = pData->fOffsetY;
	return XUI_OK;
}

XUI_API int xuiPopupSetMargin(xui_widget pWidget, float fMargin)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL || !__xuiPopupFloatValid(fMargin) || fMargin < 0.0f ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiPopupPlacementFloatSet(pWidget, pData, &pData->fMargin, fMargin);
}

XUI_API float xuiPopupGetMargin(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->fMargin : 0.0f;
}

XUI_API int xuiPopupSetContentSize(xui_widget pWidget, float fWidth, float fHeight)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	uint64_t iRevision;
	float fOldWidth;
	float fOldHeight;
	float fOldResolvedWidth;
	float fOldResolvedHeight;
	int iRet = XUI_OK;
	if ( pData == NULL || !__xuiPopupFloatValid(fWidth) || !__xuiPopupFloatValid(fHeight) || fWidth < 0.0f || fHeight < 0.0f ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->fContentWidth == fWidth && pData->fContentHeight == fHeight ) return XUI_OK;
	pContext = pWidget->pContext;
	iRevision = pData->iOpenRevision;
	fOldWidth = pData->fContentWidth;
	fOldHeight = pData->fContentHeight;
	fOldResolvedWidth = pData->fResolvedContentWidth;
	fOldResolvedHeight = pData->fResolvedContentHeight;
	xuiInternalOperationEnter(pContext);
	pData->fContentWidth = fWidth;
	pData->fContentHeight = fHeight;
	if ( pData->bOpen ) {
		iRet = __xuiPopupApplyPlacementData(pWidget, pData);
	} else if ( pData->pScrollView != NULL ) {
		iRet = xuiScrollViewSetContentSize(pData->pScrollView, fWidth, fHeight);
		if ( iRet == XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
			pData->fResolvedContentWidth = fWidth;
			pData->fResolvedContentHeight = fHeight;
		}
	}
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		pData->fContentWidth = fOldWidth;
		pData->fContentHeight = fOldHeight;
		pData->fResolvedContentWidth = fOldResolvedWidth;
		pData->fResolvedContentHeight = fOldResolvedHeight;
		if ( pData->bOpen ) {
			(void)__xuiPopupApplyPlacementData(pWidget, pData);
		} else if ( pData->pScrollView != NULL ) {
			(void)xuiScrollViewSetContentSize(pData->pScrollView,
				fOldResolvedWidth, fOldResolvedHeight);
		}
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

/* Layout callbacks run inside arrangement. Apply queued geometry in the popup pass. */
int xuiInternalPopupRequestLayout(xui_widget pWidget, const xui_rect_t* pAnchor,
	const xui_vec2_t* pContentSize)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pAnchor != NULL && (!__xuiPopupFloatValid(pAnchor->fX) || !__xuiPopupFloatValid(pAnchor->fY) ||
	     !__xuiPopupFloatValid(pAnchor->fW) || !__xuiPopupFloatValid(pAnchor->fH) ||
	     pAnchor->fW < 0 || pAnchor->fH < 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pContentSize != NULL && (!__xuiPopupFloatValid(pContentSize->fX) ||
	     !__xuiPopupFloatValid(pContentSize->fY) || pContentSize->fX < 0 || pContentSize->fY < 0) )
		return XUI_ERROR_INVALID_ARGUMENT;
	if ( pAnchor != NULL && (!pData->bAnchorRectSet || !__xuiPopupRectSame(pData->tAnchorRect, *pAnchor)) ) {
		pData->tAnchorRect = *pAnchor;
		pData->bAnchorRectSet = 1;
		pData->bPlacementValid = 0;
	}
	if ( pContentSize != NULL && (pData->fContentWidth != pContentSize->fX ||
	     pData->fContentHeight != pContentSize->fY) ) {
		pData->fContentWidth = pContentSize->fX;
		pData->fContentHeight = pContentSize->fY;
		pData->bPlacementValid = 0;
	}
	return XUI_OK;
}

int xuiInternalPopupSetSizing(xui_widget pWidget, float fContentWidth,
	float fContentHeight, float fMaxWidth, float fMaxHeight)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	uint64_t iRevision;
	float fOldContentWidth;
	float fOldContentHeight;
	float fOldResolvedWidth;
	float fOldResolvedHeight;
	float fOldMaxWidth;
	float fOldMaxHeight;
	int iRet = XUI_OK;

	if ( pData == NULL || !__xuiPopupFloatValid(fContentWidth) ||
	     !__xuiPopupFloatValid(fContentHeight) || !__xuiPopupFloatValid(fMaxWidth) ||
	     !__xuiPopupFloatValid(fMaxHeight) || fContentWidth < 0.0f ||
	     fContentHeight < 0.0f || fMaxWidth < 0.0f || fMaxHeight < 0.0f ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->fContentWidth == fContentWidth &&
	     pData->fContentHeight == fContentHeight &&
	     pData->fMaxWidth == fMaxWidth && pData->fMaxHeight == fMaxHeight ) {
		return XUI_OK;
	}
	pContext = pWidget->pContext;
	iRevision = pData->iOpenRevision;
	fOldContentWidth = pData->fContentWidth;
	fOldContentHeight = pData->fContentHeight;
	fOldResolvedWidth = pData->fResolvedContentWidth;
	fOldResolvedHeight = pData->fResolvedContentHeight;
	fOldMaxWidth = pData->fMaxWidth;
	fOldMaxHeight = pData->fMaxHeight;
	xuiInternalOperationEnter(pContext);
	pData->fContentWidth = fContentWidth;
	pData->fContentHeight = fContentHeight;
	pData->fMaxWidth = fMaxWidth;
	pData->fMaxHeight = fMaxHeight;
	if ( pData->bOpen ) {
		iRet = __xuiPopupApplyPlacementData(pWidget, pData);
	} else if ( pData->pScrollView != NULL ) {
		iRet = xuiScrollViewSetContentSize(pData->pScrollView,
			fContentWidth, fContentHeight);
		if ( iRet == XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
			pData->fResolvedContentWidth = fContentWidth;
			pData->fResolvedContentHeight = fContentHeight;
		}
	}
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		pData->fContentWidth = fOldContentWidth;
		pData->fContentHeight = fOldContentHeight;
		pData->fResolvedContentWidth = fOldResolvedWidth;
		pData->fResolvedContentHeight = fOldResolvedHeight;
		pData->fMaxWidth = fOldMaxWidth;
		pData->fMaxHeight = fOldMaxHeight;
		if ( pData->bOpen ) {
			(void)__xuiPopupApplyPlacementData(pWidget, pData);
		} else if ( pData->pScrollView != NULL ) {
			(void)xuiScrollViewSetContentSize(pData->pScrollView,
				fOldResolvedWidth, fOldResolvedHeight);
		}
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPopupGetContentSize(xui_widget pWidget, float* pWidth, float* pHeight)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pWidth != NULL ) *pWidth = pData->fContentWidth;
	if ( pHeight != NULL ) *pHeight = pData->fContentHeight;
	return XUI_OK;
}

XUI_API int xuiPopupSetMaxSize(xui_widget pWidget, float fMaxWidth, float fMaxHeight)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL || !__xuiPopupFloatValid(fMaxWidth) || !__xuiPopupFloatValid(fMaxHeight) || fMaxWidth < 0.0f || fMaxHeight < 0.0f ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiPopupPlacementFloatPairSet(pWidget, pData,
		&pData->fMaxWidth, fMaxWidth, &pData->fMaxHeight, fMaxHeight);
}

XUI_API int xuiPopupGetMaxSize(xui_widget pWidget, float* pMaxWidth, float* pMaxHeight)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pMaxWidth != NULL ) *pMaxWidth = pData->fMaxWidth;
	if ( pMaxHeight != NULL ) *pMaxHeight = pData->fMaxHeight;
	return XUI_OK;
}

XUI_API int xuiPopupSetMatchOwnerWidth(xui_widget pWidget, int bEnabled)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiPopupPlacementIntSet(pWidget, pData,
		&pData->bMatchOwnerWidth, bEnabled ? 1 : 0);
}

XUI_API int xuiPopupGetMatchOwnerWidth(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->bMatchOwnerWidth : 0;
}

XUI_API int xuiPopupSetClosePolicy(xui_widget pWidget, int iOutsidePolicy, int iOwnerPolicy, int iEscapePolicy)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	uint64_t iRevision;
	int iOldOutsidePolicy;
	int iOldOwnerPolicy;
	int iOldEscapePolicy;
	int iRet;
	if ( pData == NULL || !__xuiPopupOutsidePolicyValid(iOutsidePolicy) || !__xuiPopupOwnerPolicyValid(iOwnerPolicy) || !__xuiPopupEscapePolicyValid(iEscapePolicy) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = pWidget->pContext;
	iRevision = pData->iOpenRevision;
	iOldOutsidePolicy = pData->iOutsidePolicy;
	iOldOwnerPolicy = pData->iOwnerPolicy;
	iOldEscapePolicy = pData->iEscapePolicy;
	if ( iOldOutsidePolicy == iOutsidePolicy && iOldOwnerPolicy == iOwnerPolicy &&
	     iOldEscapePolicy == iEscapePolicy ) return XUI_OK;
	xuiInternalOperationEnter(pContext);
	pData->iOutsidePolicy = iOutsidePolicy;
	pData->iOwnerPolicy = iOwnerPolicy;
	pData->iEscapePolicy = iEscapePolicy;
	iRet = pData->bOpen ? __xuiPopupApplyPlacementData(pWidget, pData) : XUI_OK;
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		pData->iOutsidePolicy = iOldOutsidePolicy;
		pData->iOwnerPolicy = iOldOwnerPolicy;
		pData->iEscapePolicy = iOldEscapePolicy;
		if ( pData->bOpen ) (void)__xuiPopupApplyPlacementData(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPopupGetClosePolicy(xui_widget pWidget, int* pOutsidePolicy, int* pOwnerPolicy, int* pEscapePolicy)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pOutsidePolicy != NULL ) *pOutsidePolicy = pData->iOutsidePolicy;
	if ( pOwnerPolicy != NULL ) *pOwnerPolicy = pData->iOwnerPolicy;
	if ( pEscapePolicy != NULL ) *pEscapePolicy = pData->iEscapePolicy;
	return XUI_OK;
}

XUI_API int xuiPopupSetModal(xui_widget pWidget, int bModal)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	uint64_t iRevision;
	int bOldModal;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bModal = bModal ? 1 : 0;
	if ( pData->bModal == bModal ) return XUI_OK;
	pContext = pWidget->pContext;
	iRevision = pData->iOpenRevision;
	bOldModal = pData->bModal;
	xuiInternalOperationEnter(pContext);
	pData->bModal = bModal;
	pWidget->bModalFocus = pData->bModal && pData->bOpen;
	iRet = pData->bOpen ? __xuiPopupApplyPlacementData(pWidget, pData) : XUI_OK;
	if ( iRet == XUI_OK ) iRet = __xuiPopupEnsureModalFocus(pContext);
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		pData->bModal = bOldModal;
		pWidget->bModalFocus = pData->bModal && pData->bOpen;
		if ( pData->bOpen ) (void)__xuiPopupApplyPlacementData(pWidget, pData);
	} else if ( iRet == XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPopupIsModal(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->bModal : 0;
}

XUI_API int xuiPopupSetConsumeInside(xui_widget pWidget, int bEnabled)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bEnabled = bEnabled ? 1 : 0;
	if ( pData->bConsumeInside == bEnabled ) return XUI_OK;
	pData->bConsumeInside = bEnabled;
	return XUI_OK;
}

XUI_API int xuiPopupGetConsumeInside(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->bConsumeInside : 0;
}

XUI_API int xuiPopupSetFocusPolicy(xui_widget pWidget, int iFocusPolicy, xui_widget pCustomFocus)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	xui_widget pOldCustomFocus;
	uint64_t iRevision;
	int iOldFocusPolicy;
	int iRet;
	if ( pData == NULL || !__xuiPopupFocusPolicyValid(iFocusPolicy) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiPopupReferenceValid(pWidget, pCustomFocus, 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iFocusPolicy == iFocusPolicy && pData->pCustomFocus == pCustomFocus ) return XUI_OK;
	pContext = pWidget->pContext;
	iRevision = pData->iOpenRevision;
	iOldFocusPolicy = pData->iFocusPolicy;
	pOldCustomFocus = pData->pCustomFocus;
	xuiInternalOperationEnter(pContext);
	pData->iFocusPolicy = iFocusPolicy;
	pData->pCustomFocus = pCustomFocus;
	iRet = pData->bOpen ? __xuiPopupFocusOpenTarget(pWidget, pData) : XUI_OK;
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		pData->iFocusPolicy = iOldFocusPolicy;
		pData->pCustomFocus = pOldCustomFocus;
		if ( pData->bOpen ) (void)__xuiPopupFocusOpenTarget(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPopupGetFocusPolicy(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->iFocusPolicy : XUI_POPUP_FOCUS_POPUP;
}

XUI_API int xuiPopupSetFocusRestore(xui_widget pWidget, xui_widget pRestore)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiPopupReferenceValid(pWidget, pRestore, 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData->pFocusRestore = pRestore;
	pData->bFocusRestoreExplicit = (pRestore != NULL);
	return XUI_OK;
}

XUI_API int xuiPopupSetScroll(xui_widget pWidget, float fOffsetX, float fOffsetY)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	int iRet;
	if ( pData == NULL || pData->pScrollView == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	iRet = xuiScrollViewSetOffset(pData->pScrollView, fOffsetX, fOffsetY);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPopupGetScroll(xui_widget pWidget, float* pOffsetX, float* pOffsetY)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL || pData->pScrollView == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollViewGetOffset(pData->pScrollView, pOffsetX, pOffsetY);
}

XUI_API int xuiPopupSetScrollbarStyle(xui_widget pWidget, int iMode, float fScrollbarSize)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	uint64_t iRevision;
	float fOldSize;
	int iOldMode;
	int iRet = XUI_OK;
	if ( pData == NULL || !__xuiPopupScrollbarModeValid(iMode) || !__xuiPopupFloatValid(fScrollbarSize) ||
	     fScrollbarSize <= 0.0f || (iMode == XUI_SCROLLBAR_MODE_COMPACT && fScrollbarSize > 8.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iScrollbarMode == iMode && pData->fScrollbarSize == fScrollbarSize ) return XUI_OK;
	pContext = pWidget->pContext;
	iRevision = pData->iOpenRevision;
	iOldMode = pData->iScrollbarMode;
	fOldSize = pData->fScrollbarSize;
	xuiInternalOperationEnter(pContext);
	pData->iScrollbarMode = iMode;
	pData->fScrollbarSize = fScrollbarSize;
	iRet = __xuiPopupApplyScrollStyleData(pData);
	if ( iRet == XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) && pData->bOpen ) {
		iRet = __xuiPopupApplyPlacementData(pWidget, pData);
	}
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		pData->iScrollbarMode = iOldMode;
		pData->fScrollbarSize = fOldSize;
		(void)__xuiPopupApplyScrollStyleData(pData);
		if ( pData->bOpen ) (void)__xuiPopupApplyPlacementData(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPopupGetScrollbarStyle(xui_widget pWidget, int* pMode, float* pScrollbarSize)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pMode != NULL ) *pMode = pData->iScrollbarMode;
	if ( pScrollbarSize != NULL ) *pScrollbarSize = pData->fScrollbarSize;
	return XUI_OK;
}

XUI_API xui_widget xuiPopupGetPanelWidget(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->pPanel : NULL;
}

XUI_API xui_widget xuiPopupGetScrollViewWidget(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->pScrollView : NULL;
}

XUI_API xui_widget xuiPopupGetFrameWidget(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL && pData->pScrollView != NULL) ? xuiScrollViewGetFrameWidget(pData->pScrollView) : NULL;
}

XUI_API xui_widget xuiPopupGetViewportWidget(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL && pData->pScrollView != NULL) ? xuiScrollViewGetViewportWidget(pData->pScrollView) : NULL;
}

XUI_API xui_widget xuiPopupGetContentWidget(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->pContent : NULL;
}

XUI_API xui_scroll_model_t* xuiPopupGetModel(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL && pData->pScrollView != NULL) ? xuiScrollViewGetModel(pData->pScrollView) : NULL;
}

XUI_API int xuiPopupGetScrollSnapshot(xui_widget pWidget, xui_scroll_model_t* pSnapshot)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollViewGetScrollSnapshot(pData->pScrollView, pSnapshot);
}

XUI_API xui_rect_t xuiPopupGetPopupRect(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->tPopupRect : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API xui_rect_t xuiPopupGetViewportRect(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL && pData->pScrollView != NULL) ? xuiScrollViewGetViewportRect(pData->pScrollView) : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API xui_rect_t xuiPopupGetContentRect(xui_widget pWidget)
{
	xui_popup_data_t* pData;
	xui_rect_t tViewport;
	xui_rect_t tContent;
	float fOffsetX;
	float fOffsetY;

	pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL || pData->pScrollView == NULL ) {
		return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	tViewport = xuiScrollViewGetViewportRect(pData->pScrollView);
	fOffsetX = 0.0f;
	fOffsetY = 0.0f;
	(void)xuiScrollViewGetOffset(pData->pScrollView, &fOffsetX, &fOffsetY);
	tContent.fX = tViewport.fX - fOffsetX;
	tContent.fY = tViewport.fY - fOffsetY;
	tContent.fW = pData->fResolvedContentWidth;
	tContent.fH = pData->fResolvedContentHeight;
	return tContent;
}

/* Menu uses this paint-only bridge from its dependency hook. */
int xuiInternalPopupSetPanelColors(xui_widget pWidget, uint32_t iPanel, uint32_t iBorder, uint32_t iShadow)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	uint32_t iOldPanel;
	uint32_t iOldBorder;
	uint32_t iOldShadow;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iPanelColor == iPanel && pData->iBorderColor == iBorder && pData->iShadowColor == iShadow ) return XUI_OK;
	iOldPanel = pData->iPanelColor;
	iOldBorder = pData->iBorderColor;
	iOldShadow = pData->iShadowColor;
	pData->iPanelColor = iPanel;
	pData->iBorderColor = iBorder;
	pData->iShadowColor = iShadow;
	iRet = xuiWidgetInvalidate(pData->pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iPanelColor = iOldPanel;
		pData->iBorderColor = iOldBorder;
		pData->iShadowColor = iOldShadow;
		(void)xuiWidgetInvalidate(pData->pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return iRet;
}

XUI_API int xuiPopupSetColors(xui_widget pWidget, uint32_t iPanel, uint32_t iBorder, uint32_t iShadow, uint32_t iBackdrop)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	uint64_t iRevision;
	uint32_t arrOldColors[4];
	int iRet = XUI_OK;
	int bShield;
	int bNewShield;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iPanelColor == iPanel && pData->iBorderColor == iBorder &&
		pData->iShadowColor == iShadow && pData->iBackdropColor == iBackdrop ) return XUI_OK;
	bShield = __xuiPopupShouldUseShield(pData);
	pContext = pWidget->pContext;
	iRevision = pData->iOpenRevision;
	arrOldColors[0] = pData->iPanelColor;
	arrOldColors[1] = pData->iBorderColor;
	arrOldColors[2] = pData->iShadowColor;
	arrOldColors[3] = pData->iBackdropColor;
	xuiInternalOperationEnter(pContext);
	pData->iPanelColor = iPanel;
	pData->iBorderColor = iBorder;
	pData->iShadowColor = iShadow;
	pData->iBackdropColor = iBackdrop;
	bNewShield = __xuiPopupShouldUseShield(pData);
	if ( pData->bOpen && bShield != bNewShield ) {
		iRet = __xuiPopupApplyPlacementData(pWidget, pData);
	} else if ( pData->bOpen ) {
		iRet = __xuiPopupEnsureModalFocus(pContext);
	}
	if ( iRet == XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		iRet = xuiWidgetInvalidate(pData->pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet == XUI_OK ) iRet = xuiWidgetInvalidate(pData->pBackdropVisual, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet == XUI_OK ) iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		pData->iPanelColor = arrOldColors[0];
		pData->iBorderColor = arrOldColors[1];
		pData->iShadowColor = arrOldColors[2];
		pData->iBackdropColor = arrOldColors[3];
		if ( pData->bOpen && bShield != bNewShield )
			(void)__xuiPopupApplyPlacementData(pWidget, pData);
		(void)xuiWidgetInvalidate(pData->pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		(void)xuiWidgetInvalidate(pData->pBackdropVisual, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPopupGetColors(xui_widget pWidget, uint32_t* pPanel, uint32_t* pBorder, uint32_t* pShadow, uint32_t* pBackdrop)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pPanel != NULL ) *pPanel = pData->iPanelColor;
	if ( pBorder != NULL ) *pBorder = pData->iBorderColor;
	if ( pShadow != NULL ) *pShadow = pData->iShadowColor;
	if ( pBackdrop != NULL ) *pBackdrop = pData->iBackdropColor;
	return XUI_OK;
}

XUI_API int xuiPopupSetMetrics(xui_widget pWidget, float fPadding, float fBorderWidth, float fShadowSize)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	xui_context pContext;
	uint64_t iRevision;
	float fOldPadding;
	float fOldBorderWidth;
	float fOldShadowSize;
	int iRet;
	if ( pData == NULL || !__xuiPopupMetricsValid(fPadding, fBorderWidth, fShadowSize) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->fPadding == fPadding && pData->fBorderWidth == fBorderWidth &&
	     pData->fShadowSize == fShadowSize ) return XUI_OK;
	pContext = pWidget->pContext;
	iRevision = pData->iOpenRevision;
	fOldPadding = pData->fPadding;
	fOldBorderWidth = pData->fBorderWidth;
	fOldShadowSize = pData->fShadowSize;
	xuiInternalOperationEnter(pContext);
	pData->fPadding = fPadding;
	pData->fBorderWidth = fBorderWidth;
	pData->fShadowSize = fShadowSize;
	iRet = pData->bOpen ? __xuiPopupApplyPlacementData(pWidget, pData) :
		xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK && __xuiPopupOperationCurrent(pContext, pWidget, pData, iRevision) ) {
		pData->fPadding = fOldPadding;
		pData->fBorderWidth = fOldBorderWidth;
		pData->fShadowSize = fOldShadowSize;
		if ( pData->bOpen ) (void)__xuiPopupApplyPlacementData(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPopupGetMetrics(xui_widget pWidget, float* pPadding, float* pBorderWidth, float* pShadowSize)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pPadding != NULL ) *pPadding = pData->fPadding;
	if ( pBorderWidth != NULL ) *pBorderWidth = pData->fBorderWidth;
	if ( pShadowSize != NULL ) *pShadowSize = pData->fShadowSize;
	return XUI_OK;
}

XUI_API int xuiPopupGetChangeCount(xui_widget pWidget)
{
	xui_popup_data_t* pData = __xuiPopupGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
