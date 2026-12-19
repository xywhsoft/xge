#include "xui_config.h"
#if XUI_ENABLE_SCROLLBAR
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_slider_common.h"

#include <float.h>
#include <math.h>
#include <string.h>
#include <stdio.h>

#define XUI_SCROLLBAR_STATE_HOVER_SHIFT	8
#define XUI_SCROLLBAR_STATE_ACTIVE_SHIFT	12
#define XUI_SCROLLBAR_STATE_PART_MASK	0x0fu
#define XUI_SCROLLBAR_REPEAT_DELAY		0.35f
#define XUI_SCROLLBAR_REPEAT_INTERVAL	0.06f
#define XUI_SCROLLBAR_REPEAT_MAX_STEPS	16

enum {
	XUI_SCROLLBAR_SET_SILENT,
	XUI_SCROLLBAR_SET_POINTER,
	XUI_SCROLLBAR_SET_ADJUST
};

typedef struct xui_scrollbar_data_t {
	xui_scrollbar_change_proc onChange;
	void* pChangeUser;
	float fMin;
	float fMax;
	float fValue;
	float fPage;
	float fSmallStep;
	float fLargeStep;
	float fThickness;
	float fMinThumbSize;
	float fButtonSize;
	uint32_t iTrackColor;
	uint32_t iThumbColor;
	uint32_t iHoverColor;
	uint32_t iActiveColor;
	uint32_t iFocusColor;
	uint32_t iDisabledColor;
	uint32_t iButtonColor;
	uint32_t iButtonIconColor;
	int iOrientation;
	int iMode;
	int iButtonMode;
	int iHoverPart;
	int iActivePart;
	int bDraggingThumb;
	int bPointerActive;
	int bPressFocused;
	uint64_t iActivePointerId;
	int iActivePointerType;
	int iRepeatPart;
	int iRepeatDirection;
	float fDragStartMouse;
	float fDragStartValue;
	float fDragTravel;
	float fDragTrackStart;
	float fDragTrackLen;
	float fDragThumbLen;
	float fRepeatX;
	float fRepeatY;
	double fRepeatRemaining;
	int iChangeCount;
	xui_rect_t tTrackRect;
	xui_rect_t tThumbRect;
	xui_rect_t tDecreaseRect;
	xui_rect_t tIncreaseRect;
	float fTrackRadius;
	float fThumbRadius;
	float fButtonRadius;
	int iArrowStyle;
} xui_scrollbar_data_t;

/* The enclosing native input/accessibility operation protects all control
 * storage through the full callback return tail. The typed slot is unchanged. */
static void __xuiScrollBarInvokeOwnedChange(xui_widget widget,xui_scrollbar_data_t* data,xui_scrollbar_change_proc callback,void* user,float value)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings){callback(widget,value,user);return;}
    xui_callback_snapshot_t snapshot={0};
    if(xuiInternalCallbackSnapshotBeginReported(widget,&data->onChange,&user,&snapshot)!=XUI_OK)return;
    callback(widget,value,user);
    (void)xuiInternalCallbackSnapshotEnd(&snapshot,XUI_OK);
}


static int __xuiScrollBarOrientationValid(int iOrientation);
static int __xuiScrollBarModeValid(int iMode);
static int __xuiScrollBarButtonModeValid(int iButtonMode);

static int __xuiScrollBarMetricValid(float fValue)
{
	return xuiSliderCommonMetricValid(fValue, 0.0f);
}

static int __xuiScrollBarDescValid(const xui_scrollbar_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) return 0;
	if ( !isfinite(pDesc->fMin) || !isfinite(pDesc->fMax) || !isfinite(pDesc->fValue) ||
	     !isfinite(pDesc->fPage) || pDesc->fPage < 0.0f ) return 0;
	if ( !isfinite(pDesc->fSmallStep) || pDesc->fSmallStep < 0.0f ||
	     !isfinite(pDesc->fLargeStep) || pDesc->fLargeStep < 0.0f ) return 0;
	if ( !__xuiScrollBarMetricValid(pDesc->fThickness) ||
	     !__xuiScrollBarMetricValid(pDesc->fMinThumbSize) ||
	     !__xuiScrollBarMetricValid(pDesc->fButtonSize) ) return 0;
	return __xuiScrollBarOrientationValid(pDesc->iOrientation) &&
	       __xuiScrollBarModeValid(pDesc->iMode) &&
	       __xuiScrollBarButtonModeValid(pDesc->iButtonMode);
}

static int __xuiScrollBarOrientationValid(int iOrientation)
{
	return (iOrientation == XUI_ORIENTATION_HORIZONTAL) || (iOrientation == XUI_ORIENTATION_VERTICAL);
}

static int __xuiScrollBarModeValid(int iMode)
{
	return (iMode == XUI_SCROLLBAR_MODE_FULL) || (iMode == XUI_SCROLLBAR_MODE_COMPACT);
}

static int __xuiScrollBarArrowStyleValid(int iStyle)
{
	return iStyle == XUI_SCROLLBAR_ARROW_TRIANGLE || iStyle == XUI_SCROLLBAR_ARROW_CHEVRON;
}

static int __xuiScrollBarButtonModeValid(int iButtonMode)
{
	return (iButtonMode == XUI_SCROLLBAR_BUTTONS_AUTO) ||
	       (iButtonMode == XUI_SCROLLBAR_BUTTONS_ON) ||
	       (iButtonMode == XUI_SCROLLBAR_BUTTONS_OFF);
}

static int __xuiScrollBarPartValid(int iPart)
{
	return (iPart == XUI_SCROLLBAR_PART_NONE) ||
	       (iPart == XUI_SCROLLBAR_PART_TRACK) ||
	       (iPart == XUI_SCROLLBAR_PART_THUMB) ||
	       (iPart == XUI_SCROLLBAR_PART_DECREASE) ||
	       (iPart == XUI_SCROLLBAR_PART_INCREASE);
}

static float __xuiScrollBarClampFloat(float fValue, float fMin, float fMax)
{
	return xuiSliderCommonClamp(fValue, fMin, fMax);
}

static float __xuiScrollBarMinFloat(float fA, float fB)
{
	return xuiSliderCommonMin(fA, fB);
}

static void __xuiScrollBarNormalizeRange(float* pMin, float* pMax, float* pPage)
{
	xuiSliderCommonNormalizeRange(pMin, pMax);
	if ( (*pPage) < 0.0f ) {
		*pPage = 0.0f;
	}
}

static double __xuiScrollBarRange(const xui_scrollbar_data_t* pData)
{
	if ( pData == NULL ) {
		return 0.0f;
	}
	return (pData->fMax > pData->fMin) ? ((double)pData->fMax - (double)pData->fMin) : 0.0;
}

static float __xuiScrollBarSmallStep(const xui_scrollbar_data_t* pData)
{
	double fRange;
	double fStep;

	if ( pData == NULL ) {
		return 1.0f;
	}
	if ( pData->fSmallStep > 0.0f ) {
		return pData->fSmallStep;
	}
	fRange = __xuiScrollBarRange(pData);
	if ( pData->fPage > 0.0f ) {
		fStep = pData->fPage * 0.10f;
	} else if ( fRange > 0.0f ) {
		fStep = fRange * 0.05f;
	} else {
		fStep = 1.0f;
	}
	if ( (fRange >= 1.0f) && (fStep < 1.0f) ) {
		fStep = 1.0f;
	}
	if ( (fRange > 0.0f) && (fStep > fRange) ) {
		fStep = fRange;
	}
	if ( fStep > (double)FLT_MAX ) fStep = (double)FLT_MAX;
	return (fStep > 0.0) ? (float)fStep : 1.0f;
}

static float __xuiScrollBarLargeStep(const xui_scrollbar_data_t* pData)
{
	if ( pData == NULL ) {
		return 1.0f;
	}
	if ( pData->fLargeStep > 0.0f ) {
		return pData->fLargeStep;
	}
	if ( pData->fPage > 0.0f ) {
		return pData->fPage;
	}
	return __xuiScrollBarSmallStep(pData);
}

static uint32_t __xuiScrollBarColorWithAlpha(uint32_t iColor, uint32_t iAlpha)
{
	if ( (iColor & 0xffu) == 0u ) return iColor;
	return (iColor & 0xffffff00u) | (iAlpha & 0xffu);
}

static int __xuiScrollBarColorAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static xui_scrollbar_data_t* __xuiScrollBarGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return NULL;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "scrollbar");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_scrollbar_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiScrollBarDataAlive(xui_widget pWidget, const xui_scrollbar_data_t* pData)
{
	xui_context pContext;

	if ( (pData == NULL) || (__xuiScrollBarGetData(pWidget) != pData) ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext);
}

static int __xuiScrollBarPointerMatches(const xui_scrollbar_data_t* pData,
	const xui_event_t* pEvent)
{
	return pData != NULL && pEvent != NULL && pData->bPointerActive &&
	       pData->iActivePointerId == pEvent->iPointerId &&
	       pData->iActivePointerType == pEvent->iPointerType;
}

static int __xuiScrollBarStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR) ) {
		*pColor = tProperty.tValue.iColor;
		return 1;
	}
	return 0;
}

static int __xuiScrollBarStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) &&
	     __xuiScrollBarMetricValid(tProperty.tValue.fFloat) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static void __xuiScrollBarResolve(xui_widget pWidget, const xui_scrollbar_data_t* pData, xui_scrollbar_data_t* pResolved, int bPaint)
{
	*pResolved = *pData;
	if ( bPaint ) {
		(void)__xuiScrollBarStyleColor(pWidget, "scrollbar.track.color", &pResolved->iTrackColor);
		(void)__xuiScrollBarStyleColor(pWidget, "scrollbar.thumb.color", &pResolved->iThumbColor);
		(void)__xuiScrollBarStyleColor(pWidget, "scrollbar.thumb.hover_color", &pResolved->iHoverColor);
		(void)__xuiScrollBarStyleColor(pWidget, "scrollbar.thumb.active_color", &pResolved->iActiveColor);
		(void)__xuiScrollBarStyleColor(pWidget, "scrollbar.focus.color", &pResolved->iFocusColor);
		(void)__xuiScrollBarStyleColor(pWidget, "scrollbar.disabled.color", &pResolved->iDisabledColor);
		(void)__xuiScrollBarStyleColor(pWidget, "scrollbar.button.color", &pResolved->iButtonColor);
		(void)__xuiScrollBarStyleColor(pWidget, "scrollbar.button.icon_color", &pResolved->iButtonIconColor);
		if ( pData->iMode == XUI_SCROLLBAR_MODE_FULL && pData->iButtonMode != XUI_SCROLLBAR_BUTTONS_OFF &&
		     pWidget->iResolvedStyleCount != 0 ) {
			xui_style_property_t tStyle = {.iSize = sizeof(tStyle)};
			pResolved->fButtonRadius = xuiInternalStyleRadius(pWidget, "scrollbar.button.radius", pData->fButtonRadius);
			if ( xuiWidgetGetResolvedStyleProperty(pWidget, "scrollbar.arrow.style", &tStyle) == XUI_OK &&
			     tStyle.tValue.iType == XUI_STYLE_VALUE_INT && __xuiScrollBarArrowStyleValid(tStyle.tValue.iInt) ) {
				pResolved->iArrowStyle = tStyle.tValue.iInt;
			}
		}
	}
	(void)__xuiScrollBarStyleFloat(pWidget, "scrollbar.thickness", &pResolved->fThickness);
	(void)__xuiScrollBarStyleFloat(pWidget, "scrollbar.min_thumb_size", &pResolved->fMinThumbSize);
	(void)__xuiScrollBarStyleFloat(pWidget, "scrollbar.button_size", &pResolved->fButtonSize);
	if ( pResolved->fMinThumbSize <= 0.0f ) {
		pResolved->fMinThumbSize = 18.0f;
	}
}

