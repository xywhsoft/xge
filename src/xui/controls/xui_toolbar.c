#include "xui_config.h"
#if XUI_ENABLE_TOOLBAR
#include "xui_internal.h"
#include "xui_native_accessibility_internal.h"
#include "xui_pointer_press_internal.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#define XUI_TOOLBAR_ITEM_STATE_MASK (XUI_TOOLBAR_ITEM_ENABLED | XUI_TOOLBAR_ITEM_CHECKED)
#define XUI_TOOLBAR_ACCESSIBLE_OVERFLOW_ID ((uint64_t)XUI_TOOLBAR_ITEM_CAPACITY + 2u)
#define XUI_TOOLBAR_TARGET_OVERFLOW XUI_TOOLBAR_ITEM_CAPACITY
#define XUI_TOOLBAR_TARGET_KEEP (-2)

typedef struct xui_toolbar_data_t {
	xui_toolbar_item_t arrItems[XUI_TOOLBAR_ITEM_CAPACITY];
	char* arrOwnedTexts[XUI_TOOLBAR_ITEM_CAPACITY];
	char* arrOwnedTooltips[XUI_TOOLBAR_ITEM_CAPACITY];
	xui_toolbar_metrics_t tMetrics;
	xui_toolbar_colors_t tColors;
	xui_toolbar_select_proc onSelect;
	void* pSelectUser;
	xui_toolbar_context_proc onContext;
	void* pContextUser;
	xui_toolbar_overflow_proc onOverflow;
	void* pOverflowUser;
	xui_font pFont;
	int iItemCount;
	uint64_t iItemsGeneration;
	int iHover;
	int iKeyboardTarget;
	int iActive;
	int bOverflowEnabled;
	int bOverflowFocused; /* Hover/press visual; keyboard focus uses iKeyboardTarget. */
	int bOverflowActive;
	int iPressedOverflowFirst;
	int iPressedOverflowCount;
	int iOverflowFirst;
	int iOverflowCount;
	xui_rect_t tOverflowRect;
#if XUI_ENABLE_POPUP
	xui_widget pOverflowPopup;
	xui_lifetime_link_t tOverflowPopupLife;
	uint64_t iOverflowActivation;
	uint64_t iPopupItemsGeneration;
	int iPopupChangeCount;
	int iPopupFirst;
	int iPopupCount;
#endif
	xui_pointer_owner_t tPointerOwner;
	int iSelectCount;
	int iOverflowSelectCount;
	int iChangeCount;
	xui_surface_dependency_t arrIconDependencies[XUI_TOOLBAR_ITEM_CAPACITY];
} xui_toolbar_data_t;

/* Typed native snapshot, retained through the callback's physical return.
 * Scalar arguments and caller-owned hit snapshots precede reentrant Hold. */
static int __xuiOwnedInvoke_xuiToolbarSetContextMenu(xui_widget widget,xui_toolbar_data_t* data,xui_toolbar_context_proc selected,void* user,int iIndex,int iValue,float fX,float fY)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings)return selected(widget,iIndex,iValue,fX,fY,user);
    xui_callback_snapshot_t snapshot={0};
    int status=xuiInternalCallbackSnapshotBeginReported(widget,&data->onContext,&user,&snapshot);
    if(status!=XUI_OK)return status;
    int value=selected(widget,iIndex,iValue,fX,fY,user);
    status=value<0 ? value:XUI_OK;
    xerror* first=status!=XUI_OK ? xrtTakeError():NULL;
    int ended=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);
    return ended!=XUI_OK ? ended:value;
}


typedef struct xui_toolbar_resolved_t {
	xui_toolbar_metrics_t tMetrics;
	xui_toolbar_colors_t tColors;
	uint32_t iActiveTextColor;
	uint32_t iActiveIconColor;
	uint32_t iSeparatorHighlightColor;
	xui_font pFont;
} xui_toolbar_resolved_t;

static xui_toolbar_data_t* __xuiToolbarGetData(xui_widget pWidget);
static int __xuiToolbarMetricsValid(const xui_toolbar_metrics_t* pMetrics);
static int __xuiToolbarColorsValid(const xui_toolbar_colors_t* pColors);
static int __xuiToolbarKeyboardTarget(xui_toolbar_data_t* pData);
static uint64_t __xuiToolbarAccessibleFirstItemId(const xui_toolbar_data_t* pData);

static void __xuiToolbarMarkChanged(xui_toolbar_data_t* pData)
{
	if ( pData != NULL && pData->iChangeCount < INT_MAX ) pData->iChangeCount++;
}

static void __xuiToolbarIncrementCount(int* pCount)
{
	if ( pCount != NULL && *pCount < INT_MAX ) (*pCount)++;
}

static int __xuiToolbarCancelPress(xui_widget pWidget, xui_toolbar_data_t* pData)
{
	xui_context pContext;
	int bChanged;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	bChanged = (pData->iActive >= 0) || pData->bOverflowActive ||
		pData->tPointerOwner.bActive;
	pData->iActive = -1;
	pData->bOverflowActive = 0;
	iRet = xuiInternalPointerOwnerCancel(pContext, pWidget, &pData->tPointerOwner);
	if ( iRet != XUI_OK ) return iRet;
	if ( __xuiToolbarGetData(pWidget) != pData || xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
	return bChanged ? xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : XUI_OK;
}

static char* __xuiToolbarCopyString(const char* sText)
{
	return sText != NULL && sText[0] != '\0' ? xrtStrDup(sText) : NULL;
}

static void __xuiToolbarReleaseStrings(xui_toolbar_data_t* pData)
{
	int i;
	for ( i = 0; i < XUI_TOOLBAR_ITEM_CAPACITY; i++ ) {
		xrtFree(pData->arrOwnedTexts[i]);
		pData->arrOwnedTexts[i] = NULL;
		xrtFree(pData->arrOwnedTooltips[i]);
		pData->arrOwnedTooltips[i] = NULL;
	}
}

static void __xuiToolbarFreeCopiedItems(char** arrTexts, char** arrTooltips, int iCount)
{
	int i;

	for ( i = 0; i < iCount; i++ ) {
		xrtFree(arrTexts[i]);
		xrtFree(arrTooltips[i]);
		arrTexts[i] = NULL;
		arrTooltips[i] = NULL;
	}
}

static int __xuiToolbarAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static uint32_t __xuiToolbarColorAlpha(uint32_t iColor, uint32_t iAlpha)
{
	if ( (iColor & 0xffu) == 0u ) return iColor;
	if ( iAlpha > 255u ) iAlpha = 255u;
	return (iColor & 0xffffff00u) | (iAlpha & 0xffu);
}

static float __xuiToolbarMax(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static int __xuiToolbarOrientationValid(int iOrientation)
{
	return (iOrientation == XUI_ORIENTATION_HORIZONTAL) ||
	       (iOrientation == XUI_ORIENTATION_VERTICAL);
}

static int __xuiToolbarItemTypeValid(int iType)
{
	return (iType == XUI_TOOLBAR_ITEM_BUTTON) ||
	       (iType == XUI_TOOLBAR_ITEM_TOGGLE) ||
	       (iType == XUI_TOOLBAR_ITEM_SEPARATOR);
}

static int __xuiToolbarRectNonnegative(xui_rect_t tRect)
{
	return tRect.fW >= 0 && tRect.fH >= 0;
}

static int __xuiToolbarItemValid(const xui_toolbar_item_t* pItem)
{
	if ( pItem == NULL || !__xuiToolbarItemTypeValid(pItem->iType) ||
	     (pItem->iState & ~XUI_TOOLBAR_ITEM_STATE_MASK) != 0u || pItem->iGroup < 0 ||
	     !__xuiToolbarRectNonnegative(pItem->tIconSrc) ) {
		return 0;
	}
	return 1;
}

static const char* __xuiToolbarStringValue(const char* sText)
{
	return sText != NULL ? sText : "";
}

static int __xuiToolbarRectEqual(xui_rect_t tA, xui_rect_t tB)
{
	return tA.fX == tB.fX && tA.fY == tB.fY && tA.fW == tB.fW && tA.fH == tB.fH;
}

static int __xuiToolbarItemEqual(const xui_toolbar_item_t* pA, const xui_toolbar_item_t* pB)
{
	uint32_t iStateB = pB->iType == XUI_TOOLBAR_ITEM_SEPARATOR ? 0u : pB->iState;

	return strcmp(__xuiToolbarStringValue(pA->sText), __xuiToolbarStringValue(pB->sText)) == 0 &&
	       strcmp(__xuiToolbarStringValue(pA->sTooltip), __xuiToolbarStringValue(pB->sTooltip)) == 0 &&
	       pA->iType == pB->iType && pA->iState == iStateB && pA->iValue == pB->iValue &&
	       pA->iGroup == pB->iGroup && pA->pIcon == pB->pIcon &&
	       __xuiToolbarRectEqual(pA->tIconSrc, pB->tIconSrc) && pA->pUser == pB->pUser;
}

static int __xuiToolbarMetricsEqual(const xui_toolbar_metrics_t* pA, const xui_toolbar_metrics_t* pB)
{
	return pA->iOrientation == pB->iOrientation && pA->fItemWidth == pB->fItemWidth &&
	       pA->fItemHeight == pB->fItemHeight && pA->fSeparatorSize == pB->fSeparatorSize &&
	       pA->fGroupGap == pB->fGroupGap && pA->fPaddingX == pB->fPaddingX &&
	       pA->fPaddingY == pB->fPaddingY && pA->fOverflowSize == pB->fOverflowSize &&
	       pA->fBorderWidth == pB->fBorderWidth && pA->fIconSize == pB->fIconSize &&
	       pA->fIconGap == pB->fIconGap;
}

static int __xuiToolbarColorsEqual(const xui_toolbar_colors_t* pA, const xui_toolbar_colors_t* pB)
{
	return pA->iBackgroundColor == pB->iBackgroundColor && pA->iBorderColor == pB->iBorderColor &&
	       pA->iItemColor == pB->iItemColor && pA->iHoverColor == pB->iHoverColor &&
	       pA->iActiveColor == pB->iActiveColor && pA->iCheckedColor == pB->iCheckedColor &&
	       pA->iFocusColor == pB->iFocusColor && pA->iDisabledColor == pB->iDisabledColor &&
	       pA->iSeparatorColor == pB->iSeparatorColor && pA->iTextColor == pB->iTextColor &&
	       pA->iDisabledTextColor == pB->iDisabledTextColor && pA->iIconColor == pB->iIconColor;
}

static int __xuiToolbarItemInteractive(const xui_toolbar_item_t* pItem)
{
	return (pItem != NULL) &&
	       (pItem->iType != XUI_TOOLBAR_ITEM_SEPARATOR) &&
	       ((pItem->iState & XUI_TOOLBAR_ITEM_ENABLED) != 0);
}

static int __xuiToolbarCanInteract(xui_widget pWidget)
{
	return pWidget != NULL && xuiWidgetGetEffectiveEnabled(pWidget) &&
	       xuiWidgetGetEffectiveVisible(pWidget);
}

static void __xuiToolbarDismissTooltip(xui_widget pWidget)
{
	if ( pWidget == NULL ) return;
	xuiInternalTooltipDetachWidget(xuiWidgetGetContext(pWidget), pWidget);
}

static int __xuiToolbarRectContains(xui_rect_t tRect, float fX, float fY)
{
	return (fX >= tRect.fX) && (fY >= tRect.fY) && (fX < tRect.fX + tRect.fW) && (fY < tRect.fY + tRect.fH);
}

static int __xuiToolbarDescValid(const xui_toolbar_desc_t* pDesc)
{
	int i;

	if ( pDesc == NULL ) return 1;
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) return 0;
	if ( (pDesc->iItemCount < 0) || (pDesc->iItemCount > XUI_TOOLBAR_ITEM_CAPACITY) ) return 0;
	if ( (pDesc->iItemCount > 0) && (pDesc->pItems == NULL) ) return 0;
	if ( pDesc->bHasMetrics && !__xuiToolbarMetricsValid(&pDesc->tMetrics) ) return 0;
	if ( pDesc->bHasColors && !__xuiToolbarColorsValid(&pDesc->tColors) ) return 0;
	for ( i = 0; i < pDesc->iItemCount; i++ ) {
		if ( !__xuiToolbarItemValid(&pDesc->pItems[i]) ) return 0;
	}
	return 1;
}

static int __xuiToolbarMetricValid(float fValue)
{
	return isfinite(fValue) && fValue >= 0.0f && fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiToolbarMetricsValid(const xui_toolbar_metrics_t* pMetrics)
{
	double fMaximumAxis;
	double fMaximumCross;
	double fMaximumItem;
	double fPaddingAxis;
	double fPaddingCross;

	if ( pMetrics == NULL ) return 0;
	if ( (pMetrics->iSize != 0) && (pMetrics->iSize < sizeof(*pMetrics)) ) return 0;
	if ( !__xuiToolbarOrientationValid(pMetrics->iOrientation) ) return 0;
	if ( !__xuiToolbarMetricValid(pMetrics->fItemWidth) ||
	     !__xuiToolbarMetricValid(pMetrics->fItemHeight) ||
	     !__xuiToolbarMetricValid(pMetrics->fSeparatorSize) ||
	     !__xuiToolbarMetricValid(pMetrics->fGroupGap) ||
	     !__xuiToolbarMetricValid(pMetrics->fPaddingX) ||
	     !__xuiToolbarMetricValid(pMetrics->fPaddingY) ||
	     !__xuiToolbarMetricValid(pMetrics->fOverflowSize) ||
	     !__xuiToolbarMetricValid(pMetrics->fBorderWidth) ||
	     !__xuiToolbarMetricValid(pMetrics->fIconSize) ||
	     !__xuiToolbarMetricValid(pMetrics->fIconGap) ||
	     (pMetrics->fItemWidth <= 0.0f) ||
	     (pMetrics->fItemHeight <= 0.0f) ||
	     (pMetrics->fSeparatorSize <= 0.0f) ||
	     (pMetrics->fGroupGap < 0.0f) ||
	     (pMetrics->fPaddingX < 0.0f) ||
	     (pMetrics->fPaddingY < 0.0f) ||
	     (pMetrics->fOverflowSize <= 0.0f) ||
	     (pMetrics->fBorderWidth < 0.0f) ||
	     (pMetrics->fIconSize < 0.0f) ||
	     (pMetrics->fIconGap < 0.0f) ) {
		return 0;
	}
	if ( (double)pMetrics->fBorderWidth * 2.0 > (double)XUI_LAYOUT_UNBOUNDED ||
	     (double)pMetrics->fIconSize + (double)pMetrics->fIconGap >
		     (double)XUI_LAYOUT_UNBOUNDED ) return 0;
	if ( pMetrics->iOrientation == XUI_ORIENTATION_VERTICAL ) {
		fMaximumItem = pMetrics->fItemHeight > pMetrics->fSeparatorSize ?
			(double)pMetrics->fItemHeight : (double)pMetrics->fSeparatorSize;
		fPaddingAxis = (double)pMetrics->fPaddingY * 2.0;
		fPaddingCross = (double)pMetrics->fPaddingX * 2.0;
		fMaximumCross = fPaddingCross + (double)pMetrics->fItemWidth;
	} else {
		fMaximumItem = pMetrics->fItemWidth > pMetrics->fSeparatorSize ?
			(double)pMetrics->fItemWidth : (double)pMetrics->fSeparatorSize;
		fPaddingAxis = (double)pMetrics->fPaddingX * 2.0;
		fPaddingCross = (double)pMetrics->fPaddingY * 2.0;
		fMaximumCross = fPaddingCross + (double)pMetrics->fItemHeight;
	}
	fMaximumAxis = fPaddingAxis +
		fMaximumItem * (double)XUI_TOOLBAR_ITEM_CAPACITY +
		(double)pMetrics->fGroupGap * (double)(XUI_TOOLBAR_ITEM_CAPACITY - 1);
	if ( fMaximumAxis > (double)XUI_LAYOUT_UNBOUNDED ||
	     fMaximumCross > (double)XUI_LAYOUT_UNBOUNDED ) return 0;
	return 1;
}

static int __xuiToolbarColorsValid(const xui_toolbar_colors_t* pColors)
{
	if ( pColors == NULL ) return 0;
	return (pColors->iSize == 0) || (pColors->iSize >= sizeof(*pColors));
}

static void __xuiToolbarDefaultMetrics(xui_toolbar_metrics_t* pMetrics)
{
	memset(pMetrics, 0, sizeof(*pMetrics));
	pMetrics->iSize = sizeof(*pMetrics);
	pMetrics->iOrientation = XUI_ORIENTATION_HORIZONTAL;
	pMetrics->fItemWidth = 64.0f;
	pMetrics->fItemHeight = 26.0f;
	pMetrics->fSeparatorSize = 10.0f;
	pMetrics->fGroupGap = 6.0f;
	pMetrics->fPaddingX = 4.0f;
	pMetrics->fPaddingY = 3.0f;
	pMetrics->fOverflowSize = 26.0f;
	pMetrics->fBorderWidth = 1.0f;
	pMetrics->fIconSize = 14.0f;
	pMetrics->fIconGap = 5.0f;
}

static void __xuiToolbarDefaultColors(xui_toolbar_colors_t* pColors)
{
	memset(pColors, 0, sizeof(*pColors));
	pColors->iSize = sizeof(*pColors);
	pColors->iBackgroundColor = XUI_COLOR_RGBA(247, 250, 254, 255);
	pColors->iBorderColor = XUI_COLOR_RGBA(206, 220, 234, 255);
	pColors->iItemColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	pColors->iHoverColor = XUI_COLOR_RGBA(225, 239, 251, 255);
	pColors->iActiveColor = XUI_COLOR_RGBA(47, 128, 214, 255);
	pColors->iCheckedColor = XUI_COLOR_RGBA(207, 231, 250, 255);
	pColors->iFocusColor = XUI_COLOR_RGBA(47, 128, 214, 255);
	pColors->iDisabledColor = XUI_COLOR_RGBA(231, 236, 243, 190);
	pColors->iSeparatorColor = XUI_COLOR_RGBA(185, 202, 220, 255);
	pColors->iTextColor = XUI_COLOR_RGBA(35, 58, 86, 255);
	pColors->iDisabledTextColor = XUI_COLOR_RGBA(142, 152, 166, 210);
	pColors->iIconColor = XUI_COLOR_RGBA(35, 58, 86, 255);
}

static xui_vec2_t __xuiToolbarMeasureText(xui_widget pWidget, xui_font pFont, const char* sText)
{
	xui_vec2_t tSize;
	xui_proxy pProxy;
	size_t iLength;

	tSize.fX = 0.0f;
	tSize.fY = 18.0f;
	if ( (sText == NULL) || (sText[0] == '\0') ) return tSize;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( (pProxy != NULL) && (pProxy->textMeasure != NULL) && (pFont != NULL) &&
	     (pProxy->textMeasure(pProxy, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, &tSize) == XUI_OK) &&
	     isfinite(tSize.fX) && isfinite(tSize.fY) && (tSize.fX >= 0.0f) && (tSize.fY >= 0.0f) &&
	     (tSize.fX <= XUI_LAYOUT_UNBOUNDED) && (tSize.fY <= XUI_LAYOUT_UNBOUNDED) ) {
		return tSize;
	}
	iLength = strlen(sText);
	tSize.fX = iLength > (size_t)(XUI_LAYOUT_UNBOUNDED / 7.0f) ?
		XUI_LAYOUT_UNBOUNDED : (float)iLength * 7.0f;
	tSize.fY = 18.0f;
	return tSize;
}

static int __xuiToolbarStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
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

static int __xuiToolbarStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) &&
	     __xuiToolbarMetricValid(tProperty.tValue.fFloat) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static int __xuiToolbarStyleInt(xui_widget pWidget, const char* sName, int* pValue)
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

static xui_font __xuiToolbarStyleFont(xui_widget pWidget, xui_font pBaseFont)
{
	xui_style_property_t tProperty;
	xui_font pFont;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, "font.name", &tProperty);
	if ( (iRet == XUI_OK) &&
	     (tProperty.tValue.iType == XUI_STYLE_VALUE_STRING) &&
	     (tProperty.tValue.sText != NULL) ) {
		pFont = xuiFindFont(xuiWidgetGetContext(pWidget), tProperty.tValue.sText);
		if ( pFont != NULL ) return pFont;
	}
	return pBaseFont;
}

