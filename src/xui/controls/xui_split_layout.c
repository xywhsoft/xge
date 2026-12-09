#include "xui_config.h"
#if XUI_ENABLE_SPLIT_LAYOUT
#include "xui_internal.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { XUI_SPLIT_LAYOUT_SMALL_STEP = 8, XUI_SPLIT_LAYOUT_LARGE_STEP = 24 };

typedef struct xui_split_layout_pane_t {
	xui_widget pWidget;
	float fWeight;
	float fFixedSize;
	float fResolvedSize;
	float fMinSize;
	float fMaxSize;
	int iMode;
} xui_split_layout_pane_t;

typedef struct xui_split_layout_divider_t {
	xui_widget pWidget;
	xui_rect_t tLayoutRect;
	xui_rect_t tVisualRect;
	xui_rect_t tHitRect;
} xui_split_layout_divider_t;

typedef struct xui_split_layout_data_t {
	xui_split_layout_change_proc onChange;
	void* pChangeUser;
	xui_split_layout_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
	xui_split_layout_divider_t arrDividers[XUI_SPLIT_LAYOUT_MAX_PANES - 1];
	xui_rect_t tContentRect;
	xui_rect_t tShadowRect;
	int iOrientation;
	int iPaneCount;
	int iHoverDivider;
	int iActiveDivider;
	int iChangeCount;
	uint64_t iActivePointerId;
	int iActivePointerType;
	float fDividerSize;
	float fDividerVisualSize;
	float fDividerHitSize;
	float fResolvedDividerSize;
	float fResolvedDividerVisualSize;
	float fResolvedDividerHitSize;
	float fDragStartMouse;
	float fDragCurrentMouse;
	float fDragOffset;
	uint32_t iDividerColor;
	uint32_t iDividerHoverColor;
	uint32_t iDividerActiveColor;
	uint32_t iShadowColor;
	uint32_t arrPaintColors[4];
	int bPaintColorsReady;
} xui_split_layout_data_t;

static int __xuiSplitLayoutFloatValid(float fValue)
{
	return isfinite(fValue) && fValue >= 0.0f && fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiSplitLayoutPositiveFloatValid(float fValue)
{
	return __xuiSplitLayoutFloatValid(fValue) && fValue > 0.0f;
}

static xui_thickness_t __xuiSplitLayoutThickness(float fLeft, float fTop, float fRight, float fBottom)
{
	xui_thickness_t tValue;

	tValue.fLeft = fLeft;
	tValue.fTop = fTop;
	tValue.fRight = fRight;
	tValue.fBottom = fBottom;
	return tValue;
}

static int __xuiSplitLayoutDescValid(const xui_split_layout_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( (pDesc->iOrientation != 0) &&
	     (pDesc->iOrientation != XUI_ORIENTATION_HORIZONTAL) &&
	     (pDesc->iOrientation != XUI_ORIENTATION_VERTICAL) ) {
		return 0;
	}
	if ( (pDesc->iPaneCount != 0) &&
	     ((pDesc->iPaneCount < 1) || (pDesc->iPaneCount > XUI_SPLIT_LAYOUT_MAX_PANES)) ) {
		return 0;
	}
	if ( !__xuiSplitLayoutFloatValid(pDesc->fDividerSize) ||
	     !__xuiSplitLayoutFloatValid(pDesc->fDividerVisualSize) ||
	     !__xuiSplitLayoutFloatValid(pDesc->fDividerHitSize) ) {
		return 0;
	}
	return 1;
}

static int __xuiSplitLayoutOrientationValid(int iOrientation)
{
	return (iOrientation == XUI_ORIENTATION_HORIZONTAL) || (iOrientation == XUI_ORIENTATION_VERTICAL);
}

static int __xuiSplitLayoutPaneModeValid(int iMode)
{
	return (iMode == XUI_SPLIT_PANE_GROW) || (iMode == XUI_SPLIT_PANE_FIXED);
}

static float __xuiSplitLayoutAbsFloat(float fValue)
{
	return (fValue < 0.0f) ? -fValue : fValue;
}

static void __xuiSplitLayoutIncrementCounter(int* pValue)
{
	if ( (pValue != NULL) && (*pValue < INT_MAX) ) {
		(*pValue)++;
	}
}

static float __xuiSplitLayoutMinFloat(float fA, float fB)
{
	return (fA < fB) ? fA : fB;
}

static float __xuiSplitLayoutMaxFloat(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static float __xuiSplitLayoutClampFloat(float fValue, float fMin, float fMax)
{
	if ( fValue < fMin ) return fMin;
	if ( fValue > fMax ) return fMax;
	return fValue;
}

static int __xuiSplitLayoutAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static xui_split_layout_data_t* __xuiSplitLayoutGetData(xui_widget pWidget)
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
	pType = xuiWidgetFindType(pContext, "splitlayout");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_split_layout_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiSplitLayoutWidgetAlive(xui_widget pWidget)
{
	xui_context pContext;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext);
}

static int __xuiSplitLayoutStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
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

static int __xuiSplitLayoutStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) &&
	     (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) &&
	     __xuiSplitLayoutFloatValid(tProperty.tValue.fFloat) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static void __xuiSplitLayoutResolve(xui_widget pWidget, xui_split_layout_data_t* pData)
{
	pData->fResolvedDividerSize = pData->fDividerSize;
	pData->fResolvedDividerVisualSize = pData->fDividerVisualSize;
	pData->fResolvedDividerHitSize = pData->fDividerHitSize;
	(void)__xuiSplitLayoutStyleFloat(pWidget, "splitlayout.divider.size", &pData->fResolvedDividerSize);
	(void)__xuiSplitLayoutStyleFloat(pWidget, "splitlayout.divider.visual_size", &pData->fResolvedDividerVisualSize);
	(void)__xuiSplitLayoutStyleFloat(pWidget, "splitlayout.divider.hit_size", &pData->fResolvedDividerHitSize);
	if ( pData->fResolvedDividerSize <= 0.0f ) {
		pData->fResolvedDividerSize = 3.0f;
	}
	if ( pData->fResolvedDividerVisualSize <= 0.0f ) {
		pData->fResolvedDividerVisualSize = 3.0f;
	}
	if ( pData->fResolvedDividerHitSize <= 0.0f ) {
		pData->fResolvedDividerHitSize = 12.0f;
	}
	if ( pData->fResolvedDividerVisualSize > pData->fResolvedDividerHitSize ) {
		pData->fResolvedDividerHitSize = pData->fResolvedDividerVisualSize;
	}
}

static void __xuiSplitLayoutResolveColors(xui_widget pWidget, const xui_split_layout_data_t* pData, uint32_t* pDivider, uint32_t* pHover, uint32_t* pActive, uint32_t* pShadow)
{
	*pDivider = pData->iDividerColor;
	*pHover = pData->iDividerHoverColor;
	*pActive = pData->iDividerActiveColor;
	*pShadow = pData->iShadowColor;
	(void)__xuiSplitLayoutStyleColor(pWidget, "splitlayout.divider.color", pDivider);
	(void)__xuiSplitLayoutStyleColor(pWidget, "splitlayout.divider.hover_color", pHover);
	(void)__xuiSplitLayoutStyleColor(pWidget, "splitlayout.divider.active_color", pActive);
	(void)__xuiSplitLayoutStyleColor(pWidget, "splitlayout.shadow.color", pShadow);
}

static float __xuiSplitLayoutAxisSize(const xui_split_layout_data_t* pData, xui_rect_t tRect)
{
	return (pData->iOrientation == XUI_ORIENTATION_VERTICAL) ? tRect.fW : tRect.fH;
}

static float __xuiSplitLayoutCrossSize(const xui_split_layout_data_t* pData, xui_rect_t tRect)
{
	return (pData->iOrientation == XUI_ORIENTATION_VERTICAL) ? tRect.fH : tRect.fW;
}

static float __xuiSplitLayoutAxisStart(const xui_split_layout_data_t* pData, xui_rect_t tRect)
{
	return (pData->iOrientation == XUI_ORIENTATION_VERTICAL) ? tRect.fX : tRect.fY;
}

static float __xuiSplitLayoutAxisEnd(const xui_split_layout_data_t* pData, xui_rect_t tRect)
{
	return __xuiSplitLayoutAxisStart(pData, tRect) + __xuiSplitLayoutAxisSize(pData, tRect);
}

static float __xuiSplitLayoutEventAxis(xui_widget pSplit, const xui_split_layout_data_t* pData, const xui_event_t* pEvent)
{
	xui_rect_t tWorld;

	tWorld = xuiWidgetGetWorldRect(pSplit);
	return (pData->iOrientation == XUI_ORIENTATION_VERTICAL) ? (pEvent->fX - tWorld.fX) : (pEvent->fY - tWorld.fY);
}

static float __xuiSplitLayoutPaneMin(const xui_split_layout_pane_t* pPane)
{
	return (pPane->fMinSize > 0.0f) ? pPane->fMinSize : 0.0f;
}

static float __xuiSplitLayoutPaneMax(const xui_split_layout_pane_t* pPane)
{
	return (pPane->fMaxSize > 0.0f) ? pPane->fMaxSize : XUI_LAYOUT_UNBOUNDED;
}

static float __xuiSplitLayoutClampPaneSize(const xui_split_layout_pane_t* pPane, float fSize)
{
	float fMin;
	float fMax;

	fMin = __xuiSplitLayoutPaneMin(pPane);
	fMax = __xuiSplitLayoutPaneMax(pPane);
	if ( fSize < fMin ) {
		fSize = fMin;
	}
	if ( fSize > fMax ) {
		fSize = fMax;
	}
	return fSize;
}

static int __xuiSplitLayoutDividerIndex(xui_split_layout_data_t* pData, xui_widget pDivider)
{
	int i;

	if ( (pData == NULL) || (pDivider == NULL) ) {
		return -1;
	}
	for ( i = 0; i < pData->iPaneCount - 1; i++ ) {
		if ( pData->arrDividers[i].pWidget == pDivider ) {
			return i;
		}
	}
	return -1;
}

static xui_rect_t __xuiSplitLayoutCenteredRect(const xui_split_layout_data_t* pData,
	xui_rect_t tLayout, float fSize)
{
	if ( pData->iOrientation == XUI_ORIENTATION_VERTICAL ) {
		return xuiInternalRectFromFloatNearest(tLayout.fX + (tLayout.fW - fSize) * 0.5f,
			tLayout.fY, fSize, tLayout.fH);
	}
	return xuiInternalRectFromFloatNearest(tLayout.fX,
		tLayout.fY + (tLayout.fH - fSize) * 0.5f, tLayout.fW, fSize);
}

