#include "xui_config.h"
#if XUI_ENABLE_BREADCRUMB
#include "xui_internal.h"
#include "xui_pointer_press_internal.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#define XUI_BREADCRUMB_DEFAULT_H	32.0f
#define XUI_BREADCRUMB_DEFAULT_GAP	8.0f
#define XUI_BREADCRUMB_DEFAULT_PAD_X	0.0f
#define XUI_BREADCRUMB_DEFAULT_PAD_Y	4.0f
#define XUI_BREADCRUMB_DEFAULT_ICON	12.0f

typedef struct xui_breadcrumb_runtime_item_t {
	char* sText;
	int bClickable;
	int iValue;
	xui_vec2_t tMeasuredText;
	xui_rect_t tRect;
	xui_rect_t tSeparatorRect;
	int bMeasureDirty;
} xui_breadcrumb_runtime_item_t;

typedef struct xui_breadcrumb_metrics_t {
	xui_font pFont;
	float fIconSize;
	float fGap;
	float fPaddingX;
	float fPaddingY;
} xui_breadcrumb_metrics_t;

typedef struct xui_breadcrumb_colors_t {
	uint32_t iTextColor;
	uint32_t iHoverTextColor;
	uint32_t iActiveTextColor;
	uint32_t iDisabledTextColor;
	uint32_t iSeparatorColor;
	uint32_t iBackgroundColor;
} xui_breadcrumb_colors_t;

typedef struct xui_breadcrumb_data_t {
	xui_breadcrumb_runtime_item_t arrItems[XUI_BREADCRUMB_MAX_ITEMS];
	int iItemCount;
	char* sSeparator;
	xui_surface pSeparatorIcon;
	xui_rect_t tSeparatorIconSrc;
	xui_font pFont;
	xui_breadcrumb_click_proc onClick;
	void* pClickUser;
	xui_breadcrumb_context_proc onContext;
	void* pContextUser;
	uint32_t iTextColor;
	uint32_t iHoverTextColor;
	uint32_t iActiveTextColor;
	uint32_t iDisabledTextColor;
	uint32_t iSeparatorColor;
	uint32_t iBackgroundColor;
	uint32_t iSeparatorIconGeneration;
	float fSeparatorIconSize;
	float fGap;
	float fPaddingX;
	float fPaddingY;
	xui_vec2_t tMeasuredSeparator;
	xui_font pMeasuredFont;
	uint32_t iMeasureDpiGeneration;
	uint32_t iItemsRevision;
	xui_rect_t tArrangedContent;
	xui_breadcrumb_metrics_t tArrangedMetrics;
	float fArrangedSeparatorWidth;
	int iHoverIndex;
	int iActiveIndex;
	int iFocusIndex;
	int iCachedFocusIndex;
	int iActiveKey;
	int iClickCount;
	xui_pointer_owner_t tPointerOwner;
	int bMeasureEnvironmentValid;
	int bSeparatorMeasureDirty;
	int bSeparatorIconGenerationValid;
	int bGeometryValid;
} xui_breadcrumb_data_t;

static int __xuiBreadcrumbInvokeOwnedContextMenu(xui_widget widget,xui_breadcrumb_data_t* data,
    xui_breadcrumb_context_proc callback,void* user,int index,int value,float x,float y)
{
    xui_callback_snapshot_t snapshot={0};
    if(widget->pEventOwners && widget->pEventOwners->pBindings &&
       xuiInternalCallbackSnapshotBeginReported(widget,&data->onContext,&user,&snapshot)!=XUI_OK)return XUI_ERROR_CALLBACK_FAILED;
    int result=callback(widget,index,value,x,y,user);
    return xuiInternalCallbackSnapshotEnd(&snapshot,result);
}


/* The full native operation keeps widget/item storage alive after the thunk. */
static void __xuiBreadcrumbInvokeOwnedClick(xui_widget widget,xui_breadcrumb_data_t* data,xui_breadcrumb_click_proc callback,void* user,int index,int value)
{
    xui_callback_snapshot_t snapshot={0};
    if(widget->pEventOwners && widget->pEventOwners->pBindings &&
       xuiInternalCallbackSnapshotBeginReported(widget,&data->onClick,&user,&snapshot)!=XUI_OK)return;
    callback(widget,index,value,user);
    (void)xuiInternalCallbackSnapshotEnd(&snapshot,XUI_OK);
}


static int __xuiBreadcrumbAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static int __xuiBreadcrumbMetricValid(float fValue)
{
	return isfinite(fValue) && fValue >= 0.0f &&
		fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiBreadcrumbCoordinateValid(float fValue)
{
	return isfinite(fValue) && fValue >= -XUI_CONTEXT_MAX_VIEWPORT &&
		fValue <= XUI_CONTEXT_MAX_VIEWPORT;
}

static int __xuiBreadcrumbSourceRectValid(xui_rect_t tRect)
{
	if ( !__xuiBreadcrumbCoordinateValid(tRect.fX) ||
	     !__xuiBreadcrumbCoordinateValid(tRect.fY) ||
	     !__xuiBreadcrumbMetricValid(tRect.fW) ||
	     !__xuiBreadcrumbMetricValid(tRect.fH) ) {
		return 0;
	}
	return (tRect.fW == 0.0f) == (tRect.fH == 0.0f);
}

static int __xuiBreadcrumbRectEqual(xui_rect_t tA, xui_rect_t tB)
{
	return tA.fX == tB.fX && tA.fY == tB.fY &&
		tA.fW == tB.fW && tA.fH == tB.fH;
}

static int __xuiBreadcrumbStringEqual(const char* sA, const char* sB)
{
	if ( sA == NULL ) sA = "";
	if ( sB == NULL ) sB = "";
	return strcmp(sA, sB) == 0;
}

static int __xuiBreadcrumbDescValid(const xui_breadcrumb_desc_t* pDesc)
{
	if ( pDesc == NULL ) return 1;
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) return 0;
	if ( (pDesc->iItemCount < 0) || (pDesc->iItemCount > XUI_BREADCRUMB_MAX_ITEMS) ) return 0;
	if ( (pDesc->iItemCount > 0) && (pDesc->pItems == NULL) ) return 0;
	if ( !__xuiBreadcrumbMetricValid(pDesc->fSeparatorIconSize) ||
	     !__xuiBreadcrumbMetricValid(pDesc->fGap) ||
	     !__xuiBreadcrumbMetricValid(pDesc->fPaddingX) ||
	     !__xuiBreadcrumbMetricValid(pDesc->fPaddingY) ) {
		return 0;
	}
	if ( !__xuiBreadcrumbSourceRectValid(pDesc->tSeparatorIconSrc) ) {
		return 0;
	}
	return 1;
}

static int __xuiBreadcrumbStringSet(char** psText, const char* sText)
{
	char* sNew;

	if ( psText == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sText == NULL ) sText = "";
	sNew = xrtStrDup(sText);
	if ( sNew == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( *psText != NULL ) xrtFree(*psText);
	*psText = sNew;
	return XUI_OK;
}

static void __xuiBreadcrumbClearItemsData(xui_breadcrumb_data_t* pData)
{
	int i;

	if ( pData == NULL ) return;
	for ( i = 0; i < XUI_BREADCRUMB_MAX_ITEMS; i++ ) {
		if ( pData->arrItems[i].sText != NULL ) {
			xrtFree(pData->arrItems[i].sText);
			pData->arrItems[i].sText = NULL;
		}
		pData->arrItems[i].bClickable = 0;
		pData->arrItems[i].iValue = 0;
		pData->arrItems[i].tMeasuredText = (xui_vec2_t){0.0f, 0.0f};
		pData->arrItems[i].tRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
		pData->arrItems[i].tSeparatorRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
		pData->arrItems[i].bMeasureDirty = 1;
	}
	pData->iItemCount = 0;
	pData->bGeometryValid = 0;
	pData->iHoverIndex = -1;
	pData->iActiveIndex = -1;
	pData->iFocusIndex = -1;
	pData->iActiveKey = 0;
}

static int __xuiBreadcrumbHasClickableItem(const xui_breadcrumb_data_t* pData)
{
	int i;

	if ( pData == NULL ) return 0;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( pData->arrItems[i].bClickable ) return 1;
	}
	return 0;
}

static int __xuiBreadcrumbItemFocusable(const xui_breadcrumb_data_t* pData, int iIndex)
{
	if ( pData == NULL || iIndex < 0 || iIndex >= pData->iItemCount ) return 0;
	return pData->arrItems[iIndex].bClickable ||
		(pData->onContext != NULL && !__xuiBreadcrumbHasClickableItem(pData));
}

static int __xuiBreadcrumbStep(const xui_breadcrumb_data_t* pData, int iIndex, int iStep)
{
	int bContextOnly = pData->onContext != NULL && !__xuiBreadcrumbHasClickableItem(pData);

	for ( iIndex += iStep; iIndex >= 0 && iIndex < pData->iItemCount; iIndex += iStep ) {
		if ( pData->arrItems[iIndex].bClickable || bContextOnly ) return iIndex;
	}
	return -1;
}

