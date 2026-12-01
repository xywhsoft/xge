#include "xui_config.h"
#if XUI_ENABLE_BUTTON
#include "xui_internal.h"
#include "xui_pointer_press_internal.h"
#include "xui_text_internal.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#define XUI_BUTTON_VISUAL_NORMAL	0
#define XUI_BUTTON_VISUAL_HOVER		1
#define XUI_BUTTON_VISUAL_ACTIVE	2
#define XUI_BUTTON_VISUAL_FOCUS		3
#define XUI_BUTTON_VISUAL_DISABLED	4
#define XUI_BUTTON_VISUAL_CHECKED	5
#define XUI_BUTTON_VISUAL_COUNT		6

#define XUI_BUTTON_CACHE_STATE_COUNT	(XUI_BUTTON_VISUAL_COUNT + 1)
#define XUI_BUTTON_SURFACE_DEPENDENCY_COUNT	(XUI_BUTTON_VISUAL_COUNT + 2)

enum {
	XUI_BUTTON_KEY_IDLE,
	XUI_BUTTON_KEY_ARMED,
	XUI_BUTTON_KEY_CANCELLED
};

typedef struct xui_button_visual_t {
	uint32_t iFillColor;
	uint32_t iBorderColor;
	float fBorderWidth;
} xui_button_visual_t;

typedef struct xui_button_data_t {
	char* sText;
	int iTextCapacity;
	xui_font pFont;
	xui_button_click_proc onClick;
	void* pClickUser;
	uint32_t iTextColor;
	uint32_t iDisabledTextColor;
	uint32_t iTextFlags;
	uint32_t iIconColor;
	xui_button_visual_t arrVisual[XUI_BUTTON_VISUAL_COUNT];
	int iSemantic;
	int bSelectable;
	int bSelected;
	int iKeyboardPress;
	xui_pointer_press_t tPointerPress;
	int iClickCount;
	xui_surface pIconSurface;
	xui_rect_t tIconSrc;
	int iIconPlacement;
	float fIconSize;
	float fIconGap;
	xui_nine_patch_t arrPatch[XUI_BUTTON_VISUAL_COUNT];
	int arrHasPatch[XUI_BUTTON_VISUAL_COUNT];
	int bBadgeVisible;
	int iBadgeAnchor;
	float fBadgeOffsetX;
	float fBadgeOffsetY;
	float fBadgeSize;
	xui_surface pBadgeSurface;
	xui_rect_t tBadgeSrc;
	xui_vec2_t tMeasuredText;
	xui_font pMeasuredFont;
	uint32_t iMeasuredShapeFlags;
	uint32_t iMeasureDpiGeneration;
	int bTextMeasureDirty;
	int bTextMeasureValid;
	xui_surface_dependency_t arrSurfaceDependencies[XUI_BUTTON_SURFACE_DEPENDENCY_COUNT];
} xui_button_data_t;

/* The enclosing native input/accessibility operation protects all control
 * storage through the full callback return tail. The typed slot is unchanged. */
static void __xuiButtonInvokeOwnedClick(xui_widget widget,xui_button_data_t* data,xui_button_click_proc callback,void* user)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings){callback(widget,user);return;}
    xui_callback_snapshot_t snapshot={0};
    if(xuiInternalCallbackSnapshotBeginReported(widget,&data->onClick,&user,&snapshot)!=XUI_OK)return;
    callback(widget,user);
    (void)xuiInternalCallbackSnapshotEnd(&snapshot,XUI_OK);
}


typedef struct xui_button_metrics_t {
	xui_font pFont;
	uint32_t iTextFlags;
	int iIconPlacement;
	float fIconSize;
	float fIconGap;
} xui_button_metrics_t;

typedef struct xui_button_resolved_t {
	xui_button_metrics_t tMetrics;
	uint32_t iTextColor;
	uint32_t iDisabledTextColor;
	uint32_t iIconColor;
	uint32_t iBadgeColor;
	uint32_t iBadgeBorderColor;
	xui_button_visual_t arrVisual[XUI_BUTTON_VISUAL_COUNT];
} xui_button_resolved_t;

typedef struct xui_button_rect_t {
	float fX, fY, fW, fH;
} xui_button_rect_t;

typedef struct xui_button_content_t {
	xui_button_rect_t tIconRect;
	xui_button_rect_t tTextRect;
	xui_button_rect_t tGroupRect;
} xui_button_content_t;

static uint32_t __xuiButtonColorAlpha(uint32_t iColor)
{
	return iColor & 0x000000ffu;
}

static uint32_t __xuiButtonColorWithAlpha(uint32_t iColor, uint32_t iAlpha)
{
	return (iColor & 0xffffff00u) | (iAlpha & 0xffu);
}

static uint32_t __xuiButtonBlend(uint32_t iA, uint32_t iB, int iStep, int iTotal)
{
	int r;
	int g;
	int b;
	int a;

	if ( iTotal <= 0 ) {
		return iA;
	}
	r = (int)((iA >> 24) & 0xffu) + ((int)((iB >> 24) & 0xffu) - (int)((iA >> 24) & 0xffu)) * iStep / iTotal;
	g = (int)((iA >> 16) & 0xffu) + ((int)((iB >> 16) & 0xffu) - (int)((iA >> 16) & 0xffu)) * iStep / iTotal;
	b = (int)((iA >> 8) & 0xffu) + ((int)((iB >> 8) & 0xffu) - (int)((iA >> 8) & 0xffu)) * iStep / iTotal;
	a = (int)(iA & 0xffu) + ((int)(iB & 0xffu) - (int)(iA & 0xffu)) * iStep / iTotal;
	return XUI_COLOR_RGBA(r, g, b, a);
}

static int __xuiButtonIconPlacementValid(int iPlacement)
{
	return (iPlacement == XUI_BUTTON_ICON_LEFT) ||
	       (iPlacement == XUI_BUTTON_ICON_RIGHT) ||
	       (iPlacement == XUI_BUTTON_ICON_TOP) ||
	       (iPlacement == XUI_BUTTON_ICON_BOTTOM);
}

static int __xuiButtonBadgeAnchorValid(int iAnchor)
{
	return (iAnchor == XUI_BUTTON_BADGE_CONTENT_TOP_RIGHT) ||
	       (iAnchor == XUI_BUTTON_BADGE_WIDGET_TOP_RIGHT) ||
	       (iAnchor == XUI_BUTTON_BADGE_ICON_TOP_RIGHT) ||
	       (iAnchor == XUI_BUTTON_BADGE_TEXT_TOP_RIGHT);
}

static int __xuiButtonFloatValid(float fValue)
{
	return isfinite(fValue) &&
	       fValue >= -XUI_LAYOUT_UNBOUNDED &&
	       fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiButtonNonNegativeFloatValid(float fValue)
{
	return __xuiButtonFloatValid(fValue) && fValue >= 0.0f;
}

static int __xuiButtonSourceRectValid(xui_rect_t tRect)
{
	return __xuiButtonFloatValid(tRect.fX) &&
	       __xuiButtonFloatValid(tRect.fY) &&
	       __xuiButtonNonNegativeFloatValid(tRect.fW) &&
	       __xuiButtonNonNegativeFloatValid(tRect.fH);
}

static int __xuiButtonRectEqual(xui_rect_t tA, xui_rect_t tB)
{
	return tA.fX == tB.fX && tA.fY == tB.fY &&
	       tA.fW == tB.fW && tA.fH == tB.fH;
}

static int __xuiButtonPatchEqual(const xui_nine_patch_t* pA,
	const xui_nine_patch_t* pB)
{
	return pA != NULL && pB != NULL &&
	       pA->pSurface == pB->pSurface &&
	       __xuiButtonRectEqual(pA->tSrc, pB->tSrc) &&
	       pA->tSlice.fLeft == pB->tSlice.fLeft &&
	       pA->tSlice.fTop == pB->tSlice.fTop &&
	       pA->tSlice.fRight == pB->tSlice.fRight &&
	       pA->tSlice.fBottom == pB->tSlice.fBottom &&
	       pA->iColor == pB->iColor &&
	       pA->iMode == pB->iMode;
}

static int __xuiButtonDescValid(const xui_button_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( !__xuiButtonNonNegativeFloatValid(pDesc->fBorderWidth) ) {
		return 0;
	}
	return 1;
}

static int __xuiButtonPatchValid(const xui_nine_patch_t* pPatch)
{
	if ( pPatch == NULL ) {
		return 1;
	}
	if ( (pPatch->iSize != 0) && (pPatch->iSize < sizeof(*pPatch)) ) {
		return 0;
	}
	if ( (pPatch->pSurface == NULL) ||
	     !__xuiButtonSourceRectValid(pPatch->tSrc) ||
	     !__xuiButtonNonNegativeFloatValid(pPatch->tSlice.fLeft) ||
	     !__xuiButtonNonNegativeFloatValid(pPatch->tSlice.fTop) ||
	     !__xuiButtonNonNegativeFloatValid(pPatch->tSlice.fRight) ||
	     !__xuiButtonNonNegativeFloatValid(pPatch->tSlice.fBottom) ) {
		return 0;
	}
	if ( (pPatch->iMode != XUI_NINE_PATCH_STRETCH) &&
	     (pPatch->iMode != XUI_NINE_PATCH_TILE) ) {
		return 0;
	}
	return 1;
}

static int __xuiButtonTextRequired(const char* sText, int* pRequired)
{
	size_t iLength;

	if ( pRequired == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sText == NULL ) {
		sText = "";
	}
	iLength = strlen(sText);
	if ( iLength >= (size_t)INT_MAX ) return XUI_ERROR_INVALID_ARGUMENT;
	*pRequired = (int)iLength + 1;
	return XUI_OK;
}

static int __xuiButtonTextSet(xui_button_data_t* pData, const char* sText)
{
	int iRequired;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiButtonTextRequired(sText, &iRequired);
	if ( iRet != XUI_OK ) return iRet;
	if ( sText == NULL ) sText = "";
	iRet = xuiInternalTextBufferReserve(&pData->sText,
		&pData->iTextCapacity, iRequired);
	if ( iRet != XUI_OK ) return iRet;
	memmove(pData->sText, sText, (size_t)iRequired);
	pData->bTextMeasureDirty = 1;
	return XUI_OK;
}

static xui_button_data_t* __xuiButtonGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return NULL;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "button");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_button_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiButtonStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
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

static int __xuiButtonStyleInt(xui_widget pWidget, const char* sName, int* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) &&
	     ((tProperty.tValue.iType == XUI_STYLE_VALUE_INT) || (tProperty.tValue.iType == XUI_STYLE_VALUE_BOOL)) ) {
		*pValue = tProperty.tValue.iInt;
		return 1;
	}
	return 0;
}