static uint32_t __xuiScrollBarBaseState(xui_widget pWidget)
{
	uint32_t iState;

	iState = xuiWidgetGetInputState(pWidget);
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		iState |= XUI_WIDGET_STATE_DISABLED;
	}
	if ( (iState & XUI_WIDGET_STATE_DISABLED) != 0 ) {
		iState = XUI_WIDGET_STATE_DISABLED;
	}
	return iState & (XUI_WIDGET_STATE_HOVER | XUI_WIDGET_STATE_ACTIVE | XUI_WIDGET_STATE_FOCUS | XUI_WIDGET_STATE_DISABLED);
}

static uint32_t __xuiScrollBarStateId(xui_widget pWidget, const xui_scrollbar_data_t* pData)
{
	uint32_t iStateId;
	int iHoverPart;
	int iActivePart;

	iStateId = __xuiScrollBarBaseState(pWidget);
	if ( (iStateId & XUI_WIDGET_STATE_DISABLED) != 0 ) {
		return iStateId;
	}
	iHoverPart = (pData != NULL && __xuiScrollBarPartValid(pData->iHoverPart)) ? pData->iHoverPart : XUI_SCROLLBAR_PART_NONE;
	iActivePart = (pData != NULL && __xuiScrollBarPartValid(pData->iActivePart)) ? pData->iActivePart : XUI_SCROLLBAR_PART_NONE;
	iStateId |= ((uint32_t)iHoverPart & XUI_SCROLLBAR_STATE_PART_MASK) << XUI_SCROLLBAR_STATE_HOVER_SHIFT;
	iStateId |= ((uint32_t)iActivePart & XUI_SCROLLBAR_STATE_PART_MASK) << XUI_SCROLLBAR_STATE_ACTIVE_SHIFT;
	return iStateId;
}

static int __xuiScrollBarStateHoverPart(uint32_t iStateId)
{
	return (int)((iStateId >> XUI_SCROLLBAR_STATE_HOVER_SHIFT) & XUI_SCROLLBAR_STATE_PART_MASK);
}

static int __xuiScrollBarStateActivePart(uint32_t iStateId)
{
	return (int)((iStateId >> XUI_SCROLLBAR_STATE_ACTIVE_SHIFT) & XUI_SCROLLBAR_STATE_PART_MASK);
}

static int __xuiScrollBarSyncState(xui_widget pWidget, xui_scrollbar_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiWidgetSetStateId(pWidget, __xuiScrollBarStateId(pWidget, pData));
}

static float __xuiScrollBarAxisLen(const xui_scrollbar_data_t* pData, xui_rect_t tRect)
{
	return (pData->iOrientation == XUI_ORIENTATION_HORIZONTAL) ? tRect.fW : tRect.fH;
}

static float __xuiScrollBarAxisStart(const xui_scrollbar_data_t* pData, xui_rect_t tRect)
{
	return (pData->iOrientation == XUI_ORIENTATION_HORIZONTAL) ? tRect.fX : tRect.fY;
}

static float __xuiScrollBarAxisPoint(const xui_scrollbar_data_t* pData, float fX, float fY)
{
	return (pData->iOrientation == XUI_ORIENTATION_HORIZONTAL) ? fX : fY;
}

static float __xuiScrollBarCrossLen(const xui_scrollbar_data_t* pData, xui_rect_t tRect)
{
	return (pData->iOrientation == XUI_ORIENTATION_HORIZONTAL) ? tRect.fH : tRect.fW;
}

static float __xuiScrollBarVisualThickness(const xui_scrollbar_data_t* pData, xui_rect_t tRect)
{
	float fCross;
	float fSize;

	fCross = __xuiScrollBarCrossLen(pData, tRect);
	if ( fCross <= 0.0f ) {
		return 0.0f;
	}
	if ( pData->iMode == XUI_SCROLLBAR_MODE_COMPACT ) {
		fSize = (pData->fThickness > 0.0f) ? pData->fThickness : 8.0f;
		if ( fSize > 8.0f ) {
			fSize = 8.0f;
		}
	} else {
		if ( pData->fThickness > 0.0f ) {
			fSize = pData->fThickness;
		} else {
			fSize = fCross * 0.58f;
			if ( fSize < 10.0f ) {
				fSize = (fCross < 10.0f) ? fCross : 10.0f;
			}
			if ( fSize > 16.0f ) {
				fSize = 16.0f;
			}
		}
	}
	if ( fSize > fCross ) {
		fSize = fCross;
	}
	if ( fSize < 1.0f ) {
		fSize = 1.0f;
	}
	return fSize;
}

static float __xuiScrollBarButtonSize(const xui_scrollbar_data_t* pData, xui_rect_t tContent)
{
	float fLong;
	float fCross;
	float fButton;

	if ( (pData->iMode == XUI_SCROLLBAR_MODE_COMPACT) || (pData->iButtonMode == XUI_SCROLLBAR_BUTTONS_OFF) ) {
		return 0.0f;
	}
	fLong = __xuiScrollBarAxisLen(pData, tContent);
	fCross = __xuiScrollBarCrossLen(pData, tContent);
	if ( (fLong <= 0.0f) || (fCross <= 0.0f) ) {
		return 0.0f;
	}
	fButton = (pData->fButtonSize > 0.0f) ? pData->fButtonSize : fCross;
	if ( fButton > fCross ) {
		fButton = fCross;
	}
	if ( fButton > fLong * 0.5f ) {
		fButton = fLong * 0.5f;
	}
	if ( pData->iButtonMode == XUI_SCROLLBAR_BUTTONS_AUTO && fLong < (fButton * 3.0f) ) {
		return 0.0f;
	}
	return fButton;
}

static xui_rect_t __xuiScrollBarButtonRect(const xui_scrollbar_data_t* pData, xui_rect_t tContent, int bEnd)
{
	xui_rect_t tRect;
	float fButton;

	tRect = tContent;
	fButton = __xuiScrollBarButtonSize(pData, tContent);
	if ( fButton <= 0.0f ) {
		tRect.fW = 0.0f;
		tRect.fH = 0.0f;
		return tRect;
	}
	if ( pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		return xuiInternalRectFromFloatNearest(bEnd ? tContent.fX + tContent.fW - fButton : tContent.fX,
			tContent.fY, fButton, tContent.fH);
	}
	return xuiInternalRectFromFloatNearest(tContent.fX,
		bEnd ? tContent.fY + tContent.fH - fButton : tContent.fY, tContent.fW, fButton);
}

static xui_rect_t __xuiScrollBarTrackRect(const xui_scrollbar_data_t* pData, xui_rect_t tContent)
{
	float fButton;

	fButton = __xuiScrollBarButtonSize(pData, tContent);
	if ( pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		return xuiInternalRectFromFloatNearest(tContent.fX + fButton, tContent.fY,
			tContent.fW - fButton * 2.0f, tContent.fH);
	}
	return xuiInternalRectFromFloatNearest(tContent.fX, tContent.fY + fButton,
		tContent.fW, tContent.fH - fButton * 2.0f);
}

static float __xuiScrollBarThumbLen(const xui_scrollbar_data_t* pData, float fTrackLen)
{
	double fRange;
	double fTotal;
	double fLen;

	if ( (pData == NULL) || (fTrackLen <= 0.0f) ) {
		return 0.0f;
	}
	fRange = __xuiScrollBarRange(pData);
	if ( fRange <= 0.0f ) {
		return fTrackLen;
	}
	if ( pData->fPage > 0.0f ) {
		fTotal = fRange + pData->fPage;
		fLen = (fTotal > 0.0) ? ((double)fTrackLen * ((double)pData->fPage / fTotal)) : (double)pData->fMinThumbSize;
	} else {
		fLen = pData->fMinThumbSize;
	}
	if ( fLen < pData->fMinThumbSize ) {
		fLen = pData->fMinThumbSize;
	}
	if ( fLen > fTrackLen ) {
		fLen = fTrackLen;
	}
	return (float)fLen;
}

static xui_rect_t __xuiScrollBarThumbRect(const xui_scrollbar_data_t* pData, xui_rect_t tTrack)
{
	float fTrackLen;
	float fThumbLen;
	float fTravel;
	double fRange;
	double fRate;

	fTrackLen = __xuiScrollBarAxisLen(pData, tTrack);
	fThumbLen = __xuiScrollBarThumbLen(pData, fTrackLen);
	fTravel = fTrackLen - fThumbLen;
	fRange = __xuiScrollBarRange(pData);
	fRate = (fRange > 0.0) ? (((double)pData->fValue - (double)pData->fMin) / fRange) : 0.0;
	if ( fRate < 0.0 ) fRate = 0.0;
	if ( fRate > 1.0 ) fRate = 1.0;
	if ( pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		return xuiInternalRectFromFloatNearest(tTrack.fX + fTravel * (float)fRate,
			tTrack.fY, fThumbLen, tTrack.fH);
	}
	return xuiInternalRectFromFloatNearest(tTrack.fX,
		tTrack.fY + fTravel * (float)fRate, tTrack.fW, fThumbLen);
}

static xui_rect_t __xuiScrollBarVisualCrossRect(const xui_scrollbar_data_t* pData, xui_rect_t tRect, xui_rect_t tBasis)
{
	float fSize;

	if ( (__xuiScrollBarAxisLen(pData, tRect) <= 0.0f) ||
	     (__xuiScrollBarCrossLen(pData, tBasis) <= 0.0f) ) {
		tRect.fW = 0.0f;
		tRect.fH = 0.0f;
		return xuiInternalSnapRect(tRect);
	}
	fSize = __xuiScrollBarVisualThickness(pData, tBasis);
	if ( pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		tRect = xuiInternalRectFromFloatNearest(tRect.fX,
			tRect.fY + (tRect.fH - fSize) * 0.5f, tRect.fW, fSize);
	} else {
		tRect = xuiInternalRectFromFloatNearest(tRect.fX + (tRect.fW - fSize) * 0.5f,
			tRect.fY, fSize, tRect.fH);
	}
	return xuiInternalSnapRect(tRect);
}

