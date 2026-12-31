#include "xui_config.h"
#if XUI_ENABLE_PAGE
#include "xui_leaf.h"
#include "xui_pointer_press_internal.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_PAGE_ITEM_CAPACITY 32
#define XUI_PAGE_MAX_ITEM_WIDTH (XUI_LAYOUT_UNBOUNDED / (float)XUI_PAGE_ITEM_CAPACITY)
#define XUI_PAGE_ACCESSIBLE_ROOT_ID 1u
#define XUI_PAGE_ACCESSIBLE_PAGE_BASE 0x100000000ull
#define XUI_PAGE_ACCESSIBLE_ITEM_BASE 0x200000000ull
#define XUI_PAGE_ACCESSIBLE_ELLIPSIS_BASE 0x300000000ull

typedef struct xui_page_item_t {
	xui_rect_t tRect;
	int iType;
	int iPage;
	int bEnabled;
	char sText[16];
} xui_page_item_t;

typedef struct xui_page_labels_t {
	char sFirst[16], sLast[16], sPrev[16], sNext[16];
} xui_page_labels_t;

typedef struct xui_page_metrics_t {
	float fItemHeight, fPageWidth, fTextWidth, fNavWidth, fEllipsisWidth;
} xui_page_metrics_t;

typedef struct xui_page_style_t {
	xui_font pFont;
	uint32_t iBackgroundColor;
	uint32_t iBorderColor;
	uint32_t iTextColor;
	uint32_t iHoverColor;
	uint32_t iActiveColor;
	uint32_t iCurrentColor;
	uint32_t iCurrentTextColor;
	uint32_t iDisabledTextColor;
	uint32_t iFocusColor;
} xui_page_style_t;

typedef struct xui_page_data_t {
	xui_page_change_proc onChange;
	void* pChangeUser;
	xui_font pFont;
	xui_page_item_t arrItems[XUI_PAGE_ITEM_CAPACITY];
	int iItemCount;
	int iPageCount;
	int iCurrentPage;
	int iWindowSize;
	int iHover;
	int iActive;
	int iPressedType;
	int iPressedPage;
	int iChangeCount;
	uint32_t iPressRevision;
	xui_pointer_owner_t tPointerOwner;
	char sAccessibleValue[64];
	xui_page_labels_t tLabels;
	xui_page_metrics_t tMetrics;
	xui_rect_t tContent;
	uint32_t iItemStyleVersion;
	int iMeasuredWidth;
	float fMeasuredHeight;
	uint32_t iBackgroundColor;
	uint32_t iBorderColor;
	uint32_t iTextColor;
	uint32_t iHoverColor;
	uint32_t iActiveColor;
	uint32_t iCurrentColor;
	uint32_t iCurrentTextColor;
	uint32_t iDisabledTextColor;
	uint32_t iFocusColor;
} xui_page_data_t;

/* The full native operation keeps widget/item storage alive after the thunk. */
static void __xuiPageInvokeOwnedChange(xui_widget widget,xui_page_data_t* data,xui_page_change_proc callback,void* user,int oldPage,int page)
{
    xui_callback_snapshot_t snapshot={0};
    if(widget->pEventOwners && widget->pEventOwners->pBindings &&
       xuiInternalCallbackSnapshotBeginReported(widget,&data->onChange,&user,&snapshot)!=XUI_OK)return;
    callback(widget,oldPage,page,user);
    (void)xuiInternalCallbackSnapshotEnd(&snapshot,XUI_OK);
}


static int __xuiPageMetricValid(float fValue, float fMax)
{
	return isfinite(fValue) && (fValue >= 0.0f) && (fValue <= fMax);
}

static int __xuiPageDescValid(const xui_page_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	return __xuiPageMetricValid(pDesc->fItemHeight, XUI_LAYOUT_UNBOUNDED) &&
	       __xuiPageMetricValid(pDesc->fPageWidth, XUI_PAGE_MAX_ITEM_WIDTH) &&
	       __xuiPageMetricValid(pDesc->fTextWidth, XUI_PAGE_MAX_ITEM_WIDTH) &&
	       __xuiPageMetricValid(pDesc->fNavWidth, XUI_PAGE_MAX_ITEM_WIDTH) &&
	       __xuiPageMetricValid(pDesc->fEllipsisWidth, XUI_PAGE_MAX_ITEM_WIDTH);
}

static int __xuiPageClampInt(int iValue, int iMin, int iMax)
{
	if ( iValue < iMin ) return iMin;
	if ( iValue > iMax ) return iMax;
	return iValue;
}

static int __xuiPageNormalizeWindowSize(int iWindowSize)
{
	/* Keep the window odd and reserve four navigation buttons and two ellipses. */
	int iMax = (XUI_PAGE_ITEM_CAPACITY - 7) | 1;
	return __xuiPageClampInt(iWindowSize, 1, iMax) | 1;
}

static int __xuiPageClampPage(const xui_page_data_t* pData, int iPage)
{
	int iPageCount;

	iPageCount = (pData != NULL && pData->iPageCount > 0) ? pData->iPageCount : 1;
	return __xuiPageClampInt(iPage, 1, iPageCount);
}

static int __xuiPagePreviousPage(const xui_page_data_t* pData)
{
	if ( (pData == NULL) || (pData->iCurrentPage <= 1) ) return 1;
	return pData->iCurrentPage - 1;
}

static int __xuiPageNextPage(const xui_page_data_t* pData)
{
	if ( pData == NULL ) return 1;
	if ( pData->iCurrentPage >= pData->iPageCount ) return pData->iPageCount;
	return pData->iCurrentPage + 1;
}

static void __xuiPageClearPressed(xui_page_data_t* pData)
{
	if ( pData == NULL ) return;
	pData->iPressRevision++;
	pData->iActive = -1;
	pData->iPressedType = 0;
	pData->iPressedPage = 0;
}

static int __xuiPagePressedMatches(const xui_page_data_t* pData, int iIndex)
{
	const xui_page_item_t* pItem;

	if ( (pData == NULL) || !pData->tPointerOwner.bActive ||
	     (iIndex < 0) || (iIndex >= pData->iItemCount) ) return 0;
	pItem = &pData->arrItems[iIndex];
	return (pData->iPressedType == pItem->iType) &&
		(pData->iPressedPage == pItem->iPage);
}

static int __xuiPageColorAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static xui_page_labels_t __xuiPageLabels(const char* sFirst, const char* sLast,
	const char* sPrev, const char* sNext)
{
	xui_page_labels_t t = {0};
	xuiInternalUtf8CopyGraphemes(t.sFirst, sizeof(t.sFirst), sFirst ? sFirst : "First");
	xuiInternalUtf8CopyGraphemes(t.sLast, sizeof(t.sLast), sLast ? sLast : "Last");
	xuiInternalUtf8CopyGraphemes(t.sPrev, sizeof(t.sPrev), sPrev ? sPrev : "<");
	xuiInternalUtf8CopyGraphemes(t.sNext, sizeof(t.sNext), sNext ? sNext : ">");
	return t;
}

static void __xuiPageDefaultMetrics(xui_page_metrics_t* pMetrics)
{
	if ( pMetrics->fItemHeight <= 0 ) pMetrics->fItemHeight = 28;
	if ( pMetrics->fPageWidth <= 0 ) pMetrics->fPageWidth = 38;
	if ( pMetrics->fTextWidth <= 0 ) pMetrics->fTextWidth = 56;
	if ( pMetrics->fNavWidth <= 0 ) pMetrics->fNavWidth = 46;
	if ( pMetrics->fEllipsisWidth <= 0 ) pMetrics->fEllipsisWidth = 32;
}

