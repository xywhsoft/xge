#include "xui_config.h"
#if XUI_ENABLE_PANEL
#include "xui_internal.h"

#include <string.h>

typedef struct xui_panel_data_t {
	xui_widget pHeader;
	xui_widget pIcon;
	xui_widget pTitle;
	xui_widget pClient;
	xui_font pFont;
	xui_rect_t tPreparedHeader;
	xui_rect_t tPreparedClient;
	uint32_t iChromeStyleVersion;
	uint32_t iHeaderHeightRevision;
	uint32_t iTitleColor;
	uint32_t iDisabledTitleColor;
	uint32_t iBackgroundColor;
	uint32_t iHeaderColor;
	uint32_t iClientColor;
	uint32_t iBorderColor;
	uint32_t iTitleFlags;
	float fHeaderHeight;
	float fHeaderGap;
	float fIconSize;
	float fBorderWidth;
	int bClipClient;
} xui_panel_data_t;

typedef struct xui_panel_resolved_t {
	xui_font pFont;
	uint32_t iTitleColor;
	uint32_t iDisabledTitleColor;
	uint32_t iBackgroundColor;
	uint32_t iHeaderColor;
	uint32_t iClientColor;
	uint32_t iBorderColor;
	uint32_t iTitleFlags;
	float fHeaderHeight;
	float fHeaderGap;
	float fIconSize;
	float fBorderWidth;
	int bClipClient;
} xui_panel_resolved_t;

#define XUI_PANEL_SYNC_HEADER_HEIGHT	(1u << 0)
#define XUI_PANEL_SYNC_HEADER_GAP	(1u << 1)
#define XUI_PANEL_SYNC_ICON_SIZE		(1u << 2)
#define XUI_PANEL_SYNC_TITLE_FONT	(1u << 3)
#define XUI_PANEL_SYNC_TITLE_COLOR	(1u << 4)
#define XUI_PANEL_SYNC_TITLE_DISABLED	(1u << 5)
#define XUI_PANEL_SYNC_TITLE_FLAGS	(1u << 6)
#define XUI_PANEL_SYNC_CLIENT_CLIP	(1u << 7)
#define XUI_PANEL_SYNC_ALL		0xffu
#define XUI_PANEL_RESOLVE_CHROME		(1u << 8)

static int __xuiPanelFloatValid(float fValue)
{
	return (fValue == fValue) && (fValue >= 0.0f) && (fValue <= XUI_LAYOUT_UNBOUNDED);
}

static int __xuiPanelRectEqual(xui_rect_t tA, xui_rect_t tB)
{
	return (tA.fX == tB.fX) && (tA.fY == tB.fY) &&
	       (tA.fW == tB.fW) && (tA.fH == tB.fH);
}

static xui_rect_t __xuiPanelPartPaintRect(xui_widget pPart)
{
	if ( pPart != NULL && xuiWidgetGetVisible(pPart) ) {
		xui_rect_t tRect = xuiInternalSnapRect(xuiWidgetGetRect(pPart));
		if ( tRect.fW > 0 && tRect.fH > 0 ) return tRect;
	}
	return (xui_rect_t){0};
}

static int __xuiPanelIconSourceValid(xui_rect_t tRect)
{
	return (tRect.fX >= -XUI_CONTEXT_MAX_VIEWPORT) &&
	       (tRect.fY >= -XUI_CONTEXT_MAX_VIEWPORT) &&
	       (tRect.fX <= XUI_CONTEXT_MAX_VIEWPORT) &&
	       (tRect.fY <= XUI_CONTEXT_MAX_VIEWPORT) &&
	       (tRect.fW >= 0) && (tRect.fH >= 0) &&
	       (tRect.fW <= XUI_CONTEXT_MAX_VIEWPORT) &&
	       (tRect.fH <= XUI_CONTEXT_MAX_VIEWPORT);
}

static xui_thickness_t __xuiPanelThickness(float fLeft, float fTop, float fRight, float fBottom)
{
	xui_thickness_t tValue;

	tValue.fLeft = fLeft;
	tValue.fTop = fTop;
	tValue.fRight = fRight;
	tValue.fBottom = fBottom;
	return tValue;
}

static int __xuiPanelDescValid(const xui_panel_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( !__xuiPanelIconSourceValid(pDesc->tIconSrc) ) {
		return 0;
	}
	if ( ((pDesc->fHeaderHeight != 0.0f) && !__xuiPanelFloatValid(pDesc->fHeaderHeight)) ||
	     ((pDesc->fHeaderGap != 0.0f) && !__xuiPanelFloatValid(pDesc->fHeaderGap)) ||
	     ((pDesc->fIconSize != 0.0f) && !__xuiPanelFloatValid(pDesc->fIconSize)) ||
	     ((pDesc->fBorderWidth != 0.0f) && !__xuiPanelFloatValid(pDesc->fBorderWidth)) ) {
		return 0;
	}
	return 1;
}

static xui_panel_data_t* __xuiPanelGetData(xui_widget pWidget)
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
	pType = xuiWidgetFindType(pContext, "panel");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_panel_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiPanelStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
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

static int __xuiPanelStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) && __xuiPanelFloatValid(tProperty.tValue.fFloat) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static int __xuiPanelStyleInt(xui_widget pWidget, const char* sName, int* pValue)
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

static xui_font __xuiPanelStyleFont(xui_widget pWidget, xui_font pBaseFont)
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