static void __xuiScrollBarUpdateRects(xui_widget pWidget, xui_scrollbar_data_t* pData, const xui_scrollbar_data_t* pResolved)
{
	xui_rect_t tContent;
	xui_rect_t tTrack;
	xui_rect_t tThumb;

	tContent = xuiWidgetGetContentRect(pWidget);
	pData->tDecreaseRect = __xuiScrollBarButtonRect(pResolved, tContent, 0);
	pData->tIncreaseRect = __xuiScrollBarButtonRect(pResolved, tContent, 1);
	tTrack = __xuiScrollBarTrackRect(pResolved, tContent);
	tThumb = __xuiScrollBarThumbRect(pResolved, tTrack);
	pData->tTrackRect = tTrack;
	pData->tThumbRect = __xuiScrollBarVisualCrossRect(pResolved, tThumb, tContent);
}

static xui_rect_t __xuiScrollBarVisualTrackRect(const xui_scrollbar_data_t* pData, xui_rect_t tTrack, xui_rect_t tContent)
{
	return __xuiScrollBarVisualCrossRect(pData, tTrack, tContent);
}

static xui_rect_t __xuiScrollBarButtonVisualRect(xui_rect_t tButton)
{
	float fSide;

	fSide = __xuiScrollBarMinFloat(tButton.fW, tButton.fH) - 4.0f;
	if ( fSide < 8.0f ) {
		fSide = __xuiScrollBarMinFloat(tButton.fW, tButton.fH);
	}
	return xuiInternalRectFromFloatNearest(tButton.fX + (tButton.fW - fSide) * 0.5f,
		tButton.fY + (tButton.fH - fSide) * 0.5f, fSide, fSide);
}

static int __xuiScrollBarRectContains(xui_rect_t tRect, float fX, float fY)
{
	return (tRect.fW > 0.0f) &&
	       (tRect.fH > 0.0f) &&
	       (fX >= tRect.fX) &&
	       (fY >= tRect.fY) &&
	       (fX < (tRect.fX + tRect.fW)) &&
	       (fY < (tRect.fY + tRect.fH));
}

static int __xuiScrollBarAxisContains(const xui_scrollbar_data_t* pData,
	xui_rect_t tRect, float fX, float fY)
{
	float fPoint;
	float fStart;
	float fLength;

	if ( pData == NULL ) return 0;
	fPoint = __xuiScrollBarAxisPoint(pData, fX, fY);
	fStart = __xuiScrollBarAxisStart(pData, tRect);
	fLength = __xuiScrollBarAxisLen(pData, tRect);
	return (fLength > 0.0f) && (fPoint >= fStart) && (fPoint < fStart + fLength);
}

static int __xuiScrollBarHitPart(xui_widget pWidget, xui_scrollbar_data_t* pData, const xui_scrollbar_data_t* pResolved, float fX, float fY)
{
	xui_rect_t tWorld;
	xui_rect_t tContent;
	float fLocalX;
	float fLocalY;

	if ( (pWidget == NULL) || (pData == NULL) || (pResolved == NULL) ) {
		return XUI_SCROLLBAR_PART_NONE;
	}
	tWorld = xuiWidgetGetWorldRect(pWidget);
	fLocalX = fX - tWorld.fX;
	fLocalY = fY - tWorld.fY;
	tContent = xuiWidgetGetContentRect(pWidget);
	if ( !__xuiScrollBarRectContains(tContent, fLocalX, fLocalY) ) {
		return XUI_SCROLLBAR_PART_NONE;
	}
	__xuiScrollBarUpdateRects(pWidget, pData, pResolved);
	if ( __xuiScrollBarRectContains(pData->tDecreaseRect, fLocalX, fLocalY) ) {
		return XUI_SCROLLBAR_PART_DECREASE;
	}
	if ( __xuiScrollBarRectContains(pData->tIncreaseRect, fLocalX, fLocalY) ) {
		return XUI_SCROLLBAR_PART_INCREASE;
	}
	/* The thumb may be drawn narrower than the control, but its hit target spans
	 * the full cross-axis strip to avoid treating visual gutters as page clicks. */
	if ( __xuiScrollBarAxisContains(pData, pData->tThumbRect, fLocalX, fLocalY) ) {
		return XUI_SCROLLBAR_PART_THUMB;
	}
	if ( __xuiScrollBarRectContains(pData->tTrackRect, fLocalX, fLocalY) ) {
		return XUI_SCROLLBAR_PART_TRACK;
	}
	return XUI_SCROLLBAR_PART_NONE;
}

static float __xuiScrollBarEventAxis(xui_widget pWidget, const xui_scrollbar_data_t* pData, const xui_event_t* pEvent)
{
	xui_rect_t tWorld;

	tWorld = xuiWidgetGetWorldRect(pWidget);
	if ( pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		return pEvent->fX - tWorld.fX;
	}
	return pEvent->fY - tWorld.fY;
}

static int __xuiScrollBarTrackDirectionAtAxis(xui_scrollbar_data_t* pData, float fMouse)
{
	float fThumbStart;
	float fThumbEnd;

	if ( pData == NULL ) {
		return 0;
	}
	fThumbStart = __xuiScrollBarAxisStart(pData, pData->tThumbRect);
	fThumbEnd = fThumbStart + __xuiScrollBarAxisLen(pData, pData->tThumbRect);
	if ( fMouse < fThumbStart ) {
		return -1;
	}
	if ( fMouse >= fThumbEnd ) {
		return 1;
	}
	return 0;
}

static int __xuiScrollBarSetParts(xui_widget pWidget, xui_scrollbar_data_t* pData, int iHoverPart, int iActivePart)
{
	int iOldHoverPart;
	int iOldActivePart;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( !__xuiScrollBarPartValid(iHoverPart) ) iHoverPart = XUI_SCROLLBAR_PART_NONE;
	if ( !__xuiScrollBarPartValid(iActivePart) ) iActivePart = XUI_SCROLLBAR_PART_NONE;
	if ( pData->iHoverPart == iHoverPart && pData->iActivePart == iActivePart ) {
		return XUI_OK;
	}
	iOldHoverPart = pData->iHoverPart;
	iOldActivePart = pData->iActivePart;
	pData->iHoverPart = iHoverPart;
	pData->iActivePart = iActivePart;
	iRet = __xuiScrollBarSyncState(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->iHoverPart = iOldHoverPart;
		pData->iActivePart = iOldActivePart;
		(void)__xuiScrollBarSyncState(pWidget, pData);
		return iRet;
	}
	return XUI_OK;
}

static void __xuiScrollBarCancelDrag(xui_widget pWidget, xui_scrollbar_data_t* pData);

static int __xuiScrollBarSetValueInternal(xui_widget pWidget, xui_scrollbar_data_t* pData, float fValue, int iSource)
{
	xui_scrollbar_change_proc onChange;
	void* pChangeUser;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || !isfinite(fValue) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fValue = __xuiScrollBarClampFloat(fValue, pData->fMin, pData->fMax);
	if ( pData->fValue == fValue ) {
		return XUI_OK;
	}
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fValue = fValue;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	pData->iChangeCount++;
	/* A new adjustment must not be overwritten by a sample from the old thumb anchor. */
	if ( iSource == XUI_SCROLLBAR_SET_ADJUST && pData->bDraggingThumb ) {
		__xuiScrollBarCancelDrag(pWidget, pData);
		if ( !__xuiScrollBarDataAlive(pWidget, pData) ) return XUI_OK;
	}
	onChange = pData->onChange;
	pChangeUser = pData->pChangeUser;
	if ( iSource != XUI_SCROLLBAR_SET_SILENT && onChange != NULL )
		__xuiScrollBarInvokeOwnedChange(pWidget,pData,onChange,pChangeUser,fValue);
	return XUI_OK;
}

static int __xuiScrollBarStepValue(xui_widget pWidget, xui_scrollbar_data_t* pData, double fStep, int iSource)
{
	float fValue;

	if ( pData == NULL || isnan(fStep) ) return XUI_ERROR_INVALID_ARGUMENT;
	fValue = xuiSliderCommonValueWithDelta(pData->fValue, pData->fMin,
		pData->fMax, fStep);
	return __xuiScrollBarSetValueInternal(pWidget, pData, fValue, iSource);
}

static void __xuiScrollBarStopRepeat(xui_scrollbar_data_t* pData)
{
	if ( pData == NULL ) {
		return;
	}
	pData->iRepeatPart = XUI_SCROLLBAR_PART_NONE;
	pData->iRepeatDirection = 0;
	pData->fRepeatRemaining = 0.0;
}

static void __xuiScrollBarStartRepeat(xui_scrollbar_data_t* pData, int iPart, int iDirection, const xui_event_t* pEvent)
{
	pData->iRepeatPart = iPart;
	pData->iRepeatDirection = iDirection;
	pData->fRepeatX = pEvent->fX;
	pData->fRepeatY = pEvent->fY;
	pData->fRepeatRemaining = XUI_SCROLLBAR_REPEAT_DELAY;
}

static int __xuiScrollBarRepeatOnce(xui_widget pWidget, xui_scrollbar_data_t* pData)
{
	xui_scrollbar_data_t tResolved;
	xui_rect_t tWorld;
	float fAxis;
	float fStep;
	float fValue;
	int iHit;

	__xuiScrollBarResolve(pWidget, pData, &tResolved, 0);
	iHit = __xuiScrollBarHitPart(pWidget, pData, &tResolved, pData->fRepeatX, pData->fRepeatY);
	if ( pData->iRepeatPart == XUI_SCROLLBAR_PART_TRACK ) {
		if ( iHit != XUI_SCROLLBAR_PART_TRACK && iHit != XUI_SCROLLBAR_PART_THUMB ) return XUI_OK;
		tWorld = xuiWidgetGetWorldRect(pWidget);
		fAxis = __xuiScrollBarAxisPoint(pData, pData->fRepeatX - tWorld.fX, pData->fRepeatY - tWorld.fY);
		if ( __xuiScrollBarTrackDirectionAtAxis(pData, fAxis) != pData->iRepeatDirection ) {
			__xuiScrollBarStopRepeat(pData);
			return XUI_OK;
		}
		fStep = __xuiScrollBarLargeStep(pData);
	} else {
		if ( iHit != pData->iRepeatPart ) return XUI_OK;
		fStep = __xuiScrollBarSmallStep(pData);
	}
	fValue = xuiSliderCommonValueWithDelta(pData->fValue, pData->fMin, pData->fMax,
		(double)fStep * pData->iRepeatDirection);
	if ( fValue == pData->fValue ) {
		__xuiScrollBarStopRepeat(pData);
		return XUI_OK;
	}
	return __xuiScrollBarSetValueInternal(pWidget, pData, fValue, XUI_SCROLLBAR_SET_POINTER);
}

