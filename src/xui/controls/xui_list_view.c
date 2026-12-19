#include "xui_config.h"
#if XUI_ENABLE_LIST_VIEW
#include "xui_internal.h"
#include "xui_native_accessibility_internal.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#define XUI_LIST_VIEW_DEFAULT_ITEM_HEIGHT 24.0f
#define XUI_LIST_VIEW_DEFAULT_WIDTH 180.0f
#define XUI_LIST_VIEW_DEFAULT_ROWS 6

struct xui_list_selection_buffer_t {
	xatomic32 iReferences;
	uint64_t iCreatorThread;
	int iCapacity;
	int iActiveCount;
	bool bInUse;
	int arrFlags[];
};

typedef struct xui_list_view_double_click_t {
	uint64_t iPointerId;
	int iPointerType;
	int iX;
	int iY;
	int iIndex;
	bool bPending;
} xui_list_view_double_click_t;

typedef struct xui_list_view_data_t {
	xui_widget pFrame;
	xui_widget pViewport;
	char** arrItems;
	int* arrEnabled;
	int* arrSelected;
	int* arrExternalSelected;
	xui_list_selection_buffer pSelectionBuffer;
	xui_font pFont;
	xui_list_view_select_proc onSelect;
	void* pSelectUser;
	xui_list_view_activate_proc onActivate;
	void* pActivateUser;
	xui_list_view_context_proc onContext;
	void* pContextUser;
	xui_list_view_item_proc onRenderItem;
	void* pRenderItemUser;
	xui_list_view_text_proc onText;
	xui_list_view_text_owned_proc onTextOwned;
	void* pTextUser;
	char* sLegacyOwnedText;
	uint64_t iSourceVersion;
	uint64_t iPointerRevision;
	xui_list_view_double_click_t tDoubleClick;
	bool bSourceChanging;
	bool bSelectionBufferChanging;
	bool bReadingOwnedText;
	int bVirtualItems;
	int iItemCount;
	int iExternalSelectedCount;
	int iSelectionMode;
	int iSelected;
	int iHover;
	int iFocus;
	int iAnchor;
	int iChangeCount;
	int iSelectCount;
	int bNotifyRepeatSelect;
#if XUI_ENABLE_MULTI_SELECT || XUI_ENABLE_TRANSFER
	bool bCheckList;
#endif
	float fBaseItemHeight;
	float fBasePadding;
	float fBaseBorderWidth;
	float fItemHeight;
	float fPadding;
	float fBorderWidth;
	uint32_t iBackgroundColor;
	uint32_t iBorderColor;
	uint32_t iFocusColor;
	uint32_t iRowColor;
	uint32_t iHoverColor;
	uint32_t iSelectedColor;
	uint32_t iTextColor;
	uint32_t iDisabledTextColor;
	uint32_t iSelectedTextColor;
	uint32_t iTrackColor;
	uint32_t iThumbColor;
	uint32_t iScrollbarHoverColor;
	uint32_t iScrollbarActiveColor;
	uint32_t iScrollbarFocusColor;
	uint32_t iScrollbarDisabledColor;
	uint32_t iPreparedStyleHash;
	int bPaintStylePrepared;
	char sAccessibleName[256];
} xui_list_view_data_t;

/* Typed native snapshot, retained through the callback's physical return.
 * Scalar arguments and caller-owned hit snapshots precede reentrant Hold. */
static int __xuiOwnedInvoke_xuiListViewSetContextMenu(xui_widget widget,xui_list_view_data_t* data,xui_list_view_context_proc selected,void* user,int iIndex,float fX,float fY)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings)return selected(widget,iIndex,fX,fY,user);
    xui_callback_snapshot_t snapshot={0};
    int status=xuiInternalCallbackSnapshotBeginReported(widget,&data->onContext,&user,&snapshot);
    if(status!=XUI_OK)return status;
    int value=selected(widget,iIndex,fX,fY,user);
    status=value<0 ? value:XUI_OK;
    xerror* first=status!=XUI_OK ? xrtTakeError():NULL;
    int ended=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);
    return ended!=XUI_OK ? ended:value;
}


static xui_list_view_data_t* __xuiListViewGetData(xui_widget pWidget);
static int __xuiListViewSelectionModeValid(int iMode);
static int __xuiListViewScrollbarModeValid(int iMode);
static xui_rect_t __xuiListViewRowRect(float fX, float fY, float fWidth,
	float fItemHeight, int iIndex, float fOffsetY);

static int __xuiListViewWidgetAlive(xui_widget pWidget, xui_list_view_data_t* pData)
{
	xui_context pContext;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext) &&
		__xuiListViewGetData(pWidget) == pData;
}

static int __xuiListViewSourceCurrent(xui_widget pWidget, xui_list_view_data_t* pData, uint64_t iVersion)
{
	return __xuiListViewWidgetAlive(pWidget, pData) && pData->iSourceVersion == iVersion;
}

static void __xuiListViewCancelDoubleClick(xui_list_view_data_t* pData)
{
	pData->tDoubleClick.bPending = false;
	++pData->iPointerRevision;
}

static int __xuiListViewFloatValid(float fValue)
{
	return (fValue == fValue) && (fValue >= 0.0f) && (fValue <= XUI_LAYOUT_UNBOUNDED);
}

static int __xuiListViewDescValid(const xui_list_view_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( (pDesc->iItemCount < 0) || (pDesc->iSelectionCount < 0) ) {
		return 0;
	}
	if ( (pDesc->arrSelected != NULL) && (pDesc->iSelectionCount > 0) &&
	     (pDesc->iSelectionCount < pDesc->iItemCount) ) {
		return 0;
	}
	if ( !__xuiListViewSelectionModeValid(pDesc->iSelectionMode) ||
	     !__xuiListViewScrollbarModeValid(pDesc->iScrollbarMode) || pDesc->iSelected < -1 ) {
		return 0;
	}
	if ( (pDesc->iItemCount > 0 && pDesc->arrItems == NULL) ||
	     (pDesc->iSelectionCount > 0 && pDesc->arrSelected == NULL) ) {
		return 0;
	}
	if ( ((pDesc->fItemHeight != 0.0f) && !__xuiListViewFloatValid(pDesc->fItemHeight)) ||
	     ((pDesc->fPadding != 0.0f) && !__xuiListViewFloatValid(pDesc->fPadding)) ||
	     ((pDesc->fBorderWidth != 0.0f) && !__xuiListViewFloatValid(pDesc->fBorderWidth)) ) {
		return 0;
	}
	if ( (double)pDesc->iItemCount *
	     (double)((pDesc->fItemHeight > 0.0f) ? pDesc->fItemHeight : XUI_LIST_VIEW_DEFAULT_ITEM_HEIGHT) >
	     (double)XUI_LAYOUT_UNBOUNDED ) return 0;
	return 1;
}

static int __xuiListViewSelectionModeValid(int iMode)
{
	return (iMode == XUI_SELECTION_SINGLE) ||
	       (iMode == XUI_SELECTION_MULTI) ||
	       (iMode == XUI_SELECTION_RANGE);
}

static int __xuiListViewScrollbarModeValid(int iMode)
{
	return (iMode == XUI_SCROLLBAR_MODE_FULL) || (iMode == XUI_SCROLLBAR_MODE_COMPACT);
}

static int __xuiListViewAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static float __xuiListViewMaxFloat(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static const char* __xuiListViewText(const char* sText)
{
	return (sText != NULL) ? sText : "";
}

static void __xuiListViewIncrement(int* pValue)
{
	if ( pValue != NULL && *pValue < INT_MAX ) (*pValue)++;
}

static int __xuiListViewItemsEqual(const xui_list_view_data_t* pData,
	const char** arrItems, int iCount)
{
	int i;

	if ( pData == NULL || pData->bVirtualItems || pData->iItemCount != iCount ) return 0;
	for ( i = 0; i < iCount; i++ ) {
		if ( strcmp(__xuiListViewText(pData->arrItems[i]),
		           __xuiListViewText(arrItems[i])) != 0 ) return 0;
	}
	return 1;
}

typedef struct xui_list_view_text_result_t {
	const char* sText;
	int iSize;
	bool bOwned;
	bool bCurrent;
} xui_list_view_text_result_t;

static void __xuiListViewTextRelease(xui_list_view_text_result_t* pText)
{
	if ( pText->bOwned ) xrtFree((void*)pText->sText);
}

/* Every consumer holds an enclosing native operation while reading a provider. */
static int __xuiListViewReadText(xui_widget pWidget, xui_list_view_data_t* pData, int iIndex,
	xui_list_view_text_result_t* pText)
{
	*pText = (xui_list_view_text_result_t){.iSize = -1, .bCurrent = true};
	if ( !pData->bVirtualItems ) {
		pText->sText = pData->arrItems[iIndex];
		return XUI_OK;
	}
	uint64_t iSource = pData->iSourceVersion;
	int iGeneration = pData->iChangeCount;
	void* pUser = pData->pTextUser;
	xui_list_view_text_owned_proc onTextOwned = pData->onTextOwned;
	if ( onTextOwned == NULL ) {
		if ( pData->onText != NULL ) pText->sText = pData->onText(pWidget, iIndex, pUser);
	} else {
		if ( pData->bReadingOwnedText ) return XUI_ERROR_BUSY;
		pData->bReadingOwnedText = true;
		xstrview tText = {0};
		xui_callback_snapshot_t tSnapshot = {0};
		int iRet = xuiInternalCallbackSnapshotBeginReturned(pWidget, &pData->onTextOwned, &pUser, &tSnapshot);
		if ( iRet == XUI_OK ) {
			if ( pData->iSourceVersion == iSource && pData->iChangeCount == iGeneration )
				tText = onTextOwned(pWidget, iIndex, pUser);
			if ( xrtGetError() != NULL ) iRet = XUI_ERROR_CALLBACK_FAILED;
			else if ( tText.Size > INT_MAX || (tText.Data == NULL && tText.Size != 0) ) iRet = XUI_ERROR_INVALID_ARGUMENT;
			iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, iRet);
		}
		pData->bReadingOwnedText = false;
		if ( iRet != XUI_OK ) {
			xrtFree((void*)tText.Data);
			return iRet;
		}
		pText->sText = tText.Data;
		pText->iSize = (int)tText.Size;
		pText->bOwned = tText.Data != NULL;
	}
	pText->bCurrent = __xuiListViewWidgetAlive(pWidget, pData) && pData->iSourceVersion == iSource &&
		pData->iChangeCount == iGeneration;
	return XUI_OK;
}

static void __xuiListViewFreeItems(char** arrItems, int iCount)
{
	int i;

	if ( arrItems == NULL ) {
		return;
	}
	for ( i = 0; i < iCount; i++ ) {
		if ( arrItems[i] != NULL ) {
			xrtFree(arrItems[i]);
		}
	}
	xrtFree(arrItems);
}

static void __xuiListViewDefaults(xui_list_view_data_t* pData)
{
	memset(pData, 0, sizeof(*pData));
	pData->iSelectionMode = XUI_SELECTION_SINGLE;
	pData->iSelected = -1;
	pData->iHover = -1;
	pData->iFocus = -1;
	pData->iAnchor = -1;
	pData->fBaseItemHeight = XUI_LIST_VIEW_DEFAULT_ITEM_HEIGHT;
	pData->fBasePadding = 8.0f;
	pData->fBaseBorderWidth = 1.0f;
	pData->fItemHeight = XUI_LIST_VIEW_DEFAULT_ITEM_HEIGHT;
	pData->fPadding = 8.0f;
	pData->fBorderWidth = 1.0f;
	pData->iBackgroundColor = XUI_COLOR_RGBA(248, 252, 255, 255);
	pData->iBorderColor = XUI_COLOR_RGBA(132, 174, 214, 255);
	pData->iFocusColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	pData->iRowColor = XUI_COLOR_RGBA(255, 255, 255, 0);
	pData->iHoverColor = XUI_COLOR_RGBA(231, 243, 253, 255);
	pData->iSelectedColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	pData->iTextColor = XUI_COLOR_RGBA(31, 50, 73, 255);
	pData->iDisabledTextColor = XUI_COLOR_RGBA(132, 146, 162, 210);
	pData->iSelectedTextColor = XUI_COLOR_WHITE;
	pData->iTrackColor = XUI_COLOR_RGBA(224, 234, 244, 255);
	pData->iThumbColor = XUI_COLOR_RGBA(126, 161, 196, 245);
	pData->iScrollbarHoverColor = XUI_COLOR_RGBA(76, 136, 204, 250);
	pData->iScrollbarActiveColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	pData->iScrollbarFocusColor = XUI_COLOR_RGBA(47, 128, 237, 180);
	pData->iScrollbarDisabledColor = XUI_COLOR_RGBA(181, 190, 204, 135);
}

static void __xuiListViewApplyDesc(xui_list_view_data_t* pData, const xui_list_view_desc_t* pDesc)
{
	if ( (pData == NULL) || (pDesc == NULL) ) {
		return;
	}
	pData->pFont = pDesc->pFont;
	if ( pDesc->fItemHeight > 0.0f ) pData->fBaseItemHeight = pData->fItemHeight = pDesc->fItemHeight;
	if ( pDesc->fPadding > 0.0f ) pData->fBasePadding = pData->fPadding = pDesc->fPadding;
	if ( pDesc->fBorderWidth > 0.0f ) pData->fBaseBorderWidth = pData->fBorderWidth = pDesc->fBorderWidth;
	if ( __xuiListViewSelectionModeValid(pDesc->iSelectionMode) ) pData->iSelectionMode = pDesc->iSelectionMode;
	if ( pDesc->iSelected >= 0 ) pData->iSelected = pDesc->iSelected;
	pData->bNotifyRepeatSelect = pDesc->bNotifyRepeatSelect ? 1 : 0;
	if ( __xuiListViewAlpha(pDesc->iBackgroundColor) != 0 ) pData->iBackgroundColor = pDesc->iBackgroundColor;
	if ( __xuiListViewAlpha(pDesc->iBorderColor) != 0 ) pData->iBorderColor = pDesc->iBorderColor;
	if ( __xuiListViewAlpha(pDesc->iFocusColor) != 0 ) pData->iFocusColor = pDesc->iFocusColor;
	if ( pDesc->iRowColor != 0 ) pData->iRowColor = pDesc->iRowColor;
	if ( __xuiListViewAlpha(pDesc->iHoverColor) != 0 ) pData->iHoverColor = pDesc->iHoverColor;
	if ( __xuiListViewAlpha(pDesc->iSelectedColor) != 0 ) pData->iSelectedColor = pDesc->iSelectedColor;
	if ( __xuiListViewAlpha(pDesc->iTextColor) != 0 ) pData->iTextColor = pDesc->iTextColor;
	if ( __xuiListViewAlpha(pDesc->iDisabledTextColor) != 0 ) pData->iDisabledTextColor = pDesc->iDisabledTextColor;
	if ( __xuiListViewAlpha(pDesc->iTrackColor) != 0 ) pData->iTrackColor = pDesc->iTrackColor;
	if ( __xuiListViewAlpha(pDesc->iThumbColor) != 0 ) pData->iThumbColor = pDesc->iThumbColor;
	if ( __xuiListViewAlpha(pDesc->iScrollbarHoverColor) != 0 ) pData->iScrollbarHoverColor = pDesc->iScrollbarHoverColor;
	if ( __xuiListViewAlpha(pDesc->iScrollbarActiveColor) != 0 ) pData->iScrollbarActiveColor = pDesc->iScrollbarActiveColor;
	if ( __xuiListViewAlpha(pDesc->iScrollbarFocusColor) != 0 ) pData->iScrollbarFocusColor = pDesc->iScrollbarFocusColor;
	if ( __xuiListViewAlpha(pDesc->iScrollbarDisabledColor) != 0 ) pData->iScrollbarDisabledColor = pDesc->iScrollbarDisabledColor;
}

static int __xuiListViewStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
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

static int __xuiListViewStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) && __xuiListViewFloatValid(tProperty.tValue.fFloat) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static xui_font __xuiListViewStyleFont(xui_widget pWidget, xui_font pBaseFont)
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
		if ( pFont != NULL ) {
			return pFont;
		}
	}
	return pBaseFont;
}

static xui_font __xuiListViewResolveFont(xui_widget pWidget, xui_list_view_data_t* pData)
{
	xui_font pFont = pData->pFont ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
	return __xuiListViewStyleFont(pWidget, pFont);
}

