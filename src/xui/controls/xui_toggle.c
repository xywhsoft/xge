#include "xui_config.h"
#if XUI_ENABLE_TOGGLE
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_pointer_press_internal.h"
#include "xui_text_internal.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define XUI_TOGGLE_VISUAL_NORMAL	0
#define XUI_TOGGLE_VISUAL_HOVER		1
#define XUI_TOGGLE_VISUAL_ACTIVE	2
#define XUI_TOGGLE_VISUAL_FOCUS		3
#define XUI_TOGGLE_VISUAL_DISABLED	4
#define XUI_TOGGLE_VISUAL_CHECKED	5
#define XUI_TOGGLE_VISUAL_CHECKED_HOVER	6
#define XUI_TOGGLE_VISUAL_CHECKED_ACTIVE	7
#define XUI_TOGGLE_VISUAL_CHECKED_FOCUS	8
#define XUI_TOGGLE_VISUAL_CHECKED_DISABLED	9
#define XUI_TOGGLE_VISUAL_COUNT		10
#define XUI_TOGGLE_SURFACE_DEPENDENCY_COUNT	2

typedef struct xui_toggle_visual_t {
	uint32_t iTrackColor;
	uint32_t iTrackBorderColor;
	uint32_t iThumbColor;
	uint32_t iThumbBorderColor;
	uint32_t iTextColor;
	float fTrackBorderWidth;
	float fThumbBorderWidth;
} xui_toggle_visual_t;

typedef struct xui_toggle_geometry_t {
	xui_rect_t tTrackRect;
	xui_rect_t tThumbRect;
	xui_rect_t tTextRect;
	xui_rect_t tInnerTextRect;
} xui_toggle_geometry_t;

typedef struct xui_toggle_data_t {
	char* sText;
	int iTextCapacity;
	char* sUncheckedText;
	int iUncheckedTextCapacity;
	char* sCheckedText;
	int iCheckedTextCapacity;
	xui_font pFont;
	xui_toggle_change_proc onChange;
	void* pChangeUser;
	uint32_t iTextColor;
	uint32_t iDisabledTextColor;
	uint32_t iUncheckedTextColor;
	uint32_t iCheckedTextColor;
	uint32_t iTextFlags;
	uint32_t iAccentColor;
	uint32_t iAccentHoverColor;
	uint32_t iAccentActiveColor;
	uint32_t iTrackColor;
	uint32_t iTrackHoverColor;
	uint32_t iTrackActiveColor;
	uint32_t iTrackBorderColor;
	uint32_t iThumbColor;
	uint32_t iThumbBorderColor;
	uint32_t iFocusColor;
	uint32_t iDisabledTrackColor;
	uint32_t iDisabledTrackBorderColor;
	uint32_t iDisabledThumbColor;
	uint32_t iDisabledThumbBorderColor;
	float fTrackRadius;
	float fTrackWidth;
	float fTrackHeight;
	float fThumbSize;
	float fGap;
	float fFocusWidth;
	float fInnerTextPadding;
	float fInnerTextGap;
	int bChecked;
	/* Idle (0), armed (1), or canceled until Space is released (-1). */
	int iSpacePress;
	xui_pointer_press_t tPointerPress;
	int iChangeCount;
	int bUseBuiltinAtlas;
	xui_surface pUncheckedSurface;
	xui_surface pCheckedSurface;
	xui_rect_t tUncheckedSrc;
	xui_rect_t tCheckedSrc;
	xui_toggle_geometry_t tGeometry;
	xui_surface_dependency_t arrSurfaceDependencies[XUI_TOGGLE_SURFACE_DEPENDENCY_COUNT];
} xui_toggle_data_t;

/* The enclosing native input/accessibility operation protects all control
 * storage through the full callback return tail. The typed slot is unchanged. */
static void __xuiToggleInvokeOwnedChange(xui_widget widget,xui_toggle_data_t* data,xui_toggle_change_proc callback,void* user,int value)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings){callback(widget,value,user);return;}
    xui_callback_snapshot_t snapshot={0};
    if(xuiInternalCallbackSnapshotBeginReported(widget,&data->onChange,&user,&snapshot)!=XUI_OK)return;
    callback(widget,value,user);
    (void)xuiInternalCallbackSnapshotEnd(&snapshot,XUI_OK);
}


static uint32_t __xuiToggleColorAlpha(uint32_t iColor)
{
	return iColor & 0xffu;
}

static int __xuiToggleFloatValid(float fValue)
{
	return isfinite(fValue) &&
	       fValue >= -XUI_LAYOUT_UNBOUNDED &&
	       fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiToggleNonNegativeFloatValid(float fValue)
{
	return __xuiToggleFloatValid(fValue) && fValue >= 0.0f;
}

static int __xuiToggleSourceRectValid(xui_rect_t tRect)
{
	return __xuiToggleFloatValid(tRect.fX) &&
	       __xuiToggleFloatValid(tRect.fY) &&
	       __xuiToggleNonNegativeFloatValid(tRect.fW) &&
	       __xuiToggleNonNegativeFloatValid(tRect.fH);
}

static int __xuiToggleRectEqual(xui_rect_t tA, xui_rect_t tB)
{
	return tA.fX == tB.fX && tA.fY == tB.fY &&
	       tA.fW == tB.fW && tA.fH == tB.fH;
}

static int __xuiToggleDescValid(const xui_toggle_desc_t* pDesc)
{
	return (pDesc == NULL) ||
		(pDesc->iSize >= sizeof(*pDesc) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fTrackWidth) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fTrackHeight) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fThumbSize) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fGap) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fInnerTextPadding) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fInnerTextGap));
}

static int __xuiToggleTextRequired(const char* sText, int* pRequired)
{
	size_t iLength;

	if ( pRequired == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sText == NULL ) {
		sText = "";
	}
	iLength = strlen(sText);
	if ( iLength >= (size_t)INT_MAX ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pRequired = (int)iLength + 1;
	return XUI_OK;
}

static int __xuiToggleTextSet(xui_toggle_data_t* pData, const char* sText)
{
	int iRequired;
	int iRet;

	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiToggleTextRequired(sText, &iRequired);
	if ( iRet != XUI_OK ) return iRet;
	if ( sText == NULL ) sText = "";
	iRet = xuiInternalTextBufferReserve(&pData->sText,
		&pData->iTextCapacity, iRequired);
	if ( iRet != XUI_OK ) return iRet;
	memmove(pData->sText, sText, (size_t)iRequired);
	return XUI_OK;
}

static int __xuiToggleTextInBuffer(const char* sText, const char* sBuffer, int iCapacity)
{
	uintptr_t iTextAddress;
	uintptr_t iBufferAddress;

	if ( sText == NULL || sBuffer == NULL || iCapacity <= 0 ) return 0;
	iTextAddress = (uintptr_t)(const void*)sText;
	iBufferAddress = (uintptr_t)(const void*)sBuffer;
	return iTextAddress >= iBufferAddress &&
		iTextAddress - iBufferAddress < (uintptr_t)iCapacity;
}

static int __xuiToggleInnerTextSet(xui_widget pWidget, xui_toggle_data_t* pData,
	const char* sUncheckedText, const char* sCheckedText)
{
	char* sUncheckedCopy;
	char* sCheckedCopy;
	int iUncheckedRequired;
	int iCheckedRequired;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sUncheckedText == NULL ) sUncheckedText = "";
	if ( sCheckedText == NULL ) sCheckedText = "";
	iRet = __xuiToggleTextRequired(sUncheckedText, &iUncheckedRequired);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiToggleTextRequired(sCheckedText, &iCheckedRequired);
	if ( iRet != XUI_OK ) return iRet;
	sUncheckedCopy = NULL;
	sCheckedCopy = NULL;
	if ( __xuiToggleTextInBuffer(sUncheckedText, pData->sCheckedText,
	     pData->iCheckedTextCapacity) ) {
		sUncheckedCopy = (char*)xrtMalloc((size_t)iUncheckedRequired);
		if ( sUncheckedCopy == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		memcpy(sUncheckedCopy, sUncheckedText, (size_t)iUncheckedRequired);
		sUncheckedText = sUncheckedCopy;
	}
	if ( __xuiToggleTextInBuffer(sCheckedText, pData->sUncheckedText,
	     pData->iUncheckedTextCapacity) ) {
		sCheckedCopy = (char*)xrtMalloc((size_t)iCheckedRequired);
		if ( sCheckedCopy == NULL ) {
			iRet = XUI_ERROR_OUT_OF_MEMORY;
			goto cleanup;
		}
		memcpy(sCheckedCopy, sCheckedText, (size_t)iCheckedRequired);
		sCheckedText = sCheckedCopy;
	}
	iRet = xuiInternalTextBufferReserve(&pData->sUncheckedText,
		&pData->iUncheckedTextCapacity, iUncheckedRequired);
	if ( iRet == XUI_OK ) {
		iRet = xuiInternalTextBufferReserve(&pData->sCheckedText,
			&pData->iCheckedTextCapacity, iCheckedRequired);
	}
	if ( iRet == XUI_OK && pWidget != NULL ) {
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT |
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( iRet == XUI_OK ) {
		memmove(pData->sUncheckedText, sUncheckedText, (size_t)iUncheckedRequired);
		memmove(pData->sCheckedText, sCheckedText, (size_t)iCheckedRequired);
	}
cleanup:
	if ( sUncheckedCopy != NULL ) xrtFree(sUncheckedCopy);
	if ( sCheckedCopy != NULL ) xrtFree(sCheckedCopy);
	return iRet;
}

static xui_toggle_data_t* __xuiToggleGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return NULL;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "toggle");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_toggle_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiToggleDataAlive(xui_widget pWidget, const xui_toggle_data_t* pData)
{
	return (pData != NULL) && (__xuiToggleGetData(pWidget) == pData);
}

static int __xuiToggleStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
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

static int __xuiToggleStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) &&
	     __xuiToggleNonNegativeFloatValid(tProperty.tValue.fFloat) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static int __xuiToggleStyleInt(xui_widget pWidget, const char* sName, int* pValue)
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