static void __xuiToolbarResolve(xui_widget pWidget, const xui_toolbar_data_t* pData, xui_toolbar_resolved_t* pOut)
{
	xui_toolbar_metrics_t tMetrics;
	int iValue;

	memset(pOut, 0, sizeof(*pOut));
	tMetrics = pData->tMetrics;
	tMetrics.iSize = sizeof(tMetrics);
	pOut->tColors = pData->tColors;
	pOut->tColors.iSize = sizeof(pOut->tColors);
	pOut->pFont = (pData->pFont != NULL) ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));

	iValue = tMetrics.iOrientation;
	if ( __xuiToolbarStyleInt(pWidget, "toolbar.orientation", &iValue) && __xuiToolbarOrientationValid(iValue) ) {
		tMetrics.iOrientation = iValue;
	}
	(void)__xuiToolbarStyleFloat(pWidget, "toolbar.item.width", &tMetrics.fItemWidth);
	(void)__xuiToolbarStyleFloat(pWidget, "toolbar.item.height", &tMetrics.fItemHeight);
	(void)__xuiToolbarStyleFloat(pWidget, "toolbar.separator.size", &tMetrics.fSeparatorSize);
	(void)__xuiToolbarStyleFloat(pWidget, "toolbar.group_gap", &tMetrics.fGroupGap);
	(void)__xuiToolbarStyleFloat(pWidget, "toolbar.padding.x", &tMetrics.fPaddingX);
	(void)__xuiToolbarStyleFloat(pWidget, "toolbar.padding.y", &tMetrics.fPaddingY);
	(void)__xuiToolbarStyleFloat(pWidget, "toolbar.overflow.size", &tMetrics.fOverflowSize);
	(void)__xuiToolbarStyleFloat(pWidget, "toolbar.border.width", &tMetrics.fBorderWidth);
	(void)__xuiToolbarStyleFloat(pWidget, "toolbar.icon.size", &tMetrics.fIconSize);
	(void)__xuiToolbarStyleFloat(pWidget, "toolbar.icon.gap", &tMetrics.fIconGap);

	(void)__xuiToolbarStyleColor(pWidget, "toolbar.background.color", &pOut->tColors.iBackgroundColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.border.color", &pOut->tColors.iBorderColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.item.color", &pOut->tColors.iItemColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.item.hover_color", &pOut->tColors.iHoverColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.item.active_color", &pOut->tColors.iActiveColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.item.checked_color", &pOut->tColors.iCheckedColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.focus.color", &pOut->tColors.iFocusColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.item.disabled_color", &pOut->tColors.iDisabledColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.separator.color", &pOut->tColors.iSeparatorColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.text.color", &pOut->tColors.iTextColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.text.disabled_color", &pOut->tColors.iDisabledTextColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.icon.color", &pOut->tColors.iIconColor);
	pOut->iActiveTextColor = XUI_COLOR_WHITE;
	pOut->iActiveIconColor = XUI_COLOR_WHITE;
	pOut->iSeparatorHighlightColor = XUI_COLOR_RGBA(255, 255, 255, 112);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.text.active_color", &pOut->iActiveTextColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.icon.active_color", &pOut->iActiveIconColor);
	(void)__xuiToolbarStyleColor(pWidget, "toolbar.separator.highlight_color", &pOut->iSeparatorHighlightColor);

	if ( tMetrics.fItemWidth < 1.0f ) tMetrics.fItemWidth = 1.0f;
	if ( tMetrics.fItemHeight < 1.0f ) tMetrics.fItemHeight = 1.0f;
	if ( tMetrics.fSeparatorSize < 1.0f ) tMetrics.fSeparatorSize = 1.0f;
	if ( tMetrics.fOverflowSize < 1.0f ) tMetrics.fOverflowSize = 1.0f;
	pOut->tMetrics = __xuiToolbarMetricsValid(&tMetrics) ? tMetrics : pData->tMetrics;
	pOut->tMetrics.iSize = sizeof(pOut->tMetrics);
	pOut->pFont = __xuiToolbarStyleFont(pWidget, pOut->pFont);
}

static float __xuiToolbarItemSize(const xui_toolbar_item_t* pItem, const xui_toolbar_resolved_t* pResolved)
{
	if ( (pItem != NULL) && (pItem->iType == XUI_TOOLBAR_ITEM_SEPARATOR) ) {
		return pResolved->tMetrics.fSeparatorSize;
	}
	return (pResolved->tMetrics.iOrientation == XUI_ORIENTATION_VERTICAL) ?
		pResolved->tMetrics.fItemHeight : pResolved->tMetrics.fItemWidth;
}

static double __xuiToolbarItemsAxisSize(const xui_toolbar_data_t* pData, const xui_toolbar_resolved_t* pResolved)
{
	double fAxis;
	int iPrevGroup;
	int i;

	fAxis = 0.0f;
	iPrevGroup = 0;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( (i > 0) &&
		     (pData->arrItems[i].iType != XUI_TOOLBAR_ITEM_SEPARATOR) &&
		     (pData->arrItems[i].iGroup != iPrevGroup) ) {
			fAxis += pResolved->tMetrics.fGroupGap;
		}
		fAxis += (double)__xuiToolbarMax(__xuiToolbarItemSize(&pData->arrItems[i], pResolved), 1.0f);
		if ( pData->arrItems[i].iType != XUI_TOOLBAR_ITEM_SEPARATOR ) {
			iPrevGroup = pData->arrItems[i].iGroup;
		}
	}
	return fAxis;
}