static void __xuiListViewResolve(xui_widget pWidget, xui_list_view_data_t* pData, xui_list_view_data_t* pResolved)
{
	*pResolved = *pData;
	pResolved->fItemHeight = pData->fBaseItemHeight;
	pResolved->fPadding = pData->fBasePadding;
	pResolved->fBorderWidth = pData->fBaseBorderWidth;
	pResolved->pFont = __xuiListViewResolveFont(pWidget, pData);
	(void)__xuiListViewStyleColor(pWidget, "listview.background.color", &pResolved->iBackgroundColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.border.color", &pResolved->iBorderColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.focus.color", &pResolved->iFocusColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.row.color", &pResolved->iRowColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.row.hover_color", &pResolved->iHoverColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.row.selected_color", &pResolved->iSelectedColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.text.color", &pResolved->iTextColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.text.disabled_color", &pResolved->iDisabledTextColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.text.selected_color", &pResolved->iSelectedTextColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.scrollbar.track_color", &pResolved->iTrackColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.scrollbar.thumb_color", &pResolved->iThumbColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.scrollbar.hover_color", &pResolved->iScrollbarHoverColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.scrollbar.active_color", &pResolved->iScrollbarActiveColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.scrollbar.focus_color", &pResolved->iScrollbarFocusColor);
	(void)__xuiListViewStyleColor(pWidget, "listview.scrollbar.disabled_color", &pResolved->iScrollbarDisabledColor);
	(void)__xuiListViewStyleFloat(pWidget, "listview.item.height", &pResolved->fItemHeight);
	(void)__xuiListViewStyleFloat(pWidget, "listview.padding", &pResolved->fPadding);
	(void)__xuiListViewStyleFloat(pWidget, "listview.border.width", &pResolved->fBorderWidth);
	if ( pResolved->fItemHeight < 1.0f ) {
		pResolved->fItemHeight = XUI_LIST_VIEW_DEFAULT_ITEM_HEIGHT;
	}
}

static int* __xuiListViewSelectionArray(xui_list_view_data_t* pData, int* pCount)
{
	int* arrSelection;
	int iCount;

	if ( pCount != NULL ) {
		*pCount = 0;
	}
	if ( pData == NULL ) {
		return NULL;
	}
	arrSelection = pData->arrSelected;
	iCount = arrSelection ? pData->iItemCount : 0;
	if ( (pData->arrExternalSelected != NULL) && (pData->iExternalSelectedCount > 0) ) {
		arrSelection = pData->arrExternalSelected;
		iCount = pData->iExternalSelectedCount;
		if ( iCount > pData->iItemCount ) {
			iCount = pData->iItemCount;
		}
	}
	if ( pCount != NULL ) {
		*pCount = iCount;
	}
	return arrSelection;
}

static int __xuiListViewItemEnabledData(const xui_list_view_data_t* pData, int iIndex)
{
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) {
		return 0;
	}
	return (pData->arrEnabled == NULL) || pData->arrEnabled[iIndex];
}

static int __xuiListViewItemSelectedData(xui_list_view_data_t* pData, int iIndex)
{
	int* arrSelection;
	int iCount;

	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) {
		return 0;
	}
	if ( pData->iSelectionMode == XUI_SELECTION_SINGLE ) {
		return pData->iSelected == iIndex;
	}
	arrSelection = __xuiListViewSelectionArray(pData, &iCount);
	return (arrSelection != NULL) && (iIndex < iCount) && arrSelection[iIndex];
}

static void __xuiListViewClearSelectionArray(xui_list_view_data_t* pData)
{
	int* arrSelection;
	int iCount;

	arrSelection = __xuiListViewSelectionArray(pData, &iCount);
	if ( (arrSelection != NULL) && (iCount > 0) ) {
		memset(arrSelection, 0, (size_t)iCount * sizeof(int));
	}
}

static void __xuiListViewSetSelectionFlag(xui_list_view_data_t* pData, int iIndex, int bSelected)
{
	int* arrSelection;
	int iCount;

	arrSelection = __xuiListViewSelectionArray(pData, &iCount);
	if ( (arrSelection != NULL) && (iIndex >= 0) && (iIndex < iCount) ) {
		arrSelection[iIndex] = bSelected ? 1 : 0;
	}
}

static int __xuiListViewFirstSelected(xui_list_view_data_t* pData)
{
	int* arrSelection;
	int iCount;
	int i;

	if ( pData == NULL ) {
		return -1;
	}
	if ( pData->iSelectionMode == XUI_SELECTION_SINGLE ) {
		return __xuiListViewItemEnabledData(pData, pData->iSelected) ? pData->iSelected : -1;
	}
	arrSelection = __xuiListViewSelectionArray(pData, &iCount);
	if ( arrSelection == NULL ) {
		return -1;
	}
	for ( i = 0; i < iCount; i++ ) {
		if ( arrSelection[i] && __xuiListViewItemEnabledData(pData, i) ) {
			return i;
		}
	}
	return -1;
}

static int __xuiListViewSelectionMatchesOnly(xui_list_view_data_t* pData, int iIndex)
{
	int* arrSelection;
	int iCount;
	int i;

	if ( (pData == NULL) || (pData->iSelected != iIndex) ||
	     (pData->iFocus != iIndex) || (pData->iAnchor != iIndex) ) {
		return 0;
	}
	arrSelection = __xuiListViewSelectionArray(pData, &iCount);
	if ( (arrSelection == NULL) || (iCount < pData->iItemCount) ) {
		return 0;
	}
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( (arrSelection[i] != 0) != (i == iIndex) ) {
			return 0;
		}
	}
	return 1;
}

static int __xuiListViewSelectionMatchesRange(xui_list_view_data_t* pData,
	int iStart, int iEnd, int iFocus)
{
	int* arrSelection;
	int iCount;
	int i;

	if ( (pData == NULL) || (pData->iSelected != iFocus) || (pData->iFocus != iFocus) ) {
		return 0;
	}
	arrSelection = __xuiListViewSelectionArray(pData, &iCount);
	if ( (arrSelection == NULL) || (iCount < pData->iItemCount) ) {
		return 0;
	}
	for ( i = 0; i < pData->iItemCount; i++ ) {
		int bExpected = (i >= iStart) && (i <= iEnd) && __xuiListViewItemEnabledData(pData, i);
		if ( (arrSelection[i] != 0) != bExpected ) {
			return 0;
		}
	}
	return 1;
}

static void __xuiListViewSyncSingleSelection(xui_list_view_data_t* pData)
{
	__xuiListViewClearSelectionArray(pData);
	if ( __xuiListViewItemEnabledData(pData, pData->iSelected) ) {
		__xuiListViewSetSelectionFlag(pData, pData->iSelected, 1);
	} else {
		pData->iSelected = -1;
	}
}

static int __xuiListViewFindEnabled(const xui_list_view_data_t* pData, int iStart, int iStep)
{
	int i;

	if ( (pData == NULL) || (iStep == 0) ) {
		return -1;
	}
	for ( i = iStart; (i >= 0) && (i < pData->iItemCount); i += iStep ) {
		if ( __xuiListViewItemEnabledData(pData, i) ) {
			return i;
		}
	}
	return -1;
}

static int __xuiListViewFindNearestEnabled(const xui_list_view_data_t* pData, int iIndex, int iStep)
{
	int iResult;

	if ( pData == NULL ) {
		return -1;
	}
	if ( iIndex < 0 ) iIndex = 0;
	if ( iIndex >= pData->iItemCount ) iIndex = pData->iItemCount - 1;
	iResult = __xuiListViewFindEnabled(pData, iIndex, iStep);
	if ( iResult >= 0 ) {
		return iResult;
	}
	return __xuiListViewFindEnabled(pData, iIndex, -iStep);
}

static xui_rect_t __xuiListViewFrameRect(xui_widget pWidget, const xui_list_view_data_t* pData)
{
	xui_rect_t tRect;
	float fInset;

	tRect = xuiWidgetGetContentRect(pWidget);
	fInset = (pData != NULL && pData->fBorderWidth > 0.0f) ? pData->fBorderWidth : 0.0f;
	if ( fInset > 0.0f ) {
		tRect = xuiInternalInsetRect(tRect, fInset);
	}
	if ( tRect.fW < 0.0f ) tRect.fW = 0.0f;
	if ( tRect.fH < 0.0f ) tRect.fH = 0.0f;
	return xuiInternalSnapRect(tRect);
}

static int __xuiListViewApplyFrameStyle(xui_widget pWidget, xui_list_view_data_t* pData)
{
	xui_list_view_data_t tResolved;
	int iRet;

	(void)pWidget;
	if ( (pData == NULL) || (pData->pFrame == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiScrollFrameSetScrollbarMode(pData->pFrame, xuiScrollFrameGetScrollbarMode(pData->pFrame));
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetScrollbarPolicy(pData->pFrame, XUI_SCROLLBAR_POLICY_HIDDEN, XUI_SCROLLBAR_POLICY_AUTO);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetWheelAxis(pData->pFrame, XUI_WHEEL_AXIS_VERTICAL);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetWheelStep(pData->pFrame, pData->fItemHeight);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetContentDragEnabled(pData->pFrame, 0);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetMetrics(pData->pFrame, 8.0f, 18.0f, 0.0f);
	__xuiListViewResolve(pWidget, pData, &tResolved);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetColors(pData->pFrame, tResolved.iTrackColor, tResolved.iThumbColor, tResolved.iScrollbarHoverColor, tResolved.iScrollbarActiveColor, tResolved.iScrollbarFocusColor, tResolved.iScrollbarDisabledColor);
	return iRet;
}

static int __xuiListViewUpdateContentSizeForCount(xui_widget pWidget, xui_list_view_data_t* pData, int iCount)
{
	xui_rect_t tFrame;
	float fHeight;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pFrame == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tFrame = __xuiListViewFrameRect(pWidget, pData);
	fHeight = pData->fItemHeight * (float)iCount;
	iRet = xuiScrollFrameSetContentSize(pData->pFrame, __xuiListViewMaxFloat(0.0f, tFrame.fW), __xuiListViewMaxFloat(0.0f, fHeight));
	if ( iRet != XUI_OK ) return iRet;
	return xuiScrollFrameSetWheelStep(pData->pFrame, pData->fItemHeight);
}

static int __xuiListViewUpdateContentSize(xui_widget pWidget, xui_list_view_data_t* pData)
{
	return __xuiListViewUpdateContentSizeForCount(pWidget, pData, pData->iItemCount);
}

static int __xuiListViewInvalidateRows(xui_widget pWidget, xui_list_view_data_t* pData)
{
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->pViewport != NULL ) {
		iRet = xuiWidgetInvalidate(pData->pViewport, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
	}
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiListViewInvalidateLayoutRows(xui_widget pWidget, xui_list_view_data_t* pData)
{
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->pViewport != NULL ) {
		iRet = xuiWidgetInvalidate(pData->pViewport,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
	}
	return xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiListViewInvalidateViewportRow(xui_list_view_data_t* pData, int iIndex)
{
	xui_rect_t tViewport;
	xui_rect_t tRow;
	float fOffsetY;

	if ( (pData == NULL) || (pData->pViewport == NULL) || (pData->fItemHeight <= 0.0f) ) {
		return XUI_OK;
	}
	if ( (iIndex < 0) || (iIndex >= pData->iItemCount) ) {
		return XUI_OK;
	}
	tViewport = xuiWidgetGetRect(pData->pViewport);
	if ( (tViewport.fW <= 0.0f) || (tViewport.fH <= 0.0f) ) {
		return XUI_OK;
	}
	fOffsetY = 0.0f;
	(void)xuiScrollFrameGetOffset(pData->pFrame, NULL, &fOffsetY);
	tRow = __xuiListViewRowRect(0.0f, 0.0f, (float)tViewport.fW,
		pData->fItemHeight, iIndex, fOffsetY);
	if ( tRow.fY < 0 ) {
		tRow.fH += tRow.fY;
		tRow.fY = 0;
	}
	if ( tRow.fY + tRow.fH > tViewport.fH ) {
		tRow.fH = tViewport.fH - tRow.fY;
	}
	if ( tRow.fH <= 0.0f ) {
		return XUI_OK;
	}
	return xuiWidgetInvalidateRect(pData->pViewport, tRow, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiListViewInvalidateHoverRows(xui_widget pWidget, xui_list_view_data_t* pData, int iOldHover, int iNewHover)
{
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->pViewport == NULL ) {
		return __xuiListViewInvalidateRows(pWidget, pData);
	}
	iRet = __xuiListViewInvalidateViewportRow(pData, iOldHover);
	if ( iRet == XUI_OK ) {
		iRet = __xuiListViewInvalidateViewportRow(pData, iNewHover);
	}
	return iRet;
}

static uint32_t __xuiListViewState(xui_widget pWidget)
{
	uint32_t iState;

	iState = xuiWidgetGetInputState(pWidget);
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		iState |= XUI_WIDGET_STATE_DISABLED;
	}
	if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) {
		iState |= XUI_WIDGET_STATE_FOCUS;
	}
	return iState;
}

static int __xuiListViewSyncState(xui_widget pWidget)
{
	return xuiWidgetSetStateId(pWidget, __xuiListViewState(pWidget));
}

static void __xuiListViewNotifySelect(xui_widget pWidget, xui_list_view_data_t* pData, int iIndex)
{
	xui_list_view_select_proc onSelect;

	if ( (pWidget == NULL) || (pData == NULL) || (iIndex < 0) ) {
		return;
	}
	__xuiListViewIncrement(&pData->iSelectCount);
	onSelect = pData->onSelect;
	if ( onSelect != NULL ) XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onSelect, xui_list_view_select_proc, pData->pSelectUser, pWidget, iIndex);
}

static void __xuiListViewNotifyActivate(xui_widget pWidget, xui_list_view_data_t* pData, int iIndex, int iButton)
{
	if ( pWidget == NULL || pData == NULL || !__xuiListViewItemEnabledData(pData, iIndex) ) return;
	xui_list_view_activate_proc onActivate = pData->onActivate;
	if ( onActivate == NULL ) return;
	void* pUser = pData->pActivateUser;
	int iGeneration = pData->iChangeCount;
	uint64_t iPointerRevision = pData->iPointerRevision;
	xui_callback_snapshot_t tSnapshot = {0};
	if ( xuiInternalCallbackSnapshotBeginReported(pWidget, &pData->onActivate, &pUser, &tSnapshot) != XUI_OK ) return;
	if ( __xuiListViewWidgetAlive(pWidget, pData) && pData->iChangeCount == iGeneration &&
	     pData->iPointerRevision == iPointerRevision && pData->onActivate == onActivate && pData->pActivateUser == pUser )
		onActivate(pWidget, iIndex, iButton, pUser);
	(void)xuiInternalCallbackSnapshotEnd(&tSnapshot, XUI_OK);
}

static int __xuiListViewMoveFocus(xui_widget pWidget, xui_list_view_data_t* pData, int iIndex);

static int __xuiListViewRepeatSelection(xui_widget pWidget, xui_list_view_data_t* pData,
	int iIndex, int bNotify, int bRepeat, int iRangeStart, int iRangeEnd, int iStaleResult)
{
	if ( !bNotify || iIndex < 0 ) return XUI_OK;
	/* Input can return to the selected row after moving the focus independently. */
	if ( !bRepeat && !pData->bNotifyRepeatSelect ) return __xuiListViewMoveFocus(pWidget, pData, iIndex);
	uint64_t iVersion = pData->iSourceVersion;
	float fOffset = xuiListViewGetScroll(pWidget);
	int iRet = __xuiListViewMoveFocus(pWidget, pData, iIndex);
	if ( iRet == XUI_OK && !__xuiListViewSourceCurrent(pWidget, pData, iVersion) ) return iStaleResult;
	if ( iRet == XUI_OK &&
	     pData->iFocus == iIndex && pData->iSelected == iIndex &&
	     __xuiListViewItemSelectedData(pData, iIndex) && (bRepeat || pData->bNotifyRepeatSelect) ) {
		/* A changed offset can cancel thumb capture and run a selection-changing callback. */
		if ( iRangeStart >= 0 && fOffset != xuiListViewGetScroll(pWidget) &&
		     !__xuiListViewSelectionMatchesRange(pData, iRangeStart, iRangeEnd, iIndex) ) return XUI_OK;
		__xuiListViewNotifySelect(pWidget, pData, iIndex);
	}
	return iRet;
}

static int __xuiListViewRevealForWrite(xui_widget pWidget, xui_list_view_data_t* pData, int iIndex, int* pbCurrent)
{
	/* A thumb-cancel callback can replace the rows during the reveal. */
	uint64_t iVersion = pData->iSourceVersion;
	int iRet = xuiListViewEnsureVisible(pWidget, iIndex);
	*pbCurrent = iRet == XUI_OK && __xuiListViewSourceCurrent(pWidget, pData, iVersion);
	return iRet;
}

static int __xuiListViewSetSelectedInternal(xui_widget pWidget, xui_list_view_data_t* pData,
	int iIndex, int bNotify, int bRepeat, int iStaleResult)
{
	int iOld;
	int iRet;
	int bCurrent;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( !__xuiListViewItemEnabledData(pData, iIndex) ) {
		iIndex = -1;
	}
	iOld = pData->iSelected;
	if ( (iOld == iIndex) &&
	     (pData->iSelectionMode == XUI_SELECTION_SINGLE ||
	      (iIndex >= 0 && __xuiListViewItemSelectedData(pData, iIndex))) ) {
		return __xuiListViewRepeatSelection(pWidget, pData, iIndex, bNotify, bRepeat, -1, -1, iStaleResult);
	}
	iRet = __xuiListViewRevealForWrite(pWidget, pData, iIndex, &bCurrent);
	if ( !bCurrent ) return iRet == XUI_OK ? iStaleResult : iRet;
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewWidgetAlive(pWidget, pData) ) return XUI_OK;
	pData->iSelected = iIndex;
	pData->iFocus = iIndex;
	if ( iIndex >= 0 ) {
		pData->iAnchor = iIndex;
	}
	if ( pData->iSelectionMode == XUI_SELECTION_SINGLE || iIndex < 0 ) {
		__xuiListViewSyncSingleSelection(pData);
	} else {
		__xuiListViewSetSelectionFlag(pData, iIndex, 1);
	}
	if ( iOld != iIndex ) {
		__xuiListViewIncrement(&pData->iChangeCount);
	}
	if ( iOld != iIndex ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	}
	if ( bNotify && ((iOld != iIndex) || bRepeat || pData->bNotifyRepeatSelect) ) {
		__xuiListViewNotifySelect(pWidget, pData, iIndex);
	}
	return XUI_OK;
}

static int __xuiListViewSelectRange(xui_widget pWidget, xui_list_view_data_t* pData, int iFrom, int iTo, int bNotify)
{
	int iStart;
	int iEnd;
	int i;
	int iRet;
	int bCurrent;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( !__xuiListViewItemEnabledData(pData, iTo) ) {
		return XUI_OK;
	}
	if ( !__xuiListViewItemEnabledData(pData, iFrom) ) {
		iFrom = iTo;
	}
	iStart = (iFrom < iTo) ? iFrom : iTo;
	iEnd = (iFrom < iTo) ? iTo : iFrom;
	if ( __xuiListViewSelectionMatchesRange(pData, iStart, iEnd, iTo) ) {
		return __xuiListViewRepeatSelection(pWidget, pData, iTo, bNotify, 0, iStart, iEnd, XUI_OK);
	}
	iRet = __xuiListViewRevealForWrite(pWidget, pData, iTo, &bCurrent);
	if ( !bCurrent ) return iRet;
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewWidgetAlive(pWidget, pData) ) return XUI_OK;
	__xuiListViewClearSelectionArray(pData);
	for ( i = iStart; i <= iEnd; i++ ) {
		if ( __xuiListViewItemEnabledData(pData, i) ) {
			__xuiListViewSetSelectionFlag(pData, i, 1);
		}
	}
	pData->iSelected = iTo;
	pData->iFocus = iTo;
	__xuiListViewIncrement(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	if ( bNotify ) {
		__xuiListViewNotifySelect(pWidget, pData, iTo);
	}
	return XUI_OK;
}

static int __xuiListViewSelectIndexChecked(xui_widget pWidget, xui_list_view_data_t* pData,
	int iIndex, uint32_t iModifiers, int bNotify, int iStaleResult)
{
	int bCtrl;
	int bShift;
	int bSelected;
	int iRet;
	int bCurrent;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iSelectionMode == XUI_SELECTION_SINGLE ) {
		return __xuiListViewSetSelectedInternal(pWidget, pData, iIndex, bNotify, 0, iStaleResult);
	}
	if ( !__xuiListViewItemEnabledData(pData, iIndex) ) {
		return XUI_OK;
	}
	bCtrl = ((iModifiers & XUI_MOD_CTRL) != 0);
	bShift = ((iModifiers & XUI_MOD_SHIFT) != 0);
	if ( (pData->iSelectionMode == XUI_SELECTION_RANGE) && bShift && (pData->iAnchor >= 0) ) {
		return __xuiListViewSelectRange(pWidget, pData, pData->iAnchor, iIndex, bNotify);
	}
	if ( !bCtrl && __xuiListViewSelectionMatchesOnly(pData, iIndex) ) {
		return __xuiListViewRepeatSelection(pWidget, pData, iIndex, bNotify, 0, iIndex, iIndex, iStaleResult);
	}
	iRet = __xuiListViewRevealForWrite(pWidget, pData, iIndex, &bCurrent);
	if ( !bCurrent ) return iRet == XUI_OK ? iStaleResult : iRet;
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewWidgetAlive(pWidget, pData) ) return XUI_OK;
	if ( bCtrl ) {
		bSelected = __xuiListViewItemSelectedData(pData, iIndex);
		__xuiListViewSetSelectionFlag(pData, iIndex, !bSelected);
		pData->iSelected = bSelected ? __xuiListViewFirstSelected(pData) : iIndex;
		pData->iFocus = iIndex;
		pData->iAnchor = iIndex;
	} else {
		__xuiListViewClearSelectionArray(pData);
		__xuiListViewSetSelectionFlag(pData, iIndex, 1);
		pData->iSelected = iIndex;
		pData->iFocus = iIndex;
		pData->iAnchor = iIndex;
	}
	__xuiListViewIncrement(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	if ( bNotify ) {
		__xuiListViewNotifySelect(pWidget, pData, iIndex);
	}
	return XUI_OK;
}

