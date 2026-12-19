#include "xui_config.h"
#if XUI_ENABLE_ACCORDION
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_native_accessibility_internal.h"
#include "xui_pointer_press_internal.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#define XUI_ACCORDION_DEFAULT_BORDER_COLOR XUI_COLOR_RGBA(127, 196, 229, 255)
#define XUI_ACCORDION_DEFAULT_INDICATOR_COLOR XUI_COLOR_RGBA(47, 125, 215, 255)

typedef struct xui_accordion_section_t {
	xui_widget pSection;
	xui_widget pHeader;
	xui_widget pClient;
	char sTitle[XUI_ACCORDION_TITLE_CAPACITY];
	uint64_t iAccessibleId;
	int iId;
	int bExpanded;
	int bAccessibleExpanded;
	int bEnabled;
	xui_rect_t tSectionRect;
	xui_rect_t tHeaderRect;
	xui_rect_t tClientRect;
	xui_rect_t tArrowRect;
	xui_rect_t tTextRect;
} xui_accordion_section_t;

typedef struct xui_accordion_data_t {
	xui_accordion_select_proc onSelect;
	void* pSelectUser;
	xui_accordion_section_t arrSections[XUI_ACCORDION_SECTION_CAPACITY];
	xui_font pFont;
	int iSectionCount;
	int iMode;
	int iSelected;
	int iHoverIndex;
	int iActiveIndex;
	int iChangeCount;
	uint64_t iLastAccessibleId;
	int bRevealPending;
	xui_pointer_owner_t tPointerOwner;
	uint32_t iChromeStyleVersion;
	float fHeaderHeight;
	float fSpacing;
	float fContentPadding;
	float fContentHeight;
	uint32_t iBackgroundColor;
	uint32_t iHeaderColor;
	uint32_t iHoverColor;
	uint32_t iExpandedColor;
	uint32_t iContentColor;
	uint32_t iBorderColor;
	uint32_t iTextColor;
	uint32_t iActiveTextColor;
	uint32_t iDisabledTextColor;
	float fRadius;
	float fHeaderRadius;
} xui_accordion_data_t;

typedef struct xui_accordion_resolved_t {
	uint32_t iIndicatorColor;
	xui_font pFont;
	float fHeaderHeight;
	float fSpacing;
	float fContentPadding;
	uint32_t iBackgroundColor;
	uint32_t iHeaderColor;
	uint32_t iHoverColor;
	uint32_t iExpandedColor;
	uint32_t iContentColor;
	uint32_t iBorderColor;
	uint32_t iTextColor;
	uint32_t iActiveTextColor;
	uint32_t iDisabledTextColor;
} xui_accordion_resolved_t;

static xui_thickness_t __xuiAccordionThickness(float fLeft, float fTop, float fRight, float fBottom)
{
	xui_thickness_t tValue;

	tValue.fLeft = fLeft;
	tValue.fTop = fTop;
	tValue.fRight = fRight;
	tValue.fBottom = fBottom;
	return tValue;
}

static int __xuiAccordionAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static uint32_t __xuiAccordionIndicatorColor(const xui_accordion_resolved_t* pResolved)
{
	if ( pResolved == NULL ) {
		return XUI_ACCORDION_DEFAULT_INDICATOR_COLOR;
	}
	if ( pResolved->iBorderColor == XUI_ACCORDION_DEFAULT_BORDER_COLOR ) {
		return XUI_ACCORDION_DEFAULT_INDICATOR_COLOR;
	}
	return pResolved->iBorderColor;
}

static float __xuiAccordionMaxFloat(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static int __xuiAccordionContains(xui_widget pAncestor, xui_widget pHit)
{
	for ( ; pHit != NULL; pHit = xuiWidgetGetParent(pHit) ) {
		if ( pHit == pAncestor ) return 1;
	}
	return 0;
}

static int __xuiAccordionModeValid(int iMode)
{
	return (iMode == XUI_ACCORDION_MODE_MULTIPLE) || (iMode == XUI_ACCORDION_MODE_SINGLE);
}

static void __xuiAccordionChange(xui_accordion_data_t* pData)
{
	if ( pData != NULL && pData->iChangeCount < INT_MAX ) pData->iChangeCount++;
}

static int __xuiAccordionDescValid(const xui_accordion_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( (pDesc->iSectionCount < 0) || (pDesc->iSectionCount > XUI_ACCORDION_SECTION_CAPACITY) ) {
		return 0;
	}
	if ( (pDesc->iSectionCount > 0) && (pDesc->arrSections == NULL) ) {
		return 0;
	}
	if ( (pDesc->iMode != 0) && !__xuiAccordionModeValid(pDesc->iMode) ) {
		return 0;
	}
	if ( !isfinite(pDesc->fHeaderHeight) || (pDesc->fHeaderHeight < 0.0f) ||
	     !isfinite(pDesc->fSpacing) || (pDesc->fSpacing < 0.0f) ||
	     !isfinite(pDesc->fContentPadding) || (pDesc->fContentPadding < 0.0f) ) {
		return 0;
	}
	return 1;
}

static void __xuiAccordionSetTitle(xui_accordion_section_t* pSection, const char* sTitle)
{
	if ( pSection == NULL ) return;
	(void)xuiInternalUtf8CopyGraphemes(pSection->sTitle,
		sizeof(pSection->sTitle), sTitle);
}

static xui_accordion_data_t* __xuiAccordionGetData(xui_widget pWidget)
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
	pType = xuiWidgetFindType(pContext, "accordion");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_accordion_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiAccordionStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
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

static int __xuiAccordionStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) &&
	     (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) &&
	     isfinite(tProperty.tValue.fFloat) &&
	     (tProperty.tValue.fFloat >= 0.0f) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static void __xuiAccordionResolve(xui_widget pWidget, const xui_accordion_data_t* pData, xui_accordion_resolved_t* pOut)
{
	pOut->pFont = (pData->pFont != NULL) ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
	pOut->fHeaderHeight = pData->fHeaderHeight;
	pOut->fSpacing = pData->fSpacing;
	pOut->fContentPadding = pData->fContentPadding;
	pOut->iBackgroundColor = pData->iBackgroundColor;
	pOut->iHeaderColor = pData->iHeaderColor;
	pOut->iHoverColor = pData->iHoverColor;
	pOut->iExpandedColor = pData->iExpandedColor;
	pOut->iContentColor = pData->iContentColor;
	pOut->iBorderColor = pData->iBorderColor;
	pOut->iTextColor = pData->iTextColor;
	pOut->iActiveTextColor = pData->iActiveTextColor;
	pOut->iDisabledTextColor = pData->iDisabledTextColor;
	(void)__xuiAccordionStyleFloat(pWidget, "accordion.header.height", &pOut->fHeaderHeight);
	(void)__xuiAccordionStyleFloat(pWidget, "accordion.spacing", &pOut->fSpacing);
	(void)__xuiAccordionStyleFloat(pWidget, "accordion.content.padding", &pOut->fContentPadding);
	(void)__xuiAccordionStyleColor(pWidget, "accordion.background.color", &pOut->iBackgroundColor);
	(void)__xuiAccordionStyleColor(pWidget, "accordion.header.color", &pOut->iHeaderColor);
	(void)__xuiAccordionStyleColor(pWidget, "accordion.header.hover_color", &pOut->iHoverColor);
	(void)__xuiAccordionStyleColor(pWidget, "accordion.header.expanded_color", &pOut->iExpandedColor);
	(void)__xuiAccordionStyleColor(pWidget, "accordion.content.color", &pOut->iContentColor);
	(void)__xuiAccordionStyleColor(pWidget, "accordion.border.color", &pOut->iBorderColor);
	(void)__xuiAccordionStyleColor(pWidget, "accordion.text.color", &pOut->iTextColor);
	(void)__xuiAccordionStyleColor(pWidget, "accordion.text.active_color", &pOut->iActiveTextColor);
	(void)__xuiAccordionStyleColor(pWidget, "accordion.text.disabled_color", &pOut->iDisabledTextColor);
	pOut->iIndicatorColor = __xuiAccordionIndicatorColor(pOut);
	(void)__xuiAccordionStyleColor(pWidget, "accordion.indicator.color", &pOut->iIndicatorColor);
	if ( pOut->fHeaderHeight < 18.0f ) pOut->fHeaderHeight = 18.0f;
	if ( pOut->fSpacing < 0.0f ) pOut->fSpacing = 0.0f;
	if ( pOut->fContentPadding < 0.0f ) pOut->fContentPadding = 0.0f;
}