static int __xuiToolbarMeasureItems(xui_widget pWidget, xui_toolbar_data_t* pData, const xui_toolbar_resolved_t* pResolved, xui_vec2_t* pSize)
{
	double fAxis;
	double fCross;
	int bVertical;

	(void)pWidget;
	if ( (pData == NULL) || (pResolved == NULL) || (pSize == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiToolbarMetricsValid(&pResolved->tMetrics) ) return XUI_ERROR_INVALID_ARGUMENT;
	bVertical = pResolved->tMetrics.iOrientation == XUI_ORIENTATION_VERTICAL;
	fAxis = __xuiToolbarItemsAxisSize(pData, pResolved) +
		(double)(bVertical ? pResolved->tMetrics.fPaddingY : pResolved->tMetrics.fPaddingX) * 2.0;
	fCross = (double)(bVertical ? pResolved->tMetrics.fPaddingX : pResolved->tMetrics.fPaddingY) * 2.0 +
		(double)(bVertical ? pResolved->tMetrics.fItemWidth : pResolved->tMetrics.fItemHeight);
	if ( fAxis > (double)XUI_LAYOUT_UNBOUNDED || fCross > (double)XUI_LAYOUT_UNBOUNDED ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( bVertical ) {
		pSize->fX = xuiInternalSnapSize((float)fCross);
		pSize->fY = xuiInternalSnapSize((float)fAxis);
	} else {
		pSize->fX = xuiInternalSnapSize((float)fAxis);
		pSize->fY = xuiInternalSnapSize((float)fCross);
	}
	return XUI_OK;
}

static int __xuiToolbarRectFromDouble(double fX, double fY, double fW, double fH,
	xui_rect_t* pRect)
{
	double fRight;
	double fBottom;
	double fBound = (double)XUI_LAYOUT_UNBOUNDED;

	if ( pRect == NULL || fW < 0.0 || fH < 0.0 ||
	     fX < -fBound || fX > fBound || fY < -fBound || fY > fBound ||
	     fW > fBound || fH > fBound ) return XUI_ERROR_INVALID_ARGUMENT;
	fRight = fX + fW;
	fBottom = fY + fH;
	if ( fRight < -fBound || fRight > fBound ||
	     fBottom < -fBound || fBottom > fBound ) return XUI_ERROR_INVALID_ARGUMENT;
	*pRect = xuiInternalRectFromFloatNearest((float)fX, (float)fY, (float)fW, (float)fH);
	return XUI_OK;
}

static int __xuiToolbarLayoutItems(xui_widget pWidget, xui_toolbar_data_t* pData, const xui_toolbar_resolved_t* pResolved)
{
	xui_rect_t arrRects[XUI_TOOLBAR_ITEM_CAPACITY];
	xui_rect_t tContent;
	xui_rect_t tOverflowRect;
	double fContentRight;
	double fContentBottom;
	double fInnerX;
	double fInnerY;
	double fInnerW;
	double fInnerH;
	double fAxisEnd;
	double fLimit;
	double fCursor;
	double fSize;
	double fVisibleSize;
	double fAxisSize;
	double fOverflowSize;
	double fItemsAxisSize;
	int bVertical;
	int bNeedsOverflow;
	int bSelectionChanged;
	int bFocused;
	int iOldKeyboardTarget;
	int iOverflowFirst;
	int iOverflowCount;
	int iPrevGroup;
	int iRet;
	int i;

	if ( (pWidget == NULL) || (pData == NULL) || (pResolved == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiToolbarMetricsValid(&pResolved->tMetrics) ) return XUI_ERROR_INVALID_ARGUMENT;
	bFocused = xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget;
	iOldKeyboardTarget = bFocused ? __xuiToolbarKeyboardTarget(pData) : -1;
	tContent = xuiInternalSnapRect(xuiWidgetGetContentRect(pWidget));
	if ( tContent.fX < -(int)XUI_LAYOUT_UNBOUNDED || tContent.fX > (int)XUI_LAYOUT_UNBOUNDED ||
	     tContent.fY < -(int)XUI_LAYOUT_UNBOUNDED || tContent.fY > (int)XUI_LAYOUT_UNBOUNDED ||
	     tContent.fW > (int)XUI_LAYOUT_UNBOUNDED || tContent.fH > (int)XUI_LAYOUT_UNBOUNDED ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fContentRight = (double)tContent.fX + (double)tContent.fW;
	fContentBottom = (double)tContent.fY + (double)tContent.fH;
	if ( fContentRight > (double)XUI_LAYOUT_UNBOUNDED ||
	     fContentBottom > (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	fInnerX = (double)tContent.fX + (double)pResolved->tMetrics.fPaddingX;
	fInnerY = (double)tContent.fY + (double)pResolved->tMetrics.fPaddingY;
	if ( fInnerX > fContentRight ) fInnerX = fContentRight;
	if ( fInnerY > fContentBottom ) fInnerY = fContentBottom;
	fInnerW = (double)tContent.fW - (double)pResolved->tMetrics.fPaddingX * 2.0;
	fInnerH = (double)tContent.fH - (double)pResolved->tMetrics.fPaddingY * 2.0;
	if ( fInnerW < 0.0 ) fInnerW = 0.0;
	if ( fInnerH < 0.0 ) fInnerH = 0.0;
	if ( fInnerX + fInnerW > fContentRight ) fInnerW = fContentRight - fInnerX;
	if ( fInnerY + fInnerH > fContentBottom ) fInnerH = fContentBottom - fInnerY;
	memset(arrRects, 0, sizeof(arrRects));
	memset(&tOverflowRect, 0, sizeof(tOverflowRect));
	iOverflowFirst = -1;
	iOverflowCount = 0;
	bVertical = (pResolved->tMetrics.iOrientation == XUI_ORIENTATION_VERTICAL);
	fAxisSize = bVertical ? fInnerH : fInnerW;
	fItemsAxisSize = __xuiToolbarItemsAxisSize(pData, pResolved);
	bNeedsOverflow = pData->bOverflowEnabled && pData->iItemCount > 0 &&
		fItemsAxisSize > fAxisSize;
	fOverflowSize = 0.0;
	if ( bNeedsOverflow ) {
		fOverflowSize = pResolved->tMetrics.fOverflowSize;
		if ( fOverflowSize > fAxisSize ) fOverflowSize = fAxisSize;
	}
	fAxisEnd = bVertical ? (fInnerY + fInnerH) : (fInnerX + fInnerW);
	fLimit = fAxisEnd - fOverflowSize;
	fCursor = bVertical ? fInnerY : fInnerX;
	iPrevGroup = 0;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( (i > 0) &&
		     (pData->arrItems[i].iType != XUI_TOOLBAR_ITEM_SEPARATOR) &&
		     (pData->arrItems[i].iGroup != iPrevGroup) ) {
			fCursor += pResolved->tMetrics.fGroupGap;
		}
		fSize = (double)__xuiToolbarItemSize(&pData->arrItems[i], pResolved);
		if ( fSize < 1.0 ) fSize = 1.0;
		if ( bNeedsOverflow && ((fCursor + fSize) > fLimit) ) {
			iOverflowFirst = i;
			iOverflowCount = pData->iItemCount - i;
			break;
		}
		fVisibleSize = fAxisEnd - fCursor;
		if ( fVisibleSize > fSize ) fVisibleSize = fSize;
		if ( fVisibleSize < 0.0 ) fVisibleSize = 0.0;
		if ( fInnerW > 0.0 && fInnerH > 0.0 ) {
			iRet = bVertical ?
				__xuiToolbarRectFromDouble(fInnerX, fCursor, fInnerW, fVisibleSize, &arrRects[i]) :
				__xuiToolbarRectFromDouble(fCursor, fInnerY, fVisibleSize, fInnerH, &arrRects[i]);
			if ( iRet != XUI_OK ) return iRet;
		}
		fCursor += fSize;
		if ( fCursor > (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( pData->arrItems[i].iType != XUI_TOOLBAR_ITEM_SEPARATOR ) {
			iPrevGroup = pData->arrItems[i].iGroup;
		}
	}
	while ( iOverflowFirst > 0 &&
	        pData->arrItems[iOverflowFirst - 1].iType == XUI_TOOLBAR_ITEM_SEPARATOR ) {
		iOverflowFirst--;
		iOverflowCount++;
		memset(&arrRects[iOverflowFirst], 0, sizeof(arrRects[iOverflowFirst]));
	}
	if ( iOverflowCount > 0 && fOverflowSize > 0.0 && fInnerW > 0.0 && fInnerH > 0.0 ) {
		iRet = bVertical ?
			__xuiToolbarRectFromDouble(fInnerX, fInnerY + fInnerH - fOverflowSize,
				fInnerW, fOverflowSize, &tOverflowRect) :
			__xuiToolbarRectFromDouble(fInnerX + fInnerW - fOverflowSize, fInnerY,
				fOverflowSize, fInnerH, &tOverflowRect);
		if ( iRet != XUI_OK ) return iRet;
	}
	bSelectionChanged = 0;
	if ( pData->iHover >= 0 &&
	     (pData->iHover >= pData->iItemCount || arrRects[pData->iHover].fW <= 0 ||
	      arrRects[pData->iHover].fH <= 0) ) {
		pData->iHover = -1;
		bSelectionChanged = 1;
	}
	if ( (tOverflowRect.fW <= 0 || tOverflowRect.fH <= 0) && pData->bOverflowFocused ) {
		pData->bOverflowFocused = 0;
		bSelectionChanged = 1;
	}
	if ( pData->iKeyboardTarget == XUI_TOOLBAR_TARGET_OVERFLOW ?
	     tOverflowRect.fW <= 0 || tOverflowRect.fH <= 0 :
	     pData->iKeyboardTarget >= 0 &&
	     (pData->iKeyboardTarget >= pData->iItemCount ||
	      arrRects[pData->iKeyboardTarget].fW <= 0 ||
	      arrRects[pData->iKeyboardTarget].fH <= 0) ) {
		pData->iKeyboardTarget = -1;
	}
	for ( i = 0; i < pData->iItemCount; i++ ) pData->arrItems[i].tRect = arrRects[i];
	pData->tOverflowRect = tOverflowRect;
	pData->iOverflowFirst = iOverflowFirst;
	pData->iOverflowCount = iOverflowCount;
	if ( bFocused ? iOldKeyboardTarget != __xuiToolbarKeyboardTarget(pData) : bSelectionChanged ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		if ( bFocused ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	}
	return XUI_OK;
}

static int __xuiToolbarIndexAt(xui_toolbar_data_t* pData, float fX, float fY)
{
	int i;

	if ( pData == NULL ) return -1;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( __xuiToolbarItemInteractive(&pData->arrItems[i]) &&
		     __xuiToolbarRectContains(pData->arrItems[i].tRect, fX, fY) ) {
			return i;
		}
	}
	return -1;
}

static int __xuiToolbarItemVisible(const xui_toolbar_data_t* pData, int iIndex)
{
	return pData != NULL && iIndex >= 0 && iIndex < pData->iItemCount &&
	       pData->arrItems[iIndex].tRect.fW > 0.0f && pData->arrItems[iIndex].tRect.fH > 0.0f;
}

static int __xuiToolbarItemAvailable(const xui_toolbar_data_t* pData, int iIndex)
{
	return __xuiToolbarItemVisible(pData, iIndex) &&
		__xuiToolbarItemInteractive(&pData->arrItems[iIndex]);
}

static int __xuiToolbarOverflowVisible(const xui_toolbar_data_t* pData)
{
	return pData->iOverflowCount > 0 && pData->tOverflowRect.fW > 0 && pData->tOverflowRect.fH > 0;
}

static int __xuiToolbarPressInvalid(const xui_toolbar_data_t* pData)
{
	/* More can stay in place while reflow changes the commands it represents. */
	return pData->tPointerOwner.bActive && (pData->bOverflowActive ?
		!__xuiToolbarOverflowVisible(pData) || pData->iPressedOverflowFirst != pData->iOverflowFirst ||
		pData->iPressedOverflowCount != pData->iOverflowCount :
		!__xuiToolbarItemAvailable(pData, pData->iActive));
}

static int __xuiToolbarFirstVisibleEnabled(xui_toolbar_data_t* pData)
{
	int i;

	if ( pData == NULL ) return -1;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( __xuiToolbarItemAvailable(pData, i) ) return i;
	}
	return -1;
}

static int __xuiToolbarLastVisibleEnabled(xui_toolbar_data_t* pData)
{
	int i;

	if ( pData == NULL ) return -1;
	for ( i = pData->iItemCount - 1; i >= 0; i-- ) {
		if ( __xuiToolbarItemAvailable(pData, i) ) return i;
	}
	return -1;
}

static int __xuiToolbarNextEnabled(xui_toolbar_data_t* pData, int iCurrent, int iStep)
{
	int i;
	int iIndex;

	if ( (pData == NULL) || (pData->iItemCount <= 0) || (iStep == 0) ) return -1;
	iIndex = iCurrent;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		iIndex += iStep;
		if ( iIndex < 0 ) iIndex = pData->iItemCount - 1;
		else if ( iIndex >= pData->iItemCount ) iIndex = 0;
		if ( __xuiToolbarItemAvailable(pData, iIndex) ) return iIndex;
	}
	return -1;
}

static int __xuiToolbarKeyboardTarget(xui_toolbar_data_t* pData)
{
	int iTarget = pData->iKeyboardTarget;
	if ( iTarget == XUI_TOOLBAR_TARGET_OVERFLOW && __xuiToolbarOverflowVisible(pData) ) return iTarget;
	if ( __xuiToolbarItemAvailable(pData, iTarget) ) return iTarget;
	iTarget = __xuiToolbarFirstVisibleEnabled(pData);
	return iTarget < 0 && __xuiToolbarOverflowVisible(pData) ? XUI_TOOLBAR_TARGET_OVERFLOW : iTarget;
}

static int __xuiToolbarInvalidateLocalRect(xui_widget pWidget, xui_rect_t tRect)
{
	xui_rect_t tWidget;
	int64_t iContentW;
	int64_t iContentH;
	int64_t iLeft;
	int64_t iTop;
	int64_t iRight;
	int64_t iBottom;

	if ( pWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( tRect.fW <= 0 || tRect.fH <= 0 ) return XUI_OK;
	tWidget = xuiWidgetGetRect(pWidget);
	iContentW = tWidget.fW > 0 ? (int64_t)tWidget.fW : 0;
	iContentH = tWidget.fH > 0 ? (int64_t)tWidget.fH : 0;
	iLeft = (int64_t)tRect.fX - 2;
	iTop = (int64_t)tRect.fY - 2;
	iRight = (int64_t)tRect.fX + (int64_t)tRect.fW + 2;
	iBottom = (int64_t)tRect.fY + (int64_t)tRect.fH + 2;
	if ( iLeft < 0 ) iLeft = 0;
	if ( iTop < 0 ) iTop = 0;
	if ( iRight > iContentW ) iRight = iContentW;
	if ( iBottom > iContentH ) iBottom = iContentH;
	tRect = (xui_rect_t){
		(int)iLeft,
		(int)iTop,
		(int)(iRight > iLeft ? iRight - iLeft : 0),
		(int)(iBottom > iTop ? iBottom - iTop : 0)
	};
	if ( tRect.fW <= 0 || tRect.fH <= 0 ) return XUI_OK;
	return xuiWidgetInvalidateRect(pWidget, tRect, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiToolbarInvalidateItem(xui_widget pWidget, xui_toolbar_data_t* pData, int iIndex)
{
	if ( (pWidget == NULL) || (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) {
		return XUI_OK;
	}
	return __xuiToolbarInvalidateLocalRect(pWidget, pData->arrItems[iIndex].tRect);
}

static int __xuiToolbarInvalidateOverflow(xui_widget pWidget, xui_toolbar_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiToolbarInvalidateLocalRect(pWidget, pData->tOverflowRect);
}

static int __xuiToolbarInvalidateTarget(xui_widget pWidget, xui_toolbar_data_t* pData, int iTarget)
{
	return iTarget == XUI_TOOLBAR_TARGET_OVERFLOW ? __xuiToolbarInvalidateOverflow(pWidget, pData) :
		__xuiToolbarInvalidateItem(pWidget, pData, iTarget);
}

static int __xuiToolbarSetTargets(xui_widget pWidget, xui_toolbar_data_t* pData, int iHover, int iKeyboard)
{
	int iOldHover = pData->bOverflowFocused ? XUI_TOOLBAR_TARGET_OVERFLOW : pData->iHover;
	int iOldKeyboard = pData->iKeyboardTarget;
	int iOldEffective = -1;
	int iEffective = -1;
	int bFocused;
	int arrDirty[4];
	int iCount = 0;
	int iRet;
	int i;
	int j;

	if ( iHover == XUI_TOOLBAR_TARGET_KEEP ) iHover = iOldHover;
	else if ( !(iHover == XUI_TOOLBAR_TARGET_OVERFLOW ? __xuiToolbarOverflowVisible(pData) :
			__xuiToolbarItemAvailable(pData, iHover)) ) iHover = -1;
	if ( iKeyboard == XUI_TOOLBAR_TARGET_KEEP ) iKeyboard = iOldKeyboard;
	if ( iHover == iOldHover && iKeyboard == iOldKeyboard ) return XUI_OK;
	bFocused = xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget;
	if ( bFocused && iKeyboard != iOldKeyboard ) iOldEffective = __xuiToolbarKeyboardTarget(pData);
	pData->bOverflowFocused = iHover == XUI_TOOLBAR_TARGET_OVERFLOW;
	pData->iHover = pData->bOverflowFocused ? -1 : iHover;
	pData->iKeyboardTarget = iKeyboard;
	if ( bFocused && iKeyboard != iOldKeyboard ) iEffective = __xuiToolbarKeyboardTarget(pData);
	if ( iOldHover != iHover ) {
		arrDirty[iCount++] = iOldHover;
		arrDirty[iCount++] = iHover;
	}
	if ( iOldEffective != iEffective ) {
		arrDirty[iCount++] = iOldEffective;
		arrDirty[iCount++] = iEffective;
	}
	for ( i = 0; i < iCount; ++i ) {
		for ( j = 0; j < i && arrDirty[j] != arrDirty[i]; ++j ) {}
		if ( j < i ) continue;
		iRet = __xuiToolbarInvalidateTarget(pWidget, pData, arrDirty[i]);
		if ( iRet != XUI_OK ) {
			pData->bOverflowFocused = iOldHover == XUI_TOOLBAR_TARGET_OVERFLOW;
			pData->iHover = pData->bOverflowFocused ? -1 : iOldHover;
			pData->iKeyboardTarget = iOldKeyboard;
			return iRet;
		}
	}
	if ( bFocused ? iOldEffective != iEffective : iOldHover != iHover ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		if ( bFocused ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	}
	return XUI_OK;
}

static int __xuiToolbarSetTarget(xui_widget pWidget, xui_toolbar_data_t* pData, int iIndex, int bOverflow)
{
	return __xuiToolbarSetTargets(pWidget, pData, bOverflow ? XUI_TOOLBAR_TARGET_OVERFLOW : iIndex,
		XUI_TOOLBAR_TARGET_KEEP);
}

static int __xuiToolbarSetHover(xui_widget pWidget, xui_toolbar_data_t* pData, int iIndex)
{
	return __xuiToolbarSetTarget(pWidget, pData, iIndex, 0);
}

static int __xuiToolbarNavigate(xui_widget pWidget, xui_toolbar_data_t* pData, int iTarget)
{
	/* Explicit navigation updates the public hover index, but mouse motion cannot move focus. */
	return __xuiToolbarSetTargets(pWidget, pData,
		pData->tPointerOwner.bActive ? XUI_TOOLBAR_TARGET_KEEP : iTarget, iTarget);
}

#if XUI_ENABLE_POPUP
typedef struct {
	xui_widget pPopup;
	int iChangeCount;
} xui_toolbar_popup_snapshot_t;

static int __xuiToolbarOwnsOpenPopup(xui_widget pWidget, xui_widget pPopup)
{
	return pPopup->pOverlayOwner == pWidget && xuiPopupIsOpen(pPopup) &&
		xuiPopupGetOwner(pPopup) == pWidget;
}

static void __xuiToolbarOverflowPopupRetired(void* pUser)
{
	((xui_toolbar_data_t*)pUser)->pOverflowPopup = NULL;
}

static int __xuiToolbarCheckOverflowPopup(xui_widget pWidget, xui_toolbar_data_t* pData, int iEnablementIndex)
{
	xui_widget pPopup = pData->pOverflowPopup;
	int bClose = 0;
	if ( pPopup == NULL ) return XUI_OK;
	/* An enablement edit only invalidates the commands represented by this popup. */
	if ( iEnablementIndex >= 0 && (iEnablementIndex < pData->iPopupFirst ||
	     iEnablementIndex - pData->iPopupFirst >= pData->iPopupCount) ) return XUI_OK;
	/* A closed/reused or reowned popup no longer represents this activation. */
	if ( __xuiToolbarOwnsOpenPopup(pWidget, pPopup) &&
	     xuiPopupGetChangeCount(pPopup) == pData->iPopupChangeCount ) {
		if ( iEnablementIndex < 0 ) {
			xui_toolbar_resolved_t tResolved;
			__xuiToolbarResolve(pWidget, pData, &tResolved);
			int iRet = __xuiToolbarLayoutItems(pWidget, pData, &tResolved);
			if ( iRet != XUI_OK ) return iRet;
			if ( __xuiToolbarOverflowVisible(pData) && pData->iPopupFirst == pData->iOverflowFirst &&
			     pData->iPopupCount == pData->iOverflowCount &&
			     pData->iPopupItemsGeneration == pData->iItemsGeneration ) return XUI_OK;
		}
		bClose = 1;
	}
	/* Focus/close callbacks can retire either widget or activate More again. */
	xuiLifetimeUnwatch(&pData->tOverflowPopupLife);
	pData->pOverflowPopup = NULL;
	return bClose ? xuiPopupSetOpen(pPopup, 0) : XUI_OK;
}

static int __xuiToolbarOverflowLayoutComplete(xui_widget pWidget, xui_rect_t tContent, void* pUser)
{
	(void)tContent;
	return __xuiToolbarCheckOverflowPopup(pWidget, (xui_toolbar_data_t*)pUser, -1);
}

static void __xuiToolbarTrackOverflowPopup(xui_widget pWidget, xui_toolbar_data_t* pData,
	const xui_toolbar_popup_snapshot_t* pBefore, int iBeforeCount,
	int iFirst, int iCount, uint64_t iItemsGeneration)
{
	xui_widget pRoot = pWidget->pContext->pOverlayRoot;
	/* Popup brings newly opened shells to the end. Ignore overlays that the
	 * application already had open for this toolbar (e.g. a context menu). */
	for ( xui_widget pPopup = pRoot != NULL ? pRoot->pLastChild : NULL;
	      pPopup != NULL; pPopup = pPopup->pPrevSibling ) {
		int i, iChangeCount;
		if ( !__xuiToolbarOwnsOpenPopup(pWidget, pPopup) ) continue;
		iChangeCount = xuiPopupGetChangeCount(pPopup);
		for ( i = 0; i < iBeforeCount; ++i ) {
			if ( pBefore[i].pPopup == pPopup && pBefore[i].iChangeCount == iChangeCount ) break;
		}
		if ( i < iBeforeCount ) continue;
		xuiLifetimeUnwatch(&pData->tOverflowPopupLife);
		pData->pOverflowPopup = NULL;
		if ( xuiWidgetLifetimeWatch(pPopup, &pData->tOverflowPopupLife,
			__xuiToolbarOverflowPopupRetired, pData) == XUI_OK ) {
			pData->pOverflowPopup = pPopup;
			pData->iPopupChangeCount = iChangeCount;
			pData->iPopupFirst = iFirst;
			pData->iPopupCount = iCount;
			pData->iPopupItemsGeneration = iItemsGeneration;
		}
		return;
	}
}
#endif

static int __xuiToolbarActivateOverflow(xui_widget pWidget, xui_toolbar_data_t* pData)
{
	xui_toolbar_overflow_proc onOverflow;
	xui_callback_snapshot_t tSnapshot = {0};
	void* pOverflowUser;
	int iOverflowFirst;
	int iOverflowCount;
	int iRet;
	bool invoke_callback = true;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iOverflowCount <= 0 || pData->onOverflow == NULL ) return XUI_ERROR_UNSUPPORTED;
	/* Remember the menu button even when it was only the keyboard fallback
	 * or was invoked without Focus. The popup still owns the focus transfer. */
	iRet = __xuiToolbarSetTargets(pWidget, pData, XUI_TOOLBAR_TARGET_KEEP, XUI_TOOLBAR_TARGET_OVERFLOW);
	if ( iRet != XUI_OK ) return iRet;
	onOverflow = pData->onOverflow;
	pOverflowUser = pData->pOverflowUser;
	iOverflowFirst = pData->iOverflowFirst;
	iOverflowCount = pData->iOverflowCount;
#if XUI_ENABLE_POPUP || defined(_WIN32)
	uint64_t iItemsGeneration = pData->iItemsGeneration;
	xui_context pContext = pWidget->pContext;
#endif
	if ( pWidget->pEventOwners && pWidget->pEventOwners->pBindings ) {
		iRet = xuiInternalCallbackSnapshotBeginReported(
			pWidget, &pData->onOverflow, &pOverflowUser, &tSnapshot);
		if ( iRet != XUI_OK ) return iRet;
	}
#if XUI_ENABLE_POPUP
	xui_widget pRoot = pContext->pOverlayRoot;
	xui_toolbar_popup_snapshot_t arrBefore[4], *pBefore = arrBefore;
	int iBeforeCount = 0;
	int iCapacity = sizeof(arrBefore) / sizeof(arrBefore[0]);
	uint64_t iActivation = ++pData->iOverflowActivation;
	for ( xui_widget pPopup = pRoot != NULL ? pRoot->pFirstChild : NULL;
	      pPopup != NULL; pPopup = pPopup->pNextSibling ) {
		if ( !__xuiToolbarOwnsOpenPopup(pWidget, pPopup) ) continue;
		if ( iBeforeCount == iCapacity ) {
			iCapacity = pRoot->iChildCount;
			pBefore = xrtMalloc((size_t)iCapacity * sizeof(*pBefore));
			if ( pBefore == NULL ) return xuiInternalCallbackSnapshotEnd(&tSnapshot, XUI_ERROR_OUT_OF_MEMORY);
			memcpy(pBefore, arrBefore, sizeof(arrBefore));
		}
		pBefore[iBeforeCount++] = (xui_toolbar_popup_snapshot_t){pPopup, xuiPopupGetChangeCount(pPopup)};
	}
#endif
	__xuiToolbarIncrementCount(&pData->iOverflowSelectCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
#if defined(_WIN32)
	xuiInternalNativeAccessibilityPrepareTransientInvoke(pWidget, XUI_TOOLBAR_ACCESSIBLE_OVERFLOW_ID, true);
	invoke_callback = !xuiInternalContextDestroyPending(pContext) && __xuiToolbarGetData(pWidget) == pData &&
		pData->iItemsGeneration == iItemsGeneration && pData->onOverflow == onOverflow;
#endif
	if ( invoke_callback ) onOverflow(pWidget, iOverflowFirst, iOverflowCount, pOverflowUser);
#if XUI_ENABLE_POPUP
	if ( invoke_callback && !xuiInternalContextDestroyPending(pContext) && __xuiToolbarGetData(pWidget) == pData &&
	     pData->iOverflowActivation == iActivation ) {
		__xuiToolbarTrackOverflowPopup(pWidget, pData, pBefore, iBeforeCount,
			iOverflowFirst, iOverflowCount, iItemsGeneration);
		iRet = __xuiToolbarCheckOverflowPopup(pWidget, pData, -1);
	}
	if ( pBefore != arrBefore ) xrtFree(pBefore);
	return xuiInternalCallbackSnapshotEnd(&tSnapshot, iRet);
#else
	return xuiInternalCallbackSnapshotEnd(&tSnapshot, XUI_OK);
#endif
}

static void __xuiToolbarNotifyChecked(xui_widget pWidget, const xui_toolbar_data_t* pData, int iIndex)
{
    xuiInternalAccessibilityQueueItemStateChange(pWidget);
#if defined(_WIN32)
    if (__xuiToolbarCanInteract(pWidget) && __xuiToolbarItemAvailable(pData, iIndex) &&
        pData->arrItems[iIndex].iType == XUI_TOOLBAR_ITEM_TOGGLE) {
        const bool checked = (pData->arrItems[iIndex].iState & XUI_TOOLBAR_ITEM_CHECKED) != 0;
        xuiInternalNativeAccessibilityNotifyVirtualToggleState(pWidget,
            __xuiToolbarAccessibleFirstItemId(pData) + (uint64_t)iIndex, !checked, checked);
    }
#else
    (void)pData;
    (void)iIndex;
#endif
}

static int __xuiToolbarSelect(xui_widget pWidget, xui_toolbar_data_t* pData, int iIndex)
{
	xui_toolbar_select_proc onSelect;
	int iValue;
	int iOldChangeCount;
	int iOldSelectCount;
	int iRet;
	int bToggle;

	if ( (pWidget == NULL) || (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ||
	     !__xuiToolbarItemInteractive(&pData->arrItems[iIndex]) ) {
		return XUI_OK;
	}
	bToggle = pData->arrItems[iIndex].iType == XUI_TOOLBAR_ITEM_TOGGLE;
	iOldChangeCount = pData->iChangeCount;
	iOldSelectCount = pData->iSelectCount;
	if ( bToggle ) {
		pData->arrItems[iIndex].iState ^= XUI_TOOLBAR_ITEM_CHECKED;
		__xuiToolbarMarkChanged(pData);
	}
	__xuiToolbarIncrementCount(&pData->iSelectCount);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iSelectCount = iOldSelectCount;
		if ( bToggle ) {
			pData->arrItems[iIndex].iState ^= XUI_TOOLBAR_ITEM_CHECKED;
			pData->iChangeCount = iOldChangeCount;
		}
		return iRet;
	}
	const uint64_t generation = pData->iItemsGeneration;
	if ( bToggle ) __xuiToolbarNotifyChecked(pWidget, pData, iIndex);
	else {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
#if defined(_WIN32)
		/* The application callback may replace this command or block in a dialog. */
		xuiInternalNativeAccessibilityPrepareTransientInvoke(pWidget,
			__xuiToolbarAccessibleFirstItemId(pData) + (uint64_t)iIndex, true);
#endif
	}
	if ( __xuiToolbarGetData(pWidget) != pData || pData->iItemsGeneration != generation ||
	     xuiInternalContextDestroyPending(xuiWidgetGetContext(pWidget)) ) return XUI_OK;
	onSelect = pData->onSelect;
	iValue = pData->arrItems[iIndex].iValue;
	if ( onSelect != NULL ) XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onSelect, xui_toolbar_select_proc, pData->pSelectUser, pWidget, iIndex, iValue);
	return XUI_OK;
}

static int __xuiToolbarDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( __xuiToolbarAlpha(iColor) == 0 ) return XUI_OK;
	return pProxy->drawRectFill(pProxy, pDraw, tRect, iColor);
}

static int __xuiToolbarDrawRectStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (fWidth <= 0.0f) || (__xuiToolbarAlpha(iColor) == 0) ) return XUI_OK;
	return pProxy->drawRectStroke(pProxy, pDraw, tRect, fWidth, iColor);
}

static xui_rect_t __xuiToolbarInsetRect(xui_rect_t tRect, float fLeft, float fTop, float fRight, float fBottom)
{
	tRect.fX += fLeft;
	tRect.fY += fTop;
	tRect.fW -= fLeft + fRight;
	tRect.fH -= fTop + fBottom;
	if ( tRect.fW < 0.0f ) tRect.fW = 0.0f;
	if ( tRect.fH < 0.0f ) tRect.fH = 0.0f;
	return tRect;
}

static int __xuiToolbarDrawSeparator(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, int bVerticalToolbar, uint32_t iColor, uint32_t iHighlight)
{
	xui_rect_t tLine;
	int iRet;

	if ( __xuiToolbarAlpha(iColor) == 0 ) return XUI_OK;
	if ( bVerticalToolbar ) {
		tLine = xuiInternalRectFromFloatNearest(tRect.fX + 6.0f,
			tRect.fY + (tRect.fH - 1.0f) * 0.5f, tRect.fW - 12.0f, 1.0f);
	} else {
		tLine = xuiInternalRectFromFloatNearest(tRect.fX + (tRect.fW - 1.0f) * 0.5f,
			tRect.fY + 5.0f, 1.0f, tRect.fH - 10.0f);
	}
	if ( (tLine.fW <= 0.0f) || (tLine.fH <= 0.0f) ) return XUI_OK;
	iRet = pProxy->drawRectFill(pProxy, pDraw, tLine, iColor);
	if ( iRet != XUI_OK ) return iRet;
	if ( bVerticalToolbar ) {
		tLine.fY += 1.0f;
	} else {
		tLine.fX += 1.0f;
	}
	return __xuiToolbarDrawRectFill(pProxy, pDraw, tLine, iHighlight);
}

static int __xuiToolbarDrawOverflowDots(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	xui_rect_t tDot;
	int i;
	int iRet;

	tDot = xuiInternalRectFromFloatNearest(tRect.fX + (tRect.fW - 10.0f) * 0.5f,
		tRect.fY + (tRect.fH - 2.0f) * 0.5f, 2.0f, 2.0f);
	for ( i = 0; i < 3; i++ ) {
		iRet = __xuiToolbarDrawRectFill(pProxy, pDraw, tDot, iColor);
		if ( iRet != XUI_OK ) return iRet;
		tDot.fX += 4.0f;
	}
	return XUI_OK;
}

static int __xuiToolbarDrawItemContent(xui_widget pWidget, xui_proxy pProxy, xui_draw_context pDraw, const xui_toolbar_item_t* pItem, xui_rect_t tRect, const xui_toolbar_resolved_t* pResolved, uint32_t iTextColor, uint32_t iIconColor, int bPressed)
{
	xui_rect_t tIcon;
	xui_rect_t tText;
	xui_vec2_t tTextSize;
	float fIconSize;
	float fIconX;
	float fIconY;
	float fTextX;
	float fGroupW;
	float fGap;
	float fAvailableText;
	float fTextWidth;
	int bHasIcon;
	int bHasText;
	int iRet;

	bHasIcon = (pItem->pIcon != NULL) && (pResolved->tMetrics.fIconSize > 0.0f);
	bHasText = (pItem->sText != NULL) && (pItem->sText[0] != '\0');
	if ( !bHasIcon && !bHasText ) return XUI_OK;
	tText = __xuiToolbarInsetRect(tRect, 6.0f, 0.0f, 6.0f, 0.0f);
	if ( bPressed ) tText.fY += 1.0f;
	if ( bHasIcon ) {
		fIconSize = pResolved->tMetrics.fIconSize;
		if ( fIconSize > tText.fH ) fIconSize = tText.fH;
		if ( fIconSize > tText.fW ) fIconSize = tText.fW;
		fIconY = tText.fY + (tText.fH - fIconSize) * 0.5f;
		if ( !bHasText ) {
			fIconX = tText.fX + (tText.fW - fIconSize) * 0.5f;
		} else {
			tTextSize = __xuiToolbarMeasureText(pWidget, pResolved->pFont, pItem->sText);
			fGap = pResolved->tMetrics.fIconGap;
			if ( fGap > tText.fW - fIconSize ) fGap = tText.fW - fIconSize;
			if ( fGap < 0.0f ) fGap = 0.0f;
			fAvailableText = tText.fW - fIconSize - fGap;
			if ( fAvailableText < 0.0f ) fAvailableText = 0.0f;
			fTextWidth = tTextSize.fX < fAvailableText ? tTextSize.fX : fAvailableText;
			fGroupW = fIconSize + fGap + fTextWidth;
			fIconX = tText.fX + (tText.fW - fGroupW) * 0.5f;
			fTextX = fIconX + fIconSize + fGap;
			tText = xuiInternalRectFromFloatNearest(fTextX, tText.fY,
				tRect.fX + tRect.fW - 6.0f - fTextX, tText.fH);
		}
		tIcon = xuiInternalRectFromFloatNearest(fIconX, fIconY, fIconSize, fIconSize);
		if ( pProxy->drawSurface != NULL ) {
			iRet = pProxy->drawSurface(pProxy, pDraw, pItem->pIcon, pItem->tIconSrc, tIcon, iIconColor, 0);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	if ( bHasText && (pResolved->pFont != NULL) && (pProxy->drawText != NULL) && (tText.fW > 0.0f) ) {
		return pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pResolved->pFont, .sText=pItem->sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | (((bHasIcon ? XUI_TEXT_ALIGN_LEFT : XUI_TEXT_ALIGN_CENTER) | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, iTextColor, (bHasIcon ? XUI_TEXT_ALIGN_LEFT : XUI_TEXT_ALIGN_CENTER) | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
	}
	return XUI_OK;
}

static int __xuiToolbarCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_toolbar_data_t* pData;
	xui_toolbar_resolved_t tResolved;
	xui_proxy pProxy;
	xui_rect_t tRect;
	xui_rect_t tDraw;
	xui_rect_t tFocus;
	uint32_t iFill;
	uint32_t iBorder;
	uint32_t iText;
	uint32_t iIcon;
	int bVertical;
	int bPressed;
	int bWidgetEnabled;
	int iKeyboardTarget;
	int i;
	int iRet;

	(void)iStateId;
	(void)pUser;
	pData = __xuiToolbarGetData(pWidget);
	if ( (pData == NULL) || (pDraw == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	iRet = __xuiToolbarLayoutItems(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	bWidgetEnabled = xuiWidgetGetEffectiveEnabled(pWidget);
	iKeyboardTarget = bWidgetEnabled && xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ?
		__xuiToolbarKeyboardTarget(pData) : -1;
	tRect = xuiWidgetGetRect(pWidget);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	iRet = __xuiToolbarDrawRectFill(pProxy, pDraw, tRect, tResolved.tColors.iBackgroundColor);
	if ( iRet != XUI_OK ) return iRet;
	if ( tResolved.tMetrics.fBorderWidth > 0.0f ) {
		iRet = __xuiToolbarDrawRectStroke(pProxy, pDraw, tRect, tResolved.tMetrics.fBorderWidth, tResolved.tColors.iBorderColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	bVertical = (tResolved.tMetrics.iOrientation == XUI_ORIENTATION_VERTICAL);
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( (pData->arrItems[i].tRect.fW <= 0.0f) || (pData->arrItems[i].tRect.fH <= 0.0f) ) continue;
		if ( pData->arrItems[i].iType == XUI_TOOLBAR_ITEM_SEPARATOR ) {
			iRet = __xuiToolbarDrawSeparator(pProxy, pDraw, pData->arrItems[i].tRect, bVertical, tResolved.tColors.iSeparatorColor, tResolved.iSeparatorHighlightColor);
			if ( iRet != XUI_OK ) return iRet;
			continue;
		}
		iFill = tResolved.tColors.iItemColor;
		iBorder = XUI_COLOR_RGBA(0, 0, 0, 0);
		iText = tResolved.tColors.iTextColor;
		iIcon = tResolved.tColors.iIconColor;
		bPressed = 0;
		if ( !bWidgetEnabled || !__xuiToolbarItemInteractive(&pData->arrItems[i]) ) {
			iFill = tResolved.tColors.iDisabledColor;
			iText = tResolved.tColors.iDisabledTextColor;
			iIcon = tResolved.tColors.iDisabledTextColor;
			iBorder = __xuiToolbarColorAlpha(tResolved.tColors.iBorderColor, 120);
		} else if ( i == pData->iActive && i == pData->iHover ) {
			iFill = tResolved.tColors.iActiveColor;
			iText = tResolved.iActiveTextColor;
			iIcon = tResolved.iActiveIconColor;
			iBorder = __xuiToolbarColorAlpha(tResolved.tColors.iActiveColor, 235);
			bPressed = 1;
		} else if ( (pData->arrItems[i].iState & XUI_TOOLBAR_ITEM_CHECKED) != 0 ) {
			iFill = tResolved.tColors.iCheckedColor;
			iBorder = __xuiToolbarColorAlpha(tResolved.tColors.iFocusColor, 120);
		} else if ( i == pData->iHover ) {
			iFill = tResolved.tColors.iHoverColor;
			iBorder = __xuiToolbarColorAlpha(tResolved.tColors.iFocusColor, 160);
		}
		tDraw = bVertical ?
			__xuiToolbarInsetRect(pData->arrItems[i].tRect, 3.0f, 2.0f, 3.0f, 2.0f) :
			__xuiToolbarInsetRect(pData->arrItems[i].tRect, 2.0f, 3.0f, 2.0f, 3.0f);
		if ( bPressed ) tDraw.fY += 1.0f;
		iRet = __xuiToolbarDrawRectFill(pProxy, pDraw, xuiInternalSnapRect(tDraw), iFill);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiToolbarDrawRectStroke(pProxy, pDraw, xuiInternalSnapRect(tDraw), tResolved.tMetrics.fBorderWidth, iBorder);
		if ( iRet != XUI_OK ) return iRet;
		if ( i == iKeyboardTarget ) {
			tFocus = tDraw;
			tFocus.fX += 5.0f;
			tFocus.fY = tDraw.fY + tDraw.fH - 3.0f;
			tFocus.fW -= 10.0f;
			tFocus.fH = 2.0f;
			if ( tFocus.fW > 0.0f ) {
				iRet = __xuiToolbarDrawRectFill(pProxy, pDraw, xuiInternalSnapRect(tFocus), tResolved.tColors.iFocusColor);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		iRet = __xuiToolbarDrawItemContent(pWidget, pProxy, pDraw, &pData->arrItems[i], pData->arrItems[i].tRect, &tResolved, iText, iIcon, bPressed);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( (pData->iOverflowCount > 0) && (pData->tOverflowRect.fW > 0.0f) && (pData->tOverflowRect.fH > 0.0f) ) {
		tDraw = bVertical ?
			__xuiToolbarInsetRect(pData->tOverflowRect, 3.0f, 2.0f, 3.0f, 2.0f) :
			__xuiToolbarInsetRect(pData->tOverflowRect, 2.0f, 3.0f, 2.0f, 3.0f);
		bPressed = bWidgetEnabled && pData->bOverflowActive && pData->bOverflowFocused;
		if ( bPressed ) tDraw.fY += 1.0f;
		iFill = tResolved.tColors.iItemColor;
		iBorder = XUI_COLOR_RGBA(0, 0, 0, 0);
		iText = bPressed ? tResolved.iActiveTextColor : tResolved.tColors.iTextColor;
		if ( !bWidgetEnabled ) {
			iFill = tResolved.tColors.iDisabledColor;
			iText = tResolved.tColors.iDisabledTextColor;
			iBorder = __xuiToolbarColorAlpha(tResolved.tColors.iBorderColor, 120);
		} else if ( bPressed ) {
			iFill = tResolved.tColors.iActiveColor;
			iBorder = __xuiToolbarColorAlpha(tResolved.tColors.iActiveColor, 235);
		} else if ( pData->bOverflowFocused ) {
			iFill = tResolved.tColors.iHoverColor;
			iBorder = __xuiToolbarColorAlpha(tResolved.tColors.iFocusColor, 160);
		}
		iRet = __xuiToolbarDrawRectFill(pProxy, pDraw, xuiInternalSnapRect(tDraw), iFill);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiToolbarDrawRectStroke(pProxy, pDraw, xuiInternalSnapRect(tDraw), tResolved.tMetrics.fBorderWidth, iBorder);
		if ( iRet != XUI_OK ) return iRet;
		if ( iKeyboardTarget == XUI_TOOLBAR_TARGET_OVERFLOW ) {
			tFocus = tDraw;
			tFocus.fX += 5.0f;
			tFocus.fY = tDraw.fY + tDraw.fH - 3.0f;
			tFocus.fW -= 10.0f;
			tFocus.fH = 2.0f;
			if ( tFocus.fW > 0.0f ) {
				iRet = __xuiToolbarDrawRectFill(pProxy, pDraw, xuiInternalSnapRect(tFocus), tResolved.tColors.iFocusColor);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		iRet = __xuiToolbarDrawOverflowDots(pProxy, pDraw, tDraw, iText);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiToolbarContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_toolbar_data_t* pData;
	xui_toolbar_resolved_t tResolved;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pSize == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	iRet = __xuiToolbarMeasureItems(pWidget, pData, &tResolved, pSize);
	if ( iRet != XUI_OK ) return iRet;
	if ( (tConstraint.fX >= 0.0f) &&
	     (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) &&
	     (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static int __xuiToolbarTooltipResolve(xui_context pContext, xui_widget pWidget, xui_tooltip_desc_t* pDesc, void* pUser)
{
	xui_toolbar_data_t* pData;
	xui_toolbar_resolved_t tResolved;
	xui_rect_t tWorld;
	const char* sText;
	int iIndex;

	(void)pUser;
	if ( (pContext == NULL) || (pWidget == NULL) || (pDesc == NULL) ) return 0;
	pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL || !__xuiToolbarCanInteract(pWidget) ) return 0;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	if ( __xuiToolbarLayoutItems(pWidget, pData, &tResolved) != XUI_OK ) return 0;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	iIndex = __xuiToolbarIndexAt(pData, pContext->fTooltipMouseX - tWorld.fX, pContext->fTooltipMouseY - tWorld.fY);
	if ( iIndex < 0 ) return 0;
	sText = pData->arrItems[iIndex].sTooltip;
	if ( (sText == NULL) || (sText[0] == '\0') ) return 0;
	memset(pDesc, 0, sizeof(*pDesc));
	pDesc->iSize = sizeof(*pDesc);
	pDesc->iType = XUI_TOOLTIP_TEXT;
	pDesc->sText = sText;
	pDesc->iAnchor = XUI_TOOLTIP_ANCHOR_CURSOR;
	pDesc->fOffsetX = 12.0f;
	pDesc->fOffsetY = 16.0f;
	pDesc->bFollowCursor = 1;
	return 1;
}

static int __xuiToolbarPointTarget(xui_toolbar_data_t* pData, const xui_event_t* pEvent, xui_rect_t tWorld)
{
	float fX = pEvent->fX - tWorld.fX;
	float fY = pEvent->fY - tWorld.fY;
	if ( __xuiToolbarRectContains(pData->tOverflowRect, fX, fY) ) return XUI_TOOLBAR_TARGET_OVERFLOW;
	return __xuiToolbarIndexAt(pData, fX, fY);
}

static int __xuiToolbarEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_toolbar_data_t* pData;
	xui_toolbar_resolved_t tResolved;
	xui_context pContext;
	xui_rect_t tWorld;
	int iIndex = -1;
	int iNext;
	int iRet;
	int bLeftButton;
	int bOverflowHit = 0;
	int bOwned;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE ) return XUI_OK;
	pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !__xuiToolbarCanInteract(pWidget) ) {
		int bChanged = pData->iHover >= 0 || pData->bOverflowFocused ||
			pEvent->iType == XUI_EVENT_ENABLED_CHANGED ||
			pEvent->iType == XUI_EVENT_VISIBLE_CHANGED;
		pData->iHover = -1;
		pData->bOverflowFocused = 0;
		iRet = __xuiToolbarCancelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiToolbarGetData(pWidget) != pData ) return XUI_OK;
		__xuiToolbarDismissTooltip(pWidget);
		return bChanged ? xuiWidgetInvalidate(pWidget,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : XUI_OK;
	}
	bOwned = xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent);
	bLeftButton = pEvent->iButton == 0 || pEvent->iButton == XUI_POINTER_BUTTON_LEFT;
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		/* Releasing a press queues a loss event that can follow the next down. */
		if ( pEvent->pTarget != pWidget || !bOwned ||
		     (pEvent->pRelated == NULL && xuiGetPointerCaptureEx(pContext, pEvent->iPointerId,
		      pEvent->iPointerType) == pWidget) ) return XUI_OK;
		(void)xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent);
		return __xuiToolbarCancelPress(pWidget, pData);
	case XUI_EVENT_FOCUS:
	case XUI_EVENT_BLUR:
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	case XUI_EVENT_POINTER_LEAVE:
		if ( !bOwned && (pEvent->pTarget != pWidget || pData->tPointerOwner.bActive) ) return XUI_OK;
		iRet = __xuiToolbarSetTarget(pWidget, pData, -1, 0);
		if ( iRet != XUI_OK ) return iRet;
		return bOwned ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
	case XUI_EVENT_POINTER_DOWN:
		if ( pEvent->pTarget != pWidget || !bLeftButton ) return XUI_OK;
		if ( pData->tPointerOwner.bActive ) return bOwned ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
		break;
	case XUI_EVENT_POINTER_UP:
		if ( !bLeftButton || !bOwned ) return XUI_OK;
		break;
	case XUI_EVENT_POINTER_MOVE:
		if ( !bOwned && (pEvent->pTarget != pWidget || pData->tPointerOwner.bActive) ) return XUI_OK;
		if ( bOwned && xuiInternalPointerMissedMouseRelease(pEvent) ) {
			iRet = __xuiToolbarCancelPress(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_BOUNDS_CHANGED:
		if ( pEvent->pTarget != pWidget || !pData->tPointerOwner.bActive ) return XUI_OK;
		break;
	case XUI_EVENT_KEY_DOWN:
		if ( pEvent->pTarget != pWidget || xuiGetFocusWidget(pContext) != pWidget ) return XUI_OK;
		/* Leave modified keys to the host shortcut and context-menu routing. */
		if ( pEvent->iModifiers != 0u ) return XUI_OK;
		break;
	case XUI_EVENT_CONTEXT_MENU:
		/* Item menus belong to the toolbar surface, not to an embedded child. */
		if ( pEvent->pTarget != pWidget || pData->onContext == NULL ) return XUI_OK;
		break;
	default:
		return XUI_OK;
	}
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	iRet = __xuiToolbarLayoutItems(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) {
		if ( pEvent->iType == XUI_EVENT_POINTER_UP ) (void)__xuiToolbarCancelPress(pWidget, pData);
		return iRet;
	}
	if ( __xuiToolbarPressInvalid(pData) ) {
		iRet = __xuiToolbarCancelPress(pWidget, pData);
		if ( iRet != XUI_OK || pEvent->iType == XUI_EVENT_BOUNDS_CHANGED ) return iRet;
		if ( bOwned && (pEvent->iType == XUI_EVENT_POINTER_MOVE || pEvent->iType == XUI_EVENT_POINTER_UP) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( xuiInternalContextDestroyPending(pContext) || __xuiToolbarGetData(pWidget) != pData ||
		     !__xuiToolbarCanInteract(pWidget) ||
		     (pEvent->iType == XUI_EVENT_KEY_DOWN && xuiGetFocusWidget(pContext) != pWidget) ) return XUI_OK;
		__xuiToolbarResolve(pWidget, pData, &tResolved);
		iRet = __xuiToolbarLayoutItems(pWidget, pData, &tResolved);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pEvent->iType == XUI_EVENT_BOUNDS_CHANGED ) return XUI_OK;
	if ( pEvent->iType != XUI_EVENT_KEY_DOWN ) {
		tWorld = xuiWidgetGetWorldRect(pWidget);
		if ( pEvent->iType != XUI_EVENT_CONTEXT_MENU || pEvent->iKey != XUI_KEY_CONTEXT_MENU ) {
			/* For motion/release, Related is the actual hit, not the dispatch target. */
			if ( (pEvent->iType != XUI_EVENT_POINTER_MOVE && pEvent->iType != XUI_EVENT_POINTER_UP) ||
			     pEvent->pRelated == pWidget ) {
				iIndex = __xuiToolbarPointTarget(pData, pEvent, tWorld);
				bOverflowHit = iIndex == XUI_TOOLBAR_TARGET_OVERFLOW;
				if ( bOverflowHit ) iIndex = -1;
			}
		}
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_MOVE:
		if ( bOwned ) {
			iIndex = iIndex == pData->iActive ? iIndex : -1;
			bOverflowHit = bOverflowHit && pData->bOverflowActive;
		}
		iRet = __xuiToolbarSetTarget(pWidget, pData, iIndex, bOverflowHit);
		if ( iRet != XUI_OK ) return iRet;
		return bOwned ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
	case XUI_EVENT_POINTER_DOWN: {
		int iTarget = bOverflowHit ? XUI_TOOLBAR_TARGET_OVERFLOW : iIndex;
		if ( iTarget < 0 ) return XUI_OK;
		/* The input router handles focus already; keep direct mouse dispatch working. */
		if ( pEvent->iPointerType == XUI_POINTER_TYPE_MOUSE && xuiGetFocusWidget(pContext) != pWidget &&
		     xuiInternalInputFocusAllowed(pContext, pWidget) ) {
			iRet = xuiSetFocusWidget(pContext, pWidget);
			if ( iRet != XUI_OK ) return iRet;
			if ( __xuiToolbarGetData(pWidget) != pData || !__xuiToolbarCanInteract(pWidget) ||
			     pData->tPointerOwner.bActive ) return XUI_EVENT_DISPATCH_STOP;
			__xuiToolbarResolve(pWidget, pData, &tResolved);
			iRet = __xuiToolbarLayoutItems(pWidget, pData, &tResolved);
			if ( iRet != XUI_OK ) return iRet;
			iTarget = __xuiToolbarPointTarget(pData, pEvent, xuiWidgetGetWorldRect(pWidget));
			if ( iTarget < 0 ) return XUI_EVENT_DISPATCH_STOP;
		}
		iRet = __xuiToolbarSetTargets(pWidget, pData, iTarget,
			xuiGetFocusWidget(pContext) == pWidget ? iTarget : XUI_TOOLBAR_TARGET_KEEP);
		if ( iRet != XUI_OK ) return iRet;
		iRet = xuiInternalPointerOwnerBegin(pContext, pWidget, pEvent,
			&pData->tPointerOwner);
		if ( iRet != XUI_OK ) return iRet;
		pData->bOverflowActive = iTarget == XUI_TOOLBAR_TARGET_OVERFLOW;
		pData->iActive = pData->bOverflowActive ? -1 : iTarget;
		if ( pData->bOverflowActive ) {
			pData->iPressedOverflowFirst = pData->iOverflowFirst;
			pData->iPressedOverflowCount = pData->iOverflowCount;
		}
		iRet = __xuiToolbarInvalidateTarget(pWidget, pData, iTarget);
		if ( iRet != XUI_OK ) {
			(void)__xuiToolbarCancelPress(pWidget, pData);
			return iRet;
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	case XUI_EVENT_POINTER_UP: {
		int iActivated;
		int bWasOverflowActive;

		if ( xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) != pWidget ) {
			iRet = __xuiToolbarCancelPress(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		iActivated = pData->iActive;
		bWasOverflowActive = pData->bOverflowActive;
		pData->iActive = -1;
		pData->bOverflowActive = 0;
		iRet = xuiInternalPointerOwnerEnd(pContext, pWidget, pEvent,
			&pData->tPointerOwner);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiToolbarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
		iRet = __xuiToolbarSetTarget(pWidget, pData, iIndex, bOverflowHit);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiToolbarInvalidateTarget(pWidget, pData,
			bWasOverflowActive ? XUI_TOOLBAR_TARGET_OVERFLOW : iActivated);
		if ( iRet != XUI_OK ) return iRet;
		if ( bWasOverflowActive ) {
			if ( bOverflowHit && pData->onOverflow != NULL ) {
				iRet = __xuiToolbarActivateOverflow(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( iIndex >= 0 && iIndex == iActivated ) {
			iRet = __xuiToolbarSelect(pWidget, pData, iIndex);
			if ( iRet != XUI_OK ) return iRet;
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	case XUI_EVENT_CONTEXT_MENU: {
		xui_rect_t tAnchor = tWorld;
		float fX;
		float fY;
		if ( pData->onContext == NULL ) break;
		if ( pEvent->iKey == XUI_KEY_CONTEXT_MENU ) {
			iIndex = __xuiToolbarKeyboardTarget(pData);
			if ( iIndex == XUI_TOOLBAR_TARGET_OVERFLOW ) {
				iIndex = -1;
				tAnchor = pData->tOverflowRect;
				tAnchor.fX += tWorld.fX;
				tAnchor.fY += tWorld.fY;
			}
			if ( iIndex >= 0 ) {
				tAnchor = pData->arrItems[iIndex].tRect;
				tAnchor.fX += tWorld.fX;
				tAnchor.fY += tWorld.fY;
			}
		} else if ( iIndex >= 0 ) {
			iRet = __xuiToolbarSetHover(pWidget, pData, iIndex);
			if ( iRet != XUI_OK ) return iRet;
		}
		xuiInternalContextMenuPoint(pEvent, tAnchor, &fX, &fY);
		return __xuiOwnedInvoke_xuiToolbarSetContextMenu(pWidget,pData,pData->onContext,pData->pContextUser ,iIndex,(iIndex >= 0) ? pData->arrItems[iIndex].iValue : 0,fX,fY);
	}
	case XUI_EVENT_KEY_DOWN:
		iIndex = __xuiToolbarKeyboardTarget(pData);
		if ( ((tResolved.tMetrics.iOrientation == XUI_ORIENTATION_HORIZONTAL) && (pEvent->iKey == XUI_KEY_LEFT || pEvent->iKey == XUI_KEY_RIGHT)) ||
		     ((tResolved.tMetrics.iOrientation == XUI_ORIENTATION_VERTICAL) && (pEvent->iKey == XUI_KEY_UP || pEvent->iKey == XUI_KEY_DOWN)) ) {
			int iStep = (pEvent->iKey == XUI_KEY_RIGHT || pEvent->iKey == XUI_KEY_DOWN) ? 1 : -1;
			int iFirst = __xuiToolbarFirstVisibleEnabled(pData);
			int iLast = __xuiToolbarLastVisibleEnabled(pData);
			if ( iIndex == XUI_TOOLBAR_TARGET_OVERFLOW ) {
				iNext = (iStep > 0) ? iFirst : iLast;
			} else if ( __xuiToolbarOverflowVisible(pData) &&
			            ((iStep > 0 && iIndex == iLast) || (iStep < 0 && iIndex == iFirst)) ) {
				iNext = XUI_TOOLBAR_TARGET_OVERFLOW;
			} else {
				iNext = __xuiToolbarNextEnabled(pData, iIndex, iStep);
			}
			iRet = iNext >= 0 ? __xuiToolbarNavigate(pWidget, pData, iNext) : XUI_OK;
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iKey == XUI_KEY_HOME || pEvent->iKey == XUI_KEY_END ) {
			if ( pEvent->iKey == XUI_KEY_END && __xuiToolbarOverflowVisible(pData) ) {
				iNext = XUI_TOOLBAR_TARGET_OVERFLOW;
			} else {
				iNext = pEvent->iKey == XUI_KEY_HOME ?
					__xuiToolbarFirstVisibleEnabled(pData) : __xuiToolbarLastVisibleEnabled(pData);
				if ( iNext < 0 && __xuiToolbarOverflowVisible(pData) ) iNext = XUI_TOOLBAR_TARGET_OVERFLOW;
			}
			iRet = iNext >= 0 ? __xuiToolbarNavigate(pWidget, pData, iNext) : XUI_OK;
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( (pEvent->iKey == XUI_KEY_ENTER) || (pEvent->iKey == XUI_KEY_SPACE) ) {
			if ( iIndex == XUI_TOOLBAR_TARGET_OVERFLOW ) {
				if ( pData->onOverflow == NULL ) return XUI_OK;
				iRet = __xuiToolbarActivateOverflow(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
			if ( iIndex >= 0 ) {
				iRet = __xuiToolbarNavigate(pWidget, pData, iIndex);
				if ( iRet != XUI_OK ) return iRet;
				iRet = __xuiToolbarSelect(pWidget, pData, iIndex);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static void __xuiToolbarDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_TOP;
	pLayout->iOverflow = XUI_OVERFLOW_VISIBLE;
	pLayout->iAlignX = XUI_ALIGN_STRETCH;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiToolbarDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiToolbarInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BOUNDS_CHANGED, __xuiToolbarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_CONTEXT_MENU, __xuiToolbarEvent, NULL);
	return iRet;
}

static int __xuiToolbarAccessibleCount(xui_widget pWidget, void* pUser)
{
	xui_toolbar_data_t* pData = (xui_toolbar_data_t*)pUser;
	xui_toolbar_resolved_t tResolved;

	if ( pData == NULL ) return 0;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	if ( __xuiToolbarLayoutItems(pWidget, pData, &tResolved) != XUI_OK ) return 0;
	return pData->iItemCount + 1 + (pData->iOverflowCount > 0 ? 1 : 0);
}

static uint64_t __xuiToolbarAccessibleFirstItemId(const xui_toolbar_data_t* pData)
{
	/* A published list owns its IDs. Cached clients must not act on a new
	 * command occupying the same slot; the extra slot reserves the More ID. */
	return 2u + pData->iItemsGeneration * (XUI_TOOLBAR_ITEM_CAPACITY + 1u);
}

static int __xuiToolbarAccessibleFocus(xui_widget pWidget, uint64_t* pNodeId, void* pUser)
{
	xui_toolbar_data_t* pData = pUser;
	if ( pData == NULL || pNodeId == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pNodeId = 1;
	if ( xuiGetFocusWidget(pWidget->pContext) != pWidget || !__xuiToolbarCanInteract(pWidget) ) return XUI_OK;
	const int iItem = __xuiToolbarKeyboardTarget(pData);
	if ( iItem == XUI_TOOLBAR_TARGET_OVERFLOW ) *pNodeId = XUI_TOOLBAR_ACCESSIBLE_OVERFLOW_ID;
	else if ( iItem >= 0 ) *pNodeId = __xuiToolbarAccessibleFirstItemId(pData) + (uint64_t)iItem;
	return XUI_OK;
}

static int __xuiToolbarAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_toolbar_data_t* pData = (xui_toolbar_data_t*)pUser;
	xui_toolbar_resolved_t tResolved;
	xui_toolbar_item_t* pItem;
	xui_rect_t tWorld;
	xui_rect_t tItem;
	int iItem;
	int bOverflowNode;
	int bCanInteract;
	int bFocusable;
	int bFocused;
	int iKeyboardTarget;
	int iRet;

	if ( pData == NULL || pNode == NULL || iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	iRet = __xuiToolbarLayoutItems(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	bCanInteract = __xuiToolbarCanInteract(pWidget);
	bFocusable = bCanInteract && xuiInternalInputFocusAllowed(xuiWidgetGetContext(pWidget), pWidget);
	bFocused = bFocusable && xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget;
	iKeyboardTarget = bFocused ? __xuiToolbarKeyboardTarget(pData) : -1;
	bOverflowNode = pData->iOverflowCount > 0 && iIndex == pData->iItemCount + 1;
	if ( iIndex > pData->iItemCount && !bOverflowNode ) return XUI_ERROR_INVALID_ARGUMENT;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	if ( iIndex == 0 ) {
		pNode->iId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_TOOLBAR;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
			xuiWidgetGetAccessibleName(pWidget) : "Toolbar";
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		pNode->tBounds = tWorld;
		if ( !bCanInteract ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
		if ( bFocusable ) pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
		if ( bFocused ) pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		if ( tResolved.tMetrics.iOrientation == XUI_ORIENTATION_VERTICAL ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_VERTICAL;
			pNode->iRowCount = pData->iItemCount + (pData->iOverflowCount > 0 ? 1 : 0);
			pNode->iColumnCount = 1;
		} else {
			pNode->iRowCount = 1;
			pNode->iColumnCount = pData->iItemCount + (pData->iOverflowCount > 0 ? 1 : 0);
		}
		if ( bFocusable ) {
			pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		}
		return XUI_OK;
	}
	if ( bOverflowNode ) {
		pNode->iId = XUI_TOOLBAR_ACCESSIBLE_OVERFLOW_ID;
		pNode->iParentId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_BUTTON;
		pNode->sName = "More commands";
		tItem = pData->tOverflowRect;
		pNode->tBounds = (xui_rect_t){tWorld.fX + tItem.fX, tWorld.fY + tItem.fY, tItem.fW, tItem.fH};
		pNode->iRow = tResolved.tMetrics.iOrientation == XUI_ORIENTATION_VERTICAL ? pData->iItemCount : 0;
		pNode->iColumn = tResolved.tMetrics.iOrientation == XUI_ORIENTATION_VERTICAL ? 0 : pData->iItemCount;
		pNode->iRowCount = 1;
		pNode->iColumnCount = 1;
		if ( !bCanInteract ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
		if ( !__xuiToolbarOverflowVisible(pData) ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
			return XUI_OK;
		}
		if ( bFocusable ) pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
		if ( bFocused ? iKeyboardTarget == XUI_TOOLBAR_TARGET_OVERFLOW : pData->bOverflowFocused ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
			if ( bFocused ) pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		}
		if ( bFocusable ) {
			pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		}
		if ( bCanInteract && pData->onOverflow != NULL ) {
			pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
		}
		return XUI_OK;
	}
	iItem = iIndex - 1;
	pItem = &pData->arrItems[iItem];
	pNode->iId = __xuiToolbarAccessibleFirstItemId(pData) + (uint64_t)iItem;
	pNode->iParentId = 1;
	pNode->iRole = pItem->iType == XUI_TOOLBAR_ITEM_SEPARATOR ?
		XUI_ACCESSIBLE_ROLE_SEPARATOR : XUI_ACCESSIBLE_ROLE_BUTTON;
	pNode->sName = pItem->sText != NULL ? pItem->sText : "";
	pNode->sDescription = pItem->sTooltip;
	tItem = pItem->tRect;
	pNode->tBounds = (xui_rect_t){tWorld.fX + tItem.fX, tWorld.fY + tItem.fY, tItem.fW, tItem.fH};
	pNode->iRow = tResolved.tMetrics.iOrientation == XUI_ORIENTATION_VERTICAL ? iItem : 0;
	pNode->iColumn = tResolved.tMetrics.iOrientation == XUI_ORIENTATION_VERTICAL ? 0 : iItem;
	pNode->iRowCount = 1;
	pNode->iColumnCount = 1;
	if ( !__xuiToolbarItemVisible(pData, iItem) ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	if ( pItem->iType == XUI_TOOLBAR_ITEM_SEPARATOR ) return XUI_OK;
	if ( !bCanInteract || !__xuiToolbarItemInteractive(pItem) ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	else if ( bFocusable && __xuiToolbarItemVisible(pData, iItem) ) pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
	if ( iItem == (bFocused ? iKeyboardTarget : pData->iHover) ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
		if ( bFocused ) pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
	}
	if ( (pItem->iState & XUI_TOOLBAR_ITEM_CHECKED) != 0u ) pNode->iState |= XUI_ACCESSIBLE_STATE_CHECKED;
	if ( bCanInteract && __xuiToolbarItemInteractive(pItem) && __xuiToolbarItemVisible(pData, iItem) ) {
		if ( bFocusable ) pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(
			pItem->iType == XUI_TOOLBAR_ITEM_TOGGLE ? XUI_ACCESSIBLE_ACTION_TOGGLE : XUI_ACCESSIBLE_ACTION_ACTIVATE);
	}
	return XUI_OK;
}

static int __xuiToolbarAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_toolbar_data_t* pData = (xui_toolbar_data_t*)pUser;
	xui_toolbar_resolved_t tResolved;
	uint64_t iFirstItemId;
	int iIndex;
	int iRet;

	(void)pPayload;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiToolbarCanInteract(pWidget) ) return XUI_ERROR_INVALID_STATE;
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS &&
	     !xuiInternalInputFocusAllowed(xuiWidgetGetContext(pWidget), pWidget) ) return XUI_ERROR_INVALID_STATE;
	if ( iNodeId == 0 || iNodeId == 1 ) {
		return iAction == XUI_ACCESSIBLE_ACTION_FOCUS ?
			xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget) : XUI_ERROR_UNSUPPORTED;
	}
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	iRet = __xuiToolbarLayoutItems(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	if ( iNodeId == XUI_TOOLBAR_ACCESSIBLE_OVERFLOW_ID ) {
		if ( pData->iOverflowCount <= 0 ) return XUI_ERROR_NOT_FOUND;
		if ( !__xuiToolbarOverflowVisible(pData) ) return XUI_ERROR_INVALID_STATE;
		if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS ) {
			iRet = __xuiToolbarNavigate(pWidget, pData, XUI_TOOLBAR_TARGET_OVERFLOW);
			if ( iRet != XUI_OK ) return iRet;
			if ( __xuiToolbarGetData(pWidget) != pData ) return XUI_OK;
			return xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
		}
		if ( iAction != XUI_ACCESSIBLE_ACTION_ACTIVATE || pData->onOverflow == NULL ) {
			return XUI_ERROR_UNSUPPORTED;
		}
		return __xuiToolbarActivateOverflow(pWidget, pData);
	}
	iFirstItemId = __xuiToolbarAccessibleFirstItemId(pData);
	if ( iNodeId < iFirstItemId || iNodeId - iFirstItemId >= (uint64_t)pData->iItemCount ) return XUI_ERROR_NOT_FOUND;
	iIndex = (int)(iNodeId - iFirstItemId);
	if ( !__xuiToolbarItemAvailable(pData, iIndex) ) return XUI_ERROR_INVALID_STATE;
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS ) {
		iRet = __xuiToolbarNavigate(pWidget, pData, iIndex);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiToolbarGetData(pWidget) != pData ) return XUI_OK;
		return xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_ACTIVATE ||
	     (iAction == XUI_ACCESSIBLE_ACTION_TOGGLE && pData->arrItems[iIndex].iType == XUI_TOOLBAR_ITEM_TOGGLE) ) {
		return __xuiToolbarSelect(pWidget, pData, iIndex);
	}
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiToolbarInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_toolbar_data_t* pData;
	const xui_toolbar_desc_t* pDesc;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pTypeData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = (xui_toolbar_data_t*)pTypeData;
	pDesc = (const xui_toolbar_desc_t*)pCreateData;
	memset(pData, 0, sizeof(*pData));
	__xuiToolbarDefaultMetrics(&pData->tMetrics);
	__xuiToolbarDefaultColors(&pData->tColors);
	pData->iHover = -1;
	pData->iKeyboardTarget = -1;
	pData->iActive = -1;
	pData->iOverflowFirst = -1;
	pData->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
	if ( (pDesc != NULL) && pDesc->bHasMetrics ) {
		if ( !__xuiToolbarMetricsValid(&pDesc->tMetrics) ) return XUI_ERROR_INVALID_ARGUMENT;
		pData->tMetrics = pDesc->tMetrics;
		pData->tMetrics.iSize = sizeof(pData->tMetrics);
	}
	if ( (pDesc != NULL) && pDesc->bHasColors ) {
		if ( !__xuiToolbarColorsValid(&pDesc->tColors) ) return XUI_ERROR_INVALID_ARGUMENT;
		pData->tColors = pDesc->tColors;
		pData->tColors.iSize = sizeof(pData->tColors);
	}
	pData->bOverflowEnabled = (pDesc != NULL) ? (pDesc->bOverflowEnabled != 0) : 0;
	iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_VISIBLE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTooltipResolver(pWidget, __xuiToolbarTooltipResolve, NULL);
	if ( iRet == XUI_OK ) iRet = __xuiToolbarInitEvents(pWidget);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAccessibilityProvider(pWidget,
		__xuiToolbarAccessibleCount, __xuiToolbarAccessibleGet,
		__xuiToolbarAccessibleAction, pData);
	if ( iRet == XUI_OK ) iRet = xuiInternalAccessibilitySetFocusResolver(pWidget, __xuiToolbarAccessibleFocus);
	if ( iRet != XUI_OK ) return iRet;
	if ( (pDesc != NULL) && (pDesc->iItemCount > 0) ) {
		return xuiToolbarSetItems(pWidget, pDesc->pItems, pDesc->iItemCount);
	}
	return XUI_OK;
}

static void __xuiToolbarDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_toolbar_data_t* pData;

	(void)pUser;
	pData = (xui_toolbar_data_t*)pTypeData;
	if ( pWidget != NULL ) {
		if ( pData != NULL ) (void)xuiInternalPointerOwnerCancel(
			xuiWidgetGetContext(pWidget), pWidget, &pData->tPointerOwner);
		(void)xuiWidgetClearTooltip(pWidget);
	}
	if ( pData != NULL ) {
#if XUI_ENABLE_POPUP
		xuiLifetimeUnwatch(&pData->tOverflowPopupLife);
#endif
		__xuiToolbarReleaseStrings(pData);
		memset(pData, 0, sizeof(*pData));
	}
}

static void __xuiToolbarSurfaceSlots(xui_widget widget,void* raw,xui_surface_slot_array_t* slots)
{
    (void)widget;
    xui_toolbar_data_t* data=raw;
    static const size_t offsets[]={offsetof(xui_toolbar_item_t,pIcon)};
    *slots=(xui_surface_slot_array_t){data->arrItems,XUI_TOOLBAR_ITEM_CAPACITY,sizeof(data->arrItems[0]),offsets,1};
}

static xui_toolbar_data_t* __xuiToolbarGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return NULL;
	pContext = xuiWidgetGetContext(pWidget);
	pType = xuiWidgetFindType(pContext, "toolbar");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) return NULL;
	return (xui_toolbar_data_t*)xuiWidgetGetTypeData(pWidget);
}

static void __xuiToolbarRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
{
	xui_style_property_info_t tInfo;

	if ( xuiStyleFindProperty(pContext, sName) != 0 ) return;
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.sName = sName;
	tInfo.iValueType = iValueType;
	tInfo.iFlags = iFlags;
	tInfo.iDirtyFlags = iDirtyFlags;
	tInfo.pWidgetType = pType;
	(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
}

static void __xuiToolbarRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiToolbarRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.border.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.item.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.item.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.item.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.item.checked_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.item.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.focus.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.separator.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.icon.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.text.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.icon.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.separator.highlight_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.orientation", XUI_STYLE_VALUE_INT, iLayoutDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.item.width", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.item.height", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.separator.size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.group_gap", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.padding.x", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.padding.y", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.overflow.size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.border.width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.icon.size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiToolbarRegisterStyleProperty(pContext, pType, "toolbar.icon.gap", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
}

static int __xuiToolbarPreparePaint(xui_widget pWidget)
{
	xui_toolbar_data_t* pData;
	xui_proxy pProxy;
	int bChanged;
	int i;

	pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	bChanged = 0;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		bChanged |= xuiInternalSurfaceDependencySync(pProxy,
			pData->arrItems[i].pIcon, pData->arrIconDependencies, i);
	}
	if ( pData->tPointerOwner.bActive ) {
		xui_toolbar_resolved_t tResolved;
		int iRet;
		__xuiToolbarResolve(pWidget, pData, &tResolved);
		iRet = __xuiToolbarLayoutItems(pWidget, pData, &tResolved);
		if ( iRet != XUI_OK ) return iRet;
		/* Release may dispatch drag-leave. Let cache preparation recheck lifetime and resolve anew. */
		if ( __xuiToolbarPressInvalid(pData) ) return __xuiToolbarCancelPress(pWidget, pData);
	}
	return bChanged ? xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : XUI_OK;
}

XUI_API xui_widget_type xuiToolbarGetType(xui_context pContext)
{
	xui_widget_type pType;
	xui_widget_type_desc_t tDesc;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "toolbar");
	if ( pType != NULL ) {
		__xuiToolbarRegisterStyleProperties(pContext, pType);
		pType->onPreparePaint = __xuiToolbarPreparePaint;
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "toolbar";
	tDesc.pParent = xuiWidgetGetBaseType();
	/* Shared item icons can change without a widget mutation. */
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY |
		XUI_WIDGET_TYPE_PREPARE_FRAME_DEPENDENT;
	tDesc.iTypeDataSize = sizeof(xui_toolbar_data_t);
	tDesc.onInit = __xuiToolbarInit;
	tDesc.onDestroy = __xuiToolbarDestroy;
	tDesc.onContentMeasure = __xuiToolbarContentMeasure;
#if XUI_ENABLE_POPUP
	tDesc.onLayoutComplete = __xuiToolbarOverflowLayoutComplete;
#endif
	tDesc.onCacheRender = __xuiToolbarCacheRender;
	__xuiToolbarDefaultLayout(&tDesc.tLayout);
	__xuiToolbarDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) return NULL;
	__xuiToolbarRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiToolbarPreparePaint;
	static const size_t fontOffsets[] = {offsetof(xui_toolbar_data_t, pFont)};
	pType->pFontOffsets = fontOffsets;
	pType->iFontSlotCount = sizeof(fontOffsets) / sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;
	pType->onSurfaceSlots = __xuiToolbarSurfaceSlots;
	return pType;
}

XUI_API int xuiToolbarCreate(xui_context pContext, xui_widget* ppWidget, const xui_toolbar_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( !xuiInternalContextIsValid(pContext) || (ppWidget == NULL) || !__xuiToolbarDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	pType = xuiToolbarGetType(pContext);
	if ( pType == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiToolbarSetSelectOwned(xui_widget pWidget, xui_toolbar_select_proc onSelect, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onSelect, onSelect != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiToolbarSetSelect(xui_widget pWidget, xui_toolbar_select_proc onSelect, void* pUser)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onSelect) )
		return xuiToolbarSetSelectOwned(pWidget, onSelect, pUser, NULL);
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	return XUI_OK;
}

XUI_API int xuiToolbarSetContextMenuOwned(xui_widget pWidget, xui_toolbar_context_proc onContext, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t ownedUpdate={0};
    int ownedStatus=xuiInternalCallbackUpdateBegin(pWidget,&pData->onContext,onContext!=NULL,pUser,pOwner,&ownedUpdate);
    if(ownedStatus!=XUI_OK)return ownedStatus;
    pData->onContext = onContext;
	pData->pContextUser = pUser;
    xuiInternalCallbackUpdatePublish(&ownedUpdate);
	return xuiInternalCallbackUpdateEnd(&ownedUpdate,XUI_OK);
}

XUI_API int xuiToolbarSetContextMenu(xui_widget pWidget, xui_toolbar_context_proc onContext, void* pUser)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if(xuiInternalCallbackSlotOwned(pWidget,&pData->onContext))return xuiToolbarSetContextMenuOwned(pWidget,onContext,pUser,NULL);
    pData->onContext = onContext;
	pData->pContextUser = pUser;
	return XUI_OK;
}

static void __xuiToolbarApplyOverflow(xui_toolbar_data_t* pData, int bEnabled,
	float fButtonSize, xui_toolbar_overflow_proc onOverflow, void* pUser)
{
	pData->bOverflowEnabled = bEnabled;
	pData->tMetrics.fOverflowSize = fButtonSize;
	pData->onOverflow = onOverflow;
	pData->pOverflowUser = pUser;
	if ( !bEnabled ) {
		pData->bOverflowFocused = 0;
		pData->bOverflowActive = 0;
		if ( pData->iKeyboardTarget == XUI_TOOLBAR_TARGET_OVERFLOW ) pData->iKeyboardTarget = -1;
		pData->iOverflowFirst = -1;
		pData->iOverflowCount = 0;
		memset(&pData->tOverflowRect, 0, sizeof(pData->tOverflowRect));
	}
	__xuiToolbarMarkChanged(pData);
}

static int __xuiToolbarPreflightOverflow(xui_widget pWidget, void* pEnabled)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_STATE;
	if ( !*(const int*)pEnabled && pData->bOverflowActive ) {
		xui_context pContext = xuiWidgetGetContext(pWidget);
		int iRet = __xuiToolbarCancelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiToolbarGetData(pWidget) != pData || pContext->bCloseRequested ||
		     pContext->bDestroyPending || pContext->bDestroying ) return XUI_ERROR_INVALID_STATE;
	}
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiToolbarSetOverflowOwned(xui_widget pWidget, int bEnabled, float fButtonSize,
	xui_toolbar_overflow_proc onOverflow, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL || !__xuiToolbarMetricValid(fButtonSize) || fButtonSize <= 0.0f ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	int bNewEnabled = bEnabled ? 1 : 0;
	xui_callback_update_t tUpdate = {0};
	int iRet = xuiInternalCallbackUpdateBeginValidated(pWidget, &pData->onOverflow,
		onOverflow != NULL, pUser, pOwner, __xuiToolbarPreflightOverflow, &bNewEnabled, &tUpdate);
	if ( iRet != XUI_OK ) return iRet;
	__xuiToolbarApplyOverflow(pData, bNewEnabled, fButtonSize, onOverflow, pUser);
	xuiInternalCallbackUpdatePublish(&tUpdate);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiToolbarSetOverflow(xui_widget pWidget, int bEnabled, float fButtonSize, xui_toolbar_overflow_proc onOverflow, void* pUser)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_overflow_proc onOldOverflow;
	void* pOldOverflowUser;
	xui_rect_t tOldOverflowRect;
	float fOldOverflowSize;
	int bOldEnabled;
	int bOldFocused;
	int bOldActive;
	int iOldKeyboardTarget;
	int iOldFirst;
	int iOldCount;
	int iOldChangeCount;
	int bNewEnabled;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onOverflow) ) {
		return xuiToolbarSetOverflowOwned(pWidget, bEnabled, fButtonSize, onOverflow, pUser, NULL);
	}
	if ( !__xuiToolbarMetricValid(fButtonSize) || fButtonSize <= 0.0f ) return XUI_ERROR_INVALID_ARGUMENT;
	bNewEnabled = bEnabled ? 1 : 0;
	if ( pData->bOverflowEnabled == bNewEnabled && pData->tMetrics.fOverflowSize == fButtonSize &&
	     pData->onOverflow == onOverflow && pData->pOverflowUser == pUser ) return XUI_OK;
	if ( !bNewEnabled && pData->bOverflowActive ) {
		iRet = __xuiToolbarCancelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiToolbarGetData(pWidget) != pData ) return XUI_OK;
	}
	bOldEnabled = pData->bOverflowEnabled;
	bOldFocused = pData->bOverflowFocused;
	bOldActive = pData->bOverflowActive;
	iOldKeyboardTarget = pData->iKeyboardTarget;
	iOldFirst = pData->iOverflowFirst;
	iOldCount = pData->iOverflowCount;
	tOldOverflowRect = pData->tOverflowRect;
	fOldOverflowSize = pData->tMetrics.fOverflowSize;
	onOldOverflow = pData->onOverflow;
	pOldOverflowUser = pData->pOverflowUser;
	iOldChangeCount = pData->iChangeCount;
	__xuiToolbarApplyOverflow(pData, bNewEnabled, fButtonSize, onOverflow, pUser);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->bOverflowEnabled = bOldEnabled;
		pData->bOverflowFocused = bOldFocused;
		pData->bOverflowActive = bOldActive;
		pData->iKeyboardTarget = iOldKeyboardTarget;
		pData->iOverflowFirst = iOldFirst;
		pData->iOverflowCount = iOldCount;
		pData->tOverflowRect = tOldOverflowRect;
		pData->tMetrics.fOverflowSize = fOldOverflowSize;
		pData->onOverflow = onOldOverflow;
		pData->pOverflowUser = pOldOverflowUser;
		pData->iChangeCount = iOldChangeCount;
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return XUI_OK;
}

XUI_API int xuiToolbarIsOverflowEnabled(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	return (pData != NULL) ? pData->bOverflowEnabled : 0;
}

XUI_API int xuiToolbarSetItems(xui_widget pWidget, const xui_toolbar_item_t* pItems, int iCount)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_item_t arrNew[XUI_TOOLBAR_ITEM_CAPACITY];
	xui_toolbar_item_t arrOld[XUI_TOOLBAR_ITEM_CAPACITY];
	char* arrTexts[XUI_TOOLBAR_ITEM_CAPACITY] = {0};
	char* arrTooltips[XUI_TOOLBAR_ITEM_CAPACITY] = {0};
	char* arrOldTexts[XUI_TOOLBAR_ITEM_CAPACITY];
	char* arrOldTooltips[XUI_TOOLBAR_ITEM_CAPACITY];
    xui_surface_slot_update_t surfaces[XUI_TOOLBAR_ITEM_CAPACITY]={0};
    xui_surface* slots[XUI_TOOLBAR_ITEM_CAPACITY];
    xui_surface values[XUI_TOOLBAR_ITEM_CAPACITY];
	xui_rect_t tOldOverflowRect;
	int iOldCount;
	int iOldHover;
	int iOldActive;
	int iOldKeyboardTarget;
	int iOldOverflowFirst;
	int iOldOverflowCount;
	int iOldOverflowFocused;
	int iOldOverflowActive;
	int iOldChangeCount;
	int iRet;
	int i;

	if ( (pData == NULL) || (iCount < 0) || (iCount > XUI_TOOLBAR_ITEM_CAPACITY) || ((iCount > 0) && (pItems == NULL)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	for ( i = 0; i < iCount; i++ ) {
		if ( !__xuiToolbarItemValid(&pItems[i]) ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iItemCount == iCount ) {
		for ( i = 0; i < iCount; i++ ) {
			if ( !__xuiToolbarItemEqual(&pData->arrItems[i], &pItems[i]) ) break;
		}
		if ( i == iCount ) return XUI_OK;
	}
	if ( pData->iItemsGeneration >= (UINT64_MAX - XUI_TOOLBAR_ACCESSIBLE_OVERFLOW_ID) /
	     (XUI_TOOLBAR_ITEM_CAPACITY + 1u) ) return XUI_ERROR_INVALID_STATE;
	memset(arrNew, 0, sizeof(arrNew));
	for ( i = 0; i < iCount; i++ ) {
		arrNew[i] = pItems[i];
		memset(&arrNew[i].tRect, 0, sizeof(arrNew[i].tRect));
		if ( arrNew[i].iType == XUI_TOOLBAR_ITEM_SEPARATOR ) arrNew[i].iState = 0u;
		arrTexts[i] = __xuiToolbarCopyString(arrNew[i].sText);
		if ( __xuiToolbarStringValue(arrNew[i].sText)[0] != '\0' && arrTexts[i] == NULL ) goto out_of_memory;
		arrTooltips[i] = __xuiToolbarCopyString(arrNew[i].sTooltip);
		if ( __xuiToolbarStringValue(arrNew[i].sTooltip)[0] != '\0' && arrTooltips[i] == NULL ) goto out_of_memory;
		arrNew[i].sText = arrTexts[i] != NULL ? arrTexts[i] : "";
		arrNew[i].sTooltip = arrTooltips[i] != NULL ? arrTooltips[i] : "";
	}
    for(i=0;i<XUI_TOOLBAR_ITEM_CAPACITY;++i){slots[i]=&pData->arrItems[i].pIcon;values[i]=arrNew[i].pIcon;}
    iRet=xuiInternalSurfaceSlotsPrepare(pWidget,XUI_TOOLBAR_ITEM_CAPACITY,slots,values,surfaces);
    if(iRet!=XUI_OK)goto failed_new;
	__xuiToolbarDismissTooltip(pWidget);
	iRet = __xuiToolbarCancelPress(pWidget, pData);
	if ( iRet != XUI_OK ) goto failed_new;
	if ( __xuiToolbarGetData(pWidget) != pData ) goto abandoned_new;
	memcpy(arrOld, pData->arrItems, sizeof(arrOld));
	memcpy(arrOldTexts, pData->arrOwnedTexts, sizeof(arrOldTexts));
	memcpy(arrOldTooltips, pData->arrOwnedTooltips, sizeof(arrOldTooltips));
	iOldCount = pData->iItemCount;
	iOldHover = pData->iHover;
	iOldActive = pData->iActive;
	iOldKeyboardTarget = pData->iKeyboardTarget;
	iOldOverflowFirst = pData->iOverflowFirst;
	iOldOverflowCount = pData->iOverflowCount;
	iOldOverflowFocused = pData->bOverflowFocused;
	iOldOverflowActive = pData->bOverflowActive;
	tOldOverflowRect = pData->tOverflowRect;
	iOldChangeCount = pData->iChangeCount;
    iRet=xuiInternalSurfaceSlotsPublish(surfaces,XUI_TOOLBAR_ITEM_CAPACITY);
    if(iRet!=XUI_OK)goto failed_new;
	memcpy(pData->arrItems, arrNew, sizeof(arrNew));
	memcpy(pData->arrOwnedTexts, arrTexts, sizeof(arrTexts));
	memcpy(pData->arrOwnedTooltips, arrTooltips, sizeof(arrTooltips));
	pData->iItemCount = iCount;
	pData->iHover = -1;
	pData->iActive = -1;
	pData->iKeyboardTarget = -1;
	pData->bOverflowFocused = 0;
	pData->bOverflowActive = 0;
	pData->iOverflowFirst = -1;
	pData->iOverflowCount = 0;
	memset(&pData->tOverflowRect, 0, sizeof(pData->tOverflowRect));
	__xuiToolbarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
        /* All non-Surface fields are restored before the common transaction
         * restores every pointer and only then runs resource finalizers. */
        for(i=0;i<XUI_TOOLBAR_ITEM_CAPACITY;++i){
            xui_surface current=pData->arrItems[i].pIcon;
            pData->arrItems[i]=arrOld[i];pData->arrItems[i].pIcon=current;
        }
		memcpy(pData->arrOwnedTexts, arrOldTexts, sizeof(arrOldTexts));
		memcpy(pData->arrOwnedTooltips, arrOldTooltips, sizeof(arrOldTooltips));
		pData->iItemCount = iOldCount;
		pData->iHover = iOldHover;
		pData->iActive = iOldActive;
		pData->iKeyboardTarget = iOldKeyboardTarget;
		pData->iOverflowFirst = iOldOverflowFirst;
		pData->iOverflowCount = iOldOverflowCount;
		pData->bOverflowFocused = iOldOverflowFocused;
		pData->bOverflowActive = iOldOverflowActive;
		pData->tOverflowRect = tOldOverflowRect;
		pData->iChangeCount = iOldChangeCount;
		goto failed_new;
	}
#if defined(_WIN32)
	const uint64_t first_id = __xuiToolbarAccessibleFirstItemId(pData);
	xui_context pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
#endif
	++pData->iItemsGeneration;
	__xuiToolbarFreeCopiedItems(arrOldTexts, arrOldTooltips, iOldCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	if ( xuiGetFocusWidget(pWidget->pContext) == pWidget )
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
#if defined(_WIN32)
	if ( iOldCount > 0 ) xuiInternalNativeAccessibilityRetireVirtualNodes(pWidget, first_id, first_id + (uint64_t)iOldCount - 1);
#endif
	iRet = xuiInternalSurfaceSlotsEnd(surfaces,XUI_TOOLBAR_ITEM_CAPACITY,true,XUI_OK);
#if defined(_WIN32)
	xuiInternalOperationLeave(pContext);
#endif
	return iRet;

out_of_memory:
	iRet = XUI_ERROR_OUT_OF_MEMORY;
failed_new:
	__xuiToolbarFreeCopiedItems(arrTexts, arrTooltips, iCount);
	return xuiInternalSurfaceSlotsEnd(surfaces,XUI_TOOLBAR_ITEM_CAPACITY,false,iRet);
abandoned_new:
	__xuiToolbarFreeCopiedItems(arrTexts, arrTooltips, iCount);
	return xuiInternalSurfaceSlotsEnd(surfaces,XUI_TOOLBAR_ITEM_CAPACITY,false,XUI_OK);
}

XUI_API int xuiToolbarAddItem(xui_widget pWidget, const char* sText, int iType, int iValue)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_item_t arrItems[XUI_TOOLBAR_ITEM_CAPACITY];
	xui_toolbar_item_t* pItem;

	if ( (pData == NULL) || (pData->iItemCount >= XUI_TOOLBAR_ITEM_CAPACITY) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiToolbarItemTypeValid(iType) ) return XUI_ERROR_INVALID_ARGUMENT;
	memcpy(arrItems, pData->arrItems, sizeof(arrItems));
	pItem = &arrItems[pData->iItemCount];
	memset(pItem, 0, sizeof(*pItem));
	pItem->sText = (sText != NULL) ? sText : "";
	pItem->sTooltip = "";
	pItem->iType = iType;
	pItem->iValue = iValue;
	pItem->iState = (iType == XUI_TOOLBAR_ITEM_SEPARATOR) ? 0 : XUI_TOOLBAR_ITEM_ENABLED;
	return xuiToolbarSetItems(pWidget, arrItems, pData->iItemCount + 1);
}

XUI_API int xuiToolbarAddSeparator(xui_widget pWidget)
{
	return xuiToolbarAddItem(pWidget, "", XUI_TOOLBAR_ITEM_SEPARATOR, 0);
}

XUI_API int xuiToolbarClear(xui_widget pWidget)
{
	return xuiToolbarSetItems(pWidget, NULL, 0);
}

XUI_API int xuiToolbarGetItemCount(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	return (pData != NULL) ? pData->iItemCount : 0;
}

static const xui_toolbar_item_t* __xuiToolbarGetItem(xui_widget pWidget, int iIndex)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return NULL;
	return &pData->arrItems[iIndex];
}

XUI_API const xui_toolbar_item_t* xuiToolbarGetItem(xui_widget pWidget, int iIndex)
{
	return __xuiToolbarGetItem(pWidget, iIndex);
}

XUI_API int xuiToolbarGetItemDescriptor(xui_widget pWidget, int iIndex, xui_toolbar_item_t* pItem)
{
	if ( pItem == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	const xui_toolbar_item_t* pStored = __xuiToolbarGetItem(pWidget, iIndex);
	if ( pStored == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pItem = *pStored;
	return XUI_OK;
}

XUI_API xui_rect_t xuiToolbarGetItemRect(xui_widget pWidget, int iIndex)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_resolved_t tResolved;
	xui_rect_t tEmpty;

	memset(&tEmpty, 0, sizeof(tEmpty));
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return tEmpty;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	if ( __xuiToolbarLayoutItems(pWidget, pData, &tResolved) != XUI_OK ) return tEmpty;
	return pData->arrItems[iIndex].tRect;
}

XUI_API int xuiToolbarGetItemAt(xui_widget pWidget, float fX, float fY)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_resolved_t tResolved;
	if ( pData == NULL ) return -1;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	if ( __xuiToolbarLayoutItems(pWidget, pData, &tResolved) != XUI_OK ) return -1;
	return __xuiToolbarIndexAt(pData, fX, fY);
}

XUI_API int xuiToolbarSetOrientation(xui_widget pWidget, int iOrientation)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_metrics_t tMetrics;
	if ( (pData == NULL) || !__xuiToolbarOrientationValid(iOrientation) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tMetrics.iOrientation == iOrientation ) return XUI_OK;
	tMetrics = pData->tMetrics;
	tMetrics.iOrientation = iOrientation;
	return xuiToolbarSetMetrics(pWidget, &tMetrics);
}

XUI_API int xuiToolbarGetOrientation(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	return (pData != NULL) ? pData->tMetrics.iOrientation : XUI_ORIENTATION_HORIZONTAL;
}

XUI_API int xuiToolbarSetItemSize(xui_widget pWidget, float fWidth, float fHeight, float fSeparatorSize)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_metrics_t tMetrics;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !isfinite(fWidth) || !isfinite(fHeight) || !isfinite(fSeparatorSize) ||
	     fWidth <= 0.0f || fHeight <= 0.0f || fSeparatorSize <= 0.0f ) return XUI_ERROR_INVALID_ARGUMENT;
	tMetrics = pData->tMetrics;
	tMetrics.fItemWidth = fWidth;
	tMetrics.fItemHeight = fHeight;
	tMetrics.fSeparatorSize = fSeparatorSize;
	return xuiToolbarSetMetrics(pWidget, &tMetrics);
}

XUI_API int xuiToolbarSetItemGroup(xui_widget pWidget, int iIndex, int iGroup)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	int iOldGroup;
	int iOldChangeCount;
	int iRet;
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) || iGroup < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrItems[iIndex].iGroup == iGroup ) return XUI_OK;
	iOldGroup = pData->arrItems[iIndex].iGroup;
	iOldChangeCount = pData->iChangeCount;
	pData->arrItems[iIndex].iGroup = iGroup;
	__xuiToolbarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->arrItems[iIndex].iGroup = iOldGroup;
		pData->iChangeCount = iOldChangeCount;
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return XUI_OK;
}

XUI_API int xuiToolbarGetItemGroup(xui_widget pWidget, int iIndex)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return 0;
	return pData->arrItems[iIndex].iGroup;
}

XUI_API int xuiToolbarSetItemTooltip(xui_widget pWidget, int iIndex, const char* sText)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	const char* sValue = (sText != NULL) ? sText : "";
	char* sCopy;
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrItems[iIndex].sTooltip != NULL && strcmp(pData->arrItems[iIndex].sTooltip, sValue) == 0 ) return XUI_OK;
	sCopy = __xuiToolbarCopyString(sValue);
	if ( sValue[0] != '\0' && sCopy == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	__xuiToolbarDismissTooltip(pWidget);
	xrtFree(pData->arrOwnedTooltips[iIndex]);
	pData->arrOwnedTooltips[iIndex] = sCopy;
	pData->arrItems[iIndex].sTooltip = sCopy != NULL ? sCopy : "";
	__xuiToolbarMarkChanged(pData);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API const char* xuiToolbarGetItemTooltip(xui_widget pWidget, int iIndex)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return "";
	return (pData->arrItems[iIndex].sTooltip != NULL) ? pData->arrItems[iIndex].sTooltip : "";
}

XUI_API const char* xuiToolbarGetHoverTooltip(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_resolved_t tResolved;
	if ( pData == NULL ) return "";
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	if ( __xuiToolbarLayoutItems(pWidget, pData, &tResolved) != XUI_OK ) return "";
	if ( !__xuiToolbarItemVisible(pData, pData->iHover) ) return "";
	return xuiToolbarGetItemTooltip(pWidget, pData->iHover);
}

static int __xuiToolbarSetItemEnabled(xui_widget pWidget, xui_toolbar_data_t* pData,
	int iIndex, int bEnabled)
{
	uint32_t iOldState;
	int bWasEnabled;
	int iOldHover;
	int iOldActive;
	int iOldKeyboardTarget;
	int iOldChangeCount;
	int iRet;
	if ( (iIndex < 0) || (iIndex >= pData->iItemCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrItems[iIndex].iType == XUI_TOOLBAR_ITEM_SEPARATOR ) return XUI_OK;
	bWasEnabled = (pData->arrItems[iIndex].iState & XUI_TOOLBAR_ITEM_ENABLED) != 0;
	if ( bWasEnabled == (bEnabled != 0) ) return XUI_OK;
	if ( !bEnabled && pData->iActive == iIndex ) {
		const uint64_t iItemsGeneration = pData->iItemsGeneration;
		iRet = __xuiToolbarCancelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		/* Synchronous drag-leave can retire the toolbar or replace the item list. */
		if ( xuiInternalContextDestroyPending(xuiWidgetGetContext(pWidget)) ||
		     __xuiToolbarGetData(pWidget) != pData ||
		     pData->iItemsGeneration != iItemsGeneration ) return XUI_OK;
	}
	if ( !bEnabled && pData->iHover == iIndex ) {
		__xuiToolbarDismissTooltip(pWidget);
	}
	const bool bFocused = xuiGetFocusWidget(pWidget->pContext) == pWidget;
	const int iOldEffective = bFocused ? __xuiToolbarKeyboardTarget(pData) : -1;
	iOldState = pData->arrItems[iIndex].iState;
	iOldHover = pData->iHover;
	iOldActive = pData->iActive;
	iOldKeyboardTarget = pData->iKeyboardTarget;
	iOldChangeCount = pData->iChangeCount;
	if ( bEnabled ) pData->arrItems[iIndex].iState |= XUI_TOOLBAR_ITEM_ENABLED;
	else {
		pData->arrItems[iIndex].iState &= ~XUI_TOOLBAR_ITEM_ENABLED;
		if ( pData->iHover == iIndex ) pData->iHover = -1;
		if ( pData->iActive == iIndex ) pData->iActive = -1;
		if ( pData->iKeyboardTarget == iIndex ) pData->iKeyboardTarget = -1;
	}
	__xuiToolbarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->arrItems[iIndex].iState = iOldState;
		pData->iHover = iOldHover;
		pData->iActive = iOldActive;
		pData->iKeyboardTarget = iOldKeyboardTarget;
		pData->iChangeCount = iOldChangeCount;
		return iRet;
	}
	xuiInternalAccessibilityQueueItemStateChange(pWidget);
	if ( bFocused && iOldEffective != __xuiToolbarKeyboardTarget(pData) )
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
#if defined(_WIN32)
	if ( __xuiToolbarCanInteract(pWidget) ) {
		const uint64_t generation = pData->iItemsGeneration;
		xuiInternalNativeAccessibilityNotifyVirtualEnabledState(pWidget,
			__xuiToolbarAccessibleFirstItemId(pData) + (uint64_t)iIndex, bWasEnabled, bEnabled != 0);
		if ( __xuiToolbarGetData(pWidget) != pData || pData->iItemsGeneration != generation ||
		     xuiInternalContextDestroyPending(xuiWidgetGetContext(pWidget)) ) return XUI_OK;
	}
#endif
#if XUI_ENABLE_POPUP
	/* The open menu may have copied the old state; retire it before the next input. */
	return __xuiToolbarCheckOverflowPopup(pWidget, pData, iIndex);
#else
	return XUI_OK;
#endif
}

XUI_API int xuiToolbarSetItemEnabled(xui_widget pWidget, int iIndex, int bEnabled)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	int iRet = __xuiToolbarSetItemEnabled(pWidget, pData, iIndex, bEnabled);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiToolbarIsItemEnabled(xui_widget pWidget, int iIndex)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return 0;
	return __xuiToolbarItemInteractive(&pData->arrItems[iIndex]);
}

XUI_API int xuiToolbarSetItemChecked(xui_widget pWidget, int iIndex, int bChecked)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	uint32_t iOldState;
	int iOldChangeCount;
	int iRet;
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrItems[iIndex].iType == XUI_TOOLBAR_ITEM_SEPARATOR ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( ((pData->arrItems[iIndex].iState & XUI_TOOLBAR_ITEM_CHECKED) != 0) == (bChecked != 0) ) return XUI_OK;
	iOldState = pData->arrItems[iIndex].iState;
	iOldChangeCount = pData->iChangeCount;
	if ( bChecked ) pData->arrItems[iIndex].iState |= XUI_TOOLBAR_ITEM_CHECKED;
	else pData->arrItems[iIndex].iState &= ~XUI_TOOLBAR_ITEM_CHECKED;
	__xuiToolbarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->arrItems[iIndex].iState = iOldState;
		pData->iChangeCount = iOldChangeCount;
		return iRet;
	}
	__xuiToolbarNotifyChecked(pWidget, pData, iIndex);
	return XUI_OK;
}

XUI_API int xuiToolbarGetItemChecked(xui_widget pWidget, int iIndex)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return 0;
	return (pData->arrItems[iIndex].iState & XUI_TOOLBAR_ITEM_CHECKED) != 0;
}

XUI_API int xuiToolbarSetItemIcon(xui_widget pWidget, int iIndex, xui_surface pIcon, xui_rect_t tSrc)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_rect_t tOldSrc;
	int iOldChangeCount;
	int iRet;
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ||
	     !__xuiToolbarRectNonnegative(tSrc) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrItems[iIndex].pIcon == pIcon && __xuiToolbarRectEqual(pData->arrItems[iIndex].tIconSrc, tSrc) ) return XUI_OK;
	tOldSrc = pData->arrItems[iIndex].tIconSrc;
	iOldChangeCount = pData->iChangeCount;
    xui_surface_slot_update_t surface={.widget=pWidget};
    iRet=xuiInternalSurfaceSlotBegin(pWidget->pContext,&pData->arrItems[iIndex].pIcon,pIcon,pWidget->bTypeInitialized!=0,&surface);
    if(iRet!=XUI_OK)return iRet;
	pData->arrItems[iIndex].tIconSrc = tSrc;
	__xuiToolbarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->arrItems[iIndex].tIconSrc = tOldSrc;
		pData->iChangeCount = iOldChangeCount;
		return xuiInternalSurfaceSlotEnd(&surface,false,iRet);
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return xuiInternalSurfaceSlotEnd(&surface,true,XUI_OK);
}

XUI_API int xuiToolbarGetHoverIndex(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	return (pData != NULL) ? pData->iHover : -1;
}

XUI_API int xuiToolbarSetHoverIndex(xui_widget pWidget, int iIndex)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_resolved_t tResolved;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	iRet = __xuiToolbarLayoutItems(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiToolbarItemAvailable(pData, iIndex) ) iIndex = -1;
	return __xuiToolbarSetTargets(pWidget, pData, iIndex, iIndex);
}

XUI_API int xuiToolbarGetActiveIndex(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	return (pData != NULL) ? pData->iActive : -1;
}

XUI_API int xuiToolbarGetOverflowFirst(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_resolved_t tResolved;
	if ( pData == NULL ) return -1;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	if ( __xuiToolbarLayoutItems(pWidget, pData, &tResolved) != XUI_OK ) return -1;
	return pData->iOverflowFirst;
}

XUI_API int xuiToolbarGetOverflowCount(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_resolved_t tResolved;
	if ( pData == NULL ) return 0;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	if ( __xuiToolbarLayoutItems(pWidget, pData, &tResolved) != XUI_OK ) return 0;
	return pData->iOverflowCount;
}

XUI_API xui_rect_t xuiToolbarGetOverflowRect(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_resolved_t tResolved;
	xui_rect_t tEmpty;
	memset(&tEmpty, 0, sizeof(tEmpty));
	if ( pData == NULL ) return tEmpty;
	__xuiToolbarResolve(pWidget, pData, &tResolved);
	if ( __xuiToolbarLayoutItems(pWidget, pData, &tResolved) != XUI_OK ) return tEmpty;
	return pData->tOverflowRect;
}

XUI_API int xuiToolbarSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	int iOldChangeCount;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	iOldChangeCount = pData->iChangeCount;
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	__xuiToolbarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		if(xuiInternalFontSlotRestore(&fontUpdate)!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
		pData->iChangeCount = iOldChangeCount;
	}
	return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
}

XUI_API xui_font xuiToolbarGetFont(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( pData == NULL ) return NULL;
	return (pData->pFont != NULL) ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

XUI_API int xuiToolbarSetMetrics(xui_widget pWidget, const xui_toolbar_metrics_t* pMetrics)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_metrics_t tNew;
	xui_toolbar_metrics_t tOld;
	int iOldChangeCount;
	int iRet;
	if ( (pData == NULL) || !__xuiToolbarMetricsValid(pMetrics) ) return XUI_ERROR_INVALID_ARGUMENT;
	tNew = *pMetrics;
	tNew.iSize = sizeof(tNew);
	if ( __xuiToolbarMetricsEqual(&pData->tMetrics, &tNew) ) return XUI_OK;
	tOld = pData->tMetrics;
	iOldChangeCount = pData->iChangeCount;
	pData->tMetrics = tNew;
	__xuiToolbarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->tMetrics = tOld;
		pData->iChangeCount = iOldChangeCount;
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return XUI_OK;
}

XUI_API int xuiToolbarGetMetrics(xui_widget pWidget, xui_toolbar_metrics_t* pMetrics)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( (pData == NULL) || (pMetrics == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pMetrics = pData->tMetrics;
	pMetrics->iSize = sizeof(*pMetrics);
	return XUI_OK;
}

XUI_API int xuiToolbarSetColors(xui_widget pWidget, const xui_toolbar_colors_t* pColors)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	xui_toolbar_colors_t tNew;
	xui_toolbar_colors_t tOld;
	int iOldChangeCount;
	int iRet;
	if ( (pData == NULL) || !__xuiToolbarColorsValid(pColors) ) return XUI_ERROR_INVALID_ARGUMENT;
	tNew = *pColors;
	tNew.iSize = sizeof(tNew);
	if ( __xuiToolbarColorsEqual(&pData->tColors, &tNew) ) return XUI_OK;
	tOld = pData->tColors;
	iOldChangeCount = pData->iChangeCount;
	pData->tColors = tNew;
	__xuiToolbarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->tColors = tOld;
		pData->iChangeCount = iOldChangeCount;
	}
	return iRet;
}

XUI_API int xuiToolbarGetColors(xui_widget pWidget, xui_toolbar_colors_t* pColors)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	if ( (pData == NULL) || (pColors == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pColors = pData->tColors;
	pColors->iSize = sizeof(*pColors);
	return XUI_OK;
}

XUI_API uint32_t xuiToolbarGetState(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	uint32_t iState;
	if ( pData == NULL ) return XUI_WIDGET_STATE_DISABLED;
	iState = xuiWidgetGetInputState(pWidget);
	if ( pData->bOverflowActive && pData->bOverflowFocused ) iState |= XUI_TOOLBAR_STATE_OVERFLOW_ACTIVE;
	return iState;
}

XUI_API int xuiToolbarGetSelectCount(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	return (pData != NULL) ? pData->iSelectCount : 0;
}

XUI_API int xuiToolbarGetOverflowSelectCount(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	return (pData != NULL) ? pData->iOverflowSelectCount : 0;
}

XUI_API int xuiToolbarGetChangeCount(xui_widget pWidget)
{
	xui_toolbar_data_t* pData = __xuiToolbarGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