static void __xuiSplitLayoutRefreshGeometry(xui_widget pSplit, xui_split_layout_data_t* pData)
{
	int i;
	if ( pSplit == NULL || pData == NULL ) return;
	__xuiSplitLayoutResolve(pSplit, pData);
	pData->tContentRect = xuiWidgetGetContentRect(pSplit);
	for ( i = 0; i < pData->iPaneCount; ++i ) {
		if ( pData->arrPanes[i].pWidget != NULL ) {
			pData->arrPanes[i].fResolvedSize = __xuiSplitLayoutAxisSize(pData,
				xuiWidgetGetRect(pData->arrPanes[i].pWidget));
		}
		if ( i + 1 < pData->iPaneCount && pData->arrDividers[i].pWidget != NULL ) {
			xui_rect_t tLayout = xuiWidgetGetRect(pData->arrDividers[i].pWidget);
			pData->arrDividers[i].tLayoutRect = tLayout;
			pData->arrDividers[i].tVisualRect = __xuiSplitLayoutCenteredRect(pData, tLayout, pData->fResolvedDividerVisualSize);
			pData->arrDividers[i].tHitRect = __xuiSplitLayoutCenteredRect(pData, tLayout, pData->fResolvedDividerHitSize);
		}
	}
}

static uint32_t __xuiSplitLayoutDividerState(xui_widget pSplit, xui_split_layout_data_t* pData, int iDivider)
{
	uint32_t iState;
	xui_widget pDivider;

	iState = 0;
	if ( !xuiWidgetGetEffectiveEnabled(pSplit) ) {
		return XUI_WIDGET_STATE_DISABLED;
	}
	if ( (iDivider >= 0) && (iDivider < pData->iPaneCount - 1) ) {
		pDivider = pData->arrDividers[iDivider].pWidget;
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pSplit)) == pDivider ) {
			iState |= XUI_WIDGET_STATE_FOCUS;
		}
	}
	if ( pData->iActiveDivider == iDivider ) {
		iState |= XUI_WIDGET_STATE_ACTIVE;
	} else if ( pData->iHoverDivider == iDivider ) {
		iState |= XUI_WIDGET_STATE_HOVER;
	}
	return iState;
}

static void __xuiSplitLayoutSyncDividerState(xui_widget pSplit, xui_split_layout_data_t* pData, int iDivider)
{
	xui_widget pDivider;
	uint32_t iState;

	if ( (iDivider < 0) || (iDivider >= pData->iPaneCount - 1) ) {
		return;
	}
	pDivider = pData->arrDividers[iDivider].pWidget;
	if ( pDivider == NULL ) {
		return;
	}
	iState = __xuiSplitLayoutDividerState(pSplit, pData, iDivider);
	(void)xuiWidgetSetStateId(pDivider, iState);
}

static void __xuiSplitLayoutSyncAllDividerStates(xui_widget pSplit, xui_split_layout_data_t* pData)
{
	int i;

	for ( i = 0; i < pData->iPaneCount - 1; i++ ) {
		__xuiSplitLayoutSyncDividerState(pSplit, pData, i);
	}
}