static xui_font __xuiToggleStyleFont(xui_widget pWidget, xui_font pBaseFont)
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

static void __xuiToggleResolve(xui_widget pWidget, xui_toggle_data_t* pData, xui_toggle_data_t* pResolved)
{
	int iTextFlags;

	*pResolved = *pData;
	pResolved->pFont = (pData->pFont != NULL) ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
	pResolved->iTextFlags = pData->iTextFlags | XUI_TEXT_CLIP;
	pResolved->fTrackWidth = (pData->fTrackWidth > 0.0f) ? pData->fTrackWidth : 38.0f;
	pResolved->fTrackHeight = (pData->fTrackHeight > 0.0f) ? pData->fTrackHeight : 22.0f;
	pResolved->fThumbSize = (pData->fThumbSize > 0.0f) ? pData->fThumbSize : 14.0f;
	pResolved->fGap = (pData->fGap >= 0.0f) ? pData->fGap : 8.0f;
	pResolved->fFocusWidth = (pData->fFocusWidth > 0.0f) ? pData->fFocusWidth : 2.0f;
	pResolved->fInnerTextPadding = (pData->fInnerTextPadding >= 0.0f) ? pData->fInnerTextPadding : 6.0f;
	pResolved->fInnerTextGap = (pData->fInnerTextGap >= 0.0f) ? pData->fInnerTextGap : 2.0f;
	(void)__xuiToggleStyleColor(pWidget, "choice.text.color", &pResolved->iTextColor);
	(void)__xuiToggleStyleColor(pWidget, "text.color", &pResolved->iTextColor);
	(void)__xuiToggleStyleColor(pWidget, "choice.text.disabled_color", &pResolved->iDisabledTextColor);
	(void)__xuiToggleStyleColor(pWidget, "text.disabled_color", &pResolved->iDisabledTextColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.inner_text.unchecked_color", &pResolved->iUncheckedTextColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.inner_text.checked_color", &pResolved->iCheckedTextColor);
	(void)__xuiToggleStyleColor(pWidget, "choice.accent.color", &pResolved->iAccentColor);
	(void)__xuiToggleStyleColor(pWidget, "choice.accent.hover_color", &pResolved->iAccentHoverColor);
	(void)__xuiToggleStyleColor(pWidget, "choice.accent.active_color", &pResolved->iAccentActiveColor);
	(void)__xuiToggleStyleColor(pWidget, "choice.focus.color", &pResolved->iFocusColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.track.color", &pResolved->iTrackColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.track.hover_color", &pResolved->iTrackHoverColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.track.active_color", &pResolved->iTrackActiveColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.track.border_color", &pResolved->iTrackBorderColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.thumb.color", &pResolved->iThumbColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.thumb.border_color", &pResolved->iThumbBorderColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.track.disabled_color", &pResolved->iDisabledTrackColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.track.disabled_border_color", &pResolved->iDisabledTrackBorderColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.thumb.disabled_color", &pResolved->iDisabledThumbColor);
	(void)__xuiToggleStyleColor(pWidget, "toggle.thumb.disabled_border_color", &pResolved->iDisabledThumbBorderColor);
	(void)__xuiToggleStyleFloat(pWidget, "toggle.track.width", &pResolved->fTrackWidth);
	(void)__xuiToggleStyleFloat(pWidget, "toggle.track.height", &pResolved->fTrackHeight);
	(void)__xuiToggleStyleFloat(pWidget, "toggle.thumb.size", &pResolved->fThumbSize);
	(void)__xuiToggleStyleFloat(pWidget, "choice.indicator.gap", &pResolved->fGap);
	(void)__xuiToggleStyleFloat(pWidget, "choice.focus.width", &pResolved->fFocusWidth);
	(void)__xuiToggleStyleFloat(pWidget, "toggle.inner_text.padding", &pResolved->fInnerTextPadding);
	(void)__xuiToggleStyleFloat(pWidget, "toggle.inner_text.gap", &pResolved->fInnerTextGap);
	iTextFlags = (int)pResolved->iTextFlags;
	if ( __xuiToggleStyleInt(pWidget, "text.flags", &iTextFlags) ) {
		pResolved->iTextFlags = (uint32_t)iTextFlags | XUI_TEXT_CLIP;
	}
	pResolved->pFont = __xuiToggleStyleFont(pWidget, pResolved->pFont);
}

static uint32_t __xuiToggleComputeState(xui_widget pWidget, xui_toggle_data_t* pData)
{
	uint32_t iState;

	iState = xuiWidgetGetInputState(pWidget) & ~XUI_WIDGET_STATE_ACTIVE;
	if ( (pData != NULL) && pData->bChecked ) {
		iState |= XUI_TOGGLE_STATE_CHECKED;
	}
	if ( (pData != NULL) && (pData->iSpacePress > 0 || pData->tPointerPress.tOwner.bActive) ) {
		iState |= XUI_WIDGET_STATE_ACTIVE;
	}
	return iState;
}

static uint32_t __xuiToggleStateId(uint32_t iState)
{
	if ( ((iState & XUI_WIDGET_STATE_DISABLED) != 0) && ((iState & XUI_TOGGLE_STATE_CHECKED) != 0) ) return XUI_WIDGET_STATE_DISABLED | XUI_TOGGLE_STATE_CHECKED;
	if ( (iState & XUI_WIDGET_STATE_DISABLED) != 0 ) return XUI_WIDGET_STATE_DISABLED;
	if ( ((iState & XUI_TOGGLE_STATE_CHECKED) != 0) && ((iState & XUI_WIDGET_STATE_ACTIVE) != 0) ) return XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_ACTIVE;
	if ( ((iState & XUI_TOGGLE_STATE_CHECKED) != 0) && ((iState & XUI_WIDGET_STATE_HOVER) != 0) ) return XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_HOVER;
	if ( ((iState & XUI_TOGGLE_STATE_CHECKED) != 0) && ((iState & XUI_WIDGET_STATE_FOCUS) != 0) ) return XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_FOCUS;
	if ( (iState & XUI_WIDGET_STATE_ACTIVE) != 0 ) return XUI_WIDGET_STATE_ACTIVE;
	if ( (iState & XUI_WIDGET_STATE_HOVER) != 0 ) return XUI_WIDGET_STATE_HOVER;
	if ( (iState & XUI_WIDGET_STATE_FOCUS) != 0 ) return XUI_WIDGET_STATE_FOCUS;
	if ( (iState & XUI_TOGGLE_STATE_CHECKED) != 0 ) return XUI_TOGGLE_STATE_CHECKED;
	return 0;
}

static int __xuiToggleSyncState(xui_widget pWidget, xui_toggle_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiWidgetSetStateId(pWidget, __xuiToggleStateId(__xuiToggleComputeState(pWidget, pData)));
}

static int __xuiToggleStateVisual(uint32_t iStateId)
{
	if ( ((iStateId & XUI_WIDGET_STATE_DISABLED) != 0) && ((iStateId & XUI_TOGGLE_STATE_CHECKED) != 0) ) return XUI_TOGGLE_VISUAL_CHECKED_DISABLED;
	if ( (iStateId & XUI_WIDGET_STATE_DISABLED) != 0 ) return XUI_TOGGLE_VISUAL_DISABLED;
	if ( ((iStateId & XUI_TOGGLE_STATE_CHECKED) != 0) && ((iStateId & XUI_WIDGET_STATE_ACTIVE) != 0) ) return XUI_TOGGLE_VISUAL_CHECKED_ACTIVE;
	if ( ((iStateId & XUI_TOGGLE_STATE_CHECKED) != 0) && ((iStateId & XUI_WIDGET_STATE_HOVER) != 0) ) return XUI_TOGGLE_VISUAL_CHECKED_HOVER;
	if ( ((iStateId & XUI_TOGGLE_STATE_CHECKED) != 0) && ((iStateId & XUI_WIDGET_STATE_FOCUS) != 0) ) return XUI_TOGGLE_VISUAL_CHECKED_FOCUS;
	if ( (iStateId & XUI_WIDGET_STATE_ACTIVE) != 0 ) return XUI_TOGGLE_VISUAL_ACTIVE;
	if ( (iStateId & XUI_WIDGET_STATE_HOVER) != 0 ) return XUI_TOGGLE_VISUAL_HOVER;
	if ( (iStateId & XUI_TOGGLE_STATE_CHECKED) != 0 ) return XUI_TOGGLE_VISUAL_CHECKED;
	if ( (iStateId & XUI_WIDGET_STATE_FOCUS) != 0 ) return XUI_TOGGLE_VISUAL_FOCUS;
	return XUI_TOGGLE_VISUAL_NORMAL;
}

static xui_vec2_t __xuiToggleMeasureText(xui_widget pWidget, xui_font pFont,
	const char* sText, uint32_t iTextFlags)
{
	xui_proxy pProxy;
	xui_vec2_t tSize;

	memset(&tSize, 0, sizeof(tSize));
	if ( (pFont == NULL) || (sText == NULL) || (sText[0] == '\0') ) {
		return tSize;
	}
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( (pProxy != NULL) && (pProxy->textMeasure != NULL) ) {
		(void)xuiInternalXgeTextMeasure(pProxy, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((iTextFlags & XUI_TEXT_RTL) ? XUI_TEXT_SHAPE_RTL : 0)}, &tSize);
	}
	return tSize;
}