static int __xuiScrollBarUpdateRepeat(xui_widget pWidget, xui_scrollbar_data_t* pData, float fDelta)
{
	xui_context pContext;
	int iRet;
	int iSteps;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iRepeatPart == XUI_SCROLLBAR_PART_NONE ) {
		return XUI_OK;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pData->fRepeatRemaining -= fDelta;
	iSteps = 0;
	while ( (pData->iRepeatPart != XUI_SCROLLBAR_PART_NONE) &&
	        (pData->fRepeatRemaining <= 0.0) &&
	        (iSteps < XUI_SCROLLBAR_REPEAT_MAX_STEPS) ) {
		if ( !pData->bPointerActive ||
		     xuiGetPointerCaptureEx(pContext, pData->iActivePointerId, pData->iActivePointerType) != pWidget ||
		     (pData->bPressFocused && xuiGetFocusWidget(pContext) != pWidget) ||
		     !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) ) {
			__xuiScrollBarCancelDrag(pWidget, pData);
			return XUI_OK;
		}
		pData->fRepeatRemaining += XUI_SCROLLBAR_REPEAT_INTERVAL;
		iRet = __xuiScrollBarRepeatOnce(pWidget, pData);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		if ( !__xuiScrollBarDataAlive(pWidget, pData) ) return XUI_OK;
		iSteps++;
	}
	if ( pData->iRepeatPart != XUI_SCROLLBAR_PART_NONE && pData->fRepeatRemaining <= 0.0 ) {
		pData->fRepeatRemaining = XUI_SCROLLBAR_REPEAT_INTERVAL;
	}
	return XUI_OK;
}

static int __xuiScrollBarUpdate(xui_widget pWidget, float fDelta, void* pUser)
{
	return __xuiScrollBarUpdateRepeat(pWidget, (xui_scrollbar_data_t*)pUser, fDelta);
}

static int __xuiScrollBarDragTrackChanged(xui_widget pWidget, xui_scrollbar_data_t* pData)
{
	xui_scrollbar_data_t tResolved;
	xui_rect_t tTrack;
	float fStart, fLen;

	__xuiScrollBarResolve(pWidget, pData, &tResolved, 0);
	tTrack = __xuiScrollBarTrackRect(&tResolved, xuiWidgetGetContentRect(pWidget));
	fStart = __xuiScrollBarAxisStart(pData, xuiWidgetGetWorldRect(pWidget)) +
		__xuiScrollBarAxisStart(pData, tTrack);
	fLen = __xuiScrollBarAxisLen(pData, tTrack);
	return __xuiScrollBarCrossLen(pData, tTrack) <= 0.0f || fStart != pData->fDragTrackStart ||
		fLen != pData->fDragTrackLen || __xuiScrollBarThumbLen(&tResolved, fLen) != pData->fDragThumbLen;
}

static int __xuiScrollBarDragValue(xui_widget pWidget, xui_scrollbar_data_t* pData, const xui_event_t* pEvent)
{
	float fMouse;
	double fRange;
	double fValue;

	if ( (pWidget == NULL) || (pData == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	/* Check at the sample as well as on bounds events: style can change the track
	 * without moving the widget, and input can precede a queued bounds event. */
	if ( __xuiScrollBarDragTrackChanged(pWidget, pData) ) {
		__xuiScrollBarCancelDrag(pWidget, pData);
		return XUI_OK;
	}
	fRange = __xuiScrollBarRange(pData);
	if ( (pData->fDragTravel <= 0.0f) || (fRange <= 0.0f) ) {
		return XUI_OK;
	}
	fMouse = __xuiScrollBarAxisPoint(pData, pEvent->fX, pEvent->fY);
	fValue = (double)pData->fDragStartValue +
		((double)fMouse - (double)pData->fDragStartMouse) / pData->fDragTravel * fRange;
	if ( fValue <= (double)pData->fMin ) fValue = pData->fMin;
	if ( fValue >= (double)pData->fMax ) fValue = pData->fMax;
	return __xuiScrollBarSetValueInternal(pWidget, pData, (float)fValue, XUI_SCROLLBAR_SET_POINTER);
}

static int __xuiScrollBarResetDrag(xui_widget pWidget, xui_scrollbar_data_t* pData)
{
	pData->bDraggingThumb = 0;
	pData->bPointerActive = 0;
	pData->bPressFocused = 0;
	pData->iActivePointerId = 0;
	pData->iActivePointerType = XUI_POINTER_TYPE_MOUSE;
	__xuiScrollBarStopRepeat(pData);
	return __xuiScrollBarSetParts(pWidget, pData, pData->iHoverPart, XUI_SCROLLBAR_PART_NONE);
}

static void __xuiScrollBarCancelDrag(xui_widget pWidget, xui_scrollbar_data_t* pData)
{
	xui_context pContext;
	uint64_t iPointerId;
	int iPointerType;

	if ( pData == NULL || !pData->bPointerActive ) {
		return;
	}
	pContext = xuiWidgetGetContext(pWidget);
	iPointerId = pData->iActivePointerId;
	iPointerType = pData->iActivePointerType;
	(void)__xuiScrollBarResetDrag(pWidget, pData);
	if ( xuiInternalContextIsValid(pContext) &&
	     xuiGetPointerCaptureEx(pContext, iPointerId, iPointerType) == pWidget ) {
		(void)xuiReleasePointerCaptureEx(pContext, iPointerId, iPointerType, pWidget);
	}
}

static void __xuiScrollBarCancelAction(xui_widget pWidget, void* pUser)
{
	xui_scrollbar_data_t* pData;

	(void)pUser;
	pData = __xuiScrollBarGetData(pWidget);
	__xuiScrollBarCancelDrag(pWidget, pData);
}

static int __xuiScrollBarPointerDown(xui_widget pWidget, xui_scrollbar_data_t* pData, const xui_event_t* pEvent)
{
	xui_scrollbar_data_t tResolved;
	xui_context pContext;
	int iPart;
	int iDirection;
	int iRet;
	float fAxis;
	float fStep;

	if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) {
		return XUI_OK;
	}
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		return XUI_OK;
	}
	if ( pData->bPointerActive ) {
		return __xuiScrollBarPointerMatches(pData, pEvent) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
	}
	if ( pData->fMin == pData->fMax ) return XUI_OK;
	__xuiScrollBarResolve(pWidget, pData, &tResolved, 0);
	iPart = __xuiScrollBarHitPart(pWidget, pData, &tResolved, pEvent->fX, pEvent->fY);
	if ( iPart == XUI_SCROLLBAR_PART_NONE ) {
		__xuiScrollBarStopRepeat(pData);
		(void)__xuiScrollBarSetParts(pWidget, pData, XUI_SCROLLBAR_PART_NONE, XUI_SCROLLBAR_PART_NONE);
		return XUI_OK;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( xuiWidgetGetEffectiveFocusable(pWidget) && xuiGetFocusWidget(pContext) != pWidget ) {
		iRet = xuiSetFocusWidget(pContext, pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiScrollBarDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) ||
		     pData->bPointerActive || pData->fMin == pData->fMax ) return XUI_EVENT_DISPATCH_STOP;
		__xuiScrollBarResolve(pWidget, pData, &tResolved, 0);
		iPart = __xuiScrollBarHitPart(pWidget, pData, &tResolved, pEvent->fX, pEvent->fY);
		if ( iPart == XUI_SCROLLBAR_PART_NONE ) return XUI_EVENT_DISPATCH_STOP;
	}
	iRet = xuiSetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType, pWidget);
	if ( !__xuiScrollBarDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
	pData->bPointerActive = 1;
	pData->bPressFocused = xuiGetFocusWidget(pContext) == pWidget;
	pData->iActivePointerId = pEvent->iPointerId;
	pData->iActivePointerType = pEvent->iPointerType;
	if ( iRet != XUI_OK || !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ||
	     xuiGetPointerCaptureEx(pContext, pEvent->iPointerId,
	      pEvent->iPointerType) != pWidget ) {
		__xuiScrollBarCancelDrag(pWidget, pData);
		return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	iRet = __xuiScrollBarSetParts(pWidget, pData, iPart, iPart);
	if ( iRet != XUI_OK ) {
		__xuiScrollBarCancelDrag(pWidget, pData);
		return iRet;
	}
	fAxis = __xuiScrollBarEventAxis(pWidget, pData, pEvent);
	if ( iPart == XUI_SCROLLBAR_PART_THUMB ) {
		__xuiScrollBarStopRepeat(pData);
		pData->bDraggingThumb = 1;
		pData->fDragStartMouse = __xuiScrollBarAxisPoint(pData, pEvent->fX, pEvent->fY);
		pData->fDragStartValue = pData->fValue;
		pData->fDragTrackStart = __xuiScrollBarAxisStart(pData, xuiWidgetGetWorldRect(pWidget)) +
			__xuiScrollBarAxisStart(pData, pData->tTrackRect);
		pData->fDragTrackLen = __xuiScrollBarAxisLen(pData, pData->tTrackRect);
		pData->fDragThumbLen = __xuiScrollBarThumbLen(&tResolved, pData->fDragTrackLen);
		/* Snapped thumb length can vary by a pixel as it moves. */
		pData->fDragTravel = pData->fDragTrackLen - __xuiScrollBarAxisLen(pData, pData->tThumbRect);
		return XUI_EVENT_DISPATCH_STOP;
	}
	iDirection = (iPart == XUI_SCROLLBAR_PART_TRACK) ? __xuiScrollBarTrackDirectionAtAxis(pData, fAxis) :
		(iPart == XUI_SCROLLBAR_PART_DECREASE ? -1 : 1);
	if ( iDirection != 0 ) {
		fStep = (iPart == XUI_SCROLLBAR_PART_TRACK) ? __xuiScrollBarLargeStep(pData) : __xuiScrollBarSmallStep(pData);
		__xuiScrollBarStartRepeat(pData, iPart, iDirection, pEvent);
		iRet = __xuiScrollBarStepValue(pWidget, pData, (double)fStep * iDirection, XUI_SCROLLBAR_SET_POINTER);
		if ( iRet != XUI_OK ) {
			__xuiScrollBarCancelDrag(pWidget, pData);
			return iRet;
		}
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiScrollBarPointerMove(xui_widget pWidget, xui_scrollbar_data_t* pData, const xui_event_t* pEvent)
{
	xui_scrollbar_data_t tResolved;
	xui_context pContext;
	int iPart;
	int iRet;

	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->bPointerActive && !__xuiScrollBarPointerMatches(pData, pEvent) ) return XUI_OK;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		if ( pData->bPointerActive ) __xuiScrollBarCancelDrag(pWidget, pData);
		return __xuiScrollBarSetParts(pWidget, pData,
			XUI_SCROLLBAR_PART_NONE, XUI_SCROLLBAR_PART_NONE);
	}
	if ( (pData->bDraggingThumb != 0) &&
	     (xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) == pWidget) ) {
		iRet = __xuiScrollBarDragValue(pWidget, pData, pEvent);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiScrollBarDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			__xuiScrollBarCancelDrag(pWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( !__xuiScrollBarPointerMatches(pData, pEvent) ) return XUI_EVENT_DISPATCH_STOP;
		__xuiScrollBarResolve(pWidget, pData, &tResolved, 0);
		iPart = __xuiScrollBarHitPart(pWidget, pData, &tResolved,
			pEvent->fX, pEvent->fY);
		iRet = __xuiScrollBarSetParts(pWidget, pData, iPart, pData->iActivePart);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( (pData->iRepeatPart != XUI_SCROLLBAR_PART_NONE) &&
	     (xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) == pWidget) ) {
		pData->fRepeatX = pEvent->fX;
		pData->fRepeatY = pEvent->fY;
	}
	__xuiScrollBarResolve(pWidget, pData, &tResolved, 0);
	iPart = __xuiScrollBarHitPart(pWidget, pData, &tResolved, pEvent->fX, pEvent->fY);
	return __xuiScrollBarSetParts(pWidget, pData, iPart, pData->iActivePart);
}

static int __xuiScrollBarPointerUp(xui_widget pWidget, xui_scrollbar_data_t* pData, const xui_event_t* pEvent)
{
	xui_scrollbar_data_t tResolved;
	xui_context pContext;
	int bWasActive;
	int iHoverPart;
	int iRet;

	if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) {
		return XUI_OK;
	}
	if ( !__xuiScrollBarPointerMatches(pData, pEvent) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	bWasActive = (pData->bDraggingThumb != 0) ||
	             (pData->iActivePart != XUI_SCROLLBAR_PART_NONE) ||
	             (xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) == pWidget);
	if ( (pData->bDraggingThumb != 0) &&
	     (xuiGetPointerCaptureEx(pContext, pEvent->iPointerId,
	      pEvent->iPointerType) == pWidget) &&
	     xuiWidgetGetEffectiveEnabled(pWidget) &&
	     xuiWidgetGetEffectiveVisible(pWidget) ) {
		iRet = __xuiScrollBarDragValue(pWidget, pData, pEvent);
		if ( iRet != XUI_OK ) {
			__xuiScrollBarCancelDrag(pWidget, pData);
			return iRet;
		}
		if ( !__xuiScrollBarDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		if ( !__xuiScrollBarPointerMatches(pData, pEvent) ) return XUI_EVENT_DISPATCH_STOP;
	}
	iHoverPart = XUI_SCROLLBAR_PART_NONE;
	if ( xuiWidgetGetEffectiveEnabled(pWidget) &&
	     xuiWidgetGetEffectiveVisible(pWidget) ) {
		__xuiScrollBarResolve(pWidget, pData, &tResolved, 0);
		iHoverPart = __xuiScrollBarHitPart(pWidget, pData, &tResolved,
			pEvent->fX, pEvent->fY);
	}
	iRet = __xuiScrollBarSetParts(pWidget, pData, iHoverPart,
		pData->iActivePart);
	if ( iRet != XUI_OK ) {
		__xuiScrollBarCancelDrag(pWidget, pData);
		return iRet;
	}
	__xuiScrollBarCancelDrag(pWidget, pData);
	return bWasActive ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
}

static int __xuiScrollBarWheel(xui_widget pWidget, xui_scrollbar_data_t* pData, const xui_event_t* pEvent)
{
	float fDelta;
	float fOldValue;
	float fStep;
	int iRet;

	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		return XUI_OK;
	}
	fDelta = pEvent->fWheelY;
	if ( pData->iOrientation == XUI_ORIENTATION_HORIZONTAL && pEvent->fWheelX != 0.0f )
		fDelta = pEvent->fWheelX;
	if ( !isfinite(fDelta) || fDelta == 0.0f ) {
		return XUI_OK;
	}
	fStep = __xuiScrollBarSmallStep(pData);
	fOldValue = pData->fValue;
	iRet = __xuiScrollBarStepValue(pWidget, pData,
		-(double)fDelta * (double)fStep, XUI_SCROLLBAR_SET_ADJUST);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiScrollBarDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
	return (pData->fValue != fOldValue) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
}