static XUI_NOINLINE xui_page_data_t* __xuiPageGetData(xui_widget pWidget)
{
	return xuiInternalWidgetDataAs(pWidget, "page");
}

static int __xuiPageWidgetAlive(xui_widget pWidget, xui_page_data_t* pData)
{
	xui_context pContext;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext) &&
		__xuiPageGetData(pWidget) == pData;
}

static int __xuiPageStyleFloat(xui_widget pWidget, const char* sName,
	float fMax, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) &&
	     __xuiPageMetricValid(tProperty.tValue.fFloat, fMax) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static void __xuiPageResolve(xui_widget pWidget, const xui_page_data_t* pData, xui_page_style_t* pResolved)
{
	memset(pResolved, 0, sizeof(*pResolved));
	pResolved->pFont = xuiLeafFont(pWidget, pData->pFont);
	pResolved->iBackgroundColor = pData->iBackgroundColor;
	pResolved->iBorderColor = pData->iBorderColor;
	pResolved->iTextColor = pData->iTextColor;
	pResolved->iHoverColor = pData->iHoverColor;
	pResolved->iActiveColor = pData->iActiveColor;
	pResolved->iCurrentColor = pData->iCurrentColor;
	pResolved->iCurrentTextColor = pData->iCurrentTextColor;
	pResolved->iDisabledTextColor = pData->iDisabledTextColor;
	pResolved->iFocusColor = pData->iFocusColor;
	if ( !pWidget->iResolvedStyleCount ) return;
	(void)xuiInternalStyleColor(pWidget, "page.background.color", &pResolved->iBackgroundColor);
	(void)xuiInternalStyleColor(pWidget, "page.border.color", &pResolved->iBorderColor);
	(void)xuiInternalStyleColor(pWidget, "page.text.color", &pResolved->iTextColor);
	(void)xuiInternalStyleColor(pWidget, "page.hover.color", &pResolved->iHoverColor);
	(void)xuiInternalStyleColor(pWidget, "page.active.color", &pResolved->iActiveColor);
	(void)xuiInternalStyleColor(pWidget, "page.current.color", &pResolved->iCurrentColor);
	(void)xuiInternalStyleColor(pWidget, "page.current_text.color", &pResolved->iCurrentTextColor);
	(void)xuiInternalStyleColor(pWidget, "page.disabled_text.color", &pResolved->iDisabledTextColor);
	(void)xuiInternalStyleColor(pWidget, "page.focus.color", &pResolved->iFocusColor);
}

static uint32_t __xuiPageBaseState(xui_widget pWidget, const xui_page_data_t* pData)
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
	if ( (pData != NULL) && (pData->iActive >= 0) ) {
		iState |= XUI_WIDGET_STATE_ACTIVE;
	}
	return iState;
}

static uint32_t __xuiPageStateId(xui_widget pWidget, const xui_page_data_t* pData)
{
	uint32_t iState;

	iState = __xuiPageBaseState(pWidget, pData);
	if ( (iState & XUI_WIDGET_STATE_DISABLED) != 0 ) return XUI_WIDGET_STATE_DISABLED;
	if ( (iState & XUI_WIDGET_STATE_ACTIVE) != 0 ) return XUI_WIDGET_STATE_ACTIVE;
	if ( (iState & XUI_WIDGET_STATE_HOVER) != 0 ) return XUI_WIDGET_STATE_HOVER;
	if ( (iState & XUI_WIDGET_STATE_FOCUS) != 0 ) return XUI_WIDGET_STATE_FOCUS;
	return 0;
}

static int __xuiPageSyncState(xui_widget pWidget, xui_page_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiWidgetSetStateId(pWidget, __xuiPageStateId(pWidget, pData));
}

static int __xuiPageRectContains(xui_rect_t tRect, float fX, float fY)
{
	return (tRect.fW > 0.0f) &&
	       (tRect.fH > 0.0f) &&
	       (fX >= tRect.fX) &&
	       (fY >= tRect.fY) &&
	       (fX < (tRect.fX + tRect.fW)) &&
	       (fY < (tRect.fY + tRect.fH));
}

static xui_rect_t __xuiPageContentClip(xui_widget pWidget, xui_rect_t tWorld, xui_rect_t tClip)
{
	xui_rect_t tContent = xuiWidgetGetContentRect(pWidget);
	tContent.fX += tWorld.fX;
	tContent.fY += tWorld.fY;
	return xuiInternalRectIntersect(tContent, tClip);
}

static void __xuiPageAddItem(xui_page_data_t* pData, double* pWidth, float fWidth,
	int iType, int iPage, const char* sText, int bEnabled)
{
	/* Adjacent cells share a snapped edge, including fractional style widths. */
	int iLeft = pData->iMeasuredWidth;
	*pWidth += fWidth < 1.0f ? 1.0 : fWidth;
	pData->iMeasuredWidth = (int)(*pWidth + 0.5);
	xui_page_item_t* pItem = &pData->arrItems[pData->iItemCount++];
	pItem->tRect = (xui_rect_t){pData->tContent.fX + iLeft, pData->tContent.fY,
		pData->iMeasuredWidth - iLeft, pData->tContent.fH > 0 ? pData->tContent.fH :
		xuiInternalSnapSize(pData->fMeasuredHeight)};
	pItem->iType = iType;
	pItem->iPage = iPage;
	pItem->bEnabled = bEnabled;
	/* Navigation labels were already truncated on grapheme boundaries at input. */
	if ( sText ) memcpy(pItem->sText, sText, strlen(sText) + 1);
	else (void)snprintf(pItem->sText, sizeof(pItem->sText), "%d", iPage);
}