static int __xuiToggleHasSurfaceIndicator(const xui_toggle_data_t* pData)
{
	return (pData != NULL) &&
	       ((pData->pCheckedSurface != NULL) || (pData->pUncheckedSurface != NULL) || pData->bUseBuiltinAtlas);
}

static int __xuiToggleHasInnerLabels(const xui_toggle_data_t* pData)
{
	return (pData != NULL) &&
	       (((pData->sUncheckedText != NULL) && (pData->sUncheckedText[0] != '\0')) ||
	        ((pData->sCheckedText != NULL) && (pData->sCheckedText[0] != '\0')));
}

static int __xuiToggleHasInnerText(const xui_toggle_data_t* pData)
{
	return !__xuiToggleHasSurfaceIndicator(pData) && __xuiToggleHasInnerLabels(pData);
}

static uint32_t __xuiToggleIndicatorDirty(const xui_toggle_data_t* pData, int bSurfaceIndicator)
{
	uint32_t iDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	if ( bSurfaceIndicator != __xuiToggleHasSurfaceIndicator(pData) &&
	     __xuiToggleHasInnerLabels(pData) ) iDirty |= XUI_WIDGET_DIRTY_LAYOUT;
	return iDirty;
}

static xui_vec2_t __xuiToggleMeasureInnerText(xui_widget pWidget, xui_toggle_data_t* pResolved)
{
	xui_vec2_t tUnchecked;
	xui_vec2_t tChecked;

	memset(&tUnchecked, 0, sizeof(tUnchecked));
	memset(&tChecked, 0, sizeof(tChecked));
	if ( !__xuiToggleHasInnerText(pResolved) ) {
		return tUnchecked;
	}
	tUnchecked = __xuiToggleMeasureText(pWidget, pResolved->pFont,
		pResolved->sUncheckedText, pResolved->iTextFlags);
	tChecked = __xuiToggleMeasureText(pWidget, pResolved->pFont,
		pResolved->sCheckedText, pResolved->iTextFlags);
	if ( tChecked.fX > tUnchecked.fX ) {
		tUnchecked.fX = tChecked.fX;
	}
	if ( tChecked.fY > tUnchecked.fY ) {
		tUnchecked.fY = tChecked.fY;
	}
	return tUnchecked;
}

static float __xuiToggleEffectiveTrackWidth(const xui_toggle_data_t* pResolved,
	xui_vec2_t tInnerSize, float fTrackW, float fThumb)
{
	float fMinW;

	if ( __xuiToggleHasInnerText(pResolved) ) {
		if ( fTrackW < 54.0f ) {
			fTrackW = 54.0f;
		}
		fMinW = fThumb + tInnerSize.fX + pResolved->fInnerTextPadding * 2.0f + pResolved->fInnerTextGap;
		if ( fTrackW < fMinW ) {
			fTrackW = fMinW;
		}
	}
	return fTrackW;
}

static float __xuiToggleThumbForTrackHeight(float fThumb, float fTrackH)
{
	float fLimit = fTrackH - 4.0f;
	if ( fLimit < 1.0f ) fLimit = 1.0f;
	if ( fThumb < 1.0f ) return 1.0f;
	return (fThumb < fLimit) ? fThumb : fLimit;
}

static void __xuiToggleLayoutContent(xui_widget pWidget,
	xui_toggle_geometry_t* pGeometry, xui_toggle_data_t* pResolved, int bChecked)
{
	xui_rect_t tContent;
	xui_vec2_t tInnerSize;
	float fTrackW;
	float fTrackH;
	float fThumb;
	float fInset;
	float fMaxInset;
	float fMaxThumb;
	float fThumbX;
	float fTrackX;
	float fTrackY;
	float fInnerX;
	float fInnerW;
	float fInnerStart;
	float fInnerEnd;
	float fInnerAvailable;
	float fInnerGap;
	float fInnerPadding;
	float fAvailable;
	float fGap;
	int bRtl;
	int bThumbTrailing;

	tContent = xuiWidgetGetContentRect(pWidget);
	if ( tContent.fW < 0.0f ) tContent.fW = 0.0f;
	if ( tContent.fH < 0.0f ) tContent.fH = 0.0f;
	fTrackW = pResolved->fTrackWidth;
	fTrackH = pResolved->fTrackHeight;
	if ( fTrackW < 2.0f ) fTrackW = 2.0f;
	if ( fTrackH < 2.0f ) fTrackH = 2.0f;
	if ( fTrackW > tContent.fW ) fTrackW = tContent.fW;
	if ( fTrackH > tContent.fH ) fTrackH = tContent.fH;
	fThumb = __xuiToggleThumbForTrackHeight(pResolved->fThumbSize, fTrackH);
	if ( __xuiToggleHasInnerText(pResolved) ) {
		/* Reserve only the thumb that fits, and measure only if there is room to grow. */
		fTrackW = __xuiToggleEffectiveTrackWidth(pResolved, (xui_vec2_t){0}, fTrackW, fThumb);
		if ( fTrackW < tContent.fW ) {
			tInnerSize = __xuiToggleMeasureInnerText(pWidget, pResolved);
			fTrackW = __xuiToggleEffectiveTrackWidth(pResolved, tInnerSize, fTrackW, fThumb);
		}
	}
	if ( fTrackW > tContent.fW ) fTrackW = tContent.fW;
	fMaxThumb = fTrackH;
	if ( fMaxThumb > fTrackW ) fMaxThumb = fTrackW;
	if ( fThumb > fMaxThumb ) fThumb = fMaxThumb;
	fInset = (fTrackH - fThumb) * 0.5f;
	if ( fInset < 1.0f ) fInset = 1.0f;
	fMaxInset = (fTrackW - fThumb) * 0.5f;
	if ( fMaxInset < 0.0f ) fMaxInset = 0.0f;
	if ( fInset > fMaxInset ) fInset = fMaxInset;
	/* Keep dependent positions in float until each final rectangle is emitted. */
	bRtl = ((pResolved->iTextFlags & XUI_TEXT_RTL) != 0);
	fTrackX = bRtl ? (tContent.fX + tContent.fW - fTrackW) : tContent.fX;
	fTrackY = tContent.fY + (tContent.fH - fTrackH) * 0.5f;
	if ( bRtl ) {
		fThumbX = bChecked ? (fTrackX + fInset) :
			(fTrackX + fTrackW - fInset - fThumb);
	} else {
		fThumbX = bChecked ? (fTrackX + fTrackW - fInset - fThumb) :
			(fTrackX + fInset);
	}
	bThumbTrailing = bRtl ? !bChecked : bChecked;
	pGeometry->tTrackRect = xuiInternalRectFromFloatNearest(fTrackX, fTrackY, fTrackW, fTrackH);
	pGeometry->tThumbRect = xuiInternalRectFromFloatNearest(fThumbX,
		fTrackY + (fTrackH - fThumb) * 0.5f, fThumb, fThumb);
	memset(&pGeometry->tInnerTextRect, 0, sizeof(pGeometry->tInnerTextRect));
	if ( __xuiToggleHasInnerText(pResolved) ) {
		if ( bThumbTrailing ) {
			fInnerStart = fTrackX;
			fInnerEnd = fThumbX;
		} else {
			fInnerStart = fThumbX + fThumb;
			fInnerEnd = fTrackX + fTrackW;
		}
		fInnerAvailable = fInnerEnd - fInnerStart;
		if ( fInnerAvailable < 0.0f ) fInnerAvailable = 0.0f;
		fInnerPadding = (pResolved->fInnerTextPadding < fInnerAvailable) ?
			pResolved->fInnerTextPadding : fInnerAvailable;
		fInnerAvailable -= fInnerPadding;
		fInnerGap = (pResolved->fInnerTextGap < fInnerAvailable) ?
			pResolved->fInnerTextGap : fInnerAvailable;
		if ( bThumbTrailing ) {
			fInnerX = fInnerStart + fInnerPadding;
			fInnerW = fInnerEnd - fInnerGap - fInnerX;
		} else {
			fInnerX = fInnerStart + fInnerGap;
			fInnerW = fInnerEnd - fInnerPadding - fInnerX;
		}
		pGeometry->tInnerTextRect = xuiInternalRectFromFloatNearest(fInnerX, fTrackY, fInnerW, fTrackH);
	}
	fAvailable = tContent.fW - fTrackW;
	if ( fAvailable < 0.0f ) fAvailable = 0.0f;
	fGap = (pResolved->fGap < fAvailable) ? pResolved->fGap : fAvailable;
	if ( bRtl ) {
		pGeometry->tTextRect = xuiInternalRectFromFloatNearest(tContent.fX, tContent.fY,
			fAvailable - fGap, tContent.fH);
	} else {
		pGeometry->tTextRect = xuiInternalRectFromFloatNearest(fTrackX + fTrackW + fGap,
			tContent.fY, fAvailable - fGap, tContent.fH);
	}
}