static int __xuiScrollBarKeyDown(xui_widget pWidget, xui_scrollbar_data_t* pData, const xui_event_t* pEvent)
{
	float fStep;
	int iRet;

	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		return XUI_OK;
	}
	if ( pData->fMin == pData->fMax ) return XUI_OK;
	switch ( pEvent->iKey ) {
	case XUI_KEY_ESCAPE:
		if ( !pData->bPointerActive ) return XUI_OK;
		__xuiScrollBarCancelDrag(pWidget, pData);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_HOME:
		iRet = __xuiScrollBarSetValueInternal(pWidget, pData, pData->fMin, XUI_SCROLLBAR_SET_ADJUST);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_END:
		iRet = __xuiScrollBarSetValueInternal(pWidget, pData, pData->fMax, XUI_SCROLLBAR_SET_ADJUST);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_PAGE_UP:
		iRet = __xuiScrollBarStepValue(pWidget, pData, -__xuiScrollBarLargeStep(pData), XUI_SCROLLBAR_SET_ADJUST);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_PAGE_DOWN:
		iRet = __xuiScrollBarStepValue(pWidget, pData, __xuiScrollBarLargeStep(pData), XUI_SCROLLBAR_SET_ADJUST);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_UP:
	case XUI_KEY_LEFT:
		fStep = -__xuiScrollBarSmallStep(pData);
		iRet = __xuiScrollBarStepValue(pWidget, pData, fStep, XUI_SCROLLBAR_SET_ADJUST);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_DOWN:
	case XUI_KEY_RIGHT:
		fStep = __xuiScrollBarSmallStep(pData);
		iRet = __xuiScrollBarStepValue(pWidget, pData, fStep, XUI_SCROLLBAR_SET_ADJUST);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiScrollBarEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_scrollbar_data_t* pData;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiScrollBarGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_MOVE:
		if ( (pEvent->pTarget != pWidget) && !pData->bPointerActive ) return XUI_OK;
		return __xuiScrollBarPointerMove(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_LEAVE:
		if ( (pEvent->pTarget != pWidget) && !pData->bPointerActive ) return XUI_OK;
		if ( pData->bPointerActive && !__xuiScrollBarPointerMatches(pData, pEvent) ) return XUI_OK;
		return __xuiScrollBarSetParts(pWidget, pData,
			XUI_SCROLLBAR_PART_NONE, pData->iActivePart);
	case XUI_EVENT_POINTER_DOWN:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		return __xuiScrollBarPointerDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_UP:
		return __xuiScrollBarPointerUp(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_CLICK:
		if ( (pEvent->pTarget == pWidget) && (pEvent->iButton == XUI_POINTER_BUTTON_LEFT) &&
		     pData->fMin != pData->fMax ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_WHEEL:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		return __xuiScrollBarWheel(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		/* A queued loss can arrive after another press has already captured this pointer. */
		if ( __xuiScrollBarPointerMatches(pData, pEvent) &&
		     xuiGetPointerCaptureEx(xuiWidgetGetContext(pWidget), pEvent->iPointerId, pEvent->iPointerType) != pWidget ) {
			return __xuiScrollBarResetDrag(pWidget, pData);
		}
		return XUI_OK;
	case XUI_EVENT_FOCUS:
		return __xuiScrollBarSyncState(pWidget, pData);
	case XUI_EVENT_BLUR:
		__xuiScrollBarCancelDrag(pWidget, pData);
		return __xuiScrollBarSyncState(pWidget, pData);
	case XUI_EVENT_KEY_DOWN:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		return __xuiScrollBarKeyDown(pWidget, pData, pEvent);
	case XUI_EVENT_BOUNDS_CHANGED:
		if ( pEvent->pTarget == pWidget && pData->bDraggingThumb && __xuiScrollBarDragTrackChanged(pWidget, pData) )
			__xuiScrollBarCancelDrag(pWidget, pData);
		return XUI_OK;
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			__xuiScrollBarCancelDrag(pWidget, pData);
			iRet = __xuiScrollBarSetParts(pWidget, pData,
				XUI_SCROLLBAR_PART_NONE, XUI_SCROLLBAR_PART_NONE);
			if ( iRet != XUI_OK ) return iRet;
		}
		iRet = __xuiScrollBarSyncState(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiScrollBarDrawRectStroke(xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (fWidth <= 0.0f) || (__xuiScrollBarColorAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	fWidth = xuiInternalSnapSize(fWidth);
	tRect = xuiInternalStrokeCenterRectInside(tRect, fWidth, NULL);
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	return xuiInternalDrawRectStroke(pDraw, tRect, fWidth, iColor);
}

static int __xuiScrollBarDrawArrow(xui_draw_context pDraw, const xui_scrollbar_data_t* pData, xui_rect_t tRect, int bEnd, uint32_t iColor)
{
	xui_vec2_t tA;
	xui_vec2_t tB;
	xui_vec2_t tC;
	float fCX;
	float fCY;
	float fSize;

	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (__xuiScrollBarColorAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	fCX = tRect.fX + tRect.fW * 0.5f;
	fCY = tRect.fY + tRect.fH * 0.5f;
	float fSide = __xuiScrollBarMinFloat(tRect.fW, tRect.fH);
	/* A solid triangle stays legible when two strokes would merge. */
	if ( pData->iArrowStyle == XUI_SCROLLBAR_ARROW_CHEVRON && fSide >= 12.0f ) {
		float fHalf = fmaxf(2.5f, roundf(fSide * 0.19f));
		float fWidth = fSide >= 18.0f ? 1.8f : 1.45f;
		float fDirection = bEnd ? 1.0f : -1.0f;
		/* Extend each 45-degree stroke by half a pen width at the join. */
		float fJoin = fWidth * 0.35355339f;
		float fBase = -fHalf * 0.5f * fDirection;
		float fTip = (fHalf * 0.5f + fJoin) * fDirection;
		for ( int sign = -1; sign <= 1; sign += 2 ) {
			if ( pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
				tA = (xui_vec2_t){fCX + fBase, fCY + sign * fHalf};
				tB = (xui_vec2_t){fCX + fTip, fCY - sign * fJoin};
			} else {
				tA = (xui_vec2_t){fCX + sign * fHalf, fCY + fBase};
				tB = (xui_vec2_t){fCX - sign * fJoin, fCY + fTip};
			}
			int iRet = xuiInternalDrawLine(pDraw, tA.fX, tA.fY, tB.fX, tB.fY, fWidth, iColor);
			if ( iRet != XUI_OK ) return iRet;
		}
		return XUI_OK;
	}
	fSize = fSide * 0.26f;
	if ( fSize < 3.0f ) fSize = __xuiScrollBarMinFloat(3.0f, fSide * 0.5f);
	if ( pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		if ( bEnd ) {
			tA = (xui_vec2_t){fCX + fSize * 0.55f, fCY};
			tB = (xui_vec2_t){fCX - fSize * 0.45f, fCY - fSize};
			tC = (xui_vec2_t){fCX - fSize * 0.45f, fCY + fSize};
		} else {
			tA = (xui_vec2_t){fCX - fSize * 0.55f, fCY};
			tB = (xui_vec2_t){fCX + fSize * 0.45f, fCY - fSize};
			tC = (xui_vec2_t){fCX + fSize * 0.45f, fCY + fSize};
		}
	} else if ( bEnd ) {
		tA = (xui_vec2_t){fCX, fCY + fSize * 0.55f};
		tB = (xui_vec2_t){fCX - fSize, fCY - fSize * 0.45f};
		tC = (xui_vec2_t){fCX + fSize, fCY - fSize * 0.45f};
	} else {
		tA = (xui_vec2_t){fCX, fCY - fSize * 0.55f};
		tB = (xui_vec2_t){fCX - fSize, fCY + fSize * 0.45f};
		tC = (xui_vec2_t){fCX + fSize, fCY + fSize * 0.45f};
	}
	return xuiInternalDrawTriangleFill(pDraw, tA, tB, tC, iColor);
}

/* Tint the existing face, including buttons which only appear on hover. */
static uint32_t __xuiScrollBarHoverFill(uint32_t iFace, uint32_t iHover)
{
	if ( !__xuiScrollBarColorAlpha(iHover) ) return iFace;
	if ( !__xuiScrollBarColorAlpha(iFace) ) iFace = 0xffffffffu;
	uint32_t iColor = iFace & 0xffu;
	for ( int i = 8; i <= 24; i += 8 ) {
		uint32_t channel = (7 * ((iFace >> i) & 255u) + ((iHover >> i) & 255u)) / 8;
		iColor |= channel << i;
	}
	return iColor;
}

static int __xuiScrollBarDrawButton(xui_draw_context pDraw, const xui_scrollbar_data_t* pData,
	xui_rect_t tButton, int iPart, uint32_t iStateId)
{
	if ( tButton.fW <= 0 || tButton.fH <= 0 ) return XUI_OK;
	xui_rect_t tVisual = __xuiScrollBarButtonVisualRect(tButton);
	uint32_t iFill = pData->iButtonColor;
	uint32_t iIcon = pData->iButtonIconColor;
	uint32_t iAlpha = __xuiScrollBarColorAlpha(iIcon);
	if ( (iStateId & XUI_WIDGET_STATE_DISABLED) != 0 ) {
		iFill = __xuiScrollBarColorWithAlpha(iFill, __xuiScrollBarColorAlpha(iFill) * 120 / 255);
		iIcon = __xuiScrollBarColorWithAlpha(iIcon, iAlpha * 100 / 255);
	} else if ( __xuiScrollBarStateActivePart(iStateId) == iPart ) {
		iFill = pData->iActiveColor;
		if ( __xuiScrollBarColorAlpha(iFill) ) {
			/* Keep a contrasting arrow on custom light and dark accent colors. */
			uint32_t luma = 299 * (iFill >> 24) + 587 * ((iFill >> 16) & 255u) + 114 * ((iFill >> 8) & 255u);
			iIcon = (luma >= 150000 ? 0u : 0xffffff00u) | iAlpha;
		}
	} else if ( __xuiScrollBarStateHoverPart(iStateId) == iPart ) {
		iFill = __xuiScrollBarHoverFill(iFill, pData->iHoverColor);
		if ( __xuiScrollBarColorAlpha(pData->iHoverColor) ) {
			iIcon = __xuiScrollBarColorWithAlpha(pData->iHoverColor, iAlpha);
		}
	}
	int iRet = xuiInternalDrawBox(pDraw, tVisual, pData->fButtonRadius, iFill, 0, 0);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiScrollBarDrawArrow(pDraw, pData, tVisual, iPart == XUI_SCROLLBAR_PART_INCREASE, iIcon);
}

static uint32_t __xuiScrollBarPartFillColor(const xui_scrollbar_data_t* pData, uint32_t iStateId, int iPart)
{
	int iHoverPart;
	int iActivePart;

	if ( (iStateId & XUI_WIDGET_STATE_DISABLED) != 0 ) {
		return pData->iDisabledColor;
	}
	iHoverPart = __xuiScrollBarStateHoverPart(iStateId);
	iActivePart = __xuiScrollBarStateActivePart(iStateId);
	if ( iActivePart == iPart ) {
		return pData->iActiveColor;
	}
	if ( iHoverPart == iPart ) {
		return pData->iHoverColor;
	}
	return pData->iThumbColor;
}

static int __xuiScrollBarCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_scrollbar_data_t* pData;
	xui_scrollbar_data_t tResolved;
	xui_rect_t tContent;
	xui_rect_t tTrackVisual;
	xui_rect_t tFocus;
	uint32_t iTrackColor;
	uint32_t iThumbColor;
	int iRet;

	(void)pUser;
	pData = __xuiScrollBarGetData(pWidget);
	if ( (pData == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiScrollBarResolve(pWidget, pData, &tResolved, 1);
	__xuiScrollBarUpdateRects(pWidget, pData, &tResolved);
	tContent = xuiWidgetGetContentRect(pWidget);
	tTrackVisual = __xuiScrollBarVisualTrackRect(&tResolved, pData->tTrackRect, tContent);
	iTrackColor = ((iStateId & XUI_WIDGET_STATE_DISABLED) != 0) ? __xuiScrollBarColorWithAlpha(tResolved.iDisabledColor, 88) : tResolved.iTrackColor;
	iThumbColor = __xuiScrollBarPartFillColor(&tResolved, iStateId, XUI_SCROLLBAR_PART_THUMB);
	if ( tResolved.iMode == XUI_SCROLLBAR_MODE_FULL ) {
		iRet = __xuiScrollBarDrawButton(pDraw, &tResolved, pData->tDecreaseRect, XUI_SCROLLBAR_PART_DECREASE, iStateId);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiScrollBarDrawButton(pDraw, &tResolved, pData->tIncreaseRect, XUI_SCROLLBAR_PART_INCREASE, iStateId);
		if ( iRet != XUI_OK ) return iRet;
	}
	float fTrackRadius = xuiInternalStyleRadius(pWidget, "scrollbar.track.radius", pData->fTrackRadius);
	float fThumbRadius = xuiInternalStyleRadius(pWidget, "scrollbar.thumb.radius", pData->fThumbRadius);
	iRet = xuiInternalDrawBox(pDraw, tTrackVisual, fTrackRadius, iTrackColor, 0, 0);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawBox(pDraw, pData->tThumbRect, fThumbRadius, iThumbColor, 0, 0);
	if ( iRet != XUI_OK ) return iRet;
	if ( (iStateId & XUI_WIDGET_STATE_FOCUS) != 0 ) {
		tFocus = xuiInternalInsetRect(tTrackVisual, -1.0f);
		uint32_t iFocus = __xuiScrollBarColorWithAlpha(tResolved.iFocusColor, 130);
		iRet = fTrackRadius == 0 ? __xuiScrollBarDrawRectStroke(pDraw, tFocus, 1.0f, iFocus) :
			xuiInternalDrawBox(pDraw, tFocus, xuiInternalBoxRadius(tTrackVisual, fTrackRadius) + 1, 0, 1, iFocus);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiScrollBarContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_scrollbar_data_t* pData;
	float fThickness;
	float fLong;

	(void)pUser;
	if ( pSize == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiScrollBarGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fThickness = pData->fThickness;
	(void)__xuiScrollBarStyleFloat(pWidget, "scrollbar.thickness", &fThickness);
	if ( fThickness <= 0.0f ) fThickness = (pData->iMode == XUI_SCROLLBAR_MODE_COMPACT) ? 8.0f : 18.0f;
	fLong = fThickness * 6.0f;
	if ( fLong < 96.0f ) {
		fLong = 96.0f;
	}
	if ( fThickness > XUI_LAYOUT_UNBOUNDED ) fThickness = XUI_LAYOUT_UNBOUNDED;
	if ( fLong > XUI_LAYOUT_UNBOUNDED ) fLong = XUI_LAYOUT_UNBOUNDED;
	if ( pData->iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		*pSize = (xui_vec2_t){fLong, fThickness};
	} else {
		*pSize = (xui_vec2_t){fThickness, fLong};
	}
	if ( (tConstraint.fX >= 0.0f) &&
	     (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) &&
	     (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static void __xuiScrollBarDefaultLayout(xui_layout_t* pLayout)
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

static void __xuiScrollBarDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiScrollBarInitCacheStates(xui_widget pWidget)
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
		iRet = xuiWidgetSetCacheStateId(pWidget, i, 0x78000000u + (uint32_t)i);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 0; i < (int)(sizeof(arrState) / sizeof(arrState[0])); i++ ) {
		iRet = xuiWidgetSetCacheStateId(pWidget, i, arrState[i]);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiScrollBarInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetCancelAction(pWidget, __xuiScrollBarCancelAction, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_ENTER, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CLICK, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_WHEEL, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BOUNDS_CHANGED, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiScrollBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiScrollBarEvent, NULL);
	return iRet;
}

static int __xuiScrollBarInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_scrollbar_data_t* pData;
	const xui_scrollbar_desc_t* pDesc;
	float fMin;
	float fMax;
	float fPage;
	int iRet;

	(void)pUser;
	pData = (xui_scrollbar_data_t*)pTypeData;
	pDesc = (const xui_scrollbar_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiScrollBarDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pData, 0, sizeof(*pData));
	fMin = (pDesc != NULL) ? pDesc->fMin : 0.0f;
	fMax = (pDesc != NULL) ? pDesc->fMax : 1.0f;
	if ( (pDesc == NULL) || (fMin == 0.0f && fMax == 0.0f) ) {
		fMax = 1.0f;
	}
	fPage = (pDesc != NULL && pDesc->fPage > 0.0f) ? pDesc->fPage : 0.2f;
	__xuiScrollBarNormalizeRange(&fMin, &fMax, &fPage);
	pData->fMin = fMin;
	pData->fMax = fMax;
	pData->fPage = fPage;
	pData->fValue = __xuiScrollBarClampFloat((pDesc != NULL) ? pDesc->fValue : fMin, fMin, fMax);
	pData->fSmallStep = (pDesc != NULL && pDesc->fSmallStep > 0.0f) ? pDesc->fSmallStep : 0.0f;
	pData->fLargeStep = (pDesc != NULL && pDesc->fLargeStep > 0.0f) ? pDesc->fLargeStep : 0.0f;
	pData->fThickness = (pDesc != NULL && pDesc->fThickness > 0.0f) ? pDesc->fThickness : 0.0f;
	pData->fMinThumbSize = (pDesc != NULL && pDesc->fMinThumbSize > 0.0f) ? pDesc->fMinThumbSize : 18.0f;
	pData->fButtonSize = (pDesc != NULL && pDesc->fButtonSize > 0.0f) ? pDesc->fButtonSize : 0.0f;
	pData->iTrackColor = (pDesc != NULL && pDesc->iTrackColor != 0) ? pDesc->iTrackColor : XUI_COLOR_RGBA(222, 232, 243, 255);
	pData->iThumbColor = (pDesc != NULL && pDesc->iThumbColor != 0) ? pDesc->iThumbColor : XUI_COLOR_RGBA(126, 161, 196, 245);
	pData->iHoverColor = (pDesc != NULL && pDesc->iHoverColor != 0) ? pDesc->iHoverColor : XUI_COLOR_RGBA(76, 136, 204, 250);
	pData->iActiveColor = (pDesc != NULL && pDesc->iActiveColor != 0) ? pDesc->iActiveColor : XUI_COLOR_RGBA(47, 128, 237, 255);
	pData->iFocusColor = (pDesc != NULL && pDesc->iFocusColor != 0) ? pDesc->iFocusColor : XUI_COLOR_RGBA(47, 128, 237, 180);
	pData->iDisabledColor = (pDesc != NULL && pDesc->iDisabledColor != 0) ? pDesc->iDisabledColor : XUI_COLOR_RGBA(181, 190, 204, 135);
	pData->iButtonColor = (pDesc != NULL && pDesc->iButtonColor != 0) ? pDesc->iButtonColor : XUI_COLOR_RGBA(244, 248, 253, 255);
	pData->iButtonIconColor = (pDesc != NULL && pDesc->iButtonIconColor != 0) ? pDesc->iButtonIconColor : XUI_COLOR_RGBA(88, 114, 145, 255);
	pData->iOrientation = (pDesc != NULL && __xuiScrollBarOrientationValid(pDesc->iOrientation)) ? pDesc->iOrientation : XUI_ORIENTATION_VERTICAL;
	pData->iMode = (pDesc != NULL && __xuiScrollBarModeValid(pDesc->iMode)) ? pDesc->iMode : XUI_SCROLLBAR_MODE_FULL;
	pData->iButtonMode = (pDesc != NULL && __xuiScrollBarButtonModeValid(pDesc->iButtonMode)) ? pDesc->iButtonMode : XUI_SCROLLBAR_BUTTONS_AUTO;
	pData->iHoverPart = XUI_SCROLLBAR_PART_NONE;
	pData->iActivePart = XUI_SCROLLBAR_PART_NONE;
	iRet = xuiWidgetSetPadding(pWidget, (xui_thickness_t){0.0f, 0.0f, 0.0f, 0.0f});
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiScrollBarInitCacheStates(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiScrollBarInitEvents(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiScrollBarSyncState(pWidget, pData);
}

static void __xuiScrollBarDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_scrollbar_data_t* pData;

	(void)pUser;
	pData = (xui_scrollbar_data_t*)pTypeData;
	if ( pData != NULL ) {
		__xuiScrollBarCancelDrag(pWidget, pData);
		memset(pData, 0, sizeof(*pData));
	}
}

static void __xuiScrollBarRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static void __xuiScrollBarRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	xuiInternalRegisterRadius(pContext, pType, "scrollbar.track.radius");
	xuiInternalRegisterRadius(pContext, pType, "scrollbar.thumb.radius");
	xuiInternalRegisterRadius(pContext, pType, "scrollbar.button.radius");
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.track.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.thumb.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.thumb.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.thumb.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.focus.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.disabled.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.button.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.arrow.style", XUI_STYLE_VALUE_INT, iPaintDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.button.icon_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.thickness", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.min_thumb_size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiScrollBarRegisterStyleProperty(pContext, pType, "scrollbar.button_size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
}

static int __xuiScrollBarAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	if ( (pData == NULL) || (pNode == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_SCROLLBAR;
	pNode->sName = xuiWidgetGetAccessibleName(pWidget);
	pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
	(void)snprintf(pWidget->sAccessibleValue, sizeof(pWidget->sAccessibleValue), "%.9g", (double)pData->fValue);
	pNode->sValue = pWidget->sAccessibleValue;
	pNode->tRange.iSize = sizeof(pNode->tRange);
	pNode->tRange.fValue = pData->fValue;
	pNode->tRange.fMin = pData->fMin;
	pNode->tRange.fMax = pData->fMax;
	pNode->tRange.fStep = __xuiScrollBarSmallStep(pData);
	pNode->tRange.fPageStep = __xuiScrollBarLargeStep(pData);
	if ( pData->iOrientation == XUI_ORIENTATION_VERTICAL ) pNode->iState |= XUI_ACCESSIBLE_STATE_VERTICAL;
	if ( pData->fMin == pData->fMax ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_READONLY;
		pNode->iActions = 0;
	} else {
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_INCREMENT) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_DECREMENT);
	}
	return XUI_OK;
}

static int __xuiScrollBarAccessibleAction(xui_widget pWidget, int iAction, const void* pPayload)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	double fValue;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fMin == pData->fMax ) return XUI_ERROR_UNSUPPORTED;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_VALUE ) {
		const xui_accessible_value_t* pValue = (const xui_accessible_value_t*)pPayload;
		if ( pValue == NULL || pValue->iSize < sizeof(*pValue) || pValue->iType != XUI_ACCESSIBLE_VALUE_NUMBER )
			return XUI_ERROR_INVALID_ARGUMENT;
		fValue = pValue->fNumber;
		if ( !(fValue >= pData->fMin && fValue <= pData->fMax) ) return XUI_ERROR_INVALID_ARGUMENT;
	} else if ( iAction == XUI_ACCESSIBLE_ACTION_INCREMENT || iAction == XUI_ACCESSIBLE_ACTION_DECREMENT ) {
		return __xuiScrollBarStepValue(pWidget, pData,
			(iAction == XUI_ACCESSIBLE_ACTION_INCREMENT ? 1.0 : -1.0) *
			(double)__xuiScrollBarSmallStep(pData), XUI_SCROLLBAR_SET_ADJUST);
	} else return XUI_ERROR_UNSUPPORTED;
	return __xuiScrollBarSetValueInternal(pWidget, pData, (float)fValue, XUI_SCROLLBAR_SET_ADJUST);
}

static const xui_internal_accessibility_adapter_t g_xuiScrollBarAccessible = {
	.getNode = __xuiScrollBarAccessibleNode, .performAction = __xuiScrollBarAccessibleAction
};

static int __xuiScrollBarQueryCursor(xui_widget pWidget, int iX, int iY, void* pUser)
{
	(void)iX;
	(void)iY;
	(void)pUser;
	return xuiWidgetGetEffectiveEnabled(pWidget) ? XUI_CURSOR_ARROW : XUI_CURSOR_NOT_ALLOWED;
}

XUI_API xui_widget_type xuiScrollBarGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "scrollbar");
	if ( pType != NULL ) {
		__xuiScrollBarRegisterStyleProperties(pContext, pType);
		pType->pAccessibleAdapter = &g_xuiScrollBarAccessible;
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "scrollbar";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_scrollbar_data_t);
	tDesc.onInit = __xuiScrollBarInit;
	tDesc.onDestroy = __xuiScrollBarDestroy;
	tDesc.onContentMeasure = __xuiScrollBarContentMeasure;
	tDesc.onCacheRender = __xuiScrollBarCacheRender;
	tDesc.onUpdate = __xuiScrollBarUpdate;
	tDesc.onQueryCursor = __xuiScrollBarQueryCursor;
	__xuiScrollBarDefaultLayout(&tDesc.tLayout);
	__xuiScrollBarDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiScrollBarRegisterStyleProperties(pContext, pType);
	pType->pAccessibleAdapter = &g_xuiScrollBarAccessible;
	return pType;
}

static int __xuiScrollBarCreateWithOwner(xui_context pContext, xui_widget* ppWidget, const xui_scrollbar_desc_t* pDesc,xui_widget pNativeOwner)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) ||
	     !__xuiScrollBarDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiScrollBarGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return (pNativeOwner ? xuiInternalWidgetCreatePart(pNativeOwner,pType,ppWidget,pDesc) : xuiWidgetCreateTyped(pContext,pType,ppWidget,pDesc));
}

XUI_API int xuiScrollBarCreate(xui_context pContext, xui_widget* ppWidget, const xui_scrollbar_desc_t* pDesc)
{return __xuiScrollBarCreateWithOwner(pContext,ppWidget,pDesc,NULL);}
int xuiInternalScrollBarCreatePart(xui_widget pOwner,xui_widget* ppWidget,const xui_scrollbar_desc_t* pDesc)
{
    if(ppWidget)*ppWidget=NULL;
    if(!xuiInternalWidgetIsValid(pOwner) || !ppWidget)return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=xuiWidgetGetContext(pOwner);
    xuiInternalOperationEnter(context);
    int status=__xuiScrollBarCreateWithOwner(context,ppWidget,pDesc,pOwner);
    if(status==XUI_OK)(*ppWidget)->bLayoutParentLocalRect=1;
    xuiInternalOperationLeave(context);
    return status;
}

XUI_API int xuiScrollBarSetTrackRadius(xui_widget pWidget, float fRadius)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return xuiInternalSetRadius(pWidget, pData ? &pData->fTrackRadius : NULL, fRadius);
}

XUI_API float xuiScrollBarGetTrackRadius(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return pData ? pData->fTrackRadius : 0.0f;
}

XUI_API int xuiScrollBarSetThumbRadius(xui_widget pWidget, float fRadius)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return xuiInternalSetRadius(pWidget, pData ? &pData->fThumbRadius : NULL, fRadius);
}

XUI_API float xuiScrollBarGetThumbRadius(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return pData ? pData->fThumbRadius : 0.0f;
}

XUI_API int xuiScrollBarSetButtonRadius(xui_widget pWidget, float fRadius)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return xuiInternalSetRadius(pWidget, pData ? &pData->fButtonRadius : NULL, fRadius);
}

XUI_API float xuiScrollBarGetButtonRadius(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return pData ? pData->fButtonRadius : 0.0f;
}

XUI_API int xuiScrollBarSetArrowStyle(xui_widget pWidget, int iArrowStyle)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	if ( !pData || !__xuiScrollBarArrowStyleValid(iArrowStyle) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iArrowStyle == iArrowStyle ) return XUI_OK;
	int iRet = xuiInternalWidgetInvalidatePaintIfNeeded(pWidget);
	if ( iRet == XUI_OK ) pData->iArrowStyle = iArrowStyle;
	return iRet;
}

