#include "xui_config.h"
#if XUI_ENABLE_MENUBAR
#include "xui_internal.h"
#include "xui_pointer_press_internal.h"
#ifdef _WIN32
#include "xui_menubar_win32_internal.h"
#include "xui_native_accessibility_internal.h"
#endif

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <string.h>

#define XUI_MENUBAR_ITEM_STATE_MASK XUI_MENUBAR_ITEM_ENABLED

int xuiInternalMenuCommitShortcut(xui_widget pMenu, int iKey, uint32_t iModifiers);
int xuiInternalMenuBarOwnsOpenMenu(xui_widget pBar, xui_widget pMenu);
int xuiInternalMenuBarMenuClosed(xui_widget pBar, xui_widget pMenu);

typedef struct xui_menubar_data_t {
	xui_widget pWidget;
	struct xui_menubar_data_t* pNext;
	xui_font pFont;
	xui_menubar_item_t arrItems[XUI_MENUBAR_ITEM_CAPACITY];
	uint64_t arrAccessibleItemIds[XUI_MENUBAR_ITEM_CAPACITY];
	uint64_t iLastAccessibleItemId;
#ifdef _WIN32
	uint64_t iPublishedExpandedTitle;
#endif
	char* arrDisplayText[XUI_MENUBAR_ITEM_CAPACITY];
	float arrTextWidth[XUI_MENUBAR_ITEM_CAPACITY];
	unsigned char arrSelectBound[XUI_MENUBAR_ITEM_CAPACITY];
	xui_menubar_metrics_t tMetrics;
	xui_menubar_colors_t tColors;
	xui_menubar_metrics_t tLayoutMetrics;
	xui_vec2_t tMeasured;
	xui_font pLayoutFont;
	xui_menu_select_proc onSelect;
	void* pSelectUser;
	float fLayoutHeight;
	uint32_t iLayoutDpiGeneration;
	int iItemCount;
	int iHover;
	int iActive;
	int iOpen;
	xui_pointer_owner_t tPointerOwner;
	int iChangeCount;
	int bLayoutDirty;
	int bLayoutValid;
} xui_menubar_data_t;

typedef struct xui_menubar_resolved_t {
	uint32_t iActiveTextColor;
	xui_font pFont;
	xui_menubar_metrics_t tMetrics;
	xui_menubar_colors_t tColors;
} xui_menubar_resolved_t;

static xui_menubar_data_t* __xuiMenuBarGetData(xui_widget pWidget);
static int __xuiMenuBarMetricsValid(const xui_menubar_metrics_t* pMetrics);
static int __xuiMenuBarColorsValid(const xui_menubar_colors_t* pColors);
static int __xuiMenuBarMenuValid(xui_widget pWidget, xui_widget pMenu);
static int __xuiMenuBarSetHover(xui_widget pWidget, xui_menubar_data_t* pData, int iIndex);
static int __xuiMenuBarCloseOpen(xui_widget pWidget, xui_menubar_data_t* pData);
static int __xuiMenuBarModeExit(xui_widget pWidget, xui_menubar_data_t* pData);
static int __xuiMenuBarHotkeyEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser);
#ifdef _WIN32
static void __xuiMenuBarPublishExpandedTitle(xui_widget pWidget, xui_menubar_data_t* pData);
#endif

static void __xuiMenuBarMarkChanged(xui_menubar_data_t* pData)
{
	if ( pData != NULL && pData->iChangeCount < INT_MAX ) pData->iChangeCount++;
}

/* These are weak links within the context's live MenuBar directory. Menu
 * callbacks remain in their original slots, including their owned references. */
static int __xuiMenuBarReleaseSelectBinding(xui_widget pWidget, xui_menubar_data_t* pData, int iIndex)
{
    if ( pWidget == NULL || pData == NULL || iIndex < 0 || iIndex >= pData->iItemCount ) return XUI_OK;
    pData->arrSelectBound[iIndex] = 0;
    return XUI_OK;
}
static int __xuiMenuBarBindSelect(xui_widget pWidget, xui_menubar_data_t* pData, int iIndex,
    xui_menu_select_proc onSelect, void* pUser)
{
    (void)onSelect; (void)pUser;
    if ( pWidget == NULL || pData == NULL || iIndex < 0 || iIndex >= pData->iItemCount ||
         !__xuiMenuBarMenuValid(pWidget, pData->arrItems[iIndex].pMenu) ) return XUI_ERROR_INVALID_ARGUMENT;
    pData->arrSelectBound[iIndex] = 1;
    return XUI_OK;
}
void xuiInternalMenuBarReleaseMenuSelect(xui_context pContext, xui_widget pMenu)
{
    if ( !xuiInternalContextIsValid(pContext) ) return;
    for ( xui_menubar_data_t* pData=pContext->pMenuBarList; pData!=NULL; pData=pData->pNext )
        for ( int i=0; i<pData->iItemCount; ++i )
            if ( pData->arrItems[i].pMenu == pMenu ) pData->arrSelectBound[i]=0;
}
xui_widget xuiInternalMenuBarResolveSelect(xui_context pContext, xui_widget pMenu,
    xui_menu_select_proc* pOnSelect, void** ppUser, const void** ppSlot)
{
	xui_widget pBar;
	xui_menubar_data_t* pData;

	if ( !xuiInternalContextIsValid(pContext) || !xuiMenuIsOpen(pMenu) ) return NULL;
	pBar = xuiMenuGetOwner(pMenu);
	if ( !xuiInternalMenuBarOwnsOpenMenu(pBar, pMenu) ) return NULL;
	pData = __xuiMenuBarGetData(pBar);
	if ( !pData->arrSelectBound[pData->iOpen] || pData->onSelect == NULL ) return NULL;
	*pOnSelect = pData->onSelect;
	*ppUser = pData->pSelectUser;
	*ppSlot = &pData->onSelect;
	return pBar;
}

int xuiInternalMenuBarOwnsOpenMenu(xui_widget pBar, xui_widget pMenu)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pBar);
	return pData != NULL && pMenu != NULL && pData->iOpen >= 0 &&
		pData->iOpen < pData->iItemCount && pData->arrItems[pData->iOpen].pMenu == pMenu;
}

static int __xuiMenuBarAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static int __xuiMenuBarAsciiUpper(int iChar)
{
	return (iChar >= 'a' && iChar <= 'z') ? (iChar - 'a' + 'A') : iChar;
}

static int __xuiMenuBarItemEnabled(const xui_menubar_item_t* pItem)
{
	return (pItem != NULL) && ((pItem->iState & XUI_MENUBAR_ITEM_ENABLED) != 0);
}

static int __xuiMenuBarDescValid(const xui_menubar_desc_t* pDesc)
{
	if ( pDesc == NULL ) return 1;
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) return 0;
	if ( pDesc->bHasMetrics && !__xuiMenuBarMetricsValid(&pDesc->tMetrics) ) return 0;
	if ( pDesc->bHasColors && !__xuiMenuBarColorsValid(&pDesc->tColors) ) return 0;
	return 1;
}