static void __xuiToggleRefreshCurrentGeometry(xui_widget pWidget,
	xui_toggle_data_t* pData)
{
	xui_toggle_data_t tResolved;
	xui_toggle_geometry_t tGeometry;

	if ( (pWidget == NULL) || (pData == NULL) ) return;
	__xuiToggleResolve(pWidget, pData, &tResolved);
	__xuiToggleLayoutContent(pWidget, &tGeometry, &tResolved, pData->bChecked);
	pData->tGeometry = tGeometry;
}

static int __xuiToggleContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_toggle_data_t* pData;
	xui_toggle_data_t tResolved;
	xui_vec2_t tTextSize;
	xui_vec2_t tInnerSize;
	float fTrackH;
	float fThumb;
	float fMinW;
	float fMinH;
	int bHasText;

	(void)pUser;
	if ( (pWidget == NULL) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiToggleResolve(pWidget, pData, &tResolved);
	fTrackH = tResolved.fTrackHeight;
	if ( fTrackH < 2.0f ) {
		fTrackH = 2.0f;
	}
	fThumb = __xuiToggleThumbForTrackHeight(tResolved.fThumbSize, fTrackH);
	bHasText = pData->sText != NULL && pData->sText[0] != '\0';
	fMinW = __xuiToggleEffectiveTrackWidth(&tResolved, (xui_vec2_t){0},
		tResolved.fTrackWidth, fThumb) + (bHasText ? tResolved.fGap : 0.0f);
	fMinH = (fTrackH < 24.0f) ? 24.0f : fTrackH;
	if ( tConstraint.fX >= 0.0f && tConstraint.fX <= fMinW &&
	     tConstraint.fY >= 0.0f && tConstraint.fY <= fMinH &&
	     tConstraint.fX < XUI_LAYOUT_UNBOUNDED && tConstraint.fY < XUI_LAYOUT_UNBOUNDED ) {
		*pSize = tConstraint;
		return XUI_OK;
	}
	if ( bHasText ) {
		tTextSize = __xuiToggleMeasureText(pWidget, tResolved.pFont,
			pData->sText, tResolved.iTextFlags);
	}
	tInnerSize = __xuiToggleMeasureInnerText(pWidget, &tResolved);
	pSize->fX = __xuiToggleEffectiveTrackWidth(&tResolved, tInnerSize,
		tResolved.fTrackWidth, fThumb);
	pSize->fY = fMinH;
	if ( __xuiToggleHasInnerText(&tResolved) && (tInnerSize.fY > pSize->fY) ) {
		pSize->fY = tInnerSize.fY;
	}
	if ( bHasText ) {
		pSize->fX += tResolved.fGap + tTextSize.fX;
		if ( tTextSize.fY > pSize->fY ) {
			pSize->fY = tTextSize.fY;
		}
	}
	if ( (tConstraint.fX >= 0.0f) && (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) && (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static xui_toggle_visual_t __xuiToggleVisual(xui_toggle_data_t* pResolved, int iVisual)
{
	xui_toggle_visual_t tVisual;

	memset(&tVisual, 0, sizeof(tVisual));
	tVisual.iTrackColor = pResolved->iTrackColor;
	tVisual.iTrackBorderColor = pResolved->iTrackBorderColor;
	tVisual.iThumbColor = pResolved->iThumbColor;
	tVisual.iThumbBorderColor = pResolved->iThumbBorderColor;
	tVisual.iTextColor = pResolved->iTextColor;
	tVisual.fTrackBorderWidth = 1.0f;
	tVisual.fThumbBorderWidth = 1.0f;
	switch ( iVisual ) {
	case XUI_TOGGLE_VISUAL_HOVER:
		tVisual.iTrackColor = pResolved->iTrackHoverColor;
		break;
	case XUI_TOGGLE_VISUAL_ACTIVE:
		tVisual.iTrackColor = pResolved->iTrackActiveColor;
		break;
	case XUI_TOGGLE_VISUAL_CHECKED:
	case XUI_TOGGLE_VISUAL_CHECKED_FOCUS:
		tVisual.iTrackColor = pResolved->iAccentColor;
		tVisual.iTrackBorderColor = pResolved->iAccentColor;
		break;
	case XUI_TOGGLE_VISUAL_CHECKED_HOVER:
		tVisual.iTrackColor = pResolved->iAccentHoverColor;
		tVisual.iTrackBorderColor = pResolved->iAccentHoverColor;
		break;
	case XUI_TOGGLE_VISUAL_CHECKED_ACTIVE:
		tVisual.iTrackColor = pResolved->iAccentActiveColor;
		tVisual.iTrackBorderColor = pResolved->iAccentActiveColor;
		break;
	case XUI_TOGGLE_VISUAL_DISABLED:
	case XUI_TOGGLE_VISUAL_CHECKED_DISABLED:
		tVisual.iTrackColor = pResolved->iDisabledTrackColor;
		tVisual.iTrackBorderColor = pResolved->iDisabledTrackBorderColor;
		tVisual.iThumbColor = pResolved->iDisabledThumbColor;
		tVisual.iThumbBorderColor = pResolved->iDisabledThumbBorderColor;
		tVisual.iTextColor = pResolved->iDisabledTextColor;
		break;
	default:
		break;
	}
	return tVisual;
}

static int __xuiToggleDrawSurfaceIndicator(xui_widget pWidget,
	xui_draw_context pDraw, xui_toggle_data_t* pResolved, int bChecked,
	xui_rect_t tDst)
{
	xui_proxy pProxy;
	xui_surface pSurface;
	xui_rect_t tSrc;
	int iRet;

	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	pSurface = bChecked ? pResolved->pCheckedSurface : pResolved->pUncheckedSurface;
	tSrc = bChecked ? pResolved->tCheckedSrc : pResolved->tUncheckedSrc;
	if ( pSurface == NULL && pResolved->bUseBuiltinAtlas ) {
		iRet = xuiBuiltinAssetGetAtlas(xuiWidgetGetContext(pWidget), &pSurface);
		if ( iRet == XUI_OK ) {
			iRet = xuiBuiltinAssetGetRect(bChecked ? "toggle_checked" : "toggle_unchecked", &tSrc);
		}
		if ( iRet != XUI_OK ) {
			pSurface = NULL;
		}
	}
	if ( pSurface == NULL ) {
		return XUI_ERROR_FILE_NOT_FOUND;
	}
	return xuiInternalDrawSurface(pProxy, pDraw, pSurface, tSrc, tDst, XUI_COLOR_WHITE, 0);
}

static int __xuiToggleDrawDefaultIndicator(xui_widget pWidget,
	xui_draw_context pDraw, const xui_toggle_geometry_t* pGeometry,
	xui_toggle_data_t* pResolved, int iVisual, int bChecked)
{
	xui_toggle_visual_t tVisual;
	xui_proxy pProxy;
	xui_rect_t tTrack;
	xui_rect_t tThumb;
	const char* sInnerText;
	uint32_t iInnerColor;
	int iRet;

	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	tTrack = pGeometry->tTrackRect;
	tThumb = pGeometry->tThumbRect;
	tVisual = __xuiToggleVisual(pResolved, iVisual);
	float fTrackRadius = xuiInternalBoxRadius(tTrack, pResolved->fTrackRadius);
	iRet = xuiInternalDrawBox(pProxy, pDraw, tTrack, fTrackRadius, tVisual.iTrackColor,
		tVisual.fTrackBorderWidth, tVisual.iTrackBorderColor);
	if ( (iRet == XUI_OK) && __xuiToggleHasInnerText(pResolved) &&
	     (pGeometry->tInnerTextRect.fW > 0.0f) && (pResolved->pFont != NULL) ) {
		sInnerText = bChecked ? pResolved->sCheckedText : pResolved->sUncheckedText;
		if ( (sInnerText != NULL) && (sInnerText[0] != '\0') ) {
			iInnerColor = bChecked ? pResolved->iCheckedTextColor : pResolved->iUncheckedTextColor;
			if ( (iVisual == XUI_TOGGLE_VISUAL_DISABLED) || (iVisual == XUI_TOGGLE_VISUAL_CHECKED_DISABLED) ) {
				iInnerColor = pResolved->iDisabledTextColor;
			}
			if ( __xuiToggleColorAlpha(iInnerColor) != 0 ) {
				iRet = xuiInternalDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pResolved->pFont, .sText=sInnerText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((pResolved->iTextFlags & XUI_TEXT_RTL) ? XUI_TEXT_SHAPE_RTL : 0)}, pGeometry->tInnerTextRect, iInnerColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP | (pResolved->iTextFlags & XUI_TEXT_RTL));
			}
		}
	}
	if ( iRet == XUI_OK ) {
		/* Concentric inner corners, even when the track grows to fit its label. */
		float fThumbRadius = pResolved->fTrackRadius;
		if ( fThumbRadius > 0.0f ) {
			float fInset = (tTrack.fH - tThumb.fH) * 0.5f;
			fThumbRadius = fTrackRadius > fInset ? fTrackRadius - fInset : 0.0f;
		}
		iRet = xuiInternalDrawBox(pProxy, pDraw, tThumb, fThumbRadius, tVisual.iThumbColor,
			tVisual.fThumbBorderWidth, tVisual.iThumbBorderColor);
	}
	return iRet;
}

static int __xuiToggleDrawIndicator(xui_widget pWidget,
	xui_draw_context pDraw, const xui_toggle_geometry_t* pGeometry,
	xui_toggle_data_t* pResolved, int iVisual, int bChecked)
{
	int iRet;

	if ( (pResolved->pCheckedSurface != NULL) || (pResolved->pUncheckedSurface != NULL) ||
	     pResolved->bUseBuiltinAtlas ) {
		iRet = __xuiToggleDrawSurfaceIndicator(pWidget, pDraw, pResolved,
			bChecked, pGeometry->tTrackRect);
		if ( iRet == XUI_OK ) {
			pResolved->fTrackRadius = 0.0f;
			return XUI_OK;
		}
	}
	pResolved->fTrackRadius = xuiInternalStyleRadius(pWidget, "toggle.track.radius", pResolved->fTrackRadius);
	return __xuiToggleDrawDefaultIndicator(pWidget, pDraw, pGeometry,
		pResolved, iVisual, bChecked);
}

static int __xuiToggleCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_toggle_data_t* pData;
	xui_toggle_data_t tResolved;
	xui_toggle_geometry_t tGeometry;
	xui_toggle_visual_t tVisual;
	xui_proxy pProxy;
	uint32_t iRenderState;
	int iVisual;
	int bChecked;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	__xuiToggleResolve(pWidget, pData, &tResolved);
	iRenderState = __xuiToggleStateId(iStateId);
	iVisual = __xuiToggleStateVisual(iRenderState);
	bChecked = ((iRenderState & XUI_TOGGLE_STATE_CHECKED) != 0);
	__xuiToggleLayoutContent(pWidget, &tGeometry, &tResolved, bChecked);
	if ( iRenderState == __xuiToggleStateId(__xuiToggleComputeState(pWidget, pData)) ) {
		pData->tGeometry = tGeometry;
	}
	iRet = __xuiToggleDrawIndicator(pWidget, pDraw, &tGeometry, &tResolved,
		iVisual, bChecked);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( ((iRenderState & XUI_WIDGET_STATE_FOCUS) != 0) && ((iRenderState & XUI_WIDGET_STATE_DISABLED) == 0) &&
	     (tResolved.fFocusWidth > 0.0f) && (tGeometry.tTrackRect.fW > 0.0f) &&
	     (tGeometry.tTrackRect.fH > 0.0f) && (__xuiToggleColorAlpha(tResolved.iFocusColor) != 0) ) {
		float fRadius = xuiInternalBoxRadius(tGeometry.tTrackRect, tResolved.fTrackRadius);
		iRet = xuiInternalDrawBox(pProxy, pDraw, xuiInternalInsetRect(tGeometry.tTrackRect, -2.0f),
			fRadius > 0.0f ? fRadius + 2.0f : 0.0f, 0, tResolved.fFocusWidth, tResolved.iFocusColor);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	tVisual = __xuiToggleVisual(&tResolved, iVisual);
	if ( (tResolved.pFont != NULL) && (pData->sText != NULL) && (pData->sText[0] != '\0') && (tGeometry.tTextRect.fW > 0.0f) && (__xuiToggleColorAlpha(tVisual.iTextColor) != 0) ) {
		iRet = xuiInternalDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=tResolved.pFont, .sText=pData->sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((tResolved.iTextFlags | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tGeometry.tTextRect, tVisual.iTextColor, tResolved.iTextFlags | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
	}
	return iRet;
}

static void __xuiToggleNotify(xui_widget pWidget, xui_toggle_data_t* pData)
{
	xui_toggle_change_proc onChange;
	void* pUser;
	int bChecked;

	pData->iChangeCount++;
	onChange = pData->onChange;
	pUser = pData->pChangeUser;
	bChecked = pData->bChecked;
	if ( onChange != NULL ) __xuiToggleInvokeOwnedChange(pWidget,pData,onChange,pUser,bChecked);
}

static int __xuiToggleSetCheckedInternal(xui_widget pWidget, xui_toggle_data_t* pData, int bChecked, int bNotify)
{
	int bOldChecked;
	int iRet;

	bChecked = (bChecked != 0);
	if ( pData->bChecked == bChecked ) {
		return XUI_OK;
	}
	bOldChecked = pData->bChecked;
	pData->bChecked = bChecked;
	iRet = __xuiToggleSyncState(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->bChecked = bOldChecked;
		(void)__xuiToggleSyncState(pWidget, pData);
		return iRet;
	}
	__xuiToggleRefreshCurrentGeometry(pWidget, pData);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	if ( bNotify ) {
		__xuiToggleNotify(pWidget, pData);
		if ( !__xuiToggleDataAlive(pWidget, pData) ) return XUI_OK;
	}
	return XUI_OK;
}

static void __xuiToggleDefaultAction(xui_widget pWidget, void* pUser)
{
	xui_toggle_data_t* pData;

	(void)pUser;
	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL || !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		return;
	}
	(void)__xuiToggleSetCheckedInternal(pWidget, pData, !pData->bChecked, 1);
}

static int __xuiToggleEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_toggle_data_t* pData;
	xui_context pContext;
	int bLeftButton;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		pData->iSpacePress = 0;
		iRet = xuiInternalPointerPressCancel(pContext, pWidget, &pData->tPointerPress);
		if ( iRet != XUI_OK ) return iRet;
		return __xuiToggleSyncState(pWidget, pData);
	}
	bLeftButton = (pEvent->iButton == 0) || (pEvent->iButton == XUI_POINTER_BUTTON_LEFT);
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_LEAVE:
	case XUI_EVENT_POINTER_MOVE:
	case XUI_EVENT_FOCUS:
		return __xuiToggleSyncState(pWidget, pData);
	case XUI_EVENT_BLUR:
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		pData->iSpacePress = 0;
		return __xuiToggleSyncState(pWidget, pData);
	case XUI_EVENT_POINTER_DOWN:
		if ( (pEvent->pTarget == pWidget) && bLeftButton ) {
			if ( pData->tPointerPress.tOwner.bActive ) {
				return xuiInternalPointerPressMatches(&pData->tPointerPress, pEvent) ?
					XUI_EVENT_DISPATCH_STOP : XUI_OK;
			}
			iRet = xuiInternalPointerPressBegin(pContext, pWidget, pEvent,
				&pData->tPointerPress);
			if ( iRet == XUI_OK ) iRet = __xuiToggleSyncState(pWidget, pData);
			if ( iRet != XUI_OK ) {
				(void)xuiInternalPointerPressCancel(pContext, pWidget, &pData->tPointerPress);
				return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_UP:
		if ( (pEvent->pTarget == pWidget) && bLeftButton &&
		     xuiInternalPointerPressMatches(&pData->tPointerPress, pEvent) ) {
			iRet = xuiInternalPointerPressEnd(pContext, pWidget, pEvent,
				&pData->tPointerPress);
			if ( iRet == XUI_OK && __xuiToggleDataAlive(pWidget, pData) ) {
				iRet = __xuiToggleSyncState(pWidget, pData);
			}
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( !xuiInternalPointerPressCaptureLost(&pData->tPointerPress, pEvent) ) return XUI_OK;
		return __xuiToggleSyncState(pWidget, pData);
	case XUI_EVENT_POINTER_CLICK:
		if ( (pEvent->pTarget == pWidget) && bLeftButton ) {
			if ( !xuiInternalPointerPressAcceptClick(&pData->tPointerPress, pEvent) ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
			iRet = __xuiToggleSetCheckedInternal(pWidget, pData, !pData->bChecked, 1);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_KEY_DOWN:
		if ( (pEvent->pTarget == pWidget) && pEvent->iKey == XUI_KEY_SPACE ) {
			if ( pData->iSpacePress != 0 || (pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) )
				return XUI_EVENT_DISPATCH_STOP;
			pData->iSpacePress = 1;
			iRet = __xuiToggleSyncState(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( (pEvent->pTarget == pWidget) && pEvent->iKey == XUI_KEY_ESCAPE &&
		     pData->iSpacePress > 0 ) {
			pData->iSpacePress = -1;
			return __xuiToggleSyncState(pWidget, pData);
		}
		break;
	case XUI_EVENT_KEY_UP:
		if ( (pEvent->pTarget == pWidget) && pEvent->iKey == XUI_KEY_SPACE ) {
			int bActivate = (pData->iSpacePress > 0);
			pData->iSpacePress = 0;
			if ( bActivate ) {
				iRet = __xuiToggleSyncState(pWidget, pData);
				if ( iRet == XUI_OK ) iRet = __xuiToggleSetCheckedInternal(pWidget, pData, !pData->bChecked, 1);
				if ( iRet != XUI_OK ) return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static void __xuiToggleDefaultLayout(xui_layout_t* pLayout)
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
	pLayout->tPadding = (xui_thickness_t){4.0f, 3.0f, 4.0f, 3.0f};
}

static void __xuiToggleDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiToggleInitCacheStates(xui_widget pWidget)
{
	static const uint32_t arrState[XUI_TOGGLE_VISUAL_COUNT] = {
		0,
		XUI_WIDGET_STATE_HOVER,
		XUI_WIDGET_STATE_ACTIVE,
		XUI_WIDGET_STATE_FOCUS,
		XUI_WIDGET_STATE_DISABLED,
		XUI_TOGGLE_STATE_CHECKED,
		XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_HOVER,
		XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_ACTIVE,
		XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_FOCUS,
		XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_DISABLED
	};
	int i;
	int iRet;

	iRet = xuiWidgetSetCacheStateCount(pWidget, XUI_TOGGLE_VISUAL_COUNT);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < XUI_TOGGLE_VISUAL_COUNT; i++ ) {
		iRet = xuiWidgetSetCacheStateId(pWidget, i, 0x73000000u + (uint32_t)i);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 0; i < XUI_TOGGLE_VISUAL_COUNT; i++ ) {
		iRet = xuiWidgetSetCacheStateId(pWidget, i, arrState[i]);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiToggleInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetDefaultAction(pWidget, __xuiToggleDefaultAction, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_ENTER, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CLICK, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiToggleEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_UP, __xuiToggleEvent, NULL);
	return iRet;
}

static int __xuiToggleInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_toggle_data_t* pData;
	const xui_toggle_desc_t* pDesc;
	xui_thickness_t tPadding;
	int iRet;

	(void)pUser;
	pData = (xui_toggle_data_t*)pTypeData;
	pDesc = (const xui_toggle_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiToggleDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
	pData->iTextColor = (pDesc != NULL && pDesc->iTextColor != 0) ? pDesc->iTextColor : XUI_COLOR_RGBA(31, 41, 55, 255);
	pData->iDisabledTextColor = (pDesc != NULL && pDesc->iDisabledTextColor != 0) ? pDesc->iDisabledTextColor : XUI_COLOR_RGBA(156, 163, 175, 255);
	pData->iUncheckedTextColor = (pDesc != NULL && pDesc->iUncheckedTextColor != 0) ? pDesc->iUncheckedTextColor : XUI_COLOR_RGBA(112, 126, 140, 255);
	pData->iCheckedTextColor = (pDesc != NULL && pDesc->iCheckedTextColor != 0) ? pDesc->iCheckedTextColor : XUI_COLOR_WHITE;
	pData->iTextFlags = ((pDesc != NULL && pDesc->iTextFlags != 0) ? pDesc->iTextFlags : (XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE)) | XUI_TEXT_CLIP;
	pData->iAccentColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	pData->iAccentHoverColor = XUI_COLOR_RGBA(64, 146, 255, 255);
	pData->iAccentActiveColor = XUI_COLOR_RGBA(31, 111, 214, 255);
	pData->iTrackColor = XUI_COLOR_RGBA(215, 225, 237, 255);
	pData->iTrackHoverColor = XUI_COLOR_RGBA(204, 218, 233, 255);
	pData->iTrackActiveColor = XUI_COLOR_RGBA(190, 207, 226, 255);
	pData->iTrackBorderColor = XUI_COLOR_RGBA(185, 199, 216, 255);
	pData->iThumbColor = XUI_COLOR_WHITE;
	pData->iThumbBorderColor = XUI_COLOR_RGBA(186, 199, 214, 255);
	pData->iFocusColor = XUI_COLOR_RGBA(47, 128, 237, 160);
	pData->iDisabledTrackColor = XUI_COLOR_RGBA(232, 237, 244, 255);
	pData->iDisabledTrackBorderColor = XUI_COLOR_RGBA(214, 221, 230, 255);
	pData->iDisabledThumbColor = XUI_COLOR_RGBA(247, 249, 252, 255);
	pData->iDisabledThumbBorderColor = XUI_COLOR_RGBA(205, 214, 225, 255);
	pData->fTrackRadius = XUI_RADIUS_CAPSULE;
	pData->fTrackWidth = (pDesc != NULL && pDesc->fTrackWidth > 0.0f) ? pDesc->fTrackWidth : 38.0f;
	pData->fTrackHeight = (pDesc != NULL && pDesc->fTrackHeight > 0.0f) ? pDesc->fTrackHeight : 22.0f;
	pData->fThumbSize = (pDesc != NULL && pDesc->fThumbSize > 0.0f) ? pDesc->fThumbSize : 14.0f;
	pData->fGap = (pDesc != NULL && pDesc->fGap > 0.0f) ? pDesc->fGap : 8.0f;
	pData->fFocusWidth = 2.0f;
	pData->fInnerTextPadding = (pDesc != NULL && pDesc->fInnerTextPadding > 0.0f) ? pDesc->fInnerTextPadding : 6.0f;
	pData->fInnerTextGap = (pDesc != NULL && pDesc->fInnerTextGap > 0.0f) ? pDesc->fInnerTextGap : 2.0f;
	pData->bChecked = (pDesc != NULL) ? (pDesc->bChecked != 0) : 0;
	pData->bUseBuiltinAtlas = (pDesc != NULL) ? (pDesc->bUseBuiltinAtlas != 0) : 0;
	iRet = __xuiToggleTextSet(pData, (pDesc != NULL) ? pDesc->sText : "");
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiToggleInnerTextSet(NULL, pData,
		(pDesc != NULL) ? pDesc->sUncheckedText : "",
		(pDesc != NULL) ? pDesc->sCheckedText : "");
	if ( iRet != XUI_OK ) goto failed;
	tPadding = (xui_thickness_t){4.0f, 3.0f, 4.0f, 3.0f};
	iRet = xuiWidgetSetPadding(pWidget, tPadding);
	if ( iRet != XUI_OK ) goto failed;
	iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet != XUI_OK ) goto failed;
	iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiToggleInitCacheStates(pWidget);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiToggleInitEvents(pWidget);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiToggleSyncState(pWidget, pData);
	if ( iRet == XUI_OK ) return XUI_OK;

failed:
	/* Only successful stages enter the generic destroy chain. Release all
	 * partial text buffers here; base cache/events and Font admission stay
	 * with the existing Widget construction transaction. */
	xrtFree(pData->sText);
	xrtFree(pData->sUncheckedText);
	xrtFree(pData->sCheckedText);
	pData->sText = pData->sUncheckedText = pData->sCheckedText = NULL;
	pData->iTextCapacity = pData->iUncheckedTextCapacity = pData->iCheckedTextCapacity = 0;
	return iRet;
}

static void __xuiToggleDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_toggle_data_t* pData;

	(void)pUser;
	pData = (xui_toggle_data_t*)pTypeData;
	if ( pData == NULL ) return;
	(void)xuiInternalPointerPressCancel(xuiWidgetGetContext(pWidget), pWidget,
		&pData->tPointerPress);
	if ( pData->sText != NULL ) {
		xrtFree(pData->sText);
	}
	if ( pData->sUncheckedText != NULL ) {
		xrtFree(pData->sUncheckedText);
	}
	if ( pData->sCheckedText != NULL ) {
		xrtFree(pData->sCheckedText);
	}
	memset(pData, 0, sizeof(*pData));
}

static void __xuiToggleRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static void __xuiToggleRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.track.radius", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "choice.text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiToggleRegisterStyleProperty(pContext, pType, "choice.text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiToggleRegisterStyleProperty(pContext, pType, "choice.indicator.gap", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.inner_text.unchecked_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.inner_text.checked_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.inner_text.padding", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.inner_text.gap", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "choice.accent.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiToggleRegisterStyleProperty(pContext, pType, "choice.accent.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiToggleRegisterStyleProperty(pContext, pType, "choice.accent.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiToggleRegisterStyleProperty(pContext, pType, "choice.focus.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiToggleRegisterStyleProperty(pContext, pType, "choice.focus.width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.track.width", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.track.height", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.thumb.size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.track.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.track.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.track.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.track.border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.thumb.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.thumb.border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.track.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.track.disabled_border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.thumb.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "toggle.thumb.disabled_border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToggleRegisterStyleProperty(pContext, pType, "text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiToggleRegisterStyleProperty(pContext, pType, "text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiToggleRegisterStyleProperty(pContext, pType, "text.flags", XUI_STYLE_VALUE_INT, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiToggleRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
}

static int __xuiTogglePreparePaint(xui_widget pWidget)
{
	xui_toggle_data_t* pData;
	xui_proxy pProxy;
	int bChanged;

	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	bChanged = xuiInternalSurfaceDependencySync(pProxy, pData->pUncheckedSurface,
		pData->arrSurfaceDependencies, 0);
	bChanged |= xuiInternalSurfaceDependencySync(pProxy, pData->pCheckedSurface,
		pData->arrSurfaceDependencies, 1);
	return bChanged ? xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : XUI_OK;
}

static int __xuiToggleAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( (pData == NULL) || (pNode == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_SWITCH;
	pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
		xuiWidgetGetAccessibleName(pWidget) : pData->sText;
	pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
	pNode->sValue = pData->bChecked ? "true" : "false";
	if ( pData->bChecked ) pNode->iState |= XUI_ACCESSIBLE_STATE_CHECKED;
	pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE);
	return XUI_OK;
}

static const xui_internal_accessibility_adapter_t g_xuiToggleAccessible = {.getNode = __xuiToggleAccessibleNode, .performAction = NULL};

XUI_API xui_widget_type xuiToggleGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "toggle");
	if ( pType != NULL ) {
		__xuiToggleRegisterStyleProperties(pContext, pType);
		pType->onPreparePaint = __xuiTogglePreparePaint;
		pType->pAccessibleAdapter = &g_xuiToggleAccessible;
	return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "toggle";
	tDesc.pParent = xuiWidgetGetBaseType();
	/* External image generations can change while this subtree is clean. */
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY |
		XUI_WIDGET_TYPE_PREPARE_FRAME_DEPENDENT;
	tDesc.iTypeDataSize = sizeof(xui_toggle_data_t);
	tDesc.onInit = __xuiToggleInit;
	tDesc.onDestroy = __xuiToggleDestroy;
	tDesc.onContentMeasure = __xuiToggleContentMeasure;
	tDesc.onCacheRender = __xuiToggleCacheRender;
	__xuiToggleDefaultLayout(&tDesc.tLayout);
	__xuiToggleDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiToggleRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiTogglePreparePaint;
	pType->bCachedInputStates = true;
	pType->pAccessibleAdapter = &g_xuiToggleAccessible;
	    static const size_t fontOffsets[]={offsetof(xui_toggle_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;

	    static const size_t surfaceOffsets[]={offsetof(xui_toggle_data_t,pUncheckedSurface),offsetof(xui_toggle_data_t,pCheckedSurface)};
    pType->pSurfaceOffsets=surfaceOffsets;pType->iSurfaceSlotCount=sizeof(surfaceOffsets)/sizeof(surfaceOffsets[0]);
    return pType;
}

XUI_API int xuiToggleCreate(xui_context pContext, xui_widget* ppWidget, const xui_toggle_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiToggleDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiToggleGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiToggleSetChangeOwned(xui_widget pWidget,xui_toggle_change_proc onChange,void* pUser,const xui_callback_owner_t* pOwner)
{
    xui_toggle_data_t* pData=__xuiToggleGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_update_t update={0};
    int result=xuiInternalCallbackUpdateBegin(pWidget,&pData->onChange,onChange!=NULL,pUser,pOwner,&update);
    if(result!=XUI_OK)return result;
    pData->onChange=onChange;pData->pChangeUser=pUser;
    xuiInternalCallbackUpdatePublish(&update);
    return xuiInternalCallbackUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiToggleSetChange(xui_widget pWidget, xui_toggle_change_proc onChange, void* pUser)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onChange))return xuiToggleSetChangeOwned(pWidget,onChange,pUser,NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiToggleSetText(xui_widget pWidget, const char* sText)
{
	xui_toggle_data_t* pData;
	int iRequired;
	int iRet;

	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sText == NULL ) sText = "";
	if ( pData->sText != NULL && strcmp(pData->sText, sText) == 0 ) return XUI_OK;
	iRet = __xuiToggleTextRequired(sText, &iRequired);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalTextBufferReserve(&pData->sText,
		&pData->iTextCapacity, iRequired);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	memmove(pData->sText, sText, (size_t)iRequired);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API const char* xuiToggleGetText(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL && pData->sText != NULL) ? pData->sText : "";
}

XUI_API int xuiToggleSetInnerText(xui_widget pWidget, const char* sUncheckedText, const char* sCheckedText)
{
	xui_toggle_data_t* pData;

	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sUncheckedText == NULL ) sUncheckedText = "";
	if ( sCheckedText == NULL ) sCheckedText = "";
	if ( pData->sUncheckedText != NULL && pData->sCheckedText != NULL &&
	     strcmp(pData->sUncheckedText, sUncheckedText) == 0 &&
	     strcmp(pData->sCheckedText, sCheckedText) == 0 ) return XUI_OK;
	return __xuiToggleInnerTextSet(pWidget, pData, sUncheckedText, sCheckedText);
}

XUI_API const char* xuiToggleGetUncheckedText(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL && pData->sUncheckedText != NULL) ? pData->sUncheckedText : "";
}

XUI_API const char* xuiToggleGetCheckedText(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL && pData->sCheckedText != NULL) ? pData->sCheckedText : "";
}

XUI_API int xuiToggleSetInnerTextColor(xui_widget pWidget, uint32_t iUncheckedColor, uint32_t iCheckedColor)
{
	xui_toggle_data_t* pData;
	int iRet;

	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iUncheckedTextColor == iUncheckedColor &&
	     pData->iCheckedTextColor == iCheckedColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iUncheckedTextColor = iUncheckedColor;
	pData->iCheckedTextColor = iCheckedColor;
	return XUI_OK;
}

XUI_API int xuiToggleGetInnerTextColor(xui_widget pWidget, uint32_t* pUncheckedColor, uint32_t* pCheckedColor)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pUncheckedColor != NULL ) *pUncheckedColor = pData->iUncheckedTextColor;
	if ( pCheckedColor != NULL ) *pCheckedColor = pData->iCheckedTextColor;
	return XUI_OK;
}

XUI_API int xuiToggleSetInnerTextMetrics(xui_widget pWidget, float fPadding, float fGap)
{
	xui_toggle_data_t* pData;
	int iRet;

	pData = __xuiToggleGetData(pWidget);
	if ( (pData == NULL) || !__xuiToggleNonNegativeFloatValid(fPadding) ||
	     !__xuiToggleNonNegativeFloatValid(fGap) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fInnerTextPadding == fPadding && pData->fInnerTextGap == fGap ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fInnerTextPadding = fPadding;
	pData->fInnerTextGap = fGap;
	return XUI_OK;
}

XUI_API int xuiToggleGetInnerTextMetrics(xui_widget pWidget, float* pPadding, float* pGap)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pPadding != NULL ) *pPadding = pData->fInnerTextPadding;
	if ( pGap != NULL ) *pGap = pData->fInnerTextGap;
	return XUI_OK;
}

XUI_API int xuiToggleSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_OK);
}

XUI_API xui_font xuiToggleGetFont(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return NULL;
	return pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

XUI_API int xuiToggleSetTextFlags(xui_widget pWidget, uint32_t iTextFlags)
{
	xui_toggle_data_t* pData;
	uint32_t iDirtyFlags;
	int iRet;

	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iTextFlags |= XUI_TEXT_CLIP;
	if ( pData->iTextFlags == iTextFlags ) return XUI_OK;
	iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	if ( ((pData->iTextFlags ^ iTextFlags) & XUI_TEXT_RTL) != 0 ) {
		iDirtyFlags |= XUI_WIDGET_DIRTY_LAYOUT;
	}
	iRet = xuiWidgetInvalidate(pWidget, iDirtyFlags);
	if ( iRet != XUI_OK ) return iRet;
	pData->iTextFlags = iTextFlags;
	return XUI_OK;
}

XUI_API uint32_t xuiToggleGetTextFlags(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->iTextFlags : 0;
}

XUI_API int xuiToggleSetChecked(xui_widget pWidget, int bChecked)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiToggleSetCheckedInternal(pWidget, pData, bChecked, 0);
}

XUI_API int xuiToggleGetChecked(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->bChecked : 0;
}

XUI_API int xuiToggleSetTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iTextColor == iColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iTextColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiToggleGetTextColor(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->iTextColor : 0;
}

XUI_API int xuiToggleSetDisabledTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iDisabledTextColor == iColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iDisabledTextColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiToggleGetDisabledTextColor(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->iDisabledTextColor : 0;
}

XUI_API int xuiToggleSetTrackRadius(xui_widget pWidget, float fRadius)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return xuiInternalSetRadius(pWidget, pData ? &pData->fTrackRadius : NULL, fRadius);
}

XUI_API float xuiToggleGetTrackRadius(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return pData ? pData->fTrackRadius : 0.0f;
}

XUI_API int xuiToggleSetTrackSize(xui_widget pWidget, float fWidth, float fHeight)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiToggleNonNegativeFloatValid(fWidth) ||
	     !__xuiToggleNonNegativeFloatValid(fHeight) ||
	     (fWidth <= 0.0f) || (fHeight <= 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fTrackWidth == fWidth && pData->fTrackHeight == fHeight ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fTrackWidth = fWidth;
	pData->fTrackHeight = fHeight;
	return XUI_OK;
}

XUI_API float xuiToggleGetTrackWidth(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->fTrackWidth : 0.0f;
}

XUI_API float xuiToggleGetTrackHeight(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->fTrackHeight : 0.0f;
}

XUI_API int xuiToggleSetThumbSize(xui_widget pWidget, float fSize)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiToggleNonNegativeFloatValid(fSize) ||
	     (fSize <= 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fThumbSize == fSize ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fThumbSize = fSize;
	return XUI_OK;
}

XUI_API float xuiToggleGetThumbSize(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->fThumbSize : 0.0f;
}

XUI_API int xuiToggleSetGap(xui_widget pWidget, float fGap)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiToggleNonNegativeFloatValid(fGap) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fGap == fGap ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fGap = fGap;
	return XUI_OK;
}

XUI_API float xuiToggleGetGap(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->fGap : 0.0f;
}

XUI_API int xuiToggleSetColors(xui_widget pWidget, uint32_t iAccent, uint32_t iTrack, uint32_t iHoverTrack, uint32_t iFocus)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iAccentColor == iAccent && pData->iAccentHoverColor == iAccent &&
	     pData->iAccentActiveColor == iAccent && pData->iTrackColor == iTrack &&
	     pData->iTrackHoverColor == iHoverTrack && pData->iFocusColor == iFocus ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iAccentColor = iAccent;
	pData->iAccentHoverColor = iAccent;
	pData->iAccentActiveColor = iAccent;
	pData->iTrackColor = iTrack;
	pData->iTrackHoverColor = iHoverTrack;
	pData->iFocusColor = iFocus;
	return XUI_OK;
}