XUI_API int xuiScrollBarGetArrowStyle(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return pData ? pData->iArrowStyle : XUI_SCROLLBAR_ARROW_TRIANGLE;
}


XUI_API int xuiScrollBarSetChangeOwned(xui_widget pWidget,xui_scrollbar_change_proc onChange,void* pUser,const xui_callback_owner_t* pOwner)
{
    xui_scrollbar_data_t* pData=__xuiScrollBarGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_update_t update={0};
    int result=xuiInternalCallbackUpdateBegin(pWidget,&pData->onChange,onChange!=NULL,pUser,pOwner,&update);
    if(result!=XUI_OK)return result;
    pData->onChange=onChange;pData->pChangeUser=pUser;
    xuiInternalCallbackUpdatePublish(&update);
    return xuiInternalCallbackUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiScrollBarSetChange(xui_widget pWidget, xui_scrollbar_change_proc onChange, void* pUser)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onChange))return xuiScrollBarSetChangeOwned(pWidget,onChange,pUser,NULL);
	if ( pData->onChange == onChange && pData->pChangeUser == pUser ) return XUI_OK;
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiScrollBarSetRange(xui_widget pWidget, float fMin, float fMax, float fPage)
{
	xui_scrollbar_data_t* pData;
	float fValue;
	int bValueChanged;
	int iRet;

	pData = __xuiScrollBarGetData(pWidget);
	if ( pData == NULL || !isfinite(fMin) || !isfinite(fMax) || !isfinite(fPage) ) return XUI_ERROR_INVALID_ARGUMENT;
	/* A composite's [0, 0] means the content fits, not a default unit range. */
	if ( pWidget->pInternalOwner == NULL || fMin != 0.0f || fMax != 0.0f )
		__xuiScrollBarNormalizeRange(&fMin, &fMax, &fPage);
	else if ( fPage < 0.0f ) fPage = 0.0f;
	if ( pData->fMin == fMin && pData->fMax == fMax && pData->fPage == fPage ) return XUI_OK;
	fValue = __xuiScrollBarClampFloat(pData->fValue, fMin, fMax);
	bValueChanged = (pData->fValue != fValue);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fMin = fMin;
	pData->fMax = fMax;
	pData->fPage = fPage;
	if ( bValueChanged ) {
		pData->fValue = fValue;
		pData->iChangeCount++;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	__xuiScrollBarCancelDrag(pWidget, pData);
	return XUI_OK;
}

XUI_API int xuiScrollBarGetRange(xui_widget pWidget, float* pMin, float* pMax, float* pPage)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pMin != NULL ) *pMin = pData->fMin;
	if ( pMax != NULL ) *pMax = pData->fMax;
	if ( pPage != NULL ) *pPage = pData->fPage;
	return XUI_OK;
}