static int __xuiSplitLayoutDrawRect(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( (__xuiSplitLayoutAlpha(iColor) == 0) || (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	if ( (pProxy == NULL) || (pProxy->drawRectFill == NULL) ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return pProxy->drawRectFill(pProxy, pDraw, xuiInternalSnapRect(tRect), iColor);
}

static int __xuiSplitLayoutDividerRender(xui_widget pDivider, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_widget pSplit;
	xui_split_layout_data_t* pData;
	xui_proxy pProxy;
	xui_rect_t tRect;
	xui_rect_t tHit;
	uint32_t iDivider;
	uint32_t iHover;
	uint32_t iActive;
	uint32_t iShadow;
	uint32_t iColor;
	int iIndex;

	pSplit = (xui_widget)pUser;
	pData = __xuiSplitLayoutGetData(pSplit);
	if ( (pData == NULL) || (pDivider == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xuiSplitLayoutDividerIndex(pData, pDivider);
	if ( iIndex < 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiSplitLayoutRefreshGeometry(pSplit, pData);
	__xuiSplitLayoutResolveColors(pSplit, pData, &iDivider, &iHover, &iActive, &iShadow);
	(void)iShadow;
	iColor = iDivider;
	if ( (iStateId & XUI_WIDGET_STATE_DISABLED) != 0u ) {
		iColor = (iDivider & 0xffffff00u) | ((iDivider & 0xffu) / 2u);
	} else if ( (iStateId & XUI_WIDGET_STATE_ACTIVE) != 0u ) {
		iColor = iActive;
	} else if ( (iStateId & XUI_WIDGET_STATE_HOVER) != 0u ) {
		iColor = iHover;
	}
	tRect = pData->arrDividers[iIndex].tVisualRect;
	tHit = pData->arrDividers[iIndex].tLayoutRect;
	tRect.fX -= tHit.fX;
	tRect.fY -= tHit.fY;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pSplit));
	return __xuiSplitLayoutDrawRect(pProxy, pDraw, tRect, iColor);
}

static int __xuiSplitLayoutInitCacheStates(xui_widget pWidget)
{
	static const uint32_t arrState[] = {
		0,
		XUI_WIDGET_STATE_HOVER,
		XUI_WIDGET_STATE_ACTIVE,
		XUI_WIDGET_STATE_FOCUS,
		XUI_WIDGET_STATE_HOVER | XUI_WIDGET_STATE_FOCUS,
		XUI_WIDGET_STATE_DISABLED,
		XUI_WIDGET_STATE_ACTIVE | XUI_WIDGET_STATE_FOCUS
	};
	int i;
	int iRet;

	iRet = xuiWidgetSetCacheStateCount(pWidget, (int)(sizeof(arrState) / sizeof(arrState[0])));
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < (int)(sizeof(arrState) / sizeof(arrState[0])); i++ ) {
		iRet = xuiWidgetSetCacheStateId(pWidget, i, 0x7a000000u + (uint32_t)i);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 0; i < (int)(sizeof(arrState) / sizeof(arrState[0])); i++ ) {
		iRet = xuiWidgetSetCacheStateId(pWidget, i, arrState[i]);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static void __xuiSplitLayoutDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiSplitLayoutConfigurePane(xui_widget pPane)
{
	int iRet;

	if ( pPane == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiWidgetSetLayoutType(pPane, XUI_LAYOUT_COLUMN);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pPane, XUI_SIZE_FILL, XUI_SIZE_FILL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlex(pPane, 1.0f, 1.0f);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPadding(pPane,
		__xuiSplitLayoutThickness(8.0f, 8.0f, 8.0f, 8.0f));
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetGap(pPane, 6.0f);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pPane, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pPane, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	return iRet;
}

static int __xuiSplitLayoutDividerAccessibleCount(xui_widget pDivider, void* pUser);
static int __xuiSplitLayoutDividerAccessibleGet(xui_widget pDivider, int iIndex,
	xui_accessible_node_t* pNode, void* pUser);
static int __xuiSplitLayoutDividerAccessibleAction(xui_widget pDivider, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser);

static int __xuiSplitLayoutConfigureDivider(xui_widget pSplit, xui_widget pDivider)
{
	xui_cache_policy_t tPolicy;
	int iRet;

	if ( (pSplit == NULL) || (pDivider == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiSplitLayoutDefaultCachePolicy(&tPolicy);
	iRet = xuiWidgetSetCachePolicy(pDivider, &tPolicy);
	if ( iRet == XUI_OK ) iRet = __xuiSplitLayoutInitCacheStates(pDivider);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCacheRenderCallback(pDivider, __xuiSplitLayoutDividerRender, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayoutType(pDivider, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pDivider, XUI_SIZE_FILL, XUI_SIZE_FILL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pDivider, XUI_OVERFLOW_VISIBLE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayer(pDivider, XUI_LAYER_NORMAL, 10);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pDivider, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pDivider, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCancelAction(pDivider, NULL, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAccessibilityProvider(pDivider,
		__xuiSplitLayoutDividerAccessibleCount, __xuiSplitLayoutDividerAccessibleGet,
		__xuiSplitLayoutDividerAccessibleAction, pSplit);
	return iRet;
}

static int __xuiSplitLayoutInitDividerEvents(xui_widget pDivider, xui_widget pSplit);
static void __xuiSplitLayoutCancelActiveDrag(xui_widget pSplit,
	xui_split_layout_data_t* pData, int bReleaseCapture);

static xui_table_track_t __xuiSplitLayoutTrack(int iMode, float fValue, float fMin, float fMax, float fWeight)
{
	xui_table_track_t tTrack;
	tTrack.iSizeMode = iMode;
	tTrack.fValue = fValue;
	tTrack.fMin = fMin;
	tTrack.fMax = fMax;
	tTrack.fWeight = fWeight;
	tTrack.fShrink = 0.0f;
	return tTrack;
}

static int __xuiSplitLayoutTrackEqual(const xui_table_track_t* pA, const xui_table_track_t* pB)
{
	return pA->iSizeMode == pB->iSizeMode
		&& pA->fValue == pB->fValue
		&& pA->fMin == pB->fMin
		&& pA->fMax == pB->fMax
		&& pA->fWeight == pB->fWeight
		&& pA->fShrink == pB->fShrink;
}

static int __xuiSplitLayoutSetTrack(xui_widget pWidget, int bRow, int iIndex, const xui_table_track_t* pTrack)
{
	xui_table_track_t tCurrent;
	int iRet = bRow ? xuiWidgetGetTableRow(pWidget, iIndex, &tCurrent)
		: xuiWidgetGetTableColumn(pWidget, iIndex, &tCurrent);
	if ( iRet != XUI_OK ) return iRet;
	if ( __xuiSplitLayoutTrackEqual(&tCurrent, pTrack) ) return XUI_OK;
	return bRow ? xuiWidgetSetTableRow(pWidget, iIndex, pTrack)
		: xuiWidgetSetTableColumn(pWidget, iIndex, pTrack);
}

static int __xuiSplitLayoutSetCell(xui_widget pWidget, int iRow, int iColumn)
{
	int iCurrentRow;
	int iCurrentColumn;
	int iRowSpan;
	int iColumnSpan;
	int iRet = xuiWidgetGetTableCell(pWidget, &iCurrentRow, &iCurrentColumn, &iRowSpan, &iColumnSpan);
	if ( iRet != XUI_OK ) return iRet;
	if ( iCurrentRow == iRow && iCurrentColumn == iColumn && iRowSpan == 1 && iColumnSpan == 1 ) return XUI_OK;
	return xuiWidgetSetTableCell(pWidget, iRow, iColumn, 1, 1);
}

static int __xuiSplitLayoutPrepare(xui_widget pWidget, void* pUser)
{
	xui_split_layout_data_t* pData = (xui_split_layout_data_t*)pUser;
	xui_table_track_t tCross;
	xui_table_track_t tTrack;
	int iRows;
	int iColumns;
	int iAxisTracks;
	int iRet;
	int i;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiSplitLayoutResolve(pWidget, pData);
	iAxisTracks = pData->iPaneCount > 0 ? pData->iPaneCount * 2 - 1 : 1;
	iRows = pData->iOrientation == XUI_ORIENTATION_VERTICAL ? 1 : iAxisTracks;
	iColumns = pData->iOrientation == XUI_ORIENTATION_VERTICAL ? iAxisTracks : 1;
	if ( pWidget->tLayout.iLayoutType != XUI_LAYOUT_TABLE ) {
		iRet = xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_TABLE);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pWidget->iTableRowCount != iRows || pWidget->iTableColumnCount != iColumns ) {
		iRet = xuiWidgetSetTableSize(pWidget, iRows, iColumns);
		if ( iRet != XUI_OK ) return iRet;
	}
	tCross = __xuiSplitLayoutTrack(XUI_SIZE_FILL, 0.0f, 0.0f, XUI_LAYOUT_UNBOUNDED, 1.0f);
	iRet = __xuiSplitLayoutSetTrack(pWidget, pData->iOrientation == XUI_ORIENTATION_VERTICAL, 0, &tCross);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < pData->iPaneCount; ++i ) {
		xui_split_layout_pane_t* pPane = &pData->arrPanes[i];
		float fMaximum = __xuiSplitLayoutPaneMax(pPane);
		if ( pPane->iMode == XUI_SPLIT_PANE_FIXED ) {
			tTrack = __xuiSplitLayoutTrack(XUI_SIZE_FIXED,
				__xuiSplitLayoutClampPaneSize(pPane, pPane->fFixedSize),
				__xuiSplitLayoutPaneMin(pPane), fMaximum, 0.0f);
		} else {
			tTrack = __xuiSplitLayoutTrack(XUI_SIZE_FILL, 0.0f,
				__xuiSplitLayoutPaneMin(pPane), fMaximum,
				pPane->fWeight > 0.0f ? pPane->fWeight : 1.0f);
		}
		tTrack.fShrink = 1.0f;
		iRet = __xuiSplitLayoutSetTrack(pWidget, pData->iOrientation != XUI_ORIENTATION_VERTICAL, i * 2, &tTrack);
		if ( iRet != XUI_OK ) return iRet;
		if ( pPane->pWidget != NULL ) {
			iRet = __xuiSplitLayoutSetCell(pPane->pWidget,
				pData->iOrientation == XUI_ORIENTATION_VERTICAL ? 0 : i * 2,
				pData->iOrientation == XUI_ORIENTATION_VERTICAL ? i * 2 : 0);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( i + 1 < pData->iPaneCount ) {
			tTrack = __xuiSplitLayoutTrack(XUI_SIZE_FIXED, pData->fResolvedDividerSize,
				0.0f, XUI_LAYOUT_UNBOUNDED, 0.0f);
			iRet = __xuiSplitLayoutSetTrack(pWidget, pData->iOrientation != XUI_ORIENTATION_VERTICAL, i * 2 + 1, &tTrack);
			if ( iRet != XUI_OK ) return iRet;
			if ( pData->arrDividers[i].pWidget != NULL ) {
				iRet = __xuiSplitLayoutSetCell(pData->arrDividers[i].pWidget,
					pData->iOrientation == XUI_ORIENTATION_VERTICAL ? 0 : i * 2 + 1,
					pData->iOrientation == XUI_ORIENTATION_VERTICAL ? i * 2 + 1 : 0);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
	}
	return XUI_OK;
}

static int __xuiSplitLayoutContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	(void)pWidget;
	(void)pUser;
	if ( pSize == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pSize->fX = 240.0f;
	pSize->fY = 160.0f;
	if ( (tConstraint.fX >= 0.0f) &&
		(tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
		(pSize->fX > tConstraint.fX) ) {
		pSize->fX = tConstraint.fX;
	}
	if ( (tConstraint.fY >= 0.0f) &&
		(tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
		(pSize->fY > tConstraint.fY) ) {
		pSize->fY = tConstraint.fY;
	}
	return XUI_OK;
}

static int __xuiSplitLayoutCreatePane(xui_widget pSplit, xui_split_layout_data_t* pData, int iIndex)
{
	xui_widget pPane;
	int iRet;

	if ( pData->arrPanes[iIndex].pWidget != NULL ) {
		return XUI_OK;
	}
	iRet = xuiInternalWidgetCreatePart(pSplit,NULL,&pPane,NULL);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = __xuiSplitLayoutConfigurePane(pPane);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pSplit,pSplit,pPane,NULL);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pSplit,pPane);
		return iRet;
	}
	pData->arrPanes[iIndex].pWidget = pPane;
	(void)xuiInternalWidgetBindPartSlot(pSplit,pPane,&pData->arrPanes[iIndex].pWidget);
	return XUI_OK;
}

static int __xuiSplitLayoutCreateDivider(xui_widget pSplit, xui_split_layout_data_t* pData, int iIndex)
{
	xui_widget pDivider;
	int iRet;

	if ( pData->arrDividers[iIndex].pWidget != NULL ) {
		return XUI_OK;
	}
	iRet = xuiInternalWidgetCreatePart(pSplit,NULL,&pDivider,NULL);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = __xuiSplitLayoutConfigureDivider(pSplit, pDivider);
	if ( iRet == XUI_OK ) iRet = __xuiSplitLayoutInitDividerEvents(pDivider, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pSplit,pSplit,pDivider,NULL);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pSplit,pDivider);
		return iRet;
	}
	pData->arrDividers[iIndex].pWidget = pDivider;
	(void)xuiInternalWidgetBindPartSlot(pSplit,pDivider,&pData->arrDividers[iIndex].pWidget);
	return XUI_OK;
}

static void __xuiSplitLayoutDefaultPane(xui_split_layout_pane_t* pPane)
{
	xui_widget pWidget;

	pWidget = pPane->pWidget;
	memset(pPane, 0, sizeof(*pPane));
	pPane->pWidget = pWidget;
	pPane->fWeight = 1.0f;
	pPane->fFixedSize = 160.0f;
	pPane->fResolvedSize = 0.0f;
	pPane->fMinSize = 64.0f;
	pPane->fMaxSize = 0.0f;
	pPane->iMode = XUI_SPLIT_PANE_GROW;
}

static int __xuiSplitLayoutSetPaneCountInternal(xui_widget pWidget, xui_split_layout_data_t* pData, int iPaneCount)
{
	int iFirstNewDivider;
	int iOldPaneCount;
	int i;
	int iRet;

	if ( (iPaneCount < 1) || (iPaneCount > XUI_SPLIT_LAYOUT_MAX_PANES) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iPaneCount == pData->iPaneCount ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	__xuiSplitLayoutCancelActiveDrag(pWidget, pData, 1);
	iOldPaneCount = pData->iPaneCount;
	if ( iPaneCount < pData->iPaneCount ) {
		for ( i = iPaneCount; i < pData->iPaneCount; i++ ) {
			if ( pData->arrPanes[i].pWidget != NULL ) {
				(void)xuiInternalWidgetDestroyPart(pWidget,pData->arrPanes[i].pWidget);
				pData->arrPanes[i].pWidget = NULL;
			}
			__xuiSplitLayoutDefaultPane(&pData->arrPanes[i]);
		}
		for ( i = iPaneCount - 1; i < pData->iPaneCount - 1; i++ ) {
			if ( (i >= 0) && (pData->arrDividers[i].pWidget != NULL) ) {
				(void)xuiInternalWidgetDestroyPart(pWidget,pData->arrDividers[i].pWidget);
				pData->arrDividers[i].pWidget = NULL;
			}
			if ( i >= 0 ) memset(&pData->arrDividers[i], 0, sizeof(pData->arrDividers[i]));
		}
	}
	for ( i = 0; i < iPaneCount; i++ ) {
		if ( pData->arrPanes[i].fWeight <= 0.0f ) {
			__xuiSplitLayoutDefaultPane(&pData->arrPanes[i]);
		}
		iRet = __xuiSplitLayoutCreatePane(pWidget, pData, i);
		if ( iRet != XUI_OK ) goto rollback_growth;
	}
	for ( i = 0; i < iPaneCount - 1; i++ ) {
		iRet = __xuiSplitLayoutCreateDivider(pWidget, pData, i);
		if ( iRet != XUI_OK ) goto rollback_growth;
	}
	pData->iPaneCount = iPaneCount;
	if ( pData->iHoverDivider >= iPaneCount - 1 ) pData->iHoverDivider = -1;
	if ( pData->iActiveDivider >= iPaneCount - 1 ) pData->iActiveDivider = -1;
	__xuiSplitLayoutSyncAllDividerStates(pWidget, pData);
	return XUI_OK;

rollback_growth:
	if ( iPaneCount > iOldPaneCount ) {
		for ( i = iOldPaneCount; i < iPaneCount; i++ ) {
			if ( pData->arrPanes[i].pWidget != NULL ) {
				(void)xuiInternalWidgetDestroyPart(pWidget,pData->arrPanes[i].pWidget);
				pData->arrPanes[i].pWidget = NULL;
			}
			__xuiSplitLayoutDefaultPane(&pData->arrPanes[i]);
		}
		iFirstNewDivider = (iOldPaneCount > 0) ? iOldPaneCount - 1 : 0;
		for ( i = iFirstNewDivider; i < iPaneCount - 1; i++ ) {
			if ( pData->arrDividers[i].pWidget != NULL ) {
				(void)xuiInternalWidgetDestroyPart(pWidget,pData->arrDividers[i].pWidget);
				pData->arrDividers[i].pWidget = NULL;
			}
			memset(&pData->arrDividers[i], 0, sizeof(pData->arrDividers[i]));
		}
	}
	return iRet;
}

static void __xuiSplitLayoutHideShadow(xui_widget pSplit, xui_split_layout_data_t* pData)
{
	if ( pData != NULL ) {
		pData->tShadowRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	xuiInternalDragAdornerHide(xuiWidgetGetContext(pSplit), pSplit);
}

static int __xuiSplitLayoutPointerMatches(const xui_split_layout_data_t* pData,
	const xui_event_t* pEvent)
{
	return pData != NULL && pEvent != NULL && pData->iActiveDivider >= 0 &&
		pData->iActivePointerId == pEvent->iPointerId &&
		pData->iActivePointerType == pEvent->iPointerType;
}

static void __xuiSplitLayoutCancelActiveDrag(xui_widget pSplit,
	xui_split_layout_data_t* pData, int bReleaseCapture)
{
	xui_context pContext;
	xui_widget pDivider;
	uint64_t iPointerId;
	int iPointerType;
	int iDivider;

	if ( pSplit == NULL || pData == NULL ) return;
	if ( pData->iActiveDivider < 0 ) return;
	pContext = xuiWidgetGetContext(pSplit);
	iDivider = pData->iActiveDivider;
	pDivider = (iDivider >= 0 && iDivider < pData->iPaneCount - 1) ?
		pData->arrDividers[iDivider].pWidget : NULL;
	iPointerId = pData->iActivePointerId;
	iPointerType = pData->iActivePointerType;
	pData->iActiveDivider = -1;
	pData->iActivePointerId = 0;
	pData->iActivePointerType = XUI_POINTER_TYPE_MOUSE;
	__xuiSplitLayoutHideShadow(pSplit, pData);
	__xuiSplitLayoutSyncAllDividerStates(pSplit, pData);
	if ( bReleaseCapture && xuiInternalContextIsValid(pContext) && pDivider != NULL &&
	     xuiGetPointerCaptureEx(pContext, iPointerId, iPointerType) == pDivider ) {
		(void)xuiReleasePointerCaptureEx(pContext, iPointerId, iPointerType, pDivider);
	}
}

static float __xuiSplitLayoutDragAxis(xui_split_layout_data_t* pData)
{
	return pData->fDragCurrentMouse - pData->fDragOffset;
}

static float __xuiSplitLayoutClampDragAxis(xui_split_layout_data_t* pData, int iDivider, float fAxis)
{
	xui_split_layout_pane_t* pBefore;
	xui_split_layout_pane_t* pAfter;
	xui_rect_t tBeforeRect;
	xui_rect_t tAfterRect;
	float fBeforeStart;
	float fAfterEnd;
	float fMinAxis;
	float fMaxAxis;
	float fBeforeMax;
	float fAfterMax;

	if ( (iDivider < 0) || (iDivider >= pData->iPaneCount - 1) ) {
		return fAxis;
	}
	pBefore = &pData->arrPanes[iDivider];
	pAfter = &pData->arrPanes[iDivider + 1];
	if ( (pBefore->pWidget == NULL) || (pAfter->pWidget == NULL) ) {
		return fAxis;
	}
	tBeforeRect = xuiWidgetGetRect(pBefore->pWidget);
	tAfterRect = xuiWidgetGetRect(pAfter->pWidget);
	fBeforeStart = __xuiSplitLayoutAxisStart(pData, tBeforeRect);
	fAfterEnd = __xuiSplitLayoutAxisEnd(pData, tAfterRect);
	fBeforeMax = __xuiSplitLayoutPaneMax(pBefore);
	fAfterMax = __xuiSplitLayoutPaneMax(pAfter);
	fMinAxis = fBeforeStart + __xuiSplitLayoutPaneMin(pBefore);
	if ( fAfterMax < XUI_LAYOUT_UNBOUNDED ) {
		fMinAxis = __xuiSplitLayoutMaxFloat(fMinAxis, fAfterEnd - pData->fResolvedDividerSize - fAfterMax);
	}
	fMaxAxis = fAfterEnd - pData->fResolvedDividerSize - __xuiSplitLayoutPaneMin(pAfter);
	if ( fBeforeMax < XUI_LAYOUT_UNBOUNDED ) {
		fMaxAxis = __xuiSplitLayoutMinFloat(fMaxAxis, fBeforeStart + fBeforeMax);
	}
	if ( fMinAxis > fMaxAxis ) {
		fAxis = (fMinAxis + fMaxAxis) * 0.5f;
	} else {
		fAxis = __xuiSplitLayoutClampFloat(fAxis, fMinAxis, fMaxAxis);
	}
	return fAxis;
}

static int __xuiSplitLayoutUpdateShadow(xui_widget pSplit, xui_split_layout_data_t* pData)
{
	xui_drag_adorner_primitive_t tPrimitive;
	xui_rect_t tWorld;
	xui_rect_t tShadow;
	uint32_t iDivider;
	uint32_t iHover;
	uint32_t iActive;
	uint32_t iShadow;
	float fAxis;

	if ( (pData->iActiveDivider < 0) || (pData->iActiveDivider >= pData->iPaneCount - 1) ) {
		__xuiSplitLayoutHideShadow(pSplit, pData);
		return XUI_OK;
	}
	__xuiSplitLayoutRefreshGeometry(pSplit, pData);
	fAxis = __xuiSplitLayoutClampDragAxis(pData, pData->iActiveDivider, __xuiSplitLayoutDragAxis(pData));
	tWorld = xuiWidgetGetWorldRect(pSplit);
	/* Center on the pixel track just as the committed layout does. */
	if ( pData->iOrientation == XUI_ORIENTATION_VERTICAL ) {
		tShadow = xuiInternalRectFromFloatNearest(fAxis, pData->tContentRect.fY,
			pData->fResolvedDividerSize, pData->tContentRect.fH);
	} else {
		tShadow = xuiInternalRectFromFloatNearest(pData->tContentRect.fX, fAxis,
			pData->tContentRect.fW, pData->fResolvedDividerSize);
	}
	tShadow = __xuiSplitLayoutCenteredRect(pData, tShadow, pData->fResolvedDividerVisualSize);
	tShadow.fX += tWorld.fX;
	tShadow.fY += tWorld.fY;
	pData->tShadowRect = tShadow;
	__xuiSplitLayoutResolveColors(pSplit, pData, &iDivider, &iHover, &iActive, &iShadow);
	memset(&tPrimitive, 0, sizeof(tPrimitive));
	tPrimitive.iType = XUI_DRAG_ADORNER_RECT_FILL;
	tPrimitive.tRect = tShadow;
	tPrimitive.iColor = iShadow;
	return xuiInternalDragAdornerSet(xuiWidgetGetContext(pSplit), pSplit, &tPrimitive, 1);
}

static int __xuiSplitLayoutCommitAxis(xui_widget pSplit, xui_split_layout_data_t* pData,
	int iDivider, float fAxis, int bKeepConfiguration)
{
	xui_split_layout_pane_t* pBefore;
	xui_split_layout_pane_t* pAfter;
	xui_rect_t tBeforeRect;
	xui_rect_t tAfterRect;
	float fBeforeStart;
	float fAfterEnd;
	float fNewBefore;
	float fNewAfter;
	float fTotalWeight;
	float fBeforeWeight;
	float fAfterWeight;
	float fBeforeFlexible;
	float fAfterFlexible;
	float fPairFlexible;
	float fWeightRatio;
	float fCommittedBeforeFixed;
	float fCommittedAfterFixed;
	float fCommittedBeforeWeight;
	float fCommittedAfterWeight;
	int bChanged;
	int iRet;

	if ( (iDivider < 0) || (iDivider >= pData->iPaneCount - 1) ) {
		return XUI_OK;
	}
	pBefore = &pData->arrPanes[iDivider];
	pAfter = &pData->arrPanes[iDivider + 1];
	if ( (pBefore->pWidget == NULL) || (pAfter->pWidget == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fAxis = __xuiSplitLayoutClampDragAxis(pData, iDivider, fAxis);
	if ( bKeepConfiguration ) {
		xui_widget pDivider = pData->arrDividers[iDivider].pWidget;
		/* A user action that does not move the divider must not rewrite pane settings. */
		if ( pDivider != NULL && xuiInternalSnapPixel(fAxis) ==
		     __xuiSplitLayoutAxisStart(pData, xuiWidgetGetRect(pDivider)) ) return XUI_OK;
	}
	tBeforeRect = xuiWidgetGetRect(pBefore->pWidget);
	tAfterRect = xuiWidgetGetRect(pAfter->pWidget);
	fBeforeStart = __xuiSplitLayoutAxisStart(pData, tBeforeRect);
	fAfterEnd = __xuiSplitLayoutAxisEnd(pData, tAfterRect);
	fNewBefore = fAxis - fBeforeStart;
	fNewAfter = fAfterEnd - fAxis - pData->fResolvedDividerSize;
	if ( fNewBefore < 0.0f ) fNewBefore = 0.0f;
	if ( fNewAfter < 0.0f ) fNewAfter = 0.0f;

	fCommittedBeforeFixed = pBefore->fFixedSize;
	fCommittedAfterFixed = pAfter->fFixedSize;
	fCommittedBeforeWeight = pBefore->fWeight;
	fCommittedAfterWeight = pAfter->fWeight;
	bChanged = 0;
	if ( (pBefore->iMode == XUI_SPLIT_PANE_FIXED) && (pAfter->iMode == XUI_SPLIT_PANE_FIXED) ) {
		if ( __xuiSplitLayoutAbsFloat(pBefore->fFixedSize - fNewBefore) > 0.01f ) {
			fCommittedBeforeFixed = fNewBefore;
			bChanged = 1;
		}
		if ( __xuiSplitLayoutAbsFloat(pAfter->fFixedSize - fNewAfter) > 0.01f ) {
			fCommittedAfterFixed = fNewAfter;
			bChanged = 1;
		}
	} else if ( pBefore->iMode == XUI_SPLIT_PANE_FIXED ) {
		if ( __xuiSplitLayoutAbsFloat(pBefore->fFixedSize - fNewBefore) > 0.01f ) {
			fCommittedBeforeFixed = fNewBefore;
			bChanged = 1;
		}
	} else if ( pAfter->iMode == XUI_SPLIT_PANE_FIXED ) {
		if ( __xuiSplitLayoutAbsFloat(pAfter->fFixedSize - fNewAfter) > 0.01f ) {
			fCommittedAfterFixed = fNewAfter;
			bChanged = 1;
		}
	} else {
		/* Fraction tracks start at min_size and distribute only the remaining
		 * space by weight. Convert the requested pixel sizes back to that same
		 * flexible-space basis so the committed divider matches the preview. */
		fBeforeFlexible = __xuiSplitLayoutMaxFloat(0.0f,
			fNewBefore - __xuiSplitLayoutPaneMin(pBefore));
		fAfterFlexible = __xuiSplitLayoutMaxFloat(0.0f,
			fNewAfter - __xuiSplitLayoutPaneMin(pAfter));
		fPairFlexible = fBeforeFlexible + fAfterFlexible;
		fTotalWeight = ((pBefore->fWeight > 0.0f) ? pBefore->fWeight : 1.0f) + ((pAfter->fWeight > 0.0f) ? pAfter->fWeight : 1.0f);
		if ( fPairFlexible > 0.0001f ) {
			fWeightRatio = fBeforeFlexible / fPairFlexible;
			/* SplitLayout weights must remain positive. A pane at its minimum
			 * therefore keeps a negligible share which rounds to the same pixel. */
			fWeightRatio = __xuiSplitLayoutClampFloat(fWeightRatio, 0.000001f, 0.999999f);
			fBeforeWeight = fTotalWeight * fWeightRatio;
			fAfterWeight = fTotalWeight - fBeforeWeight;
		} else {
			fBeforeWeight = fTotalWeight * 0.5f;
			fAfterWeight = fTotalWeight - fBeforeWeight;
		}
		if ( __xuiSplitLayoutAbsFloat(pBefore->fWeight - fBeforeWeight) > 0.0001f ) {
			fCommittedBeforeWeight = fBeforeWeight;
			bChanged = 1;
		}
		if ( __xuiSplitLayoutAbsFloat(pAfter->fWeight - fAfterWeight) > 0.0001f ) {
			fCommittedAfterWeight = fAfterWeight;
			bChanged = 1;
		}
	}
	if ( bChanged == 0 ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pSplit,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pBefore->fFixedSize = fCommittedBeforeFixed;
	pAfter->fFixedSize = fCommittedAfterFixed;
	pBefore->fWeight = fCommittedBeforeWeight;
	pAfter->fWeight = fCommittedAfterWeight;
	__xuiSplitLayoutIncrementCounter(&pData->iChangeCount);
	if ( pData->arrDividers[iDivider].pWidget != NULL ) {
		xuiInternalAccessibilityQueue(pData->arrDividers[iDivider].pWidget,
			XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	}
	if ( pData->onChange != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pSplit, pData->onChange, xui_split_layout_change_proc, pData->pChangeUser, pSplit, iDivider);
		if ( !__xuiSplitLayoutWidgetAlive(pSplit) ) return XUI_OK;
	}
	return XUI_OK;
}

static int __xuiSplitLayoutCommitDrag(xui_widget pSplit, xui_split_layout_data_t* pData)
{
	/* Do not turn a click or a drag back to the start into a write of rounded sizes. */
	if ( pData->fDragCurrentMouse == pData->fDragStartMouse ) return XUI_OK;
	return __xuiSplitLayoutCommitAxis(pSplit, pData, pData->iActiveDivider,
		__xuiSplitLayoutDragAxis(pData), 1);
}

static int __xuiSplitLayoutApplyDividerAxis(xui_widget pSplit, xui_split_layout_data_t* pData,
	int iDivider, float fAxis, int bKeepConfiguration)
{
	if ( (pSplit == NULL) || (pData == NULL) || (iDivider < 0) || (iDivider >= pData->iPaneCount - 1) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iActiveDivider >= 0 ) {
		__xuiSplitLayoutCancelActiveDrag(pSplit, pData, 1);
		if ( !__xuiSplitLayoutWidgetAlive(pSplit) ) return XUI_OK;
		pData = __xuiSplitLayoutGetData(pSplit);
		if ( pData == NULL || iDivider >= pData->iPaneCount - 1 ) return XUI_ERROR_INVALID_STATE;
	}
	__xuiSplitLayoutRefreshGeometry(pSplit, pData);
	return __xuiSplitLayoutCommitAxis(pSplit, pData, iDivider, fAxis, bKeepConfiguration);
}

static int __xuiSplitLayoutSetDividerAxis(xui_widget pSplit, xui_split_layout_data_t* pData, int iDivider, float fAxis)
{
	return __xuiSplitLayoutApplyDividerAxis(pSplit, pData, iDivider, fAxis, 0);
}

XUI_API int xuiSplitLayoutGetDividerLimits(xui_widget widget, int divider, float* minimum, float* maximum)
{
	xui_split_layout_data_t* data = __xuiSplitLayoutGetData(widget);
	if ( data == NULL || divider < 0 || divider >= data->iPaneCount - 1 ||
	     (minimum == NULL && maximum == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiSplitLayoutRefreshGeometry(widget, data);
	if ( minimum != NULL ) *minimum = __xuiSplitLayoutClampDragAxis(data, divider, -XUI_LAYOUT_UNBOUNDED);
	if ( maximum != NULL ) *maximum = __xuiSplitLayoutClampDragAxis(data, divider, XUI_LAYOUT_UNBOUNDED);
	return XUI_OK;
}

XUI_API int xuiSplitLayoutSetDividerPosition(xui_widget widget, int divider, float position)
{
	if ( !isfinite(position) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiSplitLayoutSetDividerAxis(widget, __xuiSplitLayoutGetData(widget), divider, position);
}

static int __xuiSplitLayoutEqualizeDivider(xui_widget pSplit, xui_split_layout_data_t* pData, int iDivider)
{
	xui_rect_t tBefore;
	xui_rect_t tAfter;
	float fStart;
	float fCombined;

	if ( (pSplit == NULL) || (pData == NULL) || (iDivider < 0) || (iDivider >= pData->iPaneCount - 1) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiSplitLayoutRefreshGeometry(pSplit, pData);
	tBefore = xuiWidgetGetRect(pData->arrPanes[iDivider].pWidget);
	tAfter = xuiWidgetGetRect(pData->arrPanes[iDivider + 1].pWidget);
	fStart = __xuiSplitLayoutAxisStart(pData, tBefore);
	fCombined = __xuiSplitLayoutAxisSize(pData, tBefore) + pData->fResolvedDividerSize + __xuiSplitLayoutAxisSize(pData, tAfter);
	return __xuiSplitLayoutSetDividerAxis(pSplit, pData, iDivider, fStart + (fCombined - pData->fResolvedDividerSize) * 0.5f);
}

static int __xuiSplitLayoutDividerAccessibleCount(xui_widget pDivider, void* pUser)
{
	xui_widget pSplit;
	xui_split_layout_data_t* pData;

	pSplit = (xui_widget)pUser;
	pData = __xuiSplitLayoutGetData(pSplit);
	return (pData != NULL && __xuiSplitLayoutDividerIndex(pData, pDivider) >= 0) ? 1 : 0;
}

static xui_accessible_range_t __xuiSplitLayoutAccessibleRange(xui_split_layout_data_t* pData, int iDivider)
{
	/* The current value is a laid-out pixel. Advertise its limits in the
	 * same coordinate system, then clamp actual writes to the pane constraints. */
	return (xui_accessible_range_t){
		.iSize = sizeof(xui_accessible_range_t),
		.fValue = __xuiSplitLayoutAxisStart(pData, pData->arrDividers[iDivider].tLayoutRect),
		.fMin = xuiInternalSnapPixel(__xuiSplitLayoutClampDragAxis(pData, iDivider, -XUI_LAYOUT_UNBOUNDED)),
		.fMax = xuiInternalSnapPixel(__xuiSplitLayoutClampDragAxis(pData, iDivider, XUI_LAYOUT_UNBOUNDED)),
		.fStep = XUI_SPLIT_LAYOUT_SMALL_STEP,
		.fPageStep = XUI_SPLIT_LAYOUT_LARGE_STEP
	};
}

static int __xuiSplitLayoutDividerAccessibleGet(xui_widget pDivider, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_widget pSplit;
	xui_split_layout_data_t* pData;
	xui_rect_t tWorld;
	xui_rect_t tHit;
	int bDisabled;
	int bOffscreen;
	int bFocusable;
	int iDivider;

	pSplit = (xui_widget)pUser;
	pData = __xuiSplitLayoutGetData(pSplit);
	if ( pData == NULL || pNode == NULL || iIndex != 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	iDivider = __xuiSplitLayoutDividerIndex(pData, pDivider);
	if ( iDivider < 0 ) return XUI_ERROR_NOT_FOUND;
	__xuiSplitLayoutRefreshGeometry(pSplit, pData);
	tWorld = xuiWidgetGetWorldRect(pSplit);
	tHit = pData->arrDividers[iDivider].tHitRect;
	pNode->iId = 1;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_SEPARATOR;
	pNode->sName = xuiWidgetGetAccessibleName(pDivider) != NULL ?
		xuiWidgetGetAccessibleName(pDivider) : "Splitter";
	pNode->tBounds = (xui_rect_t){tWorld.fX + tHit.fX, tWorld.fY + tHit.fY, tHit.fW, tHit.fH};
	bDisabled = !xuiWidgetGetEffectiveEnabled(pDivider);
	bOffscreen = !xuiWidgetGetEffectiveVisible(pDivider);
	bFocusable = xuiWidgetGetEffectiveFocusable(pDivider);
	if ( bFocusable ) pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
	if ( xuiGetFocusWidget(xuiWidgetGetContext(pDivider)) == pDivider ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
	}
	if ( bDisabled ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	if ( bOffscreen ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	if ( pData->iOrientation == XUI_ORIENTATION_VERTICAL ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_VERTICAL;
	}
	pNode->tRange = __xuiSplitLayoutAccessibleRange(pData, iDivider);
	(void)snprintf(pDivider->sAccessibleValue, sizeof(pDivider->sAccessibleValue),
		"%.9g", pNode->tRange.fValue);
	pNode->sValue = pDivider->sAccessibleValue;
	if ( !bDisabled && !bOffscreen ) {
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_INCREMENT) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_DECREMENT);
		if ( bFocusable ) pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
	}
	return XUI_OK;
}

static int __xuiSplitLayoutDividerAccessibleAction(xui_widget pDivider, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_widget pSplit;
	xui_split_layout_data_t* pData;
	const xui_accessible_value_t* pValue;
	float fAxis;
	int iDivider;

	pSplit = (xui_widget)pUser;
	pData = __xuiSplitLayoutGetData(pSplit);
	if ( pData == NULL || (iNodeId != 0 && iNodeId != 1) ) return XUI_ERROR_INVALID_ARGUMENT;
	iDivider = __xuiSplitLayoutDividerIndex(pData, pDivider);
	if ( iDivider < 0 ) return XUI_ERROR_NOT_FOUND;
	if ( !xuiWidgetGetEffectiveEnabled(pDivider) || !xuiWidgetGetEffectiveVisible(pDivider) ) {
		return XUI_ERROR_INVALID_STATE;
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS ) {
		return xuiSetFocusWidget(xuiWidgetGetContext(pDivider), pDivider);
	}
	__xuiSplitLayoutRefreshGeometry(pSplit, pData);
	const xui_accessible_range_t tRange = __xuiSplitLayoutAccessibleRange(pData, iDivider);
	fAxis = (float)tRange.fValue;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_VALUE ) {
		pValue = (const xui_accessible_value_t*)pPayload;
		if ( pValue == NULL || pValue->iSize < sizeof(*pValue) ||
		     pValue->iType != XUI_ACCESSIBLE_VALUE_NUMBER || !isfinite(pValue->fNumber) ||
		     pValue->fNumber < tRange.fMin || pValue->fNumber > tRange.fMax ) {
			return XUI_ERROR_INVALID_ARGUMENT;
		}
		fAxis = (float)pValue->fNumber;
	} else if ( iAction == XUI_ACCESSIBLE_ACTION_INCREMENT ) {
		fAxis += XUI_SPLIT_LAYOUT_SMALL_STEP;
	} else if ( iAction == XUI_ACCESSIBLE_ACTION_DECREMENT ) {
		fAxis -= XUI_SPLIT_LAYOUT_SMALL_STEP;
	} else {
		return XUI_ERROR_UNSUPPORTED;
	}
	return __xuiSplitLayoutApplyDividerAxis(pSplit, pData, iDivider, fAxis, 1);
}

static int __xuiSplitLayoutPointerInside(xui_widget pSplit, xui_split_layout_data_t* pData, int iDivider, const xui_event_t* pEvent)
{
	xui_rect_t tWorld;
	xui_rect_t tHit;
	float fX;
	float fY;

	if ( (iDivider < 0) || (iDivider >= pData->iPaneCount - 1) ) {
		return 0;
	}
	tWorld = xuiWidgetGetWorldRect(pSplit);
	tHit = pData->arrDividers[iDivider].tHitRect;
	fX = pEvent->fX - tWorld.fX;
	fY = pEvent->fY - tWorld.fY;
	return (fX >= tHit.fX) && (fX <= tHit.fX + tHit.fW) &&
	       (fY >= tHit.fY) && (fY <= tHit.fY + tHit.fH);
}

static int __xuiSplitLayoutDividerPointerDown(xui_widget pDivider, xui_widget pSplit, xui_split_layout_data_t* pData, int iDivider, const xui_event_t* pEvent)
{
	xui_context pContext;
	float fMouse;
	float fLayoutStart;
	int iRet;

	if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) {
		return XUI_OK;
	}
	__xuiSplitLayoutRefreshGeometry(pSplit, pData);
	if ( !xuiWidgetGetEffectiveEnabled(pSplit) || !__xuiSplitLayoutPointerInside(pSplit, pData, iDivider, pEvent) ) {
		return XUI_OK;
	}
	if ( pData->iActiveDivider >= 0 ) return XUI_EVENT_DISPATCH_STOP;
	pContext = xuiWidgetGetContext(pSplit);
	if ( xuiWidgetGetEffectiveFocusable(pDivider) ) {
		iRet = xuiSetFocusWidget(pContext, pDivider);
		if ( iRet != XUI_OK || !__xuiSplitLayoutWidgetAlive(pSplit) ) return iRet;
	}
	iRet = xuiSetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType, pDivider);
	if ( iRet != XUI_OK || !__xuiSplitLayoutWidgetAlive(pSplit) ) return iRet;
	fMouse = __xuiSplitLayoutEventAxis(pSplit, pData, pEvent);
	fLayoutStart = __xuiSplitLayoutAxisStart(pData, pData->arrDividers[iDivider].tLayoutRect);
	pData->iActiveDivider = iDivider;
	pData->iHoverDivider = iDivider;
	pData->iActivePointerId = pEvent->iPointerId;
	pData->iActivePointerType = pEvent->iPointerType;
	pData->fDragStartMouse = fMouse;
	pData->fDragCurrentMouse = fMouse;
	pData->fDragOffset = fMouse - fLayoutStart;
	__xuiSplitLayoutSyncAllDividerStates(pSplit, pData);
	iRet = __xuiSplitLayoutUpdateShadow(pSplit, pData);
	if ( iRet != XUI_OK ) {
		__xuiSplitLayoutCancelActiveDrag(pSplit, pData, 1);
		return iRet;
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiSplitLayoutDividerPointerMove(xui_widget pDivider, xui_widget pSplit, xui_split_layout_data_t* pData, int iDivider, const xui_event_t* pEvent)
{
	int iRet;

	if ( pData->iActiveDivider >= 0 && !__xuiSplitLayoutPointerMatches(pData, pEvent) ) {
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( (pData->iActiveDivider == iDivider) &&
	     (xuiGetPointerCaptureEx(xuiWidgetGetContext(pSplit), pEvent->iPointerId, pEvent->iPointerType) == pDivider) ) {
		pData->fDragCurrentMouse = __xuiSplitLayoutEventAxis(pSplit, pData, pEvent);
		iRet = __xuiSplitLayoutUpdateShadow(pSplit, pData);
		if ( iRet != XUI_OK ) {
			__xuiSplitLayoutCancelActiveDrag(pSplit, pData, 1);
			return iRet;
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( pData->iHoverDivider != iDivider ) {
		pData->iHoverDivider = iDivider;
		__xuiSplitLayoutSyncAllDividerStates(pSplit, pData);
	}
	return XUI_OK;
}

static int __xuiSplitLayoutDividerPointerUp(xui_widget pDivider, xui_widget pSplit, xui_split_layout_data_t* pData, int iDivider, const xui_event_t* pEvent)
{
	xui_context pContext;
	int bWasActive;
	int iRet;

	if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) {
		return XUI_OK;
	}
	pContext = xuiWidgetGetContext(pSplit);
	if ( pData->iActiveDivider >= 0 && !__xuiSplitLayoutPointerMatches(pData, pEvent) ) {
		return XUI_EVENT_DISPATCH_STOP;
	}
	bWasActive = (pData->iActiveDivider == iDivider) ||
		(xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) == pDivider);
	if ( bWasActive ) {
		pData->fDragCurrentMouse = __xuiSplitLayoutEventAxis(pSplit, pData, pEvent);
		iRet = __xuiSplitLayoutCommitDrag(pSplit, pData);
		if ( !__xuiSplitLayoutWidgetAlive(pSplit) ) return XUI_EVENT_DISPATCH_STOP;
		__xuiSplitLayoutCancelActiveDrag(pSplit, pData, 1);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	__xuiSplitLayoutCancelActiveDrag(pSplit, pData, 1);
	return XUI_OK;
}

static void __xuiSplitLayoutCancelDrag(xui_widget pDivider, void* pUser)
{
	xui_widget pSplit;
	xui_split_layout_data_t* pData;

	pSplit = (xui_widget)pUser;
	pData = __xuiSplitLayoutGetData(pSplit);
	if ( (pData == NULL) || (pDivider == NULL) ) {
		return;
	}
	__xuiSplitLayoutCancelActiveDrag(pSplit, pData, 1);
}

static int __xuiSplitLayoutDividerEvent(xui_widget pDivider, const xui_event_t* pEvent, void* pUser)
{
	xui_widget pSplit;
	xui_split_layout_data_t* pData;
	int iDivider;

	pSplit = (xui_widget)pUser;
	pData = __xuiSplitLayoutGetData(pSplit);
	if ( (pData == NULL) || (pDivider == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iDivider = __xuiSplitLayoutDividerIndex(pData, pDivider);
	if ( iDivider < 0 ) {
		return XUI_OK;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_ENTER:
		pData->iHoverDivider = iDivider;
		__xuiSplitLayoutSyncAllDividerStates(pSplit, pData);
		return XUI_OK;
	case XUI_EVENT_POINTER_MOVE:
		return __xuiSplitLayoutDividerPointerMove(pDivider, pSplit, pData, iDivider, pEvent);
	case XUI_EVENT_POINTER_LEAVE:
		if ( pData->iActiveDivider < 0 ) {
			pData->iHoverDivider = -1;
			__xuiSplitLayoutSyncAllDividerStates(pSplit, pData);
		}
		return XUI_OK;
	case XUI_EVENT_POINTER_DOWN:
		return __xuiSplitLayoutDividerPointerDown(pDivider, pSplit, pData, iDivider, pEvent);
	case XUI_EVENT_POINTER_DOUBLE_CLICK:
		if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT ) {
			return (__xuiSplitLayoutEqualizeDivider(pSplit, pData, iDivider) == XUI_OK) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
		}
		break;
	case XUI_EVENT_POINTER_UP:
		return __xuiSplitLayoutDividerPointerUp(pDivider, pSplit, pData, iDivider, pEvent);
	case XUI_EVENT_POINTER_CLICK:
		if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( __xuiSplitLayoutPointerMatches(pData, pEvent) ) {
			__xuiSplitLayoutCancelActiveDrag(pSplit, pData, 0);
		}
		return XUI_OK;
	case XUI_EVENT_FOCUS:
		__xuiSplitLayoutSyncAllDividerStates(pSplit, pData);
		return xuiWidgetInvalidate(pDivider, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	case XUI_EVENT_BLUR:
		if ( pData->iActiveDivider == iDivider ) {
			__xuiSplitLayoutCancelActiveDrag(pSplit, pData, 1);
		}
		__xuiSplitLayoutSyncAllDividerStates(pSplit, pData);
		return xuiWidgetInvalidate(pDivider, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( !xuiWidgetGetEffectiveEnabled(pDivider) ||
		     !xuiWidgetGetEffectiveVisible(pDivider) ) {
			if ( pData->iActiveDivider >= 0 ) {
				__xuiSplitLayoutCancelActiveDrag(pSplit, pData, 1);
			}
			pData->iHoverDivider = -1;
		}
		__xuiSplitLayoutSyncAllDividerStates(pSplit, pData);
		return xuiWidgetInvalidate(pDivider, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	case XUI_EVENT_KEY_DOWN:
		if ( pEvent->iKey == XUI_KEY_ESCAPE ) {
			__xuiSplitLayoutCancelDrag(pDivider, pSplit);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( (pEvent->iKey == XUI_KEY_LEFT) || (pEvent->iKey == XUI_KEY_RIGHT) ||
		     (pEvent->iKey == XUI_KEY_UP) || (pEvent->iKey == XUI_KEY_DOWN) ) {
			xui_rect_t tDivider = xuiWidgetGetRect(pDivider);
			float fDelta = ((pEvent->iModifiers & XUI_MOD_SHIFT) != 0u) ?
				XUI_SPLIT_LAYOUT_LARGE_STEP : XUI_SPLIT_LAYOUT_SMALL_STEP;
			int bHorizontal = (pData->iOrientation == XUI_ORIENTATION_HORIZONTAL);
			if ( (bHorizontal && ((pEvent->iKey == XUI_KEY_UP) || (pEvent->iKey == XUI_KEY_LEFT))) ||
			     (!bHorizontal && ((pEvent->iKey == XUI_KEY_LEFT) || (pEvent->iKey == XUI_KEY_UP))) ) fDelta = -fDelta;
			return (__xuiSplitLayoutApplyDividerAxis(pSplit, pData, iDivider,
				__xuiSplitLayoutAxisStart(pData, tDivider) + fDelta, 1) == XUI_OK) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiSplitLayoutRootEvent(xui_widget pSplit, const xui_event_t* pEvent, void* pUser)
{
	xui_split_layout_data_t* pData = (xui_split_layout_data_t*)pUser;
	int iDivider = -1;
	int i;
	if ( pData == NULL || pEvent == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiSplitLayoutRefreshGeometry(pSplit, pData);
	if ( pData->iActiveDivider >= 0 ) {
		iDivider = pData->iActiveDivider;
	} else {
		for ( i = 0; i + 1 < pData->iPaneCount; ++i ) {
			if ( __xuiSplitLayoutPointerInside(pSplit, pData, i, pEvent) ) {
				iDivider = i;
				break;
			}
		}
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_MOVE:
		if ( iDivider >= 0 ) {
			return __xuiSplitLayoutDividerPointerMove(pData->arrDividers[iDivider].pWidget,
				pSplit, pData, iDivider, pEvent);
		}
		if ( pData->iHoverDivider >= 0 ) {
			pData->iHoverDivider = -1;
			__xuiSplitLayoutSyncAllDividerStates(pSplit, pData);
		}
		break;
	case XUI_EVENT_POINTER_DOWN:
		if ( iDivider >= 0 ) {
			return __xuiSplitLayoutDividerPointerDown(pData->arrDividers[iDivider].pWidget,
				pSplit, pData, iDivider, pEvent);
		}
		break;
	case XUI_EVENT_POINTER_DOUBLE_CLICK:
		if ( iDivider >= 0 && pEvent->iButton == XUI_POINTER_BUTTON_LEFT ) {
			return (__xuiSplitLayoutEqualizeDivider(pSplit, pData, iDivider) == XUI_OK) ?
				XUI_EVENT_DISPATCH_STOP : XUI_OK;
		}
		break;
	case XUI_EVENT_POINTER_UP:
		if ( iDivider >= 0 ) {
			return __xuiSplitLayoutDividerPointerUp(pData->arrDividers[iDivider].pWidget,
				pSplit, pData, iDivider, pEvent);
		}
		break;
	case XUI_EVENT_POINTER_LEAVE:
		if ( pData->iActiveDivider < 0 && pData->iHoverDivider >= 0 ) {
			pData->iHoverDivider = -1;
			__xuiSplitLayoutSyncAllDividerStates(pSplit, pData);
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiSplitLayoutQueryCursor(xui_widget pSplit, int iX, int iY, void* pUser)
{
	xui_split_layout_data_t* pData = (xui_split_layout_data_t*)pUser;
	xui_event_t tEvent;
	int i;

	if ( (pData == NULL) || !xuiWidgetGetEffectiveEnabled(pSplit) ) {
		return XUI_CURSOR_NOT_ALLOWED;
	}
	if ( pData->iActiveDivider >= 0 ) {
		return (pData->iOrientation == XUI_ORIENTATION_VERTICAL) ? XUI_CURSOR_RESIZE_EW : XUI_CURSOR_RESIZE_NS;
	}
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.fX = iX;
	tEvent.fY = iY;
	__xuiSplitLayoutRefreshGeometry(pSplit, pData);
	for ( i = 0; i + 1 < pData->iPaneCount; i++ ) {
		if ( __xuiSplitLayoutPointerInside(pSplit, pData, i, &tEvent) ) {
			return (pData->iOrientation == XUI_ORIENTATION_VERTICAL) ? XUI_CURSOR_RESIZE_EW : XUI_CURSOR_RESIZE_NS;
		}
	}
	return XUI_CURSOR_INHERIT;
}

static int __xuiSplitLayoutInitRootEvents(xui_widget pSplit, xui_split_layout_data_t* pData)
{
	int iRet = xuiWidgetSetEventHandler(pSplit, XUI_EVENT_POINTER_MOVE, __xuiSplitLayoutRootEvent, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pSplit, XUI_EVENT_POINTER_DOWN, __xuiSplitLayoutRootEvent, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pSplit, XUI_EVENT_POINTER_DOUBLE_CLICK, __xuiSplitLayoutRootEvent, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pSplit, XUI_EVENT_POINTER_UP, __xuiSplitLayoutRootEvent, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pSplit, XUI_EVENT_POINTER_LEAVE, __xuiSplitLayoutRootEvent, pData);
	return iRet;
}

static int __xuiSplitLayoutInitDividerEvents(xui_widget pDivider, xui_widget pSplit)
{
	int iRet;

	iRet = xuiWidgetSetCancelAction(pDivider, __xuiSplitLayoutCancelDrag, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_POINTER_ENTER, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_POINTER_LEAVE, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_POINTER_MOVE, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_POINTER_DOWN, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_POINTER_DOUBLE_CLICK, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_POINTER_UP, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_POINTER_CLICK, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_FOCUS, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_BLUR, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_KEY_DOWN, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_ENABLED_CHANGED, __xuiSplitLayoutDividerEvent, pSplit);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pDivider, XUI_EVENT_VISIBLE_CHANGED, __xuiSplitLayoutDividerEvent, pSplit);
	return iRet;
}

static void __xuiSplitLayoutDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_TABLE;
	pLayout->iWidthMode = XUI_SIZE_FIXED;
	pLayout->iHeightMode = XUI_SIZE_FIXED;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_CLIP;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fPreferredWidth = 360.0f;
	pLayout->fPreferredHeight = 220.0f;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiSplitLayoutInitDefaults(xui_split_layout_data_t* pData)
{
	int i;

	memset(pData, 0, sizeof(*pData));
	pData->iOrientation = XUI_ORIENTATION_VERTICAL;
	pData->iPaneCount = 0;
	pData->iHoverDivider = -1;
	pData->iActiveDivider = -1;
	pData->iActivePointerType = XUI_POINTER_TYPE_MOUSE;
	pData->fDividerSize = 3.0f;
	pData->fDividerVisualSize = 3.0f;
	pData->fDividerHitSize = 12.0f;
	pData->fResolvedDividerSize = pData->fDividerSize;
	pData->fResolvedDividerVisualSize = pData->fDividerVisualSize;
	pData->fResolvedDividerHitSize = pData->fDividerHitSize;
	pData->iDividerColor = XUI_COLOR_RGBA(149, 176, 206, 220);
	pData->iDividerHoverColor = XUI_COLOR_RGBA(93, 154, 220, 235);
	pData->iDividerActiveColor = XUI_COLOR_RGBA(46, 124, 214, 245);
	pData->iShadowColor = pData->iDividerActiveColor;
	for ( i = 0; i < XUI_SPLIT_LAYOUT_MAX_PANES; i++ ) {
		__xuiSplitLayoutDefaultPane(&pData->arrPanes[i]);
	}
}

static int __xuiSplitLayoutInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_split_layout_data_t* pData;
	const xui_split_layout_desc_t* pDesc;
	int iPaneCount;
	int iRet;

	(void)pUser;
	pData = (xui_split_layout_data_t*)pTypeData;
	pDesc = (const xui_split_layout_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiSplitLayoutDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiSplitLayoutInitDefaults(pData);
	if ( pDesc != NULL ) {
		if ( __xuiSplitLayoutOrientationValid(pDesc->iOrientation) ) {
			pData->iOrientation = pDesc->iOrientation;
		}
		if ( pDesc->fDividerSize > 0.0f ) pData->fDividerSize = pDesc->fDividerSize;
		if ( pDesc->fDividerVisualSize > 0.0f ) pData->fDividerVisualSize = pDesc->fDividerVisualSize;
		if ( pDesc->fDividerHitSize > 0.0f ) pData->fDividerHitSize = pDesc->fDividerHitSize;
		if ( __xuiSplitLayoutAlpha(pDesc->iDividerColor) != 0 ) pData->iDividerColor = pDesc->iDividerColor;
		if ( __xuiSplitLayoutAlpha(pDesc->iDividerHoverColor) != 0 ) pData->iDividerHoverColor = pDesc->iDividerHoverColor;
		if ( __xuiSplitLayoutAlpha(pDesc->iDividerActiveColor) != 0 ) pData->iDividerActiveColor = pDesc->iDividerActiveColor;
		if ( __xuiSplitLayoutAlpha(pDesc->iShadowColor) != 0 ) pData->iShadowColor = pDesc->iShadowColor;
	}
	iRet = xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_TABLE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = __xuiSplitLayoutInitRootEvents(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	iPaneCount = (pDesc != NULL && pDesc->iPaneCount > 0) ? pDesc->iPaneCount : 2;
	iRet = __xuiSplitLayoutSetPaneCountInternal(pWidget, pData, iPaneCount);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	return XUI_OK;
}

static void __xuiSplitLayoutDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_split_layout_data_t* pData;

	(void)pUser;
	pData = (xui_split_layout_data_t*)pTypeData;
	if ( pData != NULL ) __xuiSplitLayoutHideShadow(pWidget, pData);
}

static void __xuiSplitLayoutRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static int __xuiSplitLayoutPreparePaint(xui_widget pWidget)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	xui_context pContext = xuiWidgetGetContext(pWidget);
	uint32_t arrColors[4];
	int i;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiSplitLayoutResolveColors(pWidget, pData, &arrColors[0], &arrColors[1], &arrColors[2], &arrColors[3]);
	if ( pData->bPaintColorsReady && memcmp(arrColors, pData->arrPaintColors, sizeof(arrColors)) == 0 ) return XUI_OK;
	memcpy(pData->arrPaintColors, arrColors, sizeof(arrColors));
	pData->bPaintColorsReady = 1;
	for ( i = 0; i + 1 < pData->iPaneCount; ++i ) {
		(void)xuiWidgetInvalidate(pData->arrDividers[i].pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	/* Retain the drag's constrained geometry; a palette change only replaces ink. */
	if ( pContext->pDragAdornerOwner == pWidget && pContext->iDragAdornerPrimitiveCount == 1 &&
		pContext->arrDragAdornerPrimitives[0].iColor != arrColors[3] ) {
		return xuiInternalDragAdornerSetColor(pContext, pWidget, 0, arrColors[3]);
	}
	return XUI_OK;
}

static void __xuiSplitLayoutRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;
	pType->onPreparePaint = __xuiSplitLayoutPreparePaint;

	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiSplitLayoutRegisterStyleProperty(pContext, pType, "splitlayout.divider.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSplitLayoutRegisterStyleProperty(pContext, pType, "splitlayout.divider.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSplitLayoutRegisterStyleProperty(pContext, pType, "splitlayout.divider.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSplitLayoutRegisterStyleProperty(pContext, pType, "splitlayout.shadow.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiSplitLayoutRegisterStyleProperty(pContext, pType, "splitlayout.divider.size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiSplitLayoutRegisterStyleProperty(pContext, pType, "splitlayout.divider.visual_size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiSplitLayoutRegisterStyleProperty(pContext, pType, "splitlayout.divider.hit_size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
}

static int __xuiSplitLayoutBeginLayoutUpdate(xui_widget pWidget,
	xui_split_layout_data_t* pData)
{
	int iRet;

	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	__xuiSplitLayoutCancelActiveDrag(pWidget, pData, 1);
	return XUI_OK;
}

XUI_API xui_widget_type xuiSplitLayoutGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "splitlayout");
	if ( pType != NULL ) {
		__xuiSplitLayoutRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "splitlayout";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_split_layout_data_t);
	tDesc.onInit = __xuiSplitLayoutInit;
	tDesc.onDestroy = __xuiSplitLayoutDestroy;
	tDesc.onLayoutPrepare = __xuiSplitLayoutPrepare;
	tDesc.onContentMeasure = __xuiSplitLayoutContentMeasure;
	tDesc.onQueryCursor = __xuiSplitLayoutQueryCursor;
	__xuiSplitLayoutDefaultLayout(&tDesc.tLayout);
	__xuiSplitLayoutDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiSplitLayoutRegisterStyleProperties(pContext, pType);
	return pType;
}

XUI_API int xuiSplitLayoutCreate(xui_context pContext, xui_widget* ppWidget, const xui_split_layout_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( !xuiInternalContextIsValid(pContext) || (ppWidget == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppWidget = NULL;
	if ( !__xuiSplitLayoutDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiSplitLayoutGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiSplitLayoutSetChangeOwned(xui_widget pWidget, xui_split_layout_change_proc onChange, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_split_layout_data_t* pData;

	pData = __xuiSplitLayoutGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onChange, onChange != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiSplitLayoutSetChange(xui_widget pWidget, xui_split_layout_change_proc onChange, void* pUser)
{
	xui_split_layout_data_t* pData;

	pData = __xuiSplitLayoutGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onChange) )
		return xuiSplitLayoutSetChangeOwned(pWidget, onChange, pUser, NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiSplitLayoutSetOrientation(xui_widget pWidget, int iOrientation)
{
	xui_split_layout_data_t* pData;
	int iRet;

	pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || !__xuiSplitLayoutOrientationValid(iOrientation) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iOrientation == iOrientation ) return XUI_OK;
	iRet = __xuiSplitLayoutBeginLayoutUpdate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->iOrientation = iOrientation;
	return XUI_OK;
}

XUI_API int xuiSplitLayoutGetOrientation(xui_widget pWidget)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	return (pData != NULL) ? pData->iOrientation : XUI_ORIENTATION_VERTICAL;
}

XUI_API int xuiSplitLayoutSetPaneCount(xui_widget pWidget, int iPaneCount)
{
	xui_split_layout_data_t* pData;

	pData = __xuiSplitLayoutGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iPaneCount == iPaneCount ) return XUI_OK;
	return __xuiSplitLayoutSetPaneCountInternal(pWidget, pData, iPaneCount);
}

XUI_API int xuiSplitLayoutGetPaneCount(xui_widget pWidget)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	return (pData != NULL) ? pData->iPaneCount : 0;
}

XUI_API xui_widget xuiSplitLayoutGetPaneWidget(xui_widget pWidget, int iIndex)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ) return NULL;
	return pData->arrPanes[iIndex].pWidget;
}

XUI_API int xuiSplitLayoutAddPaneChild(xui_widget pWidget, int iPane, xui_widget pChild)
{
	xui_widget pPane;

	pPane = xuiSplitLayoutGetPaneWidget(pWidget, iPane);
	if ( (pPane == NULL) || (pChild == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiWidgetAddChild(pPane, pChild);
}

XUI_API int xuiSplitLayoutSetPaneWeight(xui_widget pWidget, int iIndex, float fWeight)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ||
	     !__xuiSplitLayoutPositiveFloatValid(fWeight) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrPanes[iIndex].fWeight == fWeight ) return XUI_OK;
	iRet = __xuiSplitLayoutBeginLayoutUpdate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->arrPanes[iIndex].fWeight = fWeight;
	return XUI_OK;
}

XUI_API float xuiSplitLayoutGetPaneWeight(xui_widget pWidget, int iIndex)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ) return 0.0f;
	return pData->arrPanes[iIndex].fWeight;
}

XUI_API int xuiSplitLayoutSetPaneMode(xui_widget pWidget, int iIndex, int iMode)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) || !__xuiSplitLayoutPaneModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrPanes[iIndex].iMode == iMode ) return XUI_OK;
	iRet = __xuiSplitLayoutBeginLayoutUpdate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->arrPanes[iIndex].iMode = iMode;
	return XUI_OK;
}

XUI_API int xuiSplitLayoutGetPaneMode(xui_widget pWidget, int iIndex)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ) return XUI_SPLIT_PANE_GROW;
	return pData->arrPanes[iIndex].iMode;
}

XUI_API int xuiSplitLayoutSetPaneFixedSize(xui_widget pWidget, int iIndex, float fSize)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ||
	     !__xuiSplitLayoutFloatValid(fSize) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrPanes[iIndex].fFixedSize == fSize ) return XUI_OK;
	iRet = __xuiSplitLayoutBeginLayoutUpdate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->arrPanes[iIndex].fFixedSize = fSize;
	return XUI_OK;
}

XUI_API float xuiSplitLayoutGetPaneFixedSize(xui_widget pWidget, int iIndex)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ) return 0.0f;
	return pData->arrPanes[iIndex].fFixedSize;
}

XUI_API int xuiSplitLayoutSetPaneMinSize(xui_widget pWidget, int iIndex, float fSize)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ||
	     !__xuiSplitLayoutFloatValid(fSize) ||
	     (pData->arrPanes[iIndex].fMaxSize > 0.0f && fSize > pData->arrPanes[iIndex].fMaxSize) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->arrPanes[iIndex].fMinSize == fSize ) return XUI_OK;
	iRet = __xuiSplitLayoutBeginLayoutUpdate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->arrPanes[iIndex].fMinSize = fSize;
	return XUI_OK;
}

XUI_API float xuiSplitLayoutGetPaneMinSize(xui_widget pWidget, int iIndex)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ) return 0.0f;
	return pData->arrPanes[iIndex].fMinSize;
}

XUI_API int xuiSplitLayoutSetPaneMaxSize(xui_widget pWidget, int iIndex, float fSize)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ||
	     !__xuiSplitLayoutFloatValid(fSize) ||
	     (fSize > 0.0f && fSize < pData->arrPanes[iIndex].fMinSize) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->arrPanes[iIndex].fMaxSize == fSize ) return XUI_OK;
	iRet = __xuiSplitLayoutBeginLayoutUpdate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->arrPanes[iIndex].fMaxSize = fSize;
	return XUI_OK;
}

XUI_API float xuiSplitLayoutGetPaneMaxSize(xui_widget pWidget, int iIndex)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ) return 0.0f;
	return pData->arrPanes[iIndex].fMaxSize;
}

XUI_API float xuiSplitLayoutGetPaneSize(xui_widget pWidget, int iIndex)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount) ) return 0.0f;
	__xuiSplitLayoutRefreshGeometry(pWidget, pData);
	return pData->arrPanes[iIndex].fResolvedSize;
}

XUI_API int xuiSplitLayoutSetDividerMetrics(xui_widget pWidget, float fLayoutSize, float fVisualSize, float fHitSize)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	float fNewLayout;
	float fNewVisual;
	float fNewHit;
	int iRet;
	if ( (pData == NULL) || !__xuiSplitLayoutFloatValid(fLayoutSize) ||
	     !__xuiSplitLayoutFloatValid(fVisualSize) || !__xuiSplitLayoutFloatValid(fHitSize) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fNewLayout = (fLayoutSize > 0.0f) ? fLayoutSize : 3.0f;
	fNewVisual = (fVisualSize > 0.0f) ? fVisualSize : 3.0f;
	fNewHit = (fHitSize > 0.0f) ? fHitSize : 12.0f;
	if ( pData->fDividerSize == fNewLayout && pData->fDividerVisualSize == fNewVisual &&
	     pData->fDividerHitSize == fNewHit ) return XUI_OK;
	iRet = __xuiSplitLayoutBeginLayoutUpdate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->fDividerSize = fNewLayout;
	pData->fDividerVisualSize = fNewVisual;
	pData->fDividerHitSize = fNewHit;
	return XUI_OK;
}

XUI_API int xuiSplitLayoutGetDividerMetrics(xui_widget pWidget, float* pLayoutSize, float* pVisualSize, float* pHitSize)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pLayoutSize != NULL ) *pLayoutSize = pData->fDividerSize;
	if ( pVisualSize != NULL ) *pVisualSize = pData->fDividerVisualSize;
	if ( pHitSize != NULL ) *pHitSize = pData->fDividerHitSize;
	return XUI_OK;
}

XUI_API int xuiSplitLayoutSetDividerSize(xui_widget pWidget, float fSize)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	float fNewSize;
	int iRet;
	if ( (pData == NULL) || !__xuiSplitLayoutFloatValid(fSize) ) return XUI_ERROR_INVALID_ARGUMENT;
	fNewSize = (fSize > 0.0f) ? fSize : 3.0f;
	if ( pData->fDividerSize == fNewSize ) return XUI_OK;
	iRet = __xuiSplitLayoutBeginLayoutUpdate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->fDividerSize = fNewSize;
	return XUI_OK;
}

XUI_API int xuiSplitLayoutSetDividerVisualSize(xui_widget pWidget, float fSize)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	float fNewSize;
	int iRet;
	if ( (pData == NULL) || !__xuiSplitLayoutFloatValid(fSize) ) return XUI_ERROR_INVALID_ARGUMENT;
	fNewSize = (fSize > 0.0f) ? fSize : 3.0f;
	if ( pData->fDividerVisualSize == fNewSize ) return XUI_OK;
	iRet = __xuiSplitLayoutBeginLayoutUpdate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->fDividerVisualSize = fNewSize;
	return XUI_OK;
}

XUI_API int xuiSplitLayoutSetDividerHitSize(xui_widget pWidget, float fSize)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	float fNewSize;
	int iRet;
	if ( (pData == NULL) || !__xuiSplitLayoutFloatValid(fSize) ) return XUI_ERROR_INVALID_ARGUMENT;
	fNewSize = (fSize > 0.0f) ? fSize : 12.0f;
	if ( pData->fDividerHitSize == fNewSize ) return XUI_OK;
	iRet = __xuiSplitLayoutBeginLayoutUpdate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->fDividerHitSize = fNewSize;
	return XUI_OK;
}

XUI_API int xuiSplitLayoutSetColors(xui_widget pWidget, uint32_t iDivider, uint32_t iHover, uint32_t iActive, uint32_t iShadow)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iDividerColor == iDivider && pData->iDividerHoverColor == iHover &&
	     pData->iDividerActiveColor == iActive && pData->iShadowColor == iShadow ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iDividerColor = iDivider;
	pData->iDividerHoverColor = iHover;
	pData->iDividerActiveColor = iActive;
	pData->iShadowColor = iShadow;
	return XUI_OK;
}

XUI_API int xuiSplitLayoutGetColors(xui_widget pWidget, uint32_t* pDivider, uint32_t* pHover, uint32_t* pActive, uint32_t* pShadow)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pDivider != NULL ) *pDivider = pData->iDividerColor;
	if ( pHover != NULL ) *pHover = pData->iDividerHoverColor;
	if ( pActive != NULL ) *pActive = pData->iDividerActiveColor;
	if ( pShadow != NULL ) *pShadow = pData->iShadowColor;
	return XUI_OK;
}

XUI_API xui_rect_t xuiSplitLayoutGetPaneRect(xui_widget pWidget, int iIndex)
{
	xui_widget pPane = xuiSplitLayoutGetPaneWidget(pWidget, iIndex);
	return (pPane != NULL) ? xuiWidgetGetRect(pPane) : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API xui_rect_t xuiSplitLayoutGetDividerLayoutRect(xui_widget pWidget, int iIndex)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount - 1) ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	__xuiSplitLayoutRefreshGeometry(pWidget, pData);
	return pData->arrDividers[iIndex].tLayoutRect;
}

XUI_API xui_rect_t xuiSplitLayoutGetDividerVisualRect(xui_widget pWidget, int iIndex)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount - 1) ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	__xuiSplitLayoutRefreshGeometry(pWidget, pData);
	return pData->arrDividers[iIndex].tVisualRect;
}

XUI_API xui_rect_t xuiSplitLayoutGetDividerHitRect(xui_widget pWidget, int iIndex)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iPaneCount - 1) ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	__xuiSplitLayoutRefreshGeometry(pWidget, pData);
	return pData->arrDividers[iIndex].tHitRect;
}

XUI_API xui_rect_t xuiSplitLayoutGetShadowRect(xui_widget pWidget)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	if ( pData == NULL ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	return pData->tShadowRect;
}

XUI_API int xuiSplitLayoutGetHoverDivider(xui_widget pWidget)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	return (pData != NULL) ? pData->iHoverDivider : -1;
}

XUI_API int xuiSplitLayoutGetActiveDivider(xui_widget pWidget)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	return (pData != NULL) ? pData->iActiveDivider : -1;
}

XUI_API int xuiSplitLayoutGetChangeCount(xui_widget pWidget)
{
	xui_split_layout_data_t* pData = __xuiSplitLayoutGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