XUI_API int xuiToggleGetColors(xui_widget pWidget, uint32_t* pAccent, uint32_t* pTrack, uint32_t* pHoverTrack, uint32_t* pFocus)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pAccent != NULL ) *pAccent = pData->iAccentColor;
	if ( pTrack != NULL ) *pTrack = pData->iTrackColor;
	if ( pHoverTrack != NULL ) *pHoverTrack = pData->iTrackHoverColor;
	if ( pFocus != NULL ) *pFocus = pData->iFocusColor;
	return XUI_OK;
}

XUI_API int xuiToggleSetIndicatorSurface(xui_widget pWidget, xui_surface pUncheckedSurface, xui_rect_t tUncheckedSrc, xui_surface pCheckedSurface, xui_rect_t tCheckedSrc)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL || !__xuiToggleSourceRectValid(tUncheckedSrc) ||
	     !__xuiToggleSourceRectValid(tCheckedSrc) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pUncheckedSurface == pUncheckedSurface && pData->pCheckedSurface == pCheckedSurface &&
	     __xuiToggleRectEqual(pData->tUncheckedSrc, tUncheckedSrc) &&
	     __xuiToggleRectEqual(pData->tCheckedSrc, tCheckedSrc) ) return XUI_OK;
    xui_surface_slot_update_t surfaces[2];memset(surfaces,0,sizeof(surfaces));
    xui_surface* slots[]={&pData->pUncheckedSurface,&pData->pCheckedSurface};
    xui_surface values[]={pUncheckedSurface,pCheckedSurface};
    iRet=xuiInternalSurfaceSlotsPrepare(pWidget,2,slots,values,surfaces);
    if(iRet!=XUI_OK)return iRet;
	iRet = xuiWidgetInvalidate(pWidget, __xuiToggleIndicatorDirty(pData,
		pUncheckedSurface != NULL || pCheckedSurface != NULL || pData->bUseBuiltinAtlas));
	if ( iRet != XUI_OK ) return xuiInternalSurfaceSlotsEnd(surfaces,2,false,iRet);
    iRet=xuiInternalSurfaceSlotsPublish(surfaces,2);
    if(iRet!=XUI_OK)return xuiInternalSurfaceSlotsEnd(surfaces,2,false,iRet);

	pData->tUncheckedSrc = tUncheckedSrc;

	pData->tCheckedSrc = tCheckedSrc;
	return xuiInternalSurfaceSlotsEnd(surfaces,2,true,XUI_OK);
}