XUI_API int xuiScrollBarSetPage(xui_widget pWidget, float fPage)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !isfinite(fPage) || (fPage < 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fPage == fPage ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fPage = fPage;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	__xuiScrollBarCancelDrag(pWidget, pData);
	return XUI_OK;
}

XUI_API float xuiScrollBarGetPage(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return (pData != NULL) ? pData->fPage : 0.0f;
}

XUI_API int xuiScrollBarSetValue(xui_widget pWidget, float fValue)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	int iRet;
	if ( pData == NULL || !isfinite(fValue) ) return XUI_ERROR_INVALID_ARGUMENT;
	fValue = __xuiScrollBarClampFloat(fValue, pData->fMin, pData->fMax);
	if ( pData->fValue == fValue ) return XUI_OK;
	iRet = __xuiScrollBarSetValueInternal(pWidget, pData, fValue, XUI_SCROLLBAR_SET_SILENT);
	if ( iRet != XUI_OK ) return iRet;
	__xuiScrollBarCancelDrag(pWidget, pData);
	return XUI_OK;
}

XUI_API float xuiScrollBarGetValue(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return (pData != NULL) ? pData->fValue : 0.0f;
}

XUI_API int xuiScrollBarSetSteps(xui_widget pWidget, float fSmallStep, float fLargeStep)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	if ( (pData == NULL) || !isfinite(fSmallStep) || !isfinite(fLargeStep) ||
	     (fSmallStep < 0.0f) || (fLargeStep < 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fSmallStep == fSmallStep && pData->fLargeStep == fLargeStep ) return XUI_OK;
	pData->fSmallStep = fSmallStep;
	pData->fLargeStep = fLargeStep;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiScrollBarGetSteps(xui_widget pWidget, float* pSmallStep, float* pLargeStep)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pSmallStep != NULL ) *pSmallStep = pData->fSmallStep;
	if ( pLargeStep != NULL ) *pLargeStep = pData->fLargeStep;
	return XUI_OK;
}