static int __xuiButtonStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) &&
	     __xuiButtonNonNegativeFloatValid(tProperty.tValue.fFloat) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static xui_font __xuiButtonStyleFont(xui_widget pWidget, xui_font pBaseFont)
{
	xui_style_property_t tProperty;
	xui_context pContext;
	xui_font pFont;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, "font.name", &tProperty);
	if ( (iRet == XUI_OK) &&
	     (tProperty.tValue.iType == XUI_STYLE_VALUE_STRING) &&
	     (tProperty.tValue.sText != NULL) ) {
		pContext = xuiWidgetGetContext(pWidget);
		pFont = xuiFindFont(pContext, tProperty.tValue.sText);
		if ( pFont != NULL ) {
			return pFont;
		}
	}
	return pBaseFont;
}

static int __xuiButtonStateIndex(uint32_t iState)
{
	if ( (iState & XUI_WIDGET_STATE_DISABLED) != 0 ) {
		return XUI_BUTTON_VISUAL_DISABLED;
	}
	if ( (iState & XUI_WIDGET_STATE_ACTIVE) != 0 ) {
		return XUI_BUTTON_VISUAL_ACTIVE;
	}
	if ( (iState & XUI_WIDGET_STATE_HOVER) != 0 ) {
		return XUI_BUTTON_VISUAL_HOVER;
	}
	if ( (iState & XUI_BUTTON_STATE_CHECKED) != 0 ) {
		return XUI_BUTTON_VISUAL_CHECKED;
	}
	if ( (iState & XUI_WIDGET_STATE_FOCUS) != 0 ) {
		return XUI_BUTTON_VISUAL_FOCUS;
	}
	return XUI_BUTTON_VISUAL_NORMAL;
}

static uint32_t __xuiButtonVisualStateId(uint32_t iState)
{
	switch ( __xuiButtonStateIndex(iState) ) {
	case XUI_BUTTON_VISUAL_HOVER:
		return XUI_WIDGET_STATE_HOVER;
	case XUI_BUTTON_VISUAL_ACTIVE:
		return XUI_WIDGET_STATE_ACTIVE;
	case XUI_BUTTON_VISUAL_FOCUS:
		return XUI_WIDGET_STATE_FOCUS;
	case XUI_BUTTON_VISUAL_DISABLED:
		return XUI_WIDGET_STATE_DISABLED;
	case XUI_BUTTON_VISUAL_CHECKED:
		return XUI_BUTTON_STATE_CHECKED |
			(iState & XUI_WIDGET_STATE_FOCUS);
	default:
		return 0;
	}
}

static int __xuiButtonPatchIndex(xui_button_data_t* pData, uint32_t iState)
{
	if ( pData == NULL ) {
		return -1;
	}
	if ( ((iState & XUI_WIDGET_STATE_DISABLED) != 0) && pData->arrHasPatch[XUI_BUTTON_VISUAL_DISABLED] ) {
		return XUI_BUTTON_VISUAL_DISABLED;
	}
	if ( ((iState & XUI_WIDGET_STATE_ACTIVE) != 0) && pData->arrHasPatch[XUI_BUTTON_VISUAL_ACTIVE] ) {
		return XUI_BUTTON_VISUAL_ACTIVE;
	}
	if ( ((iState & XUI_BUTTON_STATE_CHECKED) != 0) && pData->arrHasPatch[XUI_BUTTON_VISUAL_CHECKED] ) {
		return XUI_BUTTON_VISUAL_CHECKED;
	}
	if ( ((iState & XUI_WIDGET_STATE_HOVER) != 0) && pData->arrHasPatch[XUI_BUTTON_VISUAL_HOVER] ) {
		return XUI_BUTTON_VISUAL_HOVER;
	}
	if ( ((iState & XUI_WIDGET_STATE_FOCUS) != 0) && pData->arrHasPatch[XUI_BUTTON_VISUAL_FOCUS] ) {
		return XUI_BUTTON_VISUAL_FOCUS;
	}
	return pData->arrHasPatch[XUI_BUTTON_VISUAL_NORMAL] ? XUI_BUTTON_VISUAL_NORMAL : -1;
}

static uint32_t __xuiButtonComputeState(xui_widget pWidget, xui_button_data_t* pData)
{
	uint32_t iState;

	iState = xuiWidgetGetInputState(pWidget) & ~XUI_WIDGET_STATE_ACTIVE;
	if ( pData != NULL && (pData->iKeyboardPress == XUI_BUTTON_KEY_ARMED || pData->tPointerPress.tOwner.bActive) ) {
		iState |= XUI_WIDGET_STATE_ACTIVE;
	}
	if ( (pData != NULL) && pData->bSelected ) {
		iState |= XUI_BUTTON_STATE_CHECKED;
	}
	return iState;
}

static int __xuiButtonSyncState(xui_widget pWidget, xui_button_data_t* pData)
{
	uint32_t iState;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iState = __xuiButtonComputeState(pWidget, pData);
	return xuiWidgetSetStateId(pWidget, __xuiButtonVisualStateId(iState));
}

static void __xuiButtonApplyThemeDefaults(xui_button_data_t* pData, const xui_theme_t* pTheme, const xui_button_desc_t* pDesc)
{
	uint32_t iNormal;
	uint32_t iHover;
	uint32_t iActive;
	uint32_t iFocus;
	uint32_t iDisabled;
	uint32_t iChecked;
	uint32_t iBorder;
	float fBorderWidth;

	iNormal = (pDesc != NULL && pDesc->iNormalColor != 0) ? pDesc->iNormalColor : pTheme->iStateNormalColor;
	iHover = (pDesc != NULL && pDesc->iHoverColor != 0) ? pDesc->iHoverColor : pTheme->iStateHoverColor;
	iActive = (pDesc != NULL && pDesc->iActiveColor != 0) ? pDesc->iActiveColor : pTheme->iStateActiveColor;
	iFocus = (pDesc != NULL && pDesc->iFocusColor != 0) ? pDesc->iFocusColor : pTheme->iStateFocusColor;
	iDisabled = (pDesc != NULL && pDesc->iDisabledColor != 0) ? pDesc->iDisabledColor : pTheme->iStateDisabledColor;
	iChecked = (pDesc != NULL && pDesc->iCheckedColor != 0) ? pDesc->iCheckedColor : pTheme->iAccentColor;
	iBorder = (pDesc != NULL && pDesc->iBorderColor != 0) ? pDesc->iBorderColor : pTheme->iBorderColor;
	fBorderWidth = (pDesc != NULL && pDesc->fBorderWidth > 0.0f) ? pDesc->fBorderWidth : pTheme->fBorderWidth;

	pData->arrVisual[XUI_BUTTON_VISUAL_NORMAL].iFillColor = iNormal;
	pData->arrVisual[XUI_BUTTON_VISUAL_HOVER].iFillColor = iHover;
	pData->arrVisual[XUI_BUTTON_VISUAL_ACTIVE].iFillColor = iActive;
	pData->arrVisual[XUI_BUTTON_VISUAL_FOCUS].iFillColor = iNormal;
	pData->arrVisual[XUI_BUTTON_VISUAL_DISABLED].iFillColor = iDisabled;
	pData->arrVisual[XUI_BUTTON_VISUAL_CHECKED].iFillColor = iChecked;
	pData->arrVisual[XUI_BUTTON_VISUAL_NORMAL].iBorderColor = iBorder;
	pData->arrVisual[XUI_BUTTON_VISUAL_HOVER].iBorderColor = iBorder;
	pData->arrVisual[XUI_BUTTON_VISUAL_ACTIVE].iBorderColor = __xuiButtonBlend(iBorder, XUI_COLOR_RGBA(0, 0, 0, 255), 1, 4);
	pData->arrVisual[XUI_BUTTON_VISUAL_FOCUS].iBorderColor = iFocus;
	pData->arrVisual[XUI_BUTTON_VISUAL_DISABLED].iBorderColor = __xuiButtonColorWithAlpha(iBorder, 128);
	pData->arrVisual[XUI_BUTTON_VISUAL_CHECKED].iBorderColor = iFocus;
	pData->arrVisual[XUI_BUTTON_VISUAL_NORMAL].fBorderWidth = fBorderWidth;
	pData->arrVisual[XUI_BUTTON_VISUAL_HOVER].fBorderWidth = fBorderWidth;
	pData->arrVisual[XUI_BUTTON_VISUAL_ACTIVE].fBorderWidth = fBorderWidth;
	pData->arrVisual[XUI_BUTTON_VISUAL_FOCUS].fBorderWidth = fBorderWidth;
	pData->arrVisual[XUI_BUTTON_VISUAL_DISABLED].fBorderWidth = fBorderWidth;
	pData->arrVisual[XUI_BUTTON_VISUAL_CHECKED].fBorderWidth = fBorderWidth;
}

static void __xuiButtonResolveMetrics(xui_widget pWidget, const xui_button_data_t* pData,
	xui_button_metrics_t* pMetrics)
{
	int iPlacement;
	int iTextFlags;

	pMetrics->pFont = (pData->pFont != NULL) ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
	pMetrics->pFont = __xuiButtonStyleFont(pWidget, pMetrics->pFont);
	iTextFlags = (int)pData->iTextFlags;
	(void)__xuiButtonStyleInt(pWidget, "text.flags", &iTextFlags);
	pMetrics->iTextFlags = (uint32_t)iTextFlags | XUI_TEXT_CLIP;
	pMetrics->iIconPlacement = pData->iIconPlacement;
	pMetrics->fIconSize = pData->fIconSize;
	pMetrics->fIconGap = pData->fIconGap;
	(void)__xuiButtonStyleFloat(pWidget, "button.icon_size", &pMetrics->fIconSize);
	(void)__xuiButtonStyleFloat(pWidget, "button.icon_gap", &pMetrics->fIconGap);
	iPlacement = pMetrics->iIconPlacement;
	if ( __xuiButtonStyleInt(pWidget, "button.icon_placement", &iPlacement) && __xuiButtonIconPlacementValid(iPlacement) ) {
		pMetrics->iIconPlacement = iPlacement;
	}
}