static void __xuiPanelResolve(xui_widget pWidget, const xui_panel_data_t* pData,
	xui_panel_resolved_t* pResolved, uint32_t iMask)
{
	if ( (iMask & XUI_PANEL_SYNC_TITLE_FONT) != 0u ) {
		/* Leave an inherited title font unset in the child Label. */
		pResolved->pFont = __xuiPanelStyleFont(pWidget, pData->pFont);
	}
	if ( (iMask & XUI_PANEL_SYNC_TITLE_COLOR) != 0u ) {
		pResolved->iTitleColor = pData->iTitleColor;
		(void)__xuiPanelStyleColor(pWidget, "text.color", &pResolved->iTitleColor);
	}
	if ( (iMask & XUI_PANEL_SYNC_TITLE_DISABLED) != 0u ) {
		pResolved->iDisabledTitleColor = pData->iDisabledTitleColor;
		(void)__xuiPanelStyleColor(pWidget, "text.disabled_color", &pResolved->iDisabledTitleColor);
	}
	if ( (iMask & XUI_PANEL_SYNC_TITLE_FLAGS) != 0u ) {
		int iValue = (int)pData->iTitleFlags;
		(void)__xuiPanelStyleInt(pWidget, "text.flags", &iValue);
		pResolved->iTitleFlags = (uint32_t)iValue | XUI_TEXT_CLIP;
	}
	if ( (iMask & XUI_PANEL_SYNC_HEADER_HEIGHT) != 0u ) {
		pResolved->fHeaderHeight = pData->fHeaderHeight;
		(void)__xuiPanelStyleFloat(pWidget, "panel.header.height", &pResolved->fHeaderHeight);
	}
	if ( (iMask & XUI_PANEL_SYNC_HEADER_GAP) != 0u ) {
		pResolved->fHeaderGap = pData->fHeaderGap;
		(void)__xuiPanelStyleFloat(pWidget, "panel.header.gap", &pResolved->fHeaderGap);
	}
	if ( (iMask & XUI_PANEL_SYNC_ICON_SIZE) != 0u ) {
		pResolved->fIconSize = pData->fIconSize;
		(void)__xuiPanelStyleFloat(pWidget, "panel.icon.size", &pResolved->fIconSize);
	}
	if ( (iMask & XUI_PANEL_SYNC_CLIENT_CLIP) != 0u ) {
		int iValue = pData->bClipClient;
		(void)__xuiPanelStyleInt(pWidget, "panel.client.clip", &iValue);
		pResolved->bClipClient = iValue ? 1 : 0;
	}
	if ( (iMask & XUI_PANEL_RESOLVE_CHROME) != 0u ) {
		pResolved->iBackgroundColor = pData->iBackgroundColor;
		pResolved->iHeaderColor = pData->iHeaderColor;
		pResolved->iClientColor = pData->iClientColor;
		pResolved->iBorderColor = pData->iBorderColor;
		pResolved->fBorderWidth = pData->fBorderWidth;
		(void)__xuiPanelStyleColor(pWidget, "panel.background.color", &pResolved->iBackgroundColor);
		(void)__xuiPanelStyleColor(pWidget, "panel.header.color", &pResolved->iHeaderColor);
		(void)__xuiPanelStyleColor(pWidget, "panel.client.color", &pResolved->iClientColor);
		(void)__xuiPanelStyleColor(pWidget, "panel.border.color", &pResolved->iBorderColor);
		(void)__xuiPanelStyleFloat(pWidget, "panel.border.width", &pResolved->fBorderWidth);
	}
}

static int __xuiPanelSyncChildrenMask(xui_widget pWidget, xui_panel_data_t* pData,
	const xui_panel_resolved_t* pResolved, uint32_t iMask, int* pChanged)
{
	xui_vec2_t tPreferred;
	int bChanged;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pResolved == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	bChanged = 0;
	if ( (pData->pHeader != NULL) && ((iMask & XUI_PANEL_SYNC_HEADER_HEIGHT) != 0u) ) {
		tPreferred = xuiWidgetGetPreferredSize(pData->pHeader);
		if ( (tPreferred.fX != 0.0f) || (tPreferred.fY != pResolved->fHeaderHeight) ) {
			iRet = xuiWidgetSetPreferredSize(pData->pHeader,
				(xui_vec2_t){0.0f, pResolved->fHeaderHeight});
			if ( iRet != XUI_OK ) return iRet;
			bChanged = 1;
		}
	}
	if ( (pData->pHeader != NULL) && ((iMask & XUI_PANEL_SYNC_HEADER_GAP) != 0u) &&
	     (xuiWidgetGetGap(pData->pHeader) != pResolved->fHeaderGap) ) {
		iRet = xuiWidgetSetGap(pData->pHeader, pResolved->fHeaderGap);
		if ( iRet != XUI_OK ) return iRet;
		bChanged = 1;
	}
	if ( (pData->pIcon != NULL) && ((iMask & XUI_PANEL_SYNC_ICON_SIZE) != 0u) ) {
		tPreferred = xuiWidgetGetPreferredSize(pData->pIcon);
		if ( (tPreferred.fX != pResolved->fIconSize) || (tPreferred.fY != pResolved->fIconSize) ) {
			iRet = xuiWidgetSetPreferredSize(pData->pIcon,
				(xui_vec2_t){pResolved->fIconSize, pResolved->fIconSize});
			if ( iRet != XUI_OK ) return iRet;
			bChanged = 1;
		}
	}
	if ( pData->pTitle != NULL ) {
		if ( ((iMask & XUI_PANEL_SYNC_TITLE_FONT) != 0u) &&
		     (xuiInternalLabelGetFontOverride(pData->pTitle) != pResolved->pFont) ) {
			iRet = xuiLabelSetFont(pData->pTitle, pResolved->pFont);
			if ( iRet != XUI_OK ) return iRet;
			bChanged = 1;
		}
		if ( ((iMask & XUI_PANEL_SYNC_TITLE_COLOR) != 0u) &&
		     (xuiLabelGetTextColor(pData->pTitle) != pResolved->iTitleColor) ) {
			iRet = xuiLabelSetTextColor(pData->pTitle, pResolved->iTitleColor);
			if ( iRet != XUI_OK ) return iRet;
			bChanged = 1;
		}
		if ( ((iMask & XUI_PANEL_SYNC_TITLE_DISABLED) != 0u) &&
		     (xuiLabelGetDisabledTextColor(pData->pTitle) != pResolved->iDisabledTitleColor) ) {
			iRet = xuiLabelSetDisabledTextColor(pData->pTitle, pResolved->iDisabledTitleColor);
			if ( iRet != XUI_OK ) return iRet;
			bChanged = 1;
		}
		if ( ((iMask & XUI_PANEL_SYNC_TITLE_FLAGS) != 0u) &&
		     (xuiLabelGetTextFlags(pData->pTitle) != pResolved->iTitleFlags) ) {
			iRet = xuiLabelSetTextFlags(pData->pTitle, pResolved->iTitleFlags);
			if ( iRet != XUI_OK ) return iRet;
			bChanged = 1;
		}
	}
	if ( (pData->pClient != NULL) && ((iMask & XUI_PANEL_SYNC_CLIENT_CLIP) != 0u) ) {
		int iOverflow = pResolved->bClipClient ? XUI_OVERFLOW_CLIP : XUI_OVERFLOW_VISIBLE;
		if ( xuiWidgetGetOverflow(pData->pClient) != iOverflow ) {
			iRet = xuiWidgetSetOverflow(pData->pClient, iOverflow);
			if ( iRet != XUI_OK ) return iRet;
			bChanged = 1;
		}
	}
	/* Hiding the header can dispatch blur and allow a new layout mutation. */
	if ( (pData->pHeader != NULL) && ((iMask & XUI_PANEL_SYNC_HEADER_HEIGHT) != 0u) ) {
		int bVisible = pResolved->fHeaderHeight > 0.0f;
		if ( xuiWidgetGetVisible(pData->pHeader) != bVisible ) {
			iRet = xuiWidgetSetVisible(pData->pHeader, bVisible);
			if ( iRet != XUI_OK ) return iRet;
			bChanged = 1;
		}
	}
	if ( pChanged != NULL ) *pChanged = bChanged;
	return XUI_OK;
}

