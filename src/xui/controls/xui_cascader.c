#include "xui_config.h"
#if XUI_ENABLE_CASCADER
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_pointer_press_internal.h"
#if defined(_WIN32)
#include "xui_native_accessibility_internal.h"
#endif

#include <limits.h>
#include <string.h>

#define XUI_CASCADER_DEFAULT_ITEM_H	32.0f
#define XUI_CASCADER_DEFAULT_COLUMN_W	120.0f
#define XUI_CASCADER_DEFAULT_POPUP_MAX_H	224.0f

enum {
	XUI_CASCADER_HOVER_KEYBOARD,
	XUI_CASCADER_HOVER_POINTER,
	XUI_CASCADER_HOVER_POINTER_HIDDEN
};

typedef struct xui_cascader_data_t {
	xui_widget pPopup;
	xui_widget pPanel;
	xui_font pFont;
	xui_cascader_item_t arrItems[XUI_CASCADER_ITEM_CAPACITY];
	char* arrItemTextStorage[XUI_CASCADER_ITEM_CAPACITY];
	xui_cascader_change_proc onChange;
	void* pChangeUser;
	int iItemCount;
	int arrSelected[XUI_CASCADER_PATH_CAPACITY];
	int iSelectedDepth;
	int iSelectedLeaf;
	int arrActive[XUI_CASCADER_PATH_CAPACITY];
	int iActiveDepth;
	int arrColumnScroll[XUI_CASCADER_PATH_CAPACITY];
	int iHoverColumn;
	int iHoverItem;
	int iHoverSource;
	int iPressedColumn;
	int iPressedItem;
	xui_pointer_owner_t tPointerOwner;
	int bShowAllLevels;
	int bClearable;
	int bSelectAnyLevel;
	int iExpandTrigger;
	int iPopupPlacement;
	int iChangeCount;
	uint64_t iSelectionRevision;
	uint64_t iAccessibleRowBase;
	char sDisplay[512];
	char sPlaceholder[128];
	char sSeparator[24];
	xui_rect_t tTextRect;
	xui_rect_t tButtonRect;
	xui_rect_t tClearRect;
	float fItemHeight;
	float fColumnWidth;
	float fPopupHeight;
	float fPopupMaxHeight;
	float fResolvedPopupWidth;
	float fResolvedPopupHeight;
	uint32_t iTextColor;
	uint32_t iPlaceholderColor;
	uint32_t iDisabledTextColor;
	uint32_t iBackgroundColor;
	uint32_t iHoverBackgroundColor;
	uint32_t iOpenBackgroundColor;
	uint32_t iDisabledBackgroundColor;
	uint32_t iBorderColor;
	uint32_t iHoverBorderColor;
	uint32_t iFocusBorderColor;
	uint32_t iArrowColor;
	uint32_t iDisabledArrowColor;
	uint32_t iButtonColor;
	uint32_t iButtonHoverColor;
	uint32_t iButtonOpenColor;
	uint32_t iPopupPanelColor;
	uint32_t iPopupBorderColor;
	uint32_t iPopupShadowColor;
	uint32_t iPopupTextColor;
	uint32_t iPopupMutedTextColor;
	uint32_t iPopupHoverColor;
	uint32_t iPopupActiveColor;
	uint32_t iPopupSelectedColor;
	uint32_t iPopupActiveTextColor;
	uint32_t iPopupDisabledTextColor;
	uint32_t iPopupSeparatorColor;
	float fBorderWidth;
	uint32_t iChildStyleHash;
	int bChildStyleSynced;
	float fRadius;
	float fPopupRadius;
} xui_cascader_data_t;

static xui_cascader_data_t* __xuiCascaderGetData(xui_widget pWidget);
static int __xuiCascaderApplyPopupStyle(xui_widget pWidget, xui_cascader_data_t* pData);
static int __xuiCascaderSyncState(xui_widget pWidget, xui_cascader_data_t* pData);
static int __xuiCascaderCloseInternal(xui_widget pWidget, xui_cascader_data_t* pData);
static int __xuiCascaderPanelKeyDown(xui_widget pOwner, xui_cascader_data_t* pData, const xui_event_t* pEvent);
static int __xuiCascaderPlacementValid(int iPlacement);
static int __xuiCascaderExpandTriggerValid(int iTrigger);
static void __xuiCascaderTrackPanelSelection(xui_widget pOwner, const xui_cascader_data_t* pData,
	const xui_cascader_data_t* pBefore, bool bReportRemoval);

static int __xuiCascaderAlive(xui_context pContext, xui_widget pWidget,
	const xui_cascader_data_t* pExpected)
{
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext) &&
		xuiInternalWidgetIsValid(pWidget) && __xuiCascaderGetData(pWidget) == pExpected;
}

static void __xuiCascaderRetireAccessibleRows(xui_cascader_data_t* pData)
{
	pData->iAccessibleRowBase += XUI_CASCADER_ITEM_CAPACITY;
}

static void __xuiCascaderPruneAccessibleRows(const xui_cascader_data_t* pData)
{
#if defined(_WIN32)
	/* Disconnect may reenter. Call only after the model and popup state settle. */
	if ( xuiInternalWidgetIsValid(pData->pPanel) )
		xuiInternalNativeAccessibilityRetireVirtualNodes(pData->pPanel, 2u, pData->iAccessibleRowBase + 1u);
#else
	(void)pData;
#endif
}

static void __xuiCascaderRestoreData(xui_cascader_data_t* pData, const xui_cascader_data_t* pOld)
{
	/* A callback may have observed IDs while a popup update was in progress. */
	uint64_t iBase = pData->iAccessibleRowBase;
	*pData = *pOld;
	pData->iAccessibleRowBase = iBase;
}

static void __xuiCascaderQueuePanelFocus(xui_cascader_data_t* pData, int iOldItem)
{
	if ( pData->iHoverItem != iOldItem && pData->pPanel != NULL && xuiPopupIsOpen(pData->pPopup) &&
	     xuiGetFocusWidget(xuiWidgetGetContext(pData->pPanel)) == pData->pPanel )
		xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
}

static int __xuiCascaderAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static uint32_t __xuiCascaderColorWithAlpha(uint32_t iColor, uint32_t iAlpha)
{
	if ( (iColor & 0xffu) == 0 ) return iColor;
	return (iColor & 0xffffff00u) | (iAlpha & 0xffu);
}

static float __xuiCascaderMax(float a, float b)
{
	return (a > b) ? a : b;
}

static float __xuiCascaderMin(float a, float b)
{
	return (a < b) ? a : b;
}

static const char* __xuiCascaderText(const char* sText)
{
	return (sText != NULL) ? sText : "";
}

static int __xuiCascaderRectContains(xui_rect_t r, float x, float y)
{
	return (r.fW > 0.0f) && (r.fH > 0.0f) &&
	       (x >= r.fX) && (y >= r.fY) && (x < r.fX + r.fW) && (y < r.fY + r.fH);
}

static int __xuiCascaderMetricValid(float fValue)
{
	return fValue >= 0.0f && fValue <= XUI_LAYOUT_UNBOUNDED;
}

static float __xuiCascaderLayoutClamp(float fValue)
{
	if ( fValue < -XUI_LAYOUT_UNBOUNDED ) return -XUI_LAYOUT_UNBOUNDED;
	if ( fValue > XUI_LAYOUT_UNBOUNDED ) return XUI_LAYOUT_UNBOUNDED;
	return fValue;
}

static void __xuiCascaderChange(xui_cascader_data_t* pData)
{
	if ( (pData != NULL) && (pData->iChangeCount < INT_MAX) ) pData->iChangeCount++;
}

static void __xuiCascaderCopyText(char* sDst, int iCapacity, const char* sSrc)
{
	if ( (sDst == NULL) || (iCapacity <= 0) ) return;
	(void)xuiInternalUtf8CopyGraphemes(sDst, (size_t)iCapacity,
		(sSrc != NULL) ? sSrc : "");
}

static int __xuiCascaderAppendText(char* sDst, size_t iCapacity, int* pOffset,
	const char* sSrc)
{
	size_t iCopied;
	size_t iLength;

	if ( (sDst == NULL) || (pOffset == NULL) || (*pOffset < 0) ||
	     ((size_t)*pOffset >= iCapacity) ) return 0;
	sSrc = __xuiCascaderText(sSrc);
	iLength = strlen(sSrc);
	iCopied = xuiInternalUtf8CopyGraphemes(sDst + *pOffset,
		iCapacity - (size_t)*pOffset, sSrc);
	*pOffset += (int)iCopied;
	return iCopied == iLength;
}

static char* __xuiCascaderDuplicateText(const char* sText)
{
	return xuiInternalStringDuplicateNullable(sText);
}

static void __xuiCascaderFreeTextArray(char** arrTexts)
{
	int i;

	if ( arrTexts == NULL ) return;
	for ( i = 0; i < XUI_CASCADER_ITEM_CAPACITY; i++ ) {
		xrtFree(arrTexts[i]);
		arrTexts[i] = NULL;
	}
}

static void __xuiCascaderClearItemTexts(xui_cascader_data_t* pData)
{
	if ( pData == NULL ) return;
	__xuiCascaderFreeTextArray(pData->arrItemTextStorage);
}

static int __xuiCascaderItemsValid(const xui_cascader_item_t* pItems, int iCount)
{
	int i;
	int j;
	int iDepth;
	int iItem;
	int iParent;

	if ( (iCount < 0) || (iCount > XUI_CASCADER_ITEM_CAPACITY) ) return 0;
	if ( iCount == 0 ) return 1;
	if ( pItems == NULL ) return 0;
	for ( i = 0; i < iCount; i++ ) {
		iParent = pItems[i].iParent;
		if ( (iParent < -1) || (iParent >= iCount) || (iParent == i) ) return 0;
		if ( (iParent >= 0) && ((pItems[iParent].iFlags & XUI_CASCADER_ITEM_LEAF) != 0u) ) return 0;
		for ( j = 0; j < i; j++ ) {
			if ( (pItems[j].iParent == iParent) && (pItems[j].iValue == pItems[i].iValue) ) return 0;
		}
		iDepth = 0;
		iItem = i;
		while ( iItem >= 0 ) {
			if ( iItem >= iCount ) return 0;
			iDepth++;
			if ( iDepth > XUI_CASCADER_PATH_CAPACITY ) return 0;
			iItem = pItems[iItem].iParent;
		}
	}
	return 1;
}

static int __xuiCascaderItemsEqual(const xui_cascader_data_t* pData,
	const xui_cascader_item_t* pItems, int iCount)
{
	int i;

	if ( (pData == NULL) || (pData->iItemCount != iCount) ) return 0;
	for ( i = 0; i < iCount; i++ ) {
		if ( pData->arrItems[i].iValue != pItems[i].iValue ||
		     pData->arrItems[i].iParent != pItems[i].iParent ||
		     pData->arrItems[i].iFlags != pItems[i].iFlags ||
		     pData->arrItems[i].pUser != pItems[i].pUser ||
		     strcmp(__xuiCascaderText(pData->arrItems[i].sText),
		            __xuiCascaderText(pItems[i].sText)) != 0 ) return 0;
	}
	return 1;
}

static int __xuiCascaderDescSelectionValid(const xui_cascader_desc_t* pDesc)
{
	int parent;
	int item;
	int i;
	int j;
	int hasChildren;

	if ( pDesc == NULL || pDesc->iSelectedDepth == 0 ) return 1;
	parent = -1;
	item = -1;
	for ( i = 0; i < pDesc->iSelectedDepth; i++ ) {
		item = -1;
		for ( j = 0; j < pDesc->iItemCount; j++ ) {
			if ( pDesc->arrItems[j].iParent == parent &&
			     pDesc->arrItems[j].iValue == pDesc->arrSelectedValues[i] ) {
				item = j;
				break;
			}
		}
		if ( item < 0 || (pDesc->arrItems[item].iFlags & XUI_CASCADER_ITEM_DISABLED) != 0u ) return 0;
		parent = item;
	}
	if ( pDesc->bSelectAnyLevel ) return 1;
	hasChildren = 0;
	for ( i = 0; i < pDesc->iItemCount; i++ ) {
		if ( pDesc->arrItems[i].iParent == item ) {
			hasChildren = 1;
			break;
		}
	}
	return !hasChildren;
}

static int __xuiCascaderDescValid(const xui_cascader_desc_t* pDesc)
{
	if ( pDesc == NULL ) return 1;
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) return 0;
	if ( !__xuiCascaderItemsValid(pDesc->arrItems, pDesc->iItemCount) ) return 0;
	if ( (pDesc->iSelectedDepth < 0) || (pDesc->iSelectedDepth > XUI_CASCADER_PATH_CAPACITY) ) return 0;
	if ( (pDesc->iSelectedDepth > 0) && (pDesc->arrSelectedValues == NULL) ) return 0;
	if ( (pDesc->iSelectedDepth > 0) && (pDesc->iItemCount == 0) ) return 0;
	if ( !__xuiCascaderDescSelectionValid(pDesc) ) return 0;
	if ( !__xuiCascaderExpandTriggerValid(pDesc->iExpandTrigger) ||
	     !__xuiCascaderPlacementValid(pDesc->iPopupPlacement) ) return 0;
	if ( !__xuiCascaderMetricValid(pDesc->fItemHeight) ||
	     !__xuiCascaderMetricValid(pDesc->fColumnWidth) ||
	     !__xuiCascaderMetricValid(pDesc->fPopupHeight) ||
	     !__xuiCascaderMetricValid(pDesc->fPopupMaxHeight) ||
	     !__xuiCascaderMetricValid(pDesc->fBorderWidth) ) return 0;
	return 1;
}

static int __xuiCascaderPlacementValid(int iPlacement)
{
	return (iPlacement == XUI_CASCADER_POPUP_AUTO) ||
	       (iPlacement == XUI_CASCADER_POPUP_BOTTOM) ||
	       (iPlacement == XUI_CASCADER_POPUP_TOP);
}

static int __xuiCascaderExpandTriggerValid(int iTrigger)
{
	return (iTrigger == XUI_CASCADER_EXPAND_CLICK) || (iTrigger == XUI_CASCADER_EXPAND_HOVER);
}

static int __xuiCascaderStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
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

static int __xuiCascaderStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) &&
	     (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) &&
	     __xuiCascaderMetricValid(tProperty.tValue.fFloat) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static xui_font __xuiCascaderStyleFont(xui_widget pWidget, xui_font pBaseFont)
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

static void __xuiCascaderDefaults(xui_cascader_data_t* pData)
{
	int i;

	memset(pData, 0, sizeof(*pData));
	for ( i = 0; i < XUI_CASCADER_PATH_CAPACITY; i++ ) {
		pData->arrSelected[i] = -1;
		pData->arrActive[i] = -1;
	}
	pData->iSelectedLeaf = -1;
	pData->iHoverColumn = -1;
	pData->iHoverItem = -1;
	pData->iPressedColumn = -1;
	pData->iPressedItem = -1;
	pData->bShowAllLevels = 1;
	pData->iExpandTrigger = XUI_CASCADER_EXPAND_CLICK;
	pData->iPopupPlacement = XUI_CASCADER_POPUP_AUTO;
	pData->fItemHeight = XUI_CASCADER_DEFAULT_ITEM_H;
	pData->fColumnWidth = XUI_CASCADER_DEFAULT_COLUMN_W;
	pData->fPopupMaxHeight = XUI_CASCADER_DEFAULT_POPUP_MAX_H;
	pData->iTextColor = XUI_COLOR_RGBA(36, 52, 72, 255);
	pData->iPlaceholderColor = XUI_COLOR_RGBA(132, 146, 162, 225);
	pData->iDisabledTextColor = XUI_COLOR_RGBA(132, 146, 162, 190);
	pData->iBackgroundColor = XUI_COLOR_RGBA(250, 253, 255, 255);
	pData->iHoverBackgroundColor = XUI_COLOR_RGBA(238, 247, 252, 255);
	pData->iOpenBackgroundColor = XUI_COLOR_RGBA(246, 252, 250, 255);
	pData->iDisabledBackgroundColor = XUI_COLOR_RGBA(235, 240, 245, 255);
	pData->iBorderColor = XUI_COLOR_RGBA(182, 204, 224, 255);
	pData->iHoverBorderColor = XUI_COLOR_RGBA(94, 180, 142, 255);
	pData->iFocusBorderColor = XUI_COLOR_RGBA(16, 185, 129, 255);
	pData->iArrowColor = XUI_COLOR_RGBA(62, 88, 112, 255);
	pData->iDisabledArrowColor = XUI_COLOR_RGBA(148, 160, 174, 180);
	pData->iButtonColor = XUI_COLOR_RGBA(246, 250, 253, 255);
	pData->iButtonHoverColor = XUI_COLOR_RGBA(230, 246, 238, 255);
	pData->iButtonOpenColor = XUI_COLOR_RGBA(220, 242, 232, 255);
	pData->iPopupPanelColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	pData->iPopupBorderColor = XUI_COLOR_RGBA(219, 228, 236, 255);
	pData->iPopupShadowColor = XUI_COLOR_RGBA(16, 35, 54, 38);
	pData->iPopupTextColor = XUI_COLOR_RGBA(28, 42, 58, 255);
	pData->iPopupMutedTextColor = XUI_COLOR_RGBA(86, 106, 126, 255);
	pData->iPopupHoverColor = XUI_COLOR_RGBA(238, 249, 244, 255);
	pData->iPopupActiveColor = XUI_COLOR_RGBA(16, 185, 129, 255);
	pData->iPopupSelectedColor = XUI_COLOR_RGBA(226, 247, 238, 255);
	pData->iPopupActiveTextColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	pData->iPopupDisabledTextColor = XUI_COLOR_RGBA(150, 162, 174, 185);
	pData->iPopupSeparatorColor = XUI_COLOR_RGBA(226, 233, 240, 255);
	pData->fBorderWidth = 1.0f;
	__xuiCascaderCopyText(pData->sPlaceholder, (int)sizeof(pData->sPlaceholder), "Select");
	__xuiCascaderCopyText(pData->sSeparator, (int)sizeof(pData->sSeparator), " / ");
}