static void __xuiPageRefreshItems(xui_widget pWidget, xui_page_data_t* pData)
{
	xui_rect_t tContent = xuiWidgetGetContentRect(pWidget);
	if ( pData->iItemCount && pData->iItemStyleVersion == pWidget->iStyleVersion &&
	     pData->tContent.fX == tContent.fX && pData->tContent.fY == tContent.fY &&
	     pData->tContent.fH == tContent.fH ) return;

	xui_page_metrics_t m = pData->tMetrics;
	if ( pWidget->iResolvedStyleCount ) {
		__xuiPageStyleFloat(pWidget, "page.item.height", XUI_LAYOUT_UNBOUNDED, &m.fItemHeight);
		__xuiPageStyleFloat(pWidget, "page.width.page", XUI_PAGE_MAX_ITEM_WIDTH, &m.fPageWidth);
		__xuiPageStyleFloat(pWidget, "page.width.text", XUI_PAGE_MAX_ITEM_WIDTH, &m.fTextWidth);
		__xuiPageStyleFloat(pWidget, "page.width.nav", XUI_PAGE_MAX_ITEM_WIDTH, &m.fNavWidth);
		__xuiPageStyleFloat(pWidget, "page.width.ellipsis", XUI_PAGE_MAX_ITEM_WIDTH, &m.fEllipsisWidth);
		__xuiPageDefaultMetrics(&m);
	}
	pData->tContent = tContent;
	pData->fMeasuredHeight = m.fItemHeight;
	pData->iMeasuredWidth = 0;
	pData->iItemCount = 0;
	pData->iItemStyleVersion = pWidget->iStyleVersion;
	int iCount = pData->iPageCount;
	int iCurrent = pData->iCurrentPage;
	int iWindow = pData->iWindowSize < iCount ? pData->iWindowSize : iCount;
	int iStart = __xuiPageClampInt(iCurrent - iWindow / 2, 1, iCount - iWindow + 1);
	int iEnd = iStart + (iWindow - 1);
	double fWidth = 0;
	/* The normalized window leaves room for four buttons and two ellipses. */
	__xuiPageAddItem(pData, &fWidth, m.fNavWidth, XUI_PAGE_ITEM_PREV,
		__xuiPagePreviousPage(pData), pData->tLabels.sPrev, iCurrent > 1);
	__xuiPageAddItem(pData, &fWidth, m.fTextWidth, XUI_PAGE_ITEM_FIRST, 1, pData->tLabels.sFirst, iCurrent > 1);
	if ( iStart > 1 ) __xuiPageAddItem(pData, &fWidth, m.fEllipsisWidth, XUI_PAGE_ITEM_ELLIPSIS, 0, "...", 0);
	for ( int i = 0; i < iWindow; ++i ) {
		__xuiPageAddItem(pData, &fWidth, m.fPageWidth, XUI_PAGE_ITEM_PAGE, iStart + i, NULL, iStart + i != iCurrent);
	}
	if ( iEnd < iCount ) __xuiPageAddItem(pData, &fWidth, m.fEllipsisWidth, XUI_PAGE_ITEM_ELLIPSIS, 0, "...", 0);
	__xuiPageAddItem(pData, &fWidth, m.fTextWidth, XUI_PAGE_ITEM_LAST, iCount, pData->tLabels.sLast, iCurrent < iCount);
	__xuiPageAddItem(pData, &fWidth, m.fNavWidth, XUI_PAGE_ITEM_NEXT,
		__xuiPageNextPage(pData), pData->tLabels.sNext, iCurrent < iCount);
}

static int __xuiPageHitTest(xui_widget pWidget, xui_page_data_t* pData, float fLocalX, float fLocalY)
{
	__xuiPageRefreshItems(pWidget, pData);
	for ( int i = 0; i < pData->iItemCount; i++ ) {
		if ( __xuiPageRectContains(pData->arrItems[i].tRect, fLocalX, fLocalY) ) return i;
	}
	return -1;
}

static int __xuiPageReleaseCapture(xui_widget pWidget, xui_page_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiPageClearPressed(pData);
	return xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget), pWidget, &pData->tPointerOwner);
}

static int __xuiPageClearInteraction(xui_widget pWidget,
	xui_page_data_t* pData, int bClearHover)
{
	int bChanged;
	int iRet;
	int iCleanupRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	bChanged = pData->iActive >= 0 || pData->iPressedType != 0 ||
		pData->tPointerOwner.bActive || (bClearHover && pData->iHover >= 0);
	if ( bClearHover ) pData->iHover = -1;
	iRet = __xuiPageReleaseCapture(pWidget, pData);
	if ( !__xuiPageWidgetAlive(pWidget, pData) ) return iRet;
	if ( !bChanged ) return iRet;
	iCleanupRet = __xuiPageSyncState(pWidget, pData);
	if ( iCleanupRet == XUI_OK ) iCleanupRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	return (iRet == XUI_OK) ? iCleanupRet : iRet;
}

static int __xuiPageSetCurrentInternal(xui_widget pWidget, xui_page_data_t* pData, int iPage, int bNotify)
{
	int iOldPage;
	int iOldHover;
	int iRet;
	xui_page_change_proc onChange;
	void* pChangeUser;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iOldPage = pData->iCurrentPage;
	iPage = __xuiPageClampPage(pData, iPage);
	if ( iPage == iOldPage ) {
		return XUI_OK;
	}
	iRet = __xuiPageReleaseCapture(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiPageWidgetAlive(pWidget, pData) ) return iRet;
	iOldHover = pData->iHover;
	pData->iCurrentPage = iPage;
	pData->iHover = -1;
	pData->iItemCount = 0;
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iCurrentPage = iOldPage;
		pData->iHover = iOldHover;
		return iRet;
	}
	if ( pData->iChangeCount < INT_MAX ) pData->iChangeCount++;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	onChange = pData->onChange;
	pChangeUser = pData->pChangeUser;
	if ( bNotify && (onChange != NULL) ) __xuiPageInvokeOwnedChange(pWidget,pData,onChange,pChangeUser,iOldPage,iPage);
	return XUI_OK;
}

static uint32_t __xuiPageItemBackground(const xui_page_data_t* pData,
	const xui_page_style_t* pStyle, int iIndex, uint32_t iStateId)
{
	const xui_page_item_t* pItem;

	if ( (pData == NULL) || (pStyle == NULL) ) return 0;
	if ( (iStateId & XUI_WIDGET_STATE_DISABLED) != 0 ) return pStyle->iBackgroundColor;
	if ( (iIndex < 0) || (iIndex >= pData->iItemCount) ) return pStyle->iBackgroundColor;
	pItem = &pData->arrItems[iIndex];
	if ( (pItem->iType == XUI_PAGE_ITEM_PAGE) && (pItem->iPage == pData->iCurrentPage) ) return pStyle->iCurrentColor;
	if ( (pItem->bEnabled != 0) && (iIndex == pData->iActive) ) return pStyle->iActiveColor;
	if ( (pItem->bEnabled != 0) && (iIndex == pData->iHover) ) return pStyle->iHoverColor;
	return pStyle->iBackgroundColor;
}

static uint32_t __xuiPageItemTextColor(const xui_page_data_t* pData,
	const xui_page_style_t* pStyle, int iIndex, uint32_t iStateId)
{
	const xui_page_item_t* pItem;

	if ( (pData == NULL) || (pStyle == NULL) ) return 0;
	if ( (iStateId & XUI_WIDGET_STATE_DISABLED) != 0 ) return pStyle->iDisabledTextColor;
	if ( (iIndex < 0) || (iIndex >= pData->iItemCount) ) return pStyle->iTextColor;
	pItem = &pData->arrItems[iIndex];
	if ( (pItem->iType == XUI_PAGE_ITEM_PAGE) && (pItem->iPage == pData->iCurrentPage) ) return pStyle->iCurrentTextColor;
	return pItem->bEnabled ? pStyle->iTextColor : pStyle->iDisabledTextColor;
}

static int __xuiPagePointerInside(xui_widget pWidget, const xui_event_t* pEvent, float* pLocalX, float* pLocalY)
{
	xui_rect_t tWorld;
	xui_rect_t tClip;

	if ( (pWidget == NULL) || (pEvent == NULL) ) return 0;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tClip = __xuiPageContentClip(pWidget, tWorld, xuiInternalWidgetVisibleWorldRect(pWidget, tWorld));
	*pLocalX = pEvent->fX - tWorld.fX;
	*pLocalY = pEvent->fY - tWorld.fY;
	return __xuiPageRectContains(tClip, pEvent->fX, pEvent->fY);
}

static int __xuiPageCancelCapture(xui_widget pWidget, xui_page_data_t* pData);