static int __xuiPanelSyncResolvedMask(xui_widget pWidget, xui_panel_data_t* pData,
	uint32_t iMask, uint32_t iDirtyFlags)
{
	xui_panel_resolved_t tResolved;
	int bChanged;
	int iRet;

	__xuiPanelResolve(pWidget, pData, &tResolved, iMask);
	iRet = __xuiPanelSyncChildrenMask(pWidget, pData, &tResolved, iMask, &bChanged);
	if ( (iRet != XUI_OK) || !bChanged || !xuiInternalWidgetIsValid(pWidget) ||
	     xuiInternalContextDestroyPending(pWidget->pContext) ) return iRet;
	return xuiWidgetInvalidate(pWidget, iDirtyFlags);
}

static int __xuiPanelPreparePaint(xui_widget pWidget)
{
	const uint32_t iMask = XUI_PANEL_SYNC_TITLE_COLOR | XUI_PANEL_SYNC_TITLE_DISABLED;
	xui_panel_data_t* pData = __xuiPanelGetData(pWidget);
	xui_panel_resolved_t tResolved;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	/* The SELF cache paints these parts, even when only a child was arranged. */
	xui_rect_t tHeader = __xuiPanelPartPaintRect(pData->pHeader);
	xui_rect_t tClient = __xuiPanelPartPaintRect(pData->pClient);
	if ( !__xuiPanelRectEqual(tHeader, pData->tPreparedHeader) ||
	     !__xuiPanelRectEqual(tClient, pData->tPreparedClient) ) {
		pData->tPreparedHeader = tHeader;
		pData->tPreparedClient = tClient;
		for ( int i = 0; i < pWidget->iCacheCount; ++i ) {
			pWidget->pCacheSlots[i].iFlags |= XUI_WIDGET_DIRTY_CACHE;
		}
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pData->pTitle == NULL ) return XUI_OK;
	if ( pData->iChromeStyleVersion != pWidget->iStyleVersion ) {
		/* Refresh the inherited title palette after a parent-only style change. */
		iRet = xuiWidgetResolveStyle(pData->pHeader);
		if ( iRet != XUI_OK ) return iRet;
		iRet = xuiWidgetResolveStyle(pData->pTitle);
		if ( iRet != XUI_OK ) return iRet;
		pData->iChromeStyleVersion = pWidget->iStyleVersion;
	}
	__xuiPanelResolve(pWidget, pData, &tResolved, iMask);
	return __xuiPanelSyncChildrenMask(pWidget, pData, &tResolved, iMask, NULL);
}

static int __xuiPanelDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( tRect.fW <= 0 || tRect.fH <= 0 || (iColor & 0xffu) == 0u ) {
		return XUI_OK;
	}
	if ( (pProxy != NULL) && (pProxy->drawRectFill != NULL) ) {
		return pProxy->drawRectFill(pProxy, pDraw, tRect, iColor);
	}
	return XUI_ERROR_NOT_INITIALIZED;
}

static int __xuiPanelDrawRectStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (fWidth <= 0.0f) || ((iColor & 0xffu) == 0u) ) {
		return XUI_OK;
	}
	if ( (pProxy != NULL) && (pProxy->drawRectStroke != NULL) ) {
		return pProxy->drawRectStroke(pProxy, pDraw, tRect, fWidth, iColor);
	}
	return XUI_ERROR_NOT_INITIALIZED;
}