static int __xuiBreadcrumbSyncFocus(xui_widget pWidget, xui_breadcrumb_data_t* pData,
	uint32_t iDirtyFlags)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	int iFirst;
	int iOldFocus = pData->iFocusIndex;
	int iRet = XUI_OK;
	pData->iActiveIndex = -1;
	pData->iActiveKey = 0;
	xuiInternalOperationEnter(pContext);
	(void)xuiWidgetInvalidate(pWidget, iDirtyFlags);
	(void)xuiInternalPointerOwnerCancel(pContext, pWidget, &pData->tPointerOwner);
	/* Cancellation and blur callbacks can destroy the control or its context. */
	if ( xuiInternalWidgetIsValid(pWidget) && !xuiInternalContextDestroyPending(pContext) ) {
		iFirst = __xuiBreadcrumbStep(pData, -1, 1);
		if ( !__xuiBreadcrumbItemFocusable(pData, pData->iFocusIndex) ) pData->iFocusIndex = iFirst;
		if ( pData->iFocusIndex != iOldFocus ) {
			xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		}
		(void)xuiWidgetSetTabStop(pWidget, iFirst >= 0);
		iRet = xuiWidgetSetFocusable(pWidget, iFirst >= 0);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiBreadcrumbSetItemsData(xui_breadcrumb_data_t* pData, const xui_breadcrumb_item_t* pItems, int iItemCount)
{
	char* arrNew[XUI_BREADCRUMB_MAX_ITEMS];
	int i;
	int j;

	if ( (pData == NULL) || (iItemCount < 0) || (iItemCount > XUI_BREADCRUMB_MAX_ITEMS) ||
	     ((iItemCount > 0) && (pItems == NULL)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(arrNew, 0, sizeof(arrNew));
	for ( i = 0; i < iItemCount; i++ ) {
		const char* sText = (pItems != NULL && pItems[i].sText != NULL) ? pItems[i].sText : "";
		arrNew[i] = xrtStrDup(sText);
		if ( arrNew[i] == NULL ) {
			for ( j = 0; j < i; j++ ) xrtFree(arrNew[j]);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	__xuiBreadcrumbClearItemsData(pData);
	for ( i = 0; i < iItemCount; i++ ) {
		pData->arrItems[i].sText = arrNew[i];
		pData->arrItems[i].bClickable = (pItems != NULL && pItems[i].bClickable) ? 1 : 0;
		pData->arrItems[i].iValue = (pItems != NULL) ? pItems[i].iValue : 0;
	}
	pData->iItemCount = iItemCount;
	pData->iItemsRevision++;
	return XUI_OK;
}

static int __xuiBreadcrumbItemsEqual(const xui_breadcrumb_data_t* pData,
	const xui_breadcrumb_item_t* pItems, int iItemCount)
{
	int i;

	if ( (pData == NULL) || (iItemCount < 0) ||
	     (iItemCount > XUI_BREADCRUMB_MAX_ITEMS) ||
	     ((iItemCount > 0) && (pItems == NULL)) ||
	     (pData->iItemCount != iItemCount) ) {
		return 0;
	}
	for ( i = 0; i < iItemCount; i++ ) {
		if ( !__xuiBreadcrumbStringEqual(pData->arrItems[i].sText, pItems[i].sText) ||
		     (pData->arrItems[i].bClickable != (pItems[i].bClickable ? 1 : 0)) ||
		     (pData->arrItems[i].iValue != pItems[i].iValue) ) {
			return 0;
		}
	}
	return 1;
}

static xui_breadcrumb_data_t* __xuiBreadcrumbGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return NULL;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "breadcrumb");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) return NULL;
	return (xui_breadcrumb_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiBreadcrumbWidgetAlive(xui_widget pWidget, const xui_breadcrumb_data_t* pData)
{
	xui_context pContext;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext) &&
		__xuiBreadcrumbGetData(pWidget) == pData;
}

static int __xuiBreadcrumbCanInteract(xui_widget pWidget)
{
	return xuiWidgetGetEffectiveEnabled(pWidget) && xuiWidgetGetEffectiveVisible(pWidget);
}

static int __xuiBreadcrumbReadSurfaceGeneration(xui_widget pWidget, xui_surface pSurface, uint32_t* pGeneration)
{
	xui_proxy pProxy;

	if ( (pWidget == NULL) || (pSurface == NULL) || (pGeneration == NULL) ) return 0;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	return (pProxy != NULL) && (pProxy->surfaceGetGeneration != NULL) &&
		(pProxy->surfaceGetGeneration(pProxy, pSurface, pGeneration) == XUI_OK);
}

static int __xuiBreadcrumbCancelPress(xui_widget pWidget, xui_breadcrumb_data_t* pData)
{
	xui_context pContext;
	int iRet = XUI_OK;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	pData->iActiveIndex = -1;
	pData->iActiveKey = 0;
	xuiInternalOperationEnter(pContext);
	(void)xuiInternalPointerOwnerCancel(pContext, pWidget, &pData->tPointerOwner);
	if ( xuiInternalWidgetIsValid(pWidget) ) {
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	} else {
		iRet = XUI_ERROR_INVALID_ARGUMENT;
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiBreadcrumbStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
{
	xui_style_property_t tProperty;
	int iRet;

	if ( (pWidget == NULL) || (sName == NULL) || (pColor == NULL) ) return 0;
	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR) ) {
		*pColor = tProperty.tValue.iColor;
		return 1;
	}
	return 0;
}

static int __xuiBreadcrumbStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	if ( (pWidget == NULL) || (sName == NULL) || (pValue == NULL) ) return 0;
	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) &&
	     __xuiBreadcrumbMetricValid(tProperty.tValue.fFloat) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static xui_font __xuiBreadcrumbStyleFont(xui_widget pWidget, xui_font pBaseFont)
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

static xui_breadcrumb_metrics_t __xuiBreadcrumbResolveMetrics(xui_widget pWidget, const xui_breadcrumb_data_t* pData)
{
	xui_breadcrumb_metrics_t tMetrics = {pData->pFont, pData->fSeparatorIconSize,
		pData->fGap, pData->fPaddingX, pData->fPaddingY};
	if ( tMetrics.pFont == NULL ) tMetrics.pFont = xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
	tMetrics.pFont = __xuiBreadcrumbStyleFont(pWidget, tMetrics.pFont);
	(void)__xuiBreadcrumbStyleFloat(pWidget, "breadcrumb.gap", &tMetrics.fGap);
	(void)__xuiBreadcrumbStyleFloat(pWidget, "breadcrumb.padding_x", &tMetrics.fPaddingX);
	(void)__xuiBreadcrumbStyleFloat(pWidget, "breadcrumb.padding_y", &tMetrics.fPaddingY);
	(void)__xuiBreadcrumbStyleFloat(pWidget, "breadcrumb.separator.icon_size", &tMetrics.fIconSize);
	if ( tMetrics.fIconSize <= 0.0f ) tMetrics.fIconSize = XUI_BREADCRUMB_DEFAULT_ICON;
	return tMetrics;
}

static xui_breadcrumb_colors_t __xuiBreadcrumbResolveColors(xui_widget pWidget, const xui_breadcrumb_data_t* pData)
{
	xui_breadcrumb_colors_t tColors = {pData->iTextColor, pData->iHoverTextColor,
		pData->iActiveTextColor, pData->iDisabledTextColor, pData->iSeparatorColor, pData->iBackgroundColor};
	(void)__xuiBreadcrumbStyleColor(pWidget, "breadcrumb.text.color", &tColors.iTextColor);
	(void)__xuiBreadcrumbStyleColor(pWidget, "breadcrumb.text.hover_color", &tColors.iHoverTextColor);
	(void)__xuiBreadcrumbStyleColor(pWidget, "breadcrumb.text.active_color", &tColors.iActiveTextColor);
	(void)__xuiBreadcrumbStyleColor(pWidget, "breadcrumb.text.disabled_color", &tColors.iDisabledTextColor);
	(void)__xuiBreadcrumbStyleColor(pWidget, "breadcrumb.separator.color", &tColors.iSeparatorColor);
	(void)__xuiBreadcrumbStyleColor(pWidget, "breadcrumb.background.color", &tColors.iBackgroundColor);
	return tColors;
}

static const char* __xuiBreadcrumbItemText(const xui_breadcrumb_data_t* pData, int iIndex)
{
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) || (pData->arrItems[iIndex].sText == NULL) ) {
		return "";
	}
	return pData->arrItems[iIndex].sText;
}

static const char* __xuiBreadcrumbSeparator(const xui_breadcrumb_data_t* pData)
{
	if ( (pData == NULL) || (pData->sSeparator == NULL) || (pData->sSeparator[0] == '\0') ) {
		return "/";
	}
	return pData->sSeparator;
}

static xui_vec2_t __xuiBreadcrumbMeasureText(xui_proxy pProxy, xui_font pFont, const char* sText)
{
	xui_vec2_t tSize;
	double fFallbackWidth;

	tSize = (xui_vec2_t){0.0f, 16.0f};
	if ( (pProxy != NULL) && (pProxy->textMeasure != NULL) && (pFont != NULL) && (sText != NULL) ) {
		if ( pProxy->textMeasure(pProxy, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, &tSize) == XUI_OK &&
		     isfinite(tSize.fX) && isfinite(tSize.fY) ) {
			if ( tSize.fX < 0.0f ) tSize.fX = 0.0f;
			if ( tSize.fX > XUI_LAYOUT_UNBOUNDED ) tSize.fX = XUI_LAYOUT_UNBOUNDED;
			if ( tSize.fY < 1.0f ) tSize.fY = 16.0f;
			if ( tSize.fY > XUI_LAYOUT_UNBOUNDED ) tSize.fY = XUI_LAYOUT_UNBOUNDED;
			return tSize;
		}
	}
	tSize = (xui_vec2_t){0.0f, 16.0f};
	if ( sText != NULL ) {
		fFallbackWidth = (double)strlen(sText) * 8.0;
		if ( fFallbackWidth > (double)XUI_LAYOUT_UNBOUNDED ) {
			fFallbackWidth = (double)XUI_LAYOUT_UNBOUNDED;
		}
		tSize.fX = (float)fFallbackWidth;
	}
	return tSize;
}