static int __xuiPagePointerMove(xui_widget pWidget, xui_page_data_t* pData, const xui_event_t* pEvent)
{
	float fLocalX;
	float fLocalY;
	int bInside;
	int iHit;
	int iHover;
	int iActive;
	int iRet;

	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		return __xuiPageClearInteraction(pWidget, pData, 1);
	}

	if ( pData->tPointerOwner.bActive &&
	     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
		return XUI_OK;
	}
	if ( pData->tPointerOwner.bActive &&
	     (pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) == 0u ) {
		return __xuiPageCancelCapture(pWidget, pData);
	}

	bInside = __xuiPagePointerInside(pWidget, pEvent, &fLocalX, &fLocalY);
	iHit = bInside ? __xuiPageHitTest(pWidget, pData, fLocalX, fLocalY) : -1;
	iHover = (iHit >= 0 && pData->arrItems[iHit].bEnabled) ? iHit : -1;
	iActive = __xuiPagePressedMatches(pData, iHit) &&
		pData->arrItems[iHit].bEnabled ? iHit : -1;
	if ( pData->iHover == iHover && pData->iActive == iActive ) return XUI_OK;
	pData->iHover = iHover;
	pData->iActive = iActive;
	iRet = __xuiPageSyncState(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiPagePointerDown(xui_widget pWidget, xui_page_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	float fLocalX;
	float fLocalY;
	int iHit;
	int iRet;

	if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) return XUI_OK;
	if ( pData->tPointerOwner.bActive ) {
		return xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ?
			XUI_EVENT_DISPATCH_STOP : XUI_OK;
	}
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) ||
	     !__xuiPagePointerInside(pWidget, pEvent, &fLocalX, &fLocalY) ) return XUI_OK;
	iHit = __xuiPageHitTest(pWidget, pData, fLocalX, fLocalY);
	if ( (iHit < 0) || (pData->arrItems[iHit].bEnabled == 0) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	iRet = xuiSetFocusWidget(pContext, pWidget);
	if ( iRet != XUI_OK || !__xuiPageWidgetAlive(pWidget, pData) ) return iRet;
	iRet = xuiInternalPointerOwnerBegin(pContext, pWidget, pEvent,
		&pData->tPointerOwner);
	if ( iRet != XUI_OK || !__xuiPageWidgetAlive(pWidget, pData) ) return iRet;
	pData->iPressRevision++;
	pData->iPressedType = pData->arrItems[iHit].iType;
	pData->iPressedPage = pData->arrItems[iHit].iPage;
	pData->iActive = iHit;
	pData->iHover = iHit;
	iRet = __xuiPageSyncState(pWidget, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		int iOriginal = iRet;
		(void)__xuiPageReleaseCapture(pWidget, pData);
		return iOriginal;
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiPagePointerUp(xui_widget pWidget, xui_page_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	float fLocalX;
	float fLocalY;
	int iHit = -1;
	int iPressedType;
	int iPressedPage;
	int bActivate = 0;
	int iReleaseRet;
	int iRet;
	uint32_t iRevision;

	if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) return XUI_OK;
	if ( !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	/* A queued up can run before the capture-loss event, but after the transfer. */
	if ( xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) != pWidget ) {
		iRet = __xuiPageClearInteraction(pWidget, pData, 1);
		return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	iPressedType = pData->iPressedType;
	iPressedPage = pData->iPressedPage;
	/* Release can synchronously dispatch drag-leave handlers. Keep no item index across it. */
	__xuiPageClearPressed(pData);
	iRevision = pData->iPressRevision;
	pData->iHover = -1;
	iReleaseRet = xuiInternalPointerOwnerEnd(pContext, pWidget, pEvent, &pData->tPointerOwner);
	if ( !__xuiPageWidgetAlive(pWidget, pData) ) return iReleaseRet;
	if ( iReleaseRet == XUI_OK && pData->iPressRevision == iRevision &&
	     xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) == NULL &&
	     xuiWidgetGetEffectiveEnabled(pWidget) && xuiWidgetGetEffectiveVisible(pWidget) &&
	     __xuiPagePointerInside(pWidget, pEvent, &fLocalX, &fLocalY) ) {
		iHit = __xuiPageHitTest(pWidget, pData, fLocalX, fLocalY);
		if ( iHit >= 0 && pData->arrItems[iHit].bEnabled ) {
			pData->iHover = iHit;
			bActivate = pData->arrItems[iHit].iType == iPressedType &&
				pData->arrItems[iHit].iPage == iPressedPage;
		}
	}
	iRet = __xuiPageSyncState(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( iReleaseRet != XUI_OK ) {
		(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		return iReleaseRet;
	}
	if ( bActivate && pData->iPressRevision == iRevision ) {
		iRet = __xuiPageSetCurrentInternal(pWidget, pData, iPressedPage, 1);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	return (iPressedType != 0) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
}

static int __xuiPageCancelCapture(xui_widget pWidget, xui_page_data_t* pData)
{
	return __xuiPageClearInteraction(pWidget, pData, 0);
}

static void __xuiPageCancelAction(xui_widget pWidget, void* pUser)
{
	(void)pUser;
	(void)__xuiPageCancelCapture(pWidget, __xuiPageGetData(pWidget));
}

static int __xuiPageKeyDown(xui_widget pWidget, xui_page_data_t* pData, const xui_event_t* pEvent)
{
	int iRet;

	if ( !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) ) return XUI_OK;
	if ( (pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT)) != 0u ) return XUI_OK;
	switch ( pEvent->iKey ) {
	case XUI_KEY_ESCAPE:
		if ( pData->iActive < 0 && !pData->tPointerOwner.bActive ) return XUI_OK;
		iRet = __xuiPageCancelCapture(pWidget, pData);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	case XUI_KEY_LEFT:
	case XUI_KEY_UP:
		iRet = __xuiPageSetCurrentInternal(pWidget, pData, __xuiPagePreviousPage(pData), 1);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	case XUI_KEY_RIGHT:
	case XUI_KEY_DOWN:
		iRet = __xuiPageSetCurrentInternal(pWidget, pData, __xuiPageNextPage(pData), 1);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	case XUI_KEY_HOME:
		iRet = __xuiPageSetCurrentInternal(pWidget, pData, 1, 1);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	case XUI_KEY_END:
		iRet = __xuiPageSetCurrentInternal(pWidget, pData, pData->iPageCount, 1);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiPageEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_page_data_t* pData;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiPageGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pEvent->pTarget != NULL && pEvent->pTarget != pWidget ) return XUI_OK;
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_MOVE:
		return __xuiPagePointerMove(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_LEAVE:
		if ( pData->iActive < 0 && pData->iHover >= 0 ) {
			pData->iHover = -1;
			iRet = __xuiPageSyncState(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
		break;
	case XUI_EVENT_POINTER_DOWN:
		return __xuiPagePointerDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_UP:
		return __xuiPagePointerUp(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_CLICK:
		if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT ) return XUI_EVENT_DISPATCH_STOP;
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( xuiGetPointerCaptureEx(xuiWidgetGetContext(pWidget), pEvent->iPointerId, pEvent->iPointerType) == pWidget ||
		     !xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) ) {
			return XUI_OK;
		}
		__xuiPageClearPressed(pData);
		iRet = __xuiPageSyncState(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	case XUI_EVENT_FOCUS:
		return __xuiPageSyncState(pWidget, pData);
	case XUI_EVENT_BLUR:
		return __xuiPageCancelCapture(pWidget, pData);
	case XUI_EVENT_KEY_DOWN:
		return __xuiPageKeyDown(pWidget, pData, pEvent);
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			return __xuiPageClearInteraction(pWidget, pData, 1);
		}
		iRet = __xuiPageSyncState(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiPageDrawRectFill(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (__xuiPageColorAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return xuiInternalDrawRectFill(pDraw, tRect, iColor);
}

static int __xuiPageDrawRectStroke(xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (fWidth <= 0.0f) || (__xuiPageColorAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return xuiInternalDrawRectStroke(pDraw, tRect, fWidth, iColor);
}

static int __xuiPageCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_page_data_t* pData;
	xui_page_style_t tResolved;
	xui_rect_t tGroup;
	int i;
	int iRet;

	(void)pUser;
	pData = __xuiPageGetData(pWidget);
	if ( (pData == NULL) || (pDraw == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	/* A previously drawn slot can become current again via xuiWidgetSetStateId. */
	if ( !(pWidget->tCachePolicy.iFlags & XUI_CACHE_UPDATE_ALL_STATES) ) {
		for ( i = 0; i < pWidget->iCacheCount; ++i ) {
			if ( pWidget->pCacheSlots[i].iStateId != iStateId )
				pWidget->pCacheSlots[i].iFlags |= XUI_WIDGET_DIRTY_CACHE;
		}
	}
	__xuiPageResolve(pWidget, pData, &tResolved);
	__xuiPageRefreshItems(pWidget, pData);
	if ( pData->iItemCount <= 0 ) return XUI_OK;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( pData->arrItems[i].tRect.fX >= pWidget->tRect.fW ) break;
		iRet = __xuiPageDrawRectFill(pDraw, pData->arrItems[i].tRect,
			__xuiPageItemBackground(pData, &tResolved, i, iStateId));
		if ( iRet != XUI_OK ) return iRet;
		if ( (tResolved.pFont != NULL) && (pData->arrItems[i].sText[0] != 0) ) {
			uint32_t iTextColor;
			iTextColor = __xuiPageItemTextColor(pData, &tResolved, i, iStateId);
			if ( __xuiPageColorAlpha(iTextColor) != 0 ) {
				xui_text_item_t tText = xuiLeafText(tResolved.pFont, pData->arrItems[i].sText);
				iRet = xuiInternalDrawText(pDraw, &tText, pData->arrItems[i].tRect, iTextColor,
					XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
	}
	tGroup = pData->arrItems[0].tRect;
	tGroup.fW = pData->iMeasuredWidth;
	iRet = __xuiPageDrawRectStroke(pDraw, tGroup, 1.0f, tResolved.iBorderColor);
	if ( iRet != XUI_OK ) return iRet;
	int iVisible = i;
	for ( i = 1; i < iVisible; i++ ) {
		if ( ((pData->arrItems[i - 1].iType == XUI_PAGE_ITEM_PAGE) && (pData->arrItems[i - 1].iPage == pData->iCurrentPage)) ||
		     ((pData->arrItems[i].iType == XUI_PAGE_ITEM_PAGE) && (pData->arrItems[i].iPage == pData->iCurrentPage)) ) {
			continue;
		}
		iRet = __xuiPageDrawRectFill(pDraw, (xui_rect_t){pData->arrItems[i].tRect.fX, tGroup.fY, 1.0f, tGroup.fH}, tResolved.iBorderColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	/* Hover and active win the cache state, but do not clear keyboard focus. */
	if ( ((iStateId & XUI_WIDGET_STATE_DISABLED) == 0) &&
	     ((xuiWidgetGetInputState(pWidget) & XUI_WIDGET_STATE_FOCUS) != 0) ) {
		iRet = __xuiPageDrawRectStroke(pDraw, tGroup, 1.0f, tResolved.iFocusColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiPageContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_page_data_t* pData;

	(void)pUser;
	if ( pSize == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiPageGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiPageRefreshItems(pWidget, pData);
	return xuiLeafMeasure(tConstraint, pSize, pData->iMeasuredWidth, pData->fMeasuredHeight);
}

static uint64_t __xuiPageAccessibleItemId(const xui_page_item_t* pItem, int iIndex)
{
	if ( pItem == NULL ) return 0;
	if ( pItem->iType == XUI_PAGE_ITEM_PAGE ) {
		return XUI_PAGE_ACCESSIBLE_PAGE_BASE + (uint64_t)(uint32_t)pItem->iPage;
	}
	if ( pItem->iType == XUI_PAGE_ITEM_ELLIPSIS ) {
		return XUI_PAGE_ACCESSIBLE_ELLIPSIS_BASE + (uint64_t)(uint32_t)iIndex;
	}
	return XUI_PAGE_ACCESSIBLE_ITEM_BASE + (uint64_t)(uint32_t)pItem->iType;
}

static int __xuiPageAccessibleCount(xui_widget pWidget, void* pUser)
{
	xui_page_data_t* pData = (xui_page_data_t*)pUser;

	if ( pData == NULL || !__xuiPageWidgetAlive(pWidget, pData) ) return 0;
	__xuiPageRefreshItems(pWidget, pData);
	return pData->iItemCount + 1;
}

static int __xuiPageAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_page_data_t* pData = (xui_page_data_t*)pUser;
	xui_page_item_t* pItem;
	xui_rect_t tWorld;
	xui_rect_t tClip;
	int iItem;
	int bCurrent;
	int bDisabled;

	if ( pData == NULL || pNode == NULL || iIndex < 0 ||
	     !__xuiPageWidgetAlive(pWidget, pData) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiPageRefreshItems(pWidget, pData);
	if ( iIndex > pData->iItemCount ) return XUI_ERROR_INVALID_ARGUMENT;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tClip = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
	bDisabled = !xuiWidgetGetEffectiveEnabled(pWidget);
	if ( iIndex == 0 ) {
		(void)snprintf(pData->sAccessibleValue, sizeof(pData->sAccessibleValue),
			"Page %d of %d", pData->iCurrentPage, pData->iPageCount);
		pNode->iId = XUI_PAGE_ACCESSIBLE_ROOT_ID;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
			xuiWidgetGetAccessibleName(pWidget) : "Pagination";
		pNode->sValue = pData->sAccessibleValue;
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		pNode->tBounds = tClip;
		pNode->iRowCount = 1;
		pNode->iColumnCount = pData->iItemCount;
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
		pNode->tRange.iSize = sizeof(pNode->tRange);
		pNode->tRange.fValue = pData->iCurrentPage;
		pNode->tRange.fMin = 1.0;
		pNode->tRange.fMax = pData->iPageCount;
		pNode->tRange.fStep = 1.0;
		pNode->tRange.fPageStep = 1.0;
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_INCREMENT) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_DECREMENT);
		if ( bDisabled ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
		if ( tClip.fW <= 0 || tClip.fH <= 0 ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
		return XUI_OK;
	}
	iItem = iIndex - 1;
	pItem = &pData->arrItems[iItem];
	bCurrent = pItem->iType == XUI_PAGE_ITEM_PAGE && pItem->iPage == pData->iCurrentPage;
	pNode->iId = __xuiPageAccessibleItemId(pItem, iItem);
	pNode->iParentId = XUI_PAGE_ACCESSIBLE_ROOT_ID;
	pNode->iRole = pItem->iType == XUI_PAGE_ITEM_ELLIPSIS ?
		XUI_ACCESSIBLE_ROLE_TEXT : XUI_ACCESSIBLE_ROLE_BUTTON;
	pNode->sName = pItem->sText;
	pNode->sDescription = bCurrent ? "Current page" : NULL;
	pNode->tBounds = xuiInternalRectIntersect(__xuiPageContentClip(pWidget, tWorld, tClip),
		(xui_rect_t){tWorld.fX + pItem->tRect.fX, tWorld.fY + pItem->tRect.fY,
			pItem->tRect.fW, pItem->tRect.fH});
	pNode->iRow = 0;
	pNode->iColumn = iItem;
	pNode->iRowCount = 1;
	pNode->iColumnCount = 1;
	if ( pItem->iType == XUI_PAGE_ITEM_PAGE ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
	if ( bCurrent ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
	if ( pItem->iType != XUI_PAGE_ITEM_ELLIPSIS ) {
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		if ( pItem->bEnabled || bCurrent ) {
			pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
			if ( pItem->iType == XUI_PAGE_ITEM_PAGE ) {
				pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION);
			}
		}
	}
	if ( bDisabled || (!pItem->bEnabled && !bCurrent && pItem->iType != XUI_PAGE_ITEM_ELLIPSIS) ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	}
	if ( pNode->tBounds.fW <= 0 || pNode->tBounds.fH <= 0 ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	return XUI_OK;
}

static int __xuiPageAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_page_data_t* pData = (xui_page_data_t*)pUser;
	xui_page_item_t* pItem;
	int i;
	int iRet;
	int iTarget;

	(void)pPayload;
	if ( pData == NULL || !__xuiPageWidgetAlive(pWidget, pData) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) ) {
		return XUI_ERROR_INVALID_STATE;
	}
	if ( iNodeId == 0 || iNodeId == XUI_PAGE_ACCESSIBLE_ROOT_ID ) {
		if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS ) {
			return xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
		}
		if ( iAction != XUI_ACCESSIBLE_ACTION_INCREMENT &&
		     iAction != XUI_ACCESSIBLE_ACTION_DECREMENT ) return XUI_ERROR_UNSUPPORTED;
		iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
		if ( iRet != XUI_OK || !__xuiPageWidgetAlive(pWidget, pData) ) return iRet;
		return __xuiPageSetCurrentInternal(pWidget, pData,
			iAction == XUI_ACCESSIBLE_ACTION_INCREMENT ?
				__xuiPageNextPage(pData) : __xuiPagePreviousPage(pData), 1);
	}
	__xuiPageRefreshItems(pWidget, pData);
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( __xuiPageAccessibleItemId(&pData->arrItems[i], i) == iNodeId ) break;
	}
	if ( i >= pData->iItemCount ) return XUI_ERROR_NOT_FOUND;
	pItem = &pData->arrItems[i];
	if ( pItem->iType == XUI_PAGE_ITEM_ELLIPSIS ) return XUI_ERROR_UNSUPPORTED;
	if ( !pItem->bEnabled && !(pItem->iType == XUI_PAGE_ITEM_PAGE &&
	     pItem->iPage == pData->iCurrentPage) ) return XUI_ERROR_INVALID_STATE;
	if ( iAction != XUI_ACCESSIBLE_ACTION_FOCUS &&
	     iAction != XUI_ACCESSIBLE_ACTION_ACTIVATE &&
	     iAction != XUI_ACCESSIBLE_ACTION_SET_SELECTION ) return XUI_ERROR_UNSUPPORTED;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION && pItem->iType != XUI_PAGE_ITEM_PAGE ) {
		return XUI_ERROR_UNSUPPORTED;
	}
	iTarget = pData->iCurrentPage;
	if ( pItem->iType == XUI_PAGE_ITEM_PREV ) iTarget = __xuiPagePreviousPage(pData);
	else if ( pItem->iType == XUI_PAGE_ITEM_NEXT ) iTarget = __xuiPageNextPage(pData);
	else if ( pItem->iType == XUI_PAGE_ITEM_FIRST ) iTarget = 1;
	else if ( pItem->iType == XUI_PAGE_ITEM_LAST ) iTarget = pData->iPageCount;
	else if ( pItem->iType == XUI_PAGE_ITEM_PAGE ) iTarget = pItem->iPage;
	iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	if ( iRet != XUI_OK || !__xuiPageWidgetAlive(pWidget, pData) ) return iRet;
	return __xuiPageSetCurrentInternal(pWidget, pData, iTarget,
		iAction != XUI_ACCESSIBLE_ACTION_FOCUS);
}

static void __xuiPageDefaultLayout(xui_layout_t* pLayout)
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

static void __xuiPageDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	/* Hover, press and focus are live per-item state. Paint the current state on demand. */
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiPageInitCacheStates(xui_widget pWidget)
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
		iRet = xuiWidgetSetCacheStateId(pWidget, i, 0x7b000000u + (uint32_t)i);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 0; i < (int)(sizeof(arrState) / sizeof(arrState[0])); i++ ) {
		iRet = xuiWidgetSetCacheStateId(pWidget, i, arrState[i]);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiPageInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetCancelAction(pWidget, __xuiPageCancelAction, NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInitPressEvents(pWidget, __xuiPageEvent, XUI_EVENT_NONE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAccessibilityProvider(pWidget,
		__xuiPageAccessibleCount, __xuiPageAccessibleGet,
		__xuiPageAccessibleAction, __xuiPageGetData(pWidget));
	return iRet;
}

static int __xuiPageInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_page_data_t* pData;
	const xui_page_desc_t* pDesc;
	xui_context pContext;
	int iRet;

	(void)pUser;
	pData = (xui_page_data_t*)pTypeData;
	pDesc = (const xui_page_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiPageDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pData, 0, sizeof(*pData));
	pContext = xuiWidgetGetContext(pWidget);
	pData->pFont = (pDesc != NULL && pDesc->pFont != NULL) ? pDesc->pFont : xuiGetDefaultFont(pContext);
	pData->iPageCount = (pDesc != NULL && pDesc->iPageCount > 0) ? pDesc->iPageCount : 1;
	pData->iCurrentPage = __xuiPageClampInt((pDesc != NULL && pDesc->iCurrentPage > 0) ? pDesc->iCurrentPage : 1, 1, pData->iPageCount);
	pData->iWindowSize = __xuiPageNormalizeWindowSize((pDesc != NULL && pDesc->iWindowSize > 0) ? pDesc->iWindowSize : 5);
	pData->iHover = -1;
	pData->iActive = -1;
	pData->tLabels = pDesc ? __xuiPageLabels(pDesc->sFirstText, pDesc->sLastText, pDesc->sPrevText, pDesc->sNextText) :
		__xuiPageLabels(NULL, NULL, NULL, NULL);
	if ( pDesc ) pData->tMetrics = (xui_page_metrics_t){pDesc->fItemHeight, pDesc->fPageWidth,
		pDesc->fTextWidth, pDesc->fNavWidth, pDesc->fEllipsisWidth};
	__xuiPageDefaultMetrics(&pData->tMetrics);
	pData->iBackgroundColor = (pDesc != NULL && pDesc->iBackgroundColor != 0) ? pDesc->iBackgroundColor : XUI_COLOR_RGBA(255, 255, 255, 255);
	pData->iBorderColor = (pDesc != NULL && pDesc->iBorderColor != 0) ? pDesc->iBorderColor : XUI_COLOR_RGBA(214, 226, 236, 255);
	pData->iTextColor = (pDesc != NULL && pDesc->iTextColor != 0) ? pDesc->iTextColor : XUI_COLOR_RGBA(36, 54, 72, 255);
	pData->iHoverColor = (pDesc != NULL && pDesc->iHoverColor != 0) ? pDesc->iHoverColor : XUI_COLOR_RGBA(239, 247, 252, 255);
	pData->iActiveColor = (pDesc != NULL && pDesc->iActiveColor != 0) ? pDesc->iActiveColor : XUI_COLOR_RGBA(228, 240, 248, 255);
	pData->iCurrentColor = (pDesc != NULL && pDesc->iCurrentColor != 0) ? pDesc->iCurrentColor : XUI_COLOR_RGBA(34, 184, 170, 255);
	pData->iCurrentTextColor = (pDesc != NULL && pDesc->iCurrentTextColor != 0) ? pDesc->iCurrentTextColor : XUI_COLOR_RGBA(255, 255, 255, 255);
	pData->iDisabledTextColor = (pDesc != NULL && pDesc->iDisabledTextColor != 0) ? pDesc->iDisabledTextColor : XUI_COLOR_RGBA(160, 172, 184, 255);
	pData->iFocusColor = (pDesc != NULL && pDesc->iFocusColor != 0) ? pDesc->iFocusColor : XUI_COLOR_RGBA(150, 198, 232, 255);
	iRet = xuiWidgetSetPadding(pWidget, (xui_thickness_t){0.0f, 0.0f, 0.0f, 0.0f});
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = __xuiPageInitCacheStates(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiPageInitEvents(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiPageSyncState(pWidget, pData);
}

static void __xuiPageDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_page_data_t* pData;

	(void)pUser;
	pData = (xui_page_data_t*)pTypeData;
	if ( pData != NULL ) {
		(void)__xuiPageCancelCapture(pWidget, pData);
		memset(pData, 0, sizeof(*pData));
	}
}

static void __xuiPageRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static void __xuiPageRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiPageRegisterStyleProperty(pContext, pType, "page.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.border.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.hover.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.active.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.current.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.current_text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.disabled_text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.focus.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.item.height", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.width.page", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.width.text", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.width.nav", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "page.width.ellipsis", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiPageRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
}

XUI_API xui_widget_type xuiPageGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "page");
	if ( pType != NULL ) {
		__xuiPageRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "page";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_page_data_t);
	tDesc.onInit = __xuiPageInit;
	tDesc.onDestroy = __xuiPageDestroy;
	tDesc.onContentMeasure = __xuiPageContentMeasure;
	tDesc.onCacheRender = __xuiPageCacheRender;
	__xuiPageDefaultLayout(&tDesc.tLayout);
	__xuiPageDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) return NULL;
	__xuiPageRegisterStyleProperties(pContext, pType);
	    static const size_t fontOffsets[]={offsetof(xui_page_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
    return pType;
}

XUI_API int xuiPageCreate(xui_context pContext, xui_widget* ppWidget, const xui_page_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiPageDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiPageGetType(pContext);
	if ( pType == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiPageSetChangeOwned(xui_widget pWidget,xui_page_change_proc onChange,void* pUser,const xui_callback_owner_t* pOwner)
{
    xui_page_data_t* pData=__xuiPageGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_update_t update={0};
    int result=xuiInternalCallbackUpdateBegin(pWidget,&pData->onChange,onChange!=NULL,pUser,pOwner,&update);
    if(result!=XUI_OK)return result;
    pData->onChange=onChange;pData->pChangeUser=pUser;
    xuiInternalCallbackUpdatePublish(&update);
    return xuiInternalCallbackUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiPageSetChange(xui_widget pWidget, xui_page_change_proc onChange, void* pUser)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onChange))return xuiPageSetChangeOwned(pWidget,onChange,pUser,NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiPageSetPageCount(xui_widget pWidget, int iPageCount)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	int iOldPageCount;
	int iOldCurrent;
	int iOldHover;
	int iNewCurrent;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iPageCount < 1 ) iPageCount = 1;
	iNewCurrent = __xuiPageClampInt(pData->iCurrentPage, 1, iPageCount);
	if ( pData->iPageCount == iPageCount && pData->iCurrentPage == iNewCurrent ) return XUI_OK;
	iRet = __xuiPageCancelCapture(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiPageWidgetAlive(pWidget, pData) ) return iRet;
	iOldPageCount = pData->iPageCount;
	iOldCurrent = pData->iCurrentPage;
	iOldHover = pData->iHover;
	pData->iPageCount = iPageCount;
	pData->iCurrentPage = iNewCurrent;
	pData->iHover = -1;
	pData->iItemCount = 0;
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iPageCount = iOldPageCount;
		pData->iCurrentPage = iOldCurrent;
		pData->iHover = iOldHover;
		return iRet;
	}
	if ( iOldCurrent != iNewCurrent ) {
		if ( pData->iChangeCount < INT_MAX ) pData->iChangeCount++;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiPageGetPageCount(xui_widget pWidget)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	return (pData != NULL) ? pData->iPageCount : 0;
}

XUI_API int xuiPageSetCurrent(xui_widget pWidget, int iPage, int bNotify)
{
    if(!xuiInternalWidgetIsValid(pWidget))return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t operation={0};
    int operationResult=xuiCallScopeBegin(pWidget->pContext,&operation);
    if(operationResult!=XUI_OK)return operationResult;

	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	if ( pData == NULL ) { operationResult=(XUI_ERROR_INVALID_ARGUMENT); goto operationEnd; }
	{ operationResult=(__xuiPageSetCurrentInternal(pWidget, pData, iPage, bNotify)); goto operationEnd; }

operationEnd:;
    xuiInternalCallScopeRecordOutcome(&operation,operationResult,xrtGetError());
    return xuiCallScopeEnd(&operation);
}

XUI_API int xuiPageGetCurrent(xui_widget pWidget)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	return (pData != NULL) ? pData->iCurrentPage : 0;
}

XUI_API int xuiPageSetTotal(xui_widget pWidget, int iTotalCount, int iPageSize)
{
	int iPageCount;

	if ( iTotalCount < 0 ) iTotalCount = 0;
	if ( iPageSize <= 0 ) iPageSize = 1;
	iPageCount = iTotalCount / iPageSize;
	if ( (iTotalCount % iPageSize) != 0 ) iPageCount++;
	if ( iPageCount < 1 ) iPageCount = 1;
	return xuiPageSetPageCount(pWidget, iPageCount);
}

XUI_API int xuiPageSetWindowSize(xui_widget pWidget, int iWindowSize)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	int iOldWindowSize;
	int iOldHover;
	int iNewWindowSize;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iNewWindowSize = __xuiPageNormalizeWindowSize(iWindowSize);
	if ( pData->iWindowSize == iNewWindowSize ) return XUI_OK;
	iOldHover = pData->iHover;
	iRet = __xuiPageClearInteraction(pWidget, pData, 1);
	if ( iRet != XUI_OK || !__xuiPageWidgetAlive(pWidget, pData) ) return iRet;
	iOldWindowSize = pData->iWindowSize;
	pData->iWindowSize = iNewWindowSize;
	pData->iItemCount = 0;
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iWindowSize = iOldWindowSize;
		pData->iHover = iOldHover;
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiPageGetWindowSize(xui_widget pWidget)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	return (pData != NULL) ? pData->iWindowSize : 0;
}

XUI_API int xuiPageSetText(xui_widget pWidget, const char* sFirst, const char* sLast, const char* sPrev, const char* sNext)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	if ( !pData ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_page_labels_t t = __xuiPageLabels(sFirst, sLast, sPrev, sNext);
	if ( memcmp(&t, &pData->tLabels, sizeof(t)) == 0 ) return XUI_OK;
	int iRet = __xuiPageCancelCapture(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiPageWidgetAlive(pWidget, pData) ) return iRet;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tLabels = t;
	pData->iItemCount = 0;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiPageGetText(xui_widget pWidget, const char** ppFirst, const char** ppLast, const char** ppPrev, const char** ppNext)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( ppFirst != NULL ) *ppFirst = pData->tLabels.sFirst;
	if ( ppLast != NULL ) *ppLast = pData->tLabels.sLast;
	if ( ppPrev != NULL ) *ppPrev = pData->tLabels.sPrev;
	if ( ppNext != NULL ) *ppNext = pData->tLabels.sNext;
	return XUI_OK;
}

XUI_API int xuiPageSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
	return xuiLeafSetFont(pWidget, &pData->pFont, pFont);
}

XUI_API xui_font xuiPageGetFont(xui_widget pWidget)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	return (pData != NULL) ? pData->pFont : NULL;
}

XUI_API int xuiPageSetMetrics(xui_widget pWidget, float fItemHeight, float fPageWidth, float fTextWidth, float fNavWidth, float fEllipsisWidth)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	if ( (pData == NULL) ||
	     !__xuiPageMetricValid(fItemHeight, XUI_LAYOUT_UNBOUNDED) ||
	     !__xuiPageMetricValid(fPageWidth, XUI_PAGE_MAX_ITEM_WIDTH) ||
	     !__xuiPageMetricValid(fTextWidth, XUI_PAGE_MAX_ITEM_WIDTH) ||
	     !__xuiPageMetricValid(fNavWidth, XUI_PAGE_MAX_ITEM_WIDTH) ||
	     !__xuiPageMetricValid(fEllipsisWidth, XUI_PAGE_MAX_ITEM_WIDTH) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	xui_page_metrics_t t = {fItemHeight, fPageWidth, fTextWidth, fNavWidth, fEllipsisWidth};
	__xuiPageDefaultMetrics(&t);
	if ( memcmp(&t, &pData->tMetrics, sizeof(t)) == 0 ) return XUI_OK;
	int iOldHover = pData->iHover;
	int iRet = __xuiPageClearInteraction(pWidget, pData, 1);
	if ( iRet != XUI_OK || !__xuiPageWidgetAlive(pWidget, pData) ) return iRet;
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iHover = iOldHover;
		return iRet;
	}
	pData->tMetrics = t;
	pData->iItemCount = 0;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiPageGetMetrics(xui_widget pWidget, float* pItemHeight, float* pPageWidth, float* pTextWidth, float* pNavWidth, float* pEllipsisWidth)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pItemHeight != NULL ) *pItemHeight = pData->tMetrics.fItemHeight;
	if ( pPageWidth != NULL ) *pPageWidth = pData->tMetrics.fPageWidth;
	if ( pTextWidth != NULL ) *pTextWidth = pData->tMetrics.fTextWidth;
	if ( pNavWidth != NULL ) *pNavWidth = pData->tMetrics.fNavWidth;
	if ( pEllipsisWidth != NULL ) *pEllipsisWidth = pData->tMetrics.fEllipsisWidth;
	return XUI_OK;
}

XUI_API int xuiPageSetColors(xui_widget pWidget, uint32_t iBackground, uint32_t iBorder, uint32_t iText, uint32_t iHover, uint32_t iActive, uint32_t iCurrent, uint32_t iCurrentText, uint32_t iDisabledText)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iBackgroundColor == iBackground && pData->iBorderColor == iBorder &&
	     pData->iTextColor == iText && pData->iHoverColor == iHover &&
	     pData->iActiveColor == iActive && pData->iCurrentColor == iCurrent &&
	     pData->iCurrentTextColor == iCurrentText && pData->iDisabledTextColor == iDisabledText ) {
		return XUI_OK;
	}
	iRet = xuiLeafDirty(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	pData->iBackgroundColor = iBackground;
	pData->iBorderColor = iBorder;
	pData->iTextColor = iText;
	pData->iHoverColor = iHover;
	pData->iActiveColor = iActive;
	pData->iCurrentColor = iCurrent;
	pData->iCurrentTextColor = iCurrentText;
	pData->iDisabledTextColor = iDisabledText;
	return XUI_OK;
}

XUI_API int xuiPageGetColors(xui_widget pWidget, uint32_t* pBackground, uint32_t* pBorder, uint32_t* pText, uint32_t* pHover, uint32_t* pActive, uint32_t* pCurrent, uint32_t* pCurrentText, uint32_t* pDisabledText)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pBackground != NULL ) *pBackground = pData->iBackgroundColor;
	if ( pBorder != NULL ) *pBorder = pData->iBorderColor;
	if ( pText != NULL ) *pText = pData->iTextColor;
	if ( pHover != NULL ) *pHover = pData->iHoverColor;
	if ( pActive != NULL ) *pActive = pData->iActiveColor;
	if ( pCurrent != NULL ) *pCurrent = pData->iCurrentColor;
	if ( pCurrentText != NULL ) *pCurrentText = pData->iCurrentTextColor;
	if ( pDisabledText != NULL ) *pDisabledText = pData->iDisabledTextColor;
	return XUI_OK;
}

XUI_API int xuiPageSetFocusColor(xui_widget pWidget, uint32_t iColor)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	uint32_t iOldColor;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iFocusColor == iColor ) return XUI_OK;
	iOldColor = pData->iFocusColor;
	pData->iFocusColor = iColor;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) pData->iFocusColor = iOldColor;
	return iRet;
}

XUI_API uint32_t xuiPageGetFocusColor(xui_widget pWidget)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	return (pData != NULL) ? pData->iFocusColor : 0u;
}