XUI_API int xuiToggleGetIndicatorSurface(xui_widget pWidget, xui_surface* ppUncheckedSurface, xui_rect_t* pUncheckedSrc, xui_surface* ppCheckedSurface, xui_rect_t* pCheckedSrc)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( ppUncheckedSurface != NULL ) *ppUncheckedSurface = pData->pUncheckedSurface;
	if ( pUncheckedSrc != NULL ) *pUncheckedSrc = pData->tUncheckedSrc;
	if ( ppCheckedSurface != NULL ) *ppCheckedSurface = pData->pCheckedSurface;
	if ( pCheckedSrc != NULL ) *pCheckedSrc = pData->tCheckedSrc;
	return XUI_OK;
}

XUI_API int xuiToggleUseBuiltinAtlas(xui_widget pWidget, int bEnable)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bEnable = (bEnable != 0);
	if ( pData->bUseBuiltinAtlas == bEnable ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, __xuiToggleIndicatorDirty(pData,
		pData->pUncheckedSurface != NULL || pData->pCheckedSurface != NULL || bEnable));
	if ( iRet != XUI_OK ) return iRet;
	pData->bUseBuiltinAtlas = bEnable;
	return XUI_OK;
}

XUI_API int xuiToggleGetUseBuiltinAtlas(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->bUseBuiltinAtlas : 0;
}

XUI_API xui_rect_t xuiToggleGetTrackRect(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->tGeometry.tTrackRect :
		(xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API xui_rect_t xuiToggleGetThumbRect(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->tGeometry.tThumbRect :
		(xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API xui_rect_t xuiToggleGetTextRect(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->tGeometry.tTextRect :
		(xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API xui_rect_t xuiToggleGetInnerTextRect(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->tGeometry.tInnerTextRect :
		(xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API uint32_t xuiToggleGetState(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? __xuiToggleComputeState(pWidget, pData) : 0;
}

#endif