static void __xuiButtonResolve(xui_widget pWidget, xui_button_data_t* pData, xui_button_resolved_t* pResolved)
{
	memset(pResolved, 0, sizeof(*pResolved));
	__xuiButtonResolveMetrics(pWidget, pData, &pResolved->tMetrics);
	pResolved->iTextColor = pData->iTextColor;
	pResolved->iDisabledTextColor = pData->iDisabledTextColor;
	pResolved->iIconColor = pData->iIconColor;
	pResolved->iBadgeColor = XUI_COLOR_RGBA(224, 48, 64, 255);
	pResolved->iBadgeBorderColor = XUI_COLOR_RGBA(255, 255, 255, 245);
	memcpy(pResolved->arrVisual, pData->arrVisual, sizeof(pResolved->arrVisual));

	(void)__xuiButtonStyleColor(pWidget, "button.text_color", &pResolved->iTextColor);
	(void)__xuiButtonStyleColor(pWidget, "text.color", &pResolved->iTextColor);
	(void)__xuiButtonStyleColor(pWidget, "button.disabled_text_color", &pResolved->iDisabledTextColor);
	(void)__xuiButtonStyleColor(pWidget, "text.disabled_color", &pResolved->iDisabledTextColor);
	(void)__xuiButtonStyleColor(pWidget, "button.icon_color", &pResolved->iIconColor);
	(void)__xuiButtonStyleColor(pWidget, "button.badge.color", &pResolved->iBadgeColor);
	(void)__xuiButtonStyleColor(pWidget, "button.badge.border_color", &pResolved->iBadgeBorderColor);

	(void)__xuiButtonStyleColor(pWidget, "button.normal_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_NORMAL].iFillColor);
	(void)__xuiButtonStyleColor(pWidget, "button.hover_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_HOVER].iFillColor);
	(void)__xuiButtonStyleColor(pWidget, "button.active_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_ACTIVE].iFillColor);
	(void)__xuiButtonStyleColor(pWidget, "button.focus_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_FOCUS].iBorderColor);
	(void)__xuiButtonStyleColor(pWidget, "button.disabled_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_DISABLED].iFillColor);
	(void)__xuiButtonStyleColor(pWidget, "button.checked_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_CHECKED].iFillColor);
	(void)__xuiButtonStyleColor(pWidget, "button.border_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_NORMAL].iBorderColor);
	(void)__xuiButtonStyleFloat(pWidget, "button.border_width", &pResolved->arrVisual[XUI_BUTTON_VISUAL_NORMAL].fBorderWidth);
	(void)__xuiButtonStyleColor(pWidget, "button.hover_border_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_HOVER].iBorderColor);
	(void)__xuiButtonStyleFloat(pWidget, "button.hover_border_width", &pResolved->arrVisual[XUI_BUTTON_VISUAL_HOVER].fBorderWidth);
	(void)__xuiButtonStyleColor(pWidget, "button.active_border_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_ACTIVE].iBorderColor);
	(void)__xuiButtonStyleFloat(pWidget, "button.active_border_width", &pResolved->arrVisual[XUI_BUTTON_VISUAL_ACTIVE].fBorderWidth);
	(void)__xuiButtonStyleColor(pWidget, "button.disabled_border_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_DISABLED].iBorderColor);
	(void)__xuiButtonStyleFloat(pWidget, "button.disabled_border_width", &pResolved->arrVisual[XUI_BUTTON_VISUAL_DISABLED].fBorderWidth);
	(void)__xuiButtonStyleColor(pWidget, "button.checked_border_color", &pResolved->arrVisual[XUI_BUTTON_VISUAL_CHECKED].iBorderColor);
	(void)__xuiButtonStyleFloat(pWidget, "button.checked_border_width", &pResolved->arrVisual[XUI_BUTTON_VISUAL_CHECKED].fBorderWidth);
	(void)__xuiButtonStyleFloat(pWidget, "button.focus_border_width", &pResolved->arrVisual[XUI_BUTTON_VISUAL_FOCUS].fBorderWidth);
}

static xui_vec2_t __xuiButtonMeasureText(xui_widget pWidget, xui_button_data_t* pData,
	xui_font pFont, uint32_t iTextFlags)
{
	xui_context pContext;
	xui_vec2_t tSize;
	xui_proxy pProxy;
	const char* sText;
	uint32_t iShapeFlags;

	tSize.fX = 0.0f;
	tSize.fY = 0.0f;
	if ( pData == NULL ) return tSize;
	pContext = xuiWidgetGetContext(pWidget);
	iShapeFlags = XUI_TEXT_SHAPE_DEFAULT |
		((iTextFlags & XUI_TEXT_RTL) ? XUI_TEXT_SHAPE_RTL : 0);
	if ( pData->bTextMeasureValid && !pData->bTextMeasureDirty &&
	     pData->pMeasuredFont == pFont &&
	     pData->iMeasuredShapeFlags == iShapeFlags &&
	     pData->iMeasureDpiGeneration == pContext->iDpiGeneration ) {
		return pData->tMeasuredText;
	}
	sText = pData->sText;
	if ( (pFont == NULL) || (sText == NULL) || (sText[0] == '\0') ) {
		goto measured;
	}
	pProxy = xuiInternalContextGetProxy(pContext);
	if ( (pProxy != NULL) && (pProxy->textMeasure != NULL) &&
	     (pProxy->textMeasure(pProxy, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=iShapeFlags}, &tSize) == XUI_OK) &&
	     isfinite(tSize.fX) && isfinite(tSize.fY) &&
	     (tSize.fX >= 0.0f) && (tSize.fY >= 0.0f) ) {
		goto measured;
	}
	tSize.fX = (float)strlen(sText) * 7.0f;
	tSize.fY = 18.0f;

measured:
	pData->tMeasuredText = tSize;
	pData->pMeasuredFont = pFont;
	pData->iMeasuredShapeFlags = iShapeFlags;
	pData->iMeasureDpiGeneration = pContext->iDpiGeneration;
	pData->bTextMeasureDirty = 0;
	pData->bTextMeasureValid = 1;
	return tSize;
}

static int __xuiButtonContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_button_data_t* pData;
	xui_button_metrics_t tMetrics;
	xui_vec2_t tTextSize;
	float fGap;
	int bHasText;
	int bHasIcon;
	int bVertical;

	(void)pUser;
	if ( (pWidget == NULL) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSize->fX = 0.0f;
	pSize->fY = 0.0f;
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( tConstraint.fX == 0.0f && tConstraint.fY == 0.0f ) return XUI_OK;
	__xuiButtonResolveMetrics(pWidget, pData, &tMetrics);
	bHasText = (pData->sText != NULL) && (pData->sText[0] != '\0') && (tMetrics.pFont != NULL);
	bHasIcon = (pData->pIconSurface != NULL) && (tMetrics.fIconSize > 0.0f);
	tTextSize = __xuiButtonMeasureText(pWidget, pData,
		bHasText ? tMetrics.pFont : NULL, tMetrics.iTextFlags);
	if ( bHasText ) {
		pSize->fX = tTextSize.fX;
		pSize->fY = tTextSize.fY;
	}
	if ( bHasIcon ) {
		if ( !bHasText ) {
			pSize->fX = tMetrics.fIconSize;
			pSize->fY = tMetrics.fIconSize;
		} else {
			fGap = tMetrics.fIconGap;
			bVertical = (tMetrics.iIconPlacement == XUI_BUTTON_ICON_TOP) ||
			            (tMetrics.iIconPlacement == XUI_BUTTON_ICON_BOTTOM);
			if ( bVertical ) {
				pSize->fX = (tTextSize.fX > tMetrics.fIconSize) ? tTextSize.fX : tMetrics.fIconSize;
				pSize->fY = tMetrics.fIconSize + fGap + tTextSize.fY;
			} else {
				pSize->fX = tMetrics.fIconSize + fGap + tTextSize.fX;
				pSize->fY = (tTextSize.fY > tMetrics.fIconSize) ? tTextSize.fY : tMetrics.fIconSize;
			}
		}
	}
	if ( (tConstraint.fX >= 0.0f) && (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) && (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static xui_rect_t __xuiButtonSurfaceSrc(xui_proxy pProxy, xui_surface pSurface, xui_rect_t tSrc)
{
	xui_surface_desc_t tDesc;

	if ( (tSrc.fW > 0.0f) && (tSrc.fH > 0.0f) ) {
		return tSrc;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	if ( (pProxy != NULL) &&
	     (pProxy->surfaceGetDesc != NULL) &&
	     (pProxy->surfaceGetDesc(pProxy, pSurface, &tDesc) == XUI_OK) ) {
		tSrc.fX = 0.0f;
		tSrc.fY = 0.0f;
		tSrc.fW = tDesc.iWidth;
		tSrc.fH = tDesc.iHeight;
	}
	return tSrc;
}

static void __xuiButtonScaleFixed(float fTotal, float* pA, float* pB, float* pMid)
{
	float fSum;
	float fScale;

	*pMid = fTotal - *pA - *pB;
	if ( *pMid >= 0.0f ) {
		return;
	}
	fSum = *pA + *pB;
	if ( fSum <= 0.0f ) {
		*pA = 0.0f;
		*pB = 0.0f;
		*pMid = fTotal;
		return;
	}
	fScale = fTotal / fSum;
	*pA *= fScale;
	*pB *= fScale;
	*pMid = 0.0f;
}

static int __xuiButtonDrawSurfacePiece(xui_proxy pProxy, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor)
{
	if ( (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) || (tDst.fW <= 0.0f) || (tDst.fH <= 0.0f) ||
	     (__xuiButtonColorAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return pProxy->drawSurface(pProxy, pDraw, pSurface, tSrc, tDst, iColor, 0);
}

static int __xuiButtonDrawTilePiece(xui_proxy pProxy, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor)
{
	xui_rect_t tTileSrc;
	xui_rect_t tTileDst;
	int iX;
	int iY;
	int iW;
	int iH;
	int iRet;

	if ( (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) || (tDst.fW <= 0.0f) || (tDst.fH <= 0.0f) ) {
		return XUI_OK;
	}
	for ( iY = 0; iY < tDst.fH; iY += iH ) {
		iH = tSrc.fH;
		if ( iH > tDst.fH - iY ) {
			iH = tDst.fH - iY;
		}
		for ( iX = 0; iX < tDst.fW; iX += iW ) {
			iW = tSrc.fW;
			if ( iW > tDst.fW - iX ) {
				iW = tDst.fW - iX;
			}
			tTileSrc = tSrc;
			tTileDst = tDst;
			tTileSrc.fW = iW;
			tTileSrc.fH = iH;
			tTileDst.fX += iX;
			tTileDst.fY += iY;
			tTileDst.fW = iW;
			tTileDst.fH = iH;
			iRet = __xuiButtonDrawSurfacePiece(pProxy, pDraw, pSurface, tTileSrc, tTileDst, iColor);
			if ( iRet != XUI_OK ) {
				return iRet;
			}
		}
	}
	return XUI_OK;
}

static int __xuiButtonDrawNinePatch(xui_proxy pProxy, xui_draw_context pDraw, const xui_nine_patch_t* pPatch, xui_rect_t tDst)
{
	xui_rect_t tSrc;
	xui_rect_t arrSrc[9];
	xui_rect_t arrDst[9];
	float arrSrcX[4];
	float arrSrcY[4];
	float arrDstX[4];
	float arrDstY[4];
	float fSrcLeft;
	float fSrcTop;
	float fSrcRight;
	float fSrcBottom;
	float fLeft;
	float fTop;
	float fRight;
	float fBottom;
	float fMidW;
	float fMidH;
	int x;
	int y;
	int iIndex;
	int bTile;
	int iRet;

	if ( (pProxy == NULL) || (pDraw == NULL) || (pPatch == NULL) || (pPatch->pSurface == NULL) ||
	     (tDst.fW <= 0.0f) || (tDst.fH <= 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tSrc = __xuiButtonSurfaceSrc(pProxy, pPatch->pSurface, pPatch->tSrc);
	if ( (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) ) {
		return XUI_OK;
	}
	fSrcLeft = pPatch->tSlice.fLeft;
	fSrcTop = pPatch->tSlice.fTop;
	fSrcRight = pPatch->tSlice.fRight;
	fSrcBottom = pPatch->tSlice.fBottom;
	if ( fSrcLeft + fSrcRight > tSrc.fW ) {
		fSrcRight = tSrc.fW - fSrcLeft;
		if ( fSrcRight < 0.0f ) {
			fSrcRight = 0.0f;
			fSrcLeft = tSrc.fW;
		}
	}
	if ( fSrcTop + fSrcBottom > tSrc.fH ) {
		fSrcBottom = tSrc.fH - fSrcTop;
		if ( fSrcBottom < 0.0f ) {
			fSrcBottom = 0.0f;
			fSrcTop = tSrc.fH;
		}
	}
	fLeft = fSrcLeft;
	fTop = fSrcTop;
	fRight = fSrcRight;
	fBottom = fSrcBottom;
	__xuiButtonScaleFixed(tDst.fW, &fLeft, &fRight, &fMidW);
	__xuiButtonScaleFixed(tDst.fH, &fTop, &fBottom, &fMidH);
	arrSrcX[0] = tSrc.fX;
	arrSrcX[1] = tSrc.fX + fSrcLeft;
	arrSrcX[2] = tSrc.fX + tSrc.fW - fSrcRight;
	arrSrcX[3] = tSrc.fX + tSrc.fW;
	arrSrcY[0] = tSrc.fY;
	arrSrcY[1] = tSrc.fY + fSrcTop;
	arrSrcY[2] = tSrc.fY + tSrc.fH - fSrcBottom;
	arrSrcY[3] = tSrc.fY + tSrc.fH;
	arrDstX[0] = tDst.fX;
	arrDstX[1] = tDst.fX + fLeft;
	arrDstX[2] = tDst.fX + tDst.fW - fRight;
	arrDstX[3] = tDst.fX + tDst.fW;
	arrDstY[0] = tDst.fY;
	arrDstY[1] = tDst.fY + fTop;
	arrDstY[2] = tDst.fY + tDst.fH - fBottom;
	arrDstY[3] = tDst.fY + tDst.fH;
	for ( y = 0; y < 3; y++ ) {
		for ( x = 0; x < 3; x++ ) {
			iIndex = y * 3 + x;
			arrSrc[iIndex] = xuiInternalRectFromFloatNearest(arrSrcX[x], arrSrcY[y], arrSrcX[x + 1] - arrSrcX[x], arrSrcY[y + 1] - arrSrcY[y]);
			arrDst[iIndex] = xuiInternalRectFromFloatNearest(arrDstX[x], arrDstY[y], arrDstX[x + 1] - arrDstX[x], arrDstY[y + 1] - arrDstY[y]);
		}
	}
	for ( iIndex = 0; iIndex < 9; iIndex++ ) {
		bTile = (pPatch->iMode == XUI_NINE_PATCH_TILE) && (iIndex != 0) && (iIndex != 2) && (iIndex != 6) && (iIndex != 8);
		if ( bTile ) {
			iRet = __xuiButtonDrawTilePiece(pProxy, pDraw, pPatch->pSurface, arrSrc[iIndex], arrDst[iIndex], pPatch->iColor);
		} else {
			iRet = __xuiButtonDrawSurfacePiece(pProxy, pDraw, pPatch->pSurface, arrSrc[iIndex], arrDst[iIndex], pPatch->iColor);
		}
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return XUI_OK;
}

static xui_button_rect_t __xuiButtonZeroRect(void)
{
	return (xui_button_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

static void __xuiButtonLayoutContent(xui_widget pWidget, xui_button_data_t* pData,
	const xui_button_metrics_t* pMetrics, xui_rect_t tPixelContent, xui_button_content_t* pContent)
{
	xui_button_rect_t tContent;
	xui_vec2_t tTextSize;
	float fIconSize;
	float fTextW;
	float fTextH;
	float fGap;
	float fGroupW;
	float fGroupH;
	float fX;
	float fY;
	int bHasText;
	int bHasIcon;
	int bVertical;

	memset(pContent, 0, sizeof(*pContent));
	if ( tPixelContent.fW <= 0.0f || tPixelContent.fH <= 0.0f ) return;
	tContent = (xui_button_rect_t){tPixelContent.fX, tPixelContent.fY, tPixelContent.fW, tPixelContent.fH};
	pContent->tIconRect = __xuiButtonZeroRect();
	pContent->tTextRect = tContent;
	pContent->tGroupRect = tContent;
	bHasText = (pData->sText != NULL) && (pData->sText[0] != '\0') && (pMetrics->pFont != NULL);
	bHasIcon = (pData->pIconSurface != NULL) && (pMetrics->fIconSize > 0.0f);
	if ( !bHasText && !bHasIcon ) {
		pContent->tGroupRect = (xui_button_rect_t){tContent.fX + tContent.fW * 0.5f, tContent.fY + tContent.fH * 0.5f, 0.0f, 0.0f};
		return;
	}
	fIconSize = pMetrics->fIconSize;
	if ( fIconSize > tContent.fW ) {
		fIconSize = tContent.fW;
	}
	if ( fIconSize > tContent.fH ) {
		fIconSize = tContent.fH;
	}
	if ( !bHasIcon ) {
		return;
	}
	bVertical = (pMetrics->iIconPlacement == XUI_BUTTON_ICON_TOP) || (pMetrics->iIconPlacement == XUI_BUTTON_ICON_BOTTOM);
	fGap = pMetrics->fIconGap;
	/* A gap only separates visible content; don't let it displace an icon
	 * when the label has no space. */
	if ( !bHasText || (bVertical ? tContent.fH : tContent.fW) <= fIconSize + fGap ) {
		pContent->tIconRect = (xui_button_rect_t){tContent.fX + (tContent.fW - fIconSize) * 0.5f, tContent.fY + (tContent.fH - fIconSize) * 0.5f, fIconSize, fIconSize};
		pContent->tGroupRect = pContent->tIconRect;
		if ( bHasText ) pContent->tTextRect = __xuiButtonZeroRect();
		return;
	}
	tTextSize = __xuiButtonMeasureText(pWidget, pData,
		pMetrics->pFont, pMetrics->iTextFlags);
	fTextW = tTextSize.fX;
	fTextH = (tTextSize.fY > 0.0f) ? tTextSize.fY : tContent.fH;
	if ( bVertical ) {
		if ( fTextW > tContent.fW ) {
			fTextW = tContent.fW;
		}
		fGroupW = (fTextW > fIconSize) ? fTextW : fIconSize;
		fGroupH = fIconSize + fGap + fTextH;
		if ( fGroupH > tContent.fH ) {
			fGroupH = tContent.fH;
			fTextH = tContent.fH - fIconSize - fGap;
			if ( fTextH < 0.0f ) {
				fTextH = 0.0f;
			}
		}
		fX = tContent.fX + (tContent.fW - fGroupW) * 0.5f;
		fY = tContent.fY + (tContent.fH - fGroupH) * 0.5f;
		if ( pMetrics->iIconPlacement == XUI_BUTTON_ICON_BOTTOM ) {
			pContent->tTextRect = (xui_button_rect_t){fX, fY, fGroupW, fTextH};
			pContent->tIconRect = (xui_button_rect_t){fX + (fGroupW - fIconSize) * 0.5f, fY + fTextH + fGap, fIconSize, fIconSize};
		} else {
			pContent->tIconRect = (xui_button_rect_t){fX + (fGroupW - fIconSize) * 0.5f, fY, fIconSize, fIconSize};
			pContent->tTextRect = (xui_button_rect_t){fX, fY + fIconSize + fGap, fGroupW, fTextH};
		}
		pContent->tGroupRect = (xui_button_rect_t){fX, fY, fGroupW, fGroupH};
	} else {
		if ( fTextW > tContent.fW - fIconSize - fGap ) {
			fTextW = tContent.fW - fIconSize - fGap;
		}
		if ( fTextW < 0.0f ) {
			fTextW = 0.0f;
		}
		fGroupW = fIconSize + fGap + fTextW;
		fGroupH = (fTextH > fIconSize) ? fTextH : fIconSize;
		if ( fGroupH > tContent.fH ) {
			fGroupH = tContent.fH;
		}
		fX = tContent.fX + (tContent.fW - fGroupW) * 0.5f;
		fY = tContent.fY + (tContent.fH - fGroupH) * 0.5f;
		if ( pMetrics->iIconPlacement == XUI_BUTTON_ICON_RIGHT ) {
			pContent->tTextRect = (xui_button_rect_t){fX, fY, fTextW, fGroupH};
			pContent->tIconRect = (xui_button_rect_t){fX + fTextW + fGap, fY + (fGroupH - fIconSize) * 0.5f, fIconSize, fIconSize};
		} else {
			pContent->tIconRect = (xui_button_rect_t){fX, fY + (fGroupH - fIconSize) * 0.5f, fIconSize, fIconSize};
			pContent->tTextRect = (xui_button_rect_t){fX + fIconSize + fGap, fY, fTextW, fGroupH};
		}
		pContent->tGroupRect = (xui_button_rect_t){fX, fY, fGroupW, fGroupH};
	}
}

static xui_rect_t __xuiButtonLayoutBadge(xui_widget pWidget, xui_button_data_t* pData, const xui_button_content_t* pContent)
{
	xui_button_rect_t tAnchorRect;
	xui_rect_t tContent;
	float fSize;
	float fX;
	float fY;

	tContent = xuiWidgetGetContentRect(pWidget);
	tAnchorRect = pContent->tGroupRect;
	if ( pData->iBadgeAnchor == XUI_BUTTON_BADGE_WIDGET_TOP_RIGHT ) {
		tAnchorRect = (xui_button_rect_t){0, 0, xuiWidgetGetRect(pWidget).fW, xuiWidgetGetRect(pWidget).fH};
	} else if ( (pData->iBadgeAnchor == XUI_BUTTON_BADGE_ICON_TOP_RIGHT) && (pContent->tIconRect.fW > 0.0f) ) {
		tAnchorRect = pContent->tIconRect;
	} else if ( (pData->iBadgeAnchor == XUI_BUTTON_BADGE_TEXT_TOP_RIGHT) && (pContent->tTextRect.fW > 0.0f) ) {
		tAnchorRect = pContent->tTextRect;
	}
	if ( (tAnchorRect.fW <= 0.0f) && (tAnchorRect.fH <= 0.0f) ) {
		tAnchorRect = (xui_button_rect_t){tContent.fX, tContent.fY, tContent.fW, tContent.fH};
	}
	fSize = (pData->fBadgeSize > 0.0f) ? pData->fBadgeSize : 12.0f;
	fX = tAnchorRect.fX + tAnchorRect.fW - fSize * 0.5f + pData->fBadgeOffsetX;
	fY = tAnchorRect.fY + fSize * 0.5f + pData->fBadgeOffsetY;
	return xuiInternalRectFromFloatNearest(fX - fSize * 0.5f, fY - fSize * 0.5f, fSize, fSize);
}

static int __xuiButtonDrawDefaultBackground(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, const xui_button_visual_t* pVisual)
{
	int iRet;

	iRet = XUI_OK;
	if ( (pProxy == NULL) || (pDraw == NULL) || (pVisual == NULL) || (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	if ( __xuiButtonColorAlpha(pVisual->iFillColor) != 0 ) {
		if ( pProxy->drawRectFill != NULL ) {
			iRet = pProxy->drawRectFill(pProxy, pDraw, tRect, pVisual->iFillColor);
		}
	}
	if ( (iRet == XUI_OK) && (pVisual->fBorderWidth > 0.0f) && (__xuiButtonColorAlpha(pVisual->iBorderColor) != 0) ) {
		if ( pProxy->drawRectStroke != NULL ) {
			iRet = pProxy->drawRectStroke(pProxy, pDraw, tRect, pVisual->fBorderWidth, pVisual->iBorderColor);
		}
	}
	return iRet;
}

static int __xuiButtonDrawFocusRing(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, const xui_button_visual_t* pVisual)
{
	if ( (pProxy == NULL) || (pDraw == NULL) || (pVisual == NULL) || (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ||
	     (pVisual->fBorderWidth <= 0.0f) || (__xuiButtonColorAlpha(pVisual->iBorderColor) == 0) ) {
		return XUI_OK;
	}
	return (pProxy->drawRectStroke != NULL) ? pProxy->drawRectStroke(pProxy, pDraw, tRect, pVisual->fBorderWidth, pVisual->iBorderColor) : XUI_OK;
}

static int __xuiButtonCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_button_data_t* pData;
	xui_button_resolved_t tResolved;
	xui_button_content_t tContent;
	xui_proxy pProxy;
	xui_rect_t tRect;
	xui_rect_t tContentRect;
	xui_rect_t tSrc;
	xui_rect_t tBadge;
	xui_rect_t tIconRect;
	xui_rect_t tTextRect;
	uint32_t iRenderState;
	uint32_t iTextColor;
	uint32_t iTextFlags;
	int iVisual;
	int iPatch;
	int bHasIcon;
	int bHasText;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	__xuiButtonResolve(pWidget, pData, &tResolved);
	iRenderState = __xuiButtonVisualStateId(iStateId);
	iVisual = __xuiButtonStateIndex(iRenderState);
	if ( iVisual == XUI_BUTTON_VISUAL_FOCUS ) {
		iVisual = XUI_BUTTON_VISUAL_NORMAL;
	}
	tRect = xuiWidgetGetRect(pWidget);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	tRect = xuiInternalSnapRect(tRect);
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	iPatch = __xuiButtonPatchIndex(pData, iRenderState);
	if ( iPatch >= 0 ) {
		iRet = __xuiButtonDrawNinePatch(pProxy, pDraw, &pData->arrPatch[iPatch], tRect);
	} else {
		iRet = __xuiButtonDrawDefaultBackground(pProxy, pDraw, tRect, &tResolved.arrVisual[iVisual]);
	}
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( ((iRenderState & XUI_WIDGET_STATE_FOCUS) != 0) &&
	     ((iRenderState & XUI_WIDGET_STATE_DISABLED) == 0) ) {
		iRet = __xuiButtonDrawFocusRing(pProxy, pDraw, tRect, &tResolved.arrVisual[XUI_BUTTON_VISUAL_FOCUS]);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	tContentRect = xuiWidgetGetContentRect(pWidget);
	__xuiButtonLayoutContent(pWidget, pData, &tResolved.tMetrics, tContentRect, &tContent);
	tIconRect = xuiInternalRectFromFloatNearest(tContent.tIconRect.fX, tContent.tIconRect.fY,
		tContent.tIconRect.fW, tContent.tIconRect.fH);
	tTextRect = xuiInternalRectFromFloatNearest(tContent.tTextRect.fX, tContent.tTextRect.fY,
		tContent.tTextRect.fW, tContent.tTextRect.fH);
	bHasIcon = (pData->pIconSurface != NULL) && (tResolved.tMetrics.fIconSize > 0.0f);
	if ( !bHasIcon ) tTextRect = tContentRect;
	bHasText = (pData->sText != NULL) && (pData->sText[0] != '\0') && (tResolved.tMetrics.pFont != NULL);
	if ( bHasIcon && tIconRect.fW > 0.0f && tIconRect.fH > 0.0f && (__xuiButtonColorAlpha(tResolved.iIconColor) != 0) ) {
		tSrc = __xuiButtonSurfaceSrc(pProxy, pData->pIconSurface, pData->tIconSrc);
		iRet = __xuiButtonDrawSurfacePiece(pProxy, pDraw, pData->pIconSurface, tSrc, tIconRect, tResolved.iIconColor);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	if ( bHasText && tTextRect.fW > 0.0f && tTextRect.fH > 0.0f ) {
		iTextColor = ((iRenderState & XUI_WIDGET_STATE_DISABLED) != 0) ? tResolved.iDisabledTextColor : tResolved.iTextColor;
		if ( __xuiButtonColorAlpha(iTextColor) != 0 ) {
			iTextFlags = tResolved.tMetrics.iTextFlags;
			if ( bHasIcon ) {
				iTextFlags &= ~(XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_RIGHT |
					XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_ALIGN_BOTTOM);
				iTextFlags |= XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP;
			}
			iRet = pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){
				.iSize = sizeof(xui_text_item_t), .pFont = tResolved.tMetrics.pFont,
				.sText = pData->sText, .iTextSize = -1,
				.iFlags = XUI_TEXT_SHAPE_DEFAULT |
					((iTextFlags & XUI_TEXT_RTL) ? XUI_TEXT_SHAPE_RTL : 0)
			}, tTextRect, iTextColor, iTextFlags);
			if ( iRet != XUI_OK ) {
				return iRet;
			}
		}
	}
	if ( pData->bBadgeVisible && (pData->iBadgeAnchor == XUI_BUTTON_BADGE_WIDGET_TOP_RIGHT ||
	     (tContentRect.fW > 0.0f && tContentRect.fH > 0.0f)) ) {
		tBadge = __xuiButtonLayoutBadge(pWidget, pData, &tContent);
		if ( pData->pBadgeSurface != NULL ) {
			tSrc = __xuiButtonSurfaceSrc(pProxy, pData->pBadgeSurface, pData->tBadgeSrc);
			iRet = __xuiButtonDrawSurfacePiece(pProxy, pDraw, pData->pBadgeSurface, tSrc, tBadge, XUI_COLOR_WHITE);
			if ( iRet != XUI_OK ) {
				return iRet;
			}
		} else if ( (pProxy->drawCircleFill != NULL) && (pProxy->drawCircleStroke != NULL) ) {
			iRet = XUI_OK;
			if ( __xuiButtonColorAlpha(tResolved.iBadgeColor) != 0 ) {
				iRet = pProxy->drawCircleFill(pProxy, pDraw, tBadge.fX + tBadge.fW * 0.5f, tBadge.fY + tBadge.fH * 0.5f, tBadge.fW * 0.5f, tResolved.iBadgeColor);
			}
			if ( iRet != XUI_OK ) {
				return iRet;
			}
			if ( __xuiButtonColorAlpha(tResolved.iBadgeBorderColor) != 0 ) {
				iRet = pProxy->drawCircleStroke(pProxy, pDraw, tBadge.fX + tBadge.fW * 0.5f, tBadge.fY + tBadge.fH * 0.5f, tBadge.fW * 0.5f, 1.0f, tResolved.iBadgeBorderColor);
			}
			if ( iRet != XUI_OK ) {
				return iRet;
			}
		}
	}
	return XUI_OK;
}

static void __xuiButtonDoClick(xui_widget pWidget, xui_button_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) || !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) ) {
		return;
	}
	if ( pData->bSelectable ) {
		pData->bSelected = pData->bSelected ? 0 : 1;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	}
	pData->iClickCount++;
	(void)__xuiButtonSyncState(pWidget, pData);
	if ( pData->onClick != NULL ) {
		__xuiButtonInvokeOwnedClick(pWidget,pData,pData->onClick,pData->pClickUser);
	}
}

static void __xuiButtonDefaultAction(xui_widget pWidget, void* pUser)
{
	xui_button_data_t* pData;

	(void)pUser;
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return;
	}
	__xuiButtonDoClick(pWidget, pData);
}

static int __xuiButtonAcceptPointerTarget(xui_widget pWidget,
	const xui_event_t* pEvent)
{
	xui_widget pScan;

	if ( pEvent->pTarget == pWidget ) return 1;
	if ( pEvent->iPhase != XUI_EVENT_PHASE_BUBBLE ) return 0;
	for ( pScan = pEvent->pTarget; pScan != NULL; pScan = xuiWidgetGetParent(pScan) ) {
		if ( pScan == pWidget ) return 1;
	}
	return 0;
}

static int __xuiButtonEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_button_data_t* pData;
	xui_context pContext;
	int bLeftButton;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		pData->iKeyboardPress = XUI_BUTTON_KEY_IDLE;
		iRet = xuiInternalPointerPressCancel(pContext, pWidget, &pData->tPointerPress);
		if ( iRet != XUI_OK ) return iRet;
		return __xuiButtonSyncState(pWidget, pData);
	}
	bLeftButton = (pEvent->iButton == 0) || (pEvent->iButton == XUI_POINTER_BUTTON_LEFT);
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_LEAVE:
	case XUI_EVENT_POINTER_MOVE:
	case XUI_EVENT_FOCUS:
		(void)__xuiButtonSyncState(pWidget, pData);
		return XUI_OK;
	case XUI_EVENT_BLUR:
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		pData->iKeyboardPress = XUI_BUTTON_KEY_IDLE;
		(void)__xuiButtonSyncState(pWidget, pData);
		return XUI_OK;
	case XUI_EVENT_POINTER_DOWN:
		if ( __xuiButtonAcceptPointerTarget(pWidget, pEvent) && bLeftButton ) {
			if ( pData->tPointerPress.tOwner.bActive ) {
				return xuiInternalPointerPressMatches(&pData->tPointerPress, pEvent) ?
					XUI_EVENT_DISPATCH_STOP : XUI_OK;
			}
			iRet = xuiInternalPointerPressBegin(pContext, pWidget, pEvent,
				&pData->tPointerPress);
			if ( iRet == XUI_OK ) iRet = __xuiButtonSyncState(pWidget, pData);
			if ( iRet != XUI_OK ) {
				(void)xuiInternalPointerPressCancel(pContext, pWidget, &pData->tPointerPress);
				return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_UP:
		if ( __xuiButtonAcceptPointerTarget(pWidget, pEvent) && bLeftButton &&
		     xuiInternalPointerPressMatches(&pData->tPointerPress, pEvent) ) {
			iRet = xuiInternalPointerPressEnd(pContext, pWidget, pEvent,
				&pData->tPointerPress);
			if ( iRet != XUI_OK ) return iRet;
			iRet = __xuiButtonSyncState(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( !xuiInternalPointerPressCaptureLost(&pData->tPointerPress, pEvent) ) return XUI_OK;
		return __xuiButtonSyncState(pWidget, pData);
	case XUI_EVENT_POINTER_CLICK:
		if ( __xuiButtonAcceptPointerTarget(pWidget, pEvent) && bLeftButton ) {
			if ( !xuiInternalPointerPressAcceptClick(&pData->tPointerPress, pEvent) ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
			__xuiButtonDoClick(pWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_KEY_DOWN:
		if ( pEvent->pTarget == pWidget && pEvent->iKey == XUI_KEY_ESCAPE &&
		     pData->iKeyboardPress == XUI_BUTTON_KEY_ARMED ) {
			/* Disarm Space without intercepting the focus scope's Cancel action. */
			pData->iKeyboardPress = XUI_BUTTON_KEY_CANCELLED;
			return __xuiButtonSyncState(pWidget, pData);
		}
		if ( (pEvent->pTarget == pWidget) && (pEvent->iKey == XUI_KEY_SPACE) ) {
			if ( pData->iKeyboardPress != XUI_BUTTON_KEY_IDLE || (pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) )
				return XUI_EVENT_DISPATCH_STOP;
			pData->iKeyboardPress = XUI_BUTTON_KEY_ARMED;
			(void)__xuiButtonSyncState(pWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_KEY_UP:
		if ( (pEvent->pTarget == pWidget) && (pEvent->iKey == XUI_KEY_SPACE) ) {
			int bActivate = pData->iKeyboardPress == XUI_BUTTON_KEY_ARMED;
			pData->iKeyboardPress = XUI_BUTTON_KEY_IDLE;
			if ( bActivate ) {
				__xuiButtonDoClick(pWidget, pData);
				return XUI_EVENT_DISPATCH_STOP;
			}
			(void)__xuiButtonSyncState(pWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static void __xuiButtonDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_VISIBLE;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
	pLayout->tPadding = (xui_thickness_t){10.0f, 6.0f, 10.0f, 6.0f};
}

static void __xuiButtonDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiButtonInitCacheStates(xui_widget pWidget)
{
	static const uint32_t arrState[XUI_BUTTON_CACHE_STATE_COUNT] = {
		0,
		XUI_WIDGET_STATE_HOVER,
		XUI_WIDGET_STATE_ACTIVE,
		XUI_WIDGET_STATE_FOCUS,
		XUI_WIDGET_STATE_DISABLED,
		XUI_BUTTON_STATE_CHECKED,
		XUI_BUTTON_STATE_CHECKED | XUI_WIDGET_STATE_FOCUS
	};
	int i;
	int iRet;

	iRet = xuiWidgetSetCacheStateCount(pWidget, XUI_BUTTON_CACHE_STATE_COUNT);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	for ( i = 0; i < XUI_BUTTON_CACHE_STATE_COUNT; i++ ) {
		iRet = xuiWidgetSetCacheStateId(pWidget, i, 0x70000000u + (uint32_t)i);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	for ( i = 0; i < XUI_BUTTON_CACHE_STATE_COUNT; i++ ) {
		iRet = xuiWidgetSetCacheStateId(pWidget, i, arrState[i]);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiButtonInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetDefaultAction(pWidget, __xuiButtonDefaultAction, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_ENTER, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CLICK, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiButtonEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_UP, __xuiButtonEvent, NULL);
	return iRet;
}

static void __xuiButtonDestroy(xui_widget pWidget,void* pTypeData,void* pUser);

static int __xuiButtonInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_button_data_t* pData;
	const xui_button_desc_t* pDesc;
	xui_theme_t tTheme;
	xui_context pContext;
	xui_thickness_t tPadding;
	int iRet;

	(void)pUser;
	pData = (xui_button_data_t*)pTypeData;
	pDesc = (const xui_button_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiButtonDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	memset(&tTheme, 0, sizeof(tTheme));
	tTheme.iSize = sizeof(tTheme);
	(void)xuiGetTheme(pContext, &tTheme);
	__xuiButtonApplyThemeDefaults(pData, &tTheme, pDesc);
	pData->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
	pData->iTextColor = (pDesc != NULL && pDesc->iTextColor != 0) ? pDesc->iTextColor : tTheme.iTextColor;
	pData->iDisabledTextColor = (pDesc != NULL && pDesc->iDisabledTextColor != 0) ? pDesc->iDisabledTextColor : __xuiButtonColorWithAlpha(tTheme.iTextColor, 128);
	pData->iTextFlags = ((pDesc != NULL && pDesc->iTextFlags != 0) ? pDesc->iTextFlags : (XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE)) | XUI_TEXT_CLIP;
	pData->iIconColor = pData->iTextColor;
	pData->fIconSize = 16.0f;
	pData->fIconGap = 6.0f;
	pData->iIconPlacement = XUI_BUTTON_ICON_LEFT;
	pData->iBadgeAnchor = XUI_BUTTON_BADGE_CONTENT_TOP_RIGHT;
	pData->fBadgeSize = 12.0f;
	pData->bTextMeasureDirty = 1;
	iRet = __xuiButtonTextSet(pData, (pDesc != NULL) ? pDesc->sText : "");
	if ( iRet != XUI_OK ) goto fail;
	tPadding.fLeft = 10.0f;
	tPadding.fTop = 6.0f;
	tPadding.fRight = 10.0f;
	tPadding.fBottom = 6.0f;
	(void)xuiWidgetSetPadding(pWidget, tPadding);
	(void)xuiWidgetSetFocusable(pWidget, 1);
	(void)xuiWidgetSetTabStop(pWidget, 1);
	iRet = __xuiButtonInitCacheStates(pWidget);
	if ( iRet != XUI_OK ) goto fail;
	iRet = __xuiButtonInitEvents(pWidget);
	if ( iRet != XUI_OK ) goto fail;
    iRet=__xuiButtonSyncState(pWidget,pData);
    if(iRet==XUI_OK)return XUI_OK;
fail:
    __xuiButtonDestroy(pWidget,pData,NULL);
    return iRet;
}

static void __xuiButtonDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_button_data_t* pData;

	(void)pUser;
	pData = (xui_button_data_t*)pTypeData;
	if ( pData == NULL ) {
		return;
	}
	(void)xuiInternalPointerPressCancel(xuiWidgetGetContext(pWidget), pWidget,
		&pData->tPointerPress);
	if ( pData->sText != NULL ) {
		xrtFree(pData->sText);
	}
	memset(pData, 0, sizeof(*pData));
}

static void __xuiButtonRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static void __xuiButtonRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.text_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiButtonRegisterStyleProperty(pContext, pType, "text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiButtonRegisterStyleProperty(pContext, pType, "text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiButtonRegisterStyleProperty(pContext, pType, "text.flags", XUI_STYLE_VALUE_INT, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.disabled_text_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.icon_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.badge.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.badge.border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.normal_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.focus_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.checked_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.border_width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.hover_border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.hover_border_width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.active_border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.active_border_width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.disabled_border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.disabled_border_width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.checked_border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.checked_border_width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.focus_border_width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.icon_size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.icon_gap", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiButtonRegisterStyleProperty(pContext, pType, "button.icon_placement", XUI_STYLE_VALUE_INT, iLayoutDirty, 0);
}

static int __xuiButtonPreparePaint(xui_widget pWidget)
{
	xui_button_data_t* pData;
	xui_proxy pProxy;
	int bChanged;
	int i;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	bChanged = xuiInternalSurfaceDependencySync(pProxy, pData->pIconSurface,
		pData->arrSurfaceDependencies, 0);
	bChanged |= xuiInternalSurfaceDependencySync(pProxy, pData->pBadgeSurface,
		pData->arrSurfaceDependencies, 1);
	for ( i = 0; i < XUI_BUTTON_VISUAL_COUNT; i++ ) {
		bChanged |= xuiInternalSurfaceDependencySync(pProxy,
			pData->arrHasPatch[i] ? pData->arrPatch[i].pSurface : NULL,
			pData->arrSurfaceDependencies, i + 2);
	}
	return bChanged ? xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : XUI_OK;
}

static int __xuiButtonAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_button_data_t* pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_BUTTON;
	pNode->sName = pData->sText;
	pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
	if ( pData->bSelectable ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
		if ( pData->bSelected ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_CHECKED;
		pNode->sValue = pData->bSelected ? "true" : "false";
		pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE);
	}
	return XUI_OK;
}

static const xui_internal_accessibility_adapter_t g_xuiButtonAccessible = {.getNode = __xuiButtonAccessibleNode, .performAction = NULL};

XUI_API xui_widget_type xuiButtonGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "button");
	if ( pType != NULL ) {
		__xuiButtonRegisterStyleProperties(pContext, pType);
		pType->onPreparePaint = __xuiButtonPreparePaint;
	return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "button";
	tDesc.pParent = xuiWidgetGetBaseType();
	/* External image generations can change while this subtree is clean. */
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY |
		XUI_WIDGET_TYPE_PREPARE_FRAME_DEPENDENT;
	tDesc.iTypeDataSize = sizeof(xui_button_data_t);
	tDesc.onInit = __xuiButtonInit;
	tDesc.onDestroy = __xuiButtonDestroy;
	tDesc.onContentMeasure = __xuiButtonContentMeasure;
	tDesc.onCacheRender = __xuiButtonCacheRender;
	__xuiButtonDefaultLayout(&tDesc.tLayout);
	__xuiButtonDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiButtonRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiButtonPreparePaint;
	pType->pAccessibleAdapter = &g_xuiButtonAccessible;
	    static const size_t fontOffsets[]={offsetof(xui_button_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;

	    static const size_t surfaceOffsets[]={offsetof(xui_button_data_t,pIconSurface),offsetof(xui_button_data_t,pBadgeSurface),offsetof(xui_button_data_t,arrPatch[0].pSurface),offsetof(xui_button_data_t,arrPatch[1].pSurface),offsetof(xui_button_data_t,arrPatch[2].pSurface),offsetof(xui_button_data_t,arrPatch[3].pSurface),offsetof(xui_button_data_t,arrPatch[4].pSurface),offsetof(xui_button_data_t,arrPatch[5].pSurface)};
    _Static_assert(XUI_BUTTON_VISUAL_COUNT==6,"Update Button Surface ownership slots");
    pType->pSurfaceOffsets=surfaceOffsets;pType->iSurfaceSlotCount=sizeof(surfaceOffsets)/sizeof(surfaceOffsets[0]);
    return pType;
}

static int __xuiButtonCreateWithOwner(xui_context pContext, xui_widget* ppWidget, const xui_button_desc_t* pDesc,xui_widget pNativeOwner)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiButtonDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pType = xuiButtonGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return (pNativeOwner ? xuiInternalWidgetCreatePart(pNativeOwner,pType,ppWidget,pDesc) : xuiWidgetCreateTyped(pContext,pType,ppWidget,pDesc));
}

XUI_API int xuiButtonCreate(xui_context pContext, xui_widget* ppWidget, const xui_button_desc_t* pDesc)
{return __xuiButtonCreateWithOwner(pContext,ppWidget,pDesc,NULL);}
int xuiInternalButtonCreatePart(xui_widget pOwner,xui_widget* ppWidget,const xui_button_desc_t* pDesc)
{
    if(ppWidget)*ppWidget=NULL;
    if(!xuiInternalWidgetIsValid(pOwner) || !ppWidget)return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=xuiWidgetGetContext(pOwner);
    xuiInternalOperationEnter(context);
    int status=__xuiButtonCreateWithOwner(context,ppWidget,pDesc,pOwner);
    xuiInternalOperationLeave(context);
    return status;
}


XUI_API int xuiButtonSetClickOwned(xui_widget pWidget,xui_button_click_proc onClick,void* pUser,const xui_callback_owner_t* pOwner)
{
    xui_button_data_t* pData=__xuiButtonGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_update_t update={0};
    int result=xuiInternalCallbackUpdateBegin(pWidget,&pData->onClick,onClick!=NULL,pUser,pOwner,&update);
    if(result!=XUI_OK)return result;
    pData->onClick=onClick;pData->pClickUser=pUser;
    xuiInternalCallbackUpdatePublish(&update);
    return xuiInternalCallbackUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiButtonSetClick(xui_widget pWidget, xui_button_click_proc onClick, void* pUser)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onClick))return xuiButtonSetClickOwned(pWidget,onClick,pUser,NULL);
	pData->onClick = onClick;
	pData->pClickUser = pUser;
	return XUI_OK;
}

XUI_API int xuiButtonSetText(xui_widget pWidget, const char* sText)
{
	xui_button_data_t* pData;
	int iRequired;
	int iRet;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sText == NULL ) {
		sText = "";
	}
	if ( (pData->sText != NULL) && (strcmp(pData->sText, sText) == 0) ) {
		return XUI_OK;
	}
	iRet = __xuiButtonTextRequired(sText, &iRequired);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalTextBufferReserve(&pData->sText,
		&pData->iTextCapacity, iRequired);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT |
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	memmove(pData->sText, sText, (size_t)iRequired);
	pData->bTextMeasureDirty = 1;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API const char* xuiButtonGetText(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL && pData->sText != NULL) ? pData->sText : NULL;
}

XUI_API int xuiButtonSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->pFont == pFont ) {
		return XUI_OK;
	}
	xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotBegin(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
	pData->bTextMeasureDirty = 1;
	return xuiInternalFontSlotEnd(&fontUpdate,true,xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API xui_font xuiButtonGetFont(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) return NULL;
	return pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

XUI_API int xuiButtonSetTextFlags(xui_widget pWidget, uint32_t iTextFlags)
{
	xui_button_data_t* pData;
	uint32_t iDirtyFlags;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iTextFlags |= XUI_TEXT_CLIP;
	if ( pData->iTextFlags == iTextFlags ) return XUI_OK;
	iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	if ( ((pData->iTextFlags ^ iTextFlags) & XUI_TEXT_RTL) != 0 ) {
		iDirtyFlags |= XUI_WIDGET_DIRTY_LAYOUT;
		pData->bTextMeasureDirty = 1;
	}
	pData->iTextFlags = iTextFlags;
	return xuiWidgetInvalidate(pWidget, iDirtyFlags);
}

XUI_API uint32_t xuiButtonGetTextFlags(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->iTextFlags : 0;
}

XUI_API int xuiButtonSetTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iTextColor == iColor ) {
		return XUI_OK;
	}
	pData->iTextColor = iColor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API uint32_t xuiButtonGetTextColor(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->iTextColor : 0;
}

XUI_API int xuiButtonSetDisabledTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iDisabledTextColor == iColor ) {
		return XUI_OK;
	}
	pData->iDisabledTextColor = iColor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API uint32_t xuiButtonGetDisabledTextColor(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->iDisabledTextColor : 0;
}

XUI_API int xuiButtonSetSelectable(xui_widget pWidget, int bSelectable)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	bSelectable = bSelectable ? 1 : 0;
	if ( (pData->bSelectable == bSelectable) && (bSelectable || !pData->bSelected) ) {
		return XUI_OK;
	}
	pData->bSelectable = bSelectable;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	if ( !bSelectable ) {
		pData->bSelected = 0;
	}
	return __xuiButtonSyncState(pWidget, pData);
}

XUI_API int xuiButtonGetSelectable(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->bSelectable : 0;
}

XUI_API int xuiButtonSetSelected(xui_widget pWidget, int bSelected)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	bSelected = bSelected ? 1 : 0;
	if ( pData->bSelectable && (pData->bSelected == bSelected) ) {
		return XUI_OK;
	}
	pData->bSelectable = 1;
	pData->bSelected = bSelected;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	return __xuiButtonSyncState(pWidget, pData);
}

XUI_API int xuiButtonIsSelected(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->bSelected : 0;
}

XUI_API int xuiButtonSetSemantic(xui_widget pWidget, int iSemantic)
{
	xui_button_data_t* pData;
	xui_theme_t tTheme;
	uint32_t iNormal;
	uint32_t iHover;
	uint32_t iActive;
	uint32_t iDisabled;
	uint32_t iForeground;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (iSemantic != XUI_BUTTON_SEMANTIC_DEFAULT) &&
	     (iSemantic != XUI_BUTTON_SEMANTIC_PRIMARY) &&
	     (iSemantic != XUI_BUTTON_SEMANTIC_DANGER) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iSemantic == XUI_BUTTON_SEMANTIC_PRIMARY ) {
		iNormal = XUI_COLOR_RGBA(35, 132, 214, 255);
		iHover = XUI_COLOR_RGBA(56, 151, 228, 255);
		iActive = XUI_COLOR_RGBA(22, 104, 176, 255);
		iDisabled = XUI_COLOR_RGBA(188, 210, 228, 255);
		iForeground = XUI_COLOR_RGBA(248, 252, 255, 255);
	} else if ( iSemantic == XUI_BUTTON_SEMANTIC_DANGER ) {
		iNormal = XUI_COLOR_RGBA(214, 72, 86, 255);
		iHover = XUI_COLOR_RGBA(228, 92, 104, 255);
		iActive = XUI_COLOR_RGBA(178, 52, 66, 255);
		iDisabled = XUI_COLOR_RGBA(230, 200, 204, 255);
		iForeground = XUI_COLOR_RGBA(255, 250, 250, 255);
	} else {
		memset(&tTheme, 0, sizeof(tTheme));
		tTheme.iSize = sizeof(tTheme);
		(void)xuiGetTheme(xuiWidgetGetContext(pWidget), &tTheme);
		__xuiButtonApplyThemeDefaults(pData, &tTheme, NULL);
		pData->iTextColor = tTheme.iTextColor;
		pData->iIconColor = tTheme.iTextColor;
		pData->iSemantic = iSemantic;
		return xuiWidgetInvalidate(pWidget,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	pData->arrVisual[XUI_BUTTON_VISUAL_NORMAL].iFillColor = iNormal;
	pData->arrVisual[XUI_BUTTON_VISUAL_HOVER].iFillColor = iHover;
	pData->arrVisual[XUI_BUTTON_VISUAL_ACTIVE].iFillColor = iActive;
	pData->arrVisual[XUI_BUTTON_VISUAL_FOCUS].iFillColor = iNormal;
	pData->arrVisual[XUI_BUTTON_VISUAL_DISABLED].iFillColor = iDisabled;
	pData->arrVisual[XUI_BUTTON_VISUAL_CHECKED].iFillColor = iActive;
	pData->iTextColor = iForeground;
	pData->iIconColor = iForeground;
	pData->iSemantic = iSemantic;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiButtonGetSemantic(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->iSemantic : XUI_BUTTON_SEMANTIC_DEFAULT;
}

XUI_API int xuiButtonSetIcon(xui_widget pWidget, xui_surface pSurface, xui_rect_t tSrc)
{
	xui_button_data_t* pData;

	if ( !__xuiButtonSourceRectValid(tSrc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->pIconSurface == pSurface &&
	     __xuiButtonRectEqual(pData->tIconSrc, tSrc) ) return XUI_OK;
    xui_surface_slot_update_t surfaceUpdate={.widget=pWidget};
    int surfaceStatus=xuiInternalSurfaceSlotBegin(pWidget->pContext,&pData->pIconSurface,pSurface,pWidget->bTypeInitialized!=0,&surfaceUpdate);
    if(surfaceStatus!=XUI_OK)return surfaceStatus;
	pData->tIconSrc = tSrc;
	return xuiInternalSurfaceSlotEnd(&surfaceUpdate,true,xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API int xuiButtonGetIcon(xui_widget pWidget, xui_surface* ppSurface, xui_rect_t* pSrc)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( ppSurface != NULL ) *ppSurface = pData->pIconSurface;
	if ( pSrc != NULL ) *pSrc = pData->tIconSrc;
	return XUI_OK;
}

XUI_API xui_surface xuiButtonGetIconSurface(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->pIconSurface : NULL;
}

XUI_API int xuiButtonSetIconColor(xui_widget pWidget, uint32_t iColor)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iIconColor == iColor ) {
		return XUI_OK;
	}
	pData->iIconColor = iColor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API uint32_t xuiButtonGetIconColor(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->iIconColor : 0u;
}

XUI_API int xuiButtonSetIconLayout(xui_widget pWidget, int iPlacement, float fIconSize, float fGap)
{
	xui_button_data_t* pData;
	float fResolvedSize;

	if ( !__xuiButtonIconPlacementValid(iPlacement) ||
	     !__xuiButtonNonNegativeFloatValid(fIconSize) ||
	     !__xuiButtonNonNegativeFloatValid(fGap) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fResolvedSize = (fIconSize > 0.0f) ? fIconSize : 16.0f;
	if ( pData->iIconPlacement == iPlacement &&
	     pData->fIconSize == fResolvedSize &&
	     pData->fIconGap == fGap ) return XUI_OK;
	pData->iIconPlacement = iPlacement;
	pData->fIconSize = fResolvedSize;
	pData->fIconGap = fGap;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiButtonGetIconLayout(xui_widget pWidget, int* pPlacement, float* pIconSize, float* pGap)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pPlacement != NULL ) *pPlacement = pData->iIconPlacement;
	if ( pIconSize != NULL ) *pIconSize = pData->fIconSize;
	if ( pGap != NULL ) *pGap = pData->fIconGap;
	return XUI_OK;
}

XUI_API int xuiButtonSetColors(xui_widget pWidget, uint32_t iNormal, uint32_t iHover, uint32_t iActive, uint32_t iFocus, uint32_t iDisabled)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->arrVisual[XUI_BUTTON_VISUAL_NORMAL].iFillColor == iNormal &&
	     pData->arrVisual[XUI_BUTTON_VISUAL_HOVER].iFillColor == iHover &&
	     pData->arrVisual[XUI_BUTTON_VISUAL_ACTIVE].iFillColor == iActive &&
	     pData->arrVisual[XUI_BUTTON_VISUAL_FOCUS].iFillColor == iNormal &&
	     pData->arrVisual[XUI_BUTTON_VISUAL_FOCUS].iBorderColor == iFocus &&
	     pData->arrVisual[XUI_BUTTON_VISUAL_DISABLED].iFillColor == iDisabled &&
	     pData->arrVisual[XUI_BUTTON_VISUAL_CHECKED].iFillColor == iActive &&
	     pData->iSemantic == XUI_BUTTON_SEMANTIC_DEFAULT ) return XUI_OK;
	pData->arrVisual[XUI_BUTTON_VISUAL_NORMAL].iFillColor = iNormal;
	pData->arrVisual[XUI_BUTTON_VISUAL_HOVER].iFillColor = iHover;
	pData->arrVisual[XUI_BUTTON_VISUAL_ACTIVE].iFillColor = iActive;
	pData->arrVisual[XUI_BUTTON_VISUAL_FOCUS].iFillColor = iNormal;
	pData->arrVisual[XUI_BUTTON_VISUAL_FOCUS].iBorderColor = iFocus;
	pData->arrVisual[XUI_BUTTON_VISUAL_DISABLED].iFillColor = iDisabled;
	pData->arrVisual[XUI_BUTTON_VISUAL_CHECKED].iFillColor = iActive;
	pData->iSemantic = XUI_BUTTON_SEMANTIC_DEFAULT;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiButtonSetStateVisual(xui_widget pWidget, uint32_t iState, uint32_t iFill, float fBorderWidth, uint32_t iBorderColor)
{
	xui_button_data_t* pData;
	int iIndex;

	if ( !__xuiButtonNonNegativeFloatValid(fBorderWidth) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xuiButtonStateIndex(iState);
	if ( pData->arrVisual[iIndex].iFillColor == iFill &&
	     pData->arrVisual[iIndex].fBorderWidth == fBorderWidth &&
	     pData->arrVisual[iIndex].iBorderColor == iBorderColor ) return XUI_OK;
	pData->arrVisual[iIndex].iFillColor = iFill;
	pData->arrVisual[iIndex].fBorderWidth = fBorderWidth;
	pData->arrVisual[iIndex].iBorderColor = iBorderColor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiButtonGetStateVisual(xui_widget pWidget, uint32_t iState, uint32_t* pFill, float* pBorderWidth, uint32_t* pBorderColor)
{
	xui_button_data_t* pData;
	int iIndex;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xuiButtonStateIndex(iState);
	if ( pFill != NULL ) *pFill = pData->arrVisual[iIndex].iFillColor;
	if ( pBorderWidth != NULL ) *pBorderWidth = pData->arrVisual[iIndex].fBorderWidth;
	if ( pBorderColor != NULL ) *pBorderColor = pData->arrVisual[iIndex].iBorderColor;
	return XUI_OK;
}

XUI_API int xuiButtonSetBorder(xui_widget pWidget, float fBorderWidth, uint32_t iBorderColor)
{
	xui_button_data_t* pData;
	int bChanged;
	int i;

	if ( !__xuiButtonNonNegativeFloatValid(fBorderWidth) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	bChanged = 0;
	for ( i = 0; i < XUI_BUTTON_VISUAL_COUNT; i++ ) {
		if ( i == XUI_BUTTON_VISUAL_FOCUS ) continue;
		if ( pData->arrVisual[i].fBorderWidth != fBorderWidth ||
		     pData->arrVisual[i].iBorderColor != iBorderColor ) {
			bChanged = 1;
			break;
		}
	}
	if ( !bChanged ) return XUI_OK;
	for ( i = 0; i < XUI_BUTTON_VISUAL_COUNT; i++ ) {
		if ( i == XUI_BUTTON_VISUAL_FOCUS ) {
			continue;
		}
		pData->arrVisual[i].fBorderWidth = fBorderWidth;
		pData->arrVisual[i].iBorderColor = iBorderColor;
	}
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiButtonSetPatch(xui_widget pWidget, uint32_t iState, const xui_nine_patch_t* pPatch)
{
	xui_button_data_t* pData;
	xui_nine_patch_t tPatch;
	int iIndex;
    int surfaceStatus;
    xui_surface_slot_update_t surfaceUpdate={.widget=pWidget};

	if ( !__xuiButtonPatchValid(pPatch) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xuiButtonStateIndex(iState);
	if ( pPatch == NULL ) {
		if ( !pData->arrHasPatch[iIndex] ) return XUI_OK;
        surfaceStatus=xuiInternalSurfaceSlotBegin(pWidget->pContext,&pData->arrPatch[iIndex].pSurface,NULL,pWidget->bTypeInitialized!=0,&surfaceUpdate);
        if(surfaceStatus!=XUI_OK)return surfaceStatus;
		memset(&pData->arrPatch[iIndex], 0, sizeof(pData->arrPatch[iIndex]));
		pData->arrHasPatch[iIndex] = 0;
	} else {
		tPatch = *pPatch;
		tPatch.iSize = sizeof(tPatch);
		if ( tPatch.iColor == 0 ) tPatch.iColor = XUI_COLOR_WHITE;
		if ( pData->arrHasPatch[iIndex] &&
		     __xuiButtonPatchEqual(&pData->arrPatch[iIndex], &tPatch) ) return XUI_OK;
        surfaceStatus=xuiInternalSurfaceSlotBegin(pWidget->pContext,&pData->arrPatch[iIndex].pSurface,tPatch.pSurface,pWidget->bTypeInitialized!=0,&surfaceUpdate);
        if(surfaceStatus!=XUI_OK)return surfaceStatus;
		pData->arrPatch[iIndex] = tPatch;
		pData->arrHasPatch[iIndex] = 1;
	}
	return xuiInternalSurfaceSlotEnd(&surfaceUpdate,true,xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API int xuiButtonGetPatch(xui_widget pWidget, uint32_t iState, xui_nine_patch_t* pPatch)
{
	xui_button_data_t* pData;
	int iIndex;

	if ( pPatch == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xuiButtonStateIndex(iState);
	if ( !pData->arrHasPatch[iIndex] ) {
		memset(pPatch, 0, sizeof(*pPatch));
		return XUI_ERROR;
	}
	*pPatch = pData->arrPatch[iIndex];
	pPatch->iSize = sizeof(*pPatch);
	return XUI_OK;
}

XUI_API int xuiButtonClearPatch(xui_widget pWidget, uint32_t iState)
{
	return xuiButtonSetPatch(pWidget, iState, NULL);
}

XUI_API int xuiButtonHasPatch(xui_widget pWidget, uint32_t iState)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return 0;
	}
	return pData->arrHasPatch[__xuiButtonStateIndex(iState)];
}

XUI_API int xuiButtonSetBadgeVisible(xui_widget pWidget, int bVisible)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	bVisible = bVisible ? 1 : 0;
	if ( pData->bBadgeVisible == bVisible ) {
		return XUI_OK;
	}
	pData->bBadgeVisible = bVisible;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiButtonGetBadgeVisible(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->bBadgeVisible : 0;
}

XUI_API int xuiButtonSetBadgeAnchor(xui_widget pWidget, int iAnchor)
{
	xui_button_data_t* pData;

	if ( !__xuiButtonBadgeAnchorValid(iAnchor) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iBadgeAnchor == iAnchor ) return XUI_OK;
	pData->iBadgeAnchor = iAnchor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiButtonGetBadgeAnchor(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->iBadgeAnchor : XUI_BUTTON_BADGE_CONTENT_TOP_RIGHT;
}

XUI_API int xuiButtonSetBadgeOffset(xui_widget pWidget, float fX, float fY)
{
	xui_button_data_t* pData;

	if ( !__xuiButtonFloatValid(fX) || !__xuiButtonFloatValid(fY) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->fBadgeOffsetX == fX && pData->fBadgeOffsetY == fY ) return XUI_OK;
	pData->fBadgeOffsetX = fX;
	pData->fBadgeOffsetY = fY;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiButtonGetBadgeOffset(xui_widget pWidget, float* pX, float* pY)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pX != NULL ) *pX = pData->fBadgeOffsetX;
	if ( pY != NULL ) *pY = pData->fBadgeOffsetY;
	return XUI_OK;
}

XUI_API int xuiButtonSetBadgeSize(xui_widget pWidget, float fSize)
{
	xui_button_data_t* pData;

	if ( !__xuiButtonFloatValid(fSize) || fSize <= 0.0f ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->fBadgeSize == fSize ) return XUI_OK;
	pData->fBadgeSize = fSize;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API float xuiButtonGetBadgeSize(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->fBadgeSize : 0.0f;
}

XUI_API int xuiButtonSetBadgeSurface(xui_widget pWidget, xui_surface pSurface, xui_rect_t tSrc)
{
	xui_button_data_t* pData;

	if ( !__xuiButtonSourceRectValid(tSrc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->pBadgeSurface == pSurface &&
	     __xuiButtonRectEqual(pData->tBadgeSrc, tSrc) ) return XUI_OK;
    xui_surface_slot_update_t surfaceUpdate={.widget=pWidget};
    int surfaceStatus=xuiInternalSurfaceSlotBegin(pWidget->pContext,&pData->pBadgeSurface,pSurface,pWidget->bTypeInitialized!=0,&surfaceUpdate);
    if(surfaceStatus!=XUI_OK)return surfaceStatus;
	pData->tBadgeSrc = tSrc;
	return xuiInternalSurfaceSlotEnd(&surfaceUpdate,true,xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API int xuiButtonGetBadgeSurface(xui_widget pWidget, xui_surface* ppSurface, xui_rect_t* pSrc)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( ppSurface != NULL ) *ppSurface = pData->pBadgeSurface;
	if ( pSrc != NULL ) *pSrc = pData->tBadgeSrc;
	return XUI_OK;
}

XUI_API uint32_t xuiButtonGetState(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	if ( pData == NULL ) {
		return 0;
	}
	(void)__xuiButtonSyncState(pWidget, pData);
	return __xuiButtonComputeState(pWidget, pData);
}

XUI_API int xuiButtonGetClickCount(xui_widget pWidget)
{
	xui_button_data_t* pData;

	pData = __xuiButtonGetData(pWidget);
	return (pData != NULL) ? pData->iClickCount : 0;
}

#endif