static int __xuiAccordionDrawFill(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ((pDraw == NULL)) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (__xuiAccordionAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return xuiInternalDrawRectFill(pDraw, xuiInternalSnapRect(tRect), iColor);
}

static int __xuiAccordionDrawRectLines(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor);

static int __xuiAccordionDrawRectFill(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	return __xuiAccordionDrawFill(pDraw, tRect, iColor);
}

static int __xuiAccordionDrawRectStroke(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	return __xuiAccordionDrawRectLines(pDraw, tRect, iColor);
}

static int __xuiAccordionDrawLine(xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, uint32_t iColor)
{
	if ((pDraw == NULL)) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	if ( __xuiAccordionAlpha(iColor) == 0 ) {
		return XUI_OK;
	}
	return xuiInternalDrawLine(pDraw,
		xuiInternalSnapPixel(fX0), xuiInternalSnapPixel(fY0),
		xuiInternalSnapPixel(fX1), xuiInternalSnapPixel(fY1),
		1.0f, iColor);
}

static int __xuiAccordionDrawRectSideLines(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor, int bTop, int bRight, int bBottom, int bLeft)
{
	float fLeft;
	float fTop;
	float fRight;
	float fBottom;
	float fWidth;
	float fHeight;
	int iRet;

	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	if ( __xuiAccordionAlpha(iColor) == 0 ) {
		return XUI_OK;
	}
	tRect = xuiInternalSnapRect(tRect);
	fLeft = tRect.fX;
	fTop = tRect.fY;
	fRight = tRect.fX + tRect.fW - 1.0f;
	fBottom = tRect.fY + tRect.fH - 1.0f;
	if ( fRight < fLeft ) fRight = fLeft;
	if ( fBottom < fTop ) fBottom = fTop;
	fWidth = fRight - fLeft + 1.0f;
	fHeight = fBottom - fTop + 1.0f;

	iRet = XUI_OK;
	if ( bTop ) iRet = __xuiAccordionDrawFill(pDraw, (xui_rect_t){fLeft, fTop, fWidth, 1.0f}, iColor);
	if ( (iRet == XUI_OK) && bRight ) iRet = __xuiAccordionDrawFill(pDraw, (xui_rect_t){fRight, fTop, 1.0f, fHeight}, iColor);
	if ( (iRet == XUI_OK) && bBottom ) iRet = __xuiAccordionDrawFill(pDraw, (xui_rect_t){fLeft, fBottom, fWidth, 1.0f}, iColor);
	if ( (iRet == XUI_OK) && bLeft ) iRet = __xuiAccordionDrawFill(pDraw, (xui_rect_t){fLeft, fTop, 1.0f, fHeight}, iColor);
	return iRet;
}

static int __xuiAccordionDrawRectLines(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	return __xuiAccordionDrawRectSideLines(pDraw, tRect, iColor, 1, 1, 1, 1);
}

static int __xuiAccordionDrawExpandedHeader(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iFill, uint32_t iBorder)
{
	int iRet;

	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	iRet = __xuiAccordionDrawFill(pDraw, tRect, iFill);
	if ( (iRet != XUI_OK) || (__xuiAccordionAlpha(iBorder) == 0) ) {
		return iRet;
	}
	return __xuiAccordionDrawRectSideLines(pDraw, tRect, iBorder, 1, 1, 0, 1);
}

static int __xuiAccordionDrawExpandedIndicator(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iIndicator)
{
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	return __xuiAccordionDrawFill(pDraw, (xui_rect_t){0.0f, 0.0f, 3.0f, tRect.fH}, iIndicator);
}

static int __xuiAccordionDrawTriangle(xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	int iRet;

	if ( __xuiAccordionAlpha(iColor) == 0 ) {
		return XUI_OK;
	}
	if ((pDraw != NULL)) {
		return xuiInternalDrawTriangleFill(pDraw, tA, tB, tC, iColor);
	}
	iRet = __xuiAccordionDrawLine(pDraw, tA.fX, tA.fY, tB.fX, tB.fY, iColor);
	if ( iRet == XUI_OK ) iRet = __xuiAccordionDrawLine(pDraw, tB.fX, tB.fY, tC.fX, tC.fY, iColor);
	if ( iRet == XUI_OK ) iRet = __xuiAccordionDrawLine(pDraw, tC.fX, tC.fY, tA.fX, tA.fY, iColor);
	return iRet;
}

static int __xuiAccordionDrawText(xui_draw_context pDraw, xui_font pFont, const char* sText, xui_rect_t tRect, uint32_t iColor)
{
	if ( (sText == NULL) || (*sText == 0) || (pFont == NULL) ) {
		return XUI_OK;
	}
	if ((pDraw == NULL)) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (__xuiAccordionAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return xuiInternalDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, xuiInternalSnapRect(tRect), iColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
}

static void __xuiAccordionDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiAccordionInvalidateSection(const xui_accordion_section_t* pSection, uint32_t iFlags)
{
	int iRet;

	if ( pSection == NULL ) {
		return XUI_OK;
	}
	iRet = XUI_OK;
	if ( pSection->pSection != NULL ) iRet = xuiWidgetInvalidate(pSection->pSection, iFlags);
	if ( iRet == XUI_OK && pSection->pHeader != NULL ) iRet = xuiWidgetInvalidate(pSection->pHeader, iFlags);
	if ( iRet == XUI_OK && pSection->pClient != NULL ) iRet = xuiWidgetInvalidate(pSection->pClient, iFlags);
	if ( iRet != XUI_OK ) return iRet;
	return XUI_OK;
}

static int __xuiAccordionInvalidateHeader(const xui_accordion_data_t* pData, int iIndex,
	uint32_t iFlags)
{
	if ( pData == NULL || iIndex < 0 || iIndex >= pData->iSectionCount ||
	     pData->arrSections[iIndex].pHeader == NULL ) return XUI_OK;
	return xuiWidgetInvalidate(pData->arrSections[iIndex].pHeader, iFlags);
}

static int __xuiAccordionInvalidateHeaders(const xui_accordion_data_t* pData,
	uint32_t iFlags)
{
	int iRet;
	int i;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0; i < pData->iSectionCount; i++ ) {
		iRet = __xuiAccordionInvalidateHeader(pData, i, iFlags);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiAccordionInvalidateVisuals(xui_widget pAccordion,
	const xui_accordion_data_t* pData, uint32_t iFlags)
{
	int iRet;
	int i;

	if ( pAccordion == NULL || pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiWidgetInvalidate(pAccordion, iFlags);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < pData->iSectionCount; i++ ) {
		iRet = __xuiAccordionInvalidateHeader(pData, i, iFlags);
		if ( iRet == XUI_OK && pData->arrSections[i].pClient != NULL ) {
			iRet = xuiWidgetInvalidate(pData->arrSections[i].pClient, iFlags);
		}
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiAccordionInvalidateAll(xui_widget pAccordion, xui_accordion_data_t* pData, uint32_t iFlags)
{
	int i;

	if ( (pAccordion == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	int iRet;

	iRet = xuiWidgetInvalidate(pAccordion, iFlags);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < pData->iSectionCount; i++ ) {
		iRet = __xuiAccordionInvalidateSection(&pData->arrSections[i], iFlags);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiAccordionHeaderIndex(const xui_accordion_data_t* pData, xui_widget pHeader)
{
	int i;

	if ( pData == NULL ) {
		return -1;
	}
	for ( i = 0; i < pData->iSectionCount; i++ ) {
		if ( pData->arrSections[i].pHeader == pHeader ) {
			return i;
		}
	}
	return -1;
}

static int __xuiAccordionClientIndex(const xui_accordion_data_t* pData, xui_widget pClient)
{
	int i;

	if ( pData == NULL ) {
		return -1;
	}
	for ( i = 0; i < pData->iSectionCount; i++ ) {
		if ( pData->arrSections[i].pClient == pClient ) {
			return i;
		}
	}
	return -1;
}

static int __xuiAccordionSectionEnabled(const xui_accordion_data_t* pData, int iIndex)
{
	return (pData != NULL) &&
	       (iIndex >= 0) &&
	       (iIndex < pData->iSectionCount) &&
	       (pData->arrSections[iIndex].bEnabled != 0);
}

static int __xuiAccordionFirstEnabled(const xui_accordion_data_t* pData)
{
	int i;

	if ( pData == NULL ) return -1;
	for ( i = 0; i < pData->iSectionCount; i++ ) {
		if ( __xuiAccordionSectionEnabled(pData, i) ) {
			return i;
		}
	}
	return -1;
}

static int __xuiAccordionLastEnabled(const xui_accordion_data_t* pData)
{
	int i;

	if ( pData == NULL ) return -1;
	for ( i = pData->iSectionCount - 1; i >= 0; i-- ) {
		if ( __xuiAccordionSectionEnabled(pData, i) ) {
			return i;
		}
	}
	return -1;
}

static int __xuiAccordionStepEnabled(const xui_accordion_data_t* pData, int iStart, int iStep)
{
	int i;
	int iFallback;

	if ( (pData == NULL) || (pData->iSectionCount <= 0) ) {
		return -1;
	}
	iFallback = (iStep >= 0) ? __xuiAccordionFirstEnabled(pData) : __xuiAccordionLastEnabled(pData);
	if ( iFallback < 0 ) {
		return -1;
	}
	if ( (iStart < 0) || (iStart >= pData->iSectionCount) ) {
		return iFallback;
	}
	for ( i = iStart + ((iStep >= 0) ? 1 : -1); (i >= 0) && (i < pData->iSectionCount); i += (iStep >= 0) ? 1 : -1 ) {
		if ( __xuiAccordionSectionEnabled(pData, i) ) {
			return i;
		}
	}
	return iFallback;
}

static void __xuiAccordionSelectionChanged(xui_widget pAccordion, xui_accordion_data_t* pData)
{
	xuiInternalAccessibilityQueue(pAccordion, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	if ( xuiGetFocusWidget(xuiWidgetGetContext(pAccordion)) == pAccordion ) {
		pData->bRevealPending = 1;
		xuiInternalAccessibilityQueue(pAccordion, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	}
}

static void __xuiAccordionPublishExpansion(xui_widget pAccordion, xui_accordion_data_t* pData)
{
	int bChanged = 0;
#if defined(_WIN32)
	xui_context pContext = xuiWidgetGetContext(pAccordion);
	uint64_t arrChanged[XUI_ACCORDION_SECTION_CAPACITY];
	int iChangedCount = 0;
#endif

	for ( int i = 0; i < pData->iSectionCount; i++ ) {
		xui_accordion_section_t* pSection = &pData->arrSections[i];
		if ( pSection->bAccessibleExpanded == pSection->bExpanded ) continue;
		pSection->bAccessibleExpanded = pSection->bExpanded;
		bChanged = 1;
#if defined(_WIN32)
		arrChanged[iChangedCount++] = pSection->iAccessibleId;
#endif
	}
	if ( !bChanged ) return;
	xuiInternalAccessibilityQueue(pAccordion, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
#if defined(_WIN32)
	if ( !xuiInternalNativeAccessibilityListening(pContext) ) return;
	/* The deferred queue addresses the root; native ExpandCollapse lives on the
	 * virtual headers. Publish their committed IDs without inline app callbacks. */
	const int iChangeCount = pData->iChangeCount;
	for ( int i = 0; i < iChangedCount && __xuiAccordionGetData(pAccordion) == pData &&
	      !xuiInternalContextDestroyPending(pContext) && pData->iChangeCount == iChangeCount &&
	      xuiWidgetGetEffectiveVisible(pAccordion) && xuiWidgetIsAttachedToContext(pAccordion); i++ ) {
		const xui_accessibility_event_t tEvent = {sizeof(tEvent), XUI_ACCESSIBLE_EVENT_STATE_CHANGED,
			arrChanged[i], xuiWidgetGetAccessibilityRevision(pAccordion)};
		xuiInternalNativeAccessibilityNotify(pContext, pAccordion, &tEvent);
	}
#endif
}

static int __xuiAccordionCancelPress(xui_widget pAccordion, xui_accordion_data_t* pData);

static int __xuiAccordionSetSelected(xui_widget pAccordion, xui_accordion_data_t* pData, int iIndex)
{
	int iOld;
	int iRet;

	if ( (pAccordion == NULL) || (pData == NULL) ||
	     (iIndex < -1) || (iIndex >= pData->iSectionCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iIndex >= 0 && !__xuiAccordionSectionEnabled(pData, iIndex) ) return XUI_ERROR_INVALID_STATE;
	if ( pData->iSelected == iIndex ) return XUI_OK;
	if ( pData->tPointerOwner.bActive && pData->iActiveIndex != iIndex ) {
		xui_widget pHeader = iIndex >= 0 ? pData->arrSections[iIndex].pHeader : NULL;
		iRet = __xuiAccordionCancelPress(pAccordion, pData);
		if ( iRet != XUI_OK || __xuiAccordionGetData(pAccordion) != pData ) return iRet;
		if ( pHeader != NULL ) {
			iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
			if ( !__xuiAccordionSectionEnabled(pData, iIndex) ) return XUI_OK;
		}
		if ( pData->iSelected == iIndex ) return XUI_OK;
	}
	iOld = pData->iSelected;
	pData->iSelected = iIndex;
	iRet = __xuiAccordionInvalidateHeader(pData, iOld,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = __xuiAccordionInvalidateHeader(pData, iIndex,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iSelected = iOld;
		(void)__xuiAccordionInvalidateHeader(pData, iOld,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		(void)__xuiAccordionInvalidateHeader(pData, iIndex,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		return iRet;
	}
	__xuiAccordionSelectionChanged(pAccordion, pData);
	return XUI_OK;
}

static int __xuiAccordionSectionStillAt(xui_widget pAccordion, const xui_accordion_data_t* pData,
	int iIndex, xui_widget pHeader)
{
	return pData != NULL && iIndex >= 0 && __xuiAccordionGetData(pAccordion) == pData &&
		iIndex < pData->iSectionCount &&
		pData->arrSections[iIndex].pHeader == pHeader;
}

static int __xuiAccordionSyncSections(xui_widget pAccordion, xui_accordion_data_t* pData)
{
	int iRet;
	int i;

	if ( (pAccordion == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	for ( i = 0; i < pData->iSectionCount; i++ ) {
		xui_accordion_section_t* pSection = &pData->arrSections[i];
		xui_widget pHeader = pSection->pHeader;
		/* Visibility and enable changes can run blur/capture handlers inline. */
		if ( pSection->pSection != NULL ) {
			iRet = xuiWidgetSetVisible(pSection->pSection, 1);
			if ( iRet != XUI_OK || !__xuiAccordionSectionStillAt(pAccordion, pData, i, pHeader) ) return iRet;
			iRet = xuiWidgetSetEnabled(pSection->pSection, pSection->bEnabled);
			if ( iRet != XUI_OK || !__xuiAccordionSectionStillAt(pAccordion, pData, i, pHeader) ) return iRet;
		}
		if ( pHeader != NULL ) {
			iRet = xuiWidgetSetEnabled(pHeader, pSection->bEnabled);
			if ( iRet != XUI_OK || !__xuiAccordionSectionStillAt(pAccordion, pData, i, pHeader) ) return iRet;
		}
		if ( pSection->pClient != NULL ) {
			iRet = xuiWidgetSetVisible(pSection->pClient, pSection->bExpanded);
			if ( iRet != XUI_OK || !__xuiAccordionSectionStillAt(pAccordion, pData, i, pHeader) ) return iRet;
			iRet = xuiWidgetSetEnabled(pSection->pClient, pSection->bEnabled);
			if ( iRet != XUI_OK || !__xuiAccordionSectionStillAt(pAccordion, pData, i, pHeader) ) return iRet;
		}
	}
	return __xuiAccordionInvalidateAll(pAccordion, pData,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiAccordionHasChildFocus(xui_widget pAccordion, xui_context pContext)
{
	xui_widget pFocus = xuiGetFocusWidget(pContext);
	return pFocus != pAccordion && __xuiAccordionContains(pAccordion, pFocus);
}

static int __xuiAccordionFinishMutation(xui_widget pAccordion, xui_accordion_data_t* pData,
	int bHadChildFocus)
{
	xui_context pContext = xuiWidgetGetContext(pAccordion);
	xui_widget pFocus = xuiGetFocusWidget(pContext);
	if ( pFocus == pAccordion ) pData->bRevealPending = 1;
	/* A blur handler that moved focus elsewhere owns that focus decision. */
	if ( bHadChildFocus && pFocus == NULL && __xuiAccordionFirstEnabled(pData) >= 0 &&
	     xuiInternalInputFocusAllowed(pContext, pAccordion) ) {
		return xuiSetFocusWidget(pContext, pAccordion);
	}
	return XUI_OK;
}

static int __xuiAccordionSetHover(xui_widget pAccordion, xui_accordion_data_t* pData, int iIndex)
{
	int iOld;
	int iRet;

	if ( (pAccordion == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iIndex == pData->iHoverIndex ) {
		return XUI_OK;
	}
	iOld = pData->iHoverIndex;
	pData->iHoverIndex = iIndex;
	iRet = __xuiAccordionInvalidateHeader(pData, iOld,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = __xuiAccordionInvalidateHeader(pData, iIndex,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iHoverIndex = iOld;
		(void)__xuiAccordionInvalidateHeader(pData, iOld,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		(void)__xuiAccordionInvalidateHeader(pData, iIndex,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		return iRet;
	}
	return XUI_OK;
}

static int __xuiAccordionSetActive(xui_widget pAccordion, xui_accordion_data_t* pData, int iIndex)
{
	int iOld;
	int iRet;

	if ( (pAccordion == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iIndex == pData->iActiveIndex ) {
		return XUI_OK;
	}
	iOld = pData->iActiveIndex;
	pData->iActiveIndex = iIndex;
	iRet = __xuiAccordionInvalidateHeader(pData, iOld,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = __xuiAccordionInvalidateHeader(pData, iIndex,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iActiveIndex = iOld;
		(void)__xuiAccordionInvalidateHeader(pData, iOld,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		(void)__xuiAccordionInvalidateHeader(pData, iIndex,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		return iRet;
	}
	return XUI_OK;
}

static int __xuiAccordionCancelPress(xui_widget pAccordion, xui_accordion_data_t* pData)
{
	xui_context pContext;
	xui_widget pHeader;
	xui_pointer_owner_t tOwner;
	int iOldActive;
	int iRet;
	int iRelease;

	if ( (pAccordion == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pAccordion);
	iOldActive = pData->iActiveIndex;
	pHeader = iOldActive >= 0 && iOldActive < pData->iSectionCount ?
		pData->arrSections[iOldActive].pHeader : NULL;
	tOwner = pData->tPointerOwner;
	pData->tPointerOwner = (xui_pointer_owner_t){.iPointerType = XUI_POINTER_TYPE_MOUSE};
	pData->iActiveIndex = -1;
	iRet = __xuiAccordionInvalidateHeader(pData, iOldActive,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	iRelease = xuiInternalPointerOwnerCancel(pContext, pHeader, &tOwner);
	return iRet == XUI_OK ? iRelease : iRet;
}

static int __xuiAccordionSetExpandedInternal(xui_widget pAccordion, xui_accordion_data_t* pData, int iIndex, int bExpanded, int bNotify)
{
	xui_widget pHeader;
	xui_widget pOldFocus;
	struct {
		xui_widget pHeader;
		int bExpanded;
	} arrBefore[XUI_ACCORDION_SECTION_CAPACITY];
	int iOldSectionCount;
	int iOldMode;
	int iOldSelected;
	int iOldChangeCount;
	int iAppliedChangeCount;
	int iAppliedSelected;
	int iId;
	int iRet;
	int i;
	int bChanged;
	int bSelectionChanged;
	int bHadChildFocus;
	int bCollapsedFocusedClient;

	if ( (pAccordion == NULL) || (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pHeader = pData->arrSections[iIndex].pHeader;
	bExpanded = bExpanded ? 1 : 0;
	if ( bNotify && pData->tPointerOwner.bActive ) {
		iRet = __xuiAccordionCancelPress(pAccordion, pData);
		if ( iRet != XUI_OK || __xuiAccordionGetData(pAccordion) != pData ) return iRet;
		iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
		if ( !__xuiAccordionSectionEnabled(pData, iIndex) ) return XUI_OK;
	}
	pOldFocus = xuiGetFocusWidget(xuiWidgetGetContext(pAccordion));
	bHadChildFocus = pOldFocus != pAccordion && __xuiAccordionContains(pAccordion, pOldFocus);
	bCollapsedFocusedClient = !bExpanded && pData->arrSections[iIndex].bExpanded &&
		__xuiAccordionContains(pData->arrSections[iIndex].pClient, pOldFocus);
	iOldSectionCount = pData->iSectionCount;
	iOldMode = pData->iMode;
	for ( i = 0; i < iOldSectionCount; i++ ) {
		arrBefore[i].pHeader = pData->arrSections[i].pHeader;
		arrBefore[i].bExpanded = pData->arrSections[i].bExpanded;
	}
	iOldSelected = pData->iSelected;
	iOldChangeCount = pData->iChangeCount;
	bChanged = 0;
	if ( (pData->iMode == XUI_ACCORDION_MODE_SINGLE) && bExpanded ) {
		for ( i = 0; i < pData->iSectionCount; i++ ) {
			if ( (i != iIndex) && pData->arrSections[i].bExpanded ) {
				pData->arrSections[i].bExpanded = 0;
				bChanged = 1;
			}
		}
	}
	if ( pData->arrSections[iIndex].bExpanded != bExpanded ) {
		pData->arrSections[iIndex].bExpanded = bExpanded;
		bChanged = 1;
	}
	if ( bExpanded && __xuiAccordionSectionEnabled(pData, iIndex) ) {
		pData->iSelected = iIndex;
	}
	iAppliedSelected = pData->iSelected;
	bSelectionChanged = pData->iSelected != iOldSelected;
	if ( !bChanged && !bSelectionChanged ) return XUI_OK;
	if ( bChanged ) __xuiAccordionChange(pData);
	iAppliedChangeCount = pData->iChangeCount;
	iRet = __xuiAccordionSyncSections(pAccordion, pData);
	if ( __xuiAccordionGetData(pAccordion) != pData ) return iRet;
	if ( iRet != XUI_OK ) {
		/* A nested mutation owns its newer state, even if outer sync failed. */
		if ( pData->iSectionCount != iOldSectionCount || pData->iMode != iOldMode ||
		     pData->iSelected != iAppliedSelected ||
		     pData->iChangeCount != iAppliedChangeCount ) return iRet;
		for ( i = 0; i < iOldSectionCount; i++ ) {
			int bApplied = i == iIndex ? bExpanded :
				(bExpanded && iOldMode == XUI_ACCORDION_MODE_SINGLE ? 0 : arrBefore[i].bExpanded);
			if ( pData->arrSections[i].pHeader != arrBefore[i].pHeader ||
			     pData->arrSections[i].bExpanded != bApplied ) return iRet;
		}
		for ( i = 0; i < iOldSectionCount; i++ ) pData->arrSections[i].bExpanded = arrBefore[i].bExpanded;
		pData->iSelected = iOldSelected;
		pData->iChangeCount = iOldChangeCount;
		(void)__xuiAccordionSyncSections(pAccordion, pData);
		return iRet;
	}
	if ( bChanged ) xuiInternalAccessibilityQueue(pAccordion, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	if ( bSelectionChanged ) __xuiAccordionSelectionChanged(pAccordion, pData);
	if ( bCollapsedFocusedClient && pData->iChangeCount == iAppliedChangeCount &&
	     pData->iSelected == iAppliedSelected && xuiGetFocusWidget(xuiWidgetGetContext(pAccordion)) == NULL &&
	     __xuiAccordionSectionEnabled(pData, iIndex) ) {
		iRet = __xuiAccordionSetSelected(pAccordion, pData, iIndex);
		if ( iRet != XUI_OK ) return iRet;
	}
	iRet = __xuiAccordionFinishMutation(pAccordion, pData, bHadChildFocus);
	if ( bChanged && __xuiAccordionGetData(pAccordion) == pData ) __xuiAccordionPublishExpansion(pAccordion, pData);
	if ( iRet != XUI_OK || __xuiAccordionGetData(pAccordion) != pData ) return iRet;
	if ( bChanged && bNotify && pData->onSelect != NULL ) {
		iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
		if ( iIndex >= 0 && pData->arrSections[iIndex].bExpanded == bExpanded ) {
			iId = pData->arrSections[iIndex].iId;
			XUI_INTERNAL_CALLBACK_VOID(pAccordion, pData->onSelect, xui_accordion_select_proc,
				pData->pSelectUser, pAccordion, iIndex, iId);
		}
	}
	return XUI_OK;
}

static int __xuiAccordionClickSection(xui_widget pAccordion, xui_accordion_data_t* pData, int iIndex)
{
	if ( !__xuiAccordionSectionEnabled(pData, iIndex) ) {
		return XUI_OK;
	}
	return __xuiAccordionSetExpandedInternal(pAccordion, pData, iIndex, !pData->arrSections[iIndex].bExpanded, 1);
}

static int __xuiAccordionHeaderEvent(xui_widget pHeader, const xui_event_t* pEvent, void* pUser)
{
	xui_widget pAccordion;
	xui_context pContext;
	xui_accordion_data_t* pData;
	int iIndex;
	int iRet;
	int bActivate;

	pAccordion = (xui_widget)pUser;
	pData = __xuiAccordionGetData(pAccordion);
	if ( (pHeader == NULL) || (pEvent == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
	if ( iIndex < 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pAccordion);

	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_MOVE:
		if ( __xuiAccordionSectionEnabled(pData, iIndex) && __xuiAccordionContains(pHeader,
			pEvent->iType == XUI_EVENT_POINTER_ENTER ? pEvent->pTarget : pEvent->pRelated) ) {
			iRet = __xuiAccordionSetHover(pAccordion, pData, iIndex);
		} else if ( pData->iHoverIndex == iIndex ) {
			iRet = __xuiAccordionSetHover(pAccordion, pData, -1);
		} else {
			iRet = XUI_OK;
		}
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_LEAVE:
		if ( pData->iHoverIndex == iIndex ) {
			iRet = __xuiAccordionSetHover(pAccordion, pData, -1);
			if ( iRet != XUI_OK ) return iRet;
		}
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_DOWN:
		if ( (pEvent->iButton == XUI_POINTER_BUTTON_LEFT) && __xuiAccordionSectionEnabled(pData, iIndex) ) {
			if ( pData->tPointerOwner.bActive ) {
				return xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ?
					XUI_EVENT_DISPATCH_STOP : XUI_OK;
			}
			iRet = xuiSetFocusWidget(pContext, pAccordion);
			if ( iRet != XUI_OK ) return iRet;
			pData = __xuiAccordionGetData(pAccordion);
			iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
			if ( !__xuiAccordionSectionEnabled(pData, iIndex) ||
			     !xuiWidgetGetEffectiveEnabled(pHeader) || !xuiWidgetGetEffectiveVisible(pHeader) ||
			     pData->tPointerOwner.bActive ) return XUI_EVENT_DISPATCH_STOP;
			iRet = __xuiAccordionSetSelected(pAccordion, pData, iIndex);
			if ( iRet != XUI_OK ) return iRet;
			iRet = __xuiAccordionSetActive(pAccordion, pData, iIndex);
			if ( iRet != XUI_OK ) return iRet;
			iRet = xuiInternalPointerOwnerBegin(pContext, pHeader, pEvent, &pData->tPointerOwner);
			if ( iRet != XUI_OK ) {
				(void)__xuiAccordionSetActive(pAccordion, pData, -1);
				return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_UP:
		if ( (pEvent->iButton == XUI_POINTER_BUTTON_LEFT) &&
		     pData->iActiveIndex == iIndex &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
			/* Capture routes this event to the header even if a different widget was hit. */
			bActivate = xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) == pHeader &&
				__xuiAccordionContains(pHeader, pEvent->pRelated);
			iRet = __xuiAccordionCancelPress(pAccordion, pData);
			if ( iRet != XUI_OK ) return iRet;
			pData = __xuiAccordionGetData(pAccordion);
			iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
			if ( bActivate && iIndex >= 0 ) {
				iRet = __xuiAccordionClickSection(pAccordion, pData, iIndex);
				if ( iRet != XUI_OK ) return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( pData->iActiveIndex == iIndex &&
		     xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) ) {
			iRet = __xuiAccordionSetActive(pAccordion, pData, -1);
			if ( iRet != XUI_OK ) return iRet;
		}
		return XUI_EVENT_DISPATCH_STOP;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiAccordionEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_accordion_data_t* pData;
	int iNext;
	int iRet;

	(void)pUser;
	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_KEY_DOWN:
		if ( pEvent->pTarget != pWidget ||
		     pEvent->iPhase != XUI_EVENT_PHASE_TARGET ) {
			return XUI_OK;
		}
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			return XUI_OK;
		}
		if ( pEvent->iKey == XUI_KEY_ESCAPE ) {
			if ( !pData->tPointerOwner.bActive && pData->iActiveIndex < 0 ) {
				return XUI_OK;
			}
			iRet = __xuiAccordionCancelPress(pWidget, pData);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		if ( (pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT)) != 0u ) {
			return XUI_OK;
		}
		if ( pEvent->iKey == XUI_KEY_DOWN ) {
			iNext = __xuiAccordionStepEnabled(pData, pData->iSelected, 1);
			if ( iNext >= 0 ) {
				iRet = __xuiAccordionSetSelected(pWidget, pData, iNext);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
		} else if ( pEvent->iKey == XUI_KEY_UP ) {
			iNext = __xuiAccordionStepEnabled(pData, pData->iSelected, -1);
			if ( iNext >= 0 ) {
				iRet = __xuiAccordionSetSelected(pWidget, pData, iNext);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
		} else if ( pEvent->iKey == XUI_KEY_HOME ) {
			iNext = __xuiAccordionFirstEnabled(pData);
			if ( iNext >= 0 ) {
				iRet = __xuiAccordionSetSelected(pWidget, pData, iNext);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
		} else if ( pEvent->iKey == XUI_KEY_END ) {
			iNext = __xuiAccordionLastEnabled(pData);
			if ( iNext >= 0 ) {
				iRet = __xuiAccordionSetSelected(pWidget, pData, iNext);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
		} else if ( (pEvent->iKey == XUI_KEY_RIGHT) || (pEvent->iKey == XUI_KEY_LEFT) ) {
			iNext = pData->iSelected;
			if ( (iNext < 0) || !__xuiAccordionSectionEnabled(pData, iNext) ) {
				iNext = __xuiAccordionFirstEnabled(pData);
			}
			if ( iNext >= 0 ) {
				iRet = __xuiAccordionSetSelected(pWidget, pData, iNext);
				if ( iRet != XUI_OK ) return iRet;
				pData = __xuiAccordionGetData(pWidget);
				if ( pData == NULL ) return XUI_EVENT_DISPATCH_STOP;
				iRet = __xuiAccordionSetExpandedInternal(pWidget, pData, iNext,
					pEvent->iKey == XUI_KEY_RIGHT, 1);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
		} else if ( (pEvent->iKey == XUI_KEY_SPACE) || (pEvent->iKey == XUI_KEY_ENTER) ) {
			iNext = pData->iSelected;
			if ( (iNext < 0) || (iNext >= pData->iSectionCount) || !__xuiAccordionSectionEnabled(pData, iNext) ) {
				iNext = __xuiAccordionFirstEnabled(pData);
			}
			if ( iNext >= 0 ) {
				if ( pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT ) return XUI_EVENT_DISPATCH_STOP;
				iRet = __xuiAccordionClickSection(pWidget, pData, iNext);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		break;
	case XUI_EVENT_FOCUS:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		if ( pData->iSelected < 0 ) {
			iRet = __xuiAccordionSetSelected(pWidget, pData, __xuiAccordionFirstEnabled(pData));
			if ( iRet != XUI_OK ) return iRet;
		}
		pData->bRevealPending = 1;
		iRet = __xuiAccordionInvalidateHeader(pData, pData->iSelected,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			iRet = __xuiAccordionSetHover(pWidget, pData, -1);
			if ( iRet != XUI_OK ) return iRet;
			iRet = __xuiAccordionCancelPress(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
		}
		pData = __xuiAccordionGetData(pWidget);
		if ( pData == NULL ) return XUI_EVENT_DISPATCH_STOP;
		iRet = __xuiAccordionInvalidateHeaders(pData,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_BLUR:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		pData->bRevealPending = 0;
		iRet = __xuiAccordionCancelPress(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		pData = __xuiAccordionGetData(pWidget);
		if ( pData == NULL ) return XUI_EVENT_DISPATCH_STOP;
		iRet = __xuiAccordionInvalidateHeader(pData, pData->iSelected,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
		return XUI_EVENT_DISPATCH_STOP;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiAccordionHeaderRender(xui_widget pHeader, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_widget pAccordion;
	xui_accordion_data_t* pData;
	xui_accordion_resolved_t tResolved;
	xui_accordion_section_t* pSection;
	xui_rect_t tRect;
	xui_rect_t tArrow;
	xui_rect_t tText;
	uint32_t iFill;
	uint32_t iText;
	uint32_t iIndicator;
	int iIndex;
	int bEnabled;
	int iRet;

	(void)iStateId;
	pAccordion = (xui_widget)pUser;
	pData = __xuiAccordionGetData(pAccordion);
	if ( (pHeader == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
	if ( iIndex < 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSection = &pData->arrSections[iIndex];
	__xuiAccordionResolve(pAccordion, pData, &tResolved);
	tRect = xuiWidgetGetRect(pHeader);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	iFill = tResolved.iHeaderColor;
	iText = tResolved.iTextColor;
	bEnabled = xuiWidgetGetEffectiveEnabled(pHeader) && pSection->bEnabled;
	if ( !bEnabled ) {
		iText = tResolved.iDisabledTextColor;
	} else if ( pData->iActiveIndex == iIndex ) {
		iFill = tResolved.iHoverColor;
	} else if ( pSection->bExpanded ) {
		iFill = tResolved.iExpandedColor;
		iText = tResolved.iActiveTextColor;
	} else if ( pData->iHoverIndex == iIndex ) {
		iFill = tResolved.iHoverColor;
	}
	float fRadius = xuiInternalStyleRadius(pAccordion, "accordion.header.radius", pData->fHeaderRadius);
	/* The expanded header and client share a straight seam. Extend the
	 * lower arc past the header cache and the upper arc past the client. */
	xui_rect_t tHeader = tRect;
	if ( fRadius != 0 ) {
		fRadius = xuiInternalBoxRadius(tRect, fRadius);
		if ( pSection->bExpanded ) tHeader.fH += fRadius;
		iRet = xuiInternalDrawBox(pDraw, tHeader, fRadius, iFill, 1, tResolved.iBorderColor);
	} else if ( pSection->bExpanded ) {
		iRet = __xuiAccordionDrawExpandedHeader(pDraw, tRect, iFill, tResolved.iBorderColor);
	} else {
		iRet = __xuiAccordionDrawRectFill(pDraw, tRect, iFill);
		if ( iRet == XUI_OK ) iRet = __xuiAccordionDrawRectStroke(pDraw, tRect, tResolved.iBorderColor);
	}
	if ( (iRet == XUI_OK) && bEnabled && pSection->bExpanded ) {
		iIndicator = tResolved.iIndicatorColor;
		iRet = fRadius == 0 ? __xuiAccordionDrawExpandedIndicator(pDraw, tRect, iIndicator) :
			xuiInternalFillBoxPart(pDraw, tHeader, (xui_rect_t){0, 0, 3, tRect.fH}, fRadius, iIndicator);
	}
	if ( iRet == XUI_OK && bEnabled && pData->iSelected == iIndex &&
	     xuiGetFocusWidget(xuiWidgetGetContext(pAccordion)) == pAccordion &&
	     tRect.fW > 4.0f && tRect.fH > 4.0f ) {
		xui_rect_t tFocus = xuiInternalInsetRect(tRect, 2);
		iRet = fRadius == 0 ? __xuiAccordionDrawRectStroke(pDraw, tFocus, tResolved.iIndicatorColor) :
			xuiInternalDrawBox(pDraw, tFocus, xuiInternalInsetRadius(tRect, fRadius, 2), 0, 1, tResolved.iIndicatorColor);
	}
	if ( iRet != XUI_OK ) return iRet;
	tArrow = (xui_rect_t){8.0f, (tRect.fH - 12.0f) * 0.5f, 12.0f, 12.0f};
	tText = (xui_rect_t){28.0f, 0.0f, __xuiAccordionMaxFloat(0.0f, tRect.fW - 36.0f), tRect.fH};
	pSection->tArrowRect = (xui_rect_t){pSection->tHeaderRect.fX + tArrow.fX, pSection->tHeaderRect.fY + tArrow.fY, tArrow.fW, tArrow.fH};
	pSection->tTextRect = (xui_rect_t){pSection->tHeaderRect.fX + tText.fX, pSection->tHeaderRect.fY + tText.fY, tText.fW, tText.fH};
	if ( pSection->bExpanded ) {
		iRet = __xuiAccordionDrawTriangle(pDraw,
			(xui_vec2_t){tArrow.fX + 1.0f, tArrow.fY + 4.0f},
			(xui_vec2_t){tArrow.fX + 11.0f, tArrow.fY + 4.0f},
			(xui_vec2_t){tArrow.fX + 6.0f, tArrow.fY + 9.0f},
			iText);
	} else {
		iRet = __xuiAccordionDrawTriangle(pDraw,
			(xui_vec2_t){tArrow.fX + 4.0f, tArrow.fY + 1.0f},
			(xui_vec2_t){tArrow.fX + 9.0f, tArrow.fY + 6.0f},
			(xui_vec2_t){tArrow.fX + 4.0f, tArrow.fY + 11.0f},
			iText);
	}
	if ( iRet == XUI_OK ) {
		iRet = __xuiAccordionDrawText(pDraw, tResolved.pFont, pSection->sTitle, tText, iText);
	}
	return iRet;
}

static int __xuiAccordionClientRender(xui_widget pClient, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_widget pAccordion;
	xui_accordion_data_t* pData;
	xui_accordion_resolved_t tResolved;
	xui_rect_t tRect;
	int iIndex;
	int iRet;

	(void)iStateId;
	pAccordion = (xui_widget)pUser;
	pData = __xuiAccordionGetData(pAccordion);
	if ( (pClient == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xuiAccordionClientIndex(pData, pClient);
	if ( iIndex < 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiAccordionResolve(pAccordion, pData, &tResolved);
	tRect = xuiWidgetGetRect(pClient);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	float fRadius = xuiInternalStyleRadius(pAccordion, "accordion.radius", pData->fRadius);
	if ( fRadius != 0 ) {
		fRadius = xuiInternalBoxRadius(tRect, fRadius);
		tRect.fY -= fRadius;
		tRect.fH += fRadius;
		iRet = xuiInternalDrawBox(pDraw, tRect, fRadius, tResolved.iContentColor, 1, tResolved.iBorderColor);
		if ( iRet != XUI_OK ) return iRet;
		return __xuiAccordionDrawFill(pDraw, (xui_rect_t){0, 0, tRect.fW, 1}, tResolved.iBorderColor);
	}
	iRet = __xuiAccordionDrawFill(pDraw, tRect, tResolved.iContentColor);
	if ( iRet == XUI_OK ) iRet = __xuiAccordionDrawRectLines(pDraw, tRect, tResolved.iBorderColor);
	return iRet;
}

static int __xuiAccordionCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_accordion_data_t* pData;
	xui_accordion_resolved_t tResolved;
	xui_rect_t tRect;

	(void)iStateId;
	(void)pUser;
	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiAccordionResolve(pWidget, pData, &tResolved);
	tRect = xuiWidgetGetRect(pWidget);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	float fRadius = xuiInternalStyleRadius(pWidget, "accordion.radius", pData->fRadius);
	return xuiInternalDrawBox(pDraw, tRect, fRadius, tResolved.iBackgroundColor, 0, 0);
}

static int __xuiAccordionUpdateClientPadding(xui_accordion_data_t* pData, float fContentPadding)
{
	xui_thickness_t tPadding;
	int iRet;
	int i;

	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tPadding = __xuiAccordionThickness(fContentPadding, fContentPadding, fContentPadding, fContentPadding);
	for ( i = 0; i < pData->iSectionCount; i++ ) {
		if ( pData->arrSections[i].pClient != NULL ) {
			iRet = xuiWidgetSetPadding(pData->arrSections[i].pClient, tPadding);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiAccordionContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	(void)pWidget;
	(void)pUser;
	if ( pSize == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSize->fX = 320.0f;
	pSize->fY = 0.0f;
	if ( (tConstraint.fX >= 0.0f) && (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) && (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static int __xuiAccordionPrepare(xui_widget pWidget, void* pUser)
{
	xui_accordion_data_t* pData;
	xui_accordion_resolved_t tResolved;
	int iRet;
	int i;

	(void)pUser;
	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiAccordionResolve(pWidget, pData, &tResolved);
	iRet = xuiWidgetSetGap(pWidget, tResolved.fSpacing);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < pData->iSectionCount; i++ ) {
		if ( pData->arrSections[i].pHeader != NULL ) {
			iRet = xuiWidgetSetPreferredSize(pData->arrSections[i].pHeader,
				(xui_vec2_t){0.0f, tResolved.fHeaderHeight});
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( pData->arrSections[i].pClient != NULL ) {
			iRet = xuiWidgetSetPadding(pData->arrSections[i].pClient,
				__xuiAccordionThickness(tResolved.fContentPadding, tResolved.fContentPadding,
					tResolved.fContentPadding, tResolved.fContentPadding));
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiAccordionLayoutComplete(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	xui_accordion_data_t* pData;
	xui_accordion_section_t* pSection;
	xui_rect_t tHeader;
	xui_rect_t tClient;
	float fBottom;
	int i;

	(void)pUser;
	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->fContentHeight = 0.0f;
	for ( i = 0; i < pData->iSectionCount; i++ ) {
		pSection = &pData->arrSections[i];
		pSection->tSectionRect = xuiWidgetGetRect(pSection->pSection);
		tHeader = xuiWidgetGetRect(pSection->pHeader);
		pSection->tHeaderRect = (xui_rect_t){
			pSection->tSectionRect.fX + tHeader.fX,
			pSection->tSectionRect.fY + tHeader.fY, tHeader.fW, tHeader.fH};
		if ( pSection->bExpanded ) {
			tClient = xuiWidgetGetRect(pSection->pClient);
			pSection->tClientRect = (xui_rect_t){
				pSection->tSectionRect.fX + tClient.fX,
				pSection->tSectionRect.fY + tClient.fY, tClient.fW, tClient.fH};
		} else {
			pSection->tClientRect = (xui_rect_t){
				pSection->tHeaderRect.fX,
				pSection->tHeaderRect.fY + pSection->tHeaderRect.fH,
				pSection->tHeaderRect.fW, 0.0f};
		}
		pSection->tArrowRect = (xui_rect_t){pSection->tHeaderRect.fX + 8.0f,
			pSection->tHeaderRect.fY + (pSection->tHeaderRect.fH - 12.0f) * 0.5f, 12.0f, 12.0f};
		pSection->tTextRect = (xui_rect_t){pSection->tHeaderRect.fX + 28.0f,
			pSection->tHeaderRect.fY, __xuiAccordionMaxFloat(0.0f, pSection->tHeaderRect.fW - 36.0f),
			pSection->tHeaderRect.fH};
		fBottom = pSection->tSectionRect.fY + pSection->tSectionRect.fH - tContentRect.fY;
		if ( fBottom > pData->fContentHeight ) pData->fContentHeight = fBottom;
	}
	return XUI_OK;
}

#if XUI_ENABLE_SCROLL_VIEW
static int __xuiAccordionRevealCurrent(xui_widget pWidget, xui_context pContext,
	const xui_accordion_data_t* pData, xui_widget pHeader)
{
	return !xuiInternalContextDestroyPending(pContext) && __xuiAccordionGetData(pWidget) == pData &&
		xuiGetFocusWidget(pContext) == pWidget && __xuiAccordionSectionEnabled(pData, pData->iSelected) &&
		pData->arrSections[pData->iSelected].pHeader == pHeader && xuiWidgetGetEffectiveVisible(pHeader);
}

static int __xuiAccordionUpdate(xui_widget pWidget, float fDelta, void* pUser)
{
	xui_accordion_data_t* pData = __xuiAccordionGetData(pWidget);
	xui_context pContext;
	xui_widget_type pScrollType;
	xui_widget pHeader;
	xui_widget pAncestor;
	int bLayoutReady = 0;
	int iRet;

	(void)fDelta;
	(void)pUser;
	if ( pData == NULL || !pData->bRevealPending ) return XUI_OK;
	pData->bRevealPending = 0;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !__xuiAccordionSectionEnabled(pData, pData->iSelected) ) return XUI_OK;
	pHeader = pData->arrSections[pData->iSelected].pHeader;
	pScrollType = xuiWidgetFindType(pContext, "scrollview");
	if ( pScrollType == NULL || !__xuiAccordionRevealCurrent(pWidget, pContext, pData, pHeader) ) return XUI_OK;
	/* Use the post-mutation geometry and reveal inside nested viewports first. */
	for ( pAncestor = xuiWidgetGetParent(pWidget); pAncestor != NULL; pAncestor = xuiWidgetGetParent(pAncestor) ) {
		if ( !xuiWidgetIsType(pAncestor, pScrollType) ||
		     !__xuiAccordionContains(xuiScrollViewGetContentWidget(pAncestor), pHeader) ) continue;
		if ( !bLayoutReady ) {
			iRet = xuiInternalEnsureLayout(pContext);
			if ( iRet != XUI_OK || !__xuiAccordionRevealCurrent(pWidget, pContext, pData, pHeader) ) return iRet;
			bLayoutReady = 1;
			if ( !__xuiAccordionContains(xuiScrollViewGetContentWidget(pAncestor), pHeader) ) continue;
		}
		iRet = xuiScrollViewEnsureChildVisible(pAncestor, pHeader);
		if ( iRet != XUI_OK || !__xuiAccordionRevealCurrent(pWidget, pContext, pData, pHeader) ) return iRet;
	}
	return XUI_OK;
}
#endif

static void __xuiAccordionDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_COLUMN;
	pLayout->iWidthMode = XUI_SIZE_FIXED;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_CLIP;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fPreferredWidth = 320.0f;
	pLayout->fPreferredHeight = 180.0f;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static int __xuiAccordionAccessibleCount(xui_widget pWidget, void* pUser)
{
	const xui_accordion_data_t* pData = (const xui_accordion_data_t*)pUser;
	(void)pWidget;
	return pData != NULL ? 1 + pData->iSectionCount : 0;
}

static int __xuiAccordionAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_accordion_data_t* pData = (xui_accordion_data_t*)pUser;
	xui_accordion_section_t* pSection;
	xui_rect_t tWorld;
	int iSection;

	if ( pData == NULL || pNode == NULL || iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iIndex == 0 ) {
		pNode->iId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
			xuiWidgetGetAccessibleName(pWidget) : "Accordion";
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		pNode->tBounds = xuiInternalWidgetVisibleWorldRect(pWidget, xuiWidgetGetWorldRect(pWidget));
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_VERTICAL;
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		}
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
		if ( pNode->tBounds.fW <= 0 || pNode->tBounds.fH <= 0 ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
		pNode->iRowCount = pData->iSectionCount;
		pNode->iColumnCount = 1;
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		return XUI_OK;
	}
	iSection = iIndex - 1;
	if ( iSection < 0 || iSection >= pData->iSectionCount ) return XUI_ERROR_INVALID_ARGUMENT;
	pSection = &pData->arrSections[iSection];
	tWorld = xuiWidgetGetWorldRect(pSection->pHeader);
	pNode->iId = pSection->iAccessibleId;
	pNode->iParentId = 1;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_BUTTON;
	pNode->sName = pSection->sTitle;
	pNode->tBounds = xuiInternalWidgetVisibleWorldRect(pSection->pHeader, tWorld);
	pNode->iRow = iSection;
	pNode->iColumn = 0;
	pNode->iRowCount = 1;
	pNode->iColumnCount = 1;
	pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_SELECTABLE |
		(pSection->bExpanded ? XUI_ACCESSIBLE_STATE_EXPANDED : XUI_ACCESSIBLE_STATE_COLLAPSED);
	if ( !pSection->bEnabled || !xuiWidgetGetEffectiveEnabled(pSection->pHeader) ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	if ( pNode->tBounds.fW <= 0 || pNode->tBounds.fH <= 0 ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	if ( pData->iSelected == iSection ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		}
	}
	pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_EXPAND) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_COLLAPSE);
	return XUI_OK;
}

static int __xuiAccordionAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_accordion_data_t* pData = (xui_accordion_data_t*)pUser;
	int iSection;
	int iRet;

	(void)pPayload;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iNodeId == 0 || iNodeId == 1 ) {
		return iAction == XUI_ACCESSIBLE_ACTION_FOCUS ?
			xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget) : XUI_ERROR_UNSUPPORTED;
	}
	for ( iSection = 0; iSection < pData->iSectionCount; iSection++ ) {
		if ( pData->arrSections[iSection].iAccessibleId == iNodeId ) break;
	}
	if ( iSection == pData->iSectionCount ) return XUI_ERROR_NOT_FOUND;
	if ( !__xuiAccordionSectionEnabled(pData, iSection) ||
	     !xuiWidgetGetEffectiveEnabled(pData->arrSections[iSection].pHeader) ||
	     !xuiWidgetGetEffectiveVisible(pData->arrSections[iSection].pHeader) ) return XUI_ERROR_INVALID_STATE;
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS ) {
		iRet = __xuiAccordionSetSelected(pWidget, pData, iSection);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiAccordionGetData(pWidget) != pData ) return XUI_OK;
		pData->bRevealPending = 1;
		return xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_ACTIVATE || iAction == XUI_ACCESSIBLE_ACTION_TOGGLE ) {
		return __xuiAccordionClickSection(pWidget, pData, iSection);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_EXPAND || iAction == XUI_ACCESSIBLE_ACTION_COLLAPSE ) {
		return __xuiAccordionSetExpandedInternal(pWidget, pData, iSection,
			iAction == XUI_ACCESSIBLE_ACTION_EXPAND, 1);
	}
	return XUI_ERROR_UNSUPPORTED;
}

static void __xuiAccordionDefaultData(xui_accordion_data_t* pData)
{
	int i;

	memset(pData, 0, sizeof(*pData));
	pData->iMode = XUI_ACCORDION_MODE_MULTIPLE;
	pData->iSelected = -1;
	pData->iHoverIndex = -1;
	pData->iActiveIndex = -1;
	pData->iLastAccessibleId = 1u;
	pData->fHeaderHeight = 28.0f;
	pData->fSpacing = 4.0f;
	pData->fContentPadding = 8.0f;
	pData->iBackgroundColor = XUI_COLOR_RGBA(246, 251, 255, 255);
	pData->iHeaderColor = XUI_COLOR_RGBA(220, 236, 248, 255);
	pData->iHoverColor = XUI_COLOR_RGBA(220, 236, 248, 255);
	pData->iExpandedColor = XUI_COLOR_RGBA(220, 236, 248, 255);
	pData->iContentColor = XUI_COLOR_RGBA(248, 252, 255, 255);
	pData->iBorderColor = XUI_ACCORDION_DEFAULT_BORDER_COLOR;
	pData->iTextColor = XUI_COLOR_RGBA(28, 46, 64, 255);
	pData->iActiveTextColor = XUI_COLOR_RGBA(28, 46, 64, 255);
	pData->iDisabledTextColor = XUI_COLOR_RGBA(132, 148, 160, 255);
	for ( i = 0; i < XUI_ACCORDION_SECTION_CAPACITY; i++ ) {
		pData->arrSections[i].bEnabled = 1;
	}
}

static int __xuiAccordionConfigureSectionWidget(xui_widget pWidget)
{
	int iRet;

	if ( pWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_COLUMN);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pWidget, XUI_SIZE_FILL, XUI_SIZE_CONTENT);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pWidget, XUI_FLOW_BLOCK);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pWidget, XUI_ALIGN_STRETCH, XUI_ALIGN_START);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetHitTestVisible(pWidget, 1);
	return iRet;
}

static int __xuiAccordionConfigureHeaderWidget(xui_widget pAccordion, xui_widget pHeader)
{
	xui_cache_policy_t tPolicy;
	int iRet;

	if ( (pAccordion == NULL) || (pHeader == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiAccordionDefaultCachePolicy(&tPolicy);
	iRet = xuiWidgetSetCachePolicy(pHeader, &tPolicy);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayoutType(pHeader, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pHeader, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pHeader, XUI_FLOW_BLOCK);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pHeader, XUI_ALIGN_STRETCH, XUI_ALIGN_START);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pHeader, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pHeader, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pHeader, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pHeader, XUI_EVENT_POINTER_ENTER, __xuiAccordionHeaderEvent, pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pHeader, XUI_EVENT_POINTER_LEAVE, __xuiAccordionHeaderEvent, pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pHeader, XUI_EVENT_POINTER_MOVE, __xuiAccordionHeaderEvent, pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pHeader, XUI_EVENT_POINTER_DOWN, __xuiAccordionHeaderEvent, pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pHeader, XUI_EVENT_POINTER_UP, __xuiAccordionHeaderEvent, pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pHeader, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiAccordionHeaderEvent, pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCacheRenderCallback(pHeader, __xuiAccordionHeaderRender, pAccordion);
	return iRet;
}

static int __xuiAccordionConfigureClientWidget(xui_widget pAccordion, xui_widget pWidget, float fContentPadding)
{
	xui_cache_policy_t tPolicy;
	int iRet;

	if ( (pAccordion == NULL) || (pWidget == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiAccordionDefaultCachePolicy(&tPolicy);
	iRet = xuiWidgetSetCachePolicy(pWidget, &tPolicy);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_COLUMN);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pWidget, XUI_SIZE_FILL, XUI_SIZE_CONTENT);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPadding(pWidget, __xuiAccordionThickness(fContentPadding, fContentPadding, fContentPadding, fContentPadding));
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetGap(pWidget, 6.0f);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pWidget, XUI_ALIGN_STRETCH, XUI_ALIGN_START);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pWidget, XUI_FLOW_BLOCK);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCacheRenderCallback(pWidget, __xuiAccordionClientRender, pAccordion);
	return iRet;
}

static int __xuiAccordionCreateSectionWidgets(xui_widget pAccordion, xui_accordion_data_t* pData, int iIndex)
{
	xui_widget pSection;
	xui_widget pHeader;
	xui_widget pClient;
	int iRet;
	int bHeaderAdded;
	int bClientAdded;

	if ( (pAccordion == NULL) || (pData == NULL) || (iIndex < 0) || (iIndex >= XUI_ACCORDION_SECTION_CAPACITY) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSection = NULL;
	pHeader = NULL;
	pClient = NULL;
	bHeaderAdded = 0;
	bClientAdded = 0;
	iRet = xuiInternalWidgetCreatePart(pAccordion,NULL,&pSection,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetCreatePart(pAccordion,NULL,&pHeader,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetCreatePart(pAccordion,NULL,&pClient,NULL);
	if ( iRet == XUI_OK ) iRet = __xuiAccordionConfigureSectionWidget(pSection);
	if ( iRet == XUI_OK ) iRet = __xuiAccordionConfigureHeaderWidget(pAccordion, pHeader);
	if ( iRet == XUI_OK ) iRet = __xuiAccordionConfigureClientWidget(pAccordion, pClient, pData->fContentPadding);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pAccordion,pSection,pHeader,NULL);
	if ( iRet == XUI_OK ) bHeaderAdded = 1;
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pAccordion,pSection,pClient,NULL);
	if ( iRet == XUI_OK ) bClientAdded = 1;
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pAccordion,pAccordion,pSection,NULL);
	if ( iRet != XUI_OK ) {
		if ( pSection != NULL ) (void)xuiInternalWidgetDestroyPart(pAccordion,pSection);
		if ( !bHeaderAdded && (pHeader != NULL) ) (void)xuiInternalWidgetDestroyPart(pAccordion,pHeader);
		if ( !bClientAdded && (pClient != NULL) ) (void)xuiInternalWidgetDestroyPart(pAccordion,pClient);
		return iRet;
	}
	pData->arrSections[iIndex].pSection = pSection;
	pData->arrSections[iIndex].pHeader = pHeader;
	pData->arrSections[iIndex].pClient = pClient;
	return XUI_OK;
}

static int __xuiAccordionInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_accordion_data_t* pData;
	const xui_accordion_desc_t* pDesc;
	int iRet;
	int i;

	(void)pUser;
	pData = (xui_accordion_data_t*)pTypeData;
	pDesc = (const xui_accordion_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiAccordionDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiAccordionDefaultData(pData);
	if ( pDesc != NULL ) {
		if ( __xuiAccordionModeValid(pDesc->iMode) ) pData->iMode = pDesc->iMode;
		if ( pDesc->pFont != NULL ) pData->pFont = pDesc->pFont;
		if ( pDesc->fHeaderHeight > 0.0f ) pData->fHeaderHeight = pDesc->fHeaderHeight;
		if ( pDesc->fSpacing > 0.0f ) pData->fSpacing = pDesc->fSpacing;
		if ( pDesc->fContentPadding > 0.0f ) pData->fContentPadding = pDesc->fContentPadding;
		if ( __xuiAccordionAlpha(pDesc->iBackgroundColor) != 0 ) pData->iBackgroundColor = pDesc->iBackgroundColor;
		if ( __xuiAccordionAlpha(pDesc->iHeaderColor) != 0 ) pData->iHeaderColor = pDesc->iHeaderColor;
		if ( __xuiAccordionAlpha(pDesc->iHoverColor) != 0 ) pData->iHoverColor = pDesc->iHoverColor;
		if ( __xuiAccordionAlpha(pDesc->iExpandedColor) != 0 ) pData->iExpandedColor = pDesc->iExpandedColor;
		if ( __xuiAccordionAlpha(pDesc->iContentColor) != 0 ) pData->iContentColor = pDesc->iContentColor;
		if ( __xuiAccordionAlpha(pDesc->iBorderColor) != 0 ) pData->iBorderColor = pDesc->iBorderColor;
		if ( __xuiAccordionAlpha(pDesc->iTextColor) != 0 ) pData->iTextColor = pDesc->iTextColor;
		if ( __xuiAccordionAlpha(pDesc->iActiveTextColor) != 0 ) pData->iActiveTextColor = pDesc->iActiveTextColor;
		if ( __xuiAccordionAlpha(pDesc->iDisabledTextColor) != 0 ) pData->iDisabledTextColor = pDesc->iDisabledTextColor;
	}
	iRet = xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_COLUMN);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet != XUI_OK ) return iRet;
	if ( (pDesc != NULL) && (pDesc->arrSections != NULL) ) {
		for ( i = 0; i < pDesc->iSectionCount; i++ ) {
			iRet = xuiAccordionAddSection(pWidget, pDesc->arrSections[i].sTitle, pDesc->arrSections[i].iId, pDesc->arrSections[i].bExpanded, NULL);
			if ( iRet != XUI_OK ) return iRet;
			if ( pDesc->arrSections[i].bDisabled ) {
				iRet = xuiAccordionSetSectionEnabled(pWidget, i, 0);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
	}
	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiAccordionEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiAccordionEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiAccordionEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiAccordionEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiAccordionEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAccessibilityProvider(pWidget,
		__xuiAccordionAccessibleCount, __xuiAccordionAccessibleGet,
		__xuiAccordionAccessibleAction, pData);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiAccordionSyncSections(pWidget, pData);
}

static void __xuiAccordionDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_accordion_data_t* pData;

	(void)pUser;
	pData = (xui_accordion_data_t*)pTypeData;
	if ( pData != NULL ) {
		(void)__xuiAccordionCancelPress(pWidget, pData);
		memset(pData, 0, sizeof(*pData));
	}
}

static void __xuiAccordionRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static int __xuiAccordionPreparePaint(xui_widget pWidget)
{
	xui_accordion_data_t* pData = __xuiAccordionGetData(pWidget);
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iChromeStyleVersion == pWidget->iStyleVersion ) return XUI_OK;
	iRet = __xuiAccordionInvalidateVisuals(pWidget, pData,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iChromeStyleVersion = pWidget->iStyleVersion;
	return XUI_OK;
}

static void __xuiAccordionRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	xuiInternalRegisterRadius(pContext, pType, "accordion.radius");
	xuiInternalRegisterRadius(pContext, pType, "accordion.header.radius");
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	pType->onPreparePaint = __xuiAccordionPreparePaint;
	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.header.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.header.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.header.expanded_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.content.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.border.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.indicator.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.text.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.header.height", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.spacing", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiAccordionRegisterStyleProperty(pContext, pType, "accordion.content.padding", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
}

XUI_API xui_widget_type xuiAccordionGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	xui_cache_policy_t tPolicy;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "accordion");
	if ( pType != NULL ) {
		__xuiAccordionRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "accordion";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_accordion_data_t);
	tDesc.onInit = __xuiAccordionInit;
	tDesc.onDestroy = __xuiAccordionDestroy;
	tDesc.onContentMeasure = __xuiAccordionContentMeasure;
	tDesc.onLayoutPrepare = __xuiAccordionPrepare;
	tDesc.onLayoutComplete = __xuiAccordionLayoutComplete;
#if XUI_ENABLE_SCROLL_VIEW
	tDesc.onUpdate = __xuiAccordionUpdate;
#endif
	tDesc.onCacheRender = __xuiAccordionCacheRender;
	__xuiAccordionDefaultLayout(&tDesc.tLayout);
	__xuiAccordionDefaultCachePolicy(&tPolicy);
	tDesc.tCachePolicy = tPolicy;
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiAccordionRegisterStyleProperties(pContext, pType);
	    static const size_t fontOffsets[]={offsetof(xui_accordion_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
    return pType;
}

XUI_API int xuiAccordionCreate(xui_context pContext, xui_widget* ppWidget, const xui_accordion_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( (ppWidget == NULL) || !__xuiAccordionDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppWidget = NULL;
	pType = xuiAccordionGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiAccordionSetRadius(xui_widget pWidget, float fRadius)
{
	xui_accordion_data_t* pData = __xuiAccordionGetData(pWidget);
	if ( !pData || !xuiInternalRadiusValid(fRadius) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fRadius == fRadius ) return XUI_OK;
	int iRet = __xuiAccordionInvalidateVisuals(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) pData->fRadius = fRadius;
	return iRet;
}

XUI_API float xuiAccordionGetRadius(xui_widget pWidget)
{
	xui_accordion_data_t* pData = __xuiAccordionGetData(pWidget);
	return pData ? pData->fRadius : 0.0f;
}

XUI_API int xuiAccordionSetHeaderRadius(xui_widget pWidget, float fRadius)
{
	xui_accordion_data_t* pData = __xuiAccordionGetData(pWidget);
	if ( !pData || !xuiInternalRadiusValid(fRadius) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fHeaderRadius == fRadius ) return XUI_OK;
	int iRet = __xuiAccordionInvalidateVisuals(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) pData->fHeaderRadius = fRadius;
	return iRet;
}

XUI_API float xuiAccordionGetHeaderRadius(xui_widget pWidget)
{
	xui_accordion_data_t* pData = __xuiAccordionGetData(pWidget);
	return pData ? pData->fHeaderRadius : 0.0f;
}

XUI_API int xuiAccordionSetSelectOwned(xui_widget pWidget, xui_accordion_select_proc onSelect, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onSelect, onSelect != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiAccordionSetSelect(xui_widget pWidget, xui_accordion_select_proc onSelect, void* pUser)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onSelect) )
		return xuiAccordionSetSelectOwned(pWidget, onSelect, pUser, NULL);
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	return XUI_OK;
}

XUI_API int xuiAccordionClear(xui_widget pWidget)
{
	xui_accordion_data_t* pData;
	xui_context pContext;
	xui_widget arrRemoved[XUI_ACCORDION_SECTION_CAPACITY];
	int iRemovedCount;
	int bSelectionChanged;
	int bHadChildFocus;
	int iRet;
	int i;

	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iSectionCount == 0 ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiAccordionCancelPress(pWidget, pData);
	if ( iRet != XUI_OK || __xuiAccordionGetData(pWidget) != pData ) goto done;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) goto done;
	bHadChildFocus = __xuiAccordionHasChildFocus(pWidget, pContext);
	iRemovedCount = pData->iSectionCount;
	bSelectionChanged = pData->iSelected >= 0;
	for ( i = 0; i < iRemovedCount; i++ ) arrRemoved[i] = pData->arrSections[i].pSection;
	memset(pData->arrSections, 0, sizeof(pData->arrSections));
	for ( i = 0; i < XUI_ACCORDION_SECTION_CAPACITY; i++ ) {
		pData->arrSections[i].bEnabled = 1;
	}
	pData->iSectionCount = 0;
	pData->iSelected = -1;
	pData->iHoverIndex = -1;
	pData->iActiveIndex = -1;
	pData->fContentHeight = 0.0f;
	__xuiAccordionChange(pData);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	if ( bSelectionChanged ) __xuiAccordionSelectionChanged(pWidget, pData);
	for ( i = 0; i < iRemovedCount && __xuiAccordionGetData(pWidget) == pData; i++ ) {
		(void)xuiInternalWidgetDestroyPart(pWidget, arrRemoved[i]);
	}
	/* A child blur callback may have added a replacement section. */
	if ( __xuiAccordionGetData(pWidget) == pData ) iRet = __xuiAccordionFinishMutation(pWidget, pData, bHadChildFocus);

done:
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiAccordionAddSection(xui_widget pWidget, const char* sTitle, int iId, int bExpanded, xui_widget* ppClient)
{
	xui_accordion_data_t* pData;
	xui_accordion_section_t* pSection;
	xui_context pContext;
	xui_widget pHeader;
	int arrOldExpanded[XUI_ACCORDION_SECTION_CAPACITY];
	int iOldSelected;
	int iOldChangeCount;
	int iAppliedChangeCount;
	int bHadChildFocus;
	int iIndex;
	int iRet;
	int i;

	if ( ppClient != NULL ) *ppClient = NULL;
	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	if ( pData->iSectionCount >= XUI_ACCORDION_SECTION_CAPACITY || pData->iLastAccessibleId == UINT64_MAX ) {
		iRet = XUI_ERROR_OUT_OF_MEMORY;
		goto done;
	}
	if ( bExpanded && pData->iMode == XUI_ACCORDION_MODE_SINGLE && pData->tPointerOwner.bActive ) {
		iRet = __xuiAccordionCancelPress(pWidget, pData);
		if ( iRet != XUI_OK || __xuiAccordionGetData(pWidget) != pData ) goto done;
		if ( pData->iSectionCount >= XUI_ACCORDION_SECTION_CAPACITY || pData->iLastAccessibleId == UINT64_MAX ) {
			iRet = XUI_ERROR_OUT_OF_MEMORY;
			goto done;
		}
	}
	bHadChildFocus = __xuiAccordionHasChildFocus(pWidget, pContext);
	for ( i = 0; i < pData->iSectionCount; i++ ) arrOldExpanded[i] = pData->arrSections[i].bExpanded;
	iOldSelected = pData->iSelected;
	iOldChangeCount = pData->iChangeCount;
	iIndex = pData->iSectionCount;
	iRet = __xuiAccordionCreateSectionWidgets(pWidget, pData, iIndex);
	if ( iRet != XUI_OK ) goto done;
	pSection = &pData->arrSections[iIndex];
	pHeader = pSection->pHeader;
	pSection->iAccessibleId = ++pData->iLastAccessibleId;
	__xuiAccordionSetTitle(pSection, sTitle);
	pSection->iId = iId;
	pSection->bExpanded = bExpanded ? 1 : 0;
	pSection->bAccessibleExpanded = pSection->bExpanded;
	pSection->bEnabled = 1;
	pData->iSectionCount++;
	if ( pData->iMode == XUI_ACCORDION_MODE_SINGLE && pSection->bExpanded ) {
		for ( i = 0; i < iIndex; i++ ) pData->arrSections[i].bExpanded = 0;
		pData->iSelected = iIndex;
	} else if ( pData->iSelected < 0 && (pSection->bExpanded || xuiGetFocusWidget(pContext) == pWidget) ) {
		pData->iSelected = iIndex;
	}
	__xuiAccordionChange(pData);
	iAppliedChangeCount = pData->iChangeCount;
	iRet = __xuiAccordionSyncSections(pWidget, pData);
	if ( __xuiAccordionGetData(pWidget) != pData ) goto done;
	if ( iRet != XUI_OK ) {
		if ( pData->iChangeCount != iAppliedChangeCount ||
		     !__xuiAccordionSectionStillAt(pWidget, pData, iIndex, pHeader) ) goto done;
		xui_widget pAdded = pSection->pSection;
		pData->iSectionCount--;
		for ( i = 0; i < pData->iSectionCount; i++ ) pData->arrSections[i].bExpanded = arrOldExpanded[i];
		pData->iSelected = iOldSelected;
		pData->iChangeCount = iOldChangeCount;
		memset(pSection, 0, sizeof(*pSection));
		pSection->bEnabled = 1;
		(void)__xuiAccordionSyncSections(pWidget, pData);
		if ( __xuiAccordionGetData(pWidget) == pData ) (void)xuiInternalWidgetDestroyPart(pWidget, pAdded);
		goto done;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	if ( pData->iSelected != iOldSelected ) __xuiAccordionSelectionChanged(pWidget, pData);
	iRet = __xuiAccordionFinishMutation(pWidget, pData, bHadChildFocus);
	if ( __xuiAccordionGetData(pWidget) == pData ) __xuiAccordionPublishExpansion(pWidget, pData);
	if ( iRet == XUI_OK && ppClient != NULL && __xuiAccordionGetData(pWidget) == pData ) {
		iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
		if ( iIndex >= 0 ) *ppClient = pData->arrSections[iIndex].pClient;
	}
done:
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiAccordionRemoveSection(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;
	xui_accordion_section_t arrOldSections[XUI_ACCORDION_SECTION_CAPACITY];
	xui_accordion_section_t tRemoved;
	xui_context pContext;
	xui_widget pHeader;
	float fOldContentHeight;
	int iOldSectionCount;
	int iOldSelected;
	int iOldHover;
	int iOldChangeCount;
	int bSelectionChanged;
	int bHadChildFocus;
	int iRet;
	int i;

	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL || iIndex < 0 || iIndex >= pData->iSectionCount ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pHeader = pData->arrSections[iIndex].pHeader;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiAccordionCancelPress(pWidget, pData);
	if ( iRet != XUI_OK || __xuiAccordionGetData(pWidget) != pData ) goto done;
	iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
	if ( iIndex < 0 ) goto done;
	bHadChildFocus = __xuiAccordionHasChildFocus(pWidget, pContext);

	memcpy(arrOldSections, pData->arrSections, sizeof(arrOldSections));
	tRemoved = pData->arrSections[iIndex];
	iOldSectionCount = pData->iSectionCount;
	iOldSelected = pData->iSelected;
	iOldHover = pData->iHoverIndex;
	iOldChangeCount = pData->iChangeCount;
	fOldContentHeight = pData->fContentHeight;
	for ( i = iIndex; i < XUI_ACCORDION_SECTION_CAPACITY - 1; i++ ) {
		pData->arrSections[i] = pData->arrSections[i + 1];
	}
	memset(&pData->arrSections[XUI_ACCORDION_SECTION_CAPACITY - 1], 0,
		sizeof(pData->arrSections[XUI_ACCORDION_SECTION_CAPACITY - 1]));
	pData->arrSections[XUI_ACCORDION_SECTION_CAPACITY - 1].bEnabled = 1;
	pData->iSectionCount--;
	pData->iActiveIndex = -1;
	if ( iOldHover == iIndex ) pData->iHoverIndex = -1;
	else if ( iOldHover > iIndex ) pData->iHoverIndex = iOldHover - 1;
	bSelectionChanged = 0;
	if ( iOldSelected == iIndex ) {
		pData->iSelected = -1;
		for ( i = iIndex; i < pData->iSectionCount; i++ ) {
			if ( __xuiAccordionSectionEnabled(pData, i) ) {
				pData->iSelected = i;
				break;
			}
		}
		if ( pData->iSelected < 0 ) pData->iSelected = __xuiAccordionLastEnabled(pData);
		bSelectionChanged = 1;
	} else if ( iOldSelected > iIndex ) {
		pData->iSelected = iOldSelected - 1;
	}
	pData->fContentHeight = 0.0f;
	__xuiAccordionChange(pData);
	iRet = __xuiAccordionSyncSections(pWidget, pData);
	if ( iRet != XUI_OK ) {
		memcpy(pData->arrSections, arrOldSections, sizeof(arrOldSections));
		pData->iSectionCount = iOldSectionCount;
		pData->iSelected = iOldSelected;
		pData->iHoverIndex = iOldHover;
		pData->iChangeCount = iOldChangeCount;
		pData->fContentHeight = fOldContentHeight;
		(void)__xuiAccordionSyncSections(pWidget, pData);
		goto done;
	}
	if ( __xuiAccordionGetData(pWidget) != pData ) goto done;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	if ( bSelectionChanged ) {
		__xuiAccordionSelectionChanged(pWidget, pData);
	}
	(void)xuiInternalWidgetDestroyPart(pWidget,tRemoved.pSection);
	if ( __xuiAccordionGetData(pWidget) == pData ) iRet = __xuiAccordionFinishMutation(pWidget, pData, bHadChildFocus);

done:
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiAccordionGetSectionCount(xui_widget pWidget)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	return (pData != NULL) ? pData->iSectionCount : 0;
}

XUI_API xui_widget xuiAccordionGetSectionWidget(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return NULL;
	return pData->arrSections[iIndex].pSection;
}

XUI_API xui_widget xuiAccordionGetHeaderWidget(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return NULL;
	return pData->arrSections[iIndex].pHeader;
}

XUI_API xui_widget xuiAccordionGetButtonWidget(xui_widget pWidget, int iIndex)
{
	return xuiAccordionGetHeaderWidget(pWidget, iIndex);
}

XUI_API xui_widget xuiAccordionGetClientWidget(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return NULL;
	return pData->arrSections[iIndex].pClient;
}

XUI_API int xuiAccordionAddSectionChild(xui_widget pWidget, int iIndex, xui_widget pChild)
{
	xui_widget pClient;

	if ( pChild == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pClient = xuiAccordionGetClientWidget(pWidget, iIndex);
	if ( pClient == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiWidgetAddChild(pClient, pChild);
}

XUI_API int xuiAccordionSetSectionTitle(xui_widget pWidget, int iIndex, const char* sTitle)
{
	xui_accordion_data_t* pData;
	char sNew[XUI_ACCORDION_TITLE_CAPACITY];
	int iRet;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	(void)xuiInternalUtf8CopyGraphemes(sNew, sizeof(sNew), sTitle);
	if ( strcmp(pData->arrSections[iIndex].sTitle, sNew) == 0 ) return XUI_OK;
	iRet = __xuiAccordionInvalidateHeader(pData, iIndex,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	memcpy(pData->arrSections[iIndex].sTitle, sNew, sizeof(sNew));
	__xuiAccordionChange(pData);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API const char* xuiAccordionGetSectionTitle(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return NULL;
	return pData->arrSections[iIndex].sTitle;
}

XUI_API int xuiAccordionSetSectionId(xui_widget pWidget, int iIndex, int iId)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrSections[iIndex].iId == iId ) return XUI_OK;
	pData->arrSections[iIndex].iId = iId;
	__xuiAccordionChange(pData);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiAccordionGetSectionId(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return 0;
	return pData->arrSections[iIndex].iId;
}

XUI_API int xuiAccordionSetExpanded(xui_widget pWidget, int iIndex, int bExpanded)
{
	xui_accordion_data_t* pData;
	xui_context pContext;
	xui_widget pHeader;
	int iRet;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pHeader = pData->arrSections[iIndex].pHeader;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiAccordionCancelPress(pWidget, pData);
	if ( iRet == XUI_OK && __xuiAccordionGetData(pWidget) == pData ) {
		iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
		if ( iIndex >= 0 ) iRet = __xuiAccordionSetExpandedInternal(pWidget, pData, iIndex, bExpanded, 0);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiAccordionIsExpanded(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return 0;
	return pData->arrSections[iIndex].bExpanded;
}

XUI_API int xuiAccordionSetSectionEnabled(xui_widget pWidget, int iIndex, int bEnabled)
{
	xui_accordion_data_t* pData;
	xui_context pContext;
	xui_widget pHeader;
	int iOldEnabled;
	int iOldHover;
	int iOldSelected;
	int iOldChangeCount;
	int iAppliedChangeCount;
	int bHadChildFocus;
	int iRet;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	bEnabled = bEnabled ? 1 : 0;
	if ( pData->arrSections[iIndex].bEnabled == bEnabled ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	pHeader = pData->arrSections[iIndex].pHeader;
	xuiInternalOperationEnter(pContext);
	if ( !bEnabled && (pData->iActiveIndex == iIndex) ) {
		iRet = __xuiAccordionCancelPress(pWidget, pData);
		if ( iRet != XUI_OK || __xuiAccordionGetData(pWidget) != pData ) goto done;
		iIndex = __xuiAccordionHeaderIndex(pData, pHeader);
		if ( iIndex < 0 || pData->arrSections[iIndex].bEnabled == bEnabled ) goto done;
	}
	bHadChildFocus = __xuiAccordionHasChildFocus(pWidget, pContext);
	iOldEnabled = pData->arrSections[iIndex].bEnabled;
	iOldHover = pData->iHoverIndex;
	iOldSelected = pData->iSelected;
	iOldChangeCount = pData->iChangeCount;
	pData->arrSections[iIndex].bEnabled = bEnabled;
	if ( !bEnabled ) {
		if ( pData->iHoverIndex == iIndex ) pData->iHoverIndex = -1;
		if ( pData->iSelected == iIndex ) pData->iSelected = __xuiAccordionStepEnabled(pData, iIndex, 1);
	} else if ( pData->iSelected < 0 && xuiGetFocusWidget(pContext) == pWidget ) {
		pData->iSelected = iIndex;
	}
	__xuiAccordionChange(pData);
	iAppliedChangeCount = pData->iChangeCount;
	iRet = __xuiAccordionSyncSections(pWidget, pData);
	if ( __xuiAccordionGetData(pWidget) != pData ) goto done;
	if ( iRet != XUI_OK ) {
		if ( pData->iChangeCount != iAppliedChangeCount ||
		     !__xuiAccordionSectionStillAt(pWidget, pData, iIndex, pHeader) ) goto done;
		pData->arrSections[iIndex].bEnabled = iOldEnabled;
		pData->iHoverIndex = iOldHover;
		pData->iSelected = iOldSelected;
		pData->iChangeCount = iOldChangeCount;
		(void)__xuiAccordionSyncSections(pWidget, pData);
		goto done;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	if ( pData->iSelected != iOldSelected ) __xuiAccordionSelectionChanged(pWidget, pData);
	iRet = __xuiAccordionFinishMutation(pWidget, pData, bHadChildFocus);
done:
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiAccordionIsSectionEnabled(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return 0;
	return pData->arrSections[iIndex].bEnabled;
}

XUI_API int xuiAccordionSetMode(xui_widget pWidget, int iMode)
{
	xui_accordion_data_t* pData;
	xui_context pContext;
	int arrOldExpanded[XUI_ACCORDION_SECTION_CAPACITY];
	int iOldMode;
	int iOldSelected;
	int iOldChangeCount;
	int iAppliedChangeCount;
	int iRet;
	int i;
	int iKeep;
	int bHadChildFocus;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || !__xuiAccordionModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iMode == iMode ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiAccordionCancelPress(pWidget, pData);
	if ( iRet != XUI_OK || __xuiAccordionGetData(pWidget) != pData || pData->iMode == iMode ) goto done;
	bHadChildFocus = __xuiAccordionHasChildFocus(pWidget, pContext);
	for ( i = 0; i < pData->iSectionCount; i++ ) arrOldExpanded[i] = pData->arrSections[i].bExpanded;
	iOldMode = pData->iMode;
	iOldSelected = pData->iSelected;
	iOldChangeCount = pData->iChangeCount;
	pData->iMode = iMode;
	if ( iMode == XUI_ACCORDION_MODE_SINGLE ) {
		iKeep = (iOldSelected >= 0 && arrOldExpanded[iOldSelected]) ? iOldSelected : -1;
		for ( i = 0; iKeep < 0 && i < pData->iSectionCount; i++ ) {
			if ( arrOldExpanded[i] ) iKeep = i;
		}
		for ( i = 0; i < pData->iSectionCount; i++ ) pData->arrSections[i].bExpanded = i == iKeep;
		if ( iOldSelected < 0 && __xuiAccordionSectionEnabled(pData, iKeep) ) pData->iSelected = iKeep;
	}
	__xuiAccordionChange(pData);
	iAppliedChangeCount = pData->iChangeCount;
	iRet = __xuiAccordionSyncSections(pWidget, pData);
	if ( __xuiAccordionGetData(pWidget) != pData ) goto done;
	if ( iRet != XUI_OK ) {
		if ( pData->iChangeCount != iAppliedChangeCount ) goto done;
		pData->iMode = iOldMode;
		pData->iSelected = iOldSelected;
		pData->iChangeCount = iOldChangeCount;
		for ( i = 0; i < pData->iSectionCount; i++ ) pData->arrSections[i].bExpanded = arrOldExpanded[i];
		(void)__xuiAccordionSyncSections(pWidget, pData);
		goto done;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	if ( pData->iSelected != iOldSelected ) __xuiAccordionSelectionChanged(pWidget, pData);
	iRet = __xuiAccordionFinishMutation(pWidget, pData, bHadChildFocus);
	if ( __xuiAccordionGetData(pWidget) == pData ) __xuiAccordionPublishExpansion(pWidget, pData);
done:
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiAccordionGetMode(xui_widget pWidget)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	return (pData != NULL) ? pData->iMode : XUI_ACCORDION_MODE_MULTIPLE;
}

XUI_API int xuiAccordionSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_accordion_data_t* pData;
	int iRet;

	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	iRet = __xuiAccordionInvalidateHeaders(pData,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	__xuiAccordionChange(pData);
	return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_OK);
}

XUI_API xui_font xuiAccordionGetFont(xui_widget pWidget)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	return (pData != NULL) ? pData->pFont : NULL;
}

XUI_API int xuiAccordionSetMetrics(xui_widget pWidget, float fHeaderHeight, float fSpacing, float fContentPadding)
{
	xui_accordion_data_t* pData;
	float fOldHeaderHeight;
	float fOldSpacing;
	float fOldContentPadding;
	int iOldChangeCount;
	int iRet;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || !isfinite(fHeaderHeight) || (fHeaderHeight < 18.0f) ||
	     !isfinite(fSpacing) || (fSpacing < 0.0f) ||
	     !isfinite(fContentPadding) || (fContentPadding < 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->fHeaderHeight == fHeaderHeight && pData->fSpacing == fSpacing &&
	     pData->fContentPadding == fContentPadding ) return XUI_OK;
	iRet = __xuiAccordionCancelPress(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return XUI_OK;
	fOldHeaderHeight = pData->fHeaderHeight;
	fOldSpacing = pData->fSpacing;
	fOldContentPadding = pData->fContentPadding;
	iOldChangeCount = pData->iChangeCount;
	pData->fHeaderHeight = fHeaderHeight;
	pData->fSpacing = fSpacing;
	pData->fContentPadding = fContentPadding;
	__xuiAccordionChange(pData);
	iRet = __xuiAccordionUpdateClientPadding(pData, fContentPadding);
	if ( iRet == XUI_OK ) iRet = __xuiAccordionInvalidateAll(pWidget, pData,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->fHeaderHeight = fOldHeaderHeight;
		pData->fSpacing = fOldSpacing;
		pData->fContentPadding = fOldContentPadding;
		pData->iChangeCount = iOldChangeCount;
		(void)__xuiAccordionUpdateClientPadding(pData, fOldContentPadding);
		(void)__xuiAccordionInvalidateAll(pWidget, pData,
			XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return XUI_OK;
}

XUI_API int xuiAccordionGetMetrics(xui_widget pWidget, float* pHeaderHeight, float* pSpacing, float* pContentPadding)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pHeaderHeight != NULL ) *pHeaderHeight = pData->fHeaderHeight;
	if ( pSpacing != NULL ) *pSpacing = pData->fSpacing;
	if ( pContentPadding != NULL ) *pContentPadding = pData->fContentPadding;
	return XUI_OK;
}

XUI_API int xuiAccordionSetColors(xui_widget pWidget, uint32_t iBackground, uint32_t iHeader, uint32_t iHover, uint32_t iExpanded, uint32_t iContent, uint32_t iBorder, uint32_t iText, uint32_t iActiveText, uint32_t iDisabledText)
{
	xui_accordion_data_t* pData;
	int iRet;

	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iBackgroundColor == iBackground && pData->iHeaderColor == iHeader &&
	     pData->iHoverColor == iHover && pData->iExpandedColor == iExpanded &&
	     pData->iContentColor == iContent && pData->iBorderColor == iBorder &&
	     pData->iTextColor == iText && pData->iActiveTextColor == iActiveText &&
	     pData->iDisabledTextColor == iDisabledText ) return XUI_OK;
	iRet = __xuiAccordionInvalidateVisuals(pWidget, pData,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iBackgroundColor = iBackground;
	pData->iHeaderColor = iHeader;
	pData->iHoverColor = iHover;
	pData->iExpandedColor = iExpanded;
	pData->iContentColor = iContent;
	pData->iBorderColor = iBorder;
	pData->iTextColor = iText;
	pData->iActiveTextColor = iActiveText;
	pData->iDisabledTextColor = iDisabledText;
	__xuiAccordionChange(pData);
	return XUI_OK;
}

XUI_API int xuiAccordionGetColors(xui_widget pWidget, uint32_t* pBackground, uint32_t* pHeader, uint32_t* pHover, uint32_t* pExpanded, uint32_t* pContent, uint32_t* pBorder, uint32_t* pText, uint32_t* pActiveText, uint32_t* pDisabledText)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pBackground != NULL ) *pBackground = pData->iBackgroundColor;
	if ( pHeader != NULL ) *pHeader = pData->iHeaderColor;
	if ( pHover != NULL ) *pHover = pData->iHoverColor;
	if ( pExpanded != NULL ) *pExpanded = pData->iExpandedColor;
	if ( pContent != NULL ) *pContent = pData->iContentColor;
	if ( pBorder != NULL ) *pBorder = pData->iBorderColor;
	if ( pText != NULL ) *pText = pData->iTextColor;
	if ( pActiveText != NULL ) *pActiveText = pData->iActiveTextColor;
	if ( pDisabledText != NULL ) *pDisabledText = pData->iDisabledTextColor;
	return XUI_OK;
}

XUI_API float xuiAccordionGetContentHeight(xui_widget pWidget)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	return (pData != NULL) ? pData->fContentHeight : 0.0f;
}

XUI_API xui_rect_t xuiAccordionGetSectionRect(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	return pData->arrSections[iIndex].tSectionRect;
}

XUI_API xui_rect_t xuiAccordionGetHeaderRect(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	return pData->arrSections[iIndex].tHeaderRect;
}

XUI_API xui_rect_t xuiAccordionGetClientRect(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	return pData->arrSections[iIndex].tClientRect;
}

XUI_API xui_rect_t xuiAccordionGetArrowRect(xui_widget pWidget, int iIndex)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	if ( (pData == NULL) || (iIndex < 0) || (iIndex >= pData->iSectionCount) ) return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	return pData->arrSections[iIndex].tArrowRect;
}

XUI_API int xuiAccordionGetSelected(xui_widget pWidget)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	return (pData != NULL) ? pData->iSelected : -1;
}

XUI_API int xuiAccordionGetHoverIndex(xui_widget pWidget)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	return (pData != NULL) ? pData->iHoverIndex : -1;
}

XUI_API int xuiAccordionGetActiveIndex(xui_widget pWidget)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	return (pData != NULL) ? pData->iActiveIndex : -1;
}

XUI_API uint32_t xuiAccordionGetState(xui_widget pWidget)
{
	xui_accordion_data_t* pData;
	uint32_t iState;

	pData = __xuiAccordionGetData(pWidget);
	if ( pData == NULL ) return 0;
	iState = 0;
	if ( pData->iHoverIndex >= 0 ) iState |= XUI_WIDGET_STATE_HOVER;
	if ( pData->iActiveIndex >= 0 ) iState |= XUI_WIDGET_STATE_ACTIVE;
	if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) iState |= XUI_WIDGET_STATE_FOCUS;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) iState |= XUI_WIDGET_STATE_DISABLED;
	return iState;
}

XUI_API int xuiAccordionGetChangeCount(xui_widget pWidget)
{
	xui_accordion_data_t* pData;

	pData = __xuiAccordionGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