static void __xuiBreadcrumbEnsureMeasurements(xui_widget pWidget,
	xui_breadcrumb_data_t* pData, xui_font pFont)
{
	xui_context pContext;
	xui_proxy pProxy;
	int bEnvironmentChanged;
	int i;

	if ( (pWidget == NULL) || (pData == NULL) ) return;
	pContext = xuiWidgetGetContext(pWidget);
	pProxy = xuiInternalContextGetProxy(pContext);
	bEnvironmentChanged = !pData->bMeasureEnvironmentValid ||
		pData->pMeasuredFont != pFont ||
		pData->iMeasureDpiGeneration != pContext->iDpiGeneration;
	if ( pData->bGeometryValid && !bEnvironmentChanged &&
	     (pData->iItemCount < 2 || pData->pSeparatorIcon != NULL || !pData->bSeparatorMeasureDirty) ) return;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( bEnvironmentChanged || pData->arrItems[i].bMeasureDirty ) {
			pData->arrItems[i].tMeasuredText = __xuiBreadcrumbMeasureText(pProxy,
				pFont, __xuiBreadcrumbItemText(pData, i));
			pData->arrItems[i].bMeasureDirty = 0;
			pData->bGeometryValid = 0;
		}
	}
	if ( bEnvironmentChanged ) pData->bSeparatorMeasureDirty = 1;
	if ( pData->iItemCount > 1 && pData->pSeparatorIcon == NULL && pData->bSeparatorMeasureDirty ) {
		pData->tMeasuredSeparator = __xuiBreadcrumbMeasureText(pProxy, pFont,
			__xuiBreadcrumbSeparator(pData));
		pData->bSeparatorMeasureDirty = 0;
		pData->bGeometryValid = 0;
	}
	pData->pMeasuredFont = pFont;
	pData->iMeasureDpiGeneration = pContext->iDpiGeneration;
	pData->bMeasureEnvironmentValid = 1;
}

static xui_vec2_t __xuiBreadcrumbSeparatorSize(const xui_breadcrumb_data_t* pData,
	const xui_breadcrumb_metrics_t* pMetrics)
{
	if ( pData->iItemCount < 2 ) return (xui_vec2_t){0};
	if ( pData->pSeparatorIcon != NULL ) return (xui_vec2_t){pMetrics->fIconSize, pMetrics->fIconSize};
	return pData->tMeasuredSeparator;
}

static void __xuiBreadcrumbArrange(xui_widget pWidget, xui_breadcrumb_data_t* pData,
	const xui_breadcrumb_metrics_t* pMetrics)
{
	xui_rect_t tContent = xuiWidgetGetContentRect(pWidget);
	const xui_breadcrumb_metrics_t* pOld = &pData->tArrangedMetrics;
	float fSepW, fX, fY, fH;
	int i;

	__xuiBreadcrumbEnsureMeasurements(pWidget, pData, pMetrics->pFont);
	fSepW = __xuiBreadcrumbSeparatorSize(pData, pMetrics).fX;
	if ( pData->bGeometryValid && __xuiBreadcrumbRectEqual(tContent, pData->tArrangedContent) &&
	     pOld->fGap == pMetrics->fGap && pOld->fPaddingX == pMetrics->fPaddingX &&
	     pOld->fPaddingY == pMetrics->fPaddingY && pData->fArrangedSeparatorWidth == fSepW ) return;
	fX = tContent.fX + pMetrics->fPaddingX;
	fY = tContent.fY + pMetrics->fPaddingY;
	fH = fmaxf(0.0f, tContent.fH - 2.0f * pMetrics->fPaddingY);
	for ( i = 0; i < pData->iItemCount; i++ ) {
		xui_breadcrumb_runtime_item_t* pItem = &pData->arrItems[i];
		pItem->tRect = xuiInternalSnapRect((xui_rect_t){fX, fY, pItem->tMeasuredText.fX, fH});
		fX += pItem->tMeasuredText.fX;
		if ( i < pData->iItemCount - 1 ) {
			fX += pMetrics->fGap;
			pItem->tSeparatorRect = xuiInternalSnapRect((xui_rect_t){fX, fY, fSepW, fH});
			fX += fSepW + pMetrics->fGap;
		}
	}
	pData->tArrangedContent = tContent;
	pData->tArrangedMetrics = *pMetrics;
	pData->fArrangedSeparatorWidth = fSepW;
	pData->bGeometryValid = 1;
}

static void __xuiBreadcrumbArrangeCurrent(xui_widget pWidget, xui_breadcrumb_data_t* pData)
{
	xui_breadcrumb_metrics_t tMetrics = __xuiBreadcrumbResolveMetrics(pWidget, pData);
	__xuiBreadcrumbArrange(pWidget, pData, &tMetrics);
}

static int __xuiBreadcrumbPointInRect(float fX, float fY, xui_rect_t tRect)
{
	return (fX >= tRect.fX) && (fY >= tRect.fY) &&
	       (fX < tRect.fX + tRect.fW) && (fY < tRect.fY + tRect.fH);
}

static xui_rect_t __xuiBreadcrumbIntersect(xui_rect_t tA, xui_rect_t tB)
{
	float fX = fmaxf(tA.fX, tB.fX);
	float fY = fmaxf(tA.fY, tB.fY);
	return (xui_rect_t){fX, fY,
		fmaxf(0.0f, fminf(tA.fX + tA.fW, tB.fX + tB.fW) - fX),
		fmaxf(0.0f, fminf(tA.fY + tA.fH, tB.fY + tB.fH) - fY)};
}

static int __xuiBreadcrumbHasArea(xui_rect_t tRect)
{
	return tRect.fW > 0.0f && tRect.fH > 0.0f;
}

/* Match the viewport and ancestor overflow rules used by the renderer. */
static xui_rect_t __xuiBreadcrumbVisibleContent(xui_widget pWidget, xui_rect_t tWorld)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_widget pAncestor;
	xui_rect_t tClip = {-tWorld.fX, -tWorld.fY, pContext->fViewportWidth, pContext->fViewportHeight};
	float fAncestorX = -pWidget->tRect.fX;
	float fAncestorY = -pWidget->tRect.fY;
	if ( !xuiWidgetGetEffectiveVisible(pWidget) ) return (xui_rect_t){0};
	tClip = __xuiBreadcrumbIntersect(tClip, xuiWidgetGetContentRect(pWidget));
	for ( pAncestor = pWidget->pParent; pAncestor != NULL && __xuiBreadcrumbHasArea(tClip);
	      pAncestor = pAncestor->pParent ) {
		if ( pAncestor->tLayout.iOverflow == XUI_OVERFLOW_HIDDEN ||
		     pAncestor->tLayout.iOverflow == XUI_OVERFLOW_CLIP ) {
			tClip = __xuiBreadcrumbIntersect(tClip,
				(xui_rect_t){fAncestorX, fAncestorY, pAncestor->tRect.fW, pAncestor->tRect.fH});
		}
		fAncestorX -= pAncestor->tRect.fX;
		fAncestorY -= pAncestor->tRect.fY;
	}
	return tClip;
}

static int __xuiBreadcrumbStepVisible(xui_rect_t tClip,
	const xui_breadcrumb_data_t* pData, int iIndex, int iStep)
{
	int bContextOnly = pData->onContext != NULL && !__xuiBreadcrumbHasClickableItem(pData);

	for ( iIndex += iStep; iIndex >= 0 && iIndex < pData->iItemCount; iIndex += iStep ) {
		if ( (pData->arrItems[iIndex].bClickable || bContextOnly) &&
		     __xuiBreadcrumbHasArea(__xuiBreadcrumbIntersect(tClip, pData->arrItems[iIndex].tRect)) ) {
			return iIndex;
		}
	}
	return -1;
}