static int __xuiPanelCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_panel_data_t* pData;
	xui_panel_resolved_t tResolved;
	xui_proxy pProxy;
	xui_rect_t tRect;
	xui_rect_t tHeader;
	xui_rect_t tClient;
	int iRet;

	(void)iStateId;
	(void)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiPanelResolve(pWidget, pData, &tResolved, XUI_PANEL_RESOLVE_CHROME);
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	tRect = xuiWidgetGetRect(pWidget);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	tRect = xuiInternalSnapRect(tRect);
	iRet = __xuiPanelDrawRectFill(pProxy, pDraw, tRect, tResolved.iBackgroundColor);
	if ( iRet != XUI_OK ) return iRet;
	tHeader = __xuiPanelPartPaintRect(pData->pHeader);
	iRet = __xuiPanelDrawRectFill(pProxy, pDraw, tHeader, tResolved.iHeaderColor);
	if ( iRet != XUI_OK ) return iRet;
	tClient = __xuiPanelPartPaintRect(pData->pClient);
	iRet = __xuiPanelDrawRectFill(pProxy, pDraw, tClient, tResolved.iClientColor);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiPanelDrawRectStroke(pProxy, pDraw, tRect, tResolved.fBorderWidth, tResolved.iBorderColor);
}

static int __xuiPanelPrepareLayout(xui_widget pWidget, void* pUser)
{
	xui_panel_data_t* pData;
	xui_panel_resolved_t tResolved;

	(void)pUser;
	if ( pWidget == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiPanelResolve(pWidget, pData, &tResolved, XUI_PANEL_SYNC_ALL);
	return __xuiPanelSyncChildrenMask(pWidget, pData, &tResolved, XUI_PANEL_SYNC_ALL, NULL);
}

static int __xuiPanelContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_panel_data_t* pData;
	xui_panel_resolved_t tResolved;

	(void)pUser;
	if ( (pWidget == NULL) || (pSize == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiPanelResolve(pWidget, pData, &tResolved, XUI_PANEL_SYNC_HEADER_HEIGHT);
	pSize->fX = 180.0f;
	pSize->fY = tResolved.fHeaderHeight + 64.0f;
	if ( (tConstraint.fX >= 0.0f) && (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) && (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static void __xuiPanelDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_COLUMN;
	pLayout->iWidthMode = XUI_SIZE_FIXED;
	pLayout->iHeightMode = XUI_SIZE_FIXED;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_HIDDEN;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fPreferredWidth = 240.0f;
	pLayout->fPreferredHeight = 160.0f;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiPanelDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static void __xuiPanelDestroyInitChildren(xui_widget pWidget,xui_panel_data_t* pData)
{
	if ( pData == NULL ) {
		return;
	}
	if ( pData->pTitle != NULL ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pTitle);
		pData->pTitle = NULL;
	}
	if ( pData->pIcon != NULL ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pIcon);
		pData->pIcon = NULL;
	}
	if ( pData->pHeader != NULL ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pHeader);
		pData->pHeader = NULL;
	}
	if ( pData->pClient != NULL ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pClient);
		pData->pClient = NULL;
	}
}

static int __xuiPanelInitChildren(xui_widget pWidget, xui_panel_data_t* pData)
{
	xui_label_desc_t tLabelDesc;
	xui_image_desc_t tImageDesc;
	xui_widget pHeader;
	xui_widget pIcon;
	xui_widget pTitle;
	xui_widget pClient;
	int iRet;

	pHeader = NULL;
	pIcon = NULL;
	pTitle = NULL;
	pClient = NULL;
	iRet = xuiInternalWidgetCreatePart(pWidget,NULL,&pHeader,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetCreatePart(pWidget,NULL,&pClient,NULL);
	memset(&tImageDesc, 0, sizeof(tImageDesc));
	tImageDesc.iSize = sizeof(tImageDesc);
	tImageDesc.iColor = XUI_COLOR_WHITE;
	tImageDesc.iMode = XUI_IMAGE_CONTAIN;
	tImageDesc.iAlignX = XUI_ALIGN_CENTER;
	tImageDesc.iAlignY = XUI_ALIGN_CENTER;
	if ( iRet == XUI_OK ) iRet = xuiInternalImageCreatePart(pWidget,&pIcon,&tImageDesc);
	memset(&tLabelDesc, 0, sizeof(tLabelDesc));
	tLabelDesc.iSize = sizeof(tLabelDesc);
	tLabelDesc.pFont = pData->pFont;
	tLabelDesc.sText = "";
	tLabelDesc.iTextColor = pData->iTitleColor;
	tLabelDesc.iDisabledTextColor = pData->iDisabledTitleColor;
	tLabelDesc.iTextFlags = pData->iTitleFlags | XUI_TEXT_CLIP;
	if ( iRet == XUI_OK ) iRet = xuiInternalLabelCreatePart(pWidget,&pTitle,&tLabelDesc);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pHeader);
		(void)xuiInternalWidgetDestroyPart(pWidget,pClient);
		(void)xuiInternalWidgetDestroyPart(pWidget,pIcon);
		(void)xuiInternalWidgetDestroyPart(pWidget,pTitle);
		return iRet;
	}
	pData->pHeader = pHeader;
	(void)xuiInternalWidgetBindPartSlot(pWidget,pHeader,&pData->pHeader);
	pData->pIcon = pIcon;
	(void)xuiInternalWidgetBindPartSlot(pWidget,pIcon,&pData->pIcon);
	pData->pTitle = pTitle;
	(void)xuiInternalWidgetBindPartSlot(pWidget,pTitle,&pData->pTitle);
	pData->pClient = pClient;
	(void)xuiInternalWidgetBindPartSlot(pWidget,pClient,&pData->pClient);

	iRet = xuiWidgetSetLayoutType(pHeader, XUI_LAYOUT_ROW);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pHeader, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPreferredSize(pHeader, (xui_vec2_t){0.0f, pData->fHeaderHeight});
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPadding(pHeader, __xuiPanelThickness(8.0f, 0.0f, 8.0f, 0.0f));
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetGap(pHeader, pData->fHeaderGap);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pHeader, XUI_ALIGN_STRETCH, XUI_ALIGN_START);

	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pIcon, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPreferredSize(pIcon, (xui_vec2_t){pData->fIconSize, pData->fIconSize});
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pIcon, XUI_ALIGN_START, XUI_ALIGN_CENTER);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetHitTestVisible(pIcon, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetVisible(pIcon, 0);

	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pTitle, XUI_SIZE_FILL, XUI_SIZE_FILL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlex(pTitle, 1.0f, 1.0f);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pTitle, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);

	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayoutType(pClient, XUI_LAYOUT_COLUMN);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pClient, XUI_SIZE_FILL, XUI_SIZE_FILL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlex(pClient, 1.0f, 1.0f);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPadding(pClient, __xuiPanelThickness(8.0f, 8.0f, 8.0f, 8.0f));
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetGap(pClient, 6.0f);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pClient, pData->bClipClient ? XUI_OVERFLOW_CLIP : XUI_OVERFLOW_VISIBLE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pClient, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	if ( iRet != XUI_OK ) {
		__xuiPanelDestroyInitChildren(pWidget,pData);
		return iRet;
	}

	iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pHeader,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pWidget,pHeader,pIcon,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pWidget,pHeader,pTitle,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pClient,NULL);
	if ( iRet != XUI_OK ) {
		__xuiPanelDestroyInitChildren(pWidget,pData);
		return iRet;
	}
	return XUI_OK;
}