static int __xuiListViewSelectIndex(xui_widget pWidget, xui_list_view_data_t* pData,
	int iIndex, uint32_t iModifiers, int bNotify)
{
	return __xuiListViewSelectIndexChecked(pWidget, pData, iIndex, iModifiers, bNotify, XUI_OK);
}

static int __xuiListViewMoveFocus(xui_widget pWidget, xui_list_view_data_t* pData, int iIndex)
{
	int iOldFocus;
	uint64_t iVersion;
	int iRet;
	int bCurrent;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiListViewItemEnabledData(pData, iIndex) ) return XUI_OK;
	iOldFocus = pData->iFocus;
	iVersion = pData->iSourceVersion;
	iRet = __xuiListViewRevealForWrite(pWidget, pData, iIndex, &bCurrent);
	if ( !bCurrent || iOldFocus == iIndex ||
	     pData->iFocus != iOldFocus ) return iRet;
	iRet = __xuiListViewInvalidateHoverRows(pWidget, pData, iOldFocus, iIndex);
	if ( iRet != XUI_OK || !__xuiListViewSourceCurrent(pWidget, pData, iVersion) ) return iRet;
	pData->iFocus = iIndex;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	return XUI_OK;
}

static int __xuiListViewSelectAll(xui_widget pWidget, xui_list_view_data_t* pData, int bNotify)
{
	int* arrSelection;
	int iCount;
	int i;
	int iNotifyIndex;
	int bChanged;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iSelectionMode == XUI_SELECTION_SINGLE ) return XUI_OK;
	arrSelection = __xuiListViewSelectionArray(pData, &iCount);
	if ( arrSelection == NULL ) return XUI_OK;
	bChanged = 0;
	for ( i = 0; i < iCount; i++ ) {
		int bSelected = __xuiListViewItemEnabledData(pData, i) ? 1 : 0;
		if ( arrSelection[i] != bSelected ) {
			bChanged = 1;
		}
	}
	if ( !bChanged ) return XUI_OK;
	iNotifyIndex = __xuiListViewItemEnabledData(pData, pData->iFocus) ? pData->iFocus :
		__xuiListViewFindEnabled(pData, 0, 1);
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewWidgetAlive(pWidget, pData) ) return XUI_OK;
	for ( i = 0; i < iCount; i++ ) {
		arrSelection[i] = __xuiListViewItemEnabledData(pData, i) ? 1 : 0;
	}
	pData->iSelected = iNotifyIndex;
	pData->iFocus = iNotifyIndex;
	if ( pData->iAnchor < 0 ) pData->iAnchor = iNotifyIndex;
	__xuiListViewIncrement(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	if ( bNotify && iNotifyIndex >= 0 ) __xuiListViewNotifySelect(pWidget, pData, iNotifyIndex);
	return XUI_OK;
}

static xui_rect_t __xuiListViewViewportRectLocal(xui_widget pWidget, const xui_list_view_data_t* pData)
{
	xui_rect_t tFrame;
	xui_rect_t tViewport;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pFrame == NULL) ) {
		return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	(void)pWidget;
	tFrame = xuiWidgetGetRect(pData->pFrame);
	tViewport = xuiScrollFrameGetViewportRect(pData->pFrame);
	tViewport.fX += tFrame.fX;
	tViewport.fY += tFrame.fY;
	return tViewport;
}

static int __xuiListViewPointInRect(xui_rect_t tRect, float fX, float fY)
{
	return (fX >= tRect.fX) && (fY >= tRect.fY) &&
	       (fX < (tRect.fX + tRect.fW)) && (fY < (tRect.fY + tRect.fH));
}

static xui_rect_t __xuiListViewRowRect(float fX, float fY, float fWidth,
	float fItemHeight, int iIndex, float fOffsetY)
{
	return xuiInternalRectFromFloatNearest(fX,
		fY + (float)iIndex * fItemHeight - fOffsetY, fWidth, fItemHeight);
}

static int __xuiListViewHitViewportY(xui_list_view_data_t* pData,
	float fLocalY, float fViewportHeight)
{
	xui_rect_t tRow;
	float fOffsetY;
	int iCandidate;
	int iIndex;
	int i;
	static const int arrDelta[] = {0, -1, 1};

	if ( (pData == NULL) || (pData->pFrame == NULL) || (pData->fItemHeight <= 0.0f) ||
	     (fLocalY < 0.0f) || (fLocalY >= fViewportHeight) ) {
		return -1;
	}
	fOffsetY = 0.0f;
	(void)xuiScrollFrameGetOffset(pData->pFrame, NULL, &fOffsetY);
	iCandidate = (int)((fLocalY + fOffsetY) / pData->fItemHeight);
	for ( i = 0; i < (int)(sizeof(arrDelta) / sizeof(arrDelta[0])); i++ ) {
		iIndex = iCandidate + arrDelta[i];
		if ( (iIndex < 0) || (iIndex >= pData->iItemCount) ) continue;
		tRow = __xuiListViewRowRect(0.0f, 0.0f, 1.0f,
			pData->fItemHeight, iIndex, fOffsetY);
		if ( (fLocalY >= tRow.fY) && (fLocalY < tRow.fY + tRow.fH) ) {
			return iIndex;
		}
	}
	return -1;
}

static int __xuiListViewHitWorld(xui_widget pWidget, xui_list_view_data_t* pData, float fX, float fY)
{
	xui_rect_t tViewportWorld;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pViewport == NULL) || (pData->fItemHeight <= 0.0f) ) {
		return -1;
	}
	tViewportWorld = xuiWidgetGetWorldRect(pData->pViewport);
	if ( !__xuiListViewPointInRect(xuiInternalWidgetVisibleWorldRect(pData->pViewport, tViewportWorld), fX, fY) ) {
		return -1;
	}
	return __xuiListViewHitViewportY(pData, fY - tViewportWorld.fY, tViewportWorld.fH);
}

static int __xuiListViewSetHover(xui_widget pWidget, xui_list_view_data_t* pData, int iHover)
{
	int iOldHover;
	int iRet;

	if ( (pData == NULL) || (pData->iHover == iHover) ) {
		return XUI_OK;
	}
	iOldHover = pData->iHover;
	iRet = __xuiListViewInvalidateHoverRows(pWidget, pData, iOldHover, iHover);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewWidgetAlive(pWidget, pData) ) return XUI_OK;
	pData->iHover = iHover;
	return XUI_OK;
}

static int __xuiListViewPointerMove(xui_widget pWidget, xui_list_view_data_t* pData, const xui_event_t* pEvent)
{
	int iHover;

	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) {
		return XUI_OK;
	}
	iHover = xuiWidgetGetEffectiveEnabled(pWidget) ?
		__xuiListViewHitWorld(pWidget, pData, pEvent->fX, pEvent->fY) : -1;
	return __xuiListViewSetHover(pWidget, pData, iHover);
}

static int __xuiListViewPointerDown(xui_widget pWidget, xui_list_view_data_t* pData, const xui_event_t* pEvent)
{
	int iIndex;
	int iRet;
	uint64_t iSourceVersion;
	uint64_t iPointerRevision;

	if ( (pEvent == NULL) || (pEvent->iButton != XUI_POINTER_BUTTON_LEFT) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) {
		return XUI_OK;
	}
	__xuiListViewCancelDoubleClick(pData);
	iPointerRevision = pData->iPointerRevision;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		return XUI_OK;
	}
	iIndex = __xuiListViewHitWorld(pWidget, pData, pEvent->fX, pEvent->fY);
	if ( iIndex < 0 ) {
		return XUI_OK;
	}
	iSourceVersion = pData->iSourceVersion;
	iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewSourceCurrent(pWidget, pData, iSourceVersion) ) return XUI_EVENT_DISPATCH_STOP;
	if ( !__xuiListViewItemEnabledData(pData, iIndex) ) {
		return XUI_EVENT_DISPATCH_STOP;
	}
	iRet = __xuiListViewSetHover(pWidget, pData, iIndex);
	if ( iRet == XUI_OK && !__xuiListViewSourceCurrent(pWidget, pData, iSourceVersion) )
		return XUI_EVENT_DISPATCH_STOP;
	uint32_t modifiers = pEvent->iModifiers;
#if XUI_ENABLE_MULTI_SELECT || XUI_ENABLE_TRANSFER
	if (pData->bCheckList) modifiers |= XUI_MOD_CTRL;
#endif
	if ( iRet == XUI_OK ) iRet = __xuiListViewSelectIndex(pWidget, pData, iIndex, modifiers, 1);
	if ( iRet != XUI_OK ) return iRet;
	if ( pEvent->iClickCount == 2 && __xuiListViewSourceCurrent(pWidget, pData, iSourceVersion) &&
	     pData->iPointerRevision == iPointerRevision ) {
		pData->tDoubleClick = (xui_list_view_double_click_t){pEvent->iPointerId, pEvent->iPointerType,
			pEvent->fX, pEvent->fY, iIndex, true};
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiListViewDoubleClick(xui_widget pWidget, xui_list_view_data_t* pData, const xui_event_t* pEvent)
{
	int iIndex;
	int iRet;
	uint64_t iSourceVersion;
	uint64_t iPointerRevision;

	if ( (pEvent == NULL) || (pEvent->iButton != XUI_POINTER_BUTTON_LEFT) ||
	     (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) return XUI_OK;
	/* Routed double-clicks follow their second down, which already applied selection. */
	if ( pEvent->iClickCount == 2 ) {
		xui_list_view_double_click_t tClick = pData->tDoubleClick;
		if ( !tClick.bPending || tClick.iPointerId != pEvent->iPointerId || tClick.iPointerType != pEvent->iPointerType ||
		     tClick.iX != pEvent->fX || tClick.iY != pEvent->fY ) return XUI_OK;
		pData->tDoubleClick.bPending = false;
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) || pData->pViewport == NULL ||
		     !__xuiListViewPointInRect(xuiInternalWidgetVisibleWorldRect(pData->pViewport,
			     xuiWidgetGetWorldRect(pData->pViewport)), pEvent->fX, pEvent->fY) ) return XUI_OK;
		__xuiListViewNotifyActivate(pWidget, pData, tClick.iIndex, XUI_POINTER_BUTTON_LEFT);
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) return XUI_OK;
	iIndex = __xuiListViewHitWorld(pWidget, pData, pEvent->fX, pEvent->fY);
	if ( (iIndex < 0) || !__xuiListViewItemEnabledData(pData, iIndex) ) return XUI_OK;
	iSourceVersion = pData->iSourceVersion;
	iPointerRevision = pData->iPointerRevision;
	iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewSourceCurrent(pWidget, pData, iSourceVersion) ) return XUI_EVENT_DISPATCH_STOP;
	iRet = __xuiListViewSetHover(pWidget, pData, iIndex);
	if ( iRet == XUI_OK && !__xuiListViewSourceCurrent(pWidget, pData, iSourceVersion) )
		return XUI_EVENT_DISPATCH_STOP;
	if ( iRet == XUI_OK ) iRet = __xuiListViewSelectIndex(pWidget, pData, iIndex, pEvent->iModifiers, 1);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewSourceCurrent(pWidget, pData, iSourceVersion) || pData->iPointerRevision != iPointerRevision )
		return XUI_EVENT_DISPATCH_STOP;
	__xuiListViewNotifyActivate(pWidget, pData, iIndex, XUI_POINTER_BUTTON_LEFT);
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiListViewKeyboardIndex(xui_list_view_data_t* pData)
{
	if ( __xuiListViewItemEnabledData(pData, pData->iFocus) ) return pData->iFocus;
	if ( __xuiListViewItemEnabledData(pData, pData->iSelected) ) return pData->iSelected;
	return __xuiListViewFirstSelected(pData);
}

static int __xuiListViewContextMenu(xui_widget pWidget, xui_list_view_data_t* pData, const xui_event_t* pEvent)
{
	xui_list_view_context_proc onContext;
	void* pContextUser;
	int iIndex;
	int iRet;
	float fX;
	float fY;
	xui_rect_t tAnchor = {0};

	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) || !xuiWidgetGetEffectiveEnabled(pWidget) ) return XUI_OK;
	bool bKeyboard = pEvent->iKey == XUI_KEY_CONTEXT_MENU;
	iIndex = bKeyboard ? -1 : __xuiListViewHitWorld(pWidget, pData, pEvent->fX, pEvent->fY);
	xui_context pContext = xuiWidgetGetContext(pWidget);
	iRet = xuiSetFocusWidget(pContext, pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewWidgetAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
	if ( bKeyboard ) {
		iIndex = __xuiListViewKeyboardIndex(pData);
		if ( iIndex >= 0 && pData->onContext != NULL ) {
			uint64_t iVersion = pData->iSourceVersion;
			iRet = xuiListViewEnsureVisible(pWidget, iIndex);
			if ( iRet != XUI_OK ) return iRet;
			/* Revealing the row may cancel capture and run a focus-changing callback. */
			if ( !__xuiListViewSourceCurrent(pWidget, pData, iVersion) ||
			     xuiGetFocusWidget(pContext) != pWidget || !xuiWidgetGetEffectiveEnabled(pWidget) ||
			     !xuiWidgetGetEffectiveVisible(pWidget) ||
			     __xuiListViewKeyboardIndex(pData) != iIndex ) return XUI_EVENT_DISPATCH_STOP;
		}
		xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
		tAnchor = (iIndex >= 0) ? xuiListViewGetItemRect(pWidget, iIndex) : tWorld;
		if ( iIndex >= 0 ) {
			tAnchor.fX += tWorld.fX;
			tAnchor.fY += tWorld.fY;
		}
	}
	xuiInternalContextMenuPoint(pEvent, tAnchor, &fX, &fY);
	if ( iIndex >= 0 && __xuiListViewItemEnabledData(pData, iIndex) ) {
		iRet = __xuiListViewSetHover(pWidget, pData, iIndex);
		if ( iRet != XUI_OK ) return iRet;
		if ( !bKeyboard && !__xuiListViewItemSelectedData(pData, iIndex) ) {
			iRet = __xuiListViewSelectIndex(pWidget, pData, iIndex, 0u, 1);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiListViewWidgetAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
			iIndex = __xuiListViewItemEnabledData(pData, pData->iFocus) ? pData->iFocus : -1;
		}
	} else {
		iIndex = -1;
	}
	onContext = pData->onContext;
	pContextUser = pData->pContextUser;
	if ( onContext != NULL ) return __xuiOwnedInvoke_xuiListViewSetContextMenu(pWidget,pData,onContext,pContextUser ,iIndex,fX,fY);
	return XUI_OK;
}