XUI_API int xuiScrollBarSetOrientation(xui_widget pWidget, int iOrientation)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiScrollBarOrientationValid(iOrientation) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iOrientation == iOrientation ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iOrientation = iOrientation;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	__xuiScrollBarCancelDrag(pWidget, pData);
	return XUI_OK;
}

XUI_API int xuiScrollBarGetOrientation(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return (pData != NULL) ? pData->iOrientation : XUI_ORIENTATION_VERTICAL;
}

XUI_API int xuiScrollBarSetMode(xui_widget pWidget, int iMode)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiScrollBarModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iMode == iMode ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iMode = iMode;
	__xuiScrollBarCancelDrag(pWidget, pData);
	return XUI_OK;
}

XUI_API int xuiScrollBarGetMode(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return (pData != NULL) ? pData->iMode : XUI_SCROLLBAR_MODE_FULL;
}

XUI_API int xuiScrollBarSetButtonMode(xui_widget pWidget, int iButtonMode)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiScrollBarButtonModeValid(iButtonMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iButtonMode == iButtonMode ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iButtonMode = iButtonMode;
	__xuiScrollBarCancelDrag(pWidget, pData);
	return XUI_OK;
}

XUI_API int xuiScrollBarGetButtonMode(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return (pData != NULL) ? pData->iButtonMode : XUI_SCROLLBAR_BUTTONS_AUTO;
}

XUI_API int xuiScrollBarSetMetrics(xui_widget pWidget, float fThickness, float fMinThumbSize, float fButtonSize)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiScrollBarMetricValid(fThickness) ||
	     !__xuiScrollBarMetricValid(fMinThumbSize) ||
	     !__xuiScrollBarMetricValid(fButtonSize) ) return XUI_ERROR_INVALID_ARGUMENT;
	fMinThumbSize = (fMinThumbSize > 0.0f) ? fMinThumbSize : 18.0f;
	if ( pData->fThickness == fThickness && pData->fMinThumbSize == fMinThumbSize &&
	     pData->fButtonSize == fButtonSize ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fThickness = fThickness;
	pData->fMinThumbSize = fMinThumbSize;
	pData->fButtonSize = fButtonSize;
	__xuiScrollBarCancelDrag(pWidget, pData);
	return XUI_OK;
}

XUI_API int xuiScrollBarGetMetrics(xui_widget pWidget, float* pThickness, float* pMinThumbSize, float* pButtonSize)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pThickness != NULL ) *pThickness = pData->fThickness;
	if ( pMinThumbSize != NULL ) *pMinThumbSize = pData->fMinThumbSize;
	if ( pButtonSize != NULL ) *pButtonSize = pData->fButtonSize;
	return XUI_OK;
}

XUI_API int xuiScrollBarSetColors(xui_widget pWidget, uint32_t iTrack, uint32_t iThumb, uint32_t iHover, uint32_t iActive, uint32_t iFocus, uint32_t iDisabled)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iTrackColor == iTrack && pData->iThumbColor == iThumb &&
	     pData->iHoverColor == iHover && pData->iActiveColor == iActive &&
	     pData->iFocusColor == iFocus && pData->iDisabledColor == iDisabled ) return XUI_OK;
	iRet = xuiInternalWidgetInvalidatePaintIfNeeded(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	pData->iTrackColor = iTrack;
	pData->iThumbColor = iThumb;
	pData->iHoverColor = iHover;
	pData->iActiveColor = iActive;
	pData->iFocusColor = iFocus;
	pData->iDisabledColor = iDisabled;
	return XUI_OK;
}

XUI_API int xuiScrollBarGetColors(xui_widget pWidget, uint32_t* pTrack, uint32_t* pThumb, uint32_t* pHover, uint32_t* pActive, uint32_t* pFocus, uint32_t* pDisabled)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pTrack != NULL ) *pTrack = pData->iTrackColor;
	if ( pThumb != NULL ) *pThumb = pData->iThumbColor;
	if ( pHover != NULL ) *pHover = pData->iHoverColor;
	if ( pActive != NULL ) *pActive = pData->iActiveColor;
	if ( pFocus != NULL ) *pFocus = pData->iFocusColor;
	if ( pDisabled != NULL ) *pDisabled = pData->iDisabledColor;
	return XUI_OK;
}

XUI_API int xuiScrollBarSetButtonColors(xui_widget pWidget, uint32_t iButton, uint32_t iIcon)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iButtonColor == iButton && pData->iButtonIconColor == iIcon ) return XUI_OK;
	iRet = xuiInternalWidgetInvalidatePaintIfNeeded(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	pData->iButtonColor = iButton;
	pData->iButtonIconColor = iIcon;
	return XUI_OK;
}

XUI_API int xuiScrollBarGetButtonColors(xui_widget pWidget, uint32_t* pButton, uint32_t* pIcon)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pButton != NULL ) *pButton = pData->iButtonColor;
	if ( pIcon != NULL ) *pIcon = pData->iButtonIconColor;
	return XUI_OK;
}

static xui_rect_t __xuiScrollBarGetComputedRect(xui_widget pWidget, int iWhich)
{
	xui_scrollbar_data_t* pData;
	xui_scrollbar_data_t tResolved;
	xui_rect_t tZero;

	memset(&tZero, 0, sizeof(tZero));
	pData = __xuiScrollBarGetData(pWidget);
	if ( pData == NULL ) return tZero;
	__xuiScrollBarResolve(pWidget, pData, &tResolved, 0);
	__xuiScrollBarUpdateRects(pWidget, pData, &tResolved);
	if ( iWhich == XUI_SCROLLBAR_PART_TRACK ) return pData->tTrackRect;
	if ( iWhich == XUI_SCROLLBAR_PART_THUMB ) return pData->tThumbRect;
	if ( iWhich == XUI_SCROLLBAR_PART_DECREASE ) return pData->tDecreaseRect;
	if ( iWhich == XUI_SCROLLBAR_PART_INCREASE ) return pData->tIncreaseRect;
	return tZero;
}

XUI_API xui_rect_t xuiScrollBarGetTrackRect(xui_widget pWidget)
{
	return __xuiScrollBarGetComputedRect(pWidget, XUI_SCROLLBAR_PART_TRACK);
}

XUI_API xui_rect_t xuiScrollBarGetThumbRect(xui_widget pWidget)
{
	return __xuiScrollBarGetComputedRect(pWidget, XUI_SCROLLBAR_PART_THUMB);
}

XUI_API xui_rect_t xuiScrollBarGetDecreaseRect(xui_widget pWidget)
{
	return __xuiScrollBarGetComputedRect(pWidget, XUI_SCROLLBAR_PART_DECREASE);
}

XUI_API xui_rect_t xuiScrollBarGetIncreaseRect(xui_widget pWidget)
{
	return __xuiScrollBarGetComputedRect(pWidget, XUI_SCROLLBAR_PART_INCREASE);
}

XUI_API int xuiScrollBarGetHoverPart(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return (pData != NULL) ? pData->iHoverPart : XUI_SCROLLBAR_PART_NONE;
}

XUI_API int xuiScrollBarGetActivePart(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return (pData != NULL) ? pData->iActivePart : XUI_SCROLLBAR_PART_NONE;
}

XUI_API uint32_t xuiScrollBarGetState(xui_widget pWidget)
{
	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return 0;
	}
	return __xuiScrollBarBaseState(pWidget);
}

XUI_API int xuiScrollBarGetChangeCount(xui_widget pWidget)
{
	xui_scrollbar_data_t* pData = __xuiScrollBarGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