static int __xuiPanelInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_panel_data_t* pData;
	const xui_panel_desc_t* pDesc;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pTypeData == NULL) || !__xuiPanelDescValid((const xui_panel_desc_t*)pCreateData) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = (xui_panel_data_t*)pTypeData;
	pDesc = (const xui_panel_desc_t*)pCreateData;
	memset(pData, 0, sizeof(*pData));
	pData->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
	pData->iTitleColor = (pDesc != NULL && pDesc->iTitleColor != 0) ? pDesc->iTitleColor : XUI_COLOR_RGBA(46, 70, 96, 255);
	pData->iDisabledTitleColor = (pDesc != NULL && pDesc->iDisabledTitleColor != 0) ? pDesc->iDisabledTitleColor : XUI_COLOR_RGBA(128, 141, 158, 255);
	pData->iBackgroundColor = (pDesc != NULL && pDesc->iBackgroundColor != 0) ? pDesc->iBackgroundColor : XUI_COLOR_RGBA(248, 252, 255, 255);
	pData->iHeaderColor = (pDesc != NULL && pDesc->iHeaderColor != 0) ? pDesc->iHeaderColor : XUI_COLOR_RGBA(232, 243, 251, 255);
	pData->iClientColor = (pDesc != NULL && pDesc->iClientColor != 0) ? pDesc->iClientColor : XUI_COLOR_RGBA(248, 252, 255, 255);
	pData->iBorderColor = (pDesc != NULL && pDesc->iBorderColor != 0) ? pDesc->iBorderColor : XUI_COLOR_RGBA(127, 196, 229, 255);
	pData->iTitleFlags = (pDesc != NULL && pDesc->iTitleFlags != 0) ? pDesc->iTitleFlags : (XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
	pData->fHeaderHeight = (pDesc != NULL && pDesc->fHeaderHeight > 0.0f) ? pDesc->fHeaderHeight : 28.0f;
	pData->fHeaderGap = (pDesc != NULL && pDesc->fHeaderGap > 0.0f) ? pDesc->fHeaderGap : 6.0f;
	pData->fIconSize = (pDesc != NULL && pDesc->fIconSize > 0.0f) ? pDesc->fIconSize : 16.0f;
	pData->fBorderWidth = (pDesc != NULL && pDesc->fBorderWidth > 0.0f) ? pDesc->fBorderWidth : 1.0f;
	pData->bClipClient = (pDesc == NULL) ? 1 : (pDesc->bClipClient ? 1 : 0);
	iRet = __xuiPanelInitChildren(pWidget, pData);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( pDesc != NULL ) {
		if ( pDesc->sTitle != NULL ) {
			iRet = xuiLabelSetText(pData->pTitle, pDesc->sTitle);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( pDesc->pIconSurface != NULL ) {
			iRet = xuiPanelSetIcon(pWidget, pDesc->pIconSurface, pDesc->tIconSrc);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return xuiWidgetSetTabStop(pWidget, 0);
}

static void __xuiPanelDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_panel_data_t* pData;

	(void)pWidget;
	(void)pUser;
	pData = (xui_panel_data_t*)pTypeData;
	if ( pData != NULL ) {
		memset(pData, 0, sizeof(*pData));
	}
}

static void __xuiPanelRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static void __xuiPanelRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	pType->onPreparePaint = __xuiPanelPreparePaint;
	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiPanelRegisterStyleProperty(pContext, pType, "text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiPanelRegisterStyleProperty(pContext, pType, "text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiPanelRegisterStyleProperty(pContext, pType, "text.flags", XUI_STYLE_VALUE_INT, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiPanelRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiPanelRegisterStyleProperty(pContext, pType, "panel.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPanelRegisterStyleProperty(pContext, pType, "panel.header.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPanelRegisterStyleProperty(pContext, pType, "panel.client.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPanelRegisterStyleProperty(pContext, pType, "panel.border.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiPanelRegisterStyleProperty(pContext, pType, "panel.border.width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiPanelRegisterStyleProperty(pContext, pType, "panel.header.height", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiPanelRegisterStyleProperty(pContext, pType, "panel.header.gap", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiPanelRegisterStyleProperty(pContext, pType, "panel.icon.size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiPanelRegisterStyleProperty(pContext, pType, "panel.client.clip", XUI_STYLE_VALUE_BOOL, iLayoutDirty, 0);
}

static int __xuiPanelAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_panel_data_t* pData;
	const char* sTitle;

	pData = __xuiPanelGetData(pWidget);
	if ( (pData == NULL) || (pNode == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
	sTitle = xuiLabelGetText(pData->pTitle);
	if ( (sTitle != NULL) && (sTitle[0] != '\0') ) {
		pNode->sName = sTitle;
	}
	return XUI_OK;
}

static const xui_internal_accessibility_adapter_t g_xuiPanelAccessible = {
	.getNode = __xuiPanelAccessibleNode,
	.performAction = NULL
};

XUI_API xui_widget_type xuiPanelGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "panel");
	if ( pType != NULL ) {
		__xuiPanelRegisterStyleProperties(pContext, pType);
		pType->pAccessibleAdapter = &g_xuiPanelAccessible;
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "panel";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_panel_data_t);
	tDesc.onInit = __xuiPanelInit;
	tDesc.onDestroy = __xuiPanelDestroy;
	tDesc.onLayoutPrepare = __xuiPanelPrepareLayout;
	tDesc.onContentMeasure = __xuiPanelContentMeasure;
	tDesc.onCacheRender = __xuiPanelCacheRender;
	__xuiPanelDefaultLayout(&tDesc.tLayout);
	__xuiPanelDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiPanelRegisterStyleProperties(pContext, pType);
	pType->pAccessibleAdapter = &g_xuiPanelAccessible;
	    static const size_t fontOffsets[]={offsetof(xui_panel_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
    return pType;
}

XUI_API int xuiPanelCreate(xui_context pContext, xui_widget* ppWidget, const xui_panel_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiPanelDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pType = xuiPanelGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API xui_widget xuiPanelGetHeaderWidget(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->pHeader : NULL;
}

XUI_API xui_widget xuiPanelGetIconWidget(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->pIcon : NULL;
}

XUI_API xui_widget xuiPanelGetTitleWidget(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->pTitle : NULL;
}

XUI_API xui_widget xuiPanelGetClientWidget(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->pClient : NULL;
}

XUI_API int xuiPanelAddChild(xui_widget pWidget, xui_widget pChild)
{
	xui_widget pClient;

	pClient = xuiPanelGetClientWidget(pWidget);
	if ( pClient == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiWidgetAddChild(pClient, pChild);
}

XUI_API int xuiPanelInsertBefore(xui_widget pWidget, xui_widget pChild, xui_widget pBefore)
{
	xui_widget pClient;

	pClient = xuiPanelGetClientWidget(pWidget);
	if ( pClient == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiWidgetInsertBefore(pClient, pChild, pBefore);
}

XUI_API int xuiPanelSetTitle(xui_widget pWidget, const char* sTitle)
{
	xui_panel_data_t* pData;
	xui_context pContext;
	const char* sCurrent;
	int iRet;

	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sTitle == NULL ) sTitle = "";
	sCurrent = xuiLabelGetText(pData->pTitle);
	if ( (sCurrent != NULL) && (strcmp(sCurrent, sTitle) == 0) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = xuiLabelSetText(pData->pTitle, sTitle);
	if ( iRet == XUI_OK ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
		iRet = xuiWidgetInvalidate(pWidget,
			XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API const char* xuiPanelGetTitle(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? xuiLabelGetText(pData->pTitle) : NULL;
}

XUI_API int xuiPanelSetFont(xui_widget pWidget, xui_font pFont)
{
	const uint32_t iDirtyFlags = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	xui_font_slot_update_t tFontUpdate = {0};
	xui_panel_resolved_t tResolved;
	xui_panel_data_t* pData;
	xui_context pContext;
	xui_widget pTitle;
	int iRet;

	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = pWidget->pContext;
	iRet = xuiInternalFontSlotPrepare(pContext, &pData->pFont, pFont,
		pWidget->bTypeInitialized != 0, false, &tFontUpdate);
	if ( iRet != XUI_OK ) return iRet;
	tFontUpdate.widget = pWidget;
	iRet = xuiInternalFontSlotPublish(&tFontUpdate);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&tFontUpdate, true, iRet);

	xuiInternalOperationEnter(pContext);
	__xuiPanelResolve(pWidget, pData, &tResolved, XUI_PANEL_SYNC_TITLE_FONT);
	pTitle = pData->pTitle;
	xui_font pOldOverride = xuiInternalLabelGetFontOverride(pTitle);
	if ( pTitle != NULL && pOldOverride != tResolved.pFont ) {
		xui_font pDefault = pContext->pDefaultFont;
		int bEffectiveChanged = (pOldOverride != NULL ? pOldOverride : pDefault) !=
			(tResolved.pFont != NULL ? tResolved.pFont : pDefault);
		iRet = xuiLabelSetFont(pTitle, tResolved.pFont);
		if ( xuiInternalWidgetIsValid(pWidget) && !xuiInternalContextDestroyPending(pContext) ) {
			int bPublished = iRet == XUI_OK;
			if ( !bPublished && pData->pTitle == pTitle && xuiInternalWidgetIsValid(pTitle) ) {
				/* Label may fail while invalidating or retiring its old font after publication. */
				bPublished = xuiInternalLabelGetFontOverride(pTitle) == tResolved.pFont;
				if ( !bPublished ) {
					xerror* pFirst = xrtTakeError();
					if ( xuiInternalFontSlotRestore(&tFontUpdate) != XUI_OK ) {
						/* The Panel slot is still live. Reconcile the title during layout
						 * without replacing the original failure with a recovery error. */
						xrtClearError();
						if ( xuiWidgetInvalidate(pWidget, iDirtyFlags) == XUI_ERROR_OUT_OF_MEMORY )
							(void)xuiInvalidateAll(pContext);
					}
					xrtSetErrorTake(pFirst);
				}
			}
			if ( bPublished && bEffectiveChanged ) {
				if ( iRet == XUI_OK ) iRet = xuiWidgetInvalidate(pWidget, iDirtyFlags);
				else xuiInternalWidgetMarkDirtyFlags(pWidget, iDirtyFlags);
				/* The new font is already live. Full damage reuses an existing slot
				 * if growing the damage list failed, without replacing the error. */
				if ( iRet == XUI_ERROR_OUT_OF_MEMORY ) (void)xuiInvalidateAll(pContext);
			}
		}
	}
	xuiInternalOperationLeave(pContext);
	return xuiInternalFontSlotEnd(&tFontUpdate, true, iRet);
}

XUI_API xui_font xuiPanelGetFont(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->pFont : NULL;
}

XUI_API int xuiPanelSetTitleColor(xui_widget pWidget, uint32_t iColor)
{
	xui_panel_data_t* pData;
	uint32_t iOldColor;
	int iRet;

	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iOldColor = pData->iTitleColor;
	pData->iTitleColor = iColor;
	iRet = __xuiPanelSyncResolvedMask(pWidget, pData, XUI_PANEL_SYNC_TITLE_COLOR,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) pData->iTitleColor = iOldColor;
	return iRet;
}

XUI_API uint32_t xuiPanelGetTitleColor(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->iTitleColor : 0u;
}

XUI_API int xuiPanelSetDisabledTitleColor(xui_widget pWidget, uint32_t iColor)
{
	xui_panel_data_t* pData;
	uint32_t iOldColor;
	int iRet;

	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iOldColor = pData->iDisabledTitleColor;
	pData->iDisabledTitleColor = iColor;
	iRet = __xuiPanelSyncResolvedMask(pWidget, pData, XUI_PANEL_SYNC_TITLE_DISABLED,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) pData->iDisabledTitleColor = iOldColor;
	return iRet;
}

XUI_API uint32_t xuiPanelGetDisabledTitleColor(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->iDisabledTitleColor : 0u;
}

XUI_API int xuiPanelSetTitleAlign(xui_widget pWidget, uint32_t iTextFlags)
{
	xui_panel_data_t* pData;
	uint32_t iOldFlags;
	int iRet;

	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iTextFlags |= XUI_TEXT_CLIP;
	iOldFlags = pData->iTitleFlags;
	pData->iTitleFlags = iTextFlags;
	iRet = __xuiPanelSyncResolvedMask(pWidget, pData, XUI_PANEL_SYNC_TITLE_FLAGS,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) pData->iTitleFlags = iOldFlags;
	return iRet;
}

XUI_API uint32_t xuiPanelGetTitleAlign(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->iTitleFlags : 0u;
}

XUI_API int xuiPanelSetIcon(xui_widget pWidget, xui_surface pSurface, xui_rect_t tSrc)
{
	xui_panel_data_t* pData;
	xui_context pContext;
	xui_widget pIcon;
	xui_surface pOldSurface;
	xui_call_scope_t tScope = {0};
	int bGuardOld;
	int bHeldOld;
	int iRet;

	if ( !__xuiPanelIconSourceValid(tSrc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pIcon = pData->pIcon;
	pOldSurface = xuiImageGetSurface(pIcon);
	if ( (pOldSurface == pSurface) &&
	     __xuiPanelRectEqual(xuiImageGetSource(pIcon), tSrc) &&
	     (xuiWidgetGetVisible(pIcon) == (pSurface != NULL)) ) {
		return XUI_OK;
	}
	pContext = xuiWidgetGetContext(pWidget);
	bGuardOld = pContext->pOwnedProxy != NULL && pOldSurface != NULL && pOldSurface != pSurface;
	bHeldOld = 0;
	iRet = XUI_OK;
	if ( bGuardOld ) {
		iRet = xuiCallScopeBegin(pContext, &tScope);
		if ( iRet != XUI_OK ) return iRet;
		/* The Image owns the slot, but the Panel publishes source and visibility as well. */
		iRet = xuiInternalSurfaceAdmit(pContext, pOldSurface);
		bHeldOld = iRet == XUI_OK;
	} else {
		xuiInternalOperationEnter(pContext);
	}
	if ( iRet == XUI_OK ) iRet = xuiImageSetSurface(pIcon, pSurface);
	if ( iRet == XUI_OK && xuiInternalWidgetIsValid(pIcon) && !xuiInternalContextDestroyPending(pContext) ) {
		iRet = xuiImageSetSource(pIcon, tSrc);
		if ( iRet == XUI_OK && xuiInternalWidgetIsValid(pIcon) && !xuiInternalContextDestroyPending(pContext) ) {
			iRet = xuiWidgetSetVisible(pIcon, pSurface != NULL);
		}
	}
	if ( iRet == XUI_OK && xuiInternalWidgetIsValid(pWidget) && !xuiInternalContextDestroyPending(pContext) ) {
		iRet = xuiWidgetInvalidate(pWidget,
			XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( bGuardOld ) {
		xerror* pFirst = xrtTakeError();
		if ( iRet == XUI_OK && pFirst != NULL ) iRet = XUI_ERROR_CALLBACK_FAILED;
		if ( bHeldOld ) {
			xui_cleanup_prefix_t tPrefix = {0};
			(void)xuiInternalCleanupPrefixBegin(pContext, &tPrefix, iRet, pFirst);
			xuiInternalContextCleanupOutcome(pContext, xuiInternalSurfaceRelease(pContext, pOldSurface), &iRet, &pFirst);
			(void)xuiInternalCleanupPrefixEnd(&tPrefix);
		}
		iRet = xuiInternalCallScopeEndOutcome(&tScope, iRet, &pFirst);
		xrtSetErrorTake(pFirst);
		return iRet;
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API xui_surface xuiPanelGetIconSurface(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? xuiImageGetSurface(pData->pIcon) : NULL;
}

XUI_API xui_rect_t xuiPanelGetIconSource(xui_widget pWidget)
{
	xui_panel_data_t* pData;
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? xuiImageGetSource(pData->pIcon) : tRect;
}

XUI_API int xuiPanelSetIconSize(xui_widget pWidget, float fSize)
{
	xui_panel_data_t* pData;
	float fOldSize;
	int iRet;

	pData = __xuiPanelGetData(pWidget);
	if ( (pData == NULL) || !__xuiPanelFloatValid(fSize) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( fSize < 1.0f ) {
		fSize = 1.0f;
	}
	fOldSize = pData->fIconSize;
	pData->fIconSize = fSize;
	iRet = __xuiPanelSyncResolvedMask(pWidget, pData, XUI_PANEL_SYNC_ICON_SIZE,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) pData->fIconSize = fOldSize;
	return iRet;
}

XUI_API float xuiPanelGetIconSize(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->fIconSize : 0.0f;
}

XUI_API int xuiPanelSetBackgroundColor(xui_widget pWidget, uint32_t iColor)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iBackgroundColor == iColor ) return XUI_OK;
	pData->iBackgroundColor = iColor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API uint32_t xuiPanelGetBackgroundColor(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->iBackgroundColor : 0u;
}

XUI_API int xuiPanelSetHeaderColor(xui_widget pWidget, uint32_t iColor)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iHeaderColor == iColor ) return XUI_OK;
	pData->iHeaderColor = iColor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API uint32_t xuiPanelGetHeaderColor(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->iHeaderColor : 0u;
}

XUI_API int xuiPanelSetClientColor(xui_widget pWidget, uint32_t iColor)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iClientColor == iColor ) return XUI_OK;
	pData->iClientColor = iColor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API uint32_t xuiPanelGetClientColor(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->iClientColor : 0u;
}

XUI_API int xuiPanelSetBorder(xui_widget pWidget, float fBorderWidth, uint32_t iBorderColor)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	if ( (pData == NULL) || !__xuiPanelFloatValid(fBorderWidth) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (pData->fBorderWidth == fBorderWidth) && (pData->iBorderColor == iBorderColor) ) return XUI_OK;
	pData->fBorderWidth = fBorderWidth;
	pData->iBorderColor = iBorderColor;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiPanelGetBorder(xui_widget pWidget, float* pBorderWidth, uint32_t* pBorderColor)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pBorderWidth != NULL ) *pBorderWidth = pData->fBorderWidth;
	if ( pBorderColor != NULL ) *pBorderColor = pData->iBorderColor;
	return XUI_OK;
}

XUI_API int xuiPanelSetHeaderHeight(xui_widget pWidget, float fHeight)
{
	xui_panel_data_t* pData;
	xui_context pContext;
	uint32_t iRevision;
	float fOldHeight;
	int iRet;

	pData = __xuiPanelGetData(pWidget);
	if ( (pData == NULL) || !__xuiPanelFloatValid(fHeight) ) return XUI_ERROR_INVALID_ARGUMENT;
	fOldHeight = pData->fHeaderHeight;
	pData->fHeaderHeight = fHeight;
	iRevision = ++pData->iHeaderHeightRevision;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiPanelSyncResolvedMask(pWidget, pData, XUI_PANEL_SYNC_HEADER_HEIGHT,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK && pData->iHeaderHeightRevision == iRevision ) pData->fHeaderHeight = fOldHeight;
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API float xuiPanelGetHeaderHeight(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->fHeaderHeight : 0.0f;
}

XUI_API int xuiPanelSetHeaderGap(xui_widget pWidget, float fGap)
{
	xui_panel_data_t* pData;
	float fOldGap;
	int iRet;

	pData = __xuiPanelGetData(pWidget);
	if ( (pData == NULL) || !__xuiPanelFloatValid(fGap) ) return XUI_ERROR_INVALID_ARGUMENT;
	fOldGap = pData->fHeaderGap;
	pData->fHeaderGap = fGap;
	iRet = __xuiPanelSyncResolvedMask(pWidget, pData, XUI_PANEL_SYNC_HEADER_GAP,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) pData->fHeaderGap = fOldGap;
	return iRet;
}

XUI_API float xuiPanelGetHeaderGap(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->fHeaderGap : 0.0f;
}

XUI_API int xuiPanelSetClientClip(xui_widget pWidget, int bClip)
{
	xui_panel_data_t* pData;
	int bOldClip;
	int iRet;

	pData = __xuiPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bClip = bClip ? 1 : 0;
	bOldClip = pData->bClipClient;
	pData->bClipClient = bClip;
	iRet = __xuiPanelSyncResolvedMask(pWidget, pData, XUI_PANEL_SYNC_CLIENT_CLIP,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) pData->bClipClient = bOldClip;
	return iRet;
}

XUI_API int xuiPanelGetClientClip(xui_widget pWidget)
{
	xui_panel_data_t* pData;

	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL) ? pData->bClipClient : 0;
}

XUI_API xui_rect_t xuiPanelGetHeaderRect(xui_widget pWidget)
{
	xui_panel_data_t* pData;
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL && pData->pHeader != NULL) ? xuiWidgetGetRect(pData->pHeader) : tRect;
}

XUI_API xui_rect_t xuiPanelGetIconRect(xui_widget pWidget)
{
	xui_panel_data_t* pData;
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL && pData->pIcon != NULL) ? xuiWidgetGetRect(pData->pIcon) : tRect;
}

XUI_API xui_rect_t xuiPanelGetTitleRect(xui_widget pWidget)
{
	xui_panel_data_t* pData;
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL && pData->pTitle != NULL) ? xuiWidgetGetRect(pData->pTitle) : tRect;
}

XUI_API xui_rect_t xuiPanelGetClientRect(xui_widget pWidget)
{
	xui_panel_data_t* pData;
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	pData = __xuiPanelGetData(pWidget);
	return (pData != NULL && pData->pClient != NULL) ? xuiWidgetGetRect(pData->pClient) : tRect;
}

XUI_API uint32_t xuiPanelGetState(xui_widget pWidget)
{
	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return 0u;
	}
	return xuiWidgetGetInputState(pWidget) |
		(xuiWidgetGetEffectiveEnabled(pWidget) ? 0u : XUI_WIDGET_STATE_DISABLED);
}

#endif