static int __xuiListViewMoveKeyboard(xui_widget pWidget, xui_list_view_data_t* pData, int iTarget, uint32_t iModifiers)
{
#if XUI_ENABLE_MULTI_SELECT || XUI_ENABLE_TRANSFER
	if (pData->bCheckList) iModifiers |= XUI_MOD_CTRL;
#endif
	if ( !__xuiListViewItemEnabledData(pData, iTarget) ) {
		return XUI_OK;
	}
	if ( (pData->iSelectionMode == XUI_SELECTION_RANGE) &&
	     ((iModifiers & XUI_MOD_SHIFT) != 0) &&
	     (pData->iAnchor >= 0) ) {
		return __xuiListViewSelectRange(pWidget, pData, pData->iAnchor, iTarget, 1);
	}
	if ( (iModifiers & XUI_MOD_CTRL) != 0 ) {
		return __xuiListViewMoveFocus(pWidget, pData, iTarget);
	}
	return __xuiListViewSelectIndex(pWidget, pData, iTarget, 0, 1);
}

static int __xuiListViewKeyDown(xui_widget pWidget, xui_list_view_data_t* pData, const xui_event_t* pEvent)
{
	xui_rect_t tViewport;
	int iCurrent;
	int iTarget;
	int iRows;
	int iRet;

	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_BUBBLE) || !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		return XUI_OK;
	}
	iCurrent = __xuiListViewKeyboardIndex(pData);
	switch ( pEvent->iKey ) {
	case 'A':
	case 'a':
		if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0 &&
		     pData->iSelectionMode != XUI_SELECTION_SINGLE ) {
			iRet = __xuiListViewSelectAll(pWidget, pData, 1);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		break;
	case XUI_KEY_UP:
	case XUI_KEY_DOWN: {
		int iStep = pEvent->iKey == XUI_KEY_UP ? -1 : 1;
		iTarget = (iCurrent >= 0) ? __xuiListViewFindEnabled(pData, iCurrent + iStep, iStep) : __xuiListViewFindEnabled(pData, 0, 1);
		if ( iTarget >= 0 ) {
			iRet = __xuiListViewMoveKeyboard(pWidget, pData, iTarget, pEvent->iModifiers);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		if ( iCurrent >= 0 ) {
			float fBefore = xuiListViewGetScroll(pWidget);
			iRet = xuiListViewEnsureVisible(pWidget, iCurrent);
			if ( iRet != XUI_OK ) return iRet;
			if ( __xuiListViewWidgetAlive(pWidget, pData) && fBefore != xuiListViewGetScroll(pWidget) )
				return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	}
	case XUI_KEY_PAGE_UP:
		tViewport = xuiListViewGetViewportRect(pWidget);
		iRows = (pData->fItemHeight > 0.0f) ? (int)(tViewport.fH / pData->fItemHeight) : 1;
		if ( iRows < 1 ) iRows = 1;
		iTarget = (iCurrent >= 0) ? __xuiListViewFindNearestEnabled(pData, iCurrent - iRows, -1) : __xuiListViewFindEnabled(pData, 0, 1);
		if ( iTarget >= 0 ) {
			iRet = __xuiListViewMoveKeyboard(pWidget, pData, iTarget, pEvent->iModifiers);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		break;
	case XUI_KEY_PAGE_DOWN:
		tViewport = xuiListViewGetViewportRect(pWidget);
		iRows = (pData->fItemHeight > 0.0f) ? (int)(tViewport.fH / pData->fItemHeight) : 1;
		if ( iRows < 1 ) iRows = 1;
		iTarget = (iCurrent >= 0) ? __xuiListViewFindNearestEnabled(pData, iCurrent + iRows, 1) : __xuiListViewFindEnabled(pData, 0, 1);
		if ( iTarget >= 0 ) {
			iRet = __xuiListViewMoveKeyboard(pWidget, pData, iTarget, pEvent->iModifiers);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		break;
	case XUI_KEY_HOME:
		iTarget = __xuiListViewFindEnabled(pData, 0, 1);
		if ( iTarget >= 0 ) {
			iRet = __xuiListViewMoveKeyboard(pWidget, pData, iTarget, pEvent->iModifiers);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		break;
	case XUI_KEY_END:
		iTarget = __xuiListViewFindEnabled(pData, pData->iItemCount - 1, -1);
		if ( iTarget >= 0 ) {
			iRet = __xuiListViewMoveKeyboard(pWidget, pData, iTarget, pEvent->iModifiers);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		break;
	case XUI_KEY_ENTER:
		iTarget = __xuiListViewItemEnabledData(pData, pData->iFocus) ? pData->iFocus : pData->iSelected;
		if ( __xuiListViewItemEnabledData(pData, iTarget) ) {
			if ( pData->onActivate != NULL ) {
				__xuiListViewNotifyActivate(pWidget, pData, iTarget, XUI_POINTER_BUTTON_LEFT);
				return XUI_EVENT_DISPATCH_STOP;
			}
			iRet = __xuiListViewSetSelectedInternal(pWidget, pData, iTarget, 1, 1, XUI_OK);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		break;
	case XUI_KEY_SPACE:
		iTarget = __xuiListViewItemEnabledData(pData, pData->iFocus) ?
			pData->iFocus : pData->iSelected;
#if XUI_ENABLE_MULTI_SELECT || XUI_ENABLE_TRANSFER
		if (pData->bCheckList && __xuiListViewItemEnabledData(pData, iTarget)) {
			if (pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) return XUI_EVENT_DISPATCH_STOP;
			iRet = __xuiListViewSelectIndex(pWidget, pData, iTarget, XUI_MOD_CTRL, 1);
			return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
#endif
		if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0 &&
		     pData->iSelectionMode != XUI_SELECTION_SINGLE &&
		     __xuiListViewItemEnabledData(pData, iTarget) ) {
			iRet = __xuiListViewSelectIndex(pWidget, pData, iTarget, XUI_MOD_CTRL, 1);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		if ( __xuiListViewItemEnabledData(pData, iTarget) ) {
			iRet = __xuiListViewSelectIndex(pWidget, pData, iTarget,
				pEvent->iModifiers & XUI_MOD_SHIFT, 1);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiListViewEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_list_view_data_t* pData;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_MOVE:
		return __xuiListViewPointerMove(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_LEAVE:
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		return __xuiListViewSetHover(pWidget, pData, -1);
	case XUI_EVENT_POINTER_DOWN:
		return __xuiListViewPointerDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_DOUBLE_CLICK:
		return __xuiListViewDoubleClick(pWidget, pData, pEvent);
	case XUI_EVENT_CONTEXT_MENU:
		return __xuiListViewContextMenu(pWidget, pData, pEvent);
	case XUI_EVENT_KEY_DOWN:
		return __xuiListViewKeyDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_WHEEL:
		if ( pEvent->iPhase != XUI_EVENT_PHASE_CAPTURE ) {
			return __xuiListViewSetHover(pWidget, pData, -1);
		}
		return XUI_OK;
	case XUI_EVENT_FOCUS:
	case XUI_EVENT_BLUR:
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		if ( pEvent->iType != XUI_EVENT_FOCUS ) __xuiListViewCancelDoubleClick(pData);
		if ( pEvent->iType == XUI_EVENT_ENABLED_CHANGED && pData->pFrame != NULL ) {
			iRet = xuiWidgetSetEnabled(pData->pFrame, xuiWidgetGetEffectiveEnabled(pWidget));
			if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) return iRet;
		}
		iRet = __xuiListViewSyncState(pWidget);
		if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) return iRet;
		return __xuiListViewInvalidateRows(pWidget, pData);
	case XUI_EVENT_BOUNDS_CHANGED:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		iRet = __xuiListViewUpdateContentSize(pWidget, pData);
		if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) return iRet;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
		return XUI_OK;
	default:
		break;
	}
	return XUI_OK;
}

static void __xuiListViewFrameChanged(xui_widget pFrame, float fOffsetX, float fOffsetY, void* pUser)
{
	xui_widget pWidget;
	xui_list_view_data_t* pData;

	(void)pFrame;
	(void)fOffsetX;
	(void)fOffsetY;
	pWidget = (xui_widget)pUser;
	pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) {
		return;
	}
	pData->iHover = -1;
	__xuiListViewIncrement(&pData->iChangeCount);
	if ( __xuiListViewInvalidateRows(pWidget, pData) == XUI_OK &&
	     __xuiListViewWidgetAlive(pWidget, pData) ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	}
}

static int __xuiListViewContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_list_view_data_t* pData;
	xui_list_view_data_t tResolved;
	float fRows;

	(void)tConstraint;
	pData = (xui_list_view_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiListViewResolve(pWidget, pData, &tResolved);
	fRows = (float)((pData->iItemCount > 0 && pData->iItemCount < XUI_LIST_VIEW_DEFAULT_ROWS) ? pData->iItemCount : XUI_LIST_VIEW_DEFAULT_ROWS);
	if ( fRows < 3.0f ) {
		fRows = 3.0f;
	}
	pSize->fX = xuiInternalSnapSize(XUI_LIST_VIEW_DEFAULT_WIDTH);
	pSize->fY = xuiInternalSnapSize((tResolved.fItemHeight * fRows) + tResolved.fBorderWidth * 2.0f);
	return XUI_OK;
}

static int __xuiListViewPrepare(xui_widget pWidget, void* pUser)
{
	xui_list_view_data_t* pData;
	xui_list_view_data_t tResolved;
	xui_thickness_t tOldMargin;
	xui_thickness_t tMargin;
	int iRet;

	pData = (xui_list_view_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) || (pData->pFrame == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiListViewResolve(pWidget, pData, &tResolved);
	if ( (double)pData->iItemCount * (double)tResolved.fItemHeight >
	     (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	/* Context font invalidation marks the host; the viewport owns the row cache. */
	if ( pData->pFont == NULL && (pWidget->iDirtyFlags & XUI_WIDGET_DIRTY_LAYOUT) != 0 ) {
		iRet = xuiInternalWidgetInvalidatePaintIfNeeded(pData->pViewport);
		if ( iRet != XUI_OK ) return iRet;
	}
	tOldMargin = xuiWidgetGetMargin(pData->pFrame);
	tMargin = (xui_thickness_t){tResolved.fBorderWidth, tResolved.fBorderWidth, tResolved.fBorderWidth, tResolved.fBorderWidth};
	iRet = xuiWidgetSetMargin(pData->pFrame, tMargin);
	if ( iRet == XUI_OK ) iRet = __xuiListViewApplyFrameStyle(pWidget, &tResolved);
	if ( iRet != XUI_OK ) {
		(void)xuiWidgetSetMargin(pData->pFrame, tOldMargin);
		(void)__xuiListViewApplyFrameStyle(pWidget, pData);
		return iRet;
	}
	pData->fItemHeight = tResolved.fItemHeight;
	pData->fPadding = tResolved.fPadding;
	pData->fBorderWidth = tResolved.fBorderWidth;
	return XUI_OK;
}

static int __xuiListViewLayoutComplete(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	xui_list_view_data_t* pData;
	int iRet;

	(void)tContentRect;
	pData = (xui_list_view_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) || (pData->pFrame == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiListViewUpdateContentSize(pWidget, pData);
	return iRet;
}

static int __xuiListViewDrawRectFill(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( __xuiListViewAlpha(iColor) == 0 ) {
		return XUI_OK;
	}
	return xuiInternalDrawRectFill(pDraw, tRect, iColor);
}

static int __xuiListViewDrawRectStroke(xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (fWidth <= 0.0f) || (__xuiListViewAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return xuiInternalDrawRectStroke(pDraw, tRect, fWidth, iColor);
}

static int __xuiListViewPreparePaint(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	xui_list_view_data_t tResolved;
	int iRet;
	if ( pData == NULL || pData->pFrame == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bPaintStylePrepared && pData->iPreparedStyleHash == xuiWidgetGetStyleHash(pWidget) ) return XUI_OK;
	__xuiListViewResolve(pWidget, pData, &tResolved);
	iRet = xuiScrollFrameSetColors(pData->pFrame, tResolved.iTrackColor, tResolved.iThumbColor, tResolved.iScrollbarHoverColor, tResolved.iScrollbarActiveColor, tResolved.iScrollbarFocusColor, tResolved.iScrollbarDisabledColor);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalWidgetInvalidatePaintIfNeeded(pData->pViewport);
	if ( iRet != XUI_OK ) return iRet;
	pData->iPreparedStyleHash = xuiWidgetGetStyleHash(pWidget);
	pData->bPaintStylePrepared = 1;
	return XUI_OK;
}

static int __xuiListViewCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_list_view_data_t* pData;
	xui_list_view_data_t tResolved;
	xui_rect_t tRect;
	int bFocused;
	int iRet;

	(void)iStateId;
	(void)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiListViewResolve(pWidget, pData, &tResolved);
	tRect = xuiWidgetGetRect(pWidget);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	tRect = xuiInternalSnapRect(tRect);
	iRet = __xuiListViewDrawRectFill(pDraw, tRect, tResolved.iBackgroundColor);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiListViewDrawRectStroke(pDraw, tRect, tResolved.fBorderWidth, tResolved.iBorderColor);
	if ( iRet != XUI_OK ) return iRet;
	bFocused = ((xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget) && xuiWidgetGetEffectiveEnabled(pWidget)) ? 1 : 0;
	if ( bFocused ) {
		iRet = __xuiListViewDrawRectStroke(pDraw, tRect, tResolved.fBorderWidth, tResolved.iFocusColor);
	}
	return iRet;
}

static int __xuiListViewViewportRender(xui_widget pViewport, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_widget pWidget;
	xui_list_view_data_t* pData;
	xui_list_view_data_t tResolved;
	xui_list_view_item_proc onRenderItem;
	void* pRenderItemUser;
	xui_rect_t tRect;
	xui_rect_t tRow;
	xui_rect_t tFill;
	xui_rect_t tText;
	float fOffsetY;
	float fViewportW;
	float fViewportH;
	int iStart;
	int i;
	int iState;
	int iHandled;
	int iRet;
	int iGeneration;
	uint32_t iTextColor;

	(void)iStateId;
	pWidget = (xui_widget)pUser;
	pData = __xuiListViewGetData(pWidget);
	if ( (pViewport == NULL) || (pData == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiListViewResolve(pWidget, pData, &tResolved);
	tRect = xuiWidgetGetRect(pViewport);
	fViewportW = __xuiListViewMaxFloat(0.0f, tRect.fW);
	fViewportH = __xuiListViewMaxFloat(0.0f, tRect.fH);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	tRect = xuiInternalSnapRect(tRect);
	iRet = xuiInternalDrawRectFill(pDraw, tRect, tResolved.iBackgroundColor);
	if ( iRet != XUI_OK ) return iRet;
	if ( (pData->iItemCount <= 0) || (tResolved.fItemHeight <= 0.0f) || fViewportW <= 0 || fViewportH <= 0 ) {
		return XUI_OK;
	}
	fOffsetY = 0.0f;
	(void)xuiScrollFrameGetOffset(pData->pFrame, NULL, &fOffsetY);
	double fFirst = (double)fOffsetY / tResolved.fItemHeight;
	iStart = fFirst >= pData->iItemCount ? pData->iItemCount : (int)fFirst;
	/* Include the preceding candidate for rounded row edges, but invoke only visible rows. */
	if ( iStart > 0 ) --iStart;
	for ( i = iStart; i < pData->iItemCount; i++ ) {
		tRow = __xuiListViewRowRect(0.0f, 0.0f, fViewportW,
			tResolved.fItemHeight, i, fOffsetY);
		if ( tRow.fY >= fViewportH ) break;
		if ( tRow.fW <= 0 || tRow.fH <= 0 || tRow.fY + tRow.fH <= 0 ) continue;
		iState = 0;
		if ( __xuiListViewItemSelectedData(pData, i) ) iState |= XUI_LIST_ITEM_SELECTED;
		if ( pData->iHover == i ) iState |= XUI_LIST_ITEM_HOVER;
		if ( !__xuiListViewItemEnabledData(pData, i) || !xuiWidgetGetEffectiveEnabled(pWidget) ) iState |= XUI_LIST_ITEM_DISABLED;
		if ( pData->iFocus == i ) iState |= XUI_LIST_ITEM_FOCUS;
		if ( pData->onRenderItem != NULL ) {
			onRenderItem = pData->onRenderItem;
			pRenderItemUser = pData->pRenderItemUser;
			iGeneration = pData->iChangeCount;
			xui_callback_snapshot_t tSnapshot = {0};
			iRet = xuiInternalCallbackSnapshotBeginReturned(pWidget, &pData->onRenderItem, &pRenderItemUser, &tSnapshot);
			if ( iRet != XUI_OK ) return iRet;
			iHandled = 0;
			if ( pData->iChangeCount == iGeneration && pData->onRenderItem == onRenderItem &&
			     pData->pRenderItemUser == pRenderItemUser )
				iHandled = onRenderItem(pWidget, i, pDraw, tRow, iState, pRenderItemUser);
			iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, iHandled < 0 ? iHandled : XUI_OK);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiListViewWidgetAlive(pWidget, pData) ) return XUI_OK;
			if ( pData->iChangeCount != iGeneration || pData->onRenderItem != onRenderItem ||
			     pData->pRenderItemUser != pRenderItemUser ) return XUI_OK;
			if ( iHandled ) continue;
			tResolved.pFont = __xuiListViewResolveFont(pWidget, pData);
		}
		if ( (iState & XUI_LIST_ITEM_SELECTED) != 0 ) {
			tFill = xuiInternalRectFromFloatNearest((float)tRow.fX + 3.0f,
				(float)tRow.fY + 2.0f, __xuiListViewMaxFloat(1.0f, (float)tRow.fW - 6.0f),
				__xuiListViewMaxFloat(1.0f, (float)tRow.fH - 4.0f));
			iRet = __xuiListViewDrawRectFill(pDraw, tFill, tResolved.iSelectedColor);
			if ( iRet != XUI_OK ) return iRet;
		} else if ( (iState & XUI_LIST_ITEM_HOVER) != 0 ) {
			tFill = xuiInternalRectFromFloatNearest((float)tRow.fX + 3.0f,
				(float)tRow.fY + 2.0f, __xuiListViewMaxFloat(1.0f, (float)tRow.fW - 6.0f),
				__xuiListViewMaxFloat(1.0f, (float)tRow.fH - 4.0f));
			iRet = __xuiListViewDrawRectFill(pDraw, tFill, tResolved.iHoverColor);
			if ( iRet != XUI_OK ) return iRet;
		} else if ( __xuiListViewAlpha(tResolved.iRowColor) != 0 ) {
			iRet = xuiInternalDrawRectFill(pDraw, tRow, tResolved.iRowColor);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( ((iState & XUI_LIST_ITEM_FOCUS) != 0) &&
		     (xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget) &&
		     ((iState & XUI_LIST_ITEM_DISABLED) == 0) ) {
			tFill = xuiInternalRectFromFloatNearest((float)tRow.fX + 3.0f,
				(float)tRow.fY + 2.0f, __xuiListViewMaxFloat(1.0f, (float)tRow.fW - 6.0f),
				__xuiListViewMaxFloat(1.0f, (float)tRow.fH - 4.0f));
			iRet = __xuiListViewDrawRectStroke(pDraw, tFill, 1.0f, tResolved.iFocusColor);
			if ( iRet != XUI_OK ) return iRet;
		}
		iTextColor = ((iState & XUI_LIST_ITEM_DISABLED) != 0) ? tResolved.iDisabledTextColor : tResolved.iTextColor;
		if ( (iState & XUI_LIST_ITEM_SELECTED) != 0 ) {
			iTextColor = tResolved.iSelectedTextColor;
		}
		if ( (tResolved.pFont != NULL) && (__xuiListViewAlpha(iTextColor) != 0) ) {
			tText = xuiInternalRectFromFloatNearest((float)tRow.fX + tResolved.fPadding,
				(float)tRow.fY, __xuiListViewMaxFloat(1.0f,
				(float)tRow.fW - tResolved.fPadding * 2.0f), (float)tRow.fH);
			xui_list_view_text_result_t tLabel;
			iRet = __xuiListViewReadText(pWidget, pData, i, &tLabel);
			if ( iRet != XUI_OK ) return iRet;
			if ( !tLabel.bCurrent ) {
				__xuiListViewTextRelease(&tLabel);
				return XUI_OK;
			}
			if ( pData->bVirtualItems ) {
				tResolved.pFont = __xuiListViewResolveFont(pWidget, pData);
			}
			if ( tResolved.pFont != NULL )
				iRet = xuiInternalDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=tResolved.pFont, .sText=__xuiListViewText(tLabel.sText), .iTextSize=tLabel.iSize, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, tText, iTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
			__xuiListViewTextRelease(&tLabel);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static void __xuiListViewDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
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

static void __xuiListViewDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiListViewInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOUBLE_CLICK, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_CONTEXT_MENU, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_WHEEL, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BOUNDS_CHANGED, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiListViewEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiListViewEvent, NULL);
	return iRet;
}

static uint64_t __xuiListViewAccessibleRowId(const xui_list_view_data_t* pData, int iRow)
{
	return (pData->iSourceVersion << 32) | ((uint32_t)iRow + 2u);
}

static int __xuiListViewAccessibleRowIndex(const xui_list_view_data_t* pData, uint64_t iId)
{
	uint32_t iSlot = (uint32_t)iId;
	if ( (iId >> 32) != pData->iSourceVersion || iSlot < 2u || iSlot - 2u >= (uint32_t)pData->iItemCount ) return -1;
	return (int)(iSlot - 2u);
}

static int __xuiListViewAccessibleCount(xui_widget pWidget, void* pUser)
{
	xui_list_view_data_t* pData = (xui_list_view_data_t*)pUser;

	(void)pWidget;
	if ( pData == NULL || pData->iItemCount >= 0x7ffffffe ) return 0;
	return pData->iItemCount + 1;
}

static int __xuiListViewAccessibleFocus(xui_widget pWidget,
	uint64_t* pNodeId, void* pUser)
{
	xui_list_view_data_t* pData = (xui_list_view_data_t*)pUser;

	if ( pData == NULL || pNodeId == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pNodeId = 1;
	if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget &&
	     pData->iFocus >= 0 && pData->iFocus < pData->iItemCount ) {
		*pNodeId = __xuiListViewAccessibleRowId(pData, pData->iFocus);
	}
	return XUI_OK;
}

static int __xuiListViewAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_list_view_data_t* pData = (xui_list_view_data_t*)pUser;
	xui_rect_t tWorld;
	xui_rect_t tViewport;
	xui_rect_t tItem;
	size_t iTextSize;
	int iItem;

	if ( pData == NULL || pNode == NULL || iIndex < 0 || iIndex > pData->iItemCount ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iIndex == 0 ) {
		pNode->iId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_LIST;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
			xuiWidgetGetAccessibleName(pWidget) : "List";
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		pNode->tBounds = xuiInternalWidgetVisibleWorldRect(pWidget, xuiWidgetGetWorldRect(pWidget));
		if ( pNode->tBounds.fW <= 0 || pNode->tBounds.fH <= 0 ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
		if ( pData->iSelectionMode != XUI_SELECTION_SINGLE ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_MULTISELECTABLE;
		}
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		}
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		pNode->iRowCount = pData->iItemCount;
		pNode->iColumnCount = 1;
		return XUI_OK;
	}
	iItem = iIndex - 1;
	pNode->iId = __xuiListViewAccessibleRowId(pData, iItem);
	pNode->iParentId = 1;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_LIST_ITEM;
	xui_list_view_text_result_t tLabel;
	int iRet = __xuiListViewReadText(pWidget, pData, iItem, &tLabel);
	if ( iRet != XUI_OK ) return iRet;
	if ( !tLabel.bCurrent ) {
		__xuiListViewTextRelease(&tLabel);
		return XUI_ERROR_INVALID_STATE;
	}
	if ( tLabel.sText != NULL && tLabel.iSize != 0 && tLabel.sText[0] != '\0' ) {
		iTextSize = tLabel.iSize < 0 ? strlen(tLabel.sText) : (size_t)tLabel.iSize;
		if ( iTextSize >= sizeof(pData->sAccessibleName) ) {
			iTextSize = sizeof(pData->sAccessibleName) - 1u;
		}
		memcpy(pData->sAccessibleName, tLabel.sText, iTextSize);
		pData->sAccessibleName[iTextSize] = '\0';
		xuiInternalUtf8TrimIncomplete(pData->sAccessibleName);
	} else {
		snprintf(pData->sAccessibleName, sizeof(pData->sAccessibleName), "Item %d", iItem + 1);
		pData->sAccessibleName[sizeof(pData->sAccessibleName) - 1u] = '\0';
	}
	__xuiListViewTextRelease(&tLabel);
	pNode->sName = pData->sAccessibleName;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tItem = xuiListViewGetItemRect(pWidget, iItem);
	tItem.fX += tWorld.fX;
	tItem.fY += tWorld.fY;
	tViewport = xuiInternalWidgetVisibleWorldRect(pData->pViewport, xuiWidgetGetWorldRect(pData->pViewport));
	pNode->tBounds = xuiInternalRectIntersect(tItem, tViewport);
	pNode->iRow = iItem;
	pNode->iColumn = 0;
	pNode->iRowCount = 1;
	pNode->iColumnCount = 1;
	pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
	if ( __xuiListViewItemSelectedData(pData, iItem) ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
	if ( pData->iFocus == iItem && xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
	}
	if ( !__xuiListViewItemEnabledData(pData, iItem) ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	if ( pNode->tBounds.fW <= 0 || pNode->tBounds.fH <= 0 ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	}
	pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION);
	if ( pData->onActivate != NULL ) {
		pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
	}
	return XUI_OK;
}

#if defined(_WIN32)
static xui_list_view_data_t* __xuiListViewBuiltinAccessibleData(xui_widget pWidget)
{
	return pWidget->onAccessibleGet == __xuiListViewAccessibleGet ? pWidget->pAccessibleUser : NULL;
}

int xuiInternalListViewAccessibleNodeIndex(xui_widget pWidget, uint64_t iId, int* piIndex)
{
	/* Preserve the generic lookup when the application installs its own provider. */
	xui_list_view_data_t* pData = __xuiListViewBuiltinAccessibleData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_UNSUPPORTED;
	if ( iId == 1u ) { *piIndex = 0; return XUI_OK; }
	int iRow = __xuiListViewAccessibleRowIndex(pData, iId);
	if ( iRow < 0 ) return XUI_ERROR_NOT_FOUND;
	*piIndex = iRow + 1;
	return XUI_OK;
}

int xuiInternalListViewNextAccessibleSelection(xui_widget pWidget, int iAfter, uint64_t* pId, int* piIndex)
{
	xui_list_view_data_t* pData = __xuiListViewBuiltinAccessibleData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_UNSUPPORTED;
	*pId = 0;
	/* Enumeration indices are one-based; the root is zero. */
	if ( pData->iSelectionMode == XUI_SELECTION_SINGLE ) {
		if ( pData->iSelected >= iAfter && __xuiListViewItemEnabledData(pData, pData->iSelected) ) {
			*pId = __xuiListViewAccessibleRowId(pData, pData->iSelected);
			*piIndex = pData->iSelected + 1;
		}
	} else {
		int iCount;
		const int* arrSelection = __xuiListViewSelectionArray(pData, &iCount);
		for ( int i = iAfter; arrSelection != NULL && i < iCount; ++i ) {
			if ( arrSelection[i] && __xuiListViewItemEnabledData(pData, i) ) {
				*pId = __xuiListViewAccessibleRowId(pData, i);
				*piIndex = i + 1;
				break;
			}
		}
	}
	return XUI_OK;
}
#endif

static int __xuiListViewAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_list_view_data_t* pData = (xui_list_view_data_t*)pUser;
	int iItem;
	int iRet;

	(void)pPayload;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iNodeId == 0 || iNodeId == 1 ) {
		return iAction == XUI_ACCESSIBLE_ACTION_FOCUS ?
			xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget) : XUI_ERROR_UNSUPPORTED;
	}
	iItem = __xuiListViewAccessibleRowIndex(pData, iNodeId);
	if ( iItem < 0 ) return XUI_ERROR_NOT_FOUND;
	if ( !__xuiListViewItemEnabledData(pData, iItem) ) return XUI_ERROR_INVALID_STATE;
	uint64_t iSourceVersion = pData->iSourceVersion;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW ) {
		iRet = xuiListViewEnsureVisible(pWidget, iItem);
		return iRet == XUI_OK && !__xuiListViewSourceCurrent(pWidget, pData, iSourceVersion) ? XUI_ERROR_NOT_FOUND : iRet;
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS || iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION ) {
		if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS || xuiWidgetGetEffectiveFocusable(pWidget) ) {
			iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( !__xuiListViewSourceCurrent(pWidget, pData, iSourceVersion) ) return XUI_ERROR_NOT_FOUND;
		if ( !__xuiListViewItemEnabledData(pData, iItem) ) return XUI_ERROR_INVALID_STATE;
		if ( iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION )
			return __xuiListViewSelectIndexChecked(pWidget, pData, iItem, 0u, 1, XUI_ERROR_NOT_FOUND);
		iRet = __xuiListViewMoveFocus(pWidget, pData, iItem);
		/* A request for a discarded row must not report focus success. */
		if ( iRet == XUI_OK && !__xuiListViewSourceCurrent(pWidget, pData, iSourceVersion) ) return XUI_ERROR_NOT_FOUND;
		return iRet;
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_ACTIVATE ) {
		if ( pData->onActivate == NULL ) return XUI_ERROR_UNSUPPORTED;
		if ( !__xuiListViewItemSelectedData(pData, iItem) ) {
			iRet = __xuiListViewSelectIndexChecked(pWidget, pData, iItem, 0u, 1, XUI_ERROR_NOT_FOUND);
			if ( iRet != XUI_OK || !__xuiListViewSourceCurrent(pWidget, pData, iSourceVersion) ) return iRet;
		}
		__xuiListViewNotifyActivate(pWidget, pData, iItem, XUI_POINTER_BUTTON_LEFT);
		return XUI_OK;
	}
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiListViewInitViewport(xui_widget pWidget, xui_list_view_data_t* pData)
{
	xui_cache_policy_t tPolicy;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pViewport == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(&tPolicy, 0, sizeof(tPolicy));
	tPolicy.iSize = sizeof(tPolicy);
	tPolicy.iPolicy = XUI_CACHE_POLICY_SELF;
	tPolicy.iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	tPolicy.iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	iRet = xuiWidgetSetLayoutType(pData->pViewport, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pData->pViewport, XUI_FLOW_ABSOLUTE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pData->pViewport, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pData->pViewport, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCachePolicy(pData->pViewport, &tPolicy);
	if ( iRet == XUI_OK ) {
		iRet = xuiWidgetSetCacheRenderCallback(pData->pViewport,
			__xuiListViewViewportRender, pWidget);
	}
	return iRet;
}

static int __xuiListViewCreateFrame(xui_widget pWidget, xui_list_view_data_t* pData, const xui_list_view_desc_t* pDesc)
{
	xui_scroll_frame_desc_t tFrameDesc;
	int iRet;

	memset(&tFrameDesc, 0, sizeof(tFrameDesc));
	tFrameDesc.iSize = sizeof(tFrameDesc);
	tFrameDesc.iPolicyX = XUI_SCROLLBAR_POLICY_HIDDEN;
	tFrameDesc.iPolicyY = XUI_SCROLLBAR_POLICY_AUTO;
	tFrameDesc.iScrollbarMode = (pDesc != NULL && pDesc->iScrollbarMode != XUI_SCROLLBAR_MODE_FULL && __xuiListViewScrollbarModeValid(pDesc->iScrollbarMode)) ? pDesc->iScrollbarMode : XUI_SCROLLBAR_MODE_COMPACT;
	tFrameDesc.iWheelAxis = XUI_WHEEL_AXIS_VERTICAL;
	tFrameDesc.iCornerMode = XUI_SCROLL_FRAME_CORNER_NONE;
	tFrameDesc.bContentDragEnabled = 0;
	tFrameDesc.fScrollbarSize = 8.0f;
	tFrameDesc.fMinThumbSize = 18.0f;
	tFrameDesc.fWheelStep = pData->fItemHeight;
	tFrameDesc.iTrackColor = pData->iTrackColor;
	tFrameDesc.iThumbColor = pData->iThumbColor;
	tFrameDesc.iHoverColor = pData->iScrollbarHoverColor;
	tFrameDesc.iActiveColor = pData->iScrollbarActiveColor;
	tFrameDesc.iFocusColor = pData->iScrollbarFocusColor;
	tFrameDesc.iDisabledColor = pData->iScrollbarDisabledColor;
	iRet = xuiInternalScrollFrameCreatePart(pWidget,&pData->pFrame,&tFrameDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pData->pFrame,NULL);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return iRet;
	}
	iRet = xuiWidgetSetFlowMode(pData->pFrame, XUI_FLOW_BLOCK);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pData->pFrame, XUI_SIZE_FILL, XUI_SIZE_FILL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pData->pFrame, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return iRet;
	}
	pData->pViewport = xuiScrollFrameGetViewportWidget(pData->pFrame);
	if ( pData->pViewport == NULL ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return XUI_ERROR_NOT_INITIALIZED;
	}
	iRet = xuiScrollFrameSetChange(pData->pFrame, __xuiListViewFrameChanged, pWidget);
	if ( iRet == XUI_OK ) iRet = __xuiListViewInitViewport(pWidget, pData);
	if ( iRet == XUI_OK ) iRet = __xuiListViewApplyFrameStyle(pWidget, pData);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		pData->pViewport = NULL;
		return iRet;
	}
	return XUI_OK;
}

static int __xuiListViewInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_list_view_data_t* pData;
	const xui_list_view_desc_t* pDesc;
	int iRet;

	(void)pUser;
	pData = (xui_list_view_data_t*)pTypeData;
	pDesc = (const xui_list_view_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiListViewDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiListViewDefaults(pData);
	__xuiListViewApplyDesc(pData, pDesc);
	iRet = xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_OVERLAY);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pWidget, XUI_FLOW_ABSOLUTE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet == XUI_OK ) {
		iRet = xuiWidgetSetPadding(pWidget,
			(xui_thickness_t){0.0f, 0.0f, 0.0f, 0.0f});
	}
	if ( iRet == XUI_OK ) iRet = __xuiListViewCreateFrame(pWidget, pData, pDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiListViewInitEvents(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetAccessibilityProvider(pWidget,
		__xuiListViewAccessibleCount, __xuiListViewAccessibleGet,
		__xuiListViewAccessibleAction, pData);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalAccessibilitySetFocusResolver(pWidget,
		__xuiListViewAccessibleFocus);
	if ( iRet != XUI_OK ) return iRet;
	if ( pDesc != NULL ) {
		if ( (pDesc->arrSelected != NULL) && (pDesc->iSelectionCount > 0) ) {
			pData->arrExternalSelected = pDesc->arrSelected;
			pData->iExternalSelectedCount = pDesc->iSelectionCount;
		}
		iRet = xuiListViewSetItems(pWidget, pDesc->arrItems, pDesc->iItemCount);
		if ( iRet != XUI_OK ) return iRet;
		iRet = xuiListViewSetEnabledItems(pWidget, pDesc->arrEnabled, pDesc->iItemCount);
		if ( iRet != XUI_OK ) return iRet;
		if ( pDesc->iSelected >= 0 ) {
			iRet = xuiListViewSetSelected(pWidget, pDesc->iSelected);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return __xuiListViewSyncState(pWidget);
}

static void __xuiListViewDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_list_view_data_t* pData;

	(void)pWidget;
	(void)pUser;
	pData = (xui_list_view_data_t*)pTypeData;
	if ( pData != NULL ) {
		if ( pData->pSelectionBuffer != NULL ) {
			pData->pSelectionBuffer->bInUse = false;
			xuiListSelectionBufferRelease(pData->pSelectionBuffer);
		}
		__xuiListViewFreeItems(pData->arrItems, pData->iItemCount);
		xrtFree(pData->sLegacyOwnedText);
		if ( pData->arrEnabled != NULL ) xrtFree(pData->arrEnabled);
		if ( pData->arrSelected != NULL ) xrtFree(pData->arrSelected);
		memset(pData, 0, sizeof(*pData));
	}
}

static void __xuiListViewRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static void __xuiListViewRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.border.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.focus.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.row.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.row.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.row.selected_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.text.selected_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.scrollbar.track_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.scrollbar.thumb_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.scrollbar.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.scrollbar.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.scrollbar.focus_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.scrollbar.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.item.height", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.padding", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "listview.border.width", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiListViewRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
}

static xui_list_view_data_t* __xuiListViewGetData(xui_widget pWidget)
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
	pType = xuiWidgetFindType(pContext, "listview");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_list_view_data_t*)xuiWidgetGetTypeData(pWidget);
}

XUI_API xui_widget_type xuiListViewGetType(xui_context pContext)
{
	xui_widget_type pType;
	xui_widget_type_desc_t tDesc;
	xui_layout_t tLayout;
	xui_cache_policy_t tPolicy;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "listview");
	if ( pType != NULL ) {
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "listview";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_list_view_data_t);
	tDesc.onInit = __xuiListViewInit;
	tDesc.onDestroy = __xuiListViewDestroy;
	tDesc.onContentMeasure = __xuiListViewContentMeasure;
	tDesc.onLayoutPrepare = __xuiListViewPrepare;
	tDesc.onLayoutComplete = __xuiListViewLayoutComplete;
	tDesc.onCacheRender = __xuiListViewCacheRender;
	__xuiListViewDefaultLayout(&tLayout);
	__xuiListViewDefaultCachePolicy(&tPolicy);
	tDesc.tLayout = tLayout;
	tDesc.tCachePolicy = tPolicy;
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiListViewRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiListViewPreparePaint;
	    static const size_t fontOffsets[]={offsetof(xui_list_view_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;
    return pType;
}

static int __xuiListViewCreateWithOwner(xui_context pContext, xui_widget* ppWidget, const xui_list_view_desc_t* pDesc,xui_widget pNativeOwner)
{
	xui_widget_type pType;

	if ( ppWidget != NULL ) *ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || (ppWidget == NULL) || !__xuiListViewDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pType = xuiListViewGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return (pNativeOwner ? xuiInternalWidgetCreatePart(pNativeOwner,pType,ppWidget,pDesc) : xuiWidgetCreateTyped(pContext,pType,ppWidget,pDesc));
}
XUI_API int xuiListViewCreate(xui_context pContext, xui_widget* ppWidget, const xui_list_view_desc_t* pDesc)
{return __xuiListViewCreateWithOwner(pContext,ppWidget,pDesc,NULL);}
int xuiInternalListViewCreatePart(xui_widget owner,xui_widget* output,const xui_list_view_desc_t* desc)
{
 if(output)*output=NULL;
 if(!xuiInternalWidgetIsValid(owner)||!output)return XUI_ERROR_INVALID_ARGUMENT;
 xui_context context=xuiWidgetGetContext(owner);xuiInternalOperationEnter(context);
 int status=__xuiListViewCreateWithOwner(context,output,desc,owner);
 xuiInternalOperationLeave(context);return status;
}


XUI_API int xuiListViewSetSelectOwned(xui_widget pWidget, xui_list_view_select_proc onSelect, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onSelect, onSelect != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiListViewSetSelect(xui_widget pWidget, xui_list_view_select_proc onSelect, void* pUser)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onSelect) )
		return xuiListViewSetSelectOwned(pWidget, onSelect, pUser, NULL);
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	return XUI_OK;
}

XUI_API int xuiListViewSetActivateOwned(xui_widget pWidget, xui_list_view_activate_proc onActivate,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iRet = xuiInternalCallbackUpdateBegin(pWidget, &pData->onActivate, onActivate != NULL, pUser, pOwner, &tUpdate);
	if ( iRet != XUI_OK ) return iRet;
	pData->onActivate = onActivate;
	pData->pActivateUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiListViewSetActivate(xui_widget pWidget, xui_list_view_activate_proc onActivate, void* pUser)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onActivate) )
		return xuiListViewSetActivateOwned(pWidget, onActivate, pUser, NULL);
	if ( pData->onActivate == onActivate && pData->pActivateUser == pUser ) return XUI_OK;
	pData->onActivate = onActivate;
	pData->pActivateUser = pUser;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiListViewSetContextMenuOwned(xui_widget pWidget, xui_list_view_context_proc onContext, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t ownedUpdate={0};
    int ownedStatus=xuiInternalCallbackUpdateBegin(pWidget,&pData->onContext,onContext!=NULL,pUser,pOwner,&ownedUpdate);
    if(ownedStatus!=XUI_OK)return ownedStatus;
    pData->onContext = onContext;
	pData->pContextUser = pUser;
    xuiInternalCallbackUpdatePublish(&ownedUpdate);
	return xuiInternalCallbackUpdateEnd(&ownedUpdate,XUI_OK);
}

XUI_API int xuiListViewSetContextMenu(xui_widget pWidget, xui_list_view_context_proc onContext, void* pUser)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if(xuiInternalCallbackSlotOwned(pWidget,&pData->onContext))return xuiListViewSetContextMenuOwned(pWidget,onContext,pUser,NULL);
    pData->onContext = onContext;
	pData->pContextUser = pUser;
	return XUI_OK;
}

static int __xuiListViewPreparePainter(xui_widget pWidget, void* pUser)
{
	xui_list_view_data_t* pData = pUser;
	int iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiListViewWidgetAlive(pWidget, pData) ? XUI_OK : XUI_ERROR_INVALID_STATE;
}

XUI_API int xuiListViewSetItemRendererOwned(xui_widget pWidget, xui_list_view_item_proc onRender,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iRet = xuiInternalCallbackUpdateBeginValidated(pWidget, &pData->onRenderItem, onRender != NULL,
		pUser, pOwner, __xuiListViewPreparePainter, pData, &tUpdate);
	if ( iRet != XUI_OK ) return iRet;
	pData->onRenderItem = onRender;
	pData->pRenderItemUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiListViewSetItemRenderer(xui_widget pWidget, xui_list_view_item_proc onRender, void* pUser)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onRenderItem) )
		return xuiListViewSetItemRendererOwned(pWidget, onRender, pUser, NULL);
	if ( pData->onRenderItem == onRender && pData->pRenderItemUser == pUser ) return XUI_OK;
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) return iRet;
	pData->onRenderItem = onRender;
	pData->pRenderItemUser = pUser;
	return XUI_OK;
}