static int __xuiMenuBarMetricValid(float fValue)
{
	return isfinite(fValue) && fValue >= 0.0f && fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiMenuBarMetricsValid(const xui_menubar_metrics_t* pMetrics)
{
	double fMinimumItemWidth;
	double fMaximumWidth;
	double fMaximumHeight;

	if ( pMetrics == NULL ) return 0;
	if ( (pMetrics->iSize != 0) && (pMetrics->iSize < sizeof(*pMetrics)) ) return 0;
	if ( !__xuiMenuBarMetricValid(pMetrics->fHeight) ||
	     !__xuiMenuBarMetricValid(pMetrics->fPaddingX) ||
	     !__xuiMenuBarMetricValid(pMetrics->fPaddingY) ||
	     !__xuiMenuBarMetricValid(pMetrics->fItemPaddingX) ||
	     !__xuiMenuBarMetricValid(pMetrics->fItemGap) ||
	     !__xuiMenuBarMetricValid(pMetrics->fBorderWidth) ||
	     (pMetrics->fHeight <= 0.0f) ||
	     ((double)pMetrics->fPaddingY * 2.0 > (double)XUI_LAYOUT_UNBOUNDED) ||
	     ((double)pMetrics->fBorderWidth * 2.0 > (double)XUI_LAYOUT_UNBOUNDED) ) {
		return 0;
	}
	fMinimumItemWidth = (double)pMetrics->fItemPaddingX * 2.0;
	if ( fMinimumItemWidth < 20.0 ) fMinimumItemWidth = 20.0;
	fMaximumWidth = (double)pMetrics->fPaddingX * 2.0 +
		fMinimumItemWidth * (double)XUI_MENUBAR_ITEM_CAPACITY +
		(double)pMetrics->fItemGap * (double)(XUI_MENUBAR_ITEM_CAPACITY - 1);
	fMaximumHeight = (double)pMetrics->fPaddingY * 2.0 + 1.0;
	if ( fMaximumWidth > (double)XUI_LAYOUT_UNBOUNDED ||
	     fMaximumHeight > (double)XUI_LAYOUT_UNBOUNDED ) return 0;
	return 1;
}

static int __xuiMenuBarColorsValid(const xui_menubar_colors_t* pColors)
{
	if ( pColors == NULL ) return 0;
	return (pColors->iSize == 0) || (pColors->iSize >= sizeof(*pColors));
}

static int __xuiMenuBarMetricsEqual(const xui_menubar_metrics_t* pA,
	const xui_menubar_metrics_t* pB)
{
	return pA->fHeight == pB->fHeight &&
	       pA->fPaddingX == pB->fPaddingX &&
	       pA->fPaddingY == pB->fPaddingY &&
	       pA->fItemPaddingX == pB->fItemPaddingX &&
	       pA->fItemGap == pB->fItemGap &&
	       pA->fBorderWidth == pB->fBorderWidth;
}

static int __xuiMenuBarColorsEqual(const xui_menubar_colors_t* pA,
	const xui_menubar_colors_t* pB)
{
	return pA->iBackgroundColor == pB->iBackgroundColor &&
	       pA->iBorderColor == pB->iBorderColor &&
	       pA->iItemColor == pB->iItemColor &&
	       pA->iHoverColor == pB->iHoverColor &&
	       pA->iActiveColor == pB->iActiveColor &&
	       pA->iTextColor == pB->iTextColor &&
	       pA->iDisabledTextColor == pB->iDisabledTextColor &&
	       pA->iFocusColor == pB->iFocusColor;
}

static void __xuiMenuBarDefaultMetrics(xui_menubar_metrics_t* pMetrics)
{
	memset(pMetrics, 0, sizeof(*pMetrics));
	pMetrics->iSize = sizeof(*pMetrics);
	pMetrics->fHeight = 26.0f;
	pMetrics->fPaddingX = 5.0f;
	pMetrics->fPaddingY = 3.0f;
	pMetrics->fItemPaddingX = 10.0f;
	pMetrics->fItemGap = 1.0f;
	pMetrics->fBorderWidth = 1.0f;
}

static void __xuiMenuBarDefaultColors(xui_menubar_colors_t* pColors)
{
	memset(pColors, 0, sizeof(*pColors));
	pColors->iSize = sizeof(*pColors);
	pColors->iBackgroundColor = XUI_COLOR_RGBA(247, 250, 254, 255);
	pColors->iBorderColor = XUI_COLOR_RGBA(206, 220, 234, 255);
	pColors->iItemColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	pColors->iHoverColor = XUI_COLOR_RGBA(224, 238, 250, 255);
	pColors->iActiveColor = XUI_COLOR_RGBA(47, 128, 214, 255);
	pColors->iTextColor = XUI_COLOR_RGBA(35, 58, 86, 255);
	pColors->iDisabledTextColor = XUI_COLOR_RGBA(142, 152, 166, 210);
	pColors->iFocusColor = XUI_COLOR_RGBA(47, 128, 214, 255);
}

static int __xuiMenuBarTextToDisplay(const char* sText, char* sBuffer, int iBufferSize, int* pMnemonic, int* pMnemonicOffset)
{
	int i;
	int j;
	int iMnemonic;
	int iMnemonicOffset;

	if ( pMnemonic != NULL ) *pMnemonic = 0;
	if ( pMnemonicOffset != NULL ) *pMnemonicOffset = -1;
	if ( (sBuffer != NULL) && (iBufferSize > 0) ) sBuffer[0] = '\0';
	if ( sText == NULL ) return 0;
	iMnemonic = 0;
	iMnemonicOffset = -1;
	j = 0;
	for ( i = 0; sText[i] != '\0'; i++ ) {
		if ( sText[i] == '&' ) {
			if ( sText[i + 1] == '&' ) {
				if ( (sBuffer != NULL) && (j < iBufferSize - 1) ) sBuffer[j] = '&';
				j++;
				i++;
			} else if ( sText[i + 1] != '\0' ) {
				iMnemonic = __xuiMenuBarAsciiUpper((unsigned char)sText[i + 1]);
				iMnemonicOffset = j;
			}
			continue;
		}
		if ( (sBuffer != NULL) && (j < iBufferSize - 1) ) sBuffer[j] = sText[i];
		j++;
	}
	if ( (sBuffer != NULL) && (iBufferSize > 0) ) sBuffer[(j < iBufferSize) ? j : (iBufferSize - 1)] = '\0';
	if ( pMnemonic != NULL ) *pMnemonic = iMnemonic;
	if ( pMnemonicOffset != NULL ) *pMnemonicOffset = iMnemonicOffset;
	return j;
}

static char* __xuiMenuBarCreateDisplayText(const char* sText)
{
	char* sDisplay;
	size_t iSize;

	if ( sText == NULL ) sText = "";
	iSize = strlen(sText) + 1u;
	if ( iSize > (size_t)INT_MAX ) return NULL;
	sDisplay = (char*)xrtMalloc(iSize);
	if ( sDisplay == NULL ) return NULL;
	(void)__xuiMenuBarTextToDisplay(sText, sDisplay, (int)iSize, NULL, NULL);
	return sDisplay;
}

static void __xuiMenuBarFreeItems(xui_menubar_item_t* pItems, char** arrDisplay, int iCount)
{
	int i;

	for ( i = 0; i < iCount; i++ ) {
		if ( pItems[i].sText != NULL ) xrtFree((void*)pItems[i].sText);
		if ( arrDisplay[i] != NULL ) xrtFree(arrDisplay[i]);
		pItems[i].sText = NULL;
		arrDisplay[i] = NULL;
	}
}

static int __xuiMenuBarMenuValid(xui_widget pWidget, xui_widget pMenu)
{
	xui_context pContext;

	if ( pMenu == NULL ) return 1;
	if ( !xuiInternalWidgetIsValid(pWidget) || pMenu == pWidget ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	return xuiInternalContextIsValid(pContext) && xuiInternalMenuIsLive(pContext, pMenu);
}

static void __xuiMenuBarMenuUnavailable(xui_context pContext, xui_widget pMenu)
{
	xui_menubar_data_t* pData;
	int bChanged;
	int bSelectionChanged;
	int bCancelPress;
	int bCloseMode;
	int i;

	if ( !xuiInternalContextIsValid(pContext) || pMenu == NULL ) return;
	for ( pData = pContext->pMenuBarList; pData != NULL; pData = pData->pNext ) {
		bChanged = 0;
		bSelectionChanged = 0;
		bCancelPress = 0;
		bCloseMode = 0;
		for ( i = 0; i < pData->iItemCount; i++ ) {
			if ( pData->arrItems[i].pMenu != pMenu ) continue;
#ifdef _WIN32
			/* A destroyed submenu leaves no ExpandCollapse pattern on this title. */
			if ( pData->iPublishedExpandedTitle == pData->arrAccessibleItemIds[i] )
				pData->iPublishedExpandedTitle = 0;
#endif
			pData->arrItems[i].pMenu = NULL;
			pData->arrItems[i].iState &= ~XUI_MENUBAR_ITEM_ENABLED;
			pData->arrSelectBound[i] = 0;
			if ( pData->iHover == i ) {
				pData->iHover = -1;
				bSelectionChanged = 1;
			}
			if ( pData->iActive == i ) {
				pData->iActive = -1;
				bSelectionChanged = 1;
				bCancelPress = 1;
			}
			if ( pData->iOpen == i ) {
				pData->iOpen = -1;
				bSelectionChanged = 1;
				bCloseMode = 1;
			}
			bChanged = 1;
		}
		if ( !bChanged ) continue;
		if ( bCancelPress && xuiInternalWidgetIsValid(pData->pWidget) ) {
			(void)xuiInternalPointerOwnerCancel(pContext, pData->pWidget,
				&pData->tPointerOwner);
		}
		__xuiMenuBarMarkChanged(pData);
		if ( xuiInternalWidgetIsValid(pData->pWidget) &&
		     !xuiInternalContextDestroyPending(pContext) ) {
			(void)xuiWidgetInvalidate(pData->pWidget,
				XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			xuiInternalAccessibilityQueue(pData->pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
			xuiInternalAccessibilityQueue(pData->pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
			if ( bSelectionChanged ) xuiInternalAccessibilityQueue(pData->pWidget,
				XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
			if ( bCloseMode && pContext->pMenuBarModeOwner == pData->pWidget ) {
				(void)__xuiMenuBarModeExit(pData->pWidget, pData);
			}
		}
	}
}

static int __xuiMenuBarItemValid(xui_widget pWidget, const xui_menubar_item_t* pItem)
{
	if ( pItem == NULL || (pItem->iState & ~XUI_MENUBAR_ITEM_STATE_MASK) != 0u ||
	     pItem->iMnemonic < 0 ) return 0;
	return __xuiMenuBarMenuValid(pWidget, pItem->pMenu);
}

static int __xuiMenuBarSameTitle(const xui_menubar_item_t* pCurrent, const xui_menubar_item_t* pNext)
{
	const char* sCurrent = pCurrent->sText != NULL ? pCurrent->sText : "";
	const char* sNext = pNext->sText != NULL ? pNext->sText : "";
	return strcmp(sCurrent, sNext) == 0 && pCurrent->iValue == pNext->iValue &&
		pCurrent->pMenu == pNext->pMenu && pCurrent->pUser == pNext->pUser;
}

static int __xuiMenuBarItemsEqual(const xui_menubar_data_t* pData,
	const xui_menubar_item_t* pItems, int iCount)
{
	if ( pData->iItemCount != iCount ) return 0;
	for ( int i = 0; i < iCount; i++ ) {
		const xui_menubar_item_t* pCurrent = &pData->arrItems[i];
		const xui_menubar_item_t* pNext = &pItems[i];
		if ( !__xuiMenuBarSameTitle(pCurrent, pNext) || pCurrent->iState != pNext->iState ||
		     pCurrent->iMnemonic != __xuiMenuBarAsciiUpper(pNext->iMnemonic) ) return 0;
	}
	return 1;
}

static int __xuiMenuBarCopyItems(xui_menubar_item_t* pTarget, char** arrDisplay,
	const xui_menubar_item_t* pItems, int iCount)
{
	int i;

	memset(pTarget, 0, sizeof(xui_menubar_item_t) * XUI_MENUBAR_ITEM_CAPACITY);
	memset(arrDisplay, 0, sizeof(char*) * XUI_MENUBAR_ITEM_CAPACITY);
	for ( i = 0; i < iCount; i++ ) {
		pTarget[i] = pItems[i];
		memset(&pTarget[i].tRect, 0, sizeof(pTarget[i].tRect));
		pTarget[i].sText = xrtStrDup(pItems[i].sText);
		if ( pTarget[i].sText == NULL ) goto failed;
		arrDisplay[i] = __xuiMenuBarCreateDisplayText(pItems[i].sText);
		if ( arrDisplay[i] == NULL ) goto failed;
		if ( pTarget[i].iMnemonic != 0 ) pTarget[i].iMnemonic = __xuiMenuBarAsciiUpper(pTarget[i].iMnemonic);
	}
	return XUI_OK;

failed:
	__xuiMenuBarFreeItems(pTarget, arrDisplay, i + 1);
	return XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiMenuBarItemMnemonic(const xui_menubar_item_t* pItem)
{
	int iMnemonic;

	if ( pItem == NULL ) return 0;
	if ( pItem->iMnemonic != 0 ) return __xuiMenuBarAsciiUpper(pItem->iMnemonic);
	(void)__xuiMenuBarTextToDisplay(pItem->sText, NULL, 0, &iMnemonic, NULL);
	return iMnemonic;
}

static xui_vec2_t __xuiMenuBarMeasureText(xui_widget pWidget, xui_font pFont, const char* sText)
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
	     isfinite(tSize.fX) && isfinite(tSize.fY) && (tSize.fX >= 0.0f) && (tSize.fY >= 0.0f) ) {
		return tSize;
	}
	iLength = strlen(sText);
	if ( iLength > (size_t)(XUI_LAYOUT_UNBOUNDED / 7.0f) ) {
		tSize.fX = XUI_LAYOUT_UNBOUNDED * 2.0f;
	} else {
		tSize.fX = (float)iLength * 7.0f;
	}
	tSize.fY = 18.0f;
	return tSize;
}

static int __xuiMenuBarTextExtentValid(xui_vec2_t tSize)
{
	return isfinite(tSize.fX) && isfinite(tSize.fY) &&
	       tSize.fX >= 0.0f && tSize.fY >= 0.0f &&
	       tSize.fX <= XUI_LAYOUT_UNBOUNDED &&
	       tSize.fY <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiMenuBarStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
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

static int __xuiMenuBarStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) &&
	     isfinite(tProperty.tValue.fFloat) && (tProperty.tValue.fFloat >= 0.0f) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static xui_font __xuiMenuBarStyleFont(xui_widget pWidget, xui_font pBaseFont)
{
	xui_style_property_t tProperty;
	xui_font pFont;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, "font.name", &tProperty);
	if ( (iRet == XUI_OK) &&
	     (tProperty.tValue.iType == XUI_STYLE_VALUE_STRING) &&
	     (tProperty.tValue.sText != NULL) &&
	     (tProperty.tValue.sText[0] != '\0') ) {
		pFont = xuiFindFont(xuiWidgetGetContext(pWidget), tProperty.tValue.sText);
		if ( pFont != NULL ) return pFont;
	}
	return (pBaseFont != NULL) ? pBaseFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

static void __xuiMenuBarResolve(xui_widget pWidget, xui_menubar_data_t* pData, xui_menubar_resolved_t* pOut)
{
	xui_menubar_metrics_t tMetrics;

	if ( (pWidget == NULL) || (pData == NULL) || (pOut == NULL) ) return;
	pOut->pFont = __xuiMenuBarStyleFont(pWidget, pData->pFont);
	tMetrics = pData->tMetrics;
	tMetrics.iSize = sizeof(tMetrics);
	pOut->tColors = pData->tColors;
	pOut->tColors.iSize = sizeof(pOut->tColors);
	(void)__xuiMenuBarStyleFloat(pWidget, "menubar.height", &tMetrics.fHeight);
	(void)__xuiMenuBarStyleFloat(pWidget, "menubar.padding.x", &tMetrics.fPaddingX);
	(void)__xuiMenuBarStyleFloat(pWidget, "menubar.padding.y", &tMetrics.fPaddingY);
	(void)__xuiMenuBarStyleFloat(pWidget, "menubar.item.padding.x", &tMetrics.fItemPaddingX);
	(void)__xuiMenuBarStyleFloat(pWidget, "menubar.item.gap", &tMetrics.fItemGap);
	(void)__xuiMenuBarStyleFloat(pWidget, "menubar.border.width", &tMetrics.fBorderWidth);
	(void)__xuiMenuBarStyleColor(pWidget, "menubar.background.color", &pOut->tColors.iBackgroundColor);
	(void)__xuiMenuBarStyleColor(pWidget, "menubar.border.color", &pOut->tColors.iBorderColor);
	(void)__xuiMenuBarStyleColor(pWidget, "menubar.item.color", &pOut->tColors.iItemColor);
	(void)__xuiMenuBarStyleColor(pWidget, "menubar.item.hover_color", &pOut->tColors.iHoverColor);
	(void)__xuiMenuBarStyleColor(pWidget, "menubar.item.active_color", &pOut->tColors.iActiveColor);
	(void)__xuiMenuBarStyleColor(pWidget, "menubar.text.color", &pOut->tColors.iTextColor);
	pOut->iActiveTextColor = XUI_COLOR_WHITE;
	(void)__xuiMenuBarStyleColor(pWidget, "menubar.text.active_color", &pOut->iActiveTextColor);
	(void)__xuiMenuBarStyleColor(pWidget, "menubar.text.disabled_color", &pOut->tColors.iDisabledTextColor);
	(void)__xuiMenuBarStyleColor(pWidget, "menubar.focus.color", &pOut->tColors.iFocusColor);
	if ( tMetrics.fHeight < 18.0f ) tMetrics.fHeight = 18.0f;
	pOut->tMetrics = __xuiMenuBarMetricsValid(&tMetrics) ? tMetrics : pData->tMetrics;
	if ( pOut->tMetrics.fHeight < 18.0f ) pOut->tMetrics.fHeight = 18.0f;
	pOut->tMetrics.iSize = sizeof(pOut->tMetrics);
}

static int __xuiMenuBarLayoutItems(xui_widget pWidget, xui_menubar_data_t* pData, const xui_menubar_resolved_t* pResolved, xui_vec2_t* pMeasured)
{
	xui_context pContext;
	xui_rect_t arrRect[XUI_MENUBAR_ITEM_CAPACITY];
	float arrTextWidth[XUI_MENUBAR_ITEM_CAPACITY];
	xui_rect_t tRect;
	xui_vec2_t tText;
	xui_vec2_t tMeasured;
	double fX;
	double fY;
	double fH;
	double fW;
	double fMeasuredW;
	int i;

	if ( (pWidget == NULL) || (pData == NULL) || (pResolved == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiMenuBarMetricsValid(&pResolved->tMetrics) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return XUI_ERROR_INVALID_ARGUMENT;
	tRect = xuiWidgetGetRect(pWidget);
	if ( pData->bLayoutValid && !pData->bLayoutDirty &&
	     pData->pLayoutFont == pResolved->pFont &&
	     pData->iLayoutDpiGeneration == pContext->iDpiGeneration &&
	     pData->fLayoutHeight == tRect.fH &&
	     pData->tLayoutMetrics.fHeight == pResolved->tMetrics.fHeight &&
	     pData->tLayoutMetrics.fPaddingX == pResolved->tMetrics.fPaddingX &&
	     pData->tLayoutMetrics.fPaddingY == pResolved->tMetrics.fPaddingY &&
	     pData->tLayoutMetrics.fItemPaddingX == pResolved->tMetrics.fItemPaddingX &&
	     pData->tLayoutMetrics.fItemGap == pResolved->tMetrics.fItemGap ) {
		if ( pMeasured != NULL ) *pMeasured = pData->tMeasured;
		return XUI_OK;
	}
	memset(arrRect, 0, sizeof(arrRect));
	memset(arrTextWidth, 0, sizeof(arrTextWidth));
	fX = (double)pResolved->tMetrics.fPaddingX;
	fY = (double)pResolved->tMetrics.fPaddingY;
	fH = (double)pResolved->tMetrics.fHeight - (double)pResolved->tMetrics.fPaddingY * 2.0;
	if ( tRect.fH > 0.0f ) {
		fH = (double)tRect.fH - (double)pResolved->tMetrics.fPaddingY * 2.0;
	}
	if ( fH < 1.0 ) fH = 1.0;
	if ( fX > (double)XUI_LAYOUT_UNBOUNDED ||
	     fY > (double)XUI_LAYOUT_UNBOUNDED ||
	     fH > (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		tText = __xuiMenuBarMeasureText(pWidget, pResolved->pFont, pData->arrDisplayText[i]);
		if ( !__xuiMenuBarTextExtentValid(tText) ) return XUI_ERROR_INVALID_ARGUMENT;
		arrTextWidth[i] = tText.fX;
		fW = (double)tText.fX + (double)pResolved->tMetrics.fItemPaddingX * 2.0;
		if ( fW < 20.0 ) fW = 20.0;
		if ( fW > (double)XUI_LAYOUT_UNBOUNDED ||
		     fX + fW > (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
		arrRect[i] = xuiInternalRectFromFloatNearest((float)fX, (float)fY,
			(float)fW, (float)fH);
		fX += fW + (double)pResolved->tMetrics.fItemGap;
		if ( fX > (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	fMeasuredW = fX + (double)pResolved->tMetrics.fPaddingX;
	if ( pData->iItemCount > 0 ) fMeasuredW -= (double)pResolved->tMetrics.fItemGap;
	if ( fMeasuredW < (double)pResolved->tMetrics.fPaddingX * 2.0 ) {
		fMeasuredW = (double)pResolved->tMetrics.fPaddingX * 2.0;
	}
	if ( fMeasuredW > (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	tMeasured.fX = xuiInternalSnapSize((float)fMeasuredW);
	tMeasured.fY = xuiInternalSnapSize(pResolved->tMetrics.fHeight);
	memcpy(pData->arrTextWidth, arrTextWidth, sizeof(arrTextWidth));
	for ( i = 0; i < pData->iItemCount; i++ ) pData->arrItems[i].tRect = arrRect[i];
	pData->pLayoutFont = pResolved->pFont;
	pData->tLayoutMetrics = pResolved->tMetrics;
	pData->fLayoutHeight = tRect.fH;
	pData->iLayoutDpiGeneration = pContext->iDpiGeneration;
	pData->tMeasured = tMeasured;
	pData->bLayoutDirty = 0;
	pData->bLayoutValid = 1;
	if ( pMeasured != NULL ) *pMeasured = tMeasured;
	return XUI_OK;
}

static int __xuiMenuBarIndexAt(xui_menubar_data_t* pData, float fX, float fY)
{
	xui_rect_t tRect;
	int i;

	if ( pData == NULL ) return -1;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		tRect = pData->arrItems[i].tRect;
		if ( (fX >= tRect.fX) && (fY >= tRect.fY) &&
		     (fX < tRect.fX + tRect.fW) && (fY < tRect.fY + tRect.fH) ) {
			return i;
		}
	}
	return -1;
}

static int __xuiMenuBarNextEnabled(xui_menubar_data_t* pData, int iCurrent, int iStep)
{
	int i;
	int iIndex;

	if ( (pData == NULL) || (pData->iItemCount <= 0) || (iStep == 0) ) return -1;
	iIndex = iCurrent;
	for ( i = 0; i < pData->iItemCount; i++ ) {
		iIndex += iStep;
		if ( iIndex < 0 ) iIndex = pData->iItemCount - 1;
		else if ( iIndex >= pData->iItemCount ) iIndex = 0;
		if ( __xuiMenuBarItemEnabled(&pData->arrItems[iIndex]) ) return iIndex;
	}
	return -1;
}

static int __xuiMenuBarMnemonicIndex(xui_menubar_data_t* pData, int iKey)
{
	int i;
	int iMnemonic;

	if ( pData == NULL ) return -1;
	iKey = __xuiMenuBarAsciiUpper(iKey);
	for ( i = 0; i < pData->iItemCount; i++ ) {
		iMnemonic = __xuiMenuBarItemMnemonic(&pData->arrItems[i]);
		if ( __xuiMenuBarItemEnabled(&pData->arrItems[i]) && (iMnemonic != 0) && (iMnemonic == iKey) ) {
			return i;
		}
	}
	return -1;
}

static int __xuiMenuBarMenuNextEnabled(xui_widget pMenu, int iCurrent, int iStep)
{
	const xui_menu_item_t* pItem;
	int iCount;
	int i;
	int iIndex;

	if ( (pMenu == NULL) || (iStep == 0) ) return -1;
	iCount = xuiMenuGetItemCount(pMenu);
	if ( iCount <= 0 ) return -1;
	iIndex = iCurrent;
	for ( i = 0; i < iCount; i++ ) {
		iIndex += iStep;
		if ( iIndex < 0 ) iIndex = iCount - 1;
		else if ( iIndex >= iCount ) iIndex = 0;
		pItem = xuiMenuGetItem(pMenu, iIndex);
		if ( (pItem != NULL) &&
		     (pItem->iType != XUI_MENU_ITEM_SEPARATOR) &&
		     ((pItem->iState & XUI_MENU_ITEM_ENABLED) != 0u) ) {
			return iIndex;
		}
	}
	return -1;
}

static int __xuiMenuBarSyncOpen(xui_widget pWidget, xui_menubar_data_t* pData)
{
	xui_context pContext;
	xui_widget pMenu;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( (pData->iOpen < 0) || (pData->iOpen >= pData->iItemCount) ) return XUI_OK;
	pMenu = pData->arrItems[pData->iOpen].pMenu;
	if ( !__xuiMenuBarMenuValid(pWidget, pMenu) || !xuiMenuIsOpen(pMenu) ||
	     xuiMenuGetOwner(pMenu) != pWidget ) {
		iRet = __xuiMenuBarReleaseSelectBinding(pWidget, pData, pData->iOpen);
		if ( iRet != XUI_OK ) return iRet;
		pData->iOpen = -1;
		pData->iActive = -1;
		__xuiMenuBarMarkChanged(pData);
#ifdef _WIN32
		xuiInternalOperationEnter(pContext);
#endif
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet == XUI_OK ) {
			xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
			xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
			if ( pContext->pMenuBarModeOwner == pWidget ) iRet = __xuiMenuBarModeExit(pWidget, pData);
		}
#ifdef _WIN32
		if ( __xuiMenuBarGetData(pWidget) == pData && pData->iOpen < 0 )
			__xuiMenuBarPublishExpandedTitle(pWidget, pData);
		xuiInternalOperationLeave(pContext);
#endif
		return iRet;
	}
	return XUI_OK;
}

int xuiInternalMenuBarMenuClosed(xui_widget pBar, xui_widget pMenu)
{
	if ( !xuiInternalMenuBarOwnsOpenMenu(pBar, pMenu) ) return XUI_OK;
	return __xuiMenuBarSyncOpen(pBar, __xuiMenuBarGetData(pBar));
}

static xui_rect_t __xuiMenuBarItemAnchorRect(xui_widget pWidget,
	const xui_menubar_data_t* pData, int iIndex)
{
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	xui_rect_t tItem = pData->arrItems[iIndex].tRect;

	return (xui_rect_t){
		tWorld.fX + tItem.fX,
		tWorld.fY + tItem.fY + tItem.fH,
		0.0f,
		0.0f
	};
}

static int __xuiMenuBarSyncOpenPlacement(xui_widget pWidget, xui_menubar_data_t* pData)
{
	xui_menubar_resolved_t tResolved;
	xui_widget pMenu;
	xui_widget pPopup;
	int iRet;

	if ( pWidget == NULL || pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iOpen < 0 || pData->iOpen >= pData->iItemCount ) return XUI_OK;
	pMenu = pData->arrItems[pData->iOpen].pMenu;
	if ( !__xuiMenuBarMenuValid(pWidget, pMenu) || !xuiMenuIsOpen(pMenu) ) return XUI_OK;
	__xuiMenuBarResolve(pWidget, pData, &tResolved);
	iRet = __xuiMenuBarLayoutItems(pWidget, pData, &tResolved, NULL);
	if ( iRet != XUI_OK ) return iRet;
	pPopup = xuiMenuGetPopupWidget(pMenu);
	if ( pPopup == NULL ) return XUI_OK;
	return xuiPopupSetAnchorRect(pPopup,
		__xuiMenuBarItemAnchorRect(pWidget, pData, pData->iOpen));
}

static int __xuiMenuBarLayoutComplete(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	xui_menubar_data_t* pData;

	(void)tContentRect;
	(void)pUser;
	pData = __xuiMenuBarGetData(pWidget);
	return (pData != NULL) ? __xuiMenuBarSyncOpenPlacement(pWidget, pData) : XUI_OK;
}

static int __xuiMenuBarInvalidateItem(xui_widget pWidget, xui_menubar_data_t* pData, int iIndex)
{
	xui_rect_t tRect;
	xui_rect_t tWidget;
	int64_t iContentW;
	int64_t iContentH;
	int64_t iLeft;
	int64_t iTop;
	int64_t iRight;
	int64_t iBottom;

	if ( (pWidget == NULL) || (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) {
		return XUI_OK;
	}
	tRect = pData->arrItems[iIndex].tRect;
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	tWidget = xuiWidgetGetRect(pWidget);
	iContentW = tWidget.fW > pData->tMeasured.fX ? tWidget.fW : pData->tMeasured.fX;
	iContentH = tWidget.fH > pData->tMeasured.fY ? tWidget.fH : pData->tMeasured.fY;
	if ( iContentW < 0 ) iContentW = 0;
	if ( iContentH < 0 ) iContentH = 0;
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
	return xuiWidgetInvalidateRect(pWidget, tRect, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiMenuBarSetHover(xui_widget pWidget, xui_menubar_data_t* pData, int iIndex)
{
	int iOldHover;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (iIndex < 0) || (iIndex >= pData->iItemCount) || !__xuiMenuBarItemEnabled(&pData->arrItems[iIndex]) ) {
		iIndex = -1;
	}
	if ( pData->iHover == iIndex ) return XUI_OK;
	iOldHover = pData->iHover;
	pData->iHover = iIndex;
	iRet = __xuiMenuBarInvalidateItem(pWidget, pData, iOldHover);
	if ( iRet == XUI_OK ) {
		iRet = __xuiMenuBarInvalidateItem(pWidget, pData, iIndex);
	}
	if ( iRet != XUI_OK ) {
		pData->iHover = iOldHover;
		(void)__xuiMenuBarInvalidateItem(pWidget, pData, iOldHover);
		(void)__xuiMenuBarInvalidateItem(pWidget, pData, iIndex);
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	if ( xuiGetFocusWidget(pWidget->pContext) == pWidget )
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	return iRet;
}

static int __xuiMenuBarModeEnter(xui_widget pWidget, xui_menubar_data_t* pData)
{
	xui_menubar_data_t* pOldData;
	xui_context pContext;
	xui_widget pOldOwner;
	xui_widget pInheritedRestore;
	xui_widget pFocus;
	int iRet;

	if ( pWidget == NULL || pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return XUI_ERROR_INVALID_ARGUMENT;
	xuiInternalOperationEnter(pContext);
	pOldOwner = pContext->pMenuBarModeOwner;
	pInheritedRestore = NULL;
	if ( pOldOwner != NULL && pOldOwner != pWidget ) {
		pOldData = __xuiMenuBarGetData(pOldOwner);
		if ( pOldData != NULL ) {
			pInheritedRestore = pContext->pMenuBarFocusRestore;
			if ( pOldData->iOpen >= 0 || pOldData->iActive >= 0 ||
			     pOldData->tPointerOwner.bActive ) {
				iRet = __xuiMenuBarCloseOpen(pOldOwner, pOldData);
				if ( iRet != XUI_OK ) goto done;
			}
			if ( __xuiMenuBarGetData(pOldOwner) == pOldData ) {
				iRet = __xuiMenuBarModeExit(pOldOwner, pOldData);
				if ( iRet != XUI_OK ) goto done;
			}
		} else {
			pContext->pMenuBarModeOwner = NULL;
			pContext->pMenuBarFocusRestore = NULL;
		}
	}
	if ( xuiInternalContextDestroyPending(pContext) || __xuiMenuBarGetData(pWidget) != pData ) {
		iRet = XUI_OK;
		goto done;
	}
	if ( pInheritedRestore != NULL &&
	     (!xuiWidgetIsAttachedToContext(pInheritedRestore) ||
	      xuiWidgetGetContext(pInheritedRestore) != pContext) ) {
		pInheritedRestore = NULL;
	}
	pFocus = xuiGetFocusWidget(pContext);
	if ( pContext->pMenuBarModeOwner != pWidget ) {
		pContext->pMenuBarModeOwner = pWidget;
		pContext->pMenuBarFocusRestore = (pInheritedRestore != NULL) ?
			pInheritedRestore : ((pFocus != pWidget) ? pFocus : NULL);
	}
	iRet = xuiSetFocusWidget(pContext, pWidget);
	if ( iRet != XUI_OK ) {
		if ( pContext->pMenuBarModeOwner == pWidget ) {
			pContext->pMenuBarModeOwner = NULL;
			pContext->pMenuBarFocusRestore = NULL;
		}
	}
#ifdef _WIN32
	xuiInternalNativeAccessibilitySyncMenuMode(pContext);
#endif
done:
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static void __xuiMenuBarModeAbandon(xui_widget pWidget)
{
	xui_context pContext;

	if ( pWidget == NULL ) return;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) || pContext->pMenuBarModeOwner != pWidget ) return;
	pContext->pMenuBarModeOwner = NULL;
	pContext->pMenuBarFocusRestore = NULL;
#ifdef _WIN32
	xuiInternalNativeAccessibilitySyncMenuMode(pContext);
#endif
}

static int __xuiMenuBarModeExit(xui_widget pWidget, xui_menubar_data_t* pData)
{
	xui_context pContext;
	xui_widget pRestore;
	int iFirstRet;
	int iRet;

	if ( pWidget == NULL || pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iOpen >= 0 ) return XUI_OK;
	xuiInternalOperationEnter(pContext);
	iFirstRet = __xuiMenuBarSetHover(pWidget, pData, -1);
	if ( pContext->pMenuBarModeOwner != pWidget || xuiInternalContextDestroyPending(pContext) ) {
		xuiInternalOperationLeave(pContext);
		return iFirstRet;
	}
	pRestore = pContext->pMenuBarFocusRestore;
	pContext->pMenuBarModeOwner = NULL;
	pContext->pMenuBarFocusRestore = NULL;
	iRet = XUI_OK;
	if ( xuiGetFocusWidget(pContext) == pWidget ) {
		iRet = xuiSetFocusWidget(pContext, pRestore);
		if ( iRet != XUI_OK && pRestore != NULL && !xuiInternalContextDestroyPending(pContext) )
			iRet = xuiSetFocusWidget(pContext, NULL);
	}
#ifdef _WIN32
	xuiInternalNativeAccessibilitySyncMenuMode(pContext);
#endif
	xuiInternalOperationLeave(pContext);
	return (iFirstRet != XUI_OK) ? iFirstRet : iRet;
}

static int __xuiMenuBarCloseOpen(xui_widget pWidget, xui_menubar_data_t* pData)
{
	xui_context pContext;
	xui_widget pMenu = NULL;
	int iCloseRet;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iOpen < 0 && pData->iActive < 0 &&
	     !pData->tPointerOwner.bActive ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	iRet = xuiInternalPointerOwnerCancel(pContext, pWidget, &pData->tPointerOwner);
	if ( iRet != XUI_OK ) return iRet;
	if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_OK;
	if ( (pData->iOpen >= 0) && (pData->iOpen < pData->iItemCount) ) {
		pMenu = pData->arrItems[pData->iOpen].pMenu;
		iRet = __xuiMenuBarReleaseSelectBinding(pWidget, pData, pData->iOpen);
		if ( iRet != XUI_OK ) return iRet;
	}
	pData->iOpen = -1;
	pData->iActive = -1;
	__xuiMenuBarMarkChanged(pData);
#ifdef _WIN32
	xuiInternalOperationEnter(pContext);
#endif
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	}
	if ( __xuiMenuBarMenuValid(pWidget, pMenu) && xuiMenuIsOpen(pMenu) &&
	     xuiMenuGetOwner(pMenu) == pWidget ) {
		iCloseRet = xuiMenuClose(pMenu);
		if ( iRet == XUI_OK ) iRet = iCloseRet;
	}
#ifdef _WIN32
	if ( __xuiMenuBarGetData(pWidget) == pData && pData->iOpen < 0 )
		__xuiMenuBarPublishExpandedTitle(pWidget, pData);
	xuiInternalOperationLeave(pContext);
#endif
	return iRet;
}

static int __xuiMenuBarOpenItemInternal(xui_widget pWidget, xui_menubar_data_t* pData, int iIndex)
{
	xui_menubar_resolved_t tResolved;
	xui_rect_t tAnchor;
	xui_context pContext;
	xui_widget pMenu;
	xui_menu_select_proc onSelect;
	int iValue;
	int iOldHover;
	int iOldActive;
	int iOldOpen;
	int iOldChangeCount;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ||
	     !__xuiMenuBarItemEnabled(&pData->arrItems[iIndex]) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	iRet = __xuiMenuBarSyncOpen(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( __xuiMenuBarGetData(pWidget) != pData || xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
	if ( iIndex >= pData->iItemCount || !__xuiMenuBarItemEnabled(&pData->arrItems[iIndex]) ) return XUI_OK;
	pMenu = pData->arrItems[iIndex].pMenu;
	if ( !__xuiMenuBarMenuValid(pWidget, pMenu) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iOpen == iIndex && pMenu != NULL && xuiMenuIsOpen(pMenu) ) return XUI_OK;
	__xuiMenuBarResolve(pWidget, pData, &tResolved);
	iRet = __xuiMenuBarLayoutItems(pWidget, pData, &tResolved, NULL);
	if ( iRet != XUI_OK ) return iRet;
	if ( pData->tPointerOwner.bActive ||
	     (pData->iOpen >= 0 && pData->iOpen < pData->iItemCount && pData->iOpen != iIndex) ) {
		iRet = __xuiMenuBarCloseOpen(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiMenuBarGetData(pWidget) != pData || xuiInternalContextDestroyPending(pContext) ||
		     pData->iOpen >= 0 || iIndex >= pData->iItemCount ||
		     pData->arrItems[iIndex].pMenu != pMenu ||
		     !__xuiMenuBarItemEnabled(&pData->arrItems[iIndex]) ) return XUI_OK;
	}
	if ( pMenu != NULL && pContext->pMenuBarModeOwner != pWidget ) {
		iRet = __xuiMenuBarModeEnter(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiMenuBarGetData(pWidget) != pData || xuiInternalContextDestroyPending(pContext) ||
		     pData->iOpen >= 0 || iIndex >= pData->iItemCount ||
		     pData->arrItems[iIndex].pMenu != pMenu ||
		     !__xuiMenuBarItemEnabled(&pData->arrItems[iIndex]) ) return XUI_OK;
	}
	iOldHover = pData->iHover;
	iOldActive = pData->iActive;
	iOldOpen = pData->iOpen;
	iOldChangeCount = pData->iChangeCount;
	pData->iHover = iIndex;
	pData->iActive = (pMenu != NULL) ? iIndex : -1;
	pData->iOpen = (pMenu != NULL) ? iIndex : -1;
	__xuiMenuBarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iHover = iOldHover;
		pData->iActive = iOldActive;
		pData->iOpen = iOldOpen;
		pData->iChangeCount = iOldChangeCount;
		return iRet;
	}
	if ( pMenu != NULL ) {
		if ( pData->onSelect != NULL ) {
			iRet = __xuiMenuBarBindSelect(pWidget, pData, iIndex, pData->onSelect, pData->pSelectUser);
			if ( iRet != XUI_OK ) goto open_failed;
		} else {
			iRet = __xuiMenuBarReleaseSelectBinding(pWidget, pData, iIndex);
			if ( iRet != XUI_OK ) goto open_failed;
		}
		tAnchor = __xuiMenuBarItemAnchorRect(pWidget, pData, iIndex);
		iRet = xuiMenuOpenAt(pMenu, pWidget, tAnchor.fX, tAnchor.fY);
		if ( iRet != XUI_OK ) goto open_failed;
		if ( __xuiMenuBarGetData(pWidget) != pData || xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
		if ( pData->iOpen != iIndex || pData->arrItems[iIndex].pMenu != pMenu ) return XUI_OK;
		if ( !xuiMenuIsOpen(pMenu) ) return __xuiMenuBarSyncOpen(pWidget, pData);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
#ifdef _WIN32
		__xuiMenuBarPublishExpandedTitle(pWidget, pData);
#endif
		return XUI_OK;
	} else {
		xui_callback_snapshot_t tSnapshot = {0};
		void* pUser = pData->pSelectUser;
		onSelect = pData->onSelect;
		iValue = pData->arrItems[iIndex].iValue;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		if ( onSelect != NULL ) {
			iRet = xuiInternalCallbackSnapshotBeginReported(pWidget, &pData->onSelect, &pUser, &tSnapshot);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( !xuiInternalWidgetIsValid(pWidget) || xuiInternalContextDestroyPending(pContext) ) {
			return xuiInternalCallbackSnapshotEnd(&tSnapshot, XUI_OK);
		}
		if ( pContext->pMenuBarModeOwner == pWidget ) iRet = __xuiMenuBarModeExit(pWidget, pData);
		if ( iRet == XUI_OK && onSelect != NULL && xuiInternalWidgetIsValid(pWidget) &&
		     !xuiInternalContextDestroyPending(pContext) ) onSelect(pWidget, iIndex, iValue, pUser);
		return xuiInternalCallbackSnapshotEnd(&tSnapshot, iRet);
	}

open_failed:
	if ( xuiInternalMenuIsLive(pContext, pMenu) && xuiMenuIsOpen(pMenu) ) (void)xuiMenuClose(pMenu);
	if ( __xuiMenuBarGetData(pWidget) == pData ) {
		(void)__xuiMenuBarReleaseSelectBinding(pWidget, pData, iIndex);
		pData->iHover = iOldHover;
		pData->iActive = iOldActive;
		pData->iOpen = iOldOpen;
		pData->iChangeCount = iOldChangeCount;
		(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		(void)__xuiMenuBarModeExit(pWidget, pData);
	}
	return iRet;
}

static int __xuiMenuBarTrackItem(xui_widget pWidget, xui_menubar_data_t* pData,
	int iIndex)
{
	int iRet;

	if ( pWidget == NULL || pData == NULL || iIndex < 0 ||
	     iIndex >= pData->iItemCount ||
	     !__xuiMenuBarItemEnabled(&pData->arrItems[iIndex]) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->arrItems[iIndex].pMenu != NULL ) {
		return __xuiMenuBarOpenItemInternal(pWidget, pData, iIndex);
	}
	if ( pData->iOpen >= 0 || pData->iActive >= 0 ) {
		iRet = __xuiMenuBarCloseOpen(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_OK;
	}
	return __xuiMenuBarSetHover(pWidget, pData, iIndex);
}

static int __xuiMenuBarToggleMode(xui_widget pWidget, xui_menubar_data_t* pData, bool bRepeat)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	int iRet;

	if ( !xuiInternalInputFocusAllowed(pContext, pWidget) ) return XUI_OK;
	if ( pContext->pMenuBarModeOwner == pWidget ) {
		if ( bRepeat ) return XUI_EVENT_DISPATCH_STOP;
		if ( pData->iOpen >= 0 || pData->tPointerOwner.bActive ) {
			iRet = __xuiMenuBarCloseOpen(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
		}
		iRet = __xuiMenuBarModeExit(pWidget, pData);
	} else {
		if ( __xuiMenuBarNextEnabled(pData, -1, 1) < 0 ) return XUI_OK;
		if ( bRepeat ) return XUI_EVENT_DISPATCH_STOP;
		iRet = __xuiMenuBarModeEnter(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
		int iIndex = (pData->iHover >= 0) ? pData->iHover : __xuiMenuBarNextEnabled(pData, -1, 1);
		iRet = __xuiMenuBarSetHover(pWidget, pData, iIndex);
	}
	if ( iRet != XUI_OK ) return iRet;
	return XUI_EVENT_DISPATCH_STOP;
}

static bool __xuiMenuBarCanUseHotkey(xui_widget pWidget)
{
	return xuiWidgetIsAttachedToContext(pWidget) && xuiWidgetGetEffectiveVisible(pWidget) &&
		xuiWidgetGetEffectiveEnabled(pWidget);
}

#ifdef _WIN32
int xuiInternalMenuBarWin32BareAlt(xui_context pContext)
{
	xui_menubar_data_t* pBar = __xuiMenuBarGetData(pContext->pMenuBarModeOwner);
	if ( pBar == NULL || !xuiInternalInputFocusAllowed(pContext, pBar->pWidget) ) {
		pBar = NULL;
		/* The list is newest-first; prefer the first created eligible bar. */
		for ( xui_menubar_data_t* pScan = pContext->pMenuBarList; pScan != NULL; pScan = pScan->pNext ) {
			if ( xuiInternalInputFocusAllowed(pContext, pScan->pWidget) &&
			     __xuiMenuBarNextEnabled(pScan, -1, 1) >= 0 ) pBar = pScan;
		}
	}
	if ( pBar == NULL ) return XUI_OK;
	int iRet = __xuiMenuBarToggleMode(pBar->pWidget, pBar, false);
	return (iRet == XUI_EVENT_DISPATCH_STOP) ? XUI_OK : iRet;
}
#endif

static int __xuiMenuBarHotkeyEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_menubar_data_t* pData;
	xui_context pContext;
	int iIndex;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !__xuiMenuBarCanUseHotkey(pWidget) ) return XUI_OK;
	if ( pEvent->iKey == XUI_KEY_F10 && pEvent->iModifiers == 0u ) {
		return __xuiMenuBarToggleMode(pWidget, pData, (pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) != 0u);
	}
	if ( xuiGetFocusWidget(pContext) == pWidget ) {
		return XUI_OK;
	}
	iIndex = __xuiMenuBarMnemonicIndex(pData, pEvent->iKey);
	if ( iIndex >= 0 ) {
		iRet = __xuiMenuBarModeEnter(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
		iRet = __xuiMenuBarOpenItemInternal(pWidget, pData, iIndex);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	return XUI_OK;
}

static int __xuiMenuBarRegisterMnemonics(xui_widget pWidget, xui_menubar_data_t* pData)
{
	xui_context pContext;
	int i;
	int iMnemonic;
	int iRet;
	int j;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	for ( i = 0; i < pData->iItemCount; i++ ) {
		iMnemonic = __xuiMenuBarItemMnemonic(&pData->arrItems[i]);
		for ( j = 0; j < i; j++ ) {
			if ( __xuiMenuBarItemMnemonic(&pData->arrItems[j]) == iMnemonic ) break;
		}
		if ( iMnemonic != 0 && j == i ) {
			iRet = xuiHotKeyRegister(pContext, pWidget, iMnemonic, XUI_MOD_ALT, __xuiMenuBarHotkeyEvent, NULL);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiMenuBarResetMnemonics(xui_widget pWidget, xui_menubar_data_t* pData)
{
	xui_context pContext;
	int i;
	int iMnemonic;
	int iRet;
	int j;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	for ( i = 0; i < pData->iItemCount; i++ ) {
		iMnemonic = __xuiMenuBarItemMnemonic(&pData->arrItems[i]);
		for ( j = 0; j < i; j++ ) {
			if ( __xuiMenuBarItemMnemonic(&pData->arrItems[j]) == iMnemonic ) break;
		}
		if ( iMnemonic != 0 && j == i ) {
			iRet = xuiHotKeyUnregister(pContext, pWidget, iMnemonic, XUI_MOD_ALT);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiMenuBarDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( __xuiMenuBarAlpha(iColor) == 0 ) return XUI_OK;
	return (pProxy->drawRectFill != NULL) ? pProxy->drawRectFill(pProxy, pDraw, tRect, iColor) : XUI_OK;
}

static int __xuiMenuBarDrawRectStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (fWidth <= 0.0f) || (__xuiMenuBarAlpha(iColor) == 0) ) return XUI_OK;
	return (pProxy->drawRectStroke != NULL) ? pProxy->drawRectStroke(pProxy, pDraw, tRect, fWidth, iColor) : XUI_OK;
}

static int __xuiMenuBarCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_menubar_data_t* pData;
	xui_menubar_resolved_t tResolved;
	xui_proxy pProxy;
	xui_rect_t tRect;
	xui_rect_t tItem;
	xui_rect_t tText;
	xui_rect_t tFocus;
	uint32_t iBack;
	uint32_t iText;
	int i;
	int iRet;
	int bHot;

	(void)iStateId;
	(void)pUser;
	pData = __xuiMenuBarGetData(pWidget);
	if ( (pData == NULL) || (pDraw == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiMenuBarSyncOpen(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	__xuiMenuBarResolve(pWidget, pData, &tResolved);
	iRet = __xuiMenuBarLayoutItems(pWidget, pData, &tResolved, NULL);
	if ( iRet != XUI_OK ) return iRet;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	tRect = xuiWidgetGetRect(pWidget);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	iRet = __xuiMenuBarDrawRectFill(pProxy, pDraw, tRect, tResolved.tColors.iBackgroundColor);
	if ( iRet != XUI_OK ) return iRet;
	if ( tResolved.tMetrics.fBorderWidth > 0.0f ) {
		iRet = __xuiMenuBarDrawRectStroke(pProxy, pDraw, tRect, tResolved.tMetrics.fBorderWidth, tResolved.tColors.iBorderColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 0; i < pData->iItemCount; i++ ) {
		tItem = pData->arrItems[i].tRect;
		bHot = (i == pData->iHover) || (i == pData->iOpen) || (i == pData->iActive);
		iBack = tResolved.tColors.iItemColor;
		iText = tResolved.tColors.iTextColor;
		if ( !__xuiMenuBarItemEnabled(&pData->arrItems[i]) ) {
			iBack = XUI_COLOR_RGBA(0, 0, 0, 0);
			iText = tResolved.tColors.iDisabledTextColor;
		} else if ( i == pData->iOpen || i == pData->iActive ) {
			iBack = tResolved.tColors.iActiveColor;
			iText = tResolved.iActiveTextColor;
		} else if ( bHot ) {
			iBack = tResolved.tColors.iHoverColor;
		}
		iRet = __xuiMenuBarDrawRectFill(pProxy, pDraw, tItem, iBack);
		if ( iRet != XUI_OK ) return iRet;
		if ( (xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget) && (pData->iOpen < 0) &&
		     (i == pData->iHover) && __xuiMenuBarItemEnabled(&pData->arrItems[i]) ) {
			tFocus = tItem;
			tFocus.fX += 4.0f;
			tFocus.fY = tItem.fY + tItem.fH - 3.0f;
			tFocus.fW -= 8.0f;
			tFocus.fH = 2.0f;
			if ( tFocus.fW > 0.0f ) {
				iRet = __xuiMenuBarDrawRectFill(pProxy, pDraw, tFocus, tResolved.tColors.iFocusColor);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		tText = xuiInternalRectFromFloatNearest(tItem.fX + tResolved.tMetrics.fItemPaddingX,
			tItem.fY, tItem.fW - tResolved.tMetrics.fItemPaddingX * 2.0f, tItem.fH);
		if ( (tResolved.pFont != NULL) && (pProxy->drawText != NULL) && (tText.fW > 0.0f) ) {
			iRet = pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=tResolved.pFont, .sText=pData->arrDisplayText[i], .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, iText, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiMenuBarContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_menubar_data_t* pData;
	xui_menubar_resolved_t tResolved;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pSize == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiMenuBarResolve(pWidget, pData, &tResolved);
	iRet = __xuiMenuBarLayoutItems(pWidget, pData, &tResolved, pSize);
	if ( iRet != XUI_OK ) return iRet;
	if ( (tConstraint.fX >= 0.0f) &&
	     (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) &&
	     (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static int __xuiMenuBarUpdate(xui_widget pWidget, float fDelta, void* pUser)
{
	xui_menubar_data_t* pData;
	xui_context pContext;
	int iRet;

	(void)pUser;
	if ( !isfinite(fDelta) || fDelta < 0.0f ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiWidgetGetEffectiveVisible(pWidget) || !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		if ( pData->iOpen >= 0 || pData->iActive >= 0 || pData->tPointerOwner.bActive ) {
			iRet = __xuiMenuBarCloseOpen(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_OK;
		}
		return (pContext->pMenuBarModeOwner == pWidget) ?
			__xuiMenuBarModeExit(pWidget, pData) : XUI_OK;
	}
	return __xuiMenuBarSyncOpen(pWidget, pData);
}

static int __xuiMenuBarEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_menubar_data_t* pData;
	xui_menubar_resolved_t tResolved;
	xui_rect_t tWorld;
	xui_context pContext;
	xui_widget pMenu;
	const xui_menu_item_t* pMenuItem;
	float fLocalX;
	float fLocalY;
	int iHit;
	int iIndex;
	int iNext;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE ) return XUI_OK;
	pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	iRet = __xuiMenuBarSyncOpen(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( __xuiMenuBarGetData(pWidget) != pData || xuiInternalContextDestroyPending(pContext) ) return XUI_EVENT_DISPATCH_STOP;
	__xuiMenuBarResolve(pWidget, pData, &tResolved);
	iRet = __xuiMenuBarLayoutItems(pWidget, pData, &tResolved, NULL);
	if ( iRet != XUI_OK ) return iRet;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	fLocalX = pEvent->fX - tWorld.fX;
	fLocalY = pEvent->fY - tWorld.fY;
	iHit = __xuiMenuBarIndexAt(pData, fLocalX, fLocalY);
	iIndex = (iHit >= 0 && __xuiMenuBarItemEnabled(&pData->arrItems[iHit])) ? iHit : -1;
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_MOVE:
		if ( pData->tPointerOwner.bActive &&
		     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
			return XUI_OK;
		}
		/* Non-actionable hits leave the menu-mode selection unchanged. */
		if ( iIndex < 0 && !pData->tPointerOwner.bActive &&
		     pContext->pMenuBarModeOwner == pWidget ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		iRet = __xuiMenuBarSetHover(pWidget, pData, iIndex);
		if ( iRet != XUI_OK ) return iRet;
		if ( pData->tPointerOwner.bActive ) return XUI_EVENT_DISPATCH_STOP;
		if ( iIndex >= 0 &&
		     (pData->iOpen >= 0 || pContext->pMenuBarModeOwner == pWidget) &&
		     iIndex != pData->iOpen ) {
			iRet = __xuiMenuBarTrackItem(pWidget, pData, iIndex);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		return (pData->iOpen >= 0 || pContext->pMenuBarModeOwner == pWidget) ?
			XUI_EVENT_DISPATCH_STOP : XUI_OK;
	case XUI_EVENT_POINTER_LEAVE:
		if ( pData->iOpen < 0 && pContext->pMenuBarModeOwner != pWidget ) {
			iRet = __xuiMenuBarSetHover(pWidget, pData, -1);
			if ( iRet != XUI_OK ) return iRet;
		}
		return XUI_OK;
	case XUI_EVENT_POINTER_WHEEL:
		if ( pData->iOpen < 0 ) return XUI_OK;
		iRet = xuiMenuBarClose(pWidget);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_DOWN:
		if ( pEvent->iButton != 0 && pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) {
			if ( pData->iOpen < 0 ) return XUI_OK;
			iRet = xuiMenuBarClose(pWidget);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pData->tPointerOwner.bActive ) {
			return xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ?
				XUI_EVENT_DISPATCH_STOP : XUI_OK;
		}
		if ( iIndex < 0 ) {
			if ( pData->iOpen >= 0 ) {
				/* A disabled heading is inert, not a click on blank bar space. */
				if ( iHit >= 0 ) return XUI_EVENT_DISPATCH_STOP;
				iRet = __xuiMenuBarCloseOpen(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
				if ( __xuiMenuBarGetData(pWidget) == pData ) {
					iRet = __xuiMenuBarModeExit(pWidget, pData);
					if ( iRet != XUI_OK ) return iRet;
				}
				return XUI_EVENT_DISPATCH_STOP;
			}
			return XUI_OK;
		}
		iRet = __xuiMenuBarModeEnter(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
		if ( (pData->iOpen == iIndex) && (pData->arrItems[iIndex].pMenu != NULL) && xuiMenuIsOpen(pData->arrItems[iIndex].pMenu) ) {
			iRet = __xuiMenuBarCloseOpen(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( __xuiMenuBarGetData(pWidget) == pData ) {
				iRet = __xuiMenuBarModeExit(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pData->arrItems[iIndex].pMenu == NULL ) {
			if ( pData->iOpen >= 0 ) {
				iRet = __xuiMenuBarCloseOpen(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
				if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
			}
			iRet = xuiInternalPointerOwnerBegin(xuiWidgetGetContext(pWidget),
				pWidget, pEvent, &pData->tPointerOwner);
			if ( iRet != XUI_OK ) {
				(void)__xuiMenuBarModeExit(pWidget, pData);
				return iRet;
			}
			pData->iActive = iIndex;
			iNext = pData->iChangeCount;
			__xuiMenuBarMarkChanged(pData);
			iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			if ( iRet != XUI_OK ) {
				pData->iActive = -1;
				pData->iChangeCount = iNext;
				(void)xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget),
					pWidget, &pData->tPointerOwner);
				(void)__xuiMenuBarModeExit(pWidget, pData);
				return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		iRet = __xuiMenuBarOpenItemInternal(pWidget, pData, iIndex);
		if ( iRet != XUI_OK ) {
			(void)__xuiMenuBarModeExit(pWidget, pData);
			return iRet;
		}
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_UP:
		if ( pEvent->iButton != 0 && pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) return XUI_OK;
		if ( pData->iActive >= 0 && pData->iOpen < 0 &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
			int iPressed = xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) == pWidget ?
				pData->iActive : -1;
			pData->iActive = -1;
			iRet = xuiInternalPointerOwnerEnd(xuiWidgetGetContext(pWidget),
				pWidget, pEvent, &pData->tPointerOwner);
			if ( iRet != XUI_OK ) return iRet;
			if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
			__xuiMenuBarMarkChanged(pData);
			iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			if ( iRet != XUI_OK ) return iRet;
			if ( iPressed >= 0 && iIndex == iPressed ) {
				iRet = __xuiMenuBarOpenItemInternal(pWidget, pData, iPressed);
				if ( iRet != XUI_OK ) return iRet;
			} else {
				iRet = __xuiMenuBarModeExit(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		return XUI_OK;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( pData->iOpen < 0 && pData->iActive >= 0 &&
		     xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) ) {
			pData->iActive = -1;
			__xuiMenuBarMarkChanged(pData);
			iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			if ( iRet != XUI_OK ) return iRet;
			return __xuiMenuBarModeExit(pWidget, pData);
		}
		return XUI_OK;
	case XUI_EVENT_KEY_DOWN:
		/* The heading and its dropdown can both receive a held activation. */
		if ( (pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) != 0u &&
		     (pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT | XUI_MOD_SUPER)) == 0u &&
		     (pEvent->iKey == XUI_KEY_ENTER || pEvent->iKey == XUI_KEY_SPACE) &&
		     (pData->iOpen >= 0 || xuiGetFocusWidget(pContext) == pWidget) ) return XUI_EVENT_DISPATCH_STOP;
		/* A shortcut bubbling from a submenu has already visited the root menu. */
		if ( pData->iOpen >= 0 && pEvent->iPhase == XUI_EVENT_PHASE_TARGET ) {
			pMenu = pData->arrItems[pData->iOpen].pMenu;
			iRet = xuiInternalMenuCommitShortcut(pMenu, pEvent->iKey, pEvent->iModifiers);
			if ( iRet != XUI_OK ) return iRet;
		}
		/* Ctrl+Alt can be AltGr; it is not a menu access key. */
		if ( (pEvent->iModifiers & (XUI_MOD_ALT | XUI_MOD_CTRL)) == XUI_MOD_ALT ) {
			iIndex = __xuiMenuBarMnemonicIndex(pData, pEvent->iKey);
			if ( iIndex >= 0 ) {
				iRet = __xuiMenuBarModeEnter(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
				if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
				iRet = __xuiMenuBarOpenItemInternal(pWidget, pData, iIndex);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		if ( (pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT | XUI_MOD_SUPER)) != 0u ) return XUI_OK;
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) != pWidget && pData->iOpen < 0 ) return XUI_OK;
		if ( pEvent->iKey == XUI_KEY_F10 && pEvent->iModifiers == 0u ) {
			return __xuiMenuBarToggleMode(pWidget, pData, (pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) != 0u);
		}
		if ( pEvent->iKey == XUI_KEY_LEFT || pEvent->iKey == XUI_KEY_RIGHT ) {
			if ( pEvent->iKey == XUI_KEY_RIGHT && pData->iOpen >= 0 ) {
				pMenu = pData->arrItems[pData->iOpen].pMenu;
				iIndex = (pMenu != NULL) ? xuiMenuGetHoverIndex(pMenu) : -1;
				pMenuItem = (pMenu != NULL && iIndex >= 0) ? xuiMenuGetItem(pMenu, iIndex) : NULL;
				if ( pMenuItem != NULL && pMenuItem->iType == XUI_MENU_ITEM_SUBMENU &&
				     (pMenuItem->iState & XUI_MENU_ITEM_ENABLED) != 0u ) {
					iRet = xuiMenuCommitHover(pMenu);
					if ( iRet != XUI_OK && iRet != XUI_EVENT_DISPATCH_STOP ) return iRet;
					return XUI_EVENT_DISPATCH_STOP;
				}
			}
			iNext = __xuiMenuBarNextEnabled(pData, (pData->iHover >= 0) ? pData->iHover : pData->iOpen, (pEvent->iKey == XUI_KEY_RIGHT) ? 1 : -1);
			if ( iNext >= 0 ) {
				iRet = (pData->iOpen >= 0 || pContext->pMenuBarModeOwner == pWidget) ?
					__xuiMenuBarTrackItem(pWidget, pData, iNext) :
					__xuiMenuBarSetHover(pWidget, pData, iNext);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		if ( pEvent->iKey == XUI_KEY_HOME || pEvent->iKey == XUI_KEY_END ) {
			if ( pData->iOpen >= 0 ) {
				pMenu = pData->arrItems[pData->iOpen].pMenu;
				iNext = __xuiMenuBarMenuNextEnabled(pMenu,
					(pEvent->iKey == XUI_KEY_HOME) ? -1 : 0,
					(pEvent->iKey == XUI_KEY_HOME) ? 1 : -1);
				if ( iNext >= 0 ) {
					iRet = xuiMenuSetHoverIndex(pMenu, iNext);
					if ( iRet != XUI_OK ) return iRet;
				}
			} else {
				iNext = __xuiMenuBarNextEnabled(pData,
					(pEvent->iKey == XUI_KEY_HOME) ? -1 : 0,
					(pEvent->iKey == XUI_KEY_HOME) ? 1 : -1);
				if ( iNext >= 0 ) {
					iRet = __xuiMenuBarSetHover(pWidget, pData, iNext);
					if ( iRet != XUI_OK ) return iRet;
				}
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iKey == XUI_KEY_DOWN || pEvent->iKey == XUI_KEY_UP ) {
			if ( pData->iOpen >= 0 ) {
				pMenu = pData->arrItems[pData->iOpen].pMenu;
				iNext = __xuiMenuBarMenuNextEnabled(pMenu, xuiMenuGetHoverIndex(pMenu), (pEvent->iKey == XUI_KEY_DOWN) ? 1 : -1);
				if ( iNext >= 0 ) {
					iRet = xuiMenuSetHoverIndex(pMenu, iNext);
					if ( iRet != XUI_OK ) return iRet;
				}
			} else {
				iIndex = (pData->iHover >= 0) ? pData->iHover : __xuiMenuBarNextEnabled(pData, -1, 1);
				if ( iIndex >= 0 && pData->arrItems[iIndex].pMenu != NULL ) {
					iRet = __xuiMenuBarOpenItemInternal(pWidget, pData, iIndex);
					if ( iRet != XUI_OK ) return iRet;
				}
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iKey == XUI_KEY_ENTER || pEvent->iKey == XUI_KEY_SPACE ) {
			if ( pData->iOpen >= 0 ) {
				pMenu = pData->arrItems[pData->iOpen].pMenu;
				if ( pMenu != NULL ) {
					iRet = xuiMenuCommitHover(pMenu);
					if ( iRet != XUI_OK && iRet != XUI_EVENT_DISPATCH_STOP ) return iRet;
				}
			} else {
				iIndex = (pData->iHover >= 0) ? pData->iHover : __xuiMenuBarNextEnabled(pData, -1, 1);
				if ( iIndex >= 0 ) {
					iRet = __xuiMenuBarOpenItemInternal(pWidget, pData, iIndex);
					if ( iRet != XUI_OK ) return iRet;
				}
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iKey == XUI_KEY_ESCAPE ) {
			if ( pData->iOpen >= 0 || pData->tPointerOwner.bActive ) {
				iRet = __xuiMenuBarCloseOpen(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
				if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
			}
			if ( pContext->pMenuBarModeOwner == pWidget ) {
				iRet = __xuiMenuBarModeExit(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
			} else {
				iRet = __xuiMenuBarSetHover(pWidget, pData, -1);
				if ( iRet == XUI_OK && xuiGetFocusWidget(pContext) == pWidget ) {
					iRet = xuiSetFocusWidget(pContext, NULL);
				}
				if ( iRet != XUI_OK ) return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_BLUR:
		/* A command release must not outlive its focus, even when focus returns
		 * before the queued blur runs. An open dropdown has its own session. */
		if ( pEvent->pTarget == pWidget && pData->iOpen < 0 && pData->tPointerOwner.bActive ) {
			iRet = __xuiMenuBarCloseOpen(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( __xuiMenuBarGetData(pWidget) != pData || xuiInternalContextDestroyPending(pContext) ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		if ( pData->iOpen < 0 && pContext->pMenuBarModeOwner == pWidget &&
		     xuiGetFocusWidget(pContext) != pWidget ) {
			if ( __xuiMenuBarGetData(xuiGetFocusWidget(pContext)) == NULL ) {
				__xuiMenuBarModeAbandon(pWidget);
				iRet = __xuiMenuBarSetHover(pWidget, pData, -1);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		/* fall through */
	case XUI_EVENT_FOCUS:
		if ( pEvent->iType == XUI_EVENT_FOCUS &&
		     pContext->pMenuBarModeOwner != NULL &&
		     pContext->pMenuBarModeOwner != pWidget ) {
			iRet = __xuiMenuBarModeEnter(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
		} else if ( pEvent->iType == XUI_EVENT_FOCUS && pContext->pMenuBarModeOwner == NULL &&
		     pEvent->pTarget == pWidget && xuiGetFocusWidget(pContext) == pWidget &&
		     (pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) != 0u && iIndex >= 0 ) {
			/* Pointer focus precedes POINTER_DOWN; the event still has the prior focus. */
			pContext->pMenuBarModeOwner = pWidget;
			pContext->pMenuBarFocusRestore = pEvent->pRelated;
#ifdef _WIN32
			xuiInternalNativeAccessibilitySyncMenuMode(pContext);
			if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_EVENT_DISPATCH_STOP;
#endif
		}
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
		break;
	default:
		break;
	}
	return XUI_OK;
}

static void __xuiMenuBarDefaultLayout(xui_layout_t* pLayout)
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

static void __xuiMenuBarDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiMenuBarInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiMenuBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_WHEEL, __xuiMenuBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiMenuBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiMenuBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiMenuBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiMenuBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiMenuBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiMenuBarEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiMenuBarEvent, NULL);
	return iRet;
}

static int __xuiMenuBarAccessibleCount(xui_widget pWidget, void* pUser)
{
	xui_menubar_data_t* pData = (xui_menubar_data_t*)pUser;
	(void)pWidget;
	return (pData != NULL) ? pData->iItemCount + 1 : 0;
}

static int __xuiMenuBarAccessibleFocus(xui_widget pWidget, uint64_t* pNodeId, void* pUser)
{
	const xui_menubar_data_t* pData = pUser;
	if ( pData == NULL || pNodeId == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	const int iIndex = pData->iHover;
	*pNodeId = 1;
	if ( xuiGetFocusWidget(pWidget->pContext) == pWidget && iIndex >= 0 && iIndex < pData->iItemCount &&
	     __xuiMenuBarItemEnabled(&pData->arrItems[iIndex]) ) {
		*pNodeId = pData->arrAccessibleItemIds[iIndex];
	}
	return XUI_OK;
}

static int __xuiMenuBarAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_menubar_data_t* pData = (xui_menubar_data_t*)pUser;
	xui_menubar_resolved_t tResolved;
	xui_menubar_item_t* pItem;
	xui_rect_t tWorld;
	xui_rect_t tItem;
	int iItem;
	int iRet;

	if ( pData == NULL || pNode == NULL || iIndex < 0 || iIndex > pData->iItemCount ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiMenuBarResolve(pWidget, pData, &tResolved);
	iRet = __xuiMenuBarLayoutItems(pWidget, pData, &tResolved, NULL);
	if ( iRet != XUI_OK ) return iRet;
	if ( iIndex == 0 ) {
		pNode->iId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_MENU;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
			xuiWidgetGetAccessibleName(pWidget) : "Menu bar";
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		pNode->tBounds = xuiWidgetGetWorldRect(pWidget);
		pNode->iState |= pData->iOpen >= 0 ? XUI_ACCESSIBLE_STATE_EXPANDED : XUI_ACCESSIBLE_STATE_COLLAPSED;
		pNode->iRowCount = 1;
		pNode->iColumnCount = pData->iItemCount;
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		return XUI_OK;
	}
	iItem = iIndex - 1;
	pItem = &pData->arrItems[iItem];
	pNode->iId = pData->arrAccessibleItemIds[iItem];
	pNode->iParentId = 1;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_MENU_ITEM;
	pNode->sName = pData->arrDisplayText[iItem] != NULL ? pData->arrDisplayText[iItem] : "";
	pNode->iRow = 0;
	pNode->iColumn = iItem;
	pNode->iRowCount = 1;
	pNode->iColumnCount = 1;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tItem = pItem->tRect;
	/* Titles keep their natural layout width, but are drawn in the bar's cache. */
	tItem.fX += tWorld.fX;
	tItem.fY += tWorld.fY;
	pNode->tBounds = xuiInternalRectIntersect(tItem, tWorld);
	pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
	if ( !__xuiMenuBarItemEnabled(pItem) ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	if ( iItem == pData->iHover ) {
		uint64_t iFocused;
		pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
		if ( __xuiMenuBarAccessibleFocus(pWidget, &iFocused, pData) == XUI_OK && iFocused == pNode->iId )
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
	}
	if ( pItem->pMenu != NULL ) {
		pNode->iState |= (iItem == pData->iOpen && __xuiMenuBarMenuValid(pWidget, pItem->pMenu) &&
			xuiMenuIsOpen(pItem->pMenu)) ? XUI_ACCESSIBLE_STATE_EXPANDED : XUI_ACCESSIBLE_STATE_COLLAPSED;
		pNode->iActions = (pNode->iState & XUI_ACCESSIBLE_STATE_EXPANDED) != 0u ?
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_COLLAPSE) :
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_EXPAND);
	} else {
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
	}
	pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
	return XUI_OK;
}

#ifdef _WIN32
static uint64_t __xuiMenuBarExpandedTitleId(xui_widget pWidget, const xui_menubar_data_t* pData)
{
	const int iIndex = pData->iOpen;
	if ( iIndex < 0 || iIndex >= pData->iItemCount ) return 0;
	xui_widget pMenu = pData->arrItems[iIndex].pMenu;
	return pMenu != NULL && __xuiMenuBarMenuValid(pWidget, pMenu) && xuiMenuIsOpen(pMenu) &&
		xuiMenuGetOwner(pMenu) == pWidget ? pData->arrAccessibleItemIds[iIndex] : 0;
}

xui_widget xuiInternalMenuBarWin32OpenMenu(xui_widget pWidget, uint64_t* pTitleId)
{
	if ( !xuiInternalWidgetIsValid(pWidget) || pWidget->onAccessibleGet != __xuiMenuBarAccessibleGet )
		return NULL;
	const xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL || pWidget->pAccessibleUser != pData ) return NULL;
	const uint64_t iId = __xuiMenuBarExpandedTitleId(pWidget, pData);
	if ( iId == 0 ) return NULL;
	if ( pTitleId ) *pTitleId = iId;
	return pData->arrItems[pData->iOpen].pMenu;
}

static void __xuiMenuBarPublishExpandedTitle(xui_widget pWidget, xui_menubar_data_t* pData)
{
	xui_context pContext = pWidget->pContext;
	const uint64_t iOld = pData->iPublishedExpandedTitle;
	const uint64_t iNew = __xuiMenuBarExpandedTitleId(pWidget, pData);
	if ( iOld == iNew || pContext->bDestroying || xuiInternalContextDestroyPending(pContext) ) return;
	if ( pWidget->onAccessibleGet != __xuiMenuBarAccessibleGet || pWidget->pAccessibleUser != pData ) {
		pData->iPublishedExpandedTitle = 0;
		return;
	}
	if ( xuiGetFocusWidget(pContext) == pWidget )
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	xuiInternalOperationEnter(pContext);
	if ( iOld != 0 ) {
		pData->iPublishedExpandedTitle = 0;
		xuiInternalNativeAccessibilityNotifyVirtualExpandCollapseState(pWidget, iOld, true, false);
	}
	/* A collapse can reenter before a replacement title is announced. */
	if ( iNew != 0 && !xuiInternalContextDestroyPending(pContext) && __xuiMenuBarGetData(pWidget) == pData &&
	     pWidget->onAccessibleGet == __xuiMenuBarAccessibleGet && pWidget->pAccessibleUser == pData &&
	     pData->iPublishedExpandedTitle == 0 && __xuiMenuBarExpandedTitleId(pWidget, pData) == iNew ) {
		pData->iPublishedExpandedTitle = iNew;
		xuiInternalNativeAccessibilityNotifyVirtualExpandCollapseState(pWidget, iNew, false, true);
	}
	xuiInternalOperationLeave(pContext);
}

int xuiInternalMenuBarWin32TitleMnemonic(xui_widget pWidget, uint64_t iNodeId)
{
	if ( iNodeId <= 1 || !xuiInternalWidgetIsValid(pWidget) ||
	     pWidget->onAccessibleGet != __xuiMenuBarAccessibleGet ) return 0;

	const xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL || pWidget->pAccessibleUser != pData ) return 0;
	for ( int i = 0; i < pData->iItemCount; i++ ) {
		if ( pData->arrAccessibleItemIds[i] == iNodeId ) {
			int iMnemonic = __xuiMenuBarItemMnemonic(&pData->arrItems[i]);
			/* A UTF-8 lead byte or an XUI special key is not a display character. */
			return (iMnemonic >= '!' && iMnemonic <= '~') ? iMnemonic : 0;
		}
	}
	return 0;
}
#endif

static int __xuiMenuBarAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_menubar_data_t* pData = (xui_menubar_data_t*)pUser;
	int iIndex;
	int iRet;

	(void)pPayload;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iNodeId == 0 || iNodeId == 1 ) {
		return iAction == XUI_ACCESSIBLE_ACTION_FOCUS ?
			xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget) : XUI_ERROR_UNSUPPORTED;
	}
	for ( iIndex = 0; iIndex < pData->iItemCount; iIndex++ ) {
		if ( pData->arrAccessibleItemIds[iIndex] == iNodeId ) break;
	}
	if ( iIndex == pData->iItemCount ) return XUI_ERROR_NOT_FOUND;
	if ( !__xuiMenuBarItemEnabled(&pData->arrItems[iIndex]) ) return XUI_ERROR_INVALID_STATE;
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS ) {
		iRet = __xuiMenuBarSetHover(pWidget, pData, iIndex);
		if ( iRet != XUI_OK ) return iRet;
		return xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_COLLAPSE ) {
		if ( pData->arrItems[iIndex].pMenu == NULL ) return XUI_ERROR_UNSUPPORTED;
		if ( pData->iOpen != iIndex || !xuiMenuIsOpen(pData->arrItems[iIndex].pMenu) ) {
			return XUI_ERROR_INVALID_STATE;
		}
		return xuiMenuBarClose(pWidget);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_EXPAND ) {
		if ( pData->arrItems[iIndex].pMenu == NULL ) return XUI_ERROR_UNSUPPORTED;
		return __xuiMenuBarOpenItemInternal(pWidget, pData, iIndex);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_ACTIVATE ) {
		return __xuiMenuBarOpenItemInternal(pWidget, pData, iIndex);
	}
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiMenuBarInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_menubar_data_t* pData;
	const xui_menubar_desc_t* pDesc;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pTypeData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pDesc = (const xui_menubar_desc_t*)pCreateData;
	if ( !__xuiMenuBarDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = (xui_menubar_data_t*)pTypeData;
	__xuiMenuBarDefaultMetrics(&pData->tMetrics);
	__xuiMenuBarDefaultColors(&pData->tColors);
	pData->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
	pData->iLastAccessibleItemId = 1;
	pData->iHover = -1;
	pData->iActive = -1;
	pData->iOpen = -1;
	pData->bLayoutDirty = 1;
	if ( pDesc != NULL && pDesc->bHasMetrics && __xuiMenuBarMetricsValid(&pDesc->tMetrics) ) {
		pData->tMetrics = pDesc->tMetrics;
		pData->tMetrics.iSize = sizeof(pData->tMetrics);
	}
	if ( pDesc != NULL && pDesc->bHasColors && __xuiMenuBarColorsValid(&pDesc->tColors) ) {
		pData->tColors = pDesc->tColors;
		pData->tColors.iSize = sizeof(pData->tColors);
	}
	iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_VISIBLE);
	if ( iRet == XUI_OK ) iRet = __xuiMenuBarInitEvents(pWidget);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAccessibilityProvider(pWidget,
		__xuiMenuBarAccessibleCount, __xuiMenuBarAccessibleGet,
		__xuiMenuBarAccessibleAction, pData);
	if ( iRet == XUI_OK ) iRet = xuiInternalAccessibilitySetFocusResolver(pWidget, __xuiMenuBarAccessibleFocus);
	if ( iRet == XUI_OK ) iRet = xuiHotKeyRegister(xuiWidgetGetContext(pWidget),
		pWidget, XUI_KEY_F10, 0u, __xuiMenuBarHotkeyEvent, NULL);
	if ( iRet != XUI_OK ) return iRet;
	pData->pWidget = pWidget;
	pData->pNext = pWidget->pContext->pMenuBarList;
	pWidget->pContext->pMenuBarList = pData;
	return XUI_OK;
}

static void __xuiMenuBarDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_menubar_data_t* pData;
	xui_menubar_data_t** ppScan;
	xui_context pContext;

	(void)pUser;
	pData = (xui_menubar_data_t*)pTypeData;
	if ( (pWidget != NULL) && (pData != NULL) ) {
		pContext = pWidget->pContext;
		for ( ppScan = &pContext->pMenuBarList; *ppScan != NULL; ppScan = &(*ppScan)->pNext ) {
			if ( *ppScan == pData ) {
				*ppScan = pData->pNext;
				break;
			}
		}
		pData->pNext = NULL;
		(void)__xuiMenuBarResetMnemonics(pWidget, pData);
		(void)__xuiMenuBarCloseOpen(pWidget, pData);
	}
	if ( pData != NULL ) __xuiMenuBarFreeItems(pData->arrItems, pData->arrDisplayText, pData->iItemCount);
	if ( pData != NULL ) memset(pData, 0, sizeof(*pData));
}

static xui_menubar_data_t* __xuiMenuBarGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return NULL;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "menubar");
	if ( pType == NULL ) pType = xuiWidgetFindType(pContext, "menuBar");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) return NULL;
	return (xui_menubar_data_t*)xuiWidgetGetTypeData(pWidget);
}

static void __xuiMenuBarRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static void __xuiMenuBarRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.border.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.item.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.item.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.item.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.text.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.focus.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.height", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.padding.x", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.padding.y", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.item.padding.x", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.item.gap", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiMenuBarRegisterStyleProperty(pContext, pType, "menubar.border.width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
}

XUI_API xui_widget_type xuiMenuBarGetType(xui_context pContext)
{
	xui_widget_type pType;
	xui_widget_type_desc_t tDesc;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "menubar");
	if ( pType != NULL ) {
		pContext->onMenuUnavailable = __xuiMenuBarMenuUnavailable;
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "menubar";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_menubar_data_t);
	tDesc.onInit = __xuiMenuBarInit;
	tDesc.onDestroy = __xuiMenuBarDestroy;
	tDesc.onContentMeasure = __xuiMenuBarContentMeasure;
	tDesc.onLayoutComplete = __xuiMenuBarLayoutComplete;
	tDesc.onCacheRender = __xuiMenuBarCacheRender;
	tDesc.onUpdate = __xuiMenuBarUpdate;
	__xuiMenuBarDefaultLayout(&tDesc.tLayout);
	__xuiMenuBarDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) return NULL;
	__xuiMenuBarRegisterStyleProperties(pContext, pType);
	pContext->onMenuUnavailable = __xuiMenuBarMenuUnavailable;
	static const size_t fontOffsets[] = {offsetof(xui_menubar_data_t, pFont)};
	pType->pFontOffsets = fontOffsets;
	pType->iFontSlotCount = sizeof(fontOffsets) / sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;
	return pType;
}

XUI_API int xuiMenuBarCreate(xui_context pContext, xui_widget* ppWidget, const xui_menubar_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiMenuBarDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiMenuBarGetType(pContext);
	if ( pType == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

static int __xuiMenuBarSetItemsOperation(xui_widget pWidget, const xui_menubar_item_t* pItems, int iCount)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	xui_menubar_item_t arrNew[XUI_MENUBAR_ITEM_CAPACITY];
	xui_menubar_item_t arrOld[XUI_MENUBAR_ITEM_CAPACITY];
	uint64_t arrNewIds[XUI_MENUBAR_ITEM_CAPACITY] = {0};
	uint64_t arrOldIds[XUI_MENUBAR_ITEM_CAPACITY];
	uint64_t iLastId;
	char* arrNewDisplay[XUI_MENUBAR_ITEM_CAPACITY];
	char* arrOldDisplay[XUI_MENUBAR_ITEM_CAPACITY];
	unsigned char arrOldSelectBound[XUI_MENUBAR_ITEM_CAPACITY];
	int iOldCount;
	int iOldHover;
	int iOldActive;
	int iOldOpen;
	int iOldChangeCount;
	int bOldLayoutDirty;
	int bReuseLayout;
	int iRet;
	int i;

	if ( (pData == NULL) || (iCount < 0) || (iCount > XUI_MENUBAR_ITEM_CAPACITY) || ((iCount > 0) && (pItems == NULL)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	for ( i = 0; i < iCount; i++ ) {
		if ( !__xuiMenuBarItemValid(pWidget, &pItems[i]) ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( __xuiMenuBarItemsEqual(pData, pItems, iCount) ) return XUI_OK;
	iRet = __xuiMenuBarCopyItems(arrNew, arrNewDisplay, pItems, iCount);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiMenuBarCloseOpen(pWidget, pData);
	if ( iRet != XUI_OK ) goto failed_new;
	if ( __xuiMenuBarGetData(pWidget) != pData ) goto abandoned_new;
	if ( xuiWidgetGetContext(pWidget)->pMenuBarModeOwner == pWidget ) {
		iRet = __xuiMenuBarModeExit(pWidget, pData);
		if ( iRet != XUI_OK ) goto failed_new;
		if ( __xuiMenuBarGetData(pWidget) != pData ) goto abandoned_new;
	}
	/* No stable key is supplied by callers: preserve only unchanged titles in the same slot. */
	iLastId = pData->iLastAccessibleItemId;
	bReuseLayout = iCount == pData->iItemCount;
	for ( i = 0; i < iCount; i++ ) {
		if ( i < pData->iItemCount && __xuiMenuBarSameTitle(&pData->arrItems[i], &arrNew[i]) ) {
			arrNewIds[i] = pData->arrAccessibleItemIds[i];
			arrNew[i].tRect = pData->arrItems[i].tRect;
		} else {
			bReuseLayout = 0;
			if ( iLastId == UINT64_MAX ) {
				iRet = XUI_ERROR_INVALID_STATE;
				goto failed_new;
			}
			arrNewIds[i] = ++iLastId;
		}
	}
	iRet = __xuiMenuBarResetMnemonics(pWidget, pData);
	if ( iRet != XUI_OK ) goto failed_new;
	memcpy(arrOld, pData->arrItems, sizeof(arrOld));
	memcpy(arrOldIds, pData->arrAccessibleItemIds, sizeof(arrOldIds));
	memcpy(arrOldDisplay, pData->arrDisplayText, sizeof(arrOldDisplay));
	memcpy(arrOldSelectBound, pData->arrSelectBound, sizeof(arrOldSelectBound));
	iOldCount = pData->iItemCount;
	iOldHover = pData->iHover;
	iOldActive = pData->iActive;
	iOldOpen = pData->iOpen;
	iOldChangeCount = pData->iChangeCount;
	bOldLayoutDirty = pData->bLayoutDirty;
	memcpy(pData->arrItems, arrNew, sizeof(arrNew));
	memcpy(pData->arrAccessibleItemIds, arrNewIds, sizeof(arrNewIds));
	pData->iLastAccessibleItemId = iLastId;
	memcpy(pData->arrDisplayText, arrNewDisplay, sizeof(arrNewDisplay));
	memset(pData->arrSelectBound, 0, sizeof(pData->arrSelectBound));
	pData->iItemCount = iCount;
	pData->iHover = -1;
	pData->iActive = -1;
	pData->iOpen = -1;
	__xuiMenuBarMarkChanged(pData);
	if ( !bReuseLayout ) pData->bLayoutDirty = 1;
	iRet = __xuiMenuBarRegisterMnemonics(pWidget, pData);
	if ( iRet == XUI_OK ) {
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER |
			(bReuseLayout ? 0u : XUI_WIDGET_DIRTY_LAYOUT));
	}
	if ( iRet != XUI_OK ) {
		(void)__xuiMenuBarResetMnemonics(pWidget, pData);
		memcpy(pData->arrItems, arrOld, sizeof(arrOld));
		memcpy(pData->arrAccessibleItemIds, arrOldIds, sizeof(arrOldIds));
		memcpy(pData->arrDisplayText, arrOldDisplay, sizeof(arrOldDisplay));
		memcpy(pData->arrSelectBound, arrOldSelectBound, sizeof(arrOldSelectBound));
		pData->iItemCount = iOldCount;
		pData->iHover = iOldHover;
		pData->iActive = iOldActive;
		pData->iOpen = iOldOpen;
		pData->iChangeCount = iOldChangeCount;
		pData->bLayoutDirty = bOldLayoutDirty;
		(void)__xuiMenuBarRegisterMnemonics(pWidget, pData);
		(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		__xuiMenuBarFreeItems(arrNew, arrNewDisplay, iCount);
		return iRet;
	}
	__xuiMenuBarFreeItems(arrOld, arrOldDisplay, iOldCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
#if defined(_WIN32)
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	for ( i = 0; i < iOldCount; i++ ) {
		if ( arrOldIds[i] != arrNewIds[i] )
			xuiInternalNativeAccessibilityRetireVirtualNodes(pWidget, arrOldIds[i], arrOldIds[i]);
	}
	for ( i = 0; i < iOldCount && i < iCount; i++ ) {
		if ( xuiInternalContextDestroyPending(pContext) || __xuiMenuBarGetData(pWidget) != pData ||
		     !xuiWidgetGetEffectiveEnabled(pWidget) ) break;
		if ( arrOldIds[i] == arrNewIds[i] && i < pData->iItemCount &&
		     pData->arrAccessibleItemIds[i] == arrNewIds[i] ) {
			const bool bEnabled = __xuiMenuBarItemEnabled(&arrNew[i]);
			if ( bEnabled == __xuiMenuBarItemEnabled(&pData->arrItems[i]) )
				xuiInternalNativeAccessibilityNotifyVirtualEnabledState(pWidget, arrNewIds[i],
					__xuiMenuBarItemEnabled(&arrOld[i]), bEnabled);
		}
	}
	xuiInternalOperationLeave(pContext);
#endif
	return XUI_OK;

failed_new:
	__xuiMenuBarFreeItems(arrNew, arrNewDisplay, iCount);
	return iRet;

abandoned_new:
	__xuiMenuBarFreeItems(arrNew, arrNewDisplay, iCount);
	return XUI_OK;
}

XUI_API int xuiMenuBarSetItems(xui_widget pWidget, const xui_menubar_item_t* pItems, int iCount)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	int iRet = __xuiMenuBarSetItemsOperation(pWidget, pItems, iCount);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiMenuBarAddItem(xui_widget pWidget, const char* sText, xui_widget pMenu, int iValue)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	xui_menubar_item_t arrItems[XUI_MENUBAR_ITEM_CAPACITY];

	if ( (pData == NULL) || (pData->iItemCount >= XUI_MENUBAR_ITEM_CAPACITY) ||
	     !__xuiMenuBarMenuValid(pWidget, pMenu) ) return XUI_ERROR_INVALID_ARGUMENT;
	memcpy(arrItems, pData->arrItems, sizeof(arrItems));
	memset(&arrItems[pData->iItemCount], 0, sizeof(arrItems[0]));
	arrItems[pData->iItemCount].sText = sText;
	arrItems[pData->iItemCount].iState = XUI_MENUBAR_ITEM_ENABLED;
	arrItems[pData->iItemCount].iValue = iValue;
	arrItems[pData->iItemCount].pMenu = pMenu;
	return xuiMenuBarSetItems(pWidget, arrItems, pData->iItemCount + 1);
}

XUI_API int xuiMenuBarClear(xui_widget pWidget)
{
	if ( __xuiMenuBarGetData(pWidget) == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiMenuBarSetItems(pWidget, NULL, 0);
}

XUI_API int xuiMenuBarGetItemCount(xui_widget pWidget)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	return (pData != NULL) ? pData->iItemCount : 0;
}

static const xui_menubar_item_t* __xuiMenuBarGetItem(xui_widget pWidget, int iIndex)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return NULL;
	return &pData->arrItems[iIndex];
}

XUI_API const xui_menubar_item_t* xuiMenuBarGetItem(xui_widget pWidget, int iIndex)
{
	return __xuiMenuBarGetItem(pWidget, iIndex);
}

XUI_API int xuiMenuBarGetItemDescriptor(xui_widget pWidget, int iIndex, xui_menubar_item_t* pItem)
{
	if ( pItem == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	const xui_menubar_item_t* pStored = __xuiMenuBarGetItem(pWidget, iIndex);
	if ( pStored == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pItem = *pStored;
	return XUI_OK;
}

XUI_API xui_rect_t xuiMenuBarGetItemRect(xui_widget pWidget, int iIndex)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	xui_menubar_resolved_t tResolved;
	xui_rect_t tEmpty;

	memset(&tEmpty, 0, sizeof(tEmpty));
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return tEmpty;
	__xuiMenuBarResolve(pWidget, pData, &tResolved);
	if ( __xuiMenuBarLayoutItems(pWidget, pData, &tResolved, NULL) != XUI_OK ) return tEmpty;
	return pData->arrItems[iIndex].tRect;
}

static int __xuiMenuBarFinishItemChange(xui_widget pWidget, xui_menubar_data_t* pData,
	int bDismissed, int iRet)
{
	/* Closing the popup during a mutation bypasses its normal mode-exit notification. */
	if ( bDismissed && __xuiMenuBarGetData(pWidget) == pData ) {
		int iExitRet = __xuiMenuBarModeExit(pWidget, pData);
		if ( iRet == XUI_OK ) iRet = iExitRet;
	}
	return iRet;
}

XUI_API int xuiMenuBarSetItemMenu(xui_widget pWidget, int iIndex, xui_widget pMenu)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	xui_widget pOldMenu;
	uint64_t iOldId;
	int iOldChangeCount;
	int iRet;
	int bDismissed;

	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ||
	     !__xuiMenuBarMenuValid(pWidget, pMenu) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrItems[iIndex].pMenu == pMenu ) return XUI_OK;
	pOldMenu = pData->arrItems[iIndex].pMenu;
	iOldId = pData->arrAccessibleItemIds[iIndex];
	bDismissed = pData->iOpen == iIndex || pData->iActive == iIndex;
	if ( bDismissed ) {
		iRet = __xuiMenuBarCloseOpen(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_OK;
		if ( iIndex >= pData->iItemCount || pData->arrAccessibleItemIds[iIndex] != iOldId ||
		     pData->arrItems[iIndex].pMenu != pOldMenu ) return XUI_OK;
	}
	if ( pData->iLastAccessibleItemId == UINT64_MAX ) {
		return __xuiMenuBarFinishItemChange(pWidget, pData, bDismissed, XUI_ERROR_INVALID_STATE);
	}
	pData->arrItems[iIndex].pMenu = pMenu;
	pData->arrAccessibleItemIds[iIndex] = ++pData->iLastAccessibleItemId;
	iOldChangeCount = pData->iChangeCount;
	__xuiMenuBarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->arrItems[iIndex].pMenu = pOldMenu;
		pData->arrAccessibleItemIds[iIndex] = iOldId;
		pData->iChangeCount = iOldChangeCount;
	}
	else xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
#if defined(_WIN32)
	const bool published = iRet == XUI_OK;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
#endif
	iRet = __xuiMenuBarFinishItemChange(pWidget, pData, bDismissed, iRet);
#if defined(_WIN32)
	if ( published ) xuiInternalNativeAccessibilityRetireVirtualNodes(pWidget, iOldId, iOldId);
	xuiInternalOperationLeave(pContext);
#endif
	return iRet;
}

XUI_API int xuiMenuBarSetItemEnabled(xui_widget pWidget, int iIndex, int bEnabled)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	uint64_t iId;
	uint32_t iOldState;
	int iOldHover;
	int iOldChangeCount;
	int iRet;
	int bOldEnabled;
	int bDismissed;

	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	iId = pData->arrAccessibleItemIds[iIndex];
	bEnabled = bEnabled ? 1 : 0;
	bOldEnabled = __xuiMenuBarItemEnabled(&pData->arrItems[iIndex]);
	if ( bEnabled == bOldEnabled ) return XUI_OK;
	bDismissed = !bEnabled && (pData->iOpen == iIndex || pData->iActive == iIndex);
	if ( bDismissed ) {
		iRet = __xuiMenuBarCloseOpen(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiMenuBarGetData(pWidget) != pData ) return XUI_OK;
		if ( iIndex >= pData->iItemCount || pData->arrAccessibleItemIds[iIndex] != iId ) return XUI_OK;
		bOldEnabled = __xuiMenuBarItemEnabled(&pData->arrItems[iIndex]);
		if ( bOldEnabled == bEnabled ) return __xuiMenuBarFinishItemChange(pWidget, pData, bDismissed, XUI_OK);
	}
	iOldState = pData->arrItems[iIndex].iState;
	iOldHover = pData->iHover;
	iOldChangeCount = pData->iChangeCount;
	if ( bEnabled ) pData->arrItems[iIndex].iState |= XUI_MENUBAR_ITEM_ENABLED;
	else pData->arrItems[iIndex].iState &= ~XUI_MENUBAR_ITEM_ENABLED;
	if ( !bEnabled && pData->iHover == iIndex ) pData->iHover = -1;
	__xuiMenuBarMarkChanged(pData);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->arrItems[iIndex].iState = iOldState;
		pData->iHover = iOldHover;
		pData->iChangeCount = iOldChangeCount;
	} else {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
		if ( pData->iHover != iOldHover ) {
			xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
			if ( xuiGetFocusWidget(pWidget->pContext) == pWidget )
				xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
		}
	}
#if defined(_WIN32)
	const bool bPublished = iRet == XUI_OK;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
#endif
	iRet = __xuiMenuBarFinishItemChange(pWidget, pData, bDismissed, iRet);
#if defined(_WIN32)
	if ( bPublished && !xuiInternalContextDestroyPending(pContext) && __xuiMenuBarGetData(pWidget) == pData &&
	     iIndex < pData->iItemCount && pData->arrAccessibleItemIds[iIndex] == iId &&
	     __xuiMenuBarItemEnabled(&pData->arrItems[iIndex]) == bEnabled && xuiWidgetGetEffectiveEnabled(pWidget) )
		xuiInternalNativeAccessibilityNotifyVirtualEnabledState(pWidget, iId, bOldEnabled, bEnabled);
	xuiInternalOperationLeave(pContext);
#endif
	return iRet;
}

XUI_API int xuiMenuBarIsItemEnabled(xui_widget pWidget, int iIndex)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) ) return 0;
	return __xuiMenuBarItemEnabled(&pData->arrItems[iIndex]);
}

XUI_API int xuiMenuBarSetItemMnemonic(xui_widget pWidget, int iIndex, int iMnemonic)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	int iOldMnemonic;
	int iRet;

	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iItemCount) || iMnemonic < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	iMnemonic = __xuiMenuBarAsciiUpper(iMnemonic);
	if ( pData->arrItems[iIndex].iMnemonic == iMnemonic ) return XUI_OK;
	iOldMnemonic = pData->arrItems[iIndex].iMnemonic;
	iRet = __xuiMenuBarResetMnemonics(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->arrItems[iIndex].iMnemonic = __xuiMenuBarAsciiUpper(iMnemonic);
	iRet = __xuiMenuBarRegisterMnemonics(pWidget, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		(void)__xuiMenuBarResetMnemonics(pWidget, pData);
		pData->arrItems[iIndex].iMnemonic = iOldMnemonic;
		(void)__xuiMenuBarRegisterMnemonics(pWidget, pData);
		return iRet;
	}
	__xuiMenuBarMarkChanged(pData);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiMenuBarGetHoverIndex(xui_widget pWidget)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	return (pData != NULL) ? pData->iHover : -1;
}

XUI_API int xuiMenuBarSetHoverIndex(xui_widget pWidget, int iIndex)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiMenuBarSetHover(pWidget, pData, iIndex);
}

XUI_API int xuiMenuBarGetActiveIndex(xui_widget pWidget)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	return (pData != NULL) ? pData->iActive : -1;
}

XUI_API int xuiMenuBarGetOpenIndex(xui_widget pWidget)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL ) return -1;
	(void)__xuiMenuBarSyncOpen(pWidget, pData);
	return __xuiMenuBarGetData(pWidget) == pData ? pData->iOpen : -1;
}

XUI_API int xuiMenuBarOpenItem(xui_widget pWidget, int iIndex)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	int iRet = __xuiMenuBarOpenItemInternal(pWidget, pData, iIndex);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiMenuBarClose(xui_widget pWidget)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiMenuBarCloseOpen(pWidget, pData);
	if ( iRet == XUI_OK && !xuiInternalContextDestroyPending(pContext) && __xuiMenuBarGetData(pWidget) == pData ) {
		iRet = __xuiMenuBarModeExit(pWidget, pData);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiMenuBarIsOpen(xui_widget pWidget)
{
	return xuiMenuBarGetOpenIndex(pWidget) >= 0;
}

XUI_API xui_widget xuiMenuBarGetOpenMenu(xui_widget pWidget)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL ) return NULL;
	(void)__xuiMenuBarSyncOpen(pWidget, pData);
	if ( __xuiMenuBarGetData(pWidget) != pData ) return NULL;
	return (pData->iOpen >= 0 && pData->iOpen < pData->iItemCount) ? pData->arrItems[pData->iOpen].pMenu : NULL;
}

XUI_API int xuiMenuBarSetSelectOwned(xui_widget pWidget, xui_menu_select_proc onSelect, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	xui_widget pMenu;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iOpen >= 0 && pData->iOpen < pData->iItemCount ) {
		pMenu = pData->arrItems[pData->iOpen].pMenu;
		if ( onSelect != NULL && __xuiMenuBarMenuValid(pWidget, pMenu) ) {
			iRet = __xuiMenuBarBindSelect(pWidget, pData, pData->iOpen, onSelect, pUser);
			if ( iRet != XUI_OK ) return iRet;
		} else {
			iRet = __xuiMenuBarReleaseSelectBinding(pWidget, pData, pData->iOpen);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onSelect, onSelect != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiMenuBarSetSelect(xui_widget pWidget, xui_menu_select_proc onSelect, void* pUser)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	xui_widget pMenu;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iOpen >= 0 && pData->iOpen < pData->iItemCount ) {
		pMenu = pData->arrItems[pData->iOpen].pMenu;
		if ( onSelect != NULL && __xuiMenuBarMenuValid(pWidget, pMenu) ) {
			iRet = __xuiMenuBarBindSelect(pWidget, pData, pData->iOpen, onSelect, pUser);
			if ( iRet != XUI_OK ) return iRet;
		} else {
			iRet = __xuiMenuBarReleaseSelectBinding(pWidget, pData, pData->iOpen);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onSelect) )
		return xuiMenuBarSetSelectOwned(pWidget, onSelect, pUser, NULL);
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	return XUI_OK;
}

XUI_API int xuiMenuBarSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	int bOldLayoutDirty;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	bOldLayoutDirty = pData->bLayoutDirty;
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	pData->bLayoutDirty = 1;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		if(xuiInternalFontSlotRestore(&fontUpdate)!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
		pData->bLayoutDirty = bOldLayoutDirty;
	}
	else xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
}

XUI_API xui_font xuiMenuBarGetFont(xui_widget pWidget)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( pData == NULL ) return NULL;
	return (pData->pFont != NULL) ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

XUI_API int xuiMenuBarSetMetrics(xui_widget pWidget, const xui_menubar_metrics_t* pMetrics)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	xui_menubar_resolved_t tResolved;
	xui_menubar_metrics_t tOld;
	int bOldLayoutDirty;
	int iRet;

	if ( (pData == NULL) || !__xuiMenuBarMetricsValid(pMetrics) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( __xuiMenuBarMetricsEqual(&pData->tMetrics, pMetrics) ) return XUI_OK;
	tOld = pData->tMetrics;
	bOldLayoutDirty = pData->bLayoutDirty;
	pData->tMetrics = *pMetrics;
	pData->tMetrics.iSize = sizeof(pData->tMetrics);
	pData->bLayoutDirty = 1;
	__xuiMenuBarResolve(pWidget, pData, &tResolved);
	iRet = __xuiMenuBarLayoutItems(pWidget, pData, &tResolved, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->tMetrics = tOld;
		pData->bLayoutDirty = bOldLayoutDirty;
	}
	else xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return iRet;
}

XUI_API int xuiMenuBarGetMetrics(xui_widget pWidget, xui_menubar_metrics_t* pMetrics)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( (pData == NULL) || (pMetrics == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pMetrics = pData->tMetrics;
	pMetrics->iSize = sizeof(*pMetrics);
	return XUI_OK;
}

XUI_API int xuiMenuBarSetColors(xui_widget pWidget, const xui_menubar_colors_t* pColors)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	xui_menubar_colors_t tOld;
	int iRet;

	if ( (pData == NULL) || !__xuiMenuBarColorsValid(pColors) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( __xuiMenuBarColorsEqual(&pData->tColors, pColors) ) return XUI_OK;
	tOld = pData->tColors;
	pData->tColors = *pColors;
	pData->tColors.iSize = sizeof(pData->tColors);
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) pData->tColors = tOld;
	else xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return iRet;
}

XUI_API int xuiMenuBarGetColors(xui_widget pWidget, xui_menubar_colors_t* pColors)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	if ( (pData == NULL) || (pColors == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pColors = pData->tColors;
	pColors->iSize = sizeof(*pColors);
	return XUI_OK;
}

XUI_API int xuiMenuBarGetState(xui_widget pWidget)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	int iState;

	if ( pData == NULL ) return 0;
	iState = (int)xuiWidgetGetInputState(pWidget);
	if ( xuiMenuBarIsOpen(pWidget) ) iState |= XUI_MENUBAR_STATE_OPEN;
	return iState;
}

XUI_API int xuiMenuBarGetChangeCount(xui_widget pWidget)
{
	xui_menubar_data_t* pData = __xuiMenuBarGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