XUI_API int xuiPageGetItemCount(xui_widget pWidget)
{
	xui_page_data_t* pData;

	pData = __xuiPageGetData(pWidget);
	if ( pData == NULL ) return 0;
	__xuiPageRefreshItems(pWidget, pData);
	return pData->iItemCount;
}

XUI_API int xuiPageGetItemInfo(xui_widget pWidget, int iIndex, xui_page_item_info_t* pInfo)
{
	xui_page_data_t* pData;

	if ( pInfo == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiPageGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiPageRefreshItems(pWidget, pData);
	if ( (iIndex < 0) || (iIndex >= pData->iItemCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pInfo, 0, sizeof(*pInfo));
	pInfo->iSize = sizeof(*pInfo);
	pInfo->tRect = pData->arrItems[iIndex].tRect;
	pInfo->iType = pData->arrItems[iIndex].iType;
	pInfo->iPage = pData->arrItems[iIndex].iPage;
	pInfo->bEnabled = pData->arrItems[iIndex].bEnabled;
	memcpy(pInfo->sText, pData->arrItems[iIndex].sText, strlen(pData->arrItems[iIndex].sText) + 1);
	return XUI_OK;
}

XUI_API int xuiPageGetHoverItem(xui_widget pWidget)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	return (pData != NULL) ? pData->iHover : -1;
}

XUI_API int xuiPageGetActiveItem(xui_widget pWidget)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	return (pData != NULL) ? pData->iActive : -1;
}

XUI_API uint32_t xuiPageGetState(xui_widget pWidget)
{
	xui_page_data_t* pData;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return 0;
	pData = __xuiPageGetData(pWidget);
	return __xuiPageBaseState(pWidget, pData);
}

XUI_API int xuiPageGetChangeCount(xui_widget pWidget)
{
	xui_page_data_t* pData = __xuiPageGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