typedef struct xui_list_view_source_t {
	xui_list_view_data_t* pData;
	char** arrItems;
	int* arrSelected;
	int iCount;
	bool bVirtual;
	bool bResetSelection;
	bool bSizeAttempted;
	float fOffsetX;
	float fOffsetY;
	xui_list_view_text_proc onText;
	xui_list_view_text_owned_proc onTextOwned;
	void* pUser;
} xui_list_view_source_t;

static int __xuiListViewValidateSource(const xui_list_view_data_t* pData, int iCount)
{
	if ( pData == NULL || iCount < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bSourceChanging || pData->bSelectionBufferChanging ) return XUI_ERROR_BUSY;
	if ( pData->iSourceVersion == UINT32_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	if ( (double)iCount * pData->fItemHeight > XUI_LAYOUT_UNBOUNDED ||
	     (pData->arrExternalSelected != NULL && pData->iExternalSelectedCount < iCount) )
		return XUI_ERROR_INVALID_ARGUMENT;
	return XUI_OK;
}

static int __xuiListViewPrepareSource(xui_widget pWidget, void* pUser)
{
	xui_list_view_source_t* pSource = pUser;
	xui_list_view_data_t* pData = pSource->pData;
	int iCount = pSource->iCount;
	/* An incoming owner Hold can change selection mode and metrics. Prepare
	 * against the resulting widget state before publishing either slot. */
	if ( (double)iCount * pData->fItemHeight > XUI_LAYOUT_UNBOUNDED ||
	     (pData->arrExternalSelected != NULL && pData->iExternalSelectedCount < iCount) )
		return XUI_ERROR_INVALID_ARGUMENT;
	if ( iCount > 0 && pData->iSelectionMode != XUI_SELECTION_SINGLE && pData->arrExternalSelected == NULL ) {
		pSource->arrSelected = xrtCalloc((size_t)iCount, sizeof(int));
		if ( pSource->arrSelected == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	}
	int iRet = __xuiListViewInvalidateLayoutRows(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewWidgetAlive(pWidget, pData) ) return XUI_ERROR_INVALID_STATE;
	(void)xuiScrollFrameGetOffset(pData->pFrame, &pSource->fOffsetX, &pSource->fOffsetY);
	pSource->bSizeAttempted = true;
	iRet = __xuiListViewUpdateContentSizeForCount(pWidget, pData, iCount);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiListViewWidgetAlive(pWidget, pData) ? XUI_OK : XUI_ERROR_INVALID_STATE;
}

static void __xuiListViewCommitSource(xui_list_view_data_t* pData, xui_list_view_source_t* pSource)
{
	pData->arrItems = pSource->arrItems;
	pData->arrEnabled = NULL;
	pData->arrSelected = pSource->arrSelected;
	pData->sLegacyOwnedText = NULL;
	pData->bVirtualItems = pSource->bVirtual;
	pData->onText = pSource->onText;
	pData->onTextOwned = pSource->onTextOwned;
	pData->pTextUser = pSource->pUser;
	pData->iItemCount = pSource->iCount;
	xui_list_selection_buffer pBuffer = pData->pSelectionBuffer;
	if ( pBuffer != NULL ) {
		if ( pSource->iCount > pBuffer->iActiveCount ) {
			memset(pBuffer->arrFlags + pBuffer->iActiveCount, 0,
				(size_t)(pSource->iCount - pBuffer->iActiveCount) * sizeof(int));
		}
		pBuffer->iActiveCount = pSource->iCount;
	}
	pData->iHover = -1;
	__xuiListViewCancelDoubleClick(pData);
	if ( pSource->bResetSelection || !__xuiListViewItemEnabledData(pData, pData->iSelected) )
		pData->iSelected = -1;
	pData->iFocus = pData->iSelected;
	pData->iAnchor = pData->iSelected;
	if ( pData->iSelectionMode == XUI_SELECTION_SINGLE ) __xuiListViewSyncSingleSelection(pData);
	else if ( pData->iSelected >= 0 ) __xuiListViewSetSelectionFlag(pData, pData->iSelected, 1);
	else pData->iSelected = __xuiListViewFirstSelected(pData);
	++pData->iSourceVersion;
	__xuiListViewIncrement(&pData->iChangeCount);
}

static int __xuiListViewReplaceSource(xui_widget pWidget, xui_list_view_source_t* pSource,
	const xui_callback_owner_t* pOwner)
{
	xui_list_view_data_t* pData = pSource->pData;
	xui_call_scope_t tScope = {0};
	int iRet = xuiCallScopeBegin(pWidget->pContext, &tScope);
	if ( iRet != XUI_OK ) {
		__xuiListViewFreeItems(pSource->arrItems, pSource->iCount);
		return iRet;
	}
	pData->bSourceChanging = true;
	bool bUpdateOwner = pOwner != NULL || xuiInternalCallbackSlotOwned(pWidget, &pData->onTextOwned);
	xui_callback_update_t tUpdate = {0};
	if ( bUpdateOwner )
		iRet = xuiInternalCallbackUpdateBeginValidated(pWidget, &pData->onTextOwned,
			pSource->onTextOwned != NULL, pSource->pUser, pOwner,
			__xuiListViewPrepareSource, pSource, &tUpdate);
	else
		iRet = __xuiListViewPrepareSource(pWidget, pSource);

	if ( iRet == XUI_OK ) {
		char** arrOldItems = pData->arrItems;
		int iOldCount = pData->iItemCount;
#if defined(_WIN32)
		uint64_t iOldFirst = __xuiListViewAccessibleRowId(pData, 0);
#endif
		int* arrOldEnabled = pData->arrEnabled;
		int* arrOldSelected = pData->arrSelected;
		char* sOldLegacyText = pData->sLegacyOwnedText;
		__xuiListViewCommitSource(pData, pSource);
		if ( bUpdateOwner ) xuiInternalCallbackUpdatePublish(&tUpdate);
		__xuiListViewFreeItems(arrOldItems, iOldCount);
		xrtFree(arrOldEnabled);
		xrtFree(arrOldSelected);
		xrtFree(sOldLegacyText);
#if defined(_WIN32)
		if ( iOldCount > 0 && pWidget->onAccessibleGet == __xuiListViewAccessibleGet )
			xuiInternalNativeAccessibilityRetireVirtualNodes(pWidget, iOldFirst, iOldFirst + (uint64_t)iOldCount - 1u);
#endif
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
		if ( bUpdateOwner ) iRet = xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
	} else {
		xerror* pFirst = xrtTakeError();
		if ( pSource->bSizeAttempted && __xuiListViewWidgetAlive(pWidget, pData) ) {
			(void)__xuiListViewUpdateContentSize(pWidget, pData);
			(void)xuiScrollFrameSetOffset(pData->pFrame, pSource->fOffsetX, pSource->fOffsetY);
		}
		__xuiListViewFreeItems(pSource->arrItems, pSource->iCount);
		xrtFree(pSource->arrSelected);
		xrtSetErrorTake(pFirst);
	}
	pData->bSourceChanging = false;
	return xuiInternalCallScopeEndRestored(&tScope, iRet, xrtTakeError());
}

XUI_API int xuiListViewSetItems(xui_widget pWidget, const char** arrItems, int iCount)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	int iRet = __xuiListViewValidateSource(pData, iCount);
	if ( iRet != XUI_OK ) return iRet;
	if ( iCount > 0 && arrItems == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( __xuiListViewItemsEqual(pData, arrItems, iCount) ) return XUI_OK;

	xui_list_view_source_t tSource = {.pData = pData, .iCount = iCount};
	if ( iCount > 0 ) {
		tSource.arrItems = xrtCalloc((size_t)iCount, sizeof(char*));
		if ( tSource.arrItems == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		for ( int i = 0; i < iCount; ++i ) {
			tSource.arrItems[i] = xrtStrDup(arrItems[i]);
			if ( tSource.arrItems[i] == NULL ) {
				__xuiListViewFreeItems(tSource.arrItems, iCount);
				return XUI_ERROR_OUT_OF_MEMORY;
			}
		}
	}
	return __xuiListViewReplaceSource(pWidget, &tSource, NULL);
}

static int __xuiListViewSetVirtualItems(xui_widget pWidget, int iCount,
	xui_list_view_text_proc onText, void* pUser, bool bResetSelection)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	int iRet = __xuiListViewValidateSource(pData, iCount);
	if ( iRet != XUI_OK ) return iRet;
	xui_list_view_source_t tSource = {.pData = pData, .iCount = iCount, .bVirtual = true,
		.bResetSelection = bResetSelection, .onText = onText, .pUser = pUser};
	return __xuiListViewReplaceSource(pWidget, &tSource, NULL);
}

XUI_API int xuiListViewSetVirtualItems(xui_widget pWidget, int iCount,
	xui_list_view_text_proc onText, void* pUser)
{
	return __xuiListViewSetVirtualItems(pWidget, iCount, onText, pUser, false);
}

XUI_API int xuiListViewSetVirtualItemsOwned(xui_widget pWidget, int iCount,
	xui_list_view_text_owned_proc onText, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	int iRet = __xuiListViewValidateSource(pData, iCount);
	if ( iRet != XUI_OK ) return iRet;
	xui_list_view_source_t tSource = {.pData = pData, .iCount = iCount, .bVirtual = true,
		.onTextOwned = onText, .pUser = pUser};
	return __xuiListViewReplaceSource(pWidget, &tSource, pOwner);
}

int xuiInternalListViewSetVirtualItemsResetSelection(xui_widget pWidget, int iCount,
	xui_list_view_text_proc onText, void* pUser)
{
	return __xuiListViewSetVirtualItems(pWidget, iCount, onText, pUser, true);
}

XUI_API int xuiListViewSetEnabledItems(xui_widget pWidget, const int* arrEnabled, int iCount)
{
	xui_list_view_data_t* pData;
	int* arrNewEnabled;
	int* arrOldEnabled;
	int bChanged;
	int bAllEnabled;
	int bUseDefault;
	int i;
	int iRet;

	pData = __xuiListViewGetData(pWidget);
	if ( (pData == NULL) || (iCount < 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	bUseDefault = arrEnabled == NULL || iCount == 0;
	arrNewEnabled = NULL;
	if ( !bUseDefault && pData->iItemCount > 0 ) {
		arrNewEnabled = (int*)xrtMalloc((size_t)pData->iItemCount * sizeof(int));
		if ( arrNewEnabled == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	}
	bChanged = 0;
	bAllEnabled = 1;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		int bEnabled = bUseDefault || arrEnabled == NULL || i >= iCount || arrEnabled[i];
		if ( arrNewEnabled != NULL ) arrNewEnabled[i] = bEnabled ? 1 : 0;
		if ( !bEnabled ) bAllEnabled = 0;
		if ( __xuiListViewItemEnabledData(pData, i) != (bEnabled ? 1 : 0) ) bChanged = 1;
	}
	if ( bAllEnabled && arrNewEnabled != NULL ) {
		xrtFree(arrNewEnabled);
		arrNewEnabled = NULL;
	}
	if ( !bChanged ) {
		if ( arrNewEnabled == NULL && pData->arrEnabled != NULL ) {
			xrtFree(pData->arrEnabled);
			pData->arrEnabled = NULL;
		}
		if ( arrNewEnabled != NULL ) xrtFree(arrNewEnabled);
		return XUI_OK;
	}
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) {
		if ( arrNewEnabled != NULL ) xrtFree(arrNewEnabled);
		return iRet;
	}
	arrOldEnabled = pData->arrEnabled;
	pData->arrEnabled = arrNewEnabled;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( !__xuiListViewItemEnabledData(pData, i) ) {
			__xuiListViewSetSelectionFlag(pData, i, 0);
		}
	}
	if ( !__xuiListViewItemEnabledData(pData, pData->iSelected) ) {
		pData->iSelected = __xuiListViewFirstSelected(pData);
	}
	if ( pData->iSelectionMode == XUI_SELECTION_SINGLE ) {
		__xuiListViewSyncSingleSelection(pData);
	}
	if ( !__xuiListViewItemEnabledData(pData, pData->iFocus) ) {
		pData->iFocus = pData->iSelected;
	}
	if ( !__xuiListViewItemEnabledData(pData, pData->iAnchor) ) {
		pData->iAnchor = pData->iSelected;
	}
	__xuiListViewIncrement(&pData->iChangeCount);
	if ( arrOldEnabled != NULL ) xrtFree(arrOldEnabled);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	return XUI_OK;
}

XUI_API int xuiListViewGetItemCount(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->iItemCount : 0;
}

XUI_API const char* xuiListViewGetItemText(xui_widget pWidget, int iIndex)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL || iIndex < 0 || iIndex >= pData->iItemCount ) return NULL;
	if ( !pData->bVirtualItems ) return __xuiListViewText(pData->arrItems[iIndex]);
	xui_call_scope_t tScope = {0};
	int iRet = xuiCallScopeBegin(pWidget->pContext, &tScope);
	if ( iRet != XUI_OK ) return NULL;
	xui_list_view_text_result_t tLabel;
	iRet = __xuiListViewReadText(pWidget, pData, iIndex, &tLabel);
	const char* sResult = NULL;
	if ( iRet == XUI_OK && tLabel.bCurrent ) {
		sResult = __xuiListViewText(tLabel.sText);
		xrtFree(pData->sLegacyOwnedText);
		pData->sLegacyOwnedText = NULL;
		if ( tLabel.bOwned ) {
			pData->sLegacyOwnedText = (char*)tLabel.sText;
			tLabel.bOwned = false;
		}
	}
	__xuiListViewTextRelease(&tLabel);
	iRet = xuiInternalCallScopeEndRestored(&tScope, iRet, xrtTakeError());
	return iRet == XUI_OK ? sResult : NULL;
}