static void __xuiCascaderApplyDesc(xui_cascader_data_t* pData, const xui_cascader_desc_t* pDesc)
{
	if ( (pData == NULL) || (pDesc == NULL) ) return;
	pData->pFont = pDesc->pFont;
	if ( pDesc->bShowLastLevelOnly ) pData->bShowAllLevels = 0;
	if ( pDesc->bClearable ) pData->bClearable = 1;
	if ( pDesc->bSelectAnyLevel ) pData->bSelectAnyLevel = 1;
	if ( __xuiCascaderExpandTriggerValid(pDesc->iExpandTrigger) ) pData->iExpandTrigger = pDesc->iExpandTrigger;
	if ( __xuiCascaderPlacementValid(pDesc->iPopupPlacement) ) pData->iPopupPlacement = pDesc->iPopupPlacement;
	if ( pDesc->sPlaceholder != NULL ) __xuiCascaderCopyText(pData->sPlaceholder, (int)sizeof(pData->sPlaceholder), pDesc->sPlaceholder);
	if ( pDesc->sSeparator != NULL ) __xuiCascaderCopyText(pData->sSeparator, (int)sizeof(pData->sSeparator), pDesc->sSeparator);
	if ( pDesc->fItemHeight > 0.0f ) pData->fItemHeight = pDesc->fItemHeight;
	if ( pDesc->fColumnWidth > 0.0f ) pData->fColumnWidth = pDesc->fColumnWidth;
	if ( pDesc->fPopupHeight > 0.0f ) pData->fPopupHeight = pDesc->fPopupHeight;
	if ( pDesc->fPopupMaxHeight > 0.0f ) pData->fPopupMaxHeight = pDesc->fPopupMaxHeight;
	if ( __xuiCascaderAlpha(pDesc->iTextColor) != 0 ) pData->iTextColor = pDesc->iTextColor;
	if ( __xuiCascaderAlpha(pDesc->iPlaceholderColor) != 0 ) pData->iPlaceholderColor = pDesc->iPlaceholderColor;
	if ( __xuiCascaderAlpha(pDesc->iDisabledTextColor) != 0 ) pData->iDisabledTextColor = pDesc->iDisabledTextColor;
	if ( __xuiCascaderAlpha(pDesc->iBackgroundColor) != 0 ) pData->iBackgroundColor = pDesc->iBackgroundColor;
	if ( __xuiCascaderAlpha(pDesc->iHoverBackgroundColor) != 0 ) pData->iHoverBackgroundColor = pDesc->iHoverBackgroundColor;
	if ( __xuiCascaderAlpha(pDesc->iOpenBackgroundColor) != 0 ) pData->iOpenBackgroundColor = pDesc->iOpenBackgroundColor;
	if ( __xuiCascaderAlpha(pDesc->iDisabledBackgroundColor) != 0 ) pData->iDisabledBackgroundColor = pDesc->iDisabledBackgroundColor;
	if ( __xuiCascaderAlpha(pDesc->iBorderColor) != 0 ) pData->iBorderColor = pDesc->iBorderColor;
	if ( __xuiCascaderAlpha(pDesc->iHoverBorderColor) != 0 ) pData->iHoverBorderColor = pDesc->iHoverBorderColor;
	if ( __xuiCascaderAlpha(pDesc->iFocusBorderColor) != 0 ) pData->iFocusBorderColor = pDesc->iFocusBorderColor;
	if ( __xuiCascaderAlpha(pDesc->iArrowColor) != 0 ) pData->iArrowColor = pDesc->iArrowColor;
	if ( __xuiCascaderAlpha(pDesc->iDisabledArrowColor) != 0 ) pData->iDisabledArrowColor = pDesc->iDisabledArrowColor;
	if ( __xuiCascaderAlpha(pDesc->iButtonColor) != 0 ) pData->iButtonColor = pDesc->iButtonColor;
	if ( __xuiCascaderAlpha(pDesc->iButtonHoverColor) != 0 ) pData->iButtonHoverColor = pDesc->iButtonHoverColor;
	if ( __xuiCascaderAlpha(pDesc->iButtonOpenColor) != 0 ) pData->iButtonOpenColor = pDesc->iButtonOpenColor;
	if ( __xuiCascaderAlpha(pDesc->iPopupPanelColor) != 0 ) pData->iPopupPanelColor = pDesc->iPopupPanelColor;
	if ( __xuiCascaderAlpha(pDesc->iPopupBorderColor) != 0 ) pData->iPopupBorderColor = pDesc->iPopupBorderColor;
	if ( pDesc->iPopupShadowColor != 0 ) pData->iPopupShadowColor = pDesc->iPopupShadowColor;
	if ( __xuiCascaderAlpha(pDesc->iPopupTextColor) != 0 ) pData->iPopupTextColor = pDesc->iPopupTextColor;
	if ( __xuiCascaderAlpha(pDesc->iPopupMutedTextColor) != 0 ) pData->iPopupMutedTextColor = pDesc->iPopupMutedTextColor;
	if ( __xuiCascaderAlpha(pDesc->iPopupHoverColor) != 0 ) pData->iPopupHoverColor = pDesc->iPopupHoverColor;
	if ( __xuiCascaderAlpha(pDesc->iPopupActiveColor) != 0 ) pData->iPopupActiveColor = pDesc->iPopupActiveColor;
	if ( __xuiCascaderAlpha(pDesc->iPopupSelectedColor) != 0 ) pData->iPopupSelectedColor = pDesc->iPopupSelectedColor;
	if ( __xuiCascaderAlpha(pDesc->iPopupActiveTextColor) != 0 ) pData->iPopupActiveTextColor = pDesc->iPopupActiveTextColor;
	if ( __xuiCascaderAlpha(pDesc->iPopupDisabledTextColor) != 0 ) pData->iPopupDisabledTextColor = pDesc->iPopupDisabledTextColor;
	if ( __xuiCascaderAlpha(pDesc->iPopupSeparatorColor) != 0 ) pData->iPopupSeparatorColor = pDesc->iPopupSeparatorColor;
	if ( pDesc->fBorderWidth > 0.0f ) pData->fBorderWidth = pDesc->fBorderWidth;
}

static void __xuiCascaderResolve(xui_widget pWidget, xui_cascader_data_t* pData, xui_cascader_data_t* pResolved)
{
	*pResolved = *pData;
	pResolved->pFont = (pData->pFont != NULL) ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
	pResolved->pFont = __xuiCascaderStyleFont(pWidget, pResolved->pFont);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.text.color", &pResolved->iTextColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.placeholder.color", &pResolved->iPlaceholderColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.background.color", &pResolved->iBackgroundColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.background.hover_color", &pResolved->iHoverBackgroundColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.background.open_color", &pResolved->iOpenBackgroundColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.border.color", &pResolved->iBorderColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.border.hover_color", &pResolved->iHoverBorderColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.border.focus_color", &pResolved->iFocusBorderColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.arrow.color", &pResolved->iArrowColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.text.disabled_color", &pResolved->iDisabledTextColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.background.disabled_color", &pResolved->iDisabledBackgroundColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.arrow.disabled_color", &pResolved->iDisabledArrowColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.button.color", &pResolved->iButtonColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.button.hover_color", &pResolved->iButtonHoverColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.button.open_color", &pResolved->iButtonOpenColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.panel_color", &pResolved->iPopupPanelColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.border_color", &pResolved->iPopupBorderColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.shadow_color", &pResolved->iPopupShadowColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.text_color", &pResolved->iPopupTextColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.muted_text_color", &pResolved->iPopupMutedTextColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.hover_color", &pResolved->iPopupHoverColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.active_color", &pResolved->iPopupActiveColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.selected_color", &pResolved->iPopupSelectedColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.active_text_color", &pResolved->iPopupActiveTextColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.disabled_text_color", &pResolved->iPopupDisabledTextColor);
	(void)__xuiCascaderStyleColor(pWidget, "cascader.popup.separator_color", &pResolved->iPopupSeparatorColor);
	(void)__xuiCascaderStyleFloat(pWidget, "cascader.border.width", &pResolved->fBorderWidth);
}

static int __xuiCascaderItemEnabled(const xui_cascader_data_t* pData, int iItem)
{
	if ( (pData == NULL) || (iItem < 0) || (iItem >= pData->iItemCount) ) return 0;
	return (pData->arrItems[iItem].iFlags & XUI_CASCADER_ITEM_DISABLED) == 0u;
}

static int __xuiCascaderItemHasChildren(const xui_cascader_data_t* pData, int iItem)
{
	int i;

	if ( (pData == NULL) || (iItem < 0) || (iItem >= pData->iItemCount) ) return 0;
	if ( (pData->arrItems[iItem].iFlags & XUI_CASCADER_ITEM_LEAF) != 0u ) return 0;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( pData->arrItems[i].iParent == iItem ) return 1;
	}
	return 0;
}

static int __xuiCascaderChildCount(const xui_cascader_data_t* pData, int iParent)
{
	int i;
	int n;

	if ( pData == NULL ) return 0;
	n = 0;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( pData->arrItems[i].iParent == iParent ) n++;
	}
	return n;
}

static int __xuiCascaderChildAt(const xui_cascader_data_t* pData, int iParent, int iOrdinal)
{
	int i;
	int n;

	if ( (pData == NULL) || (iOrdinal < 0) ) return -1;
	n = 0;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( pData->arrItems[i].iParent == iParent ) {
			if ( n == iOrdinal ) return i;
			n++;
		}
	}
	return -1;
}

static int __xuiCascaderFirstEnabledChild(const xui_cascader_data_t* pData, int iParent)
{
	int i;

	if ( pData == NULL ) return -1;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( (pData->arrItems[i].iParent == iParent) && __xuiCascaderItemEnabled(pData, i) ) return i;
	}
	return -1;
}

static int __xuiCascaderChildOrdinal(const xui_cascader_data_t* pData, int iParent, int iItem)
{
	int i;
	int n;

	if ( pData == NULL ) return -1;
	n = 0;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( pData->arrItems[i].iParent == iParent ) {
			if ( i == iItem ) return n;
			n++;
		}
	}
	return -1;
}

static int __xuiCascaderFindChildByValue(const xui_cascader_data_t* pData, int iParent, int iValue)
{
	int i;

	if ( pData == NULL ) return -1;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		if ( (pData->arrItems[i].iParent == iParent) && (pData->arrItems[i].iValue == iValue) ) return i;
	}
	return -1;
}

static int __xuiCascaderBuildPathToItem(const xui_cascader_data_t* pData, int iItem, int* arrPath, int iCapacity)
{
	int arrReverse[XUI_CASCADER_PATH_CAPACITY];
	int iDepth;
	int i;

	if ( (pData == NULL) || (iItem < 0) || (iItem >= pData->iItemCount) || (arrPath == NULL) || (iCapacity <= 0) ) return 0;
	iDepth = 0;
	while ( (iItem >= 0) && (iItem < pData->iItemCount) && (iDepth < XUI_CASCADER_PATH_CAPACITY) ) {
		arrReverse[iDepth++] = iItem;
		iItem = pData->arrItems[iItem].iParent;
	}
	if ( iDepth > iCapacity ) return 0;
	for ( i = 0; i < iDepth; i++ ) {
		arrPath[i] = arrReverse[iDepth - i - 1];
	}
	return iDepth;
}

static int __xuiCascaderColumnParent(const xui_cascader_data_t* pData, int iColumn)
{
	if ( iColumn <= 0 ) return -1;
	if ( (pData == NULL) || (iColumn > pData->iActiveDepth) ) return -2;
	return pData->arrActive[iColumn - 1];
}

static int __xuiCascaderColumnCount(const xui_cascader_data_t* pData)
{
	int i;
	int n;

	if ( pData == NULL ) return 0;
	n = 1;
	for ( i = 0; i < pData->iActiveDepth && i < XUI_CASCADER_PATH_CAPACITY; i++ ) {
		if ( (pData->arrActive[i] < 0) || (pData->arrActive[i] >= pData->iItemCount) ) break;
		n = i + 1;
		if ( __xuiCascaderItemHasChildren(pData, pData->arrActive[i]) && (n < XUI_CASCADER_PATH_CAPACITY) ) {
			n = i + 2;
		} else {
			break;
		}
	}
	if ( n < 1 ) n = 1;
	if ( n > XUI_CASCADER_PATH_CAPACITY ) n = XUI_CASCADER_PATH_CAPACITY;
	return n;
}

static int __xuiCascaderAccessibleRowColumn(const xui_cascader_data_t* pData, int iItem)
{
	if ( iItem >= 0 && iItem < pData->iItemCount ) {
		int iParent = pData->arrItems[iItem].iParent;
		int iColumns = __xuiCascaderColumnCount(pData);
		for ( int i = 0; i < iColumns; i++ ) {
			if ( __xuiCascaderColumnParent(pData, i) == iParent ) return i;
		}
	}
	return -1;
}

static int __xuiCascaderSameAccessibleColumns(const xui_cascader_data_t* pBefore, const xui_cascader_data_t* pAfter)
{
	int iCount = __xuiCascaderColumnCount(pBefore);
	if ( iCount != __xuiCascaderColumnCount(pAfter) ) return 0;
	for ( int i = 1; i < iCount; i++ ) {
		if ( __xuiCascaderColumnParent(pBefore, i) != __xuiCascaderColumnParent(pAfter, i) ) return 0;
	}
	return 1;
}

static int __xuiCascaderExposedSelection(const xui_cascader_data_t* pData)
{
	/* The popup Selection pattern contains only rows in the current columns. */
	return __xuiCascaderAccessibleRowColumn(pData, pData->iSelectedLeaf) >= 0 ? pData->iSelectedLeaf : -1;
}

static void __xuiCascaderQueueAccessibleColumnChanges(const xui_cascader_data_t* pData,
	const xui_cascader_data_t* pBefore)
{
	if ( !__xuiCascaderSameAccessibleColumns(pBefore, pData) )
		xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	if ( __xuiCascaderExposedSelection(pBefore) != __xuiCascaderExposedSelection(pData) )
		xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
}

static int __xuiCascaderVisibleRows(const xui_cascader_data_t* pData)
{
	float fRows;
	int n;

	if ( (pData == NULL) || (pData->fItemHeight <= 0.0f) ) return 1;
	fRows = pData->fResolvedPopupHeight / pData->fItemHeight;
	if ( fRows >= (float)XUI_CASCADER_ITEM_CAPACITY ) return XUI_CASCADER_ITEM_CAPACITY;
	n = (fRows > 0.0f) ? (int)fRows : 0;
	if ( n < 1 ) n = 1;
	return n;
}

static void __xuiCascaderResolvePopupSize(xui_cascader_data_t* pData)
{
	int i;
	int columns;
	int rows;
	int maxRows;
	float h;

	if ( pData == NULL ) return;
	columns = __xuiCascaderColumnCount(pData);
	maxRows = 1;
	for ( i = 0; i < columns; i++ ) {
		rows = __xuiCascaderChildCount(pData, __xuiCascaderColumnParent(pData, i));
		if ( rows > maxRows ) maxRows = rows;
	}
	pData->fResolvedPopupWidth = __xuiCascaderMax(1.0f,
		__xuiCascaderLayoutClamp(pData->fColumnWidth * (float)columns));
	if ( pData->fPopupHeight > 0.0f ) {
		h = pData->fPopupHeight;
	} else {
		h = __xuiCascaderLayoutClamp((float)maxRows * pData->fItemHeight);
		if ( pData->fPopupMaxHeight > 0.0f ) h = __xuiCascaderMin(h, pData->fPopupMaxHeight);
	}
	if ( h < pData->fItemHeight ) h = pData->fItemHeight;
	pData->fResolvedPopupHeight = h;
}

static void __xuiCascaderClampScrolls(xui_cascader_data_t* pData)
{
	int i;
	int columns;
	int count;
	int visible;
	int maxScroll;

	if ( pData == NULL ) return;
	__xuiCascaderResolvePopupSize(pData);
	columns = __xuiCascaderColumnCount(pData);
	visible = __xuiCascaderVisibleRows(pData);
	for ( i = 0; i < XUI_CASCADER_PATH_CAPACITY; i++ ) {
		if ( i >= columns ) {
			pData->arrColumnScroll[i] = 0;
			continue;
		}
		count = __xuiCascaderChildCount(pData, __xuiCascaderColumnParent(pData, i));
		maxScroll = count - visible;
		if ( maxScroll < 0 ) maxScroll = 0;
		if ( pData->arrColumnScroll[i] < 0 ) pData->arrColumnScroll[i] = 0;
		if ( pData->arrColumnScroll[i] > maxScroll ) pData->arrColumnScroll[i] = maxScroll;
	}
}

static void __xuiCascaderEnsureItemVisible(xui_cascader_data_t* pData, int iColumn, int iItem)
{
	int parent;
	int ordinal;
	int visible;

	if ( (pData == NULL) || (iColumn < 0) || (iColumn >= XUI_CASCADER_PATH_CAPACITY) || (iItem < 0) ) return;
	__xuiCascaderClampScrolls(pData);
	parent = __xuiCascaderColumnParent(pData, iColumn);
	ordinal = __xuiCascaderChildOrdinal(pData, parent, iItem);
	if ( ordinal < 0 ) return;
	visible = __xuiCascaderVisibleRows(pData);
	if ( ordinal < pData->arrColumnScroll[iColumn] ) pData->arrColumnScroll[iColumn] = ordinal;
	if ( ordinal >= pData->arrColumnScroll[iColumn] + visible ) pData->arrColumnScroll[iColumn] = ordinal - visible + 1;
	__xuiCascaderClampScrolls(pData);
}

static xui_rect_t __xuiCascaderPanelItemRect(const xui_cascader_data_t* pData, int iColumn, int iItem)
{
	xui_rect_t r;
	int parent;
	int ordinal;

	r = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	if ( (pData == NULL) || (iColumn < 0) || (iColumn >= __xuiCascaderColumnCount(pData)) || (iItem < 0) ) return r;
	parent = __xuiCascaderColumnParent(pData, iColumn);
	ordinal = __xuiCascaderChildOrdinal(pData, parent, iItem);
	if ( ordinal < 0 ) return r;
	r.fX = __xuiCascaderLayoutClamp(pData->fColumnWidth * (float)iColumn);
	r.fY = __xuiCascaderLayoutClamp(pData->fItemHeight *
		(float)(ordinal - pData->arrColumnScroll[iColumn]));
	r.fW = pData->fColumnWidth;
	r.fH = pData->fItemHeight;
	return xuiInternalSnapRect(r);
}