static void __xuiBreadcrumbSetFocusIndex(xui_widget pWidget, xui_breadcrumb_data_t* pData, int iIndex)
{
	if ( pData->iFocusIndex == iIndex ) return;
	if ( pData->iActiveKey != 0 ) {
		pData->iActiveKey = 0;
		pData->iActiveIndex = -1;
	}
	pData->iFocusIndex = iIndex;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiBreadcrumbVisibleFocus(const xui_breadcrumb_data_t* pData, xui_rect_t tClip)
{
	int iIndex = pData->iFocusIndex;
	if ( __xuiBreadcrumbItemFocusable(pData, iIndex) &&
	     __xuiBreadcrumbHasArea(__xuiBreadcrumbIntersect(tClip, pData->arrItems[iIndex].tRect)) ) return iIndex;
	return __xuiBreadcrumbStepVisible(tClip, pData, -1, 1);
}

static int __xuiBreadcrumbLayoutComplete(xui_widget pWidget, xui_rect_t tContent, void* pUser)
{
	xui_breadcrumb_data_t* pData = pUser;

	(void)tContent;
	/* The ancestor clip can change without dirtying the breadcrumb's own cache. */
	if ( pData->bGeometryValid && !(pWidget->iDirtyFlags & XUI_WIDGET_DIRTY_CACHE) &&
	     xuiGetFocusWidget(pWidget->pContext) == pWidget && xuiWidgetGetEffectiveEnabled(pWidget) &&
	     pData->iCachedFocusIndex != __xuiBreadcrumbVisibleFocus(pData,
		__xuiBreadcrumbVisibleContent(pWidget, xuiWidgetGetWorldRect(pWidget))) ) {
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return XUI_OK;
}

static int __xuiBreadcrumbHitItem(xui_widget pWidget, xui_breadcrumb_data_t* pData,
	float fX, float fY, int bClickableOnly)
{
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	xui_rect_t tClip = __xuiBreadcrumbVisibleContent(pWidget, tWorld);
	int i;

	fX -= tWorld.fX;
	fY -= tWorld.fY;
	if ( !__xuiBreadcrumbPointInRect(fX, fY, tClip) ) return -1;
	__xuiBreadcrumbArrangeCurrent(pWidget, pData);
	for ( i = 0; i < pData->iItemCount; ++i ) {
		if ( (!bClickableOnly || pData->arrItems[i].bClickable) &&
		     __xuiBreadcrumbPointInRect(fX, fY, pData->arrItems[i].tRect) ) return i;
	}
	return -1;
}

static uint32_t __xuiBreadcrumbItemColor(const xui_breadcrumb_data_t* pData,
	const xui_breadcrumb_colors_t* pColors, int iIndex, int bEnabled)
{
	if ( !bEnabled || !pData->arrItems[iIndex].bClickable ) return pColors->iDisabledTextColor;
	if ( iIndex == pData->iActiveIndex ) return pColors->iActiveTextColor;
	if ( iIndex == pData->iHoverIndex ) return pColors->iHoverTextColor;
	return pColors->iTextColor;
}

static int __xuiBreadcrumbDrawText(xui_proxy pProxy, xui_draw_context pDraw, xui_font pFont, const char* sText, xui_rect_t tRect, uint32_t iColor)
{
	if ( (pProxy == NULL) || (pDraw == NULL) || (pProxy->drawText == NULL) || (pFont == NULL) ||
	     (sText == NULL) || (sText[0] == '\0') || !__xuiBreadcrumbHasArea(tRect) ||
	     (__xuiBreadcrumbAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, tRect, iColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
}

static xui_rect_t __xuiBreadcrumbSurfaceSource(xui_proxy pProxy,
	xui_surface pSurface, xui_rect_t tSrc, float fFallbackSize)
{
	xui_surface_desc_t tDesc;

	if ( (tSrc.fW > 0) && (tSrc.fH > 0) ) return tSrc;
	memset(&tDesc, 0, sizeof(tDesc));
	if ( (pProxy != NULL) && (pSurface != NULL) && (pProxy->surfaceGetDesc != NULL) &&
	     (pProxy->surfaceGetDesc(pProxy, pSurface, &tDesc) == XUI_OK) &&
	     (tDesc.iWidth > 0) && (tDesc.iHeight > 0) ) {
		return (xui_rect_t){0, 0, tDesc.iWidth, tDesc.iHeight};
	}
	return (xui_rect_t){0, 0, (int)fFallbackSize, (int)fFallbackSize};
}

static int __xuiBreadcrumbDrawIcon(xui_proxy pProxy, xui_draw_context pDraw, xui_surface pIcon,
	xui_rect_t tSrc, float fSize, uint32_t iColor, xui_rect_t tRect, xui_rect_t tContent)
{
	xui_rect_t tDst;
	xui_rect_t tVisible;

	if ( pProxy->drawSurface == NULL || !__xuiBreadcrumbHasArea(tRect) ||
	     __xuiBreadcrumbAlpha(iColor) == 0 ) {
		return XUI_OK;
	}
	tDst = xuiInternalSnapRect((xui_rect_t){tRect.fX + (tRect.fW - fSize) * 0.5f,
		tRect.fY + (tRect.fH - fSize) * 0.5f, fSize, fSize});
	tVisible = __xuiBreadcrumbIntersect(tContent, tDst);
	if ( !__xuiBreadcrumbHasArea(tVisible) ) return XUI_OK;
	if ( !__xuiBreadcrumbRectEqual(tVisible, tDst) ) {
		tSrc = (xui_rect_t){tSrc.fX + (tVisible.fX - tDst.fX) * tSrc.fW / tDst.fW,
			tSrc.fY + (tVisible.fY - tDst.fY) * tSrc.fH / tDst.fH,
			tVisible.fW * tSrc.fW / tDst.fW, tVisible.fH * tSrc.fH / tDst.fH};
	}
	return pProxy->drawSurface(pProxy, pDraw, pIcon, tSrc, tVisible, iColor, 0);
}

static int __xuiBreadcrumbContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_breadcrumb_data_t* pData;
	xui_breadcrumb_metrics_t tMetrics;
	xui_vec2_t tSeparator;
	float fW;
	float fH;
	int i;

	pData = (xui_breadcrumb_data_t*)pUser;
	if ( (pWidget == NULL) || (pSize == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	tMetrics = __xuiBreadcrumbResolveMetrics(pWidget, pData);
	__xuiBreadcrumbEnsureMeasurements(pWidget, pData, tMetrics.pFont);
	tSeparator = __xuiBreadcrumbSeparatorSize(pData, &tMetrics);
	fW = 2.0f * tMetrics.fPaddingX +
		(pData->iItemCount > 1 ? (pData->iItemCount - 1) * (tSeparator.fX + 2.0f * tMetrics.fGap) : 0.0f);
	fH = fmaxf(16.0f, tSeparator.fY);
	for ( i = 0; i < pData->iItemCount; i++ ) {
		fW += pData->arrItems[i].tMeasuredText.fX;
		fH = fmaxf(fH, pData->arrItems[i].tMeasuredText.fY);
	}
	fH += 2.0f * tMetrics.fPaddingY;
	if ( fH < XUI_BREADCRUMB_DEFAULT_H ) fH = XUI_BREADCRUMB_DEFAULT_H;
	if ( (tConstraint.fX >= 0.0f) && (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (fW > tConstraint.fX) ) fW = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) && (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (fH > tConstraint.fY) ) fH = tConstraint.fY;
	pSize->fX = fW;
	pSize->fY = fH;
	return XUI_OK;
}

static int __xuiBreadcrumbCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_breadcrumb_data_t* pData;
	xui_breadcrumb_metrics_t tMetrics;
	xui_breadcrumb_colors_t tColors;
	xui_proxy pProxy;
	xui_rect_t tContent;
	xui_rect_t tText;
	xui_rect_t tIconSrc = {0};
	int bIconSourceReady = 0;
	int bEnabled;
	int iFocus = -1;
	int i;
	int iRet;

	(void)iStateId;
	pData = (xui_breadcrumb_data_t*)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	tMetrics = __xuiBreadcrumbResolveMetrics(pWidget, pData);
	tColors = __xuiBreadcrumbResolveColors(pWidget, pData);
	__xuiBreadcrumbArrange(pWidget, pData, &tMetrics);
	bEnabled = xuiWidgetGetEffectiveEnabled(pWidget);
	tContent = xuiWidgetGetContentRect(pWidget);
	if ( bEnabled && xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) {
		iFocus = __xuiBreadcrumbVisibleFocus(pData,
			__xuiBreadcrumbVisibleContent(pWidget, xuiWidgetGetWorldRect(pWidget)));
	}
	if ( (__xuiBreadcrumbAlpha(tColors.iBackgroundColor) != 0) && (pProxy->drawRectFill != NULL) ) {
		iRet = pProxy->drawRectFill(pProxy, pDraw, xuiInternalSnapRect(tContent), tColors.iBackgroundColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 0; i < pData->iItemCount; i++ ) {
		xui_rect_t tSeparator;
		tText = __xuiBreadcrumbIntersect(tContent, pData->arrItems[i].tRect);
		iRet = __xuiBreadcrumbDrawText(pProxy, pDraw, tMetrics.pFont, __xuiBreadcrumbItemText(pData, i),
			tText, __xuiBreadcrumbItemColor(pData, &tColors, i, bEnabled));
		if ( iRet != XUI_OK ) return iRet;
		if ( i == iFocus && pProxy->drawRectStroke != NULL ) {
			iRet = pProxy->drawRectStroke(pProxy, pDraw, tText, 1.0f, tColors.iActiveTextColor);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( i < pData->iItemCount - 1 ) {
			tSeparator = pData->arrItems[i].tSeparatorRect;
			if ( !__xuiBreadcrumbHasArea(__xuiBreadcrumbIntersect(tContent, tSeparator)) ) continue;
			if ( pData->pSeparatorIcon != NULL ) {
				if ( !bIconSourceReady ) {
					tIconSrc = __xuiBreadcrumbSurfaceSource(pProxy, pData->pSeparatorIcon,
						pData->tSeparatorIconSrc, tMetrics.fIconSize);
					bIconSourceReady = 1;
				}
				iRet = __xuiBreadcrumbDrawIcon(pProxy, pDraw, pData->pSeparatorIcon, tIconSrc,
					tMetrics.fIconSize, tColors.iSeparatorColor, tSeparator, tContent);
			} else {
				iRet = __xuiBreadcrumbDrawText(pProxy, pDraw, tMetrics.pFont, __xuiBreadcrumbSeparator(pData),
					__xuiBreadcrumbIntersect(tContent, tSeparator), tColors.iSeparatorColor);
			}
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	pData->iCachedFocusIndex = iFocus;
	return XUI_OK;
}

static int __xuiBreadcrumbSyncHover(xui_widget pWidget, xui_breadcrumb_data_t* pData, float fX, float fY)
{
	int iHover;

	iHover = __xuiBreadcrumbHitItem(pWidget, pData, fX, fY, 1);
	if ( pData->iHoverIndex != iHover ) {
		pData->iHoverIndex = iHover;
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return XUI_OK;
}

static void __xuiBreadcrumbDoClick(xui_widget pWidget, xui_breadcrumb_data_t* pData, int iIndex)
{
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) || !pData->arrItems[iIndex].bClickable ) return;
	if ( pData->iClickCount < INT_MAX ) pData->iClickCount++;
	if ( pData->onClick != NULL ) {
		__xuiBreadcrumbInvokeOwnedClick(pWidget,pData,pData->onClick,pData->pClickUser,iIndex,pData->arrItems[iIndex].iValue);
	}
}

static int __xuiBreadcrumbContextMenu(xui_widget pWidget, xui_breadcrumb_data_t* pData,
	const xui_event_t* pEvent, int bKeyboard)
{
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	float fX = pEvent->fX;
	float fY = pEvent->fY;
	int iHit;

	if ( pData->onContext == NULL ) return XUI_OK;
	if ( bKeyboard ) {
		xui_rect_t tClip = __xuiBreadcrumbVisibleContent(pWidget, tWorld);
		xui_rect_t tAnchor;
		__xuiBreadcrumbArrangeCurrent(pWidget, pData);
		iHit = __xuiBreadcrumbVisibleFocus(pData, tClip);
		if ( !__xuiBreadcrumbHasArea(tClip) ) return XUI_OK;
		tAnchor = iHit >= 0 ? __xuiBreadcrumbIntersect(tClip, pData->arrItems[iHit].tRect) : tClip;
		fX = tWorld.fX + tAnchor.fX;
		fY = tWorld.fY + tAnchor.fY + tAnchor.fH;
	} else {
		iHit = __xuiBreadcrumbHitItem(pWidget, pData, fX, fY, 0);
	}
	return __xuiBreadcrumbInvokeOwnedContextMenu(pWidget, pData, pData->onContext, pData->pContextUser,
		iHit, iHit >= 0 ? pData->arrItems[iHit].iValue : 0, fX, fY);
}

static int __xuiBreadcrumbEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_breadcrumb_data_t* pData;
	xui_context pContext;
	uint32_t iRevision;
	int bLeftButton;
	int iHit;
	int iActive;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	bLeftButton = (pEvent->iButton == 0) || (pEvent->iButton == XUI_POINTER_BUTTON_LEFT);
	if ( pEvent->iType == XUI_EVENT_BLUR || pEvent->iType == XUI_EVENT_ENABLED_CHANGED ||
		pEvent->iType == XUI_EVENT_VISIBLE_CHANGED || !__xuiBreadcrumbCanInteract(pWidget) ) {
		if ( pEvent->iType != XUI_EVENT_BLUR ) pData->iHoverIndex = -1;
		return __xuiBreadcrumbCancelPress(pWidget, pData);
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_FOCUS:
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	case XUI_EVENT_KEY_DOWN: {
		xui_rect_t tClip;
		int iFocus;
		if ( xuiGetFocusWidget(pContext) != pWidget || !xuiWidgetGetEffectiveFocusable(pWidget) ) break;
		if ( pEvent->iKey == XUI_KEY_ESCAPE ) {
			if ( pData->iActiveKey == 0 && !pData->tPointerOwner.bActive ) break;
			(void)__xuiBreadcrumbCancelPress(pWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iKey == XUI_KEY_F10 && pEvent->iModifiers == XUI_MOD_SHIFT && pData->onContext != NULL ) {
			iRet = __xuiBreadcrumbContextMenu(pWidget, pData, pEvent, 1);
			return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		if ( pEvent->iModifiers != 0 ) break;
		if ( pEvent->iKey != XUI_KEY_ENTER && pEvent->iKey != XUI_KEY_SPACE &&
		     pEvent->iKey != XUI_KEY_LEFT && pEvent->iKey != XUI_KEY_RIGHT &&
		     pEvent->iKey != XUI_KEY_HOME && pEvent->iKey != XUI_KEY_END ) break;
		if ( pData->tPointerOwner.bActive ) return XUI_EVENT_DISPATCH_STOP;
		__xuiBreadcrumbArrangeCurrent(pWidget, pData);
		tClip = __xuiBreadcrumbVisibleContent(pWidget, xuiWidgetGetWorldRect(pWidget));
		iFocus = __xuiBreadcrumbVisibleFocus(pData, tClip);
		if ( pEvent->iKey == XUI_KEY_ENTER || pEvent->iKey == XUI_KEY_SPACE ) {
			if ( pData->iActiveKey != 0 ) return XUI_EVENT_DISPATCH_STOP;
			__xuiBreadcrumbSetFocusIndex(pWidget, pData, iFocus);
			if ( iFocus >= 0 && pData->arrItems[iFocus].bClickable ) {
				pData->iActiveKey = pEvent->iKey;
				pData->iActiveIndex = iFocus;
				(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
				return XUI_EVENT_DISPATCH_STOP;
			}
			break;
		}
		if ( pEvent->iKey == XUI_KEY_HOME ) iHit = __xuiBreadcrumbStepVisible(tClip, pData, -1, 1);
		else if ( pEvent->iKey == XUI_KEY_END ) iHit = __xuiBreadcrumbStepVisible(tClip, pData, pData->iItemCount, -1);
		else if ( pEvent->iKey == XUI_KEY_LEFT ) iHit = __xuiBreadcrumbStepVisible(tClip, pData, iFocus, -1);
		else iHit = __xuiBreadcrumbStepVisible(tClip, pData, iFocus, 1);
		if ( pData->iActiveKey != 0 ) {
			pData->iActiveKey = 0;
			pData->iActiveIndex = -1;
			(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
		__xuiBreadcrumbSetFocusIndex(pWidget, pData, iHit >= 0 ? iHit : iFocus);
		return iHit >= 0 || iFocus >= 0 ? (int)XUI_EVENT_DISPATCH_STOP : XUI_OK;
	}
	case XUI_EVENT_KEY_UP:
		if ( pData->iActiveKey != 0 && pData->iActiveKey == pEvent->iKey ) {
			xui_rect_t tClip = __xuiBreadcrumbVisibleContent(pWidget, xuiWidgetGetWorldRect(pWidget));
			__xuiBreadcrumbArrangeCurrent(pWidget, pData);
			iHit = pData->iActiveIndex;
			pData->iActiveKey = 0;
			pData->iActiveIndex = -1;
			__xuiBreadcrumbSetFocusIndex(pWidget, pData, __xuiBreadcrumbVisibleFocus(pData, tClip));
			(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			if ( iHit >= 0 && iHit == pData->iFocusIndex && pEvent->iModifiers == 0 &&
			     xuiGetFocusWidget(pContext) == pWidget && xuiWidgetGetEffectiveFocusable(pWidget) ) {
				__xuiBreadcrumbDoClick(pWidget, pData, iHit);
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_MOVE:
		return __xuiBreadcrumbSyncHover(pWidget, pData, pEvent->fX, pEvent->fY);
	case XUI_EVENT_POINTER_LEAVE:
		if ( pData->iHoverIndex != -1 ) {
			pData->iHoverIndex = -1;
			return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
		return XUI_OK;
	case XUI_EVENT_POINTER_DOWN:
		if ( bLeftButton ) {
			if ( pData->tPointerOwner.bActive ) {
				return xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ?
					XUI_EVENT_DISPATCH_STOP : XUI_OK;
			}
			pData->iActiveKey = 0;
			pData->iActiveIndex = -1;
			iHit = __xuiBreadcrumbHitItem(pWidget, pData, pEvent->fX, pEvent->fY, 1);
			if ( iHit >= 0 ) {
				iRevision = pData->iItemsRevision;
				iRet = xuiSetFocusWidget(pContext, pWidget);
				if ( iRet != XUI_OK ) return iRet;
				if ( !__xuiBreadcrumbWidgetAlive(pWidget, pData) || !__xuiBreadcrumbCanInteract(pWidget) ||
				     xuiGetFocusWidget(pContext) != pWidget || pData->iItemsRevision != iRevision ||
				     __xuiBreadcrumbHitItem(pWidget, pData, pEvent->fX, pEvent->fY, 1) != iHit ) {
					return XUI_EVENT_DISPATCH_STOP;
				}
				/* The synchronous focus callback may already have started another press. */
				if ( pData->tPointerOwner.bActive || pData->iActiveKey != 0 ) return XUI_EVENT_DISPATCH_STOP;
				__xuiBreadcrumbSetFocusIndex(pWidget, pData, iHit);
				pData->iActiveIndex = iHit;
				iRet = xuiInternalPointerOwnerBegin(pContext, pWidget, pEvent,
					&pData->tPointerOwner);
				if ( iRet != XUI_OK ) {
					pData->iActiveIndex = -1;
					return iRet;
				}
				if ( !__xuiBreadcrumbWidgetAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
				(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		break;
	case XUI_EVENT_POINTER_UP:
		if ( bLeftButton && pData->iActiveKey == 0 &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
			iActive = pData->iActiveIndex;
			iRevision = pData->iItemsRevision;
			if ( xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) != pWidget ) iActive = -1;
			pData->iActiveIndex = -1;
			iRet = xuiInternalPointerOwnerEnd(pContext, pWidget, pEvent,
				&pData->tPointerOwner);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiBreadcrumbWidgetAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
			if ( __xuiBreadcrumbCanInteract(pWidget) ) {
				(void)__xuiBreadcrumbSyncHover(pWidget, pData, pEvent->fX, pEvent->fY);
			} else {
				pData->iHoverIndex = -1;
			}
			(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			if ( iActive >= 0 && iRevision == pData->iItemsRevision && pData->iHoverIndex == iActive ) {
				__xuiBreadcrumbDoClick(pWidget, pData, iActive);
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		/* A queued loss from an earlier press can arrive after capture is reacquired. */
		if ( pEvent->pTarget != pWidget ||
		     xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) == pWidget ||
		     !xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) ) {
			return XUI_OK;
		}
		pData->iActiveIndex = -1;
		pData->iActiveKey = 0;
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	case XUI_EVENT_CONTEXT_MENU:
		return __xuiBreadcrumbContextMenu(pWidget, pData, pEvent, pEvent->iKey == XUI_KEY_CONTEXT_MENU);
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiBreadcrumbQueryCursor(xui_widget pWidget, int iX, int iY, void* pUser)
{
	if ( !__xuiBreadcrumbCanInteract(pWidget) ) return XUI_CURSOR_ARROW;
	return __xuiBreadcrumbHitItem(pWidget, pUser, (float)iX, (float)iY, 1) >= 0 ?
		XUI_CURSOR_HAND : XUI_CURSOR_ARROW;
}

static void __xuiBreadcrumbDefaults(xui_breadcrumb_data_t* pData)
{
	memset(pData, 0, sizeof(*pData));
	pData->iTextColor = XUI_COLOR_RGBA(135, 148, 164, 255);
	pData->iHoverTextColor = XUI_COLOR_RGBA(45, 125, 215, 255);
	pData->iActiveTextColor = XUI_COLOR_RGBA(24, 93, 184, 255);
	pData->iDisabledTextColor = XUI_COLOR_RGBA(88, 102, 121, 255);
	pData->iSeparatorColor = XUI_COLOR_RGBA(192, 200, 210, 255);
	pData->iBackgroundColor = XUI_COLOR_RGBA(255, 255, 255, 0);
	pData->fSeparatorIconSize = XUI_BREADCRUMB_DEFAULT_ICON;
	pData->fGap = XUI_BREADCRUMB_DEFAULT_GAP;
	pData->fPaddingX = XUI_BREADCRUMB_DEFAULT_PAD_X;
	pData->fPaddingY = XUI_BREADCRUMB_DEFAULT_PAD_Y;
	pData->iHoverIndex = -1;
	pData->iActiveIndex = -1;
	pData->iFocusIndex = -1;
	pData->iCachedFocusIndex = -1;
	pData->bSeparatorMeasureDirty = 1;
	{
		int i;
		for ( i = 0; i < XUI_BREADCRUMB_MAX_ITEMS; i++ ) pData->arrItems[i].bMeasureDirty = 1;
	}
}

static int __xuiBreadcrumbAccessibleCount(xui_widget pWidget, void* pUser)
{
	xui_breadcrumb_data_t* pData = (xui_breadcrumb_data_t*)pUser;
	return __xuiBreadcrumbWidgetAlive(pWidget, pData) ? 1 + pData->iItemCount : 0;
}

static int __xuiBreadcrumbAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_breadcrumb_data_t* pData = (xui_breadcrumb_data_t*)pUser;
	xui_rect_t tWorld;
	xui_rect_t tItem;
	xui_rect_t tClip;
	int iItem;
	int bEnabled;
	int bVisible;

	if ( !__xuiBreadcrumbWidgetAlive(pWidget, pData) || pNode == NULL || iIndex < 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tWorld = xuiWidgetGetWorldRect(pWidget);
	bEnabled = xuiWidgetGetEffectiveEnabled(pWidget);
	if ( iIndex == 0 ) {
		pNode->iId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
			xuiWidgetGetAccessibleName(pWidget) : "Breadcrumb";
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		pNode->tBounds = tWorld;
		pNode->iRowCount = 1;
		pNode->iColumnCount = pData->iItemCount;
		if ( xuiWidgetGetEffectiveFocusable(pWidget) ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
			pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		}
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		}
		if ( !bEnabled ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
		return XUI_OK;
	}
	iItem = iIndex - 1;
	if ( iItem < 0 || iItem >= pData->iItemCount ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiBreadcrumbArrangeCurrent(pWidget, pData);
	tClip = __xuiBreadcrumbVisibleContent(pWidget, tWorld);
	tItem = __xuiBreadcrumbIntersect(tClip, pData->arrItems[iItem].tRect);
	pNode->iId = (uint64_t)iItem + 2u;
	pNode->iParentId = 1;
	pNode->iRole = pData->arrItems[iItem].bClickable ? XUI_ACCESSIBLE_ROLE_LINK : XUI_ACCESSIBLE_ROLE_TEXT;
	pNode->sName = __xuiBreadcrumbItemText(pData, iItem);
	bVisible = __xuiBreadcrumbHasArea(tItem);
	pNode->tBounds = bVisible ? (xui_rect_t){tWorld.fX + tItem.fX, tWorld.fY + tItem.fY, tItem.fW, tItem.fH} :
		(xui_rect_t){0};
	pNode->iRow = 0;
	pNode->iColumn = iItem;
	pNode->iRowCount = 1;
	pNode->iColumnCount = 1;
	if ( !bVisible ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	if ( !bEnabled ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	if ( __xuiBreadcrumbItemFocusable(pData, iItem) && bEnabled && bVisible ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		if ( pData->arrItems[iItem].bClickable ) {
			pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
		}
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget && __xuiBreadcrumbVisibleFocus(pData, tClip) == iItem ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		}
	}
	return XUI_OK;
}

static int __xuiBreadcrumbAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_breadcrumb_data_t* pData = (xui_breadcrumb_data_t*)pUser;
	xui_rect_t tClip;
	int iItem;

	(void)pPayload;
	if ( !__xuiBreadcrumbWidgetAlive(pWidget, pData) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iNodeId == 0 || iNodeId == 1 ) {
		return iAction == XUI_ACCESSIBLE_ACTION_FOCUS ?
			xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget) : XUI_ERROR_UNSUPPORTED;
	}
	if ( iNodeId < 2 || iNodeId > (uint64_t)pData->iItemCount + 1u ) return XUI_ERROR_NOT_FOUND;
	iItem = (int)iNodeId - 2;
	__xuiBreadcrumbArrangeCurrent(pWidget, pData);
	tClip = __xuiBreadcrumbVisibleContent(pWidget, xuiWidgetGetWorldRect(pWidget));
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !__xuiBreadcrumbHasArea(__xuiBreadcrumbIntersect(tClip, pData->arrItems[iItem].tRect)) ) {
		return XUI_ERROR_INVALID_STATE;
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS ) {
		if ( !__xuiBreadcrumbItemFocusable(pData, iItem) ) return XUI_ERROR_INVALID_STATE;
		__xuiBreadcrumbSetFocusIndex(pWidget, pData, iItem);
		if ( !__xuiBreadcrumbWidgetAlive(pWidget, pData) ) return XUI_ERROR_INVALID_STATE;
		return xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_ACTIVATE ) {
		if ( !pData->arrItems[iItem].bClickable ) return XUI_ERROR_INVALID_STATE;
		__xuiBreadcrumbDoClick(pWidget, pData, iItem);
		return XUI_OK;
	}
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiBreadcrumbInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_ENTER, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_CONTEXT_MENU, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_UP, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiBreadcrumbEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiBreadcrumbEvent, NULL);
	return iRet;
}

static int __xuiBreadcrumbInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_breadcrumb_data_t* pData;
	const xui_breadcrumb_desc_t* pDesc;
	int iRet;

	(void)pUser;
	pData = (xui_breadcrumb_data_t*)pTypeData;
	pDesc = (const xui_breadcrumb_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiBreadcrumbDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiBreadcrumbDefaults(pData);
	if ( pDesc != NULL ) {
		pData->pFont = pDesc->pFont;
		if ( pDesc->iTextColor != 0 ) pData->iTextColor = pDesc->iTextColor;
		if ( pDesc->iHoverTextColor != 0 ) pData->iHoverTextColor = pDesc->iHoverTextColor;
		if ( pDesc->iActiveTextColor != 0 ) pData->iActiveTextColor = pDesc->iActiveTextColor;
		if ( pDesc->iDisabledTextColor != 0 ) pData->iDisabledTextColor = pDesc->iDisabledTextColor;
		if ( pDesc->iSeparatorColor != 0 ) pData->iSeparatorColor = pDesc->iSeparatorColor;
		if ( pDesc->iBackgroundColor != 0 ) pData->iBackgroundColor = pDesc->iBackgroundColor;
		if ( pDesc->fSeparatorIconSize > 0.0f ) pData->fSeparatorIconSize = pDesc->fSeparatorIconSize;
		if ( pDesc->fGap > 0.0f ) pData->fGap = pDesc->fGap;
		if ( pDesc->fPaddingX > 0.0f ) pData->fPaddingX = pDesc->fPaddingX;
		if ( pDesc->fPaddingY > 0.0f ) pData->fPaddingY = pDesc->fPaddingY;
		pData->pSeparatorIcon = pDesc->pSeparatorIcon;
		pData->tSeparatorIconSrc = pDesc->tSeparatorIconSrc;
		pData->bSeparatorIconGenerationValid = __xuiBreadcrumbReadSurfaceGeneration(pWidget,
			pData->pSeparatorIcon, &pData->iSeparatorIconGeneration);
		iRet = __xuiBreadcrumbStringSet(&pData->sSeparator, pDesc->sSeparator != NULL ? pDesc->sSeparator : "/");
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiBreadcrumbSetItemsData(pData, pDesc->pItems, pDesc->iItemCount);
		if ( iRet != XUI_OK ) return iRet;
	} else {
		iRet = __xuiBreadcrumbStringSet(&pData->sSeparator, "/");
		if ( iRet != XUI_OK ) return iRet;
	}
	iRet = __xuiBreadcrumbSyncFocus(pWidget, pData,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = __xuiBreadcrumbInitEvents(pWidget);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAccessibilityProvider(pWidget,
		__xuiBreadcrumbAccessibleCount, __xuiBreadcrumbAccessibleGet,
		__xuiBreadcrumbAccessibleAction, pData);
	return iRet;
}

static int __xuiBreadcrumbUpdate(xui_widget pWidget, float fDelta, void* pUser)
{
	xui_breadcrumb_data_t* pData;
	uint32_t iGeneration;
	int bValid;

	(void)fDelta;
	pData = (xui_breadcrumb_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	bValid = __xuiBreadcrumbReadSurfaceGeneration(pWidget, pData->pSeparatorIcon, &iGeneration);
	if ( !bValid ) {
		pData->bSeparatorIconGenerationValid = 0;
		return XUI_OK;
	}
	if ( pData->bSeparatorIconGenerationValid &&
	     (pData->iSeparatorIconGeneration == iGeneration) ) {
		return XUI_OK;
	}
	pData->iSeparatorIconGeneration = iGeneration;
	pData->bSeparatorIconGenerationValid = 1;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static void __xuiBreadcrumbDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_breadcrumb_data_t* pData;

	(void)pUser;
	pData = (xui_breadcrumb_data_t*)pTypeData;
	if ( pData == NULL ) return;
	(void)xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget), pWidget,
		&pData->tPointerOwner);
	__xuiBreadcrumbClearItemsData(pData);
	if ( pData->sSeparator != NULL ) {
		xrtFree(pData->sSeparator);
		pData->sSeparator = NULL;
	}
}

static void __xuiBreadcrumbDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = 0;
	pLayout->iOverflow = XUI_OVERFLOW_HIDDEN;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiBreadcrumbDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static void __xuiBreadcrumbRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
{
	xui_style_property_info_t tInfo;

	if ( xuiStyleFindProperty(pContext, sName) != 0 ) return;
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.sName = sName;
	tInfo.iValueType = iValueType;
	tInfo.iDirtyFlags = iDirtyFlags;
	tInfo.iFlags = iFlags;
	tInfo.pWidgetType = pType;
	(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
}

static void __xuiBreadcrumbRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	uint32_t iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;

	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "breadcrumb.text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "breadcrumb.text.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "breadcrumb.text.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "breadcrumb.text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "breadcrumb.separator.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "breadcrumb.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "breadcrumb.gap", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "breadcrumb.padding_x", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "breadcrumb.padding_y", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "breadcrumb.separator.icon_size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiBreadcrumbRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
}

XUI_API xui_widget_type xuiBreadcrumbGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "breadcrumb");
	if ( pType != NULL ) {
		__xuiBreadcrumbRegisterStyleProperties(pContext, pType);
	return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "breadcrumb";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_breadcrumb_data_t);
	tDesc.onInit = __xuiBreadcrumbInit;
	tDesc.onDestroy = __xuiBreadcrumbDestroy;
	tDesc.onContentMeasure = __xuiBreadcrumbContentMeasure;
	tDesc.onLayoutComplete = __xuiBreadcrumbLayoutComplete;
	tDesc.onCacheRender = __xuiBreadcrumbCacheRender;
	tDesc.onUpdate = __xuiBreadcrumbUpdate;
	tDesc.onQueryCursor = __xuiBreadcrumbQueryCursor;
	__xuiBreadcrumbDefaultLayout(&tDesc.tLayout);
	__xuiBreadcrumbDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) return NULL;
	__xuiBreadcrumbRegisterStyleProperties(pContext, pType);
	    static const size_t fontOffsets[]={offsetof(xui_breadcrumb_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;

	    static const size_t surfaceOffsets[]={offsetof(xui_breadcrumb_data_t,pSeparatorIcon)};
    pType->pSurfaceOffsets=surfaceOffsets;pType->iSurfaceSlotCount=sizeof(surfaceOffsets)/sizeof(surfaceOffsets[0]);
    return pType;
}

static int __xuiBreadcrumbCreateWithOwner(xui_context pContext, xui_widget* ppWidget, const xui_breadcrumb_desc_t* pDesc, xui_widget pOwner)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !__xuiBreadcrumbDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiBreadcrumbGetType(pContext);
	if ( pType == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return pOwner ? xuiInternalWidgetCreatePart(pOwner,pType,ppWidget,pDesc) : xuiWidgetCreateTyped(pContext,pType,ppWidget,pDesc);
}
XUI_API int xuiBreadcrumbCreate(xui_context pContext,xui_widget* ppWidget,const xui_breadcrumb_desc_t* pDesc)
{return __xuiBreadcrumbCreateWithOwner(pContext,ppWidget,pDesc,NULL);}
int xuiInternalBreadcrumbCreatePart(xui_widget pOwner,xui_widget* ppWidget,const xui_breadcrumb_desc_t* pDesc)
{
    if(ppWidget)*ppWidget=NULL;
    xui_context context=xuiWidgetGetContext(pOwner);
    return context ? __xuiBreadcrumbCreateWithOwner(context,ppWidget,pDesc,pOwner):XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiBreadcrumbSetClickOwned(xui_widget pWidget,xui_breadcrumb_click_proc onClick,void* pUser,const xui_callback_owner_t* pOwner)
{
    xui_breadcrumb_data_t* pData=__xuiBreadcrumbGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_update_t update={0};
    int result=xuiInternalCallbackUpdateBegin(pWidget,&pData->onClick,onClick!=NULL,pUser,pOwner,&update);
    if(result!=XUI_OK)return result;
    pData->onClick=onClick;pData->pClickUser=pUser;
    xuiInternalCallbackUpdatePublish(&update);
    return xuiInternalCallbackUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiBreadcrumbSetClick(xui_widget pWidget, xui_breadcrumb_click_proc onClick, void* pUser)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onClick))return xuiBreadcrumbSetClickOwned(pWidget,onClick,pUser,NULL);
	pData->onClick = onClick;
	pData->pClickUser = pUser;
	return XUI_OK;
}

XUI_API int xuiBreadcrumbSetContextMenuOwned(xui_widget pWidget,xui_breadcrumb_context_proc onContext,void* pUser,const xui_callback_owner_t* pOwner)
{
    xui_breadcrumb_data_t* pData=__xuiBreadcrumbGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_update_t update={0};
    int result=xuiInternalCallbackUpdateBegin(pWidget,&pData->onContext,onContext!=NULL,pUser,pOwner,&update);
    if(result!=XUI_OK)return result;
    pData->onContext=onContext;pData->pContextUser=pUser;
    xuiInternalCallbackUpdatePublish(&update);
    result=__xuiBreadcrumbSyncFocus(pWidget,pData,XUI_WIDGET_DIRTY_CACHE|XUI_WIDGET_DIRTY_RENDER);
    return xuiInternalCallbackUpdateEnd(&update,result);
}

XUI_API int xuiBreadcrumbSetContextMenu(xui_widget pWidget, xui_breadcrumb_context_proc onContext, void* pUser)
{
	xui_breadcrumb_data_t* pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onContext))return xuiBreadcrumbSetContextMenuOwned(pWidget,onContext,pUser,NULL);
	if ( pData->onContext == onContext && pData->pContextUser == pUser ) return XUI_OK;
	pData->onContext = onContext;
	pData->pContextUser = pUser;
	return __xuiBreadcrumbSyncFocus(pWidget, pData,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiBreadcrumbSetItems(xui_widget pWidget, const xui_breadcrumb_item_t* pItems, int iItemCount)
{
	xui_breadcrumb_data_t* pData;
	int iRet;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( __xuiBreadcrumbItemsEqual(pData, pItems, iItemCount) ) return XUI_OK;
	iRet = __xuiBreadcrumbSetItemsData(pData, pItems, iItemCount);
	if ( iRet != XUI_OK ) return iRet;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return __xuiBreadcrumbSyncFocus(pWidget, pData,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiBreadcrumbClearItems(xui_widget pWidget)
{
	return xuiBreadcrumbSetItems(pWidget, NULL, 0);
}

XUI_API int xuiBreadcrumbAddItem(xui_widget pWidget, const char* sText, int bClickable, int iValue)
{
	xui_breadcrumb_data_t* pData;
	xui_breadcrumb_runtime_item_t* pItem;
	int iRet;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( (pData == NULL) || (pData->iItemCount >= XUI_BREADCRUMB_MAX_ITEMS) ) return XUI_ERROR_INVALID_ARGUMENT;
	pItem = &pData->arrItems[pData->iItemCount];
	iRet = __xuiBreadcrumbStringSet(&pItem->sText, sText);
	if ( iRet != XUI_OK ) return iRet;
	pItem->bClickable = bClickable ? 1 : 0;
	pItem->iValue = iValue;
	pItem->bMeasureDirty = 1;
	pData->iItemCount++;
	pData->iItemsRevision++;
	pData->bGeometryValid = 0;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return __xuiBreadcrumbSyncFocus(pWidget, pData,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiBreadcrumbSetItem(xui_widget pWidget, int iIndex, const char* sText, int bClickable, int iValue)
{
	xui_breadcrumb_data_t* pData;
	int bTextChanged;
	int iRet;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	bTextChanged = !__xuiBreadcrumbStringEqual(pData->arrItems[iIndex].sText, sText);
	if ( !bTextChanged &&
	     pData->arrItems[iIndex].bClickable == (bClickable ? 1 : 0) &&
	     pData->arrItems[iIndex].iValue == iValue ) {
		return XUI_OK;
	}
	if ( bTextChanged ) {
		iRet = __xuiBreadcrumbStringSet(&pData->arrItems[iIndex].sText, sText);
		if ( iRet != XUI_OK ) return iRet;
		pData->arrItems[iIndex].bMeasureDirty = 1;
		pData->bGeometryValid = 0;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	}
	pData->arrItems[iIndex].bClickable = bClickable ? 1 : 0;
	pData->arrItems[iIndex].iValue = iValue;
	pData->iItemsRevision++;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return __xuiBreadcrumbSyncFocus(pWidget, pData,
		(bTextChanged ? XUI_WIDGET_DIRTY_LAYOUT : 0) | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiBreadcrumbGetItemCount(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return (pData != NULL) ? pData->iItemCount : 0;
}

XUI_API const char* xuiBreadcrumbGetItemText(xui_widget pWidget, int iIndex)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return __xuiBreadcrumbItemText(pData, iIndex);
}

XUI_API int xuiBreadcrumbGetItemClickable(xui_widget pWidget, int iIndex)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return 0;
	return pData->arrItems[iIndex].bClickable;
}

XUI_API int xuiBreadcrumbGetItemValue(xui_widget pWidget, int iIndex)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return 0;
	return pData->arrItems[iIndex].iValue;
}

XUI_API int xuiBreadcrumbSetSeparator(xui_widget pWidget, const char* sSeparator)
{
	xui_breadcrumb_data_t* pData;
	const char* sNew;
	char* sOwned;
	xui_surface_slot_update_t tUpdate = {.widget=pWidget};
	int iRet;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	sNew = (sSeparator != NULL && sSeparator[0] != '\0') ? sSeparator : "/";
	if ( pData->pSeparatorIcon == NULL &&
	     __xuiBreadcrumbStringEqual(__xuiBreadcrumbSeparator(pData), sNew) ) {
		return XUI_OK;
	}
	sOwned = xrtStrDup(sNew);
	if ( sOwned == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	iRet = xuiInternalSurfaceSlotPrepare(pWidget->pContext, &pData->pSeparatorIcon, NULL,
		pWidget->bTypeInitialized != 0, false, &tUpdate);
	if ( iRet != XUI_OK ) {
		xrtFree(sOwned);
		return iRet;
	}
	iRet = __xuiBreadcrumbCancelPress(pWidget, pData);
	if ( iRet == XUI_OK ) iRet = xuiInternalSurfaceSlotPublish(&tUpdate);
	if ( iRet == XUI_OK ) {
		xrtFree(pData->sSeparator);
		pData->sSeparator = sOwned;
		sOwned = NULL;
		pData->bSeparatorMeasureDirty = 1;
		pData->bSeparatorIconGenerationValid = 0;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( sOwned != NULL ) xrtFree(sOwned);
	return xuiInternalSurfaceSlotEnd(&tUpdate, true, iRet);
}

XUI_API const char* xuiBreadcrumbGetSeparator(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return __xuiBreadcrumbSeparator(pData);
}

XUI_API int xuiBreadcrumbSetSeparatorIcon(xui_widget pWidget, xui_surface pSurface, xui_rect_t tSrc, float fIconSize)
{
	xui_breadcrumb_data_t* pData;
	int iRet;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( (pData == NULL) || !__xuiBreadcrumbMetricValid(fIconSize) ||
	     !__xuiBreadcrumbSourceRectValid(tSrc) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pSeparatorIcon == pSurface &&
	     __xuiBreadcrumbRectEqual(pData->tSeparatorIconSrc, tSrc) &&
	     pData->fSeparatorIconSize == fIconSize ) {
		return XUI_OK;
	}
    xui_surface_slot_update_t surfaceUpdate={.widget=pWidget};
    iRet=xuiInternalSurfaceSlotPrepare(pWidget->pContext,&pData->pSeparatorIcon,pSurface,pWidget->bTypeInitialized!=0,false,&surfaceUpdate);
    if(iRet!=XUI_OK)return iRet;
	iRet = __xuiBreadcrumbCancelPress(pWidget, pData);
	if ( iRet != XUI_OK ) return xuiInternalSurfaceSlotEnd(&surfaceUpdate,true,iRet);
	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return xuiInternalSurfaceSlotEnd(&surfaceUpdate,true,XUI_ERROR_INVALID_ARGUMENT);
    iRet=xuiInternalSurfaceSlotPublish(&surfaceUpdate);
    if(iRet!=XUI_OK)return xuiInternalSurfaceSlotEnd(&surfaceUpdate,true,iRet);
	pData->tSeparatorIconSrc = tSrc;
	pData->fSeparatorIconSize = fIconSize;
	if ( pSurface == NULL ) pData->bSeparatorMeasureDirty = 1;
	pData->bSeparatorIconGenerationValid = __xuiBreadcrumbReadSurfaceGeneration(pWidget,
		pData->pSeparatorIcon, &pData->iSeparatorIconGeneration);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return xuiInternalSurfaceSlotEnd(&surfaceUpdate,true,xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API xui_surface xuiBreadcrumbGetSeparatorIcon(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return (pData != NULL) ? pData->pSeparatorIcon : NULL;
}

XUI_API xui_rect_t xuiBreadcrumbGetSeparatorIconSource(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return (pData != NULL) ? pData->tSeparatorIconSrc : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API float xuiBreadcrumbGetSeparatorIconSize(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return (pData != NULL) ? pData->fSeparatorIconSize : 0.0f;
}

XUI_API int xuiBreadcrumbSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_breadcrumb_data_t* pData;
	int iRet;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	iRet = __xuiBreadcrumbCancelPress(pWidget, pData);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_ERROR_INVALID_ARGUMENT);
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	pData->bMeasureEnvironmentValid = 0;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return xuiInternalFontSlotEnd(&fontUpdate,true,xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API xui_font xuiBreadcrumbGetFont(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return NULL;
	return pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

XUI_API int xuiBreadcrumbSetTextColors(xui_widget pWidget, uint32_t iNormal, uint32_t iHover, uint32_t iActive, uint32_t iDisabled)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iTextColor == iNormal && pData->iHoverTextColor == iHover &&
	     pData->iActiveTextColor == iActive && pData->iDisabledTextColor == iDisabled ) {
		return XUI_OK;
	}
	pData->iTextColor = iNormal;
	pData->iHoverTextColor = iHover;
	pData->iActiveTextColor = iActive;
	pData->iDisabledTextColor = iDisabled;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiBreadcrumbGetTextColors(xui_widget pWidget, uint32_t* pNormal, uint32_t* pHover, uint32_t* pActive, uint32_t* pDisabled)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pNormal != NULL ) *pNormal = pData->iTextColor;
	if ( pHover != NULL ) *pHover = pData->iHoverTextColor;
	if ( pActive != NULL ) *pActive = pData->iActiveTextColor;
	if ( pDisabled != NULL ) *pDisabled = pData->iDisabledTextColor;
	return XUI_OK;
}

XUI_API int xuiBreadcrumbSetSeparatorColor(xui_widget pWidget, uint32_t iColor)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iSeparatorColor == iColor ) return XUI_OK;
	pData->iSeparatorColor = iColor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API uint32_t xuiBreadcrumbGetSeparatorColor(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return (pData != NULL) ? pData->iSeparatorColor : 0u;
}

XUI_API int xuiBreadcrumbSetBackgroundColor(xui_widget pWidget, uint32_t iColor)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iBackgroundColor == iColor ) return XUI_OK;
	pData->iBackgroundColor = iColor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API uint32_t xuiBreadcrumbGetBackgroundColor(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return (pData != NULL) ? pData->iBackgroundColor : 0u;
}

XUI_API int xuiBreadcrumbSetMetrics(xui_widget pWidget, float fGap, float fPaddingX, float fPaddingY)
{
	xui_breadcrumb_data_t* pData;
	int iRet;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( (pData == NULL) || !__xuiBreadcrumbMetricValid(fGap) ||
	     !__xuiBreadcrumbMetricValid(fPaddingX) ||
	     !__xuiBreadcrumbMetricValid(fPaddingY) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fGap == fGap && pData->fPaddingX == fPaddingX &&
	     pData->fPaddingY == fPaddingY ) {
		return XUI_OK;
	}
	iRet = __xuiBreadcrumbCancelPress(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->fGap = fGap;
	pData->fPaddingX = fPaddingX;
	pData->fPaddingY = fPaddingY;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiBreadcrumbGetMetrics(xui_widget pWidget, float* pGap, float* pPaddingX, float* pPaddingY)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pGap != NULL ) *pGap = pData->fGap;
	if ( pPaddingX != NULL ) *pPaddingX = pData->fPaddingX;
	if ( pPaddingY != NULL ) *pPaddingY = pData->fPaddingY;
	return XUI_OK;
}

static xui_rect_t __xuiBreadcrumbGetLocalRect(xui_widget pWidget, int iIndex, int bSeparator)
{
	xui_breadcrumb_data_t* pData = __xuiBreadcrumbGetData(pWidget);
	xui_rect_t tRect = {0};
	xui_context pContext;

	if ( pData == NULL || iIndex < 0 || iIndex >= pData->iItemCount - bSeparator ) return tRect;
	pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	__xuiBreadcrumbArrangeCurrent(pWidget, pData);
	if ( __xuiBreadcrumbWidgetAlive(pWidget, pData) && iIndex < pData->iItemCount - bSeparator ) {
		tRect = bSeparator ? pData->arrItems[iIndex].tSeparatorRect : pData->arrItems[iIndex].tRect;
	}
	xuiInternalOperationLeave(pContext);
	return tRect;
}

XUI_API xui_rect_t xuiBreadcrumbGetItemRect(xui_widget pWidget, int iIndex)
{
	return __xuiBreadcrumbGetLocalRect(pWidget, iIndex, 0);
}

XUI_API xui_rect_t xuiBreadcrumbGetSeparatorRect(xui_widget pWidget, int iIndex)
{
	return __xuiBreadcrumbGetLocalRect(pWidget, iIndex, 1);
}

XUI_API int xuiBreadcrumbGetHoverIndex(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return (pData != NULL) ? pData->iHoverIndex : -1;
}

XUI_API int xuiBreadcrumbGetActiveIndex(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return (pData != NULL) ? pData->iActiveIndex : -1;
}

XUI_API int xuiBreadcrumbGetClickCount(xui_widget pWidget)
{
	xui_breadcrumb_data_t* pData;

	pData = __xuiBreadcrumbGetData(pWidget);
	return (pData != NULL) ? pData->iClickCount : 0;
}

#endif