XUI_API int xuiListViewGetItemTextOwned(xui_widget pWidget, int iIndex, char** psText, size_t* piSize)
{
	if ( psText != NULL ) *psText = NULL;
	if ( piSize != NULL ) *piSize = 0;
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL || psText == NULL || piSize == NULL || iIndex < 0 || iIndex >= pData->iItemCount )
		return XUI_ERROR_INVALID_ARGUMENT;
	xui_call_scope_t tScope = {0};
	int iRet = xuiCallScopeBegin(pWidget->pContext, &tScope);
	if ( iRet != XUI_OK ) return iRet;

	xui_list_view_text_result_t tLabel;
	iRet = __xuiListViewReadText(pWidget, pData, iIndex, &tLabel);
	char* sResult = NULL;
	size_t iSize = 0;
	if ( iRet == XUI_OK && !tLabel.bCurrent ) iRet = XUI_ERROR_INVALID_STATE;
	if ( iRet == XUI_OK ) {
		const char* sText = __xuiListViewText(tLabel.sText);
		iSize = tLabel.iSize < 0 ? strlen(sText) : (size_t)tLabel.iSize;
		if ( tLabel.bOwned ) {
			sResult = (char*)tLabel.sText;
			tLabel.bOwned = false;
		} else {
			sResult = xrtStrDupN(sText, iSize);
			if ( sResult == NULL ) iRet = XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	__xuiListViewTextRelease(&tLabel);
	iRet = xuiInternalCallScopeEndRestored(&tScope, iRet, xrtTakeError());
	if ( iRet == XUI_OK ) {
		*psText = sResult;
		*piSize = iSize;
	} else xrtFree(sResult);
	return iRet;
}

XUI_API int xuiListViewIsItemEnabled(xui_widget pWidget, int iIndex)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return __xuiListViewItemEnabledData(pData, iIndex);
}