static int __xuiCascaderInvalidatePanelItem(xui_widget pPanel, xui_cascader_data_t* pData, int iColumn, int iItem)
{
	xui_rect_t tRect;

	if ( (pPanel == NULL) || (pData == NULL) || (iColumn < 0) || (iItem < 0) ) {
		return XUI_OK;
	}
	tRect = __xuiCascaderPanelItemRect(pData, iColumn, iItem);
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	tRect.fX -= 2.0f;
	tRect.fY -= 2.0f;
	tRect.fW += 4.0f;
	tRect.fH += 4.0f;
	return xuiWidgetInvalidateRect(pPanel, tRect, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static void __xuiCascaderSyncDisplay(xui_cascader_data_t* pData)
{
	int i;
	int offset;
	const char* sSep;

	if ( pData == NULL ) return;
	pData->sDisplay[0] = '\0';
	if ( (pData->iSelectedDepth <= 0) || (pData->iSelectedLeaf < 0) ) return;
	if ( !pData->bShowAllLevels ) {
		__xuiCascaderCopyText(pData->sDisplay, (int)sizeof(pData->sDisplay), pData->arrItems[pData->iSelectedLeaf].sText);
		return;
	}
	offset = 0;
	sSep = __xuiCascaderText(pData->sSeparator);
	for ( i = 0; i < pData->iSelectedDepth; i++ ) {
		if ( (pData->arrSelected[i] < 0) || (pData->arrSelected[i] >= pData->iItemCount) ) break;
		if ( i > 0 && !__xuiCascaderAppendText(pData->sDisplay,
		     sizeof(pData->sDisplay), &offset, sSep) ) break;
		if ( !__xuiCascaderAppendText(pData->sDisplay, sizeof(pData->sDisplay),
		     &offset, pData->arrItems[pData->arrSelected[i]].sText) ) break;
	}
}

static void __xuiCascaderSetActivePath(xui_cascader_data_t* pData, const int* arrPath, int iDepth)
{
	int i;

	if ( pData == NULL ) return;
	if ( iDepth < 0 ) iDepth = 0;
	if ( iDepth > XUI_CASCADER_PATH_CAPACITY ) iDepth = XUI_CASCADER_PATH_CAPACITY;
	for ( i = 0; i < XUI_CASCADER_PATH_CAPACITY; i++ ) {
		pData->arrActive[i] = (i < iDepth && arrPath != NULL) ? arrPath[i] : -1;
	}
	pData->iActiveDepth = iDepth;
	__xuiCascaderClampScrolls(pData);
	for ( i = 0; i < pData->iActiveDepth; i++ ) __xuiCascaderEnsureItemVisible(pData, i, pData->arrActive[i]);
}

static void __xuiCascaderSetActiveToItem(xui_cascader_data_t* pData, int iItem)
{
	int arrPath[XUI_CASCADER_PATH_CAPACITY];
	int depth;

	if ( pData == NULL ) return;
	depth = __xuiCascaderBuildPathToItem(pData, iItem, arrPath, XUI_CASCADER_PATH_CAPACITY);
	__xuiCascaderSetActivePath(pData, arrPath, depth);
}

static void __xuiCascaderSyncActiveFromSelected(xui_cascader_data_t* pData)
{
	if ( pData == NULL ) return;
	pData->iHoverSource = XUI_CASCADER_HOVER_KEYBOARD;
	if ( pData->iSelectedDepth > 0 ) {
		__xuiCascaderSetActivePath(pData, pData->arrSelected, pData->iSelectedDepth);
		pData->iHoverColumn = pData->iSelectedDepth - 1;
		pData->iHoverItem = pData->iSelectedLeaf;
	} else {
		__xuiCascaderSetActivePath(pData, NULL, 0);
		pData->iHoverColumn = 0;
		pData->iHoverItem = __xuiCascaderFirstEnabledChild(pData, -1);
	}
	__xuiCascaderEnsureItemVisible(pData, pData->iHoverColumn, pData->iHoverItem);
}

static int __xuiCascaderCancelPanelPress(xui_widget pOwner, xui_cascader_data_t* pData)
{
	xui_widget pPanel;
	xui_context pContext;

	if ( pData == NULL ) return XUI_OK;
	pPanel = pData->pPanel;
	pContext = (pOwner != NULL) ? xuiWidgetGetContext(pOwner) : NULL;
	pData->iPressedColumn = -1;
	pData->iPressedItem = -1;
	return xuiInternalPointerOwnerCancel(pContext, pPanel, &pData->tPointerOwner);
}

static int __xuiCascaderNotifyChange(xui_widget pWidget, xui_cascader_data_t* pData)
{
	xui_cascader_change_proc onChange;
	int arrValues[XUI_CASCADER_PATH_CAPACITY];
	int i;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	onChange = pData->onChange;
	if ( onChange == NULL ) return XUI_OK;
	for ( i = 0; i < pData->iSelectedDepth; i++ ) {
		arrValues[i] = pData->arrItems[pData->arrSelected[i]].iValue;
	}
	XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onChange, xui_cascader_change_proc, pData->pChangeUser, pWidget, pData->iSelectedLeaf, (pData->iSelectedDepth > 0) ? arrValues : NULL, pData->iSelectedDepth);
	return XUI_OK;
}

static int __xuiCascaderInvalidateModelWidgets(xui_widget pWidget,
	xui_cascader_data_t* pData)
{
	int iRet;

	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( (iRet == XUI_OK) && (pData->pPanel != NULL) ) {
		iRet = xuiWidgetInvalidate(pData->pPanel,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return iRet;
}

static int __xuiCascaderSetSelectedItem(xui_widget pWidget, xui_cascader_data_t* pData, int iItem,
	int bNotify, int bTrackPanelSelection)
{
	xui_cascader_data_t tOld;
	xui_context pContext;
	int arrPath[XUI_CASCADER_PATH_CAPACITY];
	int bOpen;
	int depth;
	int i;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (iItem < 0) || (iItem >= pData->iItemCount) ||
	     !__xuiCascaderItemEnabled(pData, iItem) ||
	     (!pData->bSelectAnyLevel && __xuiCascaderItemHasChildren(pData, iItem)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	depth = __xuiCascaderBuildPathToItem(pData, iItem, arrPath, XUI_CASCADER_PATH_CAPACITY);
	if ( depth <= 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0; i < depth; i++ ) {
		if ( !__xuiCascaderItemEnabled(pData, arrPath[i]) ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iSelectedLeaf == iItem ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->tPointerOwner.bActive ) {
		iRet = __xuiCascaderCancelPanelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	iRet = __xuiCascaderInvalidateModelWidgets(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	tOld = *pData;
	bOpen = xuiPopupIsOpen(pData->pPopup);
	for ( i = 0; i < XUI_CASCADER_PATH_CAPACITY; i++ ) {
		pData->arrSelected[i] = (i < depth) ? arrPath[i] : -1;
	}
	pData->iSelectedDepth = depth;
	pData->iSelectedLeaf = iItem;
	pData->iSelectionRevision++;
	__xuiCascaderSyncDisplay(pData);
	__xuiCascaderSetActivePath(pData, arrPath, depth);
	pData->iHoverColumn = depth - 1;
	pData->iHoverItem = iItem;
	pData->iHoverSource = XUI_CASCADER_HOVER_KEYBOARD;
	if ( bOpen ) {
		iRet = __xuiCascaderApplyPopupStyle(pWidget, pData);
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return iRet;
		if ( iRet != XUI_OK ) {
			__xuiCascaderRestoreData(pData, &tOld);
			(void)__xuiCascaderApplyPopupStyle(pWidget, pData);
			return iRet;
		}
	}
	__xuiCascaderChange(pData);
	if ( xuiPopupIsOpen(pData->pPopup) ) {
		if ( bOpen && bTrackPanelSelection ) __xuiCascaderTrackPanelSelection(pWidget, pData, &tOld, false);
		__xuiCascaderQueueAccessibleColumnChanges(pData, &tOld);
		__xuiCascaderQueuePanelFocus(pData, tOld.iHoverItem);
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	return bNotify ? __xuiCascaderNotifyChange(pWidget, pData) : XUI_OK;
}

static int __xuiCascaderClearInternal(xui_widget pWidget, xui_cascader_data_t* pData, int bNotify, bool bKeepOpenPath)
{
	xui_cascader_data_t tOld;
	xui_context pContext;
	int bOpen;
	int i;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->tPointerOwner.bActive ) {
		iRet = __xuiCascaderCancelPanelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	if ( pData->iSelectedDepth <= 0 && pData->iSelectedLeaf < 0 ) return XUI_OK;
	iRet = __xuiCascaderInvalidateModelWidgets(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	tOld = *pData;
	bOpen = (pData->pPopup != NULL) && xuiPopupIsOpen(pData->pPopup);
	for ( i = 0; i < XUI_CASCADER_PATH_CAPACITY; i++ ) pData->arrSelected[i] = -1;
	pData->iSelectedDepth = 0;
	pData->iSelectedLeaf = -1;
	pData->iSelectionRevision++;
	pData->sDisplay[0] = '\0';
	if ( !bKeepOpenPath ) {
		__xuiCascaderSetActivePath(pData, NULL, 0);
		pData->iHoverColumn = bOpen ? 0 : -1;
		pData->iHoverItem = bOpen ? __xuiCascaderFirstEnabledChild(pData, -1) : -1;
		pData->iHoverSource = XUI_CASCADER_HOVER_KEYBOARD;
	}
	if ( bOpen && !bKeepOpenPath ) {
		iRet = __xuiCascaderApplyPopupStyle(pWidget, pData);
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return iRet;
		if ( iRet != XUI_OK ) {
			__xuiCascaderRestoreData(pData, &tOld);
			(void)__xuiCascaderApplyPopupStyle(pWidget, pData);
			return iRet;
		}
	}
	__xuiCascaderChange(pData);
	if ( xuiPopupIsOpen(pData->pPopup) ) {
		if ( bOpen ) __xuiCascaderTrackPanelSelection(pWidget, pData, &tOld, bKeepOpenPath);
		__xuiCascaderQueueAccessibleColumnChanges(pData, &tOld);
		__xuiCascaderQueuePanelFocus(pData, tOld.iHoverItem);
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	return bNotify ? __xuiCascaderNotifyChange(pWidget, pData) : XUI_OK;
}

static int __xuiCascaderSetSelectedPathInternal(xui_widget pWidget, xui_cascader_data_t* pData, const int* arrValues, int iDepth, int bNotify)
{
	int parent;
	int item;
	int i;

	if ( (pWidget == NULL) || (pData == NULL) || (iDepth < 0) || (iDepth > XUI_CASCADER_PATH_CAPACITY) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iDepth == 0 ) return __xuiCascaderClearInternal(pWidget, pData, bNotify, false);
	if ( arrValues == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	parent = -1;
	item = -1;
	for ( i = 0; i < iDepth; i++ ) {
		item = __xuiCascaderFindChildByValue(pData, parent, arrValues[i]);
		if ( (item < 0) || !__xuiCascaderItemEnabled(pData, item) ) return XUI_ERROR_INVALID_ARGUMENT;
		parent = item;
	}
	return __xuiCascaderSetSelectedItem(pWidget, pData, item, bNotify, 1);
}

static void __xuiCascaderUpdateOwnerRects(xui_widget pWidget, xui_cascader_data_t* pData)
{
	xui_rect_t r;
	float button;
	float clear;
	float textLeft;
	float textRight;

	if ( (pWidget == NULL) || (pData == NULL) ) return;
	r = xuiWidgetGetRect(pWidget);
	r.fX = 0.0f;
	r.fY = 0.0f;
	if ( (r.fW <= 0.0f) || (r.fH <= 0.0f) ) {
		pData->tButtonRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
		pData->tClearRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
		pData->tTextRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
		return;
	}
	button = __xuiCascaderMin(r.fW,
		__xuiCascaderMin(30.0f, __xuiCascaderMax(22.0f, r.fH)));
	pData->tButtonRect = xuiInternalSnapRect((xui_rect_t){r.fW - button, 0.0f, button, r.fH});
	pData->tClearRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	clear = 0.0f;
	if ( pData->bClearable && pData->iSelectedDepth > 0 && xuiWidgetGetEffectiveEnabled(pWidget) ) {
		clear = __xuiCascaderMin(22.0f, pData->tButtonRect.fX);
		pData->tClearRect = xuiInternalSnapRect((xui_rect_t){pData->tButtonRect.fX - clear, 0.0f, clear, r.fH});
	}
	textLeft = __xuiCascaderMin(10.0f, __xuiCascaderMax(0.0f, pData->tButtonRect.fX - clear));
	textRight = __xuiCascaderMax(textLeft, pData->tButtonRect.fX - clear - 4.0f);
	pData->tTextRect = xuiInternalSnapRect((xui_rect_t){textLeft, 0.0f, textRight - textLeft, r.fH});
}

static uint32_t __xuiCascaderState(xui_widget pWidget, xui_cascader_data_t* pData)
{
	xui_context pContext;
	xui_widget pFocus;
	uint32_t iState;

	if ( pWidget == NULL ) return 0u;
	iState = xuiWidgetGetInputState(pWidget);
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) iState |= XUI_WIDGET_STATE_DISABLED;
	if ( (pData != NULL) && (pData->pPopup != NULL) && xuiPopupIsOpen(pData->pPopup) ) iState |= XUI_CASCADER_STATE_OPEN;
	if ( pData != NULL ) {
		pContext = xuiWidgetGetContext(pWidget);
		pFocus = xuiGetFocusWidget(pContext);
		if ( (pFocus == pWidget) || (pFocus == pData->pPanel) || (pFocus == pData->pPopup) ) iState |= XUI_WIDGET_STATE_FOCUS;
	}
	return iState;
}

static int __xuiCascaderSyncState(xui_widget pWidget, xui_cascader_data_t* pData)
{
	xui_context pContext;
	uint32_t iState;
	int iRet;

	pContext = xuiWidgetGetContext(pWidget);
	iState = __xuiCascaderState(pWidget, pData);
	if ( xuiWidgetGetStateId(pWidget) == iState ) return XUI_OK;
	iRet = xuiWidgetSetStateId(pWidget, iState);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiCascaderApplyPopupStyleForLayout(xui_widget pWidget, xui_cascader_data_t* pData,
	const xui_cascader_data_t* pLayout)
{
	xui_cascader_data_t tResolved;
	xui_context pContext;
	xui_widget pPopup;
	xui_widget pPanel;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pPopup == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	pPopup = pData->pPopup;
	pPanel = pData->pPanel;
	__xuiCascaderResolve(pWidget, pData, &tResolved);
	iRet = xuiPopupSetOwner(pPopup, pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	iRet = xuiPopupSetFocusRestore(pPopup, pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	iRet = xuiPopupSetContentSize(pPopup, pLayout->fResolvedPopupWidth, pLayout->fResolvedPopupHeight);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	iRet = xuiPopupSetColors(pPopup, tResolved.iPopupPanelColor, tResolved.iPopupBorderColor, tResolved.iPopupShadowColor, XUI_COLOR_RGBA(0, 0, 0, 0));
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	iRet = xuiPopupSetMetrics(pPopup, 0.0f, 1.0f, 5.0f);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	iRet = xuiPopupSetClosePolicy(pPopup, XUI_POPUP_OUTSIDE_CLOSE, XUI_POPUP_OWNER_PASSTHROUGH, XUI_POPUP_ESCAPE_CLOSE);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	iRet = xuiPopupSetFocusPolicy(pPopup, XUI_POPUP_FOCUS_CUSTOM, pPanel);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	iRet = xuiPopupSetGap(pPopup, 2.0f);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	iRet = xuiPopupClearAnchorRect(pPopup);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	if ( pData->iPopupPlacement == XUI_CASCADER_POPUP_TOP ) {
		iRet = xuiPopupSetAnchor(pPopup, XUI_POPUP_ANCHOR_TOP_LEFT);
		if ( iRet == XUI_OK && __xuiCascaderAlive(pContext, pWidget, pData) ) iRet = xuiPopupSetDirection(pPopup, XUI_POPUP_DIRECTION_RIGHT_UP);
	} else {
		iRet = xuiPopupSetAnchor(pPopup, XUI_POPUP_ANCHOR_BOTTOM_LEFT);
		if ( iRet == XUI_OK && __xuiCascaderAlive(pContext, pWidget, pData) ) iRet = xuiPopupSetDirection(pPopup, XUI_POPUP_DIRECTION_RIGHT_DOWN);
	}
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	if ( pPanel != NULL ) {
		iRet = xuiWidgetSetRect(pPanel, (xui_rect_t){0.0f, 0.0f,
			pLayout->fResolvedPopupWidth, pLayout->fResolvedPopupHeight});
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( iRet == XUI_OK ) {
			iRet = xuiWidgetInvalidate(pPanel, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiCascaderApplyPopupStyle(xui_widget pWidget, xui_cascader_data_t* pData)
{
	if ( pWidget == NULL || pData == NULL || pData->pPopup == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiCascaderClampScrolls(pData);
	return __xuiCascaderApplyPopupStyleForLayout(pWidget, pData, pData);
}

static int __xuiCascaderOpenInternal(xui_widget pWidget, xui_cascader_data_t* pData)
{
	xui_context pContext;
	xui_widget pPopup;
	xui_widget pPanel;
	int iOldHover, iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pPopup == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	pPopup = pData->pPopup;
	pPanel = pData->pPanel;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) ) {
		if ( xuiPopupIsOpen(pPopup) ) return __xuiCascaderCloseInternal(pWidget, pData);
		return XUI_OK;
	}
	if ( pData->tPointerOwner.bActive ) {
		iRet = __xuiCascaderCancelPanelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	iOldHover = pData->iHoverItem;
	if ( !xuiPopupIsOpen(pPopup) ) __xuiCascaderRetireAccessibleRows(pData);
	__xuiCascaderSyncActiveFromSelected(pData);
	iRet = __xuiCascaderApplyPopupStyle(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	iRet = xuiPopupSetOpen(pPopup, 1);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	if ( pPanel != NULL ) {
		iRet = xuiSetFocusWidget(pContext, pPanel);
		if ( iRet != XUI_OK ) {
			if ( __xuiCascaderAlive(pContext, pWidget, pData) ) (void)xuiPopupSetOpen(pPopup, 0);
			return iRet;
		}
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	if ( xuiPopupIsOpen(pPopup) ) {
		xuiInternalAccessibilityQueue(pPanel, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
		__xuiCascaderQueuePanelFocus(pData, iOldHover);
	}
	return __xuiCascaderSyncState(pWidget, pData);
}

static int __xuiCascaderCloseInternal(xui_widget pWidget, xui_cascader_data_t* pData)
{
	xui_context pContext;
	xui_widget pPopup;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	pPopup = pData->pPopup;
	if ( pData->tPointerOwner.bActive ) {
		iRet = __xuiCascaderCancelPanelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	if ( pPopup != NULL ) {
		iRet = xuiPopupSetOpen(pPopup, 0);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	return __xuiCascaderSyncState(pWidget, pData);
}

static int __xuiCascaderOwnerPointerDown(xui_widget pWidget, xui_cascader_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	xui_rect_t w;
	float x;
	float y;
	int iRet;

	if ( (pEvent->iButton != XUI_POINTER_BUTTON_LEFT) || (pEvent->iPhase == XUI_EVENT_PHASE_BUBBLE) ) return XUI_OK;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	iRet = xuiSetFocusWidget(pContext, pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
	__xuiCascaderUpdateOwnerRects(pWidget, pData);
	w = xuiWidgetGetWorldRect(pWidget);
	x = pEvent->fX - w.fX;
	y = pEvent->fY - w.fY;
	if ( pData->bClearable && pData->iSelectedDepth > 0 && __xuiCascaderRectContains(pData->tClearRect, x, y) ) {
		iRet = __xuiCascaderCloseInternal(pWidget, pData);
		if ( iRet == XUI_OK && __xuiCascaderAlive(pContext, pWidget, pData) ) iRet = __xuiCascaderClearInternal(pWidget, pData, 1, false);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	if ( (pData->pPopup != NULL) && xuiPopupIsOpen(pData->pPopup) ) {
		iRet = __xuiCascaderCloseInternal(pWidget, pData);
	} else {
		iRet = __xuiCascaderOpenInternal(pWidget, pData);
	}
	return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
}

static int __xuiCascaderIsActivationRepeat(const xui_event_t* pEvent)
{
	/* Opening and committing move focus between the owner and the panel. */
	if ( (pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) == 0u ) return 0;
	if ( pEvent->iKey == XUI_KEY_F4 ) return pEvent->iModifiers == 0u;
	return (pEvent->iKey == XUI_KEY_ENTER || pEvent->iKey == XUI_KEY_SPACE) &&
		(pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT | XUI_MOD_SUPER)) == 0u;
}

static int __xuiCascaderOwnerKeyDown(xui_widget pWidget, xui_cascader_data_t* pData, const xui_event_t* pEvent)
{
	int iRet;

	if ( pEvent->iPhase == XUI_EVENT_PHASE_BUBBLE ||
	     !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) ) return XUI_OK;
	if ( __xuiCascaderIsActivationRepeat(pEvent) ) return XUI_EVENT_DISPATCH_STOP;
	if ( pEvent->iKey != XUI_KEY_BACKSPACE && pEvent->iKey != XUI_KEY_DELETE &&
	     pData->pPopup != NULL && xuiPopupIsOpen(pData->pPopup) ) {
		return __xuiCascaderPanelKeyDown(pWidget, pData, pEvent);
	}
	if ( (pEvent->iKey == XUI_KEY_F4 && pEvent->iModifiers == 0u) ||
	     (pEvent->iKey == XUI_KEY_DOWN && pEvent->iModifiers == XUI_MOD_ALT) ) {
		iRet = __xuiCascaderOpenInternal(pWidget, pData);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	if ( (pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT | XUI_MOD_SUPER)) != 0u ) return XUI_OK;
	switch ( pEvent->iKey ) {
	case XUI_KEY_ENTER:
	case XUI_KEY_SPACE:
	case XUI_KEY_DOWN:
	case XUI_KEY_UP:
		iRet = __xuiCascaderOpenInternal(pWidget, pData);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	case XUI_KEY_BACKSPACE:
	case XUI_KEY_DELETE:
		if ( pData->bClearable ) {
			iRet = __xuiCascaderClearInternal(pWidget, pData, 1, false);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiCascaderOwnerEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_cascader_data_t* pData;

	(void)pUser;
	pData = __xuiCascaderGetData(pWidget);
	if ( (pData == NULL) || (pEvent == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_DOWN:
		if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) return __xuiCascaderSyncState(pWidget, pData);
		return __xuiCascaderOwnerPointerDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_CLICK:
		if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT &&
		     xuiWidgetGetEffectiveEnabled(pWidget) && xuiWidgetGetEffectiveVisible(pWidget) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_KEY_DOWN:
		return __xuiCascaderOwnerKeyDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_LEAVE:
	case XUI_EVENT_POINTER_MOVE:
	case XUI_EVENT_POINTER_UP:
	case XUI_EVENT_POINTER_CAPTURE_LOST:
	case XUI_EVENT_FOCUS:
	case XUI_EVENT_BLUR:
		return __xuiCascaderSyncState(pWidget, pData);
	case XUI_EVENT_BOUNDS_CHANGED:
		if ( pData->pPopup != NULL && xuiPopupIsOpen(pData->pPopup) ) return __xuiCascaderApplyPopupStyle(pWidget, pData);
		return XUI_OK;
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) ) {
			return __xuiCascaderCloseInternal(pWidget, pData);
		}
		return __xuiCascaderSyncState(pWidget, pData);
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiCascaderHitPanel(xui_cascader_data_t* pData, float x, float y, int* pColumn, int* pItem)
{
	float fColumn;
	float fRow;
	int column;
	int row;
	int parent;
	int count;
	int item;

	if ( pColumn != NULL ) *pColumn = -1;
	if ( pItem != NULL ) *pItem = -1;
	if ( (pData == NULL) || (x < 0.0f) || (y < 0.0f) || (pData->fColumnWidth <= 0.0f) || (pData->fItemHeight <= 0.0f) ) return 0;
	__xuiCascaderClampScrolls(pData);
	if ( x >= pData->fResolvedPopupWidth || y >= pData->fResolvedPopupHeight ) return 0;
	fColumn = x / pData->fColumnWidth;
	if ( (fColumn < 0.0f) || (fColumn >= (float)__xuiCascaderColumnCount(pData)) ) return 0;
	column = (int)fColumn;
	parent = __xuiCascaderColumnParent(pData, column);
	count = __xuiCascaderChildCount(pData, parent);
	fRow = y / pData->fItemHeight;
	if ( (fRow < 0.0f) || (fRow >= (float)(count - pData->arrColumnScroll[column])) ) return 0;
	row = (int)fRow + pData->arrColumnScroll[column];
	item = __xuiCascaderChildAt(pData, parent, row);
	if ( item < 0 ) return 0;
	if ( pColumn != NULL ) *pColumn = column;
	if ( pItem != NULL ) *pItem = item;
	return 1;
}

static int __xuiCascaderPanelActivateItem(xui_widget pOwner, xui_cascader_data_t* pData, int iColumn, int iItem, int bCommit)
{
	xui_context pContext;
	uint64_t iCommitRevision;
	int hasChildren;
	int oldSelected;
	int iRet;

	if ( (pOwner == NULL) || (pData == NULL) || (iItem < 0) || (iItem >= pData->iItemCount) ) return XUI_OK;
	if ( !__xuiCascaderItemEnabled(pData, iItem) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pOwner);
	pData->iHoverColumn = iColumn;
	pData->iHoverItem = iItem;
	hasChildren = __xuiCascaderItemHasChildren(pData, iItem);
	if ( bCommit && (!hasChildren || pData->bSelectAnyLevel) ) {
		oldSelected = pData->iSelectedLeaf;
		iCommitRevision = pData->iSelectionRevision + 1u;
		iRet = __xuiCascaderSetSelectedItem(pOwner, pData, iItem, 0, 0);
		if ( iRet != XUI_OK || !__xuiCascaderAlive(pContext, pOwner, pData) ) return iRet;
		iRet = __xuiCascaderCloseInternal(pOwner, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pOwner, pData) ) return XUI_OK;
		/* Focus restoration can replace the commit, even with the same final leaf. */
		if ( oldSelected == iItem || pData->iSelectionRevision != iCommitRevision ||
		     pData->iSelectedLeaf != iItem ) return XUI_OK;
		return __xuiCascaderNotifyChange(pOwner, pData);
	}
	if ( hasChildren && (iColumn >= pData->iActiveDepth || pData->arrActive[iColumn] != iItem) ) {
		int iOldSelection = __xuiCascaderExposedSelection(pData);
		__xuiCascaderSetActiveToItem(pData, iItem);
		xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
		if ( iOldSelection != __xuiCascaderExposedSelection(pData) )
			xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		return __xuiCascaderApplyPopupStyle(pOwner, pData);
	}
	if ( pData->pPanel != NULL ) return xuiWidgetInvalidate(pData->pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	return XUI_OK;
}

static int __xuiCascaderPanelPointerDown(xui_widget pPanel, xui_widget pOwner, xui_cascader_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	xui_rect_t w;
	float x;
	float y;
	int column;
	int item;
	int iRet;

	if ( (pEvent->iButton != 0) && (pEvent->iButton != XUI_POINTER_BUTTON_LEFT) ) return XUI_OK;
	if ( pEvent->iPhase == XUI_EVENT_PHASE_BUBBLE ) return XUI_OK;
	if ( pData->tPointerOwner.bActive ) {
		return xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ?
			XUI_EVENT_DISPATCH_STOP : XUI_OK;
	}
	pContext = xuiWidgetGetContext(pPanel);
	iRet = xuiSetFocusWidget(pContext, pPanel);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pOwner, pData) ) return XUI_EVENT_DISPATCH_STOP;
	w = xuiWidgetGetWorldRect(pPanel);
	x = pEvent->fX - w.fX;
	y = pEvent->fY - w.fY;
	if ( __xuiCascaderHitPanel(pData, x, y, &column, &item) && __xuiCascaderItemEnabled(pData, item) ) {
		int iOldHover = pData->iHoverItem;
		iRet = xuiInternalPointerOwnerBegin(pContext, pPanel, pEvent, &pData->tPointerOwner);
		if ( iRet != XUI_OK ) return iRet;
		pData->iPressedColumn = column;
		pData->iPressedItem = item;
		pData->iHoverColumn = column;
		pData->iHoverItem = item;
		pData->iHoverSource = XUI_CASCADER_HOVER_POINTER;
		__xuiCascaderQueuePanelFocus(pData, iOldHover);
		iRet = xuiWidgetInvalidate(pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) {
			(void)__xuiCascaderCancelPanelPress(pOwner, pData);
			return iRet;
		}
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiCascaderPanelPointerUp(xui_widget pPanel, xui_widget pOwner, xui_cascader_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	xui_rect_t w;
	float x;
	float y;
	int column;
	int item;
	int pressedColumn;
	int pressedItem;
	int hit;
	int iRet;

	if ( (pEvent->iButton != 0) && (pEvent->iButton != XUI_POINTER_BUTTON_LEFT) ) return XUI_OK;
	if ( !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pPanel);
	w = xuiWidgetGetWorldRect(pPanel);
	x = pEvent->fX - w.fX;
	y = pEvent->fY - w.fY;
	hit = __xuiCascaderHitPanel(pData, x, y, &column, &item);
	pressedColumn = pData->iPressedColumn;
	pressedItem = pData->iPressedItem;
	pData->iPressedColumn = -1;
	pData->iPressedItem = -1;
	iRet = xuiInternalPointerOwnerEnd(pContext, pPanel, pEvent, &pData->tPointerOwner);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiCascaderAlive(pContext, pOwner, pData) ) return XUI_EVENT_DISPATCH_STOP;
	if ( hit && column == pressedColumn && item == pressedItem ) {
		iRet = __xuiCascaderPanelActivateItem(pOwner, pData, column, item, 1);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	iRet = xuiWidgetInvalidate(pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
}

static int __xuiCascaderPanelCaptureLost(xui_widget pPanel, xui_cascader_data_t* pData, const xui_event_t* pEvent)
{
	if ( !xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) ) return XUI_OK;
	pData->iPressedColumn = -1;
	pData->iPressedItem = -1;
	return xuiWidgetInvalidate(pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiCascaderHidePointerHover(xui_widget pPanel, xui_cascader_data_t* pData)
{
	/* Losing the pointer highlight must not discard the current keyboard row. */
	if ( pData->iHoverSource != XUI_CASCADER_HOVER_POINTER ) return XUI_OK;
	pData->iHoverSource = XUI_CASCADER_HOVER_POINTER_HIDDEN;
	return __xuiCascaderInvalidatePanelItem(pPanel, pData, pData->iHoverColumn, pData->iHoverItem);
}

static int __xuiCascaderPanelPointerMove(xui_widget pPanel, xui_widget pOwner, xui_cascader_data_t* pData, const xui_event_t* pEvent)
{
	xui_rect_t w;
	int column;
	int item;
	int oldColumn;
	int oldItem;
	int iOldSource;
	int iRet;

	/* Keep the pressed row and its geometry stable until release/cancellation. */
	if ( pData->tPointerOwner.bActive ) return XUI_OK;
	w = xuiWidgetGetWorldRect(pPanel);
	if ( !__xuiCascaderHitPanel(pData, pEvent->fX - w.fX, pEvent->fY - w.fY, &column, &item) ||
	     !__xuiCascaderItemEnabled(pData, item) ) return __xuiCascaderHidePointerHover(pPanel, pData);

	iOldSource = pData->iHoverSource;
	pData->iHoverSource = XUI_CASCADER_HOVER_POINTER;
	oldColumn = pData->iHoverColumn;
	oldItem = pData->iHoverItem;
	pData->iHoverColumn = column;
	pData->iHoverItem = item;
	__xuiCascaderQueuePanelFocus(pData, oldItem);
	if ( pData->iExpandTrigger == XUI_CASCADER_EXPAND_HOVER && __xuiCascaderItemHasChildren(pData, item) &&
	     (column >= pData->iActiveDepth || pData->arrActive[column] != item) ) {
		return __xuiCascaderPanelActivateItem(pOwner, pData, column, item, 0);
	}
	if ( oldColumn == column && oldItem == item ) {
		return (iOldSource == XUI_CASCADER_HOVER_POINTER_HIDDEN) ?
			__xuiCascaderInvalidatePanelItem(pPanel, pData, column, item) : XUI_OK;
	}
	iRet = (iOldSource != XUI_CASCADER_HOVER_POINTER_HIDDEN) ?
		__xuiCascaderInvalidatePanelItem(pPanel, pData, oldColumn, oldItem) : XUI_OK;
	return (iRet == XUI_OK) ? __xuiCascaderInvalidatePanelItem(pPanel, pData, column, item) : iRet;
}

static int __xuiCascaderMoveHover(xui_cascader_data_t* pData, int iDelta)
{
	int column;
	int parent;
	int ordinal;
	int count;
	int item;
	int i;

	if ( pData == NULL || iDelta == 0 ) return 0;
	column = pData->iHoverColumn;
	if ( column < 0 || column >= __xuiCascaderColumnCount(pData) ) column = 0;
	parent = __xuiCascaderColumnParent(pData, column);
	ordinal = __xuiCascaderChildOrdinal(pData, parent, pData->iHoverItem);
	count = __xuiCascaderChildCount(pData, parent);
	if ( count <= 0 ) return 0;
	for ( i = 0; i < count; i++ ) {
		ordinal += iDelta;
		if ( ordinal < 0 ) ordinal = count - 1;
		if ( ordinal >= count ) ordinal = 0;
		item = __xuiCascaderChildAt(pData, parent, ordinal);
		if ( (item >= 0) && __xuiCascaderItemEnabled(pData, item) ) {
			pData->iHoverColumn = column;
			pData->iHoverItem = item;
			__xuiCascaderEnsureItemVisible(pData, column, item);
			return 1;
		}
	}
	return 0;
}

static int __xuiCascaderMoveHoverToEdge(xui_cascader_data_t* pData, int bEnd)
{
	int column;
	int parent;
	int count;
	int ordinal;
	int delta;
	int item;

	if ( pData == NULL ) return 0;
	column = pData->iHoverColumn;
	if ( column < 0 || column >= __xuiCascaderColumnCount(pData) ) column = 0;
	parent = __xuiCascaderColumnParent(pData, column);
	count = __xuiCascaderChildCount(pData, parent);
	if ( count <= 0 ) return 0;
	ordinal = bEnd ? count - 1 : 0;
	delta = bEnd ? -1 : 1;
	for ( ; ordinal >= 0 && ordinal < count; ordinal += delta ) {
		item = __xuiCascaderChildAt(pData, parent, ordinal);
		if ( item >= 0 && __xuiCascaderItemEnabled(pData, item) ) {
			pData->iHoverColumn = column;
			pData->iHoverItem = item;
			__xuiCascaderEnsureItemVisible(pData, column, item);
			return 1;
		}
	}
	return 0;
}

static int __xuiCascaderMoveHoverPage(xui_cascader_data_t* pData, int iDirection)
{
	int column;
	int parent;
	int count;
	int current;
	int target;
	int step;
	int item;

	if ( pData == NULL || iDirection == 0 ) return 0;
	column = pData->iHoverColumn;
	if ( column < 0 || column >= __xuiCascaderColumnCount(pData) ) column = 0;
	parent = __xuiCascaderColumnParent(pData, column);
	count = __xuiCascaderChildCount(pData, parent);
	if ( count <= 0 ) return 0;
	current = __xuiCascaderChildOrdinal(pData, parent, pData->iHoverItem);
	if ( current < 0 ) current = (iDirection > 0) ? 0 : count - 1;
	target = current + iDirection * __xuiCascaderVisibleRows(pData);
	if ( target < 0 ) target = 0;
	if ( target >= count ) target = count - 1;
	step = (iDirection > 0) ? 1 : -1;
	for ( ; target >= 0 && target < count; target += step ) {
		item = __xuiCascaderChildAt(pData, parent, target);
		if ( item >= 0 && __xuiCascaderItemEnabled(pData, item) ) goto found;
	}
	target = current + iDirection * __xuiCascaderVisibleRows(pData);
	if ( target < 0 ) target = 0;
	if ( target >= count ) target = count - 1;
	step = -step;
	for ( ; target >= 0 && target < count; target += step ) {
		item = __xuiCascaderChildAt(pData, parent, target);
		if ( item >= 0 && __xuiCascaderItemEnabled(pData, item) ) goto found;
	}
	return 0;

found:
	pData->iHoverColumn = column;
	pData->iHoverItem = item;
	__xuiCascaderEnsureItemVisible(pData, column, item);
	return 1;
}

static int __xuiCascaderEnterBranch(xui_widget pOwner, xui_cascader_data_t* pData)
{
	xui_context pContext = xuiWidgetGetContext(pOwner);
	int column = pData->iHoverColumn;
	int item = pData->iHoverItem;
	int child;
	int iRet;

	if ( !__xuiCascaderItemEnabled(pData, item) || !__xuiCascaderItemHasChildren(pData, item) ) return XUI_OK;
	iRet = __xuiCascaderPanelActivateItem(pOwner, pData, column, item, 0);
	if ( iRet != XUI_OK || !__xuiCascaderAlive(pContext, pOwner, pData) ) return iRet;
	if ( pData->iHoverColumn != column || pData->iHoverItem != item ||
	     __xuiCascaderColumnParent(pData, column + 1) != item ) return XUI_OK;
	child = __xuiCascaderFirstEnabledChild(pData, item);
	if ( child >= 0 ) {
		pData->iHoverColumn = column + 1;
		pData->iHoverItem = child;
		__xuiCascaderEnsureItemVisible(pData, column + 1, child);
	}
	return XUI_OK;
}

static int __xuiCascaderCommitCurrent(xui_widget pOwner, xui_cascader_data_t* pData)
{
	if ( !pData->bSelectAnyLevel && __xuiCascaderItemHasChildren(pData, pData->iHoverItem) )
		return __xuiCascaderEnterBranch(pOwner, pData);
	return __xuiCascaderPanelActivateItem(pOwner, pData, pData->iHoverColumn, pData->iHoverItem, 1);
}

static int __xuiCascaderPanelKeyDown(xui_widget pOwner, xui_cascader_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext = xuiWidgetGetContext(pOwner);
	int arrOldScroll[XUI_CASCADER_PATH_CAPACITY];
	int column;
	int iOldHover;
	int iRet = XUI_OK;

	if ( pEvent->iPhase == XUI_EVENT_PHASE_BUBBLE ) return XUI_OK;
	if ( __xuiCascaderIsActivationRepeat(pEvent) ) return XUI_EVENT_DISPATCH_STOP;
	if ( (pEvent->iKey == XUI_KEY_F4 && pEvent->iModifiers == 0u) ||
	     (pEvent->iKey == XUI_KEY_UP && pEvent->iModifiers == XUI_MOD_ALT) ) {
		iRet = __xuiCascaderCloseInternal(pOwner, pData);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	if ( pEvent->iKey == XUI_KEY_DOWN && pEvent->iModifiers == XUI_MOD_ALT ) {
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( (pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT | XUI_MOD_SUPER)) != 0u ) return XUI_OK;
	switch ( pEvent->iKey ) {
	case XUI_KEY_TAB:
		return __xuiCascaderCloseInternal(pOwner, pData);
	case XUI_KEY_ESCAPE:
		iRet = __xuiCascaderCloseInternal(pOwner, pData);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	case XUI_KEY_UP:
	case XUI_KEY_DOWN:
	case XUI_KEY_HOME:
	case XUI_KEY_END:
	case XUI_KEY_PAGE_UP:
	case XUI_KEY_PAGE_DOWN:
	case XUI_KEY_RIGHT:
	case XUI_KEY_LEFT:
	case XUI_KEY_ENTER:
	case XUI_KEY_SPACE:
		break;
	default:
		return XUI_OK;
	}

	if ( pData->tPointerOwner.bActive ) {
		iRet = __xuiCascaderCancelPanelPress(pOwner, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pOwner, pData) || !xuiPopupIsOpen(pData->pPopup) ) return XUI_EVENT_DISPATCH_STOP;
	}
	iOldHover = pData->iHoverItem;
	memcpy(arrOldScroll, pData->arrColumnScroll, sizeof(arrOldScroll));
	pData->iHoverSource = XUI_CASCADER_HOVER_KEYBOARD;
	switch ( pEvent->iKey ) {
	case XUI_KEY_UP:
	case XUI_KEY_DOWN:
		(void)__xuiCascaderMoveHover(pData, pEvent->iKey == XUI_KEY_DOWN ? 1 : -1);
		break;
	case XUI_KEY_HOME:
	case XUI_KEY_END:
		(void)__xuiCascaderMoveHoverToEdge(pData, pEvent->iKey == XUI_KEY_END);
		break;
	case XUI_KEY_PAGE_UP:
	case XUI_KEY_PAGE_DOWN:
		(void)__xuiCascaderMoveHoverPage(pData, pEvent->iKey == XUI_KEY_PAGE_DOWN ? 1 : -1);
		break;
	case XUI_KEY_RIGHT:
		iRet = __xuiCascaderEnterBranch(pOwner, pData);
		break;
	case XUI_KEY_LEFT:
		column = pData->iHoverColumn;
		if ( column > 0 ) {
			pData->iHoverColumn = column - 1;
			pData->iHoverItem = pData->arrActive[column - 1];
			__xuiCascaderEnsureItemVisible(pData, pData->iHoverColumn, pData->iHoverItem);
		}
		break;
	case XUI_KEY_ENTER:
	case XUI_KEY_SPACE:
		iRet = __xuiCascaderCommitCurrent(pOwner, pData);
		break;
	default:
		break;
	}
	if ( iRet == XUI_OK && __xuiCascaderAlive(pContext, pOwner, pData) &&
	     pData->pPanel != NULL && xuiPopupIsOpen(pData->pPopup) ) {
		__xuiCascaderQueuePanelFocus(pData, iOldHover);
		if ( memcmp(arrOldScroll, pData->arrColumnScroll, sizeof(arrOldScroll)) != 0 )
			xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
		iRet = xuiWidgetInvalidate(pData->pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
}

static int __xuiCascaderPanelWheel(xui_widget pPanel, xui_cascader_data_t* pData, const xui_event_t* pEvent)
{
	xui_rect_t w;
	float x;
	float fColumn;
	int column;
	int before;

	if ( (pPanel == NULL) || (pData == NULL) ) return XUI_OK;
	if ( pData->tPointerOwner.bActive ) return XUI_EVENT_DISPATCH_STOP;
	w = xuiWidgetGetWorldRect(pPanel);
	x = pEvent->fX - w.fX;
	if ( x < 0.0f || pData->fColumnWidth <= 0.0f ) return XUI_OK;
	fColumn = x / pData->fColumnWidth;
	if ( fColumn < 0.0f || fColumn >= (float)__xuiCascaderColumnCount(pData) ) return XUI_OK;
	column = (int)fColumn;
	before = pData->arrColumnScroll[column];
	if ( pEvent->fWheelY > 0.0f ) pData->arrColumnScroll[column] -= 1;
	if ( pEvent->fWheelY < 0.0f ) pData->arrColumnScroll[column] += 1;
	__xuiCascaderClampScrolls(pData);
	if ( before != pData->arrColumnScroll[column] ) {
		xuiInternalAccessibilityQueue(pPanel, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
		int iRet = xuiWidgetInvalidate(pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	return XUI_OK;
}

static int __xuiCascaderPanelEvent(xui_widget pPanel, const xui_event_t* pEvent, void* pUser)
{
	xui_context pContext;
	xui_widget pOwner;
	xui_cascader_data_t* pData;
	int iRet;

	pOwner = (xui_widget)pUser;
	pData = __xuiCascaderGetData(pOwner);
	if ( (pOwner == NULL) || (pData == NULL) || (pEvent == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pEvent->iType == XUI_EVENT_POINTER_CAPTURE_LOST ) {
		return __xuiCascaderPanelCaptureLost(pPanel, pData, pEvent);
	}
	if ( !xuiWidgetGetEffectiveEnabled(pOwner) || !xuiWidgetGetEffectiveVisible(pOwner) ||
	     (pData->pPopup == NULL) || !xuiPopupIsOpen(pData->pPopup) ) {
		if ( pData->tPointerOwner.bActive ) return __xuiCascaderCancelPanelPress(pOwner, pData);
		return XUI_OK;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_DOWN:
		return __xuiCascaderPanelPointerDown(pPanel, pOwner, pData, pEvent);
	case XUI_EVENT_POINTER_UP:
		return __xuiCascaderPanelPointerUp(pPanel, pOwner, pData, pEvent);
	case XUI_EVENT_POINTER_MOVE:
		return __xuiCascaderPanelPointerMove(pPanel, pOwner, pData, pEvent);
	case XUI_EVENT_POINTER_LEAVE:
		if ( pEvent->pTarget != pPanel || (pData->tPointerOwner.bActive &&
		     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent)) ) return XUI_OK;
		return __xuiCascaderHidePointerHover(pPanel, pData);
	case XUI_EVENT_POINTER_WHEEL:
		return __xuiCascaderPanelWheel(pPanel, pData, pEvent);
	case XUI_EVENT_KEY_DOWN:
		return __xuiCascaderPanelKeyDown(pOwner, pData, pEvent);
	case XUI_EVENT_BLUR:
		if ( pEvent->pTarget == pPanel && pData->tPointerOwner.bActive ) {
			pContext = xuiWidgetGetContext(pOwner);
			iRet = __xuiCascaderCancelPanelPress(pOwner, pData);
			if ( iRet != XUI_OK || !__xuiCascaderAlive(pContext, pOwner, pData) ) return iRet;
		}
		return __xuiCascaderSyncState(pOwner, pData);
	case XUI_EVENT_FOCUS:
		return __xuiCascaderSyncState(pOwner, pData);
	default:
		break;
	}
	return XUI_OK;
}

static void __xuiCascaderPopupChanged(xui_widget pPopup, int bOpen, void* pUser)
{
	xui_context pContext;
	xui_widget pOwner;
	xui_cascader_data_t* pData;

	pOwner = (xui_widget)pUser;
	pData = __xuiCascaderGetData(pOwner);
	if ( (pOwner == NULL) || (pData == NULL) ) return;
	pContext = xuiWidgetGetContext(pOwner);
	if ( !bOpen ) {
		__xuiCascaderRetireAccessibleRows(pData);
		(void)__xuiCascaderCancelPanelPress(pOwner, pData);
		if ( !__xuiCascaderAlive(pContext, pOwner, pData) ) return;
		if ( xuiPopupIsOpen(pPopup) ) {
			__xuiCascaderPruneAccessibleRows(pData);
			return;
		}
		pData->iHoverColumn = -1;
		pData->iHoverItem = -1;
		pData->iHoverSource = XUI_CASCADER_HOVER_KEYBOARD;
	}
	xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	(void)__xuiCascaderSyncState(pOwner, pData);
	if ( !bOpen && __xuiCascaderAlive(pContext, pOwner, pData) )
		__xuiCascaderPruneAccessibleRows(pData);
}

static int __xuiCascaderDrawChevron(xui_draw_context pDraw, xui_rect_t r, int iDirection, uint32_t iColor)
{
	float cx;
	float cy;
	int iRet;

	if ( __xuiCascaderAlpha(iColor) == 0 ||
	     r.fW < 8.0f || r.fH < 8.0f ) return XUI_OK;
	cx = r.fX + r.fW * 0.5f;
	cy = r.fY + r.fH * 0.5f;
	if ( iDirection > 0 ) {
		iRet = xuiInternalDrawLine(pDraw, cx - 2.5f, cy - 4.0f, cx + 2.5f, cy, 1.6f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		return xuiInternalDrawLine(pDraw, cx + 2.5f, cy, cx - 2.5f, cy + 4.0f, 1.6f, iColor);
	}
	if ( iDirection < 0 ) {
		iRet = xuiInternalDrawLine(pDraw, cx - 4.0f, cy + 2.0f, cx, cy - 2.0f, 1.6f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		return xuiInternalDrawLine(pDraw, cx, cy - 2.0f, cx + 4.0f, cy + 2.0f, 1.6f, iColor);
	}
	iRet = xuiInternalDrawLine(pDraw, cx - 4.0f, cy - 2.0f, cx, cy + 2.0f, 1.6f, iColor);
	if ( iRet != XUI_OK ) return iRet;
	return xuiInternalDrawLine(pDraw, cx, cy + 2.0f, cx + 4.0f, cy - 2.0f, 1.6f, iColor);
}

static int __xuiCascaderDrawClear(xui_draw_context pDraw, xui_rect_t r, uint32_t iColor)
{
	float cx;
	float cy;

	if ( __xuiCascaderAlpha(iColor) == 0 ||
	     r.fW < 10.0f || r.fH < 10.0f ) return XUI_OK;
	cx = r.fX + r.fW * 0.5f;
	cy = r.fY + r.fH * 0.5f;
	{
		int iRet = xuiInternalDrawLine(pDraw, cx - 4.0f, cy - 4.0f, cx + 4.0f, cy + 4.0f, 1.5f, iColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return xuiInternalDrawLine(pDraw, cx + 4.0f, cy - 4.0f, cx - 4.0f, cy + 4.0f, 1.5f, iColor);
}

static int __xuiCascaderSyncStyle(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	xui_cascader_data_t tResolved;
	xui_context pContext;
	uint32_t iHash = xuiWidgetGetStyleHash(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->bChildStyleSynced && pData->iChildStyleHash == iHash ) return XUI_OK;
	__xuiCascaderResolve(pWidget, pData, &tResolved);
	if ( pData->pPopup != NULL ) {
		iRet = xuiPopupSetRadius(pData->pPopup,
			xuiInternalStyleRadius(pWidget, "cascader.popup.radius", pData->fPopupRadius));
		if ( iRet != XUI_OK ) return iRet;
		iRet = xuiPopupSetColors(pData->pPopup, tResolved.iPopupPanelColor,
			tResolved.iPopupBorderColor, tResolved.iPopupShadowColor, 0u);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	if ( pData->pPanel != NULL ) {
		iRet = xuiWidgetInvalidate(pData->pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
	}
	pData->iChildStyleHash = iHash;
	pData->bChildStyleSynced = 1;
	return XUI_OK;
}

static int __xuiCascaderOwnerRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_cascader_data_t* pData;
	xui_cascader_data_t tResolved;
	xui_rect_t r;
	const char* sText;
	uint32_t state;
	uint32_t bg;
	uint32_t border;
	uint32_t text;
	uint32_t arrow;
	uint32_t button;
	int iRet;

	(void)iStateId;
	(void)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiCascaderResolve(pWidget, pData, &tResolved);
	__xuiCascaderUpdateOwnerRects(pWidget, pData);
	state = __xuiCascaderState(pWidget, pData);
	r = xuiWidgetGetRect(pWidget);
	r.fX = 0.0f;
	r.fY = 0.0f;
	r = xuiInternalSnapRect(r);
	bg = tResolved.iBackgroundColor;
	border = tResolved.iBorderColor;
	text = tResolved.iTextColor;
	arrow = tResolved.iArrowColor;
	button = tResolved.iButtonColor;
	if ( (state & XUI_WIDGET_STATE_DISABLED) != 0 ) {
		bg = tResolved.iDisabledBackgroundColor;
		border = __xuiCascaderColorWithAlpha(tResolved.iBorderColor, 130);
		text = tResolved.iDisabledTextColor;
		arrow = tResolved.iDisabledArrowColor;
	} else if ( (state & XUI_CASCADER_STATE_OPEN) != 0 ) {
		bg = tResolved.iOpenBackgroundColor;
		border = tResolved.iFocusBorderColor;
		button = tResolved.iButtonOpenColor;
	} else if ( (state & XUI_WIDGET_STATE_FOCUS) != 0 ) {
		border = tResolved.iFocusBorderColor;
	} else if ( (state & XUI_WIDGET_STATE_HOVER) != 0 ) {
		bg = tResolved.iHoverBackgroundColor;
		border = tResolved.iHoverBorderColor;
		button = tResolved.iButtonHoverColor;
	}
	float fRadius = xuiInternalStyleRadius(pWidget, "cascader.radius", pData->fRadius);
	iRet = xuiInternalDrawBox(pDraw, r, fRadius, bg, 0, 0);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalFillBoxPart(pDraw, r, pData->tButtonRect, fRadius, button);
	if ( iRet != XUI_OK ) return iRet;
	if ( pData->iSelectedDepth > 0 ) {
		sText = pData->sDisplay;
	} else {
		sText = tResolved.sPlaceholder;
		if ( (state & XUI_WIDGET_STATE_DISABLED) == 0u ) text = tResolved.iPlaceholderColor;
	}
	iRet = xuiInternalDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=tResolved.pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, pData->tTextRect, text, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
	if ( iRet != XUI_OK ) return iRet;
	if ( pData->tClearRect.fW > 0.0f ) {
		iRet = __xuiCascaderDrawClear(pDraw, pData->tClearRect, __xuiCascaderColorWithAlpha(tResolved.iArrowColor, 185));
		if ( iRet != XUI_OK ) return iRet;
	}
	iRet = __xuiCascaderDrawChevron(pDraw, pData->tButtonRect, ((state & XUI_CASCADER_STATE_OPEN) != 0) ? -1 : 0, arrow);
	if ( iRet != XUI_OK ) return iRet;
	return xuiInternalDrawBox(pDraw, r, fRadius, 0, tResolved.fBorderWidth, border);
}

static int __xuiCascaderPanelRender(xui_widget pPanel, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_widget pOwner;
	xui_cascader_data_t* pData;
	xui_cascader_data_t tResolved;
	xui_rect_t r;
	xui_rect_t textRect;
	xui_rect_t arrowRect;
	xui_rect_t thumb;
	int columns;
	int column;
	int parent;
	int count;
	int visible;
	int start;
	int end;
	int ord;
	int item;
	int active;
	int selected;
	int hover;
	int disabled;
	int hasChildren;
	uint32_t fill;
	uint32_t text;
	int iRet;

	(void)iStateId;
	pOwner = (xui_widget)pUser;
	if ( (pPanel == NULL) || (pDraw == NULL) || (pOwner == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiCascaderGetData(pOwner);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiCascaderResolve(pOwner, pData, &tResolved);
	__xuiCascaderClampScrolls(pData);
	columns = __xuiCascaderColumnCount(pData);
	visible = __xuiCascaderVisibleRows(pData);
	xui_rect_t tOuter = {0, 0, pData->fResolvedPopupWidth, pData->fResolvedPopupHeight};
	float fRadius = xuiInternalStyleRadius(pOwner, "cascader.popup.radius", pData->fPopupRadius);
	iRet = xuiInternalDrawBox(pDraw, tOuter, fRadius, tResolved.iPopupPanelColor, 0, 0);
	if ( iRet != XUI_OK ) return iRet;
	for ( column = 0; column < columns; column++ ) {
		parent = __xuiCascaderColumnParent(pData, column);
		count = __xuiCascaderChildCount(pData, parent);
		if ( column > 0 && __xuiCascaderAlpha(tResolved.iPopupSeparatorColor) != 0 ) {
			float fSeparatorX = __xuiCascaderLayoutClamp(pData->fColumnWidth * (float)column);
			iRet = xuiInternalDrawLine(pDraw, fSeparatorX, 0.0f, fSeparatorX,
				pData->fResolvedPopupHeight, 1.0f, tResolved.iPopupSeparatorColor);
			if ( iRet != XUI_OK ) return iRet;
		}
		start = pData->arrColumnScroll[column];
		end = start + visible;
		if ( end > count ) end = count;
		for ( ord = start; ord < end; ord++ ) {
			item = __xuiCascaderChildAt(pData, parent, ord);
			if ( item < 0 ) continue;
			r = __xuiCascaderPanelItemRect(pData, column, item);
			active = (column < pData->iActiveDepth) && (pData->arrActive[column] == item);
			selected = (column < pData->iSelectedDepth) && (pData->arrSelected[column] == item);
			hover = (pData->iHoverSource != XUI_CASCADER_HOVER_POINTER_HIDDEN) &&
				(pData->iHoverColumn == column) && (pData->iHoverItem == item);
			disabled = !__xuiCascaderItemEnabled(pData, item);
			hasChildren = __xuiCascaderItemHasChildren(pData, item);
			fill = 0u;
			text = tResolved.iPopupTextColor;
			if ( disabled ) {
				text = tResolved.iPopupDisabledTextColor;
			} else if ( active ) {
				fill = tResolved.iPopupActiveColor;
				text = tResolved.iPopupActiveTextColor;
			} else if ( selected ) {
				fill = tResolved.iPopupSelectedColor;
			} else if ( hover ) {
				fill = tResolved.iPopupHoverColor;
			}
			if ( __xuiCascaderAlpha(fill) != 0 ) {
				iRet = xuiInternalFillBoxPart(pDraw, tOuter, r, fRadius, fill);
				if ( iRet != XUI_OK ) return iRet;
			}
			textRect = r;
			textRect.fX += 14.0f;
			textRect.fW = __xuiCascaderMax(0.0f, textRect.fW - 34.0f);
			iRet = xuiInternalDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=tResolved.pFont, .sText=__xuiCascaderText(pData->arrItems[item].sText), .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, textRect, text, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
			if ( iRet != XUI_OK ) return iRet;
			if ( hasChildren ) {
				arrowRect = r;
				arrowRect.fX = r.fX + r.fW - 24.0f;
				arrowRect.fW = 20.0f;
				iRet = __xuiCascaderDrawChevron(pDraw, arrowRect, 1, active ? tResolved.iPopupActiveTextColor : tResolved.iPopupMutedTextColor);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		if ( count > visible ) {
			thumb.fW = 4.0f;
			thumb.fX = __xuiCascaderLayoutClamp(pData->fColumnWidth * (float)(column + 1)) - 7.0f;
			thumb.fH = __xuiCascaderMin(pData->fResolvedPopupHeight,
				__xuiCascaderMax(18.0f, pData->fResolvedPopupHeight * ((float)visible / (float)count)));
			thumb.fY = (pData->fResolvedPopupHeight - thumb.fH) * ((float)pData->arrColumnScroll[column] / (float)(count - visible));
			iRet = xuiInternalFillBoxPart(pDraw, tOuter, thumb, fRadius, __xuiCascaderColorWithAlpha(tResolved.iPopupMutedTextColor, 95));
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiCascaderContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_cascader_data_t* pData;
	xui_cascader_data_t tResolved;
	xui_font_metrics_t tMetrics;

	if ( (pWidget == NULL) || (pSize == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = (xui_cascader_data_t*)pUser;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiCascaderResolve(pWidget, pData, &tResolved);
	pSize->fX = 190.0f;
	pSize->fY = 30.0f;
	if ((tResolved.pFont != NULL) && (xuiInternalXgeFontGetMetrics(tResolved.pFont, &tMetrics) == XUI_OK) && (tMetrics.fLineHeight > 0.0f)) {
		pSize->fY = __xuiCascaderMax(30.0f, tMetrics.fLineHeight + 12.0f);
	}
	pSize->fX = xuiInternalSnapSize(pSize->fX);
	pSize->fY = xuiInternalSnapSize(pSize->fY);
	if ( (tConstraint.fX >= 0.0f) && (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) && (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static void __xuiCascaderDefaultLayout(xui_layout_t* pLayout)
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
}

static void __xuiCascaderDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiCascaderInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_ENTER, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CLICK, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BOUNDS_CHANGED, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiCascaderOwnerEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiCascaderOwnerEvent, NULL);
	return iRet;
}

static int __xuiCascaderInitPanelEvents(xui_widget pPanel, xui_widget pOwner)
{
	int iRet;

	iRet = xuiWidgetSetEventHandler(pPanel, XUI_EVENT_POINTER_DOWN, __xuiCascaderPanelEvent, pOwner);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pPanel, XUI_EVENT_POINTER_UP, __xuiCascaderPanelEvent, pOwner);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pPanel, XUI_EVENT_POINTER_MOVE, __xuiCascaderPanelEvent, pOwner);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pPanel, XUI_EVENT_POINTER_LEAVE, __xuiCascaderPanelEvent, pOwner);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pPanel, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiCascaderPanelEvent, pOwner);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pPanel, XUI_EVENT_POINTER_WHEEL, __xuiCascaderPanelEvent, pOwner);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pPanel, XUI_EVENT_KEY_DOWN, __xuiCascaderPanelEvent, pOwner);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pPanel, XUI_EVENT_FOCUS, __xuiCascaderPanelEvent, pOwner);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pPanel, XUI_EVENT_BLUR, __xuiCascaderPanelEvent, pOwner);
	return iRet;
}

static xui_cascader_data_t* __xuiCascaderAccessiblePanel(xui_widget pPanel, void* pUser)
{
	xui_widget pOwner = (xui_widget)pUser;
	xui_cascader_data_t* pData = __xuiCascaderGetData(pOwner);
	return pData != NULL && pData->pPanel == pPanel && xuiPopupIsOpen(pData->pPopup) &&
		xuiWidgetGetEffectiveVisible(pOwner) && xuiWidgetGetEffectiveVisible(pPanel) ? pData : NULL;
}

static uint64_t __xuiCascaderAccessibleRowId(const xui_cascader_data_t* pData, int iItem)
{
	return pData->iAccessibleRowBase + (uint64_t)iItem + 2u;
}

#if defined(_WIN32)
static int __xuiCascaderAccessibleRowIndex(const xui_cascader_data_t* pData, int iItem)
{
	int iColumn = __xuiCascaderAccessibleRowColumn(pData, iItem);
	if ( iColumn < 0 ) return -1;
	/* Provider index 0 is the list, followed by all rows in column order. */
	int iIndex = 1 + __xuiCascaderChildOrdinal(pData, __xuiCascaderColumnParent(pData, iColumn), iItem);
	for ( int i = 0; i < iColumn; i++ )
		iIndex += __xuiCascaderChildCount(pData, __xuiCascaderColumnParent(pData, i));
	return iIndex;
}
#endif

static void __xuiCascaderTrackPanelSelection(xui_widget pOwner, const xui_cascader_data_t* pData,
	const xui_cascader_data_t* pBefore, bool bReportRemoval)
{
#if defined(_WIN32)
	if ( pData->iAccessibleRowBase != pBefore->iAccessibleRowBase ||
	     pData->iSelectionRevision != pBefore->iSelectionRevision + 1u ||
	     __xuiCascaderAccessiblePanel(pData->pPanel, pOwner) != pData ||
	     !xuiWidgetGetEffectiveEnabled(pOwner) ) return;
	int iItem = pData->iSelectedLeaf;
	int iIndex = __xuiCascaderAccessibleRowIndex(pData, iItem);
	uint64_t iCurrent = iIndex >= 0 ? __xuiCascaderAccessibleRowId(pData, iItem) : 0;
	/* A clear keeps the original row as the baseline for the rest of this batch. */
	int iOldItem = __xuiCascaderExposedSelection(pBefore);
	xuiInternalNativeAccessibilityTrackVirtualSelectionWithRemoval(pData->pPanel,
		iOldItem >= 0 ? __xuiCascaderAccessibleRowId(pBefore, iOldItem) : 0,
		bReportRemoval ? __xuiCascaderAccessibleRowIndex(pData, iOldItem) : -1,
		iCurrent, iIndex);
#else
	(void)pOwner;
	(void)pData;
	(void)pBefore;
	(void)bReportRemoval;
#endif
}

static int __xuiCascaderAccessiblePanelCount(xui_widget pPanel, void* pUser)
{
	xui_cascader_data_t* pData = __xuiCascaderAccessiblePanel(pPanel, pUser);
	int iColumns = __xuiCascaderColumnCount(pData);
	int iCount = 1;
	for ( int i = 0; i < iColumns; i++ )
		iCount += __xuiCascaderChildCount(pData, __xuiCascaderColumnParent(pData, i));
	return iCount;
}

static int __xuiCascaderAccessiblePanelGet(xui_widget pPanel, int iIndex, xui_accessible_node_t* pNode, void* pUser)
{
	xui_cascader_data_t* pData = __xuiCascaderAccessiblePanel(pPanel, pUser);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pPanel);
	xui_rect_t tClip = xuiInternalWidgetVisibleWorldRect(pPanel, tWorld);
	int iColumns = __xuiCascaderColumnCount(pData);

	if ( iIndex == 0 ) {
		pNode->iId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_LIST;
		pNode->sName = "Cascader options";
		pNode->tBounds = tClip;
		return XUI_OK;
	}
	if ( iIndex < 0 ) return XUI_ERROR_NOT_FOUND;
	for ( int iColumn = 0, iRow = iIndex - 1; iColumn < iColumns; iColumn++ ) {
		int iParent = __xuiCascaderColumnParent(pData, iColumn);
		int iCount = __xuiCascaderChildCount(pData, iParent);
		int iItem, bBranch;
		if ( iRow >= iCount ) {
			iRow -= iCount;
			continue;
		}
		iItem = __xuiCascaderChildAt(pData, iParent, iRow);
		if ( iItem < 0 ) break;
		bBranch = __xuiCascaderItemHasChildren(pData, iItem);
		pNode->iId = __xuiCascaderAccessibleRowId(pData, iItem);
		pNode->iParentId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_LIST_ITEM;
		pNode->sName = __xuiCascaderText(pData->arrItems[iItem].sText);
		/* The row rectangle is panel-local; report only the portion actually drawn. */
		if ( iRow >= pData->arrColumnScroll[iColumn] &&
		     iRow - pData->arrColumnScroll[iColumn] < __xuiCascaderVisibleRows(pData) ) {
			xui_rect_t tRow = __xuiCascaderPanelItemRect(pData, iColumn, iItem);
			tRow.fX += tWorld.fX;
			tRow.fY += tWorld.fY;
			pNode->tBounds = xuiInternalRectIntersect(tClip, tRow);
		}
		if ( pNode->tBounds.fW <= 0.0f || pNode->tBounds.fH <= 0.0f )
			pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
		if ( bBranch )
			pNode->iState |= (iColumn < pData->iActiveDepth && pData->arrActive[iColumn] == iItem) ?
				XUI_ACCESSIBLE_STATE_EXPANDED : XUI_ACCESSIBLE_STATE_COLLAPSED;
		if ( !__xuiCascaderItemEnabled(pData, iItem) || !xuiWidgetGetEffectiveEnabled((xui_widget)pUser) ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
			return XUI_OK;
		}
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW);
		if ( !bBranch || pData->bSelectAnyLevel ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
			pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION);
		}
		if ( pData->iSelectedLeaf == iItem ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
		if ( pData->iHoverItem == iItem && xuiGetFocusWidget(xuiWidgetGetContext(pPanel)) == pPanel )
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		return XUI_OK;
	}
	return XUI_ERROR_NOT_FOUND;
}

static int __xuiCascaderAccessiblePanelFocus(xui_widget pPanel, uint64_t* pId, void* pUser)
{
	xui_cascader_data_t* pData = __xuiCascaderAccessiblePanel(pPanel, pUser);
	*pId = 1;
	if ( pData != NULL && xuiGetFocusWidget(xuiWidgetGetContext(pPanel)) == pPanel &&
	     __xuiCascaderItemEnabled(pData, pData->iHoverItem) &&
	     __xuiCascaderAccessibleRowColumn(pData, pData->iHoverItem) >= 0 )
		*pId = __xuiCascaderAccessibleRowId(pData, pData->iHoverItem);
	return XUI_OK;
}

static int __xuiCascaderAccessibleResolveRow(xui_cascader_data_t* pData, uint64_t iId, int* pItem, int* pColumn)
{
	if ( pData == NULL || iId < pData->iAccessibleRowBase + 2u ||
	     iId - pData->iAccessibleRowBase - 2u >= (uint64_t)pData->iItemCount ) return XUI_ERROR_NOT_FOUND;
	*pItem = (int)(iId - pData->iAccessibleRowBase - 2u);
	*pColumn = __xuiCascaderAccessibleRowColumn(pData, *pItem);
	if ( *pColumn < 0 ) return XUI_ERROR_NOT_FOUND;
	return __xuiCascaderItemEnabled(pData, *pItem) ? XUI_OK : XUI_ERROR_INVALID_STATE;
}

#if defined(_WIN32)
enum {
	XUI_CASCADER_ACCESSIBLE_ADD_SELECTION = 0x100,
	XUI_CASCADER_ACCESSIBLE_REMOVE_SELECTION
};

static int __xuiCascaderAccessibleSelectionAction(xui_widget pPanel, xui_widget pOwner,
	xui_cascader_data_t* pData, uint64_t iId, bool bAdd)
{
	int iItem, iColumn;
	for (;;) {
		int iRet = __xuiCascaderAccessibleResolveRow(pData, iId, &iItem, &iColumn);
		if ( iRet != XUI_OK ) return iRet;
		if ( !xuiInternalAccessibilityCanAct(pOwner) ) return XUI_ERROR_INVALID_STATE;
		if ( !pData->bSelectAnyLevel && __xuiCascaderItemHasChildren(pData, iItem) )
			return XUI_ERROR_UNSUPPORTED;
		if ( bAdd && pData->iSelectedLeaf >= 0 )
			return pData->iSelectedLeaf == iItem ? XUI_OK : XUI_ERROR_INVALID_STATE;
		if ( !bAdd && pData->iSelectedLeaf != iItem ) return XUI_OK;
		if ( !pData->tPointerOwner.bActive ) break;
		iRet = __xuiCascaderCancelPanelPress(pOwner, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiCascaderAccessiblePanel(pPanel, pOwner) != pData ) return XUI_ERROR_NOT_FOUND;
		if ( pData->tPointerOwner.bActive ) return XUI_ERROR_INVALID_STATE;
	}
	/* Membership changes keep the popup session and its accessible rows alive. */
	return bAdd ? __xuiCascaderSetSelectedItem(pOwner, pData, iItem, 1, 1) :
		__xuiCascaderClearInternal(pOwner, pData, 1, true);
}
#endif

static int __xuiCascaderAccessiblePanelAction(xui_widget pPanel, uint64_t iId, int iAction, const void* pPayload, void* pUser)
{
	xui_widget pOwner = (xui_widget)pUser;
	xui_cascader_data_t* pData = __xuiCascaderAccessiblePanel(pPanel, pUser);
	xui_context pContext = xuiWidgetGetContext(pPanel);
	int iItem, iColumn, iOldHover, iOldScroll, iRet;
	(void)pPayload;

	if ( pData == NULL ) return XUI_ERROR_NOT_FOUND;
	if ( !xuiInternalAccessibilityCanAct(pOwner) ) return XUI_ERROR_INVALID_STATE;
	if ( iId <= 1 ) return iAction == XUI_ACCESSIBLE_ACTION_FOCUS ?
		xuiSetFocusWidget(pContext, pPanel) : XUI_ERROR_UNSUPPORTED;
#if defined(_WIN32)
	if ( iAction == XUI_CASCADER_ACCESSIBLE_ADD_SELECTION || iAction == XUI_CASCADER_ACCESSIBLE_REMOVE_SELECTION )
		return __xuiCascaderAccessibleSelectionAction(pPanel, pOwner, pData, iId,
			iAction == XUI_CASCADER_ACCESSIBLE_ADD_SELECTION);
#endif
	if ( iAction != XUI_ACCESSIBLE_ACTION_FOCUS && iAction != XUI_ACCESSIBLE_ACTION_ACTIVATE &&
	     iAction != XUI_ACCESSIBLE_ACTION_SET_SELECTION && iAction != XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW )
		return XUI_ERROR_UNSUPPORTED;
	iRet = __xuiCascaderAccessibleResolveRow(pData, iId, &iItem, &iColumn);
	if ( iRet != XUI_OK ) return iRet;
	if ( pData->tPointerOwner.bActive ) {
		iRet = __xuiCascaderCancelPanelPress(pOwner, pData);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( __xuiCascaderAccessiblePanel(pPanel, pUser) != pData ) return XUI_ERROR_NOT_FOUND;
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS ) {
		iRet = xuiSetFocusWidget(pContext, pPanel);
		if ( iRet != XUI_OK ) return iRet;
	}
	/* Pointer cancellation or focus callbacks can close/reopen or replace this row. */
	iRet = __xuiCascaderAccessibleResolveRow(__xuiCascaderAccessiblePanel(pPanel, pUser), iId, &iItem, &iColumn);
	if ( iRet != XUI_OK ) return iRet;
	if ( !xuiInternalAccessibilityCanAct(pOwner) ||
	     (iAction == XUI_ACCESSIBLE_ACTION_FOCUS && xuiGetFocusWidget(pContext) != pPanel) )
		return XUI_ERROR_INVALID_STATE;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION && !pData->bSelectAnyLevel &&
	     __xuiCascaderItemHasChildren(pData, iItem) ) return XUI_ERROR_UNSUPPORTED;
	iOldScroll = pData->arrColumnScroll[iColumn];
	__xuiCascaderEnsureItemVisible(pData, iColumn, iItem);
	if ( pData->arrColumnScroll[iColumn] != iOldScroll )
		xuiInternalAccessibilityQueue(pPanel, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	if ( iAction != XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW ) {
		iOldHover = pData->iHoverItem;
		pData->iHoverItem = iItem;
		pData->iHoverColumn = iColumn;
		pData->iHoverSource = XUI_CASCADER_HOVER_KEYBOARD;
		if ( iAction != XUI_ACCESSIBLE_ACTION_FOCUS ) {
			iRet = __xuiCascaderCommitCurrent(pOwner, pData);
			if ( iRet != XUI_OK || !__xuiCascaderAlive(pContext, pOwner, pData) ||
			     !xuiPopupIsOpen(pData->pPopup) ) return iRet;
		}
		__xuiCascaderQueuePanelFocus(pData, iOldHover);
	}
	return xuiWidgetInvalidate(pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

#if defined(_WIN32)
static xui_widget __xuiCascaderAccessibleOwner(xui_widget pPanel)
{
	return xuiInternalWidgetIsValid(pPanel) && pPanel->onAccessibleAction == __xuiCascaderAccessiblePanelAction ?
		pPanel->pAccessibleUser : NULL;
}

int xuiInternalCascaderModifyAccessibleSelection(xui_widget pPanel, uint64_t iId, bool bAdd)
{
	if ( !__xuiCascaderAccessibleOwner(pPanel) ) return XUI_ERROR_UNSUPPORTED;
	return xuiWidgetPerformAccessibleAction(pPanel, iId, bAdd ? XUI_CASCADER_ACCESSIBLE_ADD_SELECTION :
		XUI_CASCADER_ACCESSIBLE_REMOVE_SELECTION, NULL);
}

int xuiInternalCascaderResolveAccessibleSelection(xui_widget pPanel, uint64_t* pId, int* pIndex)
{
	xui_widget pOwner = __xuiCascaderAccessibleOwner(pPanel);
	if ( !pOwner ) return XUI_ERROR_UNSUPPORTED;
	xui_cascader_data_t* pData = __xuiCascaderAccessiblePanel(pPanel, pOwner);
	if ( !pData ) return XUI_ERROR_NOT_FOUND;
	*pId = 0;
	*pIndex = -1;
	if ( xuiWidgetGetEffectiveEnabled(pOwner) && __xuiCascaderItemEnabled(pData, pData->iSelectedLeaf) ) {
		*pIndex = __xuiCascaderAccessibleRowIndex(pData, pData->iSelectedLeaf);
		if ( *pIndex >= 0 ) *pId = __xuiCascaderAccessibleRowId(pData, pData->iSelectedLeaf);
	}
	return XUI_OK;
}
#endif

static int __xuiCascaderCreatePopup(xui_widget pWidget, xui_cascader_data_t* pData)
{
	xui_popup_desc_t tDesc;
	xui_cache_policy_t tPolicy;
	int iRet;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pOwner = pWidget;
	tDesc.iAnchor = XUI_POPUP_ANCHOR_BOTTOM_LEFT;
	tDesc.iDirection = XUI_POPUP_DIRECTION_RIGHT_DOWN;
	tDesc.iOutsidePolicy = XUI_POPUP_OUTSIDE_CLOSE;
	tDesc.iOwnerPolicy = XUI_POPUP_OWNER_PASSTHROUGH;
	tDesc.iEscapePolicy = XUI_POPUP_ESCAPE_CLOSE;
	tDesc.iFocusPolicy = XUI_POPUP_FOCUS_CUSTOM;
	__xuiCascaderResolvePopupSize(pData);
	tDesc.fContentWidth = pData->fResolvedPopupWidth;
	tDesc.fContentHeight = pData->fResolvedPopupHeight;
	tDesc.fGap = 2.0f;
	tDesc.fPadding = 0.0f;
	tDesc.fBorderWidth = 1.0f;
	tDesc.fShadowSize = 5.0f;
	tDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	tDesc.iPanelColor = pData->iPopupPanelColor;
	tDesc.iBorderColor = pData->iPopupBorderColor;
	tDesc.iShadowColor = pData->iPopupShadowColor;
	tDesc.iBackdropColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	iRet = xuiInternalPopupCreatePart(pWidget,&pData->pPopup,&tDesc);
	if ( iRet != XUI_OK ) return iRet;
	pData->pPanel = xuiPopupGetContentWidget(pData->pPopup);
	if ( pData->pPanel == NULL ) {
		iRet = XUI_ERROR_NOT_INITIALIZED;
		goto fail;
	}
	__xuiCascaderDefaultCachePolicy(&tPolicy);
	iRet = xuiWidgetSetFocusable(pData->pPanel, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pData->pPanel, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pData->pPanel, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCachePolicy(pData->pPanel, &tPolicy);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCacheRenderCallback(pData->pPanel, __xuiCascaderPanelRender, pWidget);
	if ( iRet == XUI_OK ) iRet = __xuiCascaderInitPanelEvents(pData->pPanel, pWidget);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAccessibilityProvider(pData->pPanel, __xuiCascaderAccessiblePanelCount,
		__xuiCascaderAccessiblePanelGet, __xuiCascaderAccessiblePanelAction, pWidget);
	if ( iRet == XUI_OK ) iRet = xuiInternalAccessibilitySetFocusResolver(pData->pPanel, __xuiCascaderAccessiblePanelFocus);
	if ( iRet == XUI_OK ) iRet = xuiPopupSetChange(pData->pPopup, __xuiCascaderPopupChanged, pWidget);
	if ( iRet == XUI_OK ) iRet = xuiPopupSetFocusPolicy(pData->pPopup, XUI_POPUP_FOCUS_CUSTOM, pData->pPanel);
	if ( iRet == XUI_OK ) iRet = __xuiCascaderApplyPopupStyle(pWidget, pData);
	if ( iRet == XUI_OK ) return XUI_OK;

fail:
	(void)xuiInternalWidgetDestroyPart(pWidget,pData->pPopup);
	pData->pPopup = NULL;
	pData->pPanel = NULL;
	return iRet;
}

static void __xuiCascaderResetItemPath(xui_cascader_data_t* pData)
{
	for ( int i = 0; i < XUI_CASCADER_PATH_CAPACITY; i++ ) pData->arrSelected[i] = -1;
	pData->iSelectedDepth = 0;
	pData->iSelectedLeaf = -1;
	pData->sDisplay[0] = '\0';
	if ( xuiPopupIsOpen(pData->pPopup) ) {
		__xuiCascaderSyncActiveFromSelected(pData);
	} else {
		__xuiCascaderSetActivePath(pData, NULL, 0);
		pData->iHoverColumn = -1;
		pData->iHoverItem = -1;
		pData->iHoverSource = XUI_CASCADER_HOVER_KEYBOARD;
	}
	pData->iPressedColumn = -1;
	pData->iPressedItem = -1;
}

static int __xuiCascaderSetItemsInternal(xui_widget pWidget, xui_cascader_data_t* pData, const xui_cascader_item_t* pItems, int iCount)
{
	xui_cascader_data_t tNext = {0};
	xui_context pContext;
	uint64_t iSelectionRevision, iRowBase;
	int bHadItems;
	int bHadSelection;
	int i;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || !__xuiCascaderItemsValid(pItems, iCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( __xuiCascaderItemsEqual(pData, pItems, iCount) ) return XUI_OK;
	for ( i = 0; i < iCount; i++ ) {
		tNext.arrItems[i] = pItems[i];
		tNext.arrItemTextStorage[i] = __xuiCascaderDuplicateText(pItems[i].sText);
		if ( pItems[i].sText != NULL && tNext.arrItemTextStorage[i] == NULL ) {
			__xuiCascaderClearItemTexts(&tNext);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		tNext.arrItems[i].sText = tNext.arrItemTextStorage[i];
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->tPointerOwner.bActive ) {
		iRet = __xuiCascaderCancelPanelPress(pWidget, pData);
		if ( iRet != XUI_OK ) {
			__xuiCascaderClearItemTexts(&tNext);
			return iRet;
		}
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) {
			__xuiCascaderClearItemTexts(&tNext);
			return XUI_OK;
		}
	}
	iRet = __xuiCascaderInvalidateModelWidgets(pWidget, pData);
	if ( iRet != XUI_OK ) {
		__xuiCascaderClearItemTexts(&tNext);
		return iRet;
	}
	/* Placement can fail or call out. Keep the current rows and IDs live until it succeeds. */
	iSelectionRevision = pData->iSelectionRevision;
	iRowBase = pData->iAccessibleRowBase;
	tNext.iItemCount = iCount;
	tNext.fColumnWidth = pData->fColumnWidth;
	tNext.fItemHeight = pData->fItemHeight;
	tNext.fPopupHeight = pData->fPopupHeight;
	tNext.fPopupMaxHeight = pData->fPopupMaxHeight;
	__xuiCascaderResolvePopupSize(&tNext);
	iRet = __xuiCascaderApplyPopupStyleForLayout(pWidget, pData, &tNext);
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) {
		__xuiCascaderClearItemTexts(&tNext);
		return iRet;
	}
	if ( iRet != XUI_OK || pData->iSelectionRevision != iSelectionRevision ||
	     pData->iAccessibleRowBase != iRowBase ) {
		xerror* pError = xrtTakeError();
		__xuiCascaderClearItemTexts(&tNext);
		(void)__xuiCascaderApplyPopupStyle(pWidget, pData);
		xrtSetErrorTake(pError);
		return iRet;
	}
	bHadItems = pData->iItemCount > 0;
	bHadSelection = (pData->iSelectedDepth > 0) || (pData->iSelectedLeaf >= 0);
	__xuiCascaderClearItemTexts(pData);
	__xuiCascaderRetireAccessibleRows(pData);
	memcpy(pData->arrItems, tNext.arrItems, sizeof(pData->arrItems));
	memcpy(pData->arrItemTextStorage, tNext.arrItemTextStorage, sizeof(pData->arrItemTextStorage));
	pData->iItemCount = iCount;
	pData->iSelectionRevision++;
	__xuiCascaderResetItemPath(pData);
	if ( bHadSelection ) __xuiCascaderChange(pData);
	if ( xuiPopupIsOpen(pData->pPopup) ) {
		xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
		if ( bHadSelection ) xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		if ( xuiGetFocusWidget(pContext) == pData->pPanel )
			xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	if ( bHadSelection ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	}
	if ( bHadItems ) __xuiCascaderPruneAccessibleRows(pData);
	return XUI_OK;
}

static int __xuiCascaderInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_cascader_data_t* pData;
	const xui_cascader_desc_t* pDesc;
	int iRet;

	(void)pUser;
	pData = (xui_cascader_data_t*)pTypeData;
	pDesc = (const xui_cascader_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiCascaderDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiCascaderDefaults(pData);
	__xuiCascaderApplyDesc(pData, pDesc);
	iRet = xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pWidget, XUI_FLOW_ABSOLUTE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_VISIBLE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPadding(pWidget, (xui_thickness_t){0.0f, 0.0f, 0.0f, 0.0f});
	if ( iRet == XUI_OK ) iRet = __xuiCascaderInitEvents(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiCascaderCreatePopup(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( (pDesc != NULL) && (pDesc->arrItems != NULL) && (pDesc->iItemCount > 0) ) {
		iRet = __xuiCascaderSetItemsInternal(pWidget, pData, pDesc->arrItems, pDesc->iItemCount);
		if ( iRet != XUI_OK ) goto fail;
		if ( (pDesc->arrSelectedValues != NULL) && (pDesc->iSelectedDepth > 0) ) {
			iRet = __xuiCascaderSetSelectedPathInternal(pWidget, pData, pDesc->arrSelectedValues, pDesc->iSelectedDepth, 0);
			if ( iRet != XUI_OK ) goto fail;
		}
	}
	iRet = __xuiCascaderSyncState(pWidget, pData);
	if ( iRet == XUI_OK ) return XUI_OK;

fail:
	if ( pData->pPopup != NULL ) (void)xuiInternalWidgetDestroyPart(pWidget,pData->pPopup);
	pData->pPopup = NULL;
	pData->pPanel = NULL;
	__xuiCascaderClearItemTexts(pData);
	return iRet;
}

static void __xuiCascaderDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_cascader_data_t* pData;

	(void)pWidget;
	(void)pUser;
	pData = (xui_cascader_data_t*)pTypeData;
	if ( pData != NULL ) {
		(void)__xuiCascaderCancelPanelPress(pWidget, pData);
		if ( pData->pPopup != NULL ) (void)xuiInternalWidgetDestroyPart(pWidget,pData->pPopup);
		__xuiCascaderClearItemTexts(pData);
		memset(pData, 0, sizeof(*pData));
	}
}

static void __xuiCascaderRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static void __xuiCascaderRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	xuiInternalRegisterRadius(pContext, pType, "cascader.radius");
	xuiInternalRegisterRadius(pContext, pType, "cascader.popup.radius");
	uint32_t paintDirty;
	uint32_t layoutDirty;

	paintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	layoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.text.color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.placeholder.color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.background.color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.background.hover_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.background.open_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.border.color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.border.hover_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.border.focus_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.arrow.color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.text.disabled_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.background.disabled_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.arrow.disabled_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.button.color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.button.hover_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.button.open_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.panel_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.border_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.shadow_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.text_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.muted_text_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.hover_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.active_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.selected_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.active_text_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.disabled_text_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.popup.separator_color", XUI_STYLE_VALUE_COLOR, paintDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "cascader.border.width", XUI_STYLE_VALUE_FLOAT, layoutDirty, 0);
	__xuiCascaderRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, layoutDirty, XUI_STYLE_PROPERTY_INHERITED);
}

static xui_cascader_data_t* __xuiCascaderGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return NULL;
	pContext = xuiWidgetGetContext(pWidget);
	pType = xuiWidgetFindType(pContext, "cascader");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) return NULL;
	return (xui_cascader_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiCascaderAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);

	if ( (pData == NULL) || (pNode == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_COMBOBOX;
	pNode->iState |= XUI_ACCESSIBLE_STATE_READONLY;
	pNode->iState |= xuiCascaderIsOpen(pWidget) ? XUI_ACCESSIBLE_STATE_EXPANDED : XUI_ACCESSIBLE_STATE_COLLAPSED;
	pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_EXPAND) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_COLLAPSE) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE);
	pNode->sName = (pData->sPlaceholder[0] != '\0') ? pData->sPlaceholder : "Cascader";
	pNode->sValue = pData->sDisplay;
	return XUI_OK;
}

static int __xuiCascaderAccessibleAction(xui_widget pWidget, int iAction, const void* pPayload)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	const xui_accessible_value_t* pValue;
	int iItem;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iAction == XUI_ACCESSIBLE_ACTION_EXPAND )
		return xuiPopupIsOpen(pData->pPopup) ? XUI_OK : xuiCascaderOpen(pWidget);
	if ( iAction == XUI_ACCESSIBLE_ACTION_COLLAPSE ) return xuiCascaderClose(pWidget);
	if ( iAction != XUI_ACCESSIBLE_ACTION_SET_VALUE ) return XUI_ERROR_UNSUPPORTED;
	pValue = (const xui_accessible_value_t*)pPayload;
	if ( (pValue == NULL) || (pValue->iSize < sizeof(*pValue)) ||
	     (pValue->iType != XUI_ACCESSIBLE_VALUE_NUMBER) ||
	     !(pValue->fNumber >= 0.0 && pValue->fNumber < (double)pData->iItemCount) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iItem = (int)pValue->fNumber;
	if ( (double)iItem != pValue->fNumber || !__xuiCascaderItemEnabled(pData, iItem) ||
	     (!pData->bSelectAnyLevel && __xuiCascaderItemHasChildren(pData, iItem)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiCascaderSetSelectedItem(pWidget, pData, iItem, 1, 1);
}

static const xui_internal_accessibility_adapter_t g_xuiCascaderAccessible = {
	.getNode = __xuiCascaderAccessibleNode,
	.performAction = __xuiCascaderAccessibleAction
};

XUI_API xui_widget_type xuiCascaderGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	xui_layout_t tLayout;
	xui_cache_policy_t tPolicy;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "cascader");
	if ( pType != NULL ) return pType;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "cascader";
	tDesc.iTypeDataSize = sizeof(xui_cascader_data_t);
	tDesc.onInit = __xuiCascaderInit;
	tDesc.onDestroy = __xuiCascaderDestroy;
	tDesc.onContentMeasure = __xuiCascaderContentMeasure;
	tDesc.onCacheRender = __xuiCascaderOwnerRender;
	__xuiCascaderDefaultLayout(&tLayout);
	__xuiCascaderDefaultCachePolicy(&tPolicy);
	tDesc.tLayout = tLayout;
	tDesc.tCachePolicy = tPolicy;
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) return NULL;
	__xuiCascaderRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiCascaderSyncStyle;
	pType->pAccessibleAdapter = &g_xuiCascaderAccessible;
	    static const size_t fontOffsets[]={offsetof(xui_cascader_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
    return pType;
}

XUI_API int xuiCascaderCreate(xui_context pContext, xui_widget* ppWidget, const xui_cascader_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !__xuiCascaderDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiCascaderGetType(pContext);
	if ( pType == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiCascaderSetRadius(xui_widget pWidget, float fRadius)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return xuiInternalSetRadius(pWidget, pData ? &pData->fRadius : NULL, fRadius);
}

XUI_API float xuiCascaderGetRadius(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return pData ? pData->fRadius : 0.0f;
}

XUI_API int xuiCascaderSetPopupRadius(xui_widget pWidget, float fRadius)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( !pData || !xuiInternalRadiusValid(fRadius) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fPopupRadius == fRadius ) return XUI_OK;
	int iRet = xuiInternalSetRadius(pWidget, &pData->fPopupRadius, fRadius);
	if ( iRet == XUI_OK ) pData->bChildStyleSynced = 0;
	return iRet;
}

XUI_API float xuiCascaderGetPopupRadius(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return pData ? pData->fPopupRadius : 0.0f;
}

XUI_API int xuiCascaderSetChangeOwned(xui_widget pWidget, xui_cascader_change_proc onChange, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onChange, onChange != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiCascaderSetChange(xui_widget pWidget, xui_cascader_change_proc onChange, void* pUser)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onChange) )
		return xuiCascaderSetChangeOwned(pWidget, onChange, pUser, NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiCascaderSetItems(xui_widget pWidget, const xui_cascader_item_t* pItems, int iCount)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiCascaderSetItemsInternal(pWidget, pData, pItems, iCount);
}

XUI_API int xuiCascaderGetItemCount(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->iItemCount : 0;
}

static const xui_cascader_item_t* __xuiCascaderGetItem(xui_widget pWidget, int iIndex)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return NULL;
	return &pData->arrItems[iIndex];
}

XUI_API const xui_cascader_item_t* xuiCascaderGetItem(xui_widget pWidget, int iIndex)
{
	return __xuiCascaderGetItem(pWidget, iIndex);
}

XUI_API int xuiCascaderGetItemDescriptor(xui_widget pWidget, int iIndex, xui_cascader_item_t* pItem)
{
	if ( pItem == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	const xui_cascader_item_t* pStored = __xuiCascaderGetItem(pWidget, iIndex);
	if ( pStored == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pItem = *pStored;
	return XUI_OK;
}

XUI_API int xuiCascaderSetSelectedPath(xui_widget pWidget, const int* arrValues, int iDepth)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiCascaderSetSelectedPathInternal(pWidget, pData, arrValues, iDepth, 0);
}

static int __xuiCascaderCopySelectedPath(const xui_cascader_data_t* pData, int* arrValues, int iCapacity)
{
	if ( arrValues != NULL ) {
		for ( int i = 0; i < pData->iSelectedDepth && i < iCapacity; i++ ) {
			arrValues[i] = pData->arrItems[pData->arrSelected[i]].iValue;
		}
	}
	return pData->iSelectedDepth;
}

XUI_API int xuiCascaderGetSelectedPath(xui_widget pWidget, int* arrValues, int iCapacity)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( (pData == NULL) || (iCapacity < 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiCascaderCopySelectedPath(pData, arrValues, iCapacity);
}

XUI_API int xuiCascaderGetSelectedPathSnapshot(xui_widget pWidget, xui_cascader_path_t* pPath)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL || pPath == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_cascader_path_t tPath = {0};
	tPath.iDepth = __xuiCascaderCopySelectedPath(pData, tPath.arrValues, XUI_CASCADER_PATH_CAPACITY);
	*pPath = tPath;
	return XUI_OK;
}

XUI_API int xuiCascaderGetSelectedDepth(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->iSelectedDepth : 0;
}

XUI_API int xuiCascaderGetSelectedLeaf(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->iSelectedLeaf : -1;
}

XUI_API const char* xuiCascaderGetSelectedText(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->sDisplay : "";
}

XUI_API int xuiCascaderClear(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiCascaderClearInternal(pWidget, pData, 0, false);
}

XUI_API int xuiCascaderOpen(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiCascaderOpenInternal(pWidget, pData);
}

XUI_API int xuiCascaderClose(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiCascaderCloseInternal(pWidget, pData);
}

XUI_API int xuiCascaderToggle(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return (pData->pPopup != NULL && xuiPopupIsOpen(pData->pPopup)) ? xuiCascaderClose(pWidget) : xuiCascaderOpen(pWidget);
}

XUI_API int xuiCascaderIsOpen(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL && pData->pPopup != NULL) ? xuiPopupIsOpen(pData->pPopup) : 0;
}

XUI_API int xuiCascaderSetShowAllLevels(xui_widget pWidget, int bShowAllLevels)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	int bValue;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bValue = bShowAllLevels ? 1 : 0;
	if ( pData->bShowAllLevels == bValue ) return XUI_OK;
	pData->bShowAllLevels = bValue;
	__xuiCascaderSyncDisplay(pData);
	if ( pData->iSelectedDepth > 0 ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiCascaderGetShowAllLevels(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->bShowAllLevels : 0;
}

XUI_API int xuiCascaderSetClearable(xui_widget pWidget, int bClearable)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	int bValue;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bValue = bClearable ? 1 : 0;
	if ( pData->bClearable == bValue ) return XUI_OK;
	pData->bClearable = bValue;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiCascaderGetClearable(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->bClearable : 0;
}

XUI_API int xuiCascaderSetSelectAnyLevel(xui_widget pWidget, int bSelectAnyLevel)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	xui_context pContext;
	int bValue;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bValue = bSelectAnyLevel ? 1 : 0;
	if ( pData->bSelectAnyLevel == bValue ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !bValue && pData->iSelectedLeaf >= 0 &&
	     __xuiCascaderItemHasChildren(pData, pData->iSelectedLeaf) ) {
		iRet = __xuiCascaderClearInternal(pWidget, pData, 0, false);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	pData->bSelectAnyLevel = bValue;
	if ( xuiPopupIsOpen(pData->pPopup) )
		xuiInternalAccessibilityQueue(pData->pPanel, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiCascaderGetSelectAnyLevel(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->bSelectAnyLevel : 0;
}

XUI_API int xuiCascaderSetExpandTrigger(xui_widget pWidget, int iExpandTrigger)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( (pData == NULL) || !__xuiCascaderExpandTriggerValid(iExpandTrigger) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iExpandTrigger == iExpandTrigger ) return XUI_OK;
	pData->iExpandTrigger = iExpandTrigger;
	return XUI_OK;
}

XUI_API int xuiCascaderGetExpandTrigger(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->iExpandTrigger : XUI_CASCADER_EXPAND_CLICK;
}

XUI_API int xuiCascaderSetPopupSize(xui_widget pWidget, float fColumnWidth, float fPopupHeight, float fPopupMaxHeight)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	xui_context pContext;
	float fOldColumnWidth;
	float fOldPopupHeight;
	float fOldPopupMaxHeight;
	float fNewColumnWidth;
	float fNewPopupMaxHeight;
	int iRet;
	if ( (pData == NULL) || !__xuiCascaderMetricValid(fColumnWidth) ||
	     !__xuiCascaderMetricValid(fPopupHeight) ||
	     !__xuiCascaderMetricValid(fPopupMaxHeight) ) return XUI_ERROR_INVALID_ARGUMENT;
	fNewColumnWidth = (fColumnWidth > 0.0f) ? fColumnWidth : pData->fColumnWidth;
	fNewPopupMaxHeight = (fPopupMaxHeight > 0.0f) ? fPopupMaxHeight : pData->fPopupMaxHeight;
	if ( pData->fColumnWidth == fNewColumnWidth && pData->fPopupHeight == fPopupHeight &&
	     pData->fPopupMaxHeight == fNewPopupMaxHeight ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->tPointerOwner.bActive ) {
		iRet = __xuiCascaderCancelPanelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	fOldColumnWidth = pData->fColumnWidth;
	fOldPopupHeight = pData->fPopupHeight;
	fOldPopupMaxHeight = pData->fPopupMaxHeight;
	pData->fColumnWidth = fNewColumnWidth;
	pData->fPopupHeight = fPopupHeight;
	pData->fPopupMaxHeight = fNewPopupMaxHeight;
	iRet = (pData->pPopup != NULL) ? __xuiCascaderApplyPopupStyle(pWidget, pData) : XUI_OK;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return iRet;
	if ( iRet != XUI_OK ) {
		pData->fColumnWidth = fOldColumnWidth;
		pData->fPopupHeight = fOldPopupHeight;
		pData->fPopupMaxHeight = fOldPopupMaxHeight;
		if ( pData->pPopup != NULL ) (void)__xuiCascaderApplyPopupStyle(pWidget, pData);
	}
	return iRet;
}

XUI_API int xuiCascaderGetPopupSize(xui_widget pWidget, float* pColumnWidth, float* pPopupHeight, float* pPopupMaxHeight)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pColumnWidth != NULL ) *pColumnWidth = pData->fColumnWidth;
	if ( pPopupHeight != NULL ) *pPopupHeight = pData->fPopupHeight;
	if ( pPopupMaxHeight != NULL ) *pPopupMaxHeight = pData->fPopupMaxHeight;
	return XUI_OK;
}

XUI_API int xuiCascaderSetPopupPlacement(xui_widget pWidget, int iPlacement)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	xui_context pContext;
	int iOldPlacement;
	int iRet;
	if ( (pData == NULL) || !__xuiCascaderPlacementValid(iPlacement) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iPopupPlacement == iPlacement ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->tPointerOwner.bActive ) {
		iRet = __xuiCascaderCancelPanelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	iOldPlacement = pData->iPopupPlacement;
	pData->iPopupPlacement = iPlacement;
	iRet = (pData->pPopup != NULL) ? __xuiCascaderApplyPopupStyle(pWidget, pData) : XUI_OK;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return iRet;
	if ( iRet != XUI_OK ) {
		pData->iPopupPlacement = iOldPlacement;
		if ( pData->pPopup != NULL ) (void)__xuiCascaderApplyPopupStyle(pWidget, pData);
	}
	return iRet;
}

XUI_API int xuiCascaderGetPopupPlacement(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->iPopupPlacement : XUI_CASCADER_POPUP_AUTO;
}

XUI_API int xuiCascaderSetMetrics(xui_widget pWidget, float fItemHeight, float fBorderWidth)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	xui_context pContext;
	float fOldItemHeight;
	float fOldBorderWidth;
	int iRet;
	if ( (pData == NULL) || !__xuiCascaderMetricValid(fItemHeight) ||
	     !__xuiCascaderMetricValid(fBorderWidth) || (fItemHeight <= 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->fItemHeight == fItemHeight && pData->fBorderWidth == fBorderWidth ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->tPointerOwner.bActive ) {
		iRet = __xuiCascaderCancelPanelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	iRet = __xuiCascaderInvalidateModelWidgets(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	fOldItemHeight = pData->fItemHeight;
	fOldBorderWidth = pData->fBorderWidth;
	pData->fItemHeight = fItemHeight;
	pData->fBorderWidth = fBorderWidth;
	iRet = (pData->pPopup != NULL) ? __xuiCascaderApplyPopupStyle(pWidget, pData) : XUI_OK;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return iRet;
	if ( iRet != XUI_OK ) {
		pData->fItemHeight = fOldItemHeight;
		pData->fBorderWidth = fOldBorderWidth;
		if ( pData->pPopup != NULL ) (void)__xuiCascaderApplyPopupStyle(pWidget, pData);
	}
	return iRet;
}

XUI_API int xuiCascaderGetMetrics(xui_widget pWidget, float* pItemHeight, float* pBorderWidth)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pItemHeight != NULL ) *pItemHeight = pData->fItemHeight;
	if ( pBorderWidth != NULL ) *pBorderWidth = pData->fBorderWidth;
	return XUI_OK;
}

XUI_API int xuiCascaderSetColors(xui_widget pWidget, uint32_t iText, uint32_t iPlaceholder, uint32_t iDisabledText, uint32_t iBackground, uint32_t iHoverBackground, uint32_t iOpenBackground, uint32_t iDisabledBackground)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iTextColor == iText && pData->iPlaceholderColor == iPlaceholder &&
	     pData->iDisabledTextColor == iDisabledText && pData->iBackgroundColor == iBackground &&
	     pData->iHoverBackgroundColor == iHoverBackground && pData->iOpenBackgroundColor == iOpenBackground &&
	     pData->iDisabledBackgroundColor == iDisabledBackground ) return XUI_OK;
	pData->iTextColor = iText;
	pData->iPlaceholderColor = iPlaceholder;
	pData->iDisabledTextColor = iDisabledText;
	pData->iBackgroundColor = iBackground;
	pData->iHoverBackgroundColor = iHoverBackground;
	pData->iOpenBackgroundColor = iOpenBackground;
	pData->iDisabledBackgroundColor = iDisabledBackground;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiCascaderGetColors(xui_widget pWidget, uint32_t* pText, uint32_t* pPlaceholder, uint32_t* pDisabledText, uint32_t* pBackground, uint32_t* pHoverBackground, uint32_t* pOpenBackground, uint32_t* pDisabledBackground)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pText != NULL ) *pText = pData->iTextColor;
	if ( pPlaceholder != NULL ) *pPlaceholder = pData->iPlaceholderColor;
	if ( pDisabledText != NULL ) *pDisabledText = pData->iDisabledTextColor;
	if ( pBackground != NULL ) *pBackground = pData->iBackgroundColor;
	if ( pHoverBackground != NULL ) *pHoverBackground = pData->iHoverBackgroundColor;
	if ( pOpenBackground != NULL ) *pOpenBackground = pData->iOpenBackgroundColor;
	if ( pDisabledBackground != NULL ) *pDisabledBackground = pData->iDisabledBackgroundColor;
	return XUI_OK;
}

XUI_API int xuiCascaderSetBorderColors(xui_widget pWidget, uint32_t iBorder, uint32_t iHoverBorder, uint32_t iFocusBorder)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iBorderColor == iBorder && pData->iHoverBorderColor == iHoverBorder &&
	     pData->iFocusBorderColor == iFocusBorder ) return XUI_OK;
	pData->iBorderColor = iBorder;
	pData->iHoverBorderColor = iHoverBorder;
	pData->iFocusBorderColor = iFocusBorder;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiCascaderGetBorderColors(xui_widget pWidget, uint32_t* pBorder, uint32_t* pHoverBorder, uint32_t* pFocusBorder)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pBorder != NULL ) *pBorder = pData->iBorderColor;
	if ( pHoverBorder != NULL ) *pHoverBorder = pData->iHoverBorderColor;
	if ( pFocusBorder != NULL ) *pFocusBorder = pData->iFocusBorderColor;
	return XUI_OK;
}

XUI_API int xuiCascaderSetArrowColors(xui_widget pWidget, uint32_t iArrow, uint32_t iDisabledArrow)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iArrowColor == iArrow && pData->iDisabledArrowColor == iDisabledArrow ) return XUI_OK;
	pData->iArrowColor = iArrow;
	pData->iDisabledArrowColor = iDisabledArrow;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiCascaderGetArrowColors(xui_widget pWidget, uint32_t* pArrow, uint32_t* pDisabledArrow)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pArrow != NULL ) *pArrow = pData->iArrowColor;
	if ( pDisabledArrow != NULL ) *pDisabledArrow = pData->iDisabledArrowColor;
	return XUI_OK;
}

XUI_API int xuiCascaderSetButtonColors(xui_widget pWidget, uint32_t iButton, uint32_t iButtonHover, uint32_t iButtonOpen)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iButtonColor == iButton && pData->iButtonHoverColor == iButtonHover &&
	     pData->iButtonOpenColor == iButtonOpen ) return XUI_OK;
	pData->iButtonColor = iButton;
	pData->iButtonHoverColor = iButtonHover;
	pData->iButtonOpenColor = iButtonOpen;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiCascaderGetButtonColors(xui_widget pWidget, uint32_t* pButton, uint32_t* pButtonHover, uint32_t* pButtonOpen)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pButton != NULL ) *pButton = pData->iButtonColor;
	if ( pButtonHover != NULL ) *pButtonHover = pData->iButtonHoverColor;
	if ( pButtonOpen != NULL ) *pButtonOpen = pData->iButtonOpenColor;
	return XUI_OK;
}

XUI_API int xuiCascaderSetPopupColors(xui_widget pWidget, uint32_t iPanel, uint32_t iBorder, uint32_t iShadow, uint32_t iText, uint32_t iMutedText, uint32_t iHover, uint32_t iActive, uint32_t iSelected, uint32_t iActiveText, uint32_t iDisabledText, uint32_t iSeparator)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	xui_context pContext;
	uint32_t arrOld[11];
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iPopupPanelColor == iPanel && pData->iPopupBorderColor == iBorder &&
	     pData->iPopupShadowColor == iShadow && pData->iPopupTextColor == iText &&
	     pData->iPopupMutedTextColor == iMutedText && pData->iPopupHoverColor == iHover &&
	     pData->iPopupActiveColor == iActive && pData->iPopupSelectedColor == iSelected &&
	     pData->iPopupActiveTextColor == iActiveText &&
	     pData->iPopupDisabledTextColor == iDisabledText &&
	     pData->iPopupSeparatorColor == iSeparator ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	arrOld[0] = pData->iPopupPanelColor;
	arrOld[1] = pData->iPopupBorderColor;
	arrOld[2] = pData->iPopupShadowColor;
	arrOld[3] = pData->iPopupTextColor;
	arrOld[4] = pData->iPopupMutedTextColor;
	arrOld[5] = pData->iPopupHoverColor;
	arrOld[6] = pData->iPopupActiveColor;
	arrOld[7] = pData->iPopupSelectedColor;
	arrOld[8] = pData->iPopupActiveTextColor;
	arrOld[9] = pData->iPopupDisabledTextColor;
	arrOld[10] = pData->iPopupSeparatorColor;
	pData->iPopupPanelColor = iPanel;
	pData->iPopupBorderColor = iBorder;
	pData->iPopupShadowColor = iShadow;
	pData->iPopupTextColor = iText;
	pData->iPopupMutedTextColor = iMutedText;
	pData->iPopupHoverColor = iHover;
	pData->iPopupActiveColor = iActive;
	pData->iPopupSelectedColor = iSelected;
	pData->iPopupActiveTextColor = iActiveText;
	pData->iPopupDisabledTextColor = iDisabledText;
	pData->iPopupSeparatorColor = iSeparator;
	iRet = (pData->pPopup != NULL) ? __xuiCascaderApplyPopupStyle(pWidget, pData) : XUI_OK;
	if ( !__xuiCascaderAlive(pContext, pWidget, pData) ) return iRet;
	if ( iRet != XUI_OK ) {
		pData->iPopupPanelColor = arrOld[0];
		pData->iPopupBorderColor = arrOld[1];
		pData->iPopupShadowColor = arrOld[2];
		pData->iPopupTextColor = arrOld[3];
		pData->iPopupMutedTextColor = arrOld[4];
		pData->iPopupHoverColor = arrOld[5];
		pData->iPopupActiveColor = arrOld[6];
		pData->iPopupSelectedColor = arrOld[7];
		pData->iPopupActiveTextColor = arrOld[8];
		pData->iPopupDisabledTextColor = arrOld[9];
		pData->iPopupSeparatorColor = arrOld[10];
		if ( pData->pPopup != NULL ) (void)__xuiCascaderApplyPopupStyle(pWidget, pData);
	}
	return iRet;
}

XUI_API int xuiCascaderGetPopupColors(xui_widget pWidget, uint32_t* pPanel, uint32_t* pBorder, uint32_t* pShadow, uint32_t* pText, uint32_t* pMutedText, uint32_t* pHover, uint32_t* pActive, uint32_t* pSelected, uint32_t* pActiveText, uint32_t* pDisabledText, uint32_t* pSeparator)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pPanel != NULL ) *pPanel = pData->iPopupPanelColor;
	if ( pBorder != NULL ) *pBorder = pData->iPopupBorderColor;
	if ( pShadow != NULL ) *pShadow = pData->iPopupShadowColor;
	if ( pText != NULL ) *pText = pData->iPopupTextColor;
	if ( pMutedText != NULL ) *pMutedText = pData->iPopupMutedTextColor;
	if ( pHover != NULL ) *pHover = pData->iPopupHoverColor;
	if ( pActive != NULL ) *pActive = pData->iPopupActiveColor;
	if ( pSelected != NULL ) *pSelected = pData->iPopupSelectedColor;
	if ( pActiveText != NULL ) *pActiveText = pData->iPopupActiveTextColor;
	if ( pDisabledText != NULL ) *pDisabledText = pData->iPopupDisabledTextColor;
	if ( pSeparator != NULL ) *pSeparator = pData->iPopupSeparatorColor;
	return XUI_OK;
}

XUI_API int xuiCascaderSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
	xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotBegin(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
	iRet = (pData->pPanel != NULL) ? xuiWidgetInvalidate(pData->pPanel, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : XUI_OK;
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	return xuiInternalFontSlotEnd(&fontUpdate,true,xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API xui_font xuiCascaderGetFont(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->pFont : NULL;
}

XUI_API int xuiCascaderSetPlaceholder(xui_widget pWidget, const char* sPlaceholder)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	char sValue[sizeof(pData->sPlaceholder)];
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiCascaderCopyText(sValue, (int)sizeof(sValue), sPlaceholder);
	if ( strcmp(pData->sPlaceholder, sValue) == 0 ) return XUI_OK;
	memcpy(pData->sPlaceholder, sValue, sizeof(sValue));
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API const char* xuiCascaderGetPlaceholder(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->sPlaceholder : "";
}

XUI_API int xuiCascaderSetSeparator(xui_widget pWidget, const char* sSeparator)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	char sValue[sizeof(pData->sSeparator)];
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiCascaderCopyText(sValue, (int)sizeof(sValue), sSeparator);
	if ( strcmp(pData->sSeparator, sValue) == 0 ) return XUI_OK;
	memcpy(pData->sSeparator, sValue, sizeof(sValue));
	__xuiCascaderSyncDisplay(pData);
	if ( pData->iSelectedDepth > 0 ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API const char* xuiCascaderGetSeparator(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->sSeparator : "";
}

XUI_API xui_widget xuiCascaderGetPopupWidget(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->pPopup : NULL;
}

XUI_API xui_widget xuiCascaderGetPanelWidget(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->pPanel : NULL;
}

XUI_API int xuiCascaderGetColumnCount(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? __xuiCascaderColumnCount(pData) : 0;
}

XUI_API xui_rect_t xuiCascaderGetItemRect(xui_widget pWidget, int iColumn, int iItem)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	__xuiCascaderClampScrolls(pData);
	return __xuiCascaderPanelItemRect(pData, iColumn, iItem);
}

XUI_API xui_rect_t xuiCascaderGetButtonRect(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	__xuiCascaderUpdateOwnerRects(pWidget, pData);
	return pData->tButtonRect;
}

XUI_API xui_rect_t xuiCascaderGetClearRect(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	__xuiCascaderUpdateOwnerRects(pWidget, pData);
	return pData->tClearRect;
}

XUI_API xui_rect_t xuiCascaderGetTextRect(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	if ( pData == NULL ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	__xuiCascaderUpdateOwnerRects(pWidget, pData);
	return pData->tTextRect;
}

XUI_API uint32_t xuiCascaderGetState(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return __xuiCascaderState(pWidget, pData);
}

XUI_API int xuiCascaderGetChangeCount(xui_widget pWidget)
{
	xui_cascader_data_t* pData = __xuiCascaderGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