XUI_API int xuiListViewSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_OK);
}

XUI_API xui_font xuiListViewGetFont(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->pFont : NULL;
}

XUI_API int xuiListViewSetItemHeight(xui_widget pWidget, float fHeight)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	xui_list_view_data_t tCandidate;
	xui_list_view_data_t tOldData;
	int iRet;
	if ( (pData == NULL) || (fHeight <= 0.0f) || !__xuiListViewFloatValid(fHeight) ||
	     (double)pData->iItemCount * (double)fHeight > (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fBaseItemHeight == fHeight ) return XUI_OK;
	tCandidate = *pData;
	tCandidate.fBaseItemHeight = fHeight;
	__xuiListViewResolve(pWidget, &tCandidate, &tCandidate);
	if ( (double)pData->iItemCount * (double)tCandidate.fItemHeight >
	     (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiListViewInvalidateLayoutRows(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) return iRet;
	tOldData = *pData;
	pData->fBaseItemHeight = fHeight;
	pData->fItemHeight = tCandidate.fItemHeight;
	iRet = __xuiListViewUpdateContentSize(pWidget, pData);
	if ( iRet != XUI_OK ) {
		*pData = tOldData;
		(void)__xuiListViewUpdateContentSize(pWidget, pData);
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return XUI_OK;
}

XUI_API float xuiListViewGetItemHeight(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->fItemHeight : 0.0f;
}

XUI_API int xuiListViewSetMetrics(xui_widget pWidget, float fItemHeight, float fPadding, float fBorderWidth)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	xui_list_view_data_t tCandidate;
	xui_list_view_data_t tOldData;
	float fNewBaseItemHeight;
	float fNewBasePadding;
	float fNewBaseBorderWidth;
	float fNewItemHeight;
	float fNewPadding;
	float fNewBorderWidth;
	int iRet;
	if ( (pData == NULL) ||
	     ((fItemHeight != 0.0f) && !__xuiListViewFloatValid(fItemHeight)) ||
	     ((fPadding != 0.0f) && !__xuiListViewFloatValid(fPadding)) ||
	     ((fBorderWidth != 0.0f) && !__xuiListViewFloatValid(fBorderWidth)) ) return XUI_ERROR_INVALID_ARGUMENT;
	fNewBaseItemHeight = (fItemHeight > 0.0f) ? fItemHeight : pData->fBaseItemHeight;
	fNewBasePadding = fPadding;
	fNewBaseBorderWidth = fBorderWidth;
	if ( (double)pData->iItemCount * (double)fNewBaseItemHeight > (double)XUI_LAYOUT_UNBOUNDED ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->fBaseItemHeight == fNewBaseItemHeight && pData->fBasePadding == fNewBasePadding &&
	     pData->fBaseBorderWidth == fNewBaseBorderWidth ) return XUI_OK;
	tCandidate = *pData;
	tCandidate.fBaseItemHeight = fNewBaseItemHeight;
	tCandidate.fBasePadding = fNewBasePadding;
	tCandidate.fBaseBorderWidth = fNewBaseBorderWidth;
	__xuiListViewResolve(pWidget, &tCandidate, &tCandidate);
	fNewItemHeight = tCandidate.fItemHeight;
	fNewPadding = tCandidate.fPadding;
	fNewBorderWidth = tCandidate.fBorderWidth;
	if ( (double)pData->iItemCount * (double)fNewItemHeight > (double)XUI_LAYOUT_UNBOUNDED ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiListViewInvalidateLayoutRows(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) return iRet;
	tOldData = *pData;
	pData->fBaseItemHeight = fNewBaseItemHeight;
	pData->fBasePadding = fNewBasePadding;
	pData->fBaseBorderWidth = fNewBaseBorderWidth;
	pData->fItemHeight = fNewItemHeight;
	pData->fPadding = fNewPadding;
	pData->fBorderWidth = fNewBorderWidth;
	iRet = __xuiListViewUpdateContentSize(pWidget, pData);
	if ( iRet != XUI_OK ) {
		*pData = tOldData;
		(void)__xuiListViewUpdateContentSize(pWidget, pData);
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return XUI_OK;
}

XUI_API int xuiListViewGetMetrics(xui_widget pWidget, float* pItemHeight, float* pPadding, float* pBorderWidth)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pItemHeight != NULL ) *pItemHeight = pData->fItemHeight;
	if ( pPadding != NULL ) *pPadding = pData->fPadding;
	if ( pBorderWidth != NULL ) *pBorderWidth = pData->fBorderWidth;
	return XUI_OK;
}

XUI_API int xuiListViewSetSelected(xui_widget pWidget, int iIndex)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiListViewSetSelectedInternal(pWidget, pData, iIndex, 0, 0, XUI_OK);
}

XUI_API int xuiListViewGetSelected(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->iSelected : -1;
}

XUI_API int xuiListViewSetSelectionMode(xui_widget pWidget, int iMode)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	int* arrNewSelected;
	int iSelected;
	int iRet;
	if ( (pData == NULL) || !__xuiListViewSelectionModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iSelectionMode == iMode ) return XUI_OK;
	arrNewSelected = NULL;
	if (iMode != XUI_SELECTION_SINGLE && !pData->arrSelected && !(pData->arrExternalSelected && pData->iExternalSelectedCount > 0) && pData->iItemCount > 0) {
		arrNewSelected = xrtMalloc((size_t)pData->iItemCount * sizeof(int));
		if (!arrNewSelected) return XUI_ERROR_OUT_OF_MEMORY;
		memset(arrNewSelected, 0, (size_t)pData->iItemCount * sizeof(int));
	}
	iSelected = (pData->iSelectionMode == XUI_SELECTION_SINGLE) ? pData->iSelected : __xuiListViewFirstSelected(pData);
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) {
		if ( arrNewSelected != NULL ) xrtFree(arrNewSelected);
		return iRet;
	}
	if ( arrNewSelected != NULL ) pData->arrSelected = arrNewSelected;
	pData->iSelectionMode = iMode;
	if ( iMode == XUI_SELECTION_SINGLE ) {
		pData->iSelected = iSelected;
		__xuiListViewSyncSingleSelection(pData);
	} else if ( __xuiListViewItemEnabledData(pData, pData->iSelected) ) {
		__xuiListViewSetSelectionFlag(pData, pData->iSelected, 1);
	}
	__xuiListViewIncrement(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	return XUI_OK;
}

XUI_API int xuiListViewGetSelectionMode(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->iSelectionMode : XUI_SELECTION_SINGLE;
}

XUI_API int xuiListSelectionBufferCreate(xui_list_selection_buffer* ppBuffer, int iCapacity)
{
	if ( ppBuffer == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppBuffer = NULL;
	if ( iCapacity <= 0 || (size_t)iCapacity > (SIZE_MAX - sizeof(**ppBuffer)) / sizeof(int) )
		return XUI_ERROR_INVALID_ARGUMENT;
	xui_list_selection_buffer pBuffer = xrtCalloc(1, sizeof(*pBuffer) + (size_t)iCapacity * sizeof(int));
	if ( pBuffer == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	xrtAtomic32Store(&pBuffer->iReferences, 1, XMEMORY_RELAXED);
	pBuffer->iCreatorThread = xrtThreadCurrentId();
	pBuffer->iCapacity = iCapacity;
	*ppBuffer = pBuffer;
	return XUI_OK;
}

XUI_API int xuiListSelectionBufferAddRef(xui_list_selection_buffer pBuffer)
{
	if ( pBuffer == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	uint32_t iRefs = xrtAtomic32Load(&pBuffer->iReferences, XMEMORY_RELAXED);
	do {
		if ( iRefs == 0 || iRefs == UINT32_MAX ) return XUI_ERROR_INVALID_STATE;
	} while ( !xrtAtomic32CompareExchange(&pBuffer->iReferences, &iRefs, iRefs + 1,
		XMEMORY_RELAXED, XMEMORY_RELAXED) );
	return XUI_OK;
}

XUI_API void xuiListSelectionBufferRelease(xui_list_selection_buffer pBuffer)
{
	if ( pBuffer != NULL && xrtAtomic32FetchSub(&pBuffer->iReferences, 1, XMEMORY_ACQ_REL) == 1 )
		xrtFree(pBuffer);
}

XUI_API int xuiListSelectionBufferGetCapacity(xui_list_selection_buffer pBuffer)
{
	return pBuffer != NULL ? pBuffer->iCapacity : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiListSelectionBufferGet(xui_list_selection_buffer pBuffer, int iIndex)
{
	if ( pBuffer == NULL || iIndex < 0 || iIndex >= pBuffer->iCapacity ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pBuffer->iCreatorThread != xrtThreadCurrentId() ) return XUI_ERROR_BUSY;
	return iIndex < pBuffer->iActiveCount && pBuffer->arrFlags[iIndex] != 0;
}

static int __xuiListViewPrepareSelectionBuffer(xui_widget pWidget, xui_list_view_data_t* pData,
	const int* arrSelected)
{
	int iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewWidgetAlive(pWidget, pData) ) return XUI_ERROR_INVALID_STATE;
	if ( arrSelected == NULL && pData->iSelectionMode != XUI_SELECTION_SINGLE &&
	     pData->arrSelected == NULL && pData->iItemCount > 0 ) {
		pData->arrSelected = xrtCalloc((size_t)pData->iItemCount, sizeof(int));
		if ( pData->arrSelected == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	}
	return XUI_OK;
}

static void __xuiListViewPublishSelectionBuffer(xui_widget pWidget, xui_list_view_data_t* pData,
	int* arrSelected, int iCount, xui_list_selection_buffer pBuffer)
{
	int iOldCount;
	int* arrOld = __xuiListViewSelectionArray(pData, &iOldCount);
	int* arrNew = arrSelected != NULL ? arrSelected : pData->arrSelected;
	if ( arrNew != NULL ) {
		if ( arrOld != NULL && arrOld != arrNew && iOldCount > 0 )
			memmove(arrNew, arrOld, (size_t)iOldCount * sizeof(int));
		for ( int i = 0; i < pData->iItemCount; i++ )
			arrNew[i] = i < iOldCount && arrNew[i] != 0;
	}
	xui_list_selection_buffer pOldBuffer = pData->pSelectionBuffer;
	pData->arrExternalSelected = arrSelected;
	pData->iExternalSelectedCount = iCount;
	pData->pSelectionBuffer = pBuffer;
	if ( pBuffer != NULL ) pBuffer->iActiveCount = pData->iItemCount;
	if ( pData->iSelectionMode == XUI_SELECTION_SINGLE ) {
		__xuiListViewSyncSingleSelection(pData);
	} else {
		pData->iSelected = __xuiListViewFirstSelected(pData);
	}
	__xuiListViewIncrement(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	if ( pOldBuffer != NULL ) {
		pOldBuffer->bInUse = false;
		xuiListSelectionBufferRelease(pOldBuffer);
	}
}

static int __xuiListViewBindSelectionBuffer(xui_widget pWidget, int* arrSelected, int iCount,
	xui_list_selection_buffer pBuffer)
{
	if ( !xuiInternalWidgetIsValid(pWidget) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_call_scope_t tScope = {0};
	int iRet = xuiCallScopeBegin(pWidget->pContext, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) iRet = XUI_ERROR_INVALID_ARGUMENT;
	else if ( pData->bSourceChanging || pData->bSelectionBufferChanging ) iRet = XUI_ERROR_BUSY;
	else if ( arrSelected != NULL && iCount < pData->iItemCount ) iRet = XUI_ERROR_INVALID_ARGUMENT;
	else if ( pBuffer != pData->pSelectionBuffer || arrSelected != pData->arrExternalSelected ||
	          iCount != pData->iExternalSelectedCount ) {
		if ( pBuffer != NULL ) {
			iRet = pBuffer->bInUse ? XUI_ERROR_BUSY : xuiListSelectionBufferAddRef(pBuffer);
			if ( iRet != XUI_OK ) return xuiInternalCallScopeEndRestored(&tScope, iRet, xrtTakeError());
			/* Reserve before invalidation, which may invoke a backend callback. */
			pBuffer->bInUse = true;
		}
		pData->bSelectionBufferChanging = true;
		iRet = __xuiListViewPrepareSelectionBuffer(pWidget, pData, arrSelected);
		if ( iRet == XUI_OK ) __xuiListViewPublishSelectionBuffer(pWidget, pData, arrSelected, iCount, pBuffer);
		else if ( pBuffer != NULL ) {
			pBuffer->bInUse = false;
			xuiListSelectionBufferRelease(pBuffer);
		}
		pData->bSelectionBufferChanging = false;
	}
	return xuiInternalCallScopeEndRestored(&tScope, iRet, xrtTakeError());
}

XUI_API int xuiListViewSetSelectionBuffer(xui_widget pWidget, int* arrSelected, int iCount)
{
	if ( iCount < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( arrSelected == NULL || iCount == 0 ) return __xuiListViewBindSelectionBuffer(pWidget, NULL, 0, NULL);
	return __xuiListViewBindSelectionBuffer(pWidget, arrSelected, iCount, NULL);
}

XUI_API int xuiListViewSetSelectionBufferOwned(xui_widget pWidget, xui_list_selection_buffer pBuffer)
{
	if ( pBuffer == NULL ) return __xuiListViewBindSelectionBuffer(pWidget, NULL, 0, NULL);
	if ( pBuffer->iCreatorThread != xrtThreadCurrentId() ) return XUI_ERROR_BUSY;
	return __xuiListViewBindSelectionBuffer(pWidget, pBuffer->arrFlags, pBuffer->iCapacity, pBuffer);
}

XUI_API xui_list_selection_buffer xuiListViewGetSelectionBufferOwned(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return pData != NULL ? pData->pSelectionBuffer : NULL;
}

XUI_API int xuiListViewClearSelection(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	int* arrSelection;
	int iCount;
	int i;
	int iRet;
	int bChanged;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bChanged = pData->iSelected >= 0 || pData->iFocus >= 0 || pData->iAnchor >= 0;
	arrSelection = __xuiListViewSelectionArray(pData, &iCount);
	for ( i = 0; !bChanged && i < iCount; i++ ) bChanged = arrSelection[i] != 0;
	if ( !bChanged ) return XUI_OK;
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) return iRet;
	__xuiListViewClearSelectionArray(pData);
	pData->iSelected = -1;
	pData->iFocus = -1;
	pData->iAnchor = -1;
	__xuiListViewIncrement(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	return XUI_OK;
}

static int __xuiListViewSetItemSelectionFlag(xui_widget pWidget, xui_list_view_data_t* pData,
	int iIndex, bool bSelected, bool bUpdateNavigation, bool* pbChanged)
{
	if ( pbChanged != NULL ) *pbChanged = false;
	if ( !!__xuiListViewItemSelectedData(pData, iIndex) == bSelected ) return XUI_OK;
	int iMode = pData->iSelectionMode;
	uint64_t iVersion = pData->iSourceVersion;
	int iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiListViewSourceCurrent(pWidget, pData, iVersion) )
		return bUpdateNavigation ? XUI_OK : XUI_ERROR_NOT_FOUND;
	if ( pData->iSelectionMode != iMode || !__xuiListViewItemEnabledData(pData, iIndex) )
		return bUpdateNavigation ? XUI_OK : XUI_ERROR_INVALID_STATE;
	if ( !!__xuiListViewItemSelectedData(pData, iIndex) == bSelected ) return XUI_OK;
	if ( iMode == XUI_SELECTION_SINGLE ) {
		if ( bSelected && pData->iSelected >= 0 ) return XUI_ERROR_INVALID_STATE;
		pData->iSelected = bSelected ? iIndex : -1;
		__xuiListViewSyncSingleSelection(pData);
	} else {
		__xuiListViewSetSelectionFlag(pData, iIndex, bSelected);
		if ( bSelected ) pData->iSelected = iIndex;
		else if ( bUpdateNavigation || pData->iSelected == iIndex ) pData->iSelected = __xuiListViewFirstSelected(pData);
	}
	if ( bUpdateNavigation ) pData->iFocus = pData->iAnchor = pData->iSelected;
	__xuiListViewIncrement(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	if ( bUpdateNavigation ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	if ( pbChanged != NULL ) *pbChanged = true;
	return XUI_OK;
}

#if defined(_WIN32)
int xuiInternalListViewModifyAccessibleSelection(xui_widget pWidget, uint64_t iId, bool bAdd, bool* pbChanged)
{
	xui_list_view_data_t* pData = __xuiListViewBuiltinAccessibleData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_UNSUPPORTED;
	int iRow = __xuiListViewAccessibleRowIndex(pData, iId);
	if ( iRow < 0 ) return XUI_ERROR_NOT_FOUND;
	if ( !xuiInternalAccessibilityCanAct(pWidget) || pWidget->bAccessibleActionActive ||
	     pWidget->bAccessibleQueryActive || !__xuiListViewItemEnabledData(pData, iRow) ) return XUI_ERROR_INVALID_STATE;
	if ( bAdd && pData->iSelectionMode == XUI_SELECTION_SINGLE && pData->iSelected >= 0 && pData->iSelected != iRow )
		return XUI_ERROR_INVALID_STATE;
	bool bChanged;
	pWidget->bAccessibleActionActive = 1;
	int iRet = __xuiListViewSetItemSelectionFlag(pWidget, pData, iRow, bAdd, false, &bChanged);
	if ( bChanged ) {
		uint64_t iVersion = pData->iSourceVersion;
		int iRevision = pData->iChangeCount;
		__xuiListViewNotifySelect(pWidget, pData, iRow);
		bChanged = __xuiListViewSourceCurrent(pWidget, pData, iVersion) && pData->iChangeCount == iRevision;
	}
	pWidget->bAccessibleActionActive = 0;
	*pbChanged = bChanged;
	return iRet;
}
#endif

XUI_API int xuiListViewSetItemSelected(xui_widget pWidget, int iIndex, int bSelected)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiListViewItemEnabledData(pData, iIndex) ) return XUI_OK;
	if ( pData->iSelectionMode == XUI_SELECTION_SINGLE ) {
		int iSelected = bSelected ? iIndex : (pData->iSelected == iIndex ? -1 : pData->iSelected);
		return __xuiListViewSetSelectedInternal(pWidget, pData, iSelected, 0, 0, XUI_OK);
	}
	return __xuiListViewSetItemSelectionFlag(pWidget, pData, iIndex, bSelected != 0, true, NULL);
}

XUI_API int xuiListViewIsItemSelected(xui_widget pWidget, int iIndex)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return __xuiListViewItemSelectedData(pData, iIndex);
}

#if XUI_ENABLE_MULTI_SELECT || XUI_ENABLE_TRANSFER
/* An embedded checkbox list has independent checkmarks and keyboard focus.
 * Bulk restore must not reveal each selected row or emit user events. */
int xuiInternalListViewApplyChecks(xui_widget view, const int* flags, int count)
{
	xui_list_view_data_t* data = __xuiListViewGetData(view);
	if (!data || data->iSelectionMode == XUI_SELECTION_SINGLE || count != data->iItemCount ||
		(count && !flags)) return XUI_ERROR_INVALID_ARGUMENT;
	data->bCheckList = true;
	data->iSelected = -1;
	for (int i = 0; i < count; ++i) {
		__xuiListViewSetSelectionFlag(data, i, flags[i]);
		if (flags[i] && data->iSelected < 0 && __xuiListViewItemEnabledData(data, i)) data->iSelected = i;
	}
	__xuiListViewIncrement(&data->iChangeCount);
	xuiInternalAccessibilityQueue(view, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	return __xuiListViewInvalidateRows(view, data);
}
#endif

XUI_API int xuiListViewSetNotifyRepeatSelect(xui_widget pWidget, int bNotify)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	int bValue;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bValue = bNotify ? 1 : 0;
	if ( pData->bNotifyRepeatSelect == bValue ) return XUI_OK;
	pData->bNotifyRepeatSelect = bValue;
	return XUI_OK;
}

XUI_API int xuiListViewGetNotifyRepeatSelect(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->bNotifyRepeatSelect : 0;
}

XUI_API int xuiListViewSetScroll(xui_widget pWidget, float fOffsetY)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( (pData == NULL) || (pData->pFrame == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	float before = xuiListViewGetScroll(pWidget);
	int result = xuiScrollFrameSetOffset(pData->pFrame, 0.0f, fOffsetY);
	if (result == XUI_OK && before != xuiListViewGetScroll(pWidget)) __xuiListViewFrameChanged(pData->pFrame, 0, fOffsetY, pWidget);
	return result;
}

XUI_API float xuiListViewGetScroll(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	float fOffsetY;
	fOffsetY = 0.0f;
	if ( (pData != NULL) && (pData->pFrame != NULL) ) {
		(void)xuiScrollFrameGetOffset(pData->pFrame, NULL, &fOffsetY);
	}
	return fOffsetY;
}

XUI_API int xuiListViewEnsureVisible(xui_widget pWidget, int iIndex)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	xui_rect_t tRect;
	if ( (pData == NULL) || (pData->pFrame == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (iIndex < 0) || (iIndex >= pData->iItemCount) ) return XUI_OK;
	tRect = __xuiListViewRowRect(0.0f, 0.0f, 1.0f,
		pData->fItemHeight, iIndex, 0.0f);
	float before = xuiListViewGetScroll(pWidget);
	int result = xuiScrollFrameEnsureRectVisible(pData->pFrame, tRect);
	if (result == XUI_OK && before != xuiListViewGetScroll(pWidget)) __xuiListViewFrameChanged(pData->pFrame, 0, xuiListViewGetScroll(pWidget), pWidget);
	return result;
}

XUI_API int xuiListViewSetScrollbarMode(xui_widget pWidget, int iMode)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( (pData == NULL) || (pData->pFrame == NULL) || !__xuiListViewScrollbarModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetScrollbarMode(pData->pFrame, iMode);
}

XUI_API int xuiListViewGetScrollbarMode(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL && pData->pFrame != NULL) ? xuiScrollFrameGetScrollbarMode(pData->pFrame) : XUI_SCROLLBAR_MODE_COMPACT;
}

XUI_API int xuiListViewSetColors(xui_widget pWidget, uint32_t iBackground, uint32_t iBorder, uint32_t iFocus, uint32_t iRow, uint32_t iHover, uint32_t iSelected, uint32_t iText, uint32_t iDisabledText)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iBackgroundColor == iBackground && pData->iBorderColor == iBorder &&
	     pData->iFocusColor == iFocus && pData->iRowColor == iRow &&
	     pData->iHoverColor == iHover && pData->iSelectedColor == iSelected &&
	     pData->iTextColor == iText && pData->iDisabledTextColor == iDisabledText ) return XUI_OK;
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) return iRet;
	pData->iBackgroundColor = iBackground;
	pData->iBorderColor = iBorder;
	pData->iFocusColor = iFocus;
	pData->iRowColor = iRow;
	pData->iHoverColor = iHover;
	pData->iSelectedColor = iSelected;
	pData->iTextColor = iText;
	pData->iDisabledTextColor = iDisabledText;
	return XUI_OK;
}

XUI_API int xuiListViewGetColors(xui_widget pWidget, uint32_t* pBackground, uint32_t* pBorder, uint32_t* pFocus, uint32_t* pRow, uint32_t* pHover, uint32_t* pSelected, uint32_t* pText, uint32_t* pDisabledText)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pBackground != NULL ) *pBackground = pData->iBackgroundColor;
	if ( pBorder != NULL ) *pBorder = pData->iBorderColor;
	if ( pFocus != NULL ) *pFocus = pData->iFocusColor;
	if ( pRow != NULL ) *pRow = pData->iRowColor;
	if ( pHover != NULL ) *pHover = pData->iHoverColor;
	if ( pSelected != NULL ) *pSelected = pData->iSelectedColor;
	if ( pText != NULL ) *pText = pData->iTextColor;
	if ( pDisabledText != NULL ) *pDisabledText = pData->iDisabledTextColor;
	return XUI_OK;
}

XUI_API int xuiListViewSetScrollbarColors(xui_widget pWidget, uint32_t iTrack, uint32_t iThumb, uint32_t iHover, uint32_t iActive, uint32_t iFocus, uint32_t iDisabled)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	xui_list_view_data_t tCandidate;
	xui_list_view_data_t tResolved;
	int iRet;
	if ( (pData == NULL) || (pData->pFrame == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iTrackColor == iTrack && pData->iThumbColor == iThumb &&
	     pData->iScrollbarHoverColor == iHover && pData->iScrollbarActiveColor == iActive &&
	     pData->iScrollbarFocusColor == iFocus && pData->iScrollbarDisabledColor == iDisabled ) return XUI_OK;
	tCandidate = *pData;
	tCandidate.iTrackColor = iTrack;
	tCandidate.iThumbColor = iThumb;
	tCandidate.iScrollbarHoverColor = iHover;
	tCandidate.iScrollbarActiveColor = iActive;
	tCandidate.iScrollbarFocusColor = iFocus;
	tCandidate.iScrollbarDisabledColor = iDisabled;
	__xuiListViewResolve(pWidget, &tCandidate, &tResolved);
	iRet = __xuiListViewInvalidateRows(pWidget, pData);
	if ( iRet != XUI_OK || !__xuiListViewWidgetAlive(pWidget, pData) ) return iRet;
	iRet = xuiScrollFrameSetColors(pData->pFrame, tResolved.iTrackColor, tResolved.iThumbColor, tResolved.iScrollbarHoverColor, tResolved.iScrollbarActiveColor, tResolved.iScrollbarFocusColor, tResolved.iScrollbarDisabledColor);
	if ( iRet != XUI_OK ) return iRet;
	pData->iTrackColor = iTrack;
	pData->iThumbColor = iThumb;
	pData->iScrollbarHoverColor = iHover;
	pData->iScrollbarActiveColor = iActive;
	pData->iScrollbarFocusColor = iFocus;
	pData->iScrollbarDisabledColor = iDisabled;
	return XUI_OK;
}

XUI_API int xuiListViewGetScrollbarColors(xui_widget pWidget, uint32_t* pTrack, uint32_t* pThumb, uint32_t* pHover, uint32_t* pActive, uint32_t* pFocus, uint32_t* pDisabled)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pTrack != NULL ) *pTrack = pData->iTrackColor;
	if ( pThumb != NULL ) *pThumb = pData->iThumbColor;
	if ( pHover != NULL ) *pHover = pData->iScrollbarHoverColor;
	if ( pActive != NULL ) *pActive = pData->iScrollbarActiveColor;
	if ( pFocus != NULL ) *pFocus = pData->iScrollbarFocusColor;
	if ( pDisabled != NULL ) *pDisabled = pData->iScrollbarDisabledColor;
	return XUI_OK;
}

XUI_API xui_widget xuiListViewGetFrameWidget(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->pFrame : NULL;
}

XUI_API xui_widget xuiListViewGetViewportWidget(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->pViewport : NULL;
}

XUI_API xui_scroll_model_t* xuiListViewGetModel(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL && pData->pFrame != NULL) ? xuiScrollFrameGetModel(pData->pFrame) : NULL;
}

XUI_API int xuiListViewGetScrollSnapshot(xui_widget pWidget, xui_scroll_model_t* pSnapshot)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetScrollSnapshot(pData->pFrame, pSnapshot);
}

XUI_API xui_rect_t xuiListViewGetViewportRect(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return __xuiListViewViewportRectLocal(pWidget, pData);
}

XUI_API xui_rect_t xuiListViewGetItemRect(xui_widget pWidget, int iIndex)
{
	xui_list_view_data_t* pData;
	xui_rect_t tViewport;
	float fOffsetY;

	pData = __xuiListViewGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) {
		return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	tViewport = xuiListViewGetViewportRect(pWidget);
	fOffsetY = 0.0f;
	(void)xuiScrollFrameGetOffset(pData->pFrame, NULL, &fOffsetY);
	return __xuiListViewRowRect((float)tViewport.fX, (float)tViewport.fY,
		(float)tViewport.fW, pData->fItemHeight, iIndex, fOffsetY);
}

XUI_API int xuiListViewGetItemAt(xui_widget pWidget, float fX, float fY)
{
	xui_list_view_data_t* pData;
	xui_rect_t tViewport;

	pData = __xuiListViewGetData(pWidget);
	if ( (pData == NULL) || (pData->fItemHeight <= 0.0f) ) return -1;
	tViewport = xuiListViewGetViewportRect(pWidget);
	if ( !__xuiListViewPointInRect(tViewport, fX, fY) ) return -1;
	return __xuiListViewHitViewportY(pData, fY - tViewport.fY, tViewport.fH);
}

XUI_API int xuiListViewGetHoverIndex(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->iHover : -1;
}

XUI_API int xuiListViewGetFocusIndex(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->iFocus : -1;
}

XUI_API int xuiListViewGetSelectCount(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->iSelectCount : 0;
}

XUI_API int xuiListViewGetChangeCount(xui_widget pWidget)
{
	xui_list_view_data_t* pData = __xuiListViewGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
