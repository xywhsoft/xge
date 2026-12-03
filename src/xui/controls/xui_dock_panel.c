#include "xui_config.h"
#if XUI_ENABLE_DOCK_PANEL
#include "xui_internal.h"
#include "xui_pointer_press_internal.h"
#include "../core/xui_tab_strip_internal.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define XUI_DOCK_NODE_EMPTY 0
#define XUI_DOCK_NODE_SPLIT 1
#define XUI_DOCK_NODE_PANE 2
#define XUI_DOCK_ORIENTATION_VERTICAL 1
#define XUI_DOCK_ORIENTATION_HORIZONTAL 2
#define XUI_DOCK_DRAG_NONE 0
#define XUI_DOCK_DRAG_SPLITTER 1
#define XUI_DOCK_DRAG_FLOAT 2
#define XUI_DOCK_DRAG_DOCKED 3
#define XUI_DOCK_DRAG_FLOAT_RESIZE 4
#define XUI_DOCK_DRAG_AUTO_HIDE_RESIZE 5
#define XUI_DOCK_DRAG_THRESHOLD 6.0f
#define XUI_DOCK_RESIZE_LEFT XUI_WINDOW_EDGE_LEFT
#define XUI_DOCK_RESIZE_TOP XUI_WINDOW_EDGE_TOP
#define XUI_DOCK_RESIZE_RIGHT XUI_WINDOW_EDGE_RIGHT
#define XUI_DOCK_RESIZE_BOTTOM XUI_WINDOW_EDGE_BOTTOM
#define XUI_DOCK_PANEL_MENU_TITLE_COUNT 5
#define XUI_DOCK_PANEL_TOOLTIP_TEXT_COUNT 5

typedef struct xui_dock_panel_data_t xui_dock_panel_data_t;

typedef struct xui_dock_window_slot_t {
	int bUsed;
	int iWindow;
	int iPane;
	int iState;
	int iRegion;
	int iLastRegion;
	int iAutoHideRegion;
	int iLastSide;
	int iLastTabIndex;
	int bClosable;
	int bDockable;
	int bMovable;
	int bResizable;
	uint32_t iResizeEdges;
	float fMinWidth;
	float fMinHeight;
	char sTitle[XUI_DOCK_PANEL_TITLE_CAPACITY];
	xui_font pTitleWidthFont;
	uint32_t iTitleWidthDpiGeneration;
	float fTitleWidth;
	xui_widget pPanelWidget;
	xui_widget pHostWidget;
	xui_widget pClientWidget;
	xui_widget pCloseButtonWidget;
	xui_widget pPinButtonWidget;
	xui_surface pIconSurface;
	xui_rect_t tIconSrc;
	int bHasIcon;
	xui_rect_t tFloatRect;
	xui_rect_t tLastDockRect;
	xui_rect_t tRect;
	xui_rect_t tClientRect;
	xui_rect_t tTabRect;
	xui_rect_t tTabCloseRect;
	xui_rect_t tAutoHideRect;
	xui_surface pAutoHideLabelSurface;
	xui_font pAutoHideLabelFont;
	int iAutoHideLabelWidth;
	int iAutoHideLabelHeight;
	int bAutoHideLabelDirty;
    int bAutoHideLabelUpdating;
	void* pUser;
	xui_dock_panel_data_t* pOwner;
	bool bValueReady;
} xui_dock_window_slot_t;

typedef struct xui_dock_pane_slot_t {
	int bUsed;
	int iPane;
	int iNode;
	int iRegion;
	int arrWindows[XUI_DOCK_PANEL_PANE_WINDOW_CAPACITY];
	int iWindowCount;
	int iActiveIndex;
	int iHoverPart;
	xui_rect_t tRect;
	xui_rect_t tCaptionRect;
	xui_rect_t tTabStripRect;
	xui_rect_t tClientRect;
	xui_rect_t tCloseRect;
	xui_rect_t tPinRect;
	xui_rect_t tOptionRect;
	xui_rect_t tOverflowRect;
	xui_rect_t tScrollBackwardRect;
	xui_rect_t tScrollForwardRect;
	int iFirstVisibleTab;
	int iVisibleTabCount;
	int iMaxFirstVisibleTab;
	int bRevealActiveTab;
	int bOverflow;
} xui_dock_pane_slot_t;

typedef struct xui_dock_node_slot_t {
	int bUsed;
	int iNode;
	int iType;
	int iParent;
	int iFirst;
	int iSecond;
	int iPane;
	int iOrientation;
	float fRatio;
	xui_rect_t tRect;
	xui_rect_t tSplitterRect;
	xlayout_node_t iLayoutNode;
	xlayout_node_t iLayoutDivider;
} xui_dock_node_slot_t;

typedef struct xui_dock_region_slot_t {
	int iRootNode;
	int iSizeMode;
	float fValue;
	float fMinSize;
	float fMaxSize;
	int bVisible;
	xui_rect_t tRect;
	xui_rect_t tSplitterRect;
} xui_dock_region_slot_t;

struct xui_dock_panel_data_t {
	/* The table is installed on the first non-null assignment. */
	xvalue** ppWindowValues;
	bool bClearingWindowValues;
	xlayout_context_t* pLayoutContext;
	xlayout_node_t iRegionLayoutRoot;
	xlayout_node_t arrRegionLayoutAreas[XUI_DOCK_PANEL_REGION_COUNT];
	xlayout_node_t arrRegionLayoutSplitters[4];
	xui_font pFont;
	xui_font pMenuFont;
	int bOptionMenuFontOverride;
	int bOverflowMenuFontOverride;
	xui_dock_panel_metrics_t tMetrics;
	xui_dock_panel_colors_t tColors;
	xui_widget pWidget;
	xui_dock_panel_colors_t tPaintColors;
	uint32_t iColorStyleHash;
	int bPaintColorsValid;
	int bChromeColorsDirty;
	xui_dock_region_slot_t arrRegions[XUI_DOCK_PANEL_REGION_COUNT];
	xui_dock_window_slot_t arrWindows[XUI_DOCK_PANEL_WINDOW_CAPACITY];
	xui_dock_pane_slot_t arrPanes[XUI_DOCK_PANEL_PANE_CAPACITY];
	xui_dock_node_slot_t arrNodes[XUI_DOCK_PANEL_NODE_CAPACITY];
	int arrFloatOrder[XUI_DOCK_PANEL_WINDOW_CAPACITY];
	int iWindowCount;
	int iPaneCount;
	int iNodeCount;
	int iFloatCount;
	int iHoverType;
	int iHoverWindow;
	int iHoverPane;
	int iHoverNode;
	int iHoverRegion;
	int iDragType;
	int iDragNode;
	int iDragRegion;
	int iDragPane;
	int iDragWindow;
	int iDragSourceIndex;
	int iDragInsertIndex;
	int iDragSide;
	int bDragFloating;
	xui_pointer_owner_t tPointerOwner;
	xui_widget pPointerCaptureWidget;
	float fDragStartX;
	float fDragStartY;
	float fDragStartRatio;
	float fDragPendingValue;
	xui_rect_t tDragStartRect;
	xui_rect_t tDragPendingRect;
	xui_dock_drop_info_t tDragPreview;
	xui_dock_drop_info_t tDragIndicator;
	xui_dock_window_state_proc onStateChanged;
	void* pStateUser;
	xui_dock_active_proc onActiveChanged;
	void* pActiveUser;
	xui_dock_window_close_proc onClose;
	void* pCloseUser;
	xui_dock_context_proc onContext;
	void* pContextUser;
	xui_widget pOptionMenu;
	xui_widget pOverflowMenu;
	xui_widget pPressedHostButton;
	char* arrMenuTitle[XUI_DOCK_PANEL_MENU_TITLE_COUNT];
	char* arrTooltipText[XUI_DOCK_PANEL_TOOLTIP_TEXT_COUNT];
	xui_widget pDragOverlayWidget;
	int iMenuPane;
	int iPendingFocusWindow;
	int iAutoHideExpandWindow;
	int iAutoHideReturnWindow;
	int bAutoHidePointerFocus;
	int bAutoHideReturnFromDock;
	xui_widget pAutoHideReturnFocus;
	xui_lifetime_link_t tAutoHideReturnFocusWatch;
	xui_rect_t tAutoHideExpandRect;
	xui_rect_t tAutoHideExpandClientRect;
	xui_rect_t tAutoHidePinRect;
	xui_rect_t tAutoHideCloseRect;
	uint64_t iModelGeneration;
	int iChangeCount;
	int iLayoutChangeCount;
	int iWindowChangeCount;
	int bTabScrollButtonsVisible;
};

static xui_dock_panel_data_t* __xuiDockPanelGetData(xui_widget pWidget);
static int __xuiDockPanelPrepare(xui_widget pWidget, void* pUser);
static int __xuiDockPanelLayoutChildren(xui_widget pWidget, xui_rect_t tRect, void* pUser);
static int __xuiDockPanelLayoutComplete(xui_widget pWidget, xui_rect_t tRect, void* pUser);
static int __xuiDockOpenPaneMenu(xui_widget pWidget, xui_dock_panel_data_t* pData, int iPane);
static int __xuiDockOpenOverflowMenu(xui_widget pWidget, xui_dock_panel_data_t* pData, int iPane);
static void __xuiDockWindowFrameMetrics(xui_dock_window_slot_t* pWin,
	int bAutoHide, xui_internal_window_frame_metrics_t* pMetrics);
static xui_rect_t __xuiDockClampFloatRect(xui_widget pPanel, xui_dock_window_slot_t* pWin, xui_rect_t r);
static void __xuiDockSetHostLayer(xui_dock_window_slot_t* pWin);
static void __xuiDockRefreshHostInputOrder(xui_dock_panel_data_t* pData);
static int __xuiDockPointerTargetIsFloatingHost(xui_dock_panel_data_t* pData, xui_widget pTarget);
static const char* __xuiDockTooltipTextForId(xui_context pContext, xui_dock_panel_data_t* pData, int iTooltip);
static int __xuiDockDragOverlayRender(xui_widget pOverlay, xui_draw_context pDraw, uint32_t iStateId, void* pUser);
static void __xuiDockSyncDragOverlay(xui_widget pWidget, xui_dock_panel_data_t* pData);
static float __xuiDockNodeMinimumAxis(xui_dock_panel_data_t* pData, int iNode, int iOrientation);
static int __xuiDockWidgetIsDescendantOf(xui_widget pWidget, xui_widget pAncestor);



/* Typed native snapshot, retained through the callback's physical return.
 * Scalar arguments and caller-owned hit snapshots precede reentrant Hold. */
static int __xuiOwnedInvoke_xuiDockPanelSetContextMenu(xui_widget widget,xui_dock_panel_data_t* data,xui_dock_context_proc selected,void* user,const xui_dock_hit_t* pHit,float fX,float fY)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings)return selected(widget,pHit,fX,fY,user);
    xui_callback_snapshot_t snapshot={0};
    int status=xuiInternalCallbackSnapshotBeginReported(widget,&data->onContext,&user,&snapshot);
    if(status!=XUI_OK)return status;
    int value=selected(widget,pHit,fX,fY,user);
    status=value<0 ? value:XUI_OK;
    xerror* first=status!=XUI_OK ? xrtTakeError():NULL;
    int ended=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);
    return ended!=XUI_OK ? ended:value;
}
static float __xuiDockMin(float a, float b) { return (a < b) ? a : b; }
static float __xuiDockMax(float a, float b) { return (a > b) ? a : b; }
static float __xuiDockAbs(float a) { return (a < 0.0f) ? -a : a; }

static int __xuiDockDimensionValid(float fValue)
{
	return isfinite(fValue) && fValue >= 0.0f && fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiDockCoordinateValid(float fValue)
{
	return isfinite(fValue) && fValue >= -XUI_LAYOUT_UNBOUNDED && fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiDockRectValid(xui_rect_t tRect)
{
	return __xuiDockCoordinateValid(tRect.fX) && __xuiDockCoordinateValid(tRect.fY) &&
		__xuiDockDimensionValid(tRect.fW) && __xuiDockDimensionValid(tRect.fH);
}

static int __xuiDockMetricsValid(const xui_dock_panel_metrics_t* pMetrics)
{
	if ( pMetrics == NULL ) return 0;
	if ( !__xuiDockDimensionValid(pMetrics->fCaptionHeight) ||
	     !__xuiDockDimensionValid(pMetrics->fTabStripHeight) ||
	     !__xuiDockDimensionValid(pMetrics->fButtonSize) ||
	     !__xuiDockDimensionValid(pMetrics->fButtonGap) ||
	     !__xuiDockDimensionValid(pMetrics->fBorderWidth) ||
	     !__xuiDockDimensionValid(pMetrics->fSplitterSize) ||
	     !__xuiDockDimensionValid(pMetrics->fSplitterHitSize) ||
	     !__xuiDockDimensionValid(pMetrics->fMinPaneWidth) ||
	     !__xuiDockDimensionValid(pMetrics->fMinPaneHeight) ||
	     !__xuiDockDimensionValid(pMetrics->fTabMinWidth) ||
	     !__xuiDockDimensionValid(pMetrics->fTabMaxWidth) ||
	     !__xuiDockDimensionValid(pMetrics->fTabPaddingX) ||
	     !__xuiDockDimensionValid(pMetrics->fFloatTitleHeight) ||
	     !__xuiDockDimensionValid(pMetrics->fFloatBorderWidth) ||
	     !__xuiDockDimensionValid(pMetrics->fAutoHideStripSize) ) return 0;
	return pMetrics->fTabMaxWidth >= pMetrics->fTabMinWidth;
}

static int __xuiDockDescValid(const xui_dock_panel_desc_t* pDesc)
{
	if ( pDesc == NULL ) return 1;
	if ( pDesc->iSize != 0 && pDesc->iSize < sizeof(*pDesc) ) return 0;
	return !pDesc->bHasMetrics || __xuiDockMetricsValid(&pDesc->tMetrics);
}

static const struct {
	const char* sName;
	size_t iOffset;
} __xuiDockColorProperties[] = {
	{"dockpanel.background.color", offsetof(xui_dock_panel_colors_t, iBackgroundColor)},
	{"dockpanel.pane.color", offsetof(xui_dock_panel_colors_t, iPaneColor)},
	{"dockpanel.client.color", offsetof(xui_dock_panel_colors_t, iClientColor)},
	{"dockpanel.caption.color", offsetof(xui_dock_panel_colors_t, iCaptionColor)},
	{"dockpanel.caption.active_color", offsetof(xui_dock_panel_colors_t, iActiveCaptionColor)},
	{"dockpanel.caption.text_color", offsetof(xui_dock_panel_colors_t, iCaptionTextColor)},
	{"dockpanel.caption.active_text_color", offsetof(xui_dock_panel_colors_t, iActiveCaptionTextColor)},
	{"dockpanel.tab.color", offsetof(xui_dock_panel_colors_t, iTabColor)},
	{"dockpanel.tab.hover_color", offsetof(xui_dock_panel_colors_t, iTabHoverColor)},
	{"dockpanel.tab.active_color", offsetof(xui_dock_panel_colors_t, iActiveTabColor)},
	{"dockpanel.tab.text_color", offsetof(xui_dock_panel_colors_t, iTabTextColor)},
	{"dockpanel.tab.active_text_color", offsetof(xui_dock_panel_colors_t, iActiveTabTextColor)},
	{"dockpanel.border.color", offsetof(xui_dock_panel_colors_t, iBorderColor)},
	{"dockpanel.focus.color", offsetof(xui_dock_panel_colors_t, iFocusColor)},
	{"dockpanel.splitter.color", offsetof(xui_dock_panel_colors_t, iSplitterColor)},
	{"dockpanel.splitter.hover_color", offsetof(xui_dock_panel_colors_t, iSplitterHoverColor)},
	{"dockpanel.splitter.active_color", offsetof(xui_dock_panel_colors_t, iSplitterActiveColor)},
	{"dockpanel.button.color", offsetof(xui_dock_panel_colors_t, iButtonColor)},
	{"dockpanel.button.hover_color", offsetof(xui_dock_panel_colors_t, iButtonHoverColor)},
	{"dockpanel.button.active_color", offsetof(xui_dock_panel_colors_t, iButtonActiveColor)},
	{"dockpanel.auto_hide.color", offsetof(xui_dock_panel_colors_t, iAutoHideColor)},
	{"dockpanel.auto_hide.hover_color", offsetof(xui_dock_panel_colors_t, iAutoHideHoverColor)},
	{"dockpanel.float.title_color", offsetof(xui_dock_panel_colors_t, iFloatTitleColor)},
	{"dockpanel.float.border_color", offsetof(xui_dock_panel_colors_t, iFloatBorderColor)}
};

static uint32_t __xuiDockStyleColor(xui_dock_panel_data_t* pData, const char* sName, uint32_t iBase)
{
	xui_style_property_t tProperty;
	if ( xuiWidgetGetResolvedStyleProperty(pData->pWidget, sName, &tProperty) == XUI_OK &&
	     tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) return tProperty.tValue.iColor;
	return iBase;
}

static int __xuiDockHasStyleColor(xui_dock_panel_data_t* pData, const char* sName)
{
	xui_style_property_t tProperty;
	return xuiWidgetGetResolvedStyleProperty(pData->pWidget, sName, &tProperty) == XUI_OK &&
		tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR;
}

static const xui_dock_panel_colors_t* __xuiDockColors(xui_dock_panel_data_t* pData)
{
	uint32_t iHash = xuiWidgetGetStyleHash(pData->pWidget);
	size_t i;
	if ( pData->bPaintColorsValid && pData->iColorStyleHash == iHash ) return &pData->tPaintColors;
	pData->tPaintColors = pData->tColors;
	for ( i = 0; i < sizeof(__xuiDockColorProperties) / sizeof(__xuiDockColorProperties[0]); ++i ) {
		uint32_t* pColor = (uint32_t*)((char*)&pData->tPaintColors + __xuiDockColorProperties[i].iOffset);
		*pColor = __xuiDockStyleColor(pData, __xuiDockColorProperties[i].sName, *pColor);
	}
	pData->iColorStyleHash = iHash;
	pData->bPaintColorsValid = 1;
	pData->bChromeColorsDirty = 1;
	return &pData->tPaintColors;
}

static xui_font __xuiDockResolveFont(xui_widget pWidget, xui_font pOverride)
{
	xui_style_property_t tProperty = {.iSize = sizeof(tProperty)};
	xui_context pContext = xuiWidgetGetContext(pWidget);
	if ( xuiWidgetGetResolvedStyleProperty(pWidget, "font.name", &tProperty) == XUI_OK &&
	     tProperty.tValue.iType == XUI_STYLE_VALUE_STRING && tProperty.tValue.sText != NULL ) {
		xui_font pFont = xuiFindFont(pContext, tProperty.tValue.sText);
		if ( pFont != NULL ) return pFont;
	}
	return pOverride != NULL ? pOverride : xuiGetDefaultFont(pContext);
}

static int __xuiDockSyncMenuFonts(xui_dock_panel_data_t* pData, xui_font pFont, int bForce)
{
	xui_font pOptionFont = xuiInternalMenuGetFontOverride(pData->pOptionMenu);
	xui_font pOverflowFont = xuiInternalMenuGetFontOverride(pData->pOverflowMenu);
	int bOption;
	int bOverflow;
	int iRet;
	/* The public menu widgets may have fonts selected independently of the panel. */
	if ( pOptionFont != pData->pMenuFont ) pData->bOptionMenuFontOverride = 1;
	if ( pOverflowFont != pData->pMenuFont ) pData->bOverflowMenuFontOverride = 1;
	bOption = pData->pOptionMenu != NULL && (bForce || !pData->bOptionMenuFontOverride);
	bOverflow = pData->pOverflowMenu != NULL && (bForce || !pData->bOverflowMenuFontOverride);
	iRet = bOption ? xuiMenuSetFont(pData->pOptionMenu, pFont) : XUI_OK;
	if ( iRet == XUI_OK && bOverflow ) {
		iRet = xuiMenuSetFont(pData->pOverflowMenu, pFont);
		if ( iRet != XUI_OK && bOption ) (void)xuiMenuSetFont(pData->pOptionMenu, pOptionFont);
	}
	if ( iRet == XUI_OK ) {
		pData->pMenuFont = pFont;
		if ( bForce ) pData->bOptionMenuFontOverride = pData->bOverflowMenuFontOverride = 0;
	}
	return iRet;
}

static void __xuiDockRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	static const char* arrExtraNames[] = {
		"dockpanel.button.icon_color", "dockpanel.button.disabled_color",
		"dockpanel.button.close_icon_color", "dockpanel.auto_hide.border_color",
		"dockpanel.drag.indicator_color", "dockpanel.tab.disabled_border_color",
		"dockpanel.tab.disabled_text_color", "dockpanel.tab.indicator_color",
		"dockpanel.drag.insert_border_color", "dockpanel.drag.preview_color",
		"dockpanel.drag.preview_border_color", "dockpanel.drag.preview_inner_border_color"
	};
	xui_style_property_info_t tInfo;
	size_t i, iCount = sizeof(__xuiDockColorProperties) / sizeof(__xuiDockColorProperties[0]);
	if ( xuiStyleFindProperty(pContext, "font.name") == 0 ) {
		tInfo = (xui_style_property_info_t){.iSize = sizeof(tInfo), .sName = "font.name",
			.iValueType = XUI_STYLE_VALUE_STRING, .iFlags = XUI_STYLE_PROPERTY_INHERITED,
			.iDirtyFlags = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER};
		(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
	}
	for ( i = 0; i < iCount + sizeof(arrExtraNames) / sizeof(arrExtraNames[0]); ++i ) {
		const char* sName = i < iCount ? __xuiDockColorProperties[i].sName : arrExtraNames[i - iCount];
		if ( xuiStyleFindProperty(pContext, sName) != 0 ) continue;
		memset(&tInfo, 0, sizeof(tInfo));
		tInfo.iSize = sizeof(tInfo);
		tInfo.sName = sName;
		tInfo.pWidgetType = pType;
		tInfo.iValueType = XUI_STYLE_VALUE_COLOR;
		tInfo.iDirtyFlags = XUI_STYLE_DIRTY_DEFAULT;
		tInfo.iFlags = XUI_STYLE_PROPERTY_INHERITED;
		(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
	}
}

static xui_rect_t __xuiDockAdornerWorldRect(xui_widget pPanel, xui_rect_t tRect)
{
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pPanel);
	tRect.fX += tWorld.fX;
	tRect.fY += tWorld.fY;
	return tRect;
}

static int __xuiDockShowAdorner(xui_widget pPanel, xui_dock_panel_data_t* pData,
	xui_rect_t tRect, int iType, uint32_t iColor, float fWidth)
{
	xui_drag_adorner_primitive_t tPrimitive;

	if ( (pPanel == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(&tPrimitive, 0, sizeof(tPrimitive));
	tPrimitive.iType = iType;
	tPrimitive.tRect = __xuiDockAdornerWorldRect(pPanel, tRect);
	tPrimitive.fWidth = fWidth;
	tPrimitive.iColor = iColor;
	return xuiInternalDragAdornerSet(xuiWidgetGetContext(pPanel), pPanel, &tPrimitive, 1);
}

static void __xuiDockHideAdorner(xui_widget pPanel)
{
	if ( pPanel != NULL ) xuiInternalDragAdornerHide(xuiWidgetGetContext(pPanel), pPanel);
}

static float __xuiDockClamp(float v, float mn, float mx)
{
	if ( mx < mn ) mx = mn;
	if ( v < mn ) return mn;
	if ( v > mx ) return mx;
	return v;
}

static xui_rect_t __xuiDockSplitterHitRect(xui_dock_panel_data_t* pData,
	xui_rect_t tRect, int iOrientation)
{
	float fExpand;
	if ( iOrientation == XUI_DOCK_ORIENTATION_VERTICAL ) {
		fExpand = __xuiDockMax(0.0f, pData->tMetrics.fSplitterHitSize - tRect.fW) * 0.5f;
		return xuiInternalRectFromFloatNearest(tRect.fX - fExpand, tRect.fY,
			tRect.fW + fExpand * 2.0f, tRect.fH);
	} else {
		fExpand = __xuiDockMax(0.0f, pData->tMetrics.fSplitterHitSize - tRect.fH) * 0.5f;
		return xuiInternalRectFromFloatNearest(tRect.fX, tRect.fY - fExpand,
			tRect.fW, tRect.fH + fExpand * 2.0f);
	}
}

static int __xuiDockAlpha(uint32_t c)
{
	return (int)(c & 0xffu);
}

static int __xuiDockRectRenderable(xui_rect_t r)
{
	return (r.fW > 0.0f) && (r.fH > 0.0f);
}

static int __xuiDockUtf8Continuation(const char* s, int i)
{
	unsigned char c;
	if ( s == NULL || i < 0 || s[i] == '\0' ) return 0;
	c = (unsigned char)s[i];
	return (c & 0xc0u) == 0x80u;
}

static int __xuiDockUtf8SequenceLength(const char* s)
{
	unsigned char c;
	if ( s == NULL || s[0] == '\0' ) return 0;
	c = (unsigned char)s[0];
	if ( c < 128u ) return 1;
	if ( (c & 0xe0u) == 0xc0u && __xuiDockUtf8Continuation(s, 1) ) return 2;
	if ( (c & 0xf0u) == 0xe0u && __xuiDockUtf8Continuation(s, 1) && __xuiDockUtf8Continuation(s, 2) ) return 3;
	if ( (c & 0xf8u) == 0xf0u && __xuiDockUtf8Continuation(s, 1) && __xuiDockUtf8Continuation(s, 2) && __xuiDockUtf8Continuation(s, 3) ) return 4;
	return 1;
}

static float __xuiDockStringWidthGuess(const char* s)
{
	float w = 0.0f;
	unsigned char c;
	if ( s == NULL ) return 0.0f;
	while ( *s != '\0' ) {
		c = (unsigned char)*s;
		if ( c < 128u ) {
			w += 7.0f;
			s++;
		} else {
			w += 12.0f;
			s += __xuiDockUtf8SequenceLength(s);
		}
	}
	return w;
}

static float __xuiDockMeasureTitle(xui_proxy pProxy, xui_font pFont, uint32_t iDpiGeneration,
	xui_dock_window_slot_t* pWin)
{
	xui_text_item_t tItem = {.iSize = sizeof(tItem), .pFont = pFont, .sText = pWin->sTitle,
		.iTextSize = -1, .iFlags = XUI_TEXT_SHAPE_DEFAULT};
	xui_vec2_t tSize;
	if ( pFont == NULL || pProxy == NULL || pProxy->textMeasure == NULL ) return __xuiDockStringWidthGuess(pWin->sTitle);
	if ( pWin->pTitleWidthFont == pFont && pWin->iTitleWidthDpiGeneration == iDpiGeneration ) return pWin->fTitleWidth;
	if ( pProxy->textMeasure(pProxy, &tItem, &tSize) == XUI_OK && isfinite(tSize.fX) && tSize.fX >= 0.0f ) {
		pWin->pTitleWidthFont = pFont;
		pWin->iTitleWidthDpiGeneration = iDpiGeneration;
		pWin->fTitleWidth = tSize.fX;
		return tSize.fX;
	}
	return __xuiDockStringWidthGuess(pWin->sTitle);
}

static int __xuiDockRectContains(xui_rect_t r, float x, float y)
{
	return (x >= r.fX) && (y >= r.fY) && (x < r.fX + r.fW) && (y < r.fY + r.fH);
}

static xui_rect_t __xuiDockRect(float x, float y, float w, float h)
{
	return xuiInternalRectFromFloatNearest(x, y, w, h);
}

static xui_rect_t __xuiDockInset(xui_rect_t r, float x, float y)
{
	return __xuiDockRect(r.fX + x, r.fY + y, r.fW - x * 2.0f, r.fH - y * 2.0f);
}

static xui_rect_t __xuiDockOffsetRect(xui_rect_t r, float x, float y)
{
	return __xuiDockRect(r.fX - x, r.fY - y, r.fW, r.fH);
}

/* Drag ratios must use the same unrounded tracks as the layout engine. */
static xlayout_rect_t __xuiDockLayoutFloatRect(xui_dock_panel_data_t* pData,
	xlayout_node_t iNode, xui_rect_t tFallback)
{
	xlayout_result_t tResult;
	if ( pData->pLayoutContext != NULL && xLayoutNodeGetResult(pData->pLayoutContext, iNode, &tResult) ) {
		return tResult.rect;
	}
	return (xlayout_rect_t){tFallback.fX, tFallback.fY, tFallback.fW, tFallback.fH};
}

static void __xuiDockCopy(char* dst, int cap, const char* src)
{
	if ( (dst == NULL) || (cap <= 0) ) return;
	if ( src == NULL ) src = "";
	strncpy(dst, src, (size_t)cap - 1u);
	dst[cap - 1] = '\0';
	xuiInternalUtf8TrimIncomplete(dst);
}

static int __xuiDockRegionValid(int iRegion)
{
	return (iRegion >= 0) && (iRegion < XUI_DOCK_PANEL_REGION_COUNT);
}

static int __xuiDockSideValid(int iSide)
{
	return (iSide >= XUI_DOCK_PANEL_SIDE_NONE) && (iSide <= XUI_DOCK_PANEL_SIDE_FILL);
}

static int __xuiDockSideIsSplit(int iSide)
{
	return (iSide == XUI_DOCK_PANEL_SIDE_LEFT) ||
	       (iSide == XUI_DOCK_PANEL_SIDE_RIGHT) ||
	       (iSide == XUI_DOCK_PANEL_SIDE_TOP) ||
	       (iSide == XUI_DOCK_PANEL_SIDE_BOTTOM);
}

static int __xuiDockRegionFromSide(int iSide)
{
	switch ( iSide ) {
	case XUI_DOCK_PANEL_SIDE_LEFT: return XUI_DOCK_PANEL_REGION_LEFT;
	case XUI_DOCK_PANEL_SIDE_RIGHT: return XUI_DOCK_PANEL_REGION_RIGHT;
	case XUI_DOCK_PANEL_SIDE_TOP: return XUI_DOCK_PANEL_REGION_TOP;
	case XUI_DOCK_PANEL_SIDE_BOTTOM: return XUI_DOCK_PANEL_REGION_BOTTOM;
	default: return XUI_DOCK_PANEL_REGION_DOCUMENT;
	}
}

static int __xuiDockRegionIsAutoHideSide(int iRegion)
{
	return (iRegion == XUI_DOCK_PANEL_REGION_LEFT) ||
	       (iRegion == XUI_DOCK_PANEL_REGION_RIGHT) ||
	       (iRegion == XUI_DOCK_PANEL_REGION_TOP) ||
	       (iRegion == XUI_DOCK_PANEL_REGION_BOTTOM);
}

static int __xuiDockAutoHideRegionFromLast(int iLastRegion, int iLastSide)
{
	if ( __xuiDockRegionIsAutoHideSide(iLastRegion) ) return iLastRegion;
	if ( (iLastRegion == XUI_DOCK_PANEL_REGION_DOCUMENT) && __xuiDockSideIsSplit(iLastSide) ) {
		return __xuiDockRegionFromSide(iLastSide);
	}
	return -1;
}

static int __xuiDockWindowAutoHideRegion(const xui_dock_window_slot_t* pWin)
{
	int iRegion;
	if ( pWin == NULL ) return XUI_DOCK_PANEL_REGION_LEFT;
	if ( __xuiDockRegionIsAutoHideSide(pWin->iAutoHideRegion) ) return pWin->iAutoHideRegion;
	iRegion = __xuiDockAutoHideRegionFromLast(pWin->iLastRegion, pWin->iLastSide);
	return __xuiDockRegionIsAutoHideSide(iRegion) ? iRegion : XUI_DOCK_PANEL_REGION_LEFT;
}

static void __xuiDockDefaultMetrics(xui_dock_panel_metrics_t* m)
{
	memset(m, 0, sizeof(*m));
	m->iSize = sizeof(*m);
	m->fCaptionHeight = 24.0f;
	m->fTabStripHeight = 25.0f;
	m->fButtonSize = 16.0f;
	m->fButtonGap = 4.0f;
	m->fBorderWidth = 1.0f;
	m->fSplitterSize = 3.0f;
	m->fSplitterHitSize = 11.0f;
	m->fMinPaneWidth = 96.0f;
	m->fMinPaneHeight = 72.0f;
	m->fTabMinWidth = 68.0f;
	m->fTabMaxWidth = 150.0f;
	m->fTabPaddingX = 12.0f;
	m->fFloatTitleHeight = 27.0f;
	m->fFloatBorderWidth = 1.0f;
	m->fAutoHideStripSize = 24.0f;
}

static void __xuiDockDefaultColors(xui_dock_panel_colors_t* c)
{
	memset(c, 0, sizeof(*c));
	c->iBackgroundColor = XUI_COLOR_RGBA(232, 241, 250, 255);
	c->iPaneColor = XUI_COLOR_RGBA(246, 250, 254, 255);
	c->iClientColor = XUI_COLOR_RGBA(250, 253, 255, 255);
	c->iCaptionColor = XUI_COLOR_RGBA(226, 238, 249, 255);
	c->iActiveCaptionColor = XUI_COLOR_RGBA(46, 125, 215, 255);
	c->iCaptionTextColor = XUI_COLOR_RGBA(45, 65, 88, 255);
	c->iActiveCaptionTextColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	c->iTabColor = XUI_COLOR_RGBA(235, 244, 252, 255);
	c->iTabHoverColor = XUI_COLOR_RGBA(219, 236, 250, 255);
	c->iActiveTabColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	c->iTabTextColor = XUI_COLOR_RGBA(55, 76, 99, 255);
	c->iActiveTabTextColor = XUI_COLOR_RGBA(35, 55, 76, 255);
	c->iBorderColor = XUI_COLOR_RGBA(145, 176, 207, 255);
	c->iFocusColor = XUI_COLOR_RGBA(47, 125, 214, 255);
	c->iSplitterColor = XUI_COLOR_RGBA(211, 226, 240, 255);
	c->iSplitterHoverColor = XUI_COLOR_RGBA(177, 207, 235, 255);
	c->iSplitterActiveColor = XUI_COLOR_RGBA(56, 138, 220, 255);
	c->iButtonColor = XUI_COLOR_RGBA(70, 99, 128, 255);
	c->iButtonHoverColor = XUI_COLOR_RGBA(41, 118, 200, 255);
	c->iButtonActiveColor = XUI_COLOR_RGBA(20, 88, 162, 255);
	c->iAutoHideColor = XUI_COLOR_RGBA(225, 239, 250, 255);
	c->iAutoHideHoverColor = XUI_COLOR_RGBA(202, 226, 247, 255);
	c->iFloatTitleColor = XUI_COLOR_RGBA(47, 125, 214, 255);
	c->iFloatBorderColor = XUI_COLOR_RGBA(47, 125, 214, 255);
}

static void __xuiDockDefaults(xui_dock_panel_data_t* pData)
{
	int i;
	memset(pData, 0, sizeof(*pData));
	__xuiDockDefaultMetrics(&pData->tMetrics);
	__xuiDockDefaultColors(&pData->tColors);
	for ( i = 0; i < XUI_DOCK_PANEL_REGION_COUNT; i++ ) {
		pData->arrRegions[i].iRootNode = -1;
		pData->arrRegions[i].iSizeMode = XUI_DOCK_PANEL_SIZE_PORTION;
		pData->arrRegions[i].fValue = 0.24f;
		pData->arrRegions[i].fMinSize = 96.0f;
		pData->arrRegions[i].fMaxSize = 0.0f;
		pData->arrRegions[i].bVisible = 1;
	}
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		pData->arrFloatOrder[i] = -1;
	}
	pData->arrRegions[XUI_DOCK_PANEL_REGION_DOCUMENT].fValue = 1.0f;
	pData->arrRegions[XUI_DOCK_PANEL_REGION_TOP].fValue = 0.28f;
	pData->arrRegions[XUI_DOCK_PANEL_REGION_BOTTOM].fValue = 0.28f;
	pData->iHoverWindow = -1;
	pData->iHoverPane = -1;
	pData->iHoverNode = -1;
	pData->iHoverRegion = -1;
	pData->iDragNode = -1;
	pData->iDragRegion = -1;
	pData->iDragPane = -1;
	pData->iDragWindow = -1;
	pData->iDragSourceIndex = -1;
	pData->iDragInsertIndex = -1;
	pData->iDragSide = 0;
	pData->iMenuPane = -1;
	pData->iPendingFocusWindow = -1;
	pData->iAutoHideExpandWindow = -1;
	pData->iAutoHideReturnWindow = -1;
	pData->bTabScrollButtonsVisible = 1;
	pData->tDragPreview.iSize = sizeof(pData->tDragPreview);
	pData->tDragPreview.iWindow = -1;
	pData->tDragPreview.iPane = -1;
	pData->tDragPreview.iRegion = -1;
	pData->tDragPreview.iSide = XUI_DOCK_PANEL_SIDE_NONE;
	pData->tDragIndicator.iSize = sizeof(pData->tDragIndicator);
	pData->tDragIndicator.iWindow = -1;
	pData->tDragIndicator.iPane = -1;
	pData->tDragIndicator.iRegion = -1;
	pData->tDragIndicator.iSide = XUI_DOCK_PANEL_SIDE_NONE;
}

static void __xuiDockApplyDesc(xui_dock_panel_data_t* pData, const xui_dock_panel_desc_t* pDesc)
{
	if ( pDesc == NULL ) return;
	if ( pDesc->pFont != NULL ) pData->pFont = pDesc->pFont;
	if ( pDesc->bHasMetrics ) pData->tMetrics = pDesc->tMetrics;
	if ( pDesc->bHasColors ) pData->tColors = pDesc->tColors;
	pData->tMetrics.iSize = sizeof(pData->tMetrics);
}

static int __xuiDockDrawFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t r, uint32_t c)
{
	if ( (__xuiDockAlpha(c) == 0) || !__xuiDockRectRenderable(r) ) return XUI_OK;
	if ( (pProxy != NULL) && (pProxy->drawRectFill != NULL) ) {
		return pProxy->drawRectFill(pProxy, pDraw, xuiInternalSnapRect(r), c);
	}
	return XUI_OK;
}

static int __xuiDockDrawStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t r, float w, uint32_t c)
{
	if ( (w <= 0.0f) || (__xuiDockAlpha(c) == 0) || !__xuiDockRectRenderable(r) ) return XUI_OK;
	if ( (pProxy != NULL) && (pProxy->drawRectStroke != NULL) ) {
		return pProxy->drawRectStroke(pProxy, pDraw, xuiInternalSnapRect(r), w, c);
	}
	return XUI_OK;
}

static int __xuiDockDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t r, uint32_t c)
{
	if ( (__xuiDockAlpha(c) == 0) || !__xuiDockRectRenderable(r) ) return XUI_OK;
	if ( (pProxy != NULL) && (pProxy->drawRectFill != NULL) ) {
		return pProxy->drawRectFill(pProxy, pDraw, xuiInternalSnapRect(r), c);
	}
	return __xuiDockDrawFill(pProxy, pDraw, r, c);
}

static int __xuiDockDrawRectStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t r, float w, uint32_t c)
{
	if ( (w <= 0.0f) || (__xuiDockAlpha(c) == 0) || !__xuiDockRectRenderable(r) ) return XUI_OK;
	if ( (pProxy != NULL) && (pProxy->drawRectStroke != NULL) ) {
		return pProxy->drawRectStroke(pProxy, pDraw, xuiInternalSnapRect(r), w, c);
	}
	return __xuiDockDrawStroke(pProxy, pDraw, r, w, c);
}

static int __xuiDockDrawLine(xui_proxy pProxy, xui_draw_context pDraw, float x0, float y0, float x1, float y1, float w, uint32_t c)
{
	if ( (pProxy != NULL) && (pProxy->drawLine != NULL) && (__xuiDockAlpha(c) != 0) ) {
		return pProxy->drawLine(pProxy, pDraw, x0, y0, x1, y1, w, c);
	}
	return XUI_OK;
}

static int __xuiDockDrawEdgeRect(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t r, uint32_t c, int bLeft, int bTop, int bRight, int bBottom)
{
	int ret;
	if ( (__xuiDockAlpha(c) == 0) || !__xuiDockRectRenderable(r) ) return XUI_OK;
	if ( bTop ) {
		ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockRect(r.fX, r.fY, r.fW, 1.0f), c);
		if ( ret != XUI_OK ) return ret;
	}
	if ( bLeft ) {
		ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockRect(r.fX, r.fY, 1.0f, r.fH), c);
		if ( ret != XUI_OK ) return ret;
	}
	if ( bRight ) {
		ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockRect(r.fX + r.fW - 1.0f, r.fY, 1.0f, r.fH), c);
		if ( ret != XUI_OK ) return ret;
	}
	if ( bBottom ) {
		ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockRect(r.fX, r.fY + r.fH - 1.0f, r.fW, 1.0f), c);
		if ( ret != XUI_OK ) return ret;
	}
	return XUI_OK;
}

static int __xuiDockDrawText(xui_proxy pProxy, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t r, uint32_t c, uint32_t flags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* text = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	if ( (pProxy != NULL) && (pProxy->drawText != NULL) && (pFont != NULL) && (text != NULL) && (__xuiDockAlpha(c) != 0) && __xuiDockRectRenderable(r) ) {
		return pProxy->drawText(pProxy, pDraw, pTextItem, xuiInternalSnapRect(r), c, flags);
	}
	return XUI_OK;
}

static int __xuiDockDrawBuiltinAsset(xui_widget pWidget, xui_proxy pProxy, xui_draw_context pDraw, const char* sName, xui_rect_t tDst, uint32_t iColor)
{
	xui_surface pSurface;
	xui_rect_t tSrc;
	int iRet;
	if ( (pWidget == NULL) || (pProxy == NULL) || (pProxy->drawSurface == NULL) || (sName == NULL) || !__xuiDockRectRenderable(tDst) || (__xuiDockAlpha(iColor) == 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface = NULL;
	iRet = xuiBuiltinAssetGetAtlas(xuiWidgetGetContext(pWidget), &pSurface);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiBuiltinAssetGetRect(sName, &tSrc);
	if ( iRet != XUI_OK ) return iRet;
	return pProxy->drawSurface(pProxy, pDraw, pSurface, tSrc, xuiInternalSnapRect(tDst), iColor, 0);
}

static int __xuiDockReleaseAutoHideLabel(xui_proxy pProxy, xui_dock_window_slot_t* pWin)
{
    if(pWin==NULL)return XUI_OK;
    if(pProxy && xuiProxyIsOwned(pProxy) && !xuiInternalProxyCreator(pProxy))return XUI_ERROR_BUSY;
    if(pWin->bAutoHideLabelUpdating){
        if(pWin->pOwner && pWin->pOwner->pWidget)xuiInternalContextRecordOutcome(pWin->pOwner->pWidget->pContext,XUI_ERROR_BUSY,xrtGetError());
        return XUI_ERROR_BUSY;
    }
    int status=XUI_OK;bool consumed=true;
    xui_surface surface=pWin->pAutoHideLabelSurface;
    pWin->bAutoHideLabelUpdating=1;
    /* The cache owns the producer's reference, unlike external icon slots.
     * Detach before a finalizer can reenter, but keep an unconsumed owner. */
    pWin->pAutoHideLabelSurface=NULL;
    if(surface && pProxy){
        if(xuiProxyIsOwned(pProxy))status=xuiSurfaceReleaseOwnerChecked(surface,&consumed);
        else if(pProxy->surfaceDestroy)pProxy->surfaceDestroy(pProxy,surface);
        else{status=XUI_ERROR_UNSUPPORTED;consumed=false;}
    }else if(surface){status=XUI_ERROR_INVALID_STATE;consumed=false;}
    if(!consumed)pWin->pAutoHideLabelSurface=surface;
    pWin->bAutoHideLabelUpdating=0;
    if(!consumed && status==XUI_OK)status=XUI_ERROR_BUSY;
    if(status!=XUI_OK && pWin->pOwner && pWin->pOwner->pWidget)
        xuiInternalContextRecordOutcome(pWin->pOwner->pWidget->pContext,status,xrtGetError());
    if(!consumed)return status==XUI_OK ? XUI_ERROR_BUSY:status;
	pWin->iAutoHideLabelWidth = 0;
	pWin->iAutoHideLabelHeight = 0;
	pWin->pAutoHideLabelFont = NULL;
	pWin->bAutoHideLabelDirty = 1;
    return status;
}

static int __xuiDockPrepareAutoHideLabel(xui_proxy pProxy, xui_font pFont, xui_dock_window_slot_t* pWin)
{
	xui_surface_desc_t tDesc;
	xui_rect_t tTextRect;
	int iWidth;
	int iHeight;
	int iRet;

	if ( pProxy == NULL || pWin == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiProxyIsOwned(pProxy) && !xuiInternalProxyCreator(pProxy))return XUI_ERROR_BUSY;
    if(pWin->bAutoHideLabelUpdating)return XUI_ERROR_BUSY;
	if ( pWin->iState != XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ||
	     (__xuiDockWindowAutoHideRegion(pWin) != XUI_DOCK_PANEL_REGION_LEFT &&
	      __xuiDockWindowAutoHideRegion(pWin) != XUI_DOCK_PANEL_REGION_RIGHT) ) return XUI_OK;
	if ( pFont == NULL ) return pWin->pAutoHideLabelSurface != NULL ? __xuiDockReleaseAutoHideLabel(pProxy, pWin) : XUI_OK;
	if ( pProxy->surfaceCreate == NULL || pProxy->surfaceDestroy == NULL ||
	     pProxy->surfaceClear == NULL || pProxy->textDraw == NULL ) return XUI_ERROR_UNSUPPORTED;
	iWidth = xuiInternalPixelCeil(__xuiDockMax(0.0f, pWin->tAutoHideRect.fH - 26.0f));
	iHeight = xuiInternalPixelCeil(__xuiDockMax(0.0f, pWin->tAutoHideRect.fW - 6.0f));
	if ( iWidth <= 0 || iHeight <= 0 ) {
		return __xuiDockReleaseAutoHideLabel(pProxy, pWin);
	}
	if ( pWin->pAutoHideLabelSurface == NULL ||
	     pWin->iAutoHideLabelWidth != iWidth || pWin->iAutoHideLabelHeight != iHeight ) {
        iRet=__xuiDockReleaseAutoHideLabel(pProxy,pWin);
        if(iRet!=XUI_OK)return iRet;
		memset(&tDesc, 0, sizeof(tDesc));
		tDesc.iKind = XUI_SURFACE_KIND_TEXTURE;
		tDesc.iFormat = XUI_SURFACE_FORMAT_RGBA8;
		tDesc.iWidth = iWidth;
		tDesc.iHeight = iHeight;
		tDesc.iFlags = XUI_SURFACE_ALPHA_PREMULTIPLIED | XUI_SURFACE_USAGE_TARGET;
        pWin->bAutoHideLabelUpdating=1;
		iRet = pProxy->surfaceCreate(pProxy, &pWin->pAutoHideLabelSurface, &tDesc);
        pWin->bAutoHideLabelUpdating=0;
		if ( iRet != XUI_OK ) {
			if(pWin->pOwner && pWin->pOwner->pWidget)xuiInternalContextRecordOutcome(pWin->pOwner->pWidget->pContext,iRet,xrtGetError());
            (void)__xuiDockReleaseAutoHideLabel(pProxy,pWin);
			return iRet;
		}
		pWin->iAutoHideLabelWidth = iWidth;
		pWin->iAutoHideLabelHeight = iHeight;
		pWin->bAutoHideLabelDirty = 1;
	}
	if ( !pWin->bAutoHideLabelDirty && pWin->pAutoHideLabelFont == pFont ) return XUI_OK;
    pWin->bAutoHideLabelUpdating=1;
	iRet = pProxy->surfaceClear(pProxy, pWin->pAutoHideLabelSurface, XUI_COLOR_RGBA(0, 0, 0, 0));
	if ( iRet == XUI_OK ) {
		tTextRect = __xuiDockRect(0.0f, 0.0f, (float)iWidth, (float)iHeight);
		iRet = pProxy->textDraw(pProxy, pWin->pAutoHideLabelSurface, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=pWin->sTitle, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tTextRect, XUI_COLOR_WHITE, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
	}
    pWin->bAutoHideLabelUpdating=0;
	if ( iRet != XUI_OK ) {
        if(pWin->pOwner && pWin->pOwner->pWidget)xuiInternalContextRecordOutcome(pWin->pOwner->pWidget->pContext,iRet,xrtGetError());
		(void)__xuiDockReleaseAutoHideLabel(pProxy,pWin);
		return iRet;
	}
	pWin->bAutoHideLabelDirty = 0;
	pWin->pAutoHideLabelFont = pFont;
	return XUI_OK;
}

static int __xuiDockDrawAutoHideSideTitle(xui_proxy pProxy, xui_draw_context pDraw,
	const xui_dock_window_slot_t* pWin, int iRegion, uint32_t iColor)
{
	xui_surface_vertex_t v[4];
	xui_rect_t r;
	int i;
	if ( pProxy == NULL || pProxy->drawSurfaceQuad == NULL || pDraw == NULL || pWin == NULL ||
	     pWin->pAutoHideLabelSurface == NULL ) return XUI_OK;
	r = __xuiDockRect(pWin->tAutoHideRect.fX + 3.0f,
		pWin->tAutoHideRect.fY + ((iRegion == XUI_DOCK_PANEL_REGION_RIGHT) ? 22.0f : 4.0f),
		__xuiDockMax(0.0f, pWin->tAutoHideRect.fW - 6.0f),
		__xuiDockMax(0.0f, pWin->tAutoHideRect.fH - 26.0f));
	if ( !__xuiDockRectRenderable(r) ) return XUI_OK;
	memset(v, 0, sizeof(v));
	for ( i = 0; i < 4; ++i ) {
		v[i].fZ = 0.0f;
		v[i].fW = 1.0f;
		v[i].iColor = iColor;
	}
	v[0].fX = r.fX;        v[0].fY = r.fY;
	v[1].fX = r.fX + r.fW; v[1].fY = r.fY;
	v[2].fX = r.fX;        v[2].fY = r.fY + r.fH;
	v[3].fX = r.fX + r.fW; v[3].fY = r.fY + r.fH;
	if ( iRegion == XUI_DOCK_PANEL_REGION_RIGHT ) {
		v[0].fU = 0.0f; v[0].fV = 1.0f;
		v[1].fU = 0.0f; v[1].fV = 0.0f;
		v[2].fU = 1.0f; v[2].fV = 1.0f;
		v[3].fU = 1.0f; v[3].fV = 0.0f;
	} else {
		v[0].fU = 1.0f; v[0].fV = 0.0f;
		v[1].fU = 1.0f; v[1].fV = 1.0f;
		v[2].fU = 0.0f; v[2].fV = 0.0f;
		v[3].fU = 0.0f; v[3].fV = 1.0f;
	}
	return pProxy->drawSurfaceQuad(pProxy, pDraw, pWin->pAutoHideLabelSurface, v, 0);
}

static int __xuiDockDrawCloseGlyph(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t r, uint32_t c)
{
	float x0 = r.fX + 4.0f;
	float y0 = r.fY + 4.0f;
	float x1 = r.fX + r.fW - 4.0f;
	float y1 = r.fY + r.fH - 4.0f;
	int ret = __xuiDockDrawLine(pProxy, pDraw, x0, y0, x1, y1, 1.3f, c);
	if ( ret != XUI_OK ) return ret;
	return __xuiDockDrawLine(pProxy, pDraw, x1, y0, x0, y1, 1.3f, c);
}

static int __xuiDockDrawPinGlyph(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t r, uint32_t c, int bHorizontal)
{
	float cx = r.fX + r.fW * 0.5f;
	float cy = r.fY + r.fH * 0.5f;
	float scale = __xuiDockClamp(__xuiDockMin(r.fW, r.fH) / 12.0f, 0.75f, 1.25f);
	float halfHead = 2.75f * scale;
	float headDepth = 5.5f * scale;
	float arm = 4.0f * scale;
	float stem = 4.5f * scale;
	float stroke = 1.25f * scale;
	float joint;
	xui_rect_t head;
	int ret;

	if ( !__xuiDockRectRenderable(r) || (__xuiDockAlpha(c) == 0) ) return XUI_OK;
	if ( bHorizontal ) {
		joint = cx - 0.75f * scale;
		head = __xuiDockRect(joint, cy - halfHead,
			headDepth, halfHead * 2.0f);
		ret = __xuiDockDrawStroke(pProxy, pDraw, head, stroke, c);
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockDrawLine(pProxy, pDraw, joint, cy - arm,
			joint, cy + arm, stroke, c);
		if ( ret != XUI_OK ) return ret;
		return __xuiDockDrawLine(pProxy, pDraw, cx - stem, cy,
			joint, cy, stroke, c);
	}
	joint = cy + 0.75f * scale;
	head = __xuiDockRect(cx - halfHead, joint - headDepth,
		halfHead * 2.0f, headDepth);
	ret = __xuiDockDrawStroke(pProxy, pDraw, head, stroke, c);
	if ( ret != XUI_OK ) return ret;
	ret = __xuiDockDrawLine(pProxy, pDraw, cx - arm, joint,
		cx + arm, joint, stroke, c);
	if ( ret != XUI_OK ) return ret;
	return __xuiDockDrawLine(pProxy, pDraw, cx, joint,
		cx, cy + stem, stroke, c);
}

static int __xuiDockDrawOptionGlyph(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t r, uint32_t c)
{
	float y = r.fY + r.fH * 0.5f + 2.0f;
	float cx = r.fX + r.fW * 0.5f;
	if ( !__xuiDockRectRenderable(r) || (__xuiDockAlpha(c) == 0) ) return XUI_OK;
	if ( (pProxy != NULL) && (pProxy->drawTriangleFill != NULL) ) {
		xui_vec2_t a = {cx - 4.0f, y - 4.0f};
		xui_vec2_t b = {cx + 4.0f, y - 4.0f};
		xui_vec2_t d = {cx, y};
		return pProxy->drawTriangleFill(pProxy, pDraw, a, b, d, c);
	}
	return __xuiDockDrawLine(pProxy, pDraw, cx - 4.0f, y - 3.0f, cx, y, 1.0f, c);
}

static int __xuiDockDrawPaneIconFallback(xui_proxy pProxy, xui_draw_context pDraw, const char* sAsset, xui_rect_t r, uint32_t c)
{
	if ( sAsset == NULL ) return XUI_OK;
	if ( strcmp(sAsset, "dock_pane_close") == 0 ) return __xuiDockDrawCloseGlyph(pProxy, pDraw, r, c);
	if ( strcmp(sAsset, "dock_pane_auto_hide") == 0 ) return __xuiDockDrawPinGlyph(pProxy, pDraw, r, c, 0);
	if ( strcmp(sAsset, "dock_pane_dock") == 0 ) return __xuiDockDrawPinGlyph(pProxy, pDraw, r, c, 1);
	return __xuiDockDrawOptionGlyph(pProxy, pDraw, r, c);
}

static int __xuiDockDrawPaneButton(xui_widget pWidget, xui_proxy pProxy, xui_draw_context pDraw, xui_dock_panel_data_t* pData, xui_rect_t r, const char* sAsset, int bHot, int bEnabled)
{
	xui_rect_t icon;
	uint32_t iconColor;
	int ret;
	if ( !__xuiDockRectRenderable(r) || (pData == NULL) ) return XUI_OK;
	if ( bHot && bEnabled ) {
		ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockInset(r, -1.0f, -1.0f), __xuiDockColors(pData)->iTabHoverColor);
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockDrawStroke(pProxy, pDraw, __xuiDockInset(r, -1.0f, -1.0f), 1.0f, __xuiDockColors(pData)->iFocusColor);
		if ( ret != XUI_OK ) return ret;
	}
	icon = __xuiDockRect(r.fX + (r.fW - 16.0f) * 0.5f, r.fY + (r.fH - 15.0f) * 0.5f, 16.0f, 15.0f);
	iconColor = __xuiDockStyleColor(pData, bEnabled ? "dockpanel.button.icon_color" : "dockpanel.button.disabled_color",
		bEnabled ? XUI_COLOR_WHITE : XUI_COLOR_RGBA(255, 255, 255, 120));
	/* Legacy atlas glyphs contain black RGB, which multiplication cannot recolor.
	 * An explicit chrome style uses the existing vector glyph; unstyled assets stay unchanged. */
	if ( __xuiDockHasStyleColor(pData, bEnabled ? "dockpanel.button.icon_color" : "dockpanel.button.disabled_color") ) {
		return __xuiDockDrawPaneIconFallback(pProxy, pDraw, sAsset, icon, iconColor);
	}
	ret = __xuiDockDrawBuiltinAsset(pWidget, pProxy, pDraw, sAsset, icon, iconColor);
	if ( ret == XUI_OK ) return XUI_OK;
	return __xuiDockDrawPaneIconFallback(pProxy, pDraw, sAsset, r,
		__xuiDockStyleColor(pData, bEnabled ? "dockpanel.button.icon_color" : "dockpanel.button.disabled_color",
		bEnabled ? __xuiDockColors(pData)->iButtonColor : XUI_COLOR_RGBA(120, 138, 153, 160)));
}

static int __xuiDockDrawTabScrollButton(xui_proxy pProxy, xui_draw_context pDraw,
	xui_dock_panel_data_t* pData, xui_rect_t r, int iDirection, int bHot)
{
	float cx;
	float cy;
	float size;
	float sign;
	uint32_t color;
	int ret;

	if ( !__xuiDockRectRenderable(r) || pData == NULL ) return XUI_OK;
	if ( bHot ) {
		ret = __xuiDockDrawFill(pProxy, pDraw, r, __xuiDockColors(pData)->iTabHoverColor);
		if ( ret != XUI_OK ) return ret;
	}
	cx = r.fX + r.fW * 0.5f;
	cy = r.fY + r.fH * 0.5f;
	size = __xuiDockClamp(__xuiDockMin(r.fW, r.fH) * 0.18f, 3.0f, 4.5f);
	sign = iDirection < 0 ? -1.0f : 1.0f;
	color = __xuiDockStyleColor(pData, "dockpanel.button.icon_color",
		__xuiDockColors(pData)->iButtonColor);
	ret = __xuiDockDrawLine(pProxy, pDraw,
		cx - sign * size * 0.45f, cy - size,
		cx + sign * size * 0.55f, cy, 1.0f, color);
	if ( ret == XUI_OK ) ret = __xuiDockDrawLine(pProxy, pDraw,
		cx + sign * size * 0.55f, cy,
		cx - sign * size * 0.45f, cy + size, 1.0f, color);
	return ret;
}

static int __xuiDockDrawTabCloseButton(xui_proxy pProxy, xui_draw_context pDraw, xui_dock_panel_data_t* pData, xui_rect_t r, uint32_t iColor, int bHot)
{
	int ret;
	if ( !__xuiDockRectRenderable(r) || (pData == NULL) ) return XUI_OK;
	if ( bHot ) {
		ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockInset(r, -1.0f, -1.0f), __xuiDockColors(pData)->iTabHoverColor);
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockDrawStroke(pProxy, pDraw, __xuiDockInset(r, -1.0f, -1.0f), 1.0f, __xuiDockColors(pData)->iFocusColor);
		if ( ret != XUI_OK ) return ret;
	}
	return __xuiDockDrawCloseGlyph(pProxy, pDraw, r, iColor);
}

static const char* __xuiDockPaneIndicatorAssetName(int iSide)
{
	switch ( iSide ) {
	case XUI_DOCK_PANEL_SIDE_LEFT: return "dock_indicator_pane_diamond_left";
	case XUI_DOCK_PANEL_SIDE_RIGHT: return "dock_indicator_pane_diamond_right";
	case XUI_DOCK_PANEL_SIDE_TOP: return "dock_indicator_pane_diamond_top";
	case XUI_DOCK_PANEL_SIDE_BOTTOM: return "dock_indicator_pane_diamond_bottom";
	case XUI_DOCK_PANEL_SIDE_FILL: return "dock_indicator_pane_diamond_fill";
	default: break;
	}
	return "dock_indicator_pane_diamond";
}

static const char* __xuiDockPanelIndicatorAssetName(int iRegion)
{
	switch ( iRegion ) {
	case XUI_DOCK_PANEL_REGION_LEFT: return "dock_indicator_panel_left_active";
	case XUI_DOCK_PANEL_REGION_RIGHT: return "dock_indicator_panel_right_active";
	case XUI_DOCK_PANEL_REGION_TOP: return "dock_indicator_panel_top_active";
	case XUI_DOCK_PANEL_REGION_BOTTOM: return "dock_indicator_panel_bottom_active";
	default: break;
	}
	return "dock_indicator_panel_fill_active";
}

static int __xuiDockAllocNode(xui_dock_panel_data_t* pData, int iType)
{
	int i;
	for ( i = 0; i < XUI_DOCK_PANEL_NODE_CAPACITY; i++ ) {
		if ( !pData->arrNodes[i].bUsed ) {
			memset(&pData->arrNodes[i], 0, sizeof(pData->arrNodes[i]));
			pData->arrNodes[i].bUsed = 1;
			pData->arrNodes[i].iNode = i;
			pData->arrNodes[i].iType = iType;
			pData->arrNodes[i].iParent = -1;
			pData->arrNodes[i].iFirst = -1;
			pData->arrNodes[i].iSecond = -1;
			pData->arrNodes[i].iPane = -1;
			pData->arrNodes[i].fRatio = 0.5f;
			pData->iNodeCount++;
			return i;
		}
	}
	return -1;
}

static void __xuiDockDestroyLayoutNode(xui_dock_panel_data_t* pData, xui_dock_node_slot_t* pNode)
{
	xlayout_node_t iChild;
	if ( pData == NULL || pNode == NULL || pData->pLayoutContext == NULL ) return;
	if ( xLayoutNodeIsValid(pData->pLayoutContext, pNode->iLayoutNode) ) {
		while ( (iChild = xLayoutNodeFirstChild(pData->pLayoutContext, pNode->iLayoutNode)) != XLAYOUT_NODE_INVALID ) {
			(void)xLayoutNodeRemove(pData->pLayoutContext, iChild);
		}
		xLayoutNodeDestroy(pData->pLayoutContext, pNode->iLayoutNode);
	}
	if ( xLayoutNodeIsValid(pData->pLayoutContext, pNode->iLayoutDivider) ) {
		xLayoutNodeDestroy(pData->pLayoutContext, pNode->iLayoutDivider);
	}
	pNode->iLayoutNode = XLAYOUT_NODE_INVALID;
	pNode->iLayoutDivider = XLAYOUT_NODE_INVALID;
}

static int __xuiDockAllocPane(xui_dock_panel_data_t* pData, int iRegion)
{
	int i;
	for ( i = 0; i < XUI_DOCK_PANEL_PANE_CAPACITY; i++ ) {
		if ( !pData->arrPanes[i].bUsed ) {
			memset(&pData->arrPanes[i], 0, sizeof(pData->arrPanes[i]));
			pData->arrPanes[i].bUsed = 1;
			pData->arrPanes[i].iPane = i;
			pData->arrPanes[i].iNode = -1;
			pData->arrPanes[i].iRegion = iRegion;
			pData->arrPanes[i].iActiveIndex = -1;
			pData->iPaneCount++;
			return i;
		}
	}
	return -1;
}

static int __xuiDockAllocPaneNode(xui_dock_panel_data_t* pData, int iRegion)
{
	int pane;
	int node;
	pane = __xuiDockAllocPane(pData, iRegion);
	if ( pane < 0 ) return -1;
	node = __xuiDockAllocNode(pData, XUI_DOCK_NODE_PANE);
	if ( node < 0 ) {
		pData->arrPanes[pane].bUsed = 0;
		pData->iPaneCount--;
		return -1;
	}
	pData->arrPanes[pane].iNode = node;
	pData->arrNodes[node].iPane = pane;
	return node;
}

static void __xuiDockFreeNode(xui_dock_panel_data_t* pData, int iNode)
{
	if ( (iNode < 0) || (iNode >= XUI_DOCK_PANEL_NODE_CAPACITY) || !pData->arrNodes[iNode].bUsed ) return;
	__xuiDockDestroyLayoutNode(pData, &pData->arrNodes[iNode]);
	memset(&pData->arrNodes[iNode], 0, sizeof(pData->arrNodes[iNode]));
	pData->iNodeCount--;
}

static void __xuiDockFreePane(xui_dock_panel_data_t* pData, int iPane)
{
	if ( (iPane < 0) || (iPane >= XUI_DOCK_PANEL_PANE_CAPACITY) || !pData->arrPanes[iPane].bUsed ) return;
	memset(&pData->arrPanes[iPane], 0, sizeof(pData->arrPanes[iPane]));
	pData->iPaneCount--;
}

static xui_dock_window_slot_t* __xuiDockWindowAt(xui_dock_panel_data_t* pData, int iWindow)
{
	if ( (pData == NULL) || (iWindow < 0) || (iWindow >= XUI_DOCK_PANEL_WINDOW_CAPACITY) || !pData->arrWindows[iWindow].bUsed ) return NULL;
	return &pData->arrWindows[iWindow];
}

static xui_dock_pane_slot_t* __xuiDockPaneAt(xui_dock_panel_data_t* pData, int iPane)
{
	if ( (pData == NULL) || (iPane < 0) || (iPane >= XUI_DOCK_PANEL_PANE_CAPACITY) || !pData->arrPanes[iPane].bUsed ) return NULL;
	return &pData->arrPanes[iPane];
}

static xui_dock_node_slot_t* __xuiDockNodeAt(xui_dock_panel_data_t* pData, int iNode)
{
	if ( (pData == NULL) || (iNode < 0) || (iNode >= XUI_DOCK_PANEL_NODE_CAPACITY) || !pData->arrNodes[iNode].bUsed ) return NULL;
	return &pData->arrNodes[iNode];
}

static void __xuiDockInvalidate(xui_widget pWidget, int bLayout)
{
	xui_dock_panel_data_t* pData;
	uint32_t flags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	int i;
	if ( bLayout ) flags |= XUI_WIDGET_DIRTY_LAYOUT;
	(void)xuiWidgetInvalidate(pWidget, flags);
	pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; ++i ) {
		xui_dock_window_slot_t* pWin = &pData->arrWindows[i];
		if ( pWin->bUsed && pWin->pHostWidget != NULL ) {
			(void)xuiWidgetInvalidate(pWin->pHostWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			(void)xuiWidgetInvalidate(pWin->pCloseButtonWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			(void)xuiWidgetInvalidate(pWin->pPinButtonWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
	}
}

static void __xuiDockDropInfoReset(xui_dock_drop_info_t* pInfo)
{
	if ( pInfo == NULL ) return;
	memset(pInfo, 0, sizeof(*pInfo));
	pInfo->iSize = sizeof(*pInfo);
	pInfo->iWindow = -1;
	pInfo->iPane = -1;
	pInfo->iRegion = -1;
	pInfo->iSide = XUI_DOCK_PANEL_SIDE_NONE;
}

static int __xuiDockSetDragPreview(xui_widget pWidget, xui_dock_panel_data_t* pData, const xui_dock_drop_info_t* pInfo)
{
	int bChanged;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bChanged = 0;
	if ( pInfo == NULL || !pInfo->bValid ) {
		bChanged = pData->tDragPreview.bValid ||
			(pData->tDragPreview.iWindow >= 0) ||
			(pData->tDragPreview.iPane >= 0) ||
			(pData->tDragPreview.iRegion >= 0) ||
			pData->tDragIndicator.bValid ||
			(pData->tDragIndicator.iWindow >= 0) ||
			(pData->tDragIndicator.iPane >= 0) ||
			(pData->tDragIndicator.iRegion >= 0);
		__xuiDockDropInfoReset(&pData->tDragPreview);
		__xuiDockDropInfoReset(&pData->tDragIndicator);
	} else {
		bChanged = (pData->tDragPreview.bValid != pInfo->bValid) ||
			(pData->tDragPreview.iWindow != pInfo->iWindow) ||
			(pData->tDragPreview.iPane != pInfo->iPane) ||
			(pData->tDragPreview.iRegion != pInfo->iRegion) ||
			(pData->tDragPreview.iSide != pInfo->iSide) ||
			(pData->tDragPreview.tRect.fX != pInfo->tRect.fX) ||
			(pData->tDragPreview.tRect.fY != pInfo->tRect.fY) ||
			(pData->tDragPreview.tRect.fW != pInfo->tRect.fW) ||
			(pData->tDragPreview.tRect.fH != pInfo->tRect.fH);
		pData->tDragPreview = *pInfo;
		pData->tDragPreview.iSize = sizeof(pData->tDragPreview);
	}
	if ( bChanged ) {
		if ( pWidget != NULL ) __xuiDockInvalidate(pWidget, 0);
		__xuiDockSyncDragOverlay(pWidget, pData);
	}
	return XUI_OK;
}

static int __xuiDockDragVisualActive(xui_dock_panel_data_t* pData)
{
	if ( pData == NULL ) return 0;
	if ( pData->tDragPreview.bValid && pData->tDragPreview.tRect.fW > 0.0f && pData->tDragPreview.tRect.fH > 0.0f ) return 1;
	if ( pData->tDragIndicator.bValid ) return 1;
	return 0;
}

static void __xuiDockSyncDragOverlay(xui_widget pWidget, xui_dock_panel_data_t* pData)
{
	int bVisible;
	(void)pWidget;
	if ( (pData == NULL) || (pData->pDragOverlayWidget == NULL) ) return;
	bVisible = __xuiDockDragVisualActive(pData);
	(void)xuiWidgetSetVisible(pData->pDragOverlayWidget, bVisible);
	(void)xuiWidgetSetLayer(pData->pDragOverlayWidget, XUI_LAYER_DRAG, XUI_WINDOW_Z_TOPMOST + 200);
	(void)xuiWidgetInvalidate(pData->pDragOverlayWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER | XUI_WIDGET_DIRTY_TREE);
}

static int __xuiDockSetDragIndicator(xui_widget pWidget, xui_dock_panel_data_t* pData, const xui_dock_drop_info_t* pInfo)
{
	int bChanged;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pInfo == NULL || !pInfo->bValid ) {
		bChanged = pData->tDragIndicator.bValid ||
			(pData->tDragIndicator.iWindow >= 0) ||
			(pData->tDragIndicator.iPane >= 0) ||
			(pData->tDragIndicator.iRegion >= 0);
		__xuiDockDropInfoReset(&pData->tDragIndicator);
	} else {
		bChanged = (pData->tDragIndicator.bValid != pInfo->bValid) ||
			(pData->tDragIndicator.iWindow != pInfo->iWindow) ||
			(pData->tDragIndicator.iPane != pInfo->iPane) ||
			(pData->tDragIndicator.iRegion != pInfo->iRegion) ||
			(pData->tDragIndicator.iSide != pInfo->iSide) ||
			(pData->tDragIndicator.tRect.fX != pInfo->tRect.fX) ||
			(pData->tDragIndicator.tRect.fY != pInfo->tRect.fY) ||
			(pData->tDragIndicator.tRect.fW != pInfo->tRect.fW) ||
			(pData->tDragIndicator.tRect.fH != pInfo->tRect.fH);
		pData->tDragIndicator = *pInfo;
		pData->tDragIndicator.iSize = sizeof(pData->tDragIndicator);
	}
	if ( bChanged ) {
		if ( pWidget != NULL ) __xuiDockInvalidate(pWidget, 0);
		__xuiDockSyncDragOverlay(pWidget, pData);
	}
	return XUI_OK;
}

static void __xuiDockResetDragSession(xui_widget pWidget, xui_dock_panel_data_t* pData)
{
	if ( pData == NULL ) return;
	pData->iDragType = XUI_DOCK_DRAG_NONE;
	pData->iDragNode = -1;
	pData->iDragRegion = -1;
	pData->iDragPane = -1;
	pData->iDragWindow = -1;
	pData->iDragSourceIndex = -1;
	pData->iDragInsertIndex = -1;
	pData->iDragSide = 0;
	pData->bDragFloating = 0;
	__xuiDockHideAdorner(pWidget);
	(void)__xuiDockSetDragPreview(pWidget, pData, NULL);
}

static int __xuiDockBeginPointerInteraction(xui_dock_panel_data_t* pData,
	xui_widget pCapture, const xui_event_t* pEvent)
{
	int iRet;
	if ( (pData == NULL) || (pData->pWidget == NULL) || (pCapture == NULL) ||
	     (pEvent == NULL) || pData->tPointerOwner.bActive ) {
		return XUI_ERROR_INVALID_STATE;
	}
	iRet = xuiInternalPointerOwnerBegin(xuiWidgetGetContext(pData->pWidget),
		pCapture, pEvent, &pData->tPointerOwner);
	if ( iRet == XUI_OK ) pData->pPointerCaptureWidget = pCapture;
	return iRet;
}

static int __xuiDockCancelPointerInteraction(xui_widget pWidget,
	xui_dock_panel_data_t* pData)
{
	xui_widget pCapture;
	int iRet;
	if ( pData == NULL ) return XUI_OK;
	pCapture = pData->pPointerCaptureWidget;
	pData->pPointerCaptureWidget = NULL;
	pData->pPressedHostButton = NULL;
	__xuiDockResetDragSession(pWidget, pData);
	iRet = xuiInternalPointerOwnerCancel(
		(pData->pWidget != NULL) ? xuiWidgetGetContext(pData->pWidget) : NULL,
		pCapture, &pData->tPointerOwner);
	return iRet;
}

static int __xuiDockPointerCaptureLost(xui_widget pWidget,
	xui_dock_panel_data_t* pData, const xui_event_t* pEvent)
{
	if ( (pData == NULL) ||
	     !xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) ) {
		return 0;
	}
	pData->pPointerCaptureWidget = NULL;
	pData->pPressedHostButton = NULL;
	__xuiDockResetDragSession(pWidget, pData);
	return 1;
}

static int __xuiDockFloatOrderIndex(xui_dock_panel_data_t* pData, int iWindow)
{
	int i;
	if ( pData == NULL ) return -1;
	for ( i = 0; i < pData->iFloatCount && i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		if ( pData->arrFloatOrder[i] == iWindow ) return i;
	}
	return -1;
}

static void __xuiDockFloatOrderRefreshLayers(xui_dock_panel_data_t* pData)
{
	int i;
	if ( pData == NULL ) return;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		if ( pData->arrWindows[i].bUsed ) __xuiDockSetHostLayer(&pData->arrWindows[i]);
	}
	__xuiDockRefreshHostInputOrder(pData);
}

static int __xuiDockFloatOrderRemove(xui_dock_panel_data_t* pData, int iWindow)
{
	int idx;
	int i;
	if ( pData == NULL ) return 0;
	idx = __xuiDockFloatOrderIndex(pData, iWindow);
	if ( idx < 0 ) return 0;
	for ( i = idx; i < pData->iFloatCount - 1 && i < XUI_DOCK_PANEL_WINDOW_CAPACITY - 1; i++ ) {
		pData->arrFloatOrder[i] = pData->arrFloatOrder[i + 1];
	}
	if ( pData->iFloatCount > 0 ) pData->iFloatCount--;
	if ( pData->iFloatCount >= 0 && pData->iFloatCount < XUI_DOCK_PANEL_WINDOW_CAPACITY ) {
		pData->arrFloatOrder[pData->iFloatCount] = -1;
	}
	__xuiDockFloatOrderRefreshLayers(pData);
	return 1;
}

static int __xuiDockFloatOrderBringToFront(xui_dock_panel_data_t* pData, int iWindow)
{
	int oldIndex;
	if ( (pData == NULL) || (iWindow < 0) || (iWindow >= XUI_DOCK_PANEL_WINDOW_CAPACITY) || !pData->arrWindows[iWindow].bUsed ) return 0;
	oldIndex = __xuiDockFloatOrderIndex(pData, iWindow);
	if ( oldIndex == pData->iFloatCount - 1 && oldIndex >= 0 ) return 0;
	if ( oldIndex >= 0 ) {
		int i;
		for ( i = oldIndex; i < pData->iFloatCount - 1 && i < XUI_DOCK_PANEL_WINDOW_CAPACITY - 1; i++ ) {
			pData->arrFloatOrder[i] = pData->arrFloatOrder[i + 1];
		}
		if ( pData->iFloatCount > 0 ) pData->iFloatCount--;
	}
	if ( pData->iFloatCount >= XUI_DOCK_PANEL_WINDOW_CAPACITY ) return 0;
	pData->arrFloatOrder[pData->iFloatCount++] = iWindow;
	__xuiDockFloatOrderRefreshLayers(pData);
	return 1;
}

static void __xuiDockFloatOrderClear(xui_dock_panel_data_t* pData)
{
	int i;
	if ( pData == NULL ) return;
	pData->iFloatCount = 0;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) pData->arrFloatOrder[i] = -1;
}

static int __xuiDockPanelWidgetAlive(xui_widget pWidget, xui_dock_panel_data_t* pData)
{
	xui_context pContext;
	if ( !xuiInternalWidgetIsValid(pWidget) ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext) &&
		__xuiDockPanelGetData(pWidget) == pData;
}

static void __xuiDockModelChanged(xui_dock_panel_data_t* pData)
{
	if ( pData == NULL ) return;
	pData->iModelGeneration++;
	if ( pData->iModelGeneration == 0u ) pData->iModelGeneration = 1u;
}

static void __xuiDockAutoHideReturnFocusGone(void* pUser)
{
	((xui_dock_panel_data_t*)pUser)->pAutoHideReturnFocus = NULL;
}

static void __xuiDockWatchAutoHideReturnFocus(xui_dock_panel_data_t* pData, xui_widget pFocus)
{
	xuiLifetimeUnwatch(&pData->tAutoHideReturnFocusWatch);
	pData->pAutoHideReturnFocus = NULL;
	if ( pFocus != NULL && xuiWidgetLifetimeWatch(pFocus, &pData->tAutoHideReturnFocusWatch,
	     __xuiDockAutoHideReturnFocusGone, pData) == XUI_OK ) pData->pAutoHideReturnFocus = pFocus;
}

static int __xuiDockFocusInAutoHideHost(xui_dock_panel_data_t* pData, int iWindow, xui_widget pFocus)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	return w != NULL && __xuiDockWidgetIsDescendantOf(pFocus, w->pHostWidget);
}

enum { XUI_DOCK_AUTO_HIDE_REPLACE, XUI_DOCK_AUTO_HIDE_DISMISS, XUI_DOCK_AUTO_HIDE_POINTER_DISMISS };

static int __xuiDockSetAutoHideExpansion(xui_widget pWidget, xui_dock_panel_data_t* pData, int iWindow, int iMode)
{
	int iPrevious = pData->iAutoHideExpandWindow;
	xui_widget pFocus;
	if ( iPrevious == iWindow ) return 1;
	if ( iPrevious >= 0 && pData->tPointerOwner.bActive ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iPrevious);
		xui_widget pressed = pData->pPressedHostButton;
		int bHostButton = w != NULL && pressed != NULL &&
			(pressed == w->pCloseButtonWidget || pressed == w->pPinButtonWidget);
		/* Rail drags capture the DockPanel itself. A reopened host can reuse its
		 * buttons without a visibility change, so retire either gesture here. */
		if ( pData->iDragWindow == iPrevious || bHostButton ) {
			uint64_t iGeneration = pData->iModelGeneration;
			(void)__xuiDockCancelPointerInteraction(pWidget, pData);
			if ( !__xuiDockPanelWidgetAlive(pWidget, pData) || pData->iModelGeneration != iGeneration ||
			     pData->iAutoHideExpandWindow != iPrevious ) return 0;
		}
	}
	pFocus = xuiGetFocusWidget(xuiWidgetGetContext(pWidget));
	if ( iWindow >= 0 ) {
		int iOutgoing = iPrevious >= 0 ? iPrevious : pData->iAutoHideReturnWindow;
		/* Switching overlays (or reopening before layout) carries the original return target. */
		if ( !__xuiDockFocusInAutoHideHost(pData, iOutgoing, pFocus) &&
		     !(pData->iAutoHideReturnWindow >= 0 && pData->bAutoHideReturnFromDock && pFocus == pWidget) ) {
			__xuiDockWatchAutoHideReturnFocus(pData, pFocus);
		}
		pData->iAutoHideReturnWindow = -1;
	} else {
		pData->bAutoHideReturnFromDock = iMode == XUI_DOCK_AUTO_HIDE_POINTER_DISMISS && pFocus == pWidget;
		if ( iMode != XUI_DOCK_AUTO_HIDE_REPLACE && pData->pAutoHideReturnFocus != NULL &&
		     (pData->bAutoHideReturnFromDock || __xuiDockFocusInAutoHideHost(pData, iPrevious, pFocus)) ) {
			pData->iAutoHideReturnWindow = iPrevious;
		} else {
			pData->iAutoHideReturnWindow = -1;
			__xuiDockWatchAutoHideReturnFocus(pData, NULL);
		}
	}
	pData->bAutoHidePointerFocus = 0;
	pData->iAutoHideExpandWindow = iWindow;
	if ( iPrevious >= 0 && pData->iPendingFocusWindow == iPrevious ) pData->iPendingFocusWindow = -1;
	return 1;
}

static void __xuiDockApplyAutoHideReturnFocus(xui_widget pWidget, xui_dock_panel_data_t* pData)
{
	xui_context pContext;
	xui_widget pFocus, pReturn;
	int iWindow = pData->iAutoHideReturnWindow;
	if ( iWindow < 0 ) return;
	pContext = xuiWidgetGetContext(pWidget);
	pFocus = xuiGetFocusWidget(pContext);
	pReturn = pData->pAutoHideReturnFocus;
	/* Decide just before layout hides the host, after click handling and state callbacks. */
	if ( pData->iPendingFocusWindow >= 0 ||
	     (!__xuiDockFocusInAutoHideHost(pData, iWindow, pFocus) && !(pData->bAutoHideReturnFromDock && pFocus == pWidget)) ||
	     __xuiDockFocusInAutoHideHost(pData, iWindow, pReturn) || !xuiWidgetGetEffectiveFocusable(pReturn) ) pReturn = NULL;
	pData->iAutoHideReturnWindow = -1;
	__xuiDockWatchAutoHideReturnFocus(pData, NULL);
	if ( pReturn != NULL ) (void)xuiSetFocusWidget(pContext, pReturn);
}

static void __xuiDockCollapseAutoHide(xui_widget pWidget, xui_dock_panel_data_t* pData, int iMode)
{
	if ( pData->iAutoHideExpandWindow < 0 || !__xuiDockSetAutoHideExpansion(pWidget, pData, -1, iMode) ) return;
	pData->iChangeCount++;
	__xuiDockInvalidate(pWidget, 1);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
}

static int __xuiDockNotifyState(xui_widget pWidget, xui_dock_panel_data_t* pData, xui_dock_window_slot_t* pWin, int iOldState, int iNewState)
{
	xui_dock_window_state_proc onStateChanged;
	uint64_t iGeneration;
	int iWindow;
	if ( iOldState == iNewState ) return 1;
	iWindow = pWin->iWindow;
	pData->iChangeCount++;
	pData->iWindowChangeCount++;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	onStateChanged = pData->onStateChanged;
	iGeneration = pData->iModelGeneration;
	if ( onStateChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onStateChanged, xui_dock_window_state_proc, pData->pStateUser, pWidget, iWindow, iOldState, iNewState);
	}
	return __xuiDockPanelWidgetAlive(pWidget, pData) &&
		pData->iModelGeneration == iGeneration &&
		__xuiDockWindowAt(pData, iWindow) == pWin && pWin->iState == iNewState;
}

static int __xuiDockSetWindowState(xui_widget pWidget, xui_dock_panel_data_t* pData, xui_dock_window_slot_t* pWin, int iState)
{
	xui_proxy pProxy;
	int oldState;
	if ( pWin == NULL ) return 0;
	oldState = pWin->iState;
	if ( oldState == XUI_DOCK_PANEL_WINDOW_FLOATING && iState != oldState &&
	     pData->iDragWindow == pWin->iWindow &&
	     (pData->iDragType == XUI_DOCK_DRAG_FLOAT || pData->iDragType == XUI_DOCK_DRAG_FLOAT_RESIZE) ) {
		uint64_t iGeneration = pData->iModelGeneration;
		/* The same host can remain visible when docked; retire its floating gesture. */
		(void)__xuiDockCancelPointerInteraction(pWidget, pData);
		if ( !__xuiDockPanelWidgetAlive(pWidget, pData) || pData->iModelGeneration != iGeneration ) return 0;
	}
	if ( oldState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && iState != oldState &&
	     pData->iAutoHideExpandWindow == pWin->iWindow &&
	     !__xuiDockSetAutoHideExpansion(pWidget, pData, -1,
		iState == XUI_DOCK_PANEL_WINDOW_HIDDEN ? XUI_DOCK_AUTO_HIDE_DISMISS : XUI_DOCK_AUTO_HIDE_REPLACE) ) return 0;
	pWin->iState = iState;
	if ( oldState != iState ) __xuiDockModelChanged(pData);
	if ( oldState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && iState != XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
		pProxy = (pWidget != NULL) ? xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget)) : NULL;
		__xuiDockReleaseAutoHideLabel(pProxy, pWin);
	} else if ( iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
		pWin->bAutoHideLabelDirty = 1;
	}
	if ( pData != NULL ) {
		if ( iState == XUI_DOCK_PANEL_WINDOW_FLOATING ) {
			(void)__xuiDockFloatOrderBringToFront(pData, pWin->iWindow);
		} else if ( oldState == XUI_DOCK_PANEL_WINDOW_FLOATING ) {
			(void)__xuiDockFloatOrderRemove(pData, pWin->iWindow);
		}
	}
	return __xuiDockNotifyState(pWidget, pData, pWin, oldState, iState);
}

static void __xuiDockSetWidgetTreeLayer(xui_widget pWidget, int iLayer, int iZIndex)
{
	xui_widget pChild;
	if ( pWidget == NULL ) return;
	(void)xuiWidgetSetLayer(pWidget, iLayer, iZIndex);
	for ( pChild = xuiWidgetGetFirstChild(pWidget); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
		__xuiDockSetWidgetTreeLayer(pChild, iLayer, iZIndex);
	}
}

static void __xuiDockSetHostLayer(xui_dock_window_slot_t* pWin)
{
	xui_dock_panel_data_t* pData;
	int iLayer;
	int iZIndex;
	if ( pWin->pHostWidget == NULL ) return;
	pData = pWin->pOwner;
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_FLOATING ) {
		int idx = __xuiDockFloatOrderIndex(pData, pWin->iWindow);
		if ( idx < 0 ) idx = pWin->iWindow;
		iLayer = XUI_LAYER_FLOATING;
		iZIndex = XUI_WINDOW_Z_NORMAL + idx + 1;
	} else if ( pData != NULL && pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && pData->iAutoHideExpandWindow == pWin->iWindow ) {
		iLayer = XUI_LAYER_FLOATING;
		iZIndex = XUI_WINDOW_Z_NORMAL + XUI_DOCK_PANEL_WINDOW_CAPACITY + pWin->iWindow + 1;
	} else {
		iLayer = XUI_LAYER_NORMAL;
		iZIndex = 0;
	}
	__xuiDockSetWidgetTreeLayer(pWin->pHostWidget, iLayer, iZIndex);
}

static void __xuiDockBringHostToSiblingFront(xui_dock_window_slot_t* pWin)
{
	xui_widget pParent;
	int iLayer;
	int iZIndex;
	if ( (pWin == NULL) || (pWin->pHostWidget == NULL) ) return;
	pParent = xuiWidgetGetParent(pWin->pHostWidget);
	if ( (pParent == NULL) || (xuiWidgetGetLastChild(pParent) == pWin->pHostWidget) ) return;
	iLayer = 0;
	iZIndex = 0;
	(void)xuiWidgetGetLayer(pWin->pHostWidget, &iLayer, &iZIndex);
	if ( xuiInternalWidgetDetachPart(pWin->pPanelWidget,pWin->pHostWidget) != XUI_OK ) return;
	if ( xuiInternalWidgetInsertPart(pWin->pPanelWidget,pParent,pWin->pHostWidget,NULL) != XUI_OK ) return;
	(void)xuiWidgetSetLayer(pWin->pHostWidget, iLayer, iZIndex);
}

static void __xuiDockRefreshHostInputOrder(xui_dock_panel_data_t* pData)
{
	xui_widget pCapture;
	xui_widget pParent;
	xui_widget pChild;
	int arrDesired[XUI_DOCK_PANEL_WINDOW_CAPACITY + 1];
	int iDesiredCount;
	int iDesiredIndex;
	int bElevatedSeen;
	int bOrderMatches;
	int i;
	if ( pData == NULL ) return;
	pParent = NULL;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		if ( pData->arrWindows[i].bUsed && pData->arrWindows[i].pPanelWidget != NULL ) {
			pParent = pData->arrWindows[i].pPanelWidget;
			break;
		}
	}
	pCapture = pData->pPointerCaptureWidget;
	if ( __xuiDockPointerTargetIsFloatingHost(pData, pCapture) ) return;
	iDesiredCount = 0;
	for ( i = 0; i < pData->iFloatCount && i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pData->arrFloatOrder[i]);
		if ( (w != NULL) && (w->iState == XUI_DOCK_PANEL_WINDOW_FLOATING) && xuiWidgetGetVisible(w->pHostWidget) ) {
			arrDesired[iDesiredCount++] = w->iWindow;
		}
	}
	if ( pData->iAutoHideExpandWindow >= 0 ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pData->iAutoHideExpandWindow);
		if ( (w != NULL) && (w->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE) && xuiWidgetGetVisible(w->pHostWidget) ) {
			arrDesired[iDesiredCount++] = w->iWindow;
		}
	}
	if ( pParent == NULL || iDesiredCount <= 0 ) return;
	iDesiredIndex = 0;
	bElevatedSeen = 0;
	bOrderMatches = 1;
	for ( pChild = xuiWidgetGetFirstChild(pParent); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
		xui_dock_window_slot_t* w = NULL;
		for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
			if ( pData->arrWindows[i].bUsed && pData->arrWindows[i].pHostWidget == pChild ) {
				w = &pData->arrWindows[i];
				break;
			}
		}
		if ( w == NULL || !xuiWidgetGetVisible(pChild) ) continue;
		if ( (w->iState == XUI_DOCK_PANEL_WINDOW_FLOATING) ||
		     (w->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && pData->iAutoHideExpandWindow == w->iWindow) ) {
			bElevatedSeen = 1;
			if ( iDesiredIndex >= iDesiredCount || arrDesired[iDesiredIndex] != w->iWindow ) {
				bOrderMatches = 0;
				break;
			}
			iDesiredIndex++;
		} else if ( bElevatedSeen ) {
			bOrderMatches = 0;
			break;
		}
	}
	if ( bOrderMatches && iDesiredIndex == iDesiredCount ) return;
	for ( i = 0; i < iDesiredCount; i++ ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, arrDesired[i]);
		if ( w != NULL ) __xuiDockBringHostToSiblingFront(w);
	}
}

static int __xuiDockPaneIndexOfWindow(xui_dock_pane_slot_t* pPane, int iWindow)
{
	int i;
	if ( pPane == NULL ) return -1;
	for ( i = 0; i < pPane->iWindowCount; i++ ) {
		if ( pPane->arrWindows[i] == iWindow ) return i;
	}
	return -1;
}

static int __xuiDockPaneActiveWindow(xui_dock_pane_slot_t* pPane)
{
	if ( (pPane == NULL) || (pPane->iWindowCount <= 0) || (pPane->iActiveIndex < 0) || (pPane->iActiveIndex >= pPane->iWindowCount) ) return -1;
	return pPane->arrWindows[pPane->iActiveIndex];
}

static xui_widget __xuiDockFindFocusableWidget(xui_widget pWidget)
{
	xui_widget pChild;
	xui_widget pFocus;
	if ( (pWidget == NULL) || !pWidget->bVisible || !pWidget->bEnabled ) return NULL;
	if ( pWidget->bFocusable ) return pWidget;
	for ( pChild = pWidget->pFirstChild; pChild != NULL; pChild = pChild->pNextSibling ) {
		pFocus = __xuiDockFindFocusableWidget(pChild);
		if ( pFocus != NULL ) return pFocus;
	}
	return NULL;
}

static int __xuiDockApplyPendingFocus(xui_widget pWidget, xui_dock_panel_data_t* pData)
{
	xui_dock_window_slot_t* pWin;
	xui_context pContext;
	xui_widget pFocus;
	if ( (pWidget == NULL) || (pData == NULL) || (pData->iPendingFocusWindow < 0) ) return XUI_OK;
	pWin = __xuiDockWindowAt(pData, pData->iPendingFocusWindow);
	if ( pWin == NULL ) {
		pData->iPendingFocusWindow = -1;
		return XUI_OK;
	}
	if ( (pWin->iState == XUI_DOCK_PANEL_WINDOW_HIDDEN) || (pWin->pHostWidget == NULL) || !xuiWidgetGetVisible(pWin->pHostWidget) ) {
		if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_HIDDEN ) pData->iPendingFocusWindow = -1;
		return XUI_OK;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pFocus = xuiGetFocusWidget(pContext);
	/* Activating the pane from its chrome should not leave the current editor. */
	if ( !__xuiDockWidgetIsDescendantOf(pFocus, pWin->pClientWidget) || !xuiWidgetGetEffectiveFocusable(pFocus) ) {
		pFocus = __xuiDockFindFocusableWidget(pWin->pClientWidget);
	}
	if ( pFocus == NULL ) return XUI_OK;
	if ( xuiSetFocusWidget(pContext, pFocus) == XUI_OK ) {
		pData->iPendingFocusWindow = -1;
	}
	return XUI_OK;
}

static int __xuiDockRequestFocusWindow(xui_widget pWidget, xui_dock_panel_data_t* pData, int iWindow)
{
	if ( (pWidget == NULL) || (pData == NULL) || (iWindow < 0) ) return XUI_OK;
	pData->iPendingFocusWindow = iWindow;
	return __xuiDockApplyPendingFocus(pWidget, pData);
}

static int __xuiDockPaneNotifyActiveChanged(xui_widget pWidget, xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane, int oldWindow)
{
	xui_dock_active_proc onActiveChanged;
	uint64_t iGeneration;
	int iPane;
	int newWindow;
	if ( (pData == NULL) || (pPane == NULL) ) return 0;
	iPane = pPane->iPane;
	newWindow = __xuiDockPaneActiveWindow(pPane);
	if ( oldWindow == newWindow ) return 1;
	(void)__xuiDockRequestFocusWindow(pWidget, pData, newWindow);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	onActiveChanged = pData->onActiveChanged;
	iGeneration = pData->iModelGeneration;
	if ( onActiveChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onActiveChanged, xui_dock_active_proc, pData->pActiveUser, pWidget, iPane, oldWindow, newWindow);
	}
	return __xuiDockPanelWidgetAlive(pWidget, pData) &&
		pData->iModelGeneration == iGeneration &&
		__xuiDockPaneAt(pData, iPane) == pPane && __xuiDockPaneActiveWindow(pPane) == newWindow;
}

static int __xuiDockWindowAutoHideStripRegionFromPane(xui_dock_panel_data_t* pData, xui_dock_window_slot_t* pWin)
{
	xui_dock_pane_slot_t* pPane;
	if ( (pData == NULL) || (pWin == NULL) || (pWin->iState != XUI_DOCK_PANEL_WINDOW_DOCKED) || !pWin->bDockable ) return -1;
	pPane = __xuiDockPaneAt(pData, pWin->iPane);
	if ( pPane == NULL ) return -1;
	if ( __xuiDockRegionIsAutoHideSide(pPane->iRegion) ) return pPane->iRegion;
	if ( pPane->iRegion == XUI_DOCK_PANEL_REGION_DOCUMENT && __xuiDockSideIsSplit(pWin->iLastSide) ) {
		return __xuiDockRegionFromSide(pWin->iLastSide);
	}
	return -1;
}

static int __xuiDockPaneCanAutoHide(xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane)
{
	xui_dock_window_slot_t* pWin;
	if ( pPane == NULL ) return 0;
	pWin = __xuiDockWindowAt(pData, __xuiDockPaneActiveWindow(pPane));
	return __xuiDockRegionIsAutoHideSide(__xuiDockWindowAutoHideStripRegionFromPane(pData, pWin));
}

static int __xuiDockPaneUsesTabs(const xui_dock_pane_slot_t* pPane)
{
	return (pPane != NULL) && (pPane->iWindowCount > 1);
}

static int __xuiDockPaneSetActiveIndex(xui_widget pWidget, xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane, int iIndex)
{
	int oldWindow;
	if ( (pPane == NULL) || (iIndex < 0) || (iIndex >= pPane->iWindowCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pPane->iActiveIndex == iIndex ) {
		if ( __xuiDockPaneUsesTabs(pPane) && (iIndex < pPane->iFirstVisibleTab ||
		     iIndex >= pPane->iFirstVisibleTab + pPane->iVisibleTabCount) ) {
			pPane->bRevealActiveTab = 1;
			__xuiDockInvalidate(pWidget, 1);
		}
		return XUI_OK;
	}
	oldWindow = __xuiDockPaneActiveWindow(pPane);
	pPane->iActiveIndex = iIndex;
	pPane->bRevealActiveTab = __xuiDockPaneUsesTabs(pPane);
	__xuiDockModelChanged(pData);
	pData->iChangeCount++;
	if ( !__xuiDockPaneNotifyActiveChanged(pWidget, pData, pPane, oldWindow) ) return XUI_OK;
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

static void __xuiDockPaneRefreshLastTabIndices(xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane)
{
	int i;
	if ( (pData == NULL) || (pPane == NULL) ) return;
	for ( i = 0; i < pPane->iWindowCount; i++ ) {
		xui_dock_window_slot_t* pWin = __xuiDockWindowAt(pData, pPane->arrWindows[i]);
		if ( pWin != NULL ) pWin->iLastTabIndex = i;
	}
}

static int __xuiDockPaneMoveWindow(xui_widget pWidget, xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane, int iFrom, int iInsert)
{
	int iWindow;
	int oldWindow;
	int i;
	if ( (pData == NULL) || (pPane == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (iFrom < 0) || (iFrom >= pPane->iWindowCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iInsert < 0 ) iInsert = 0;
	if ( iInsert > pPane->iWindowCount ) iInsert = pPane->iWindowCount;
	if ( (iInsert == iFrom) || (iInsert == iFrom + 1) ) return XUI_OK;
	oldWindow = __xuiDockPaneActiveWindow(pPane);
	iWindow = pPane->arrWindows[iFrom];
	if ( iInsert > iFrom ) iInsert--;
	for ( i = iFrom; i < pPane->iWindowCount - 1; i++ ) {
		pPane->arrWindows[i] = pPane->arrWindows[i + 1];
	}
	for ( i = pPane->iWindowCount - 1; i > iInsert; i-- ) {
		pPane->arrWindows[i] = pPane->arrWindows[i - 1];
	}
	pPane->arrWindows[iInsert] = iWindow;
	pPane->iActiveIndex = iInsert;
	__xuiDockPaneRefreshLastTabIndices(pData, pPane);
	__xuiDockModelChanged(pData);
	pData->iChangeCount++;
	pData->iLayoutChangeCount++;
	if ( !__xuiDockPaneNotifyActiveChanged(pWidget, pData, pPane, oldWindow) ) return XUI_OK;
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

static int __xuiDockPaneAddWindow(xui_widget pWidget, xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane, int iWindow)
{
	xui_dock_window_slot_t* pWin;
	int iInsert;
	int oldWindow;
	int idx;
	int i;
	if ( pPane == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pWin = __xuiDockWindowAt(pData, iWindow);
	if ( pWin == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	idx = __xuiDockPaneIndexOfWindow(pPane, iWindow);
	if ( idx >= 0 ) {
		pWin->iLastTabIndex = idx;
		return __xuiDockPaneSetActiveIndex(pWidget, pData, pPane, idx);
	}
	if ( pPane->iWindowCount >= XUI_DOCK_PANEL_PANE_WINDOW_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
	oldWindow = __xuiDockPaneActiveWindow(pPane);
	iInsert = pPane->iWindowCount;
	if ( pWin->iLastTabIndex >= 0 && pWin->iLastTabIndex <= pPane->iWindowCount ) iInsert = pWin->iLastTabIndex;
	for ( i = pPane->iWindowCount; i > iInsert; i-- ) {
		pPane->arrWindows[i] = pPane->arrWindows[i - 1];
	}
	pPane->arrWindows[iInsert] = iWindow;
	pPane->iWindowCount++;
	pPane->iActiveIndex = iInsert;
	pWin->iPane = pPane->iPane;
	pWin->iRegion = pPane->iRegion;
	pWin->iLastRegion = pPane->iRegion;
	pWin->iLastSide = XUI_DOCK_PANEL_SIDE_FILL;
	if ( __xuiDockRectRenderable(pPane->tRect) ) pWin->tLastDockRect = pPane->tRect;
	__xuiDockModelChanged(pData);
	if ( !__xuiDockSetWindowState(pWidget, pData, pWin, XUI_DOCK_PANEL_WINDOW_DOCKED) ) return XUI_OK;
	__xuiDockPaneRefreshLastTabIndices(pData, pPane);
	pData->iChangeCount++;
	pData->iLayoutChangeCount++;
	if ( !__xuiDockPaneNotifyActiveChanged(pWidget, pData, pPane, oldWindow) ) return XUI_OK;
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

static void __xuiDockRememberLastDockRect(xui_dock_panel_data_t* pData, xui_dock_window_slot_t* pWin)
{
	xui_dock_pane_slot_t* pPane;
	if ( (pData == NULL) || (pWin == NULL) || (pWin->iPane < 0) ) return;
	pPane = __xuiDockPaneAt(pData, pWin->iPane);
	if ( (pPane != NULL) && __xuiDockRectRenderable(pPane->tRect) ) {
		pWin->tLastDockRect = pPane->tRect;
	}
}

static void __xuiDockReplaceRootOrChild(xui_dock_panel_data_t* pData, int iOldNode, int iNewNode)
{
	xui_dock_node_slot_t* oldNode;
	xui_dock_node_slot_t* parent;
	int parentIndex;
	int i;
	oldNode = __xuiDockNodeAt(pData, iOldNode);
	if ( oldNode == NULL ) return;
	parentIndex = oldNode->iParent;
	if ( parentIndex < 0 ) {
		for ( i = 0; i < XUI_DOCK_PANEL_REGION_COUNT; i++ ) {
			if ( pData->arrRegions[i].iRootNode == iOldNode ) {
				pData->arrRegions[i].iRootNode = iNewNode;
				break;
			}
		}
	} else {
		parent = __xuiDockNodeAt(pData, parentIndex);
		if ( parent != NULL ) {
			if ( parent->iFirst == iOldNode ) parent->iFirst = iNewNode;
			if ( parent->iSecond == iOldNode ) parent->iSecond = iNewNode;
		}
	}
	if ( iNewNode >= 0 ) {
		pData->arrNodes[iNewNode].iParent = parentIndex;
	}
}

static void __xuiDockCollapsePaneIfEmpty(xui_dock_panel_data_t* pData, int iPane)
{
	xui_dock_pane_slot_t* pPane;
	xui_dock_node_slot_t* pNode;
	xui_dock_node_slot_t* pParent;
	int nodeIndex;
	int parentIndex;
	int siblingIndex;
	int grandIndex;
	pPane = __xuiDockPaneAt(pData, iPane);
	if ( (pPane == NULL) || (pPane->iWindowCount > 0) ) return;
	nodeIndex = pPane->iNode;
	pNode = __xuiDockNodeAt(pData, nodeIndex);
	parentIndex = (pNode != NULL) ? pNode->iParent : -1;
	if ( parentIndex < 0 ) {
		__xuiDockReplaceRootOrChild(pData, nodeIndex, -1);
		__xuiDockFreeNode(pData, nodeIndex);
		__xuiDockFreePane(pData, iPane);
		return;
	}
	pParent = __xuiDockNodeAt(pData, parentIndex);
	if ( pParent == NULL ) return;
	siblingIndex = (pParent->iFirst == nodeIndex) ? pParent->iSecond : pParent->iFirst;
	grandIndex = pParent->iParent;
	__xuiDockReplaceRootOrChild(pData, parentIndex, siblingIndex);
	if ( siblingIndex >= 0 ) pData->arrNodes[siblingIndex].iParent = grandIndex;
	__xuiDockFreeNode(pData, nodeIndex);
	__xuiDockFreeNode(pData, parentIndex);
	__xuiDockFreePane(pData, iPane);
}

static int __xuiDockPaneRemoveWindow(xui_widget pWidget, xui_dock_panel_data_t* pData, int iPane, int iWindow)
{
	xui_dock_pane_slot_t* pPane;
	xui_dock_window_slot_t* pWin;
	int oldWindow;
	int idx;
	int i;
	pPane = __xuiDockPaneAt(pData, iPane);
	pWin = __xuiDockWindowAt(pData, iWindow);
	if ( (pPane == NULL) || (pWin == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	idx = __xuiDockPaneIndexOfWindow(pPane, iWindow);
	if ( idx < 0 ) return XUI_OK;
	oldWindow = __xuiDockPaneActiveWindow(pPane);
	pWin->iLastTabIndex = idx;
	for ( i = idx; i < pPane->iWindowCount - 1; i++ ) {
		pPane->arrWindows[i] = pPane->arrWindows[i + 1];
	}
	pPane->iWindowCount--;
	if ( pPane->iWindowCount <= 0 ) {
		pPane->iActiveIndex = -1;
	} else if ( pPane->iActiveIndex >= pPane->iWindowCount ) {
		pPane->iActiveIndex = pPane->iWindowCount - 1;
	} else if ( pPane->iActiveIndex > idx ) {
		pPane->iActiveIndex--;
	}
	pWin->iPane = -1;
	__xuiDockPaneRefreshLastTabIndices(pData, pPane);
	__xuiDockModelChanged(pData);
	if ( !__xuiDockPaneNotifyActiveChanged(pWidget, pData, pPane, oldWindow) ) return XUI_OK;
	__xuiDockCollapsePaneIfEmpty(pData, iPane);
	pData->iChangeCount++;
	pData->iLayoutChangeCount++;
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

static int __xuiDockDetachWindow(xui_widget pWidget, xui_dock_panel_data_t* pData, int iWindow)
{
	xui_dock_window_slot_t* pWin;
	pWin = __xuiDockWindowAt(pData, iWindow);
	if ( pWin == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pWin->iPane >= 0 ) {
		return __xuiDockPaneRemoveWindow(pWidget, pData, pWin->iPane, iWindow);
	}
	return XUI_OK;
}

static int __xuiDockFirstPaneInNode(xui_dock_panel_data_t* pData, int iNode)
{
	xui_dock_node_slot_t* pNode = __xuiDockNodeAt(pData, iNode);
	int pane;
	if ( pNode == NULL ) return -1;
	if ( pNode->iType == XUI_DOCK_NODE_PANE ) return pNode->iPane;
	if ( pNode->iType == XUI_DOCK_NODE_SPLIT ) {
		pane = __xuiDockFirstPaneInNode(pData, pNode->iFirst);
		if ( pane >= 0 ) return pane;
		return __xuiDockFirstPaneInNode(pData, pNode->iSecond);
	}
	return -1;
}

static int __xuiDockCanAllocateAfterDetach(xui_dock_panel_data_t* pData,
	xui_dock_window_slot_t* pWin, int iPaneNeeded, int iNodeNeeded)
{
	xui_dock_pane_slot_t* pSourcePane;
	xui_dock_node_slot_t* pSourceNode;
	int iFreePanes;
	int iFreeNodes;
	if ( (pData == NULL) || (pWin == NULL) ) return 0;
	iFreePanes = XUI_DOCK_PANEL_PANE_CAPACITY - pData->iPaneCount;
	iFreeNodes = XUI_DOCK_PANEL_NODE_CAPACITY - pData->iNodeCount;
	pSourcePane = __xuiDockPaneAt(pData, pWin->iPane);
	if ( pSourcePane != NULL && pSourcePane->iWindowCount == 1 ) {
		pSourceNode = __xuiDockNodeAt(pData, pSourcePane->iNode);
		iFreePanes++;
		if ( pSourceNode != NULL ) iFreeNodes += (pSourceNode->iParent >= 0) ? 2 : 1;
	}
	return iFreePanes >= iPaneNeeded && iFreeNodes >= iNodeNeeded;
}

static int __xuiDockRegionRootWillBeEmptyAfterDetach(xui_dock_panel_data_t* pData,
	xui_dock_window_slot_t* pWin, int iRegion)
{
	xui_dock_pane_slot_t* pSourcePane;
	if ( (pData == NULL) || (pWin == NULL) || !__xuiDockRegionValid(iRegion) ) return 1;
	if ( pData->arrRegions[iRegion].iRootNode < 0 ) return 1;
	pSourcePane = __xuiDockPaneAt(pData, pWin->iPane);
	return pSourcePane != NULL && pSourcePane->iRegion == iRegion &&
		pSourcePane->iWindowCount == 1 &&
		pSourcePane->iNode == pData->arrRegions[iRegion].iRootNode;
}

static int __xuiDockDockWindowToRegion(xui_widget pWidget, xui_dock_panel_data_t* pData, int iWindow, int iRegion, int iSide, float fRatio, int* pPane)
{
	xui_dock_region_slot_t* pRegion;
	xui_dock_node_slot_t* pSplit;
	xui_dock_window_slot_t* pWin;
	int oldRoot;
	int newPaneNode;
	int splitNode;
	int paneIndex;
	int oldFirst;
	int iPaneNeeded;
	int iNodeNeeded;
	int ret;
	if ( !__xuiDockRegionValid(iRegion) || !__xuiDockSideValid(iSide) ) return XUI_ERROR_INVALID_ARGUMENT;
	pRegion = &pData->arrRegions[iRegion];
	pWin = __xuiDockWindowAt(pData, iWindow);
	if ( pWin == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iSide == XUI_DOCK_PANEL_SIDE_NONE ) iSide = XUI_DOCK_PANEL_SIDE_FILL;
	fRatio = __xuiDockClamp((fRatio > 0.0f) ? fRatio : 0.25f, 0.10f, 0.90f);
	if ( __xuiDockRegionRootWillBeEmptyAfterDetach(pData, pWin, iRegion) ) {
		iPaneNeeded = 1;
		iNodeNeeded = 1;
	} else if ( iSide == XUI_DOCK_PANEL_SIDE_FILL ) {
		iPaneNeeded = 0;
		iNodeNeeded = 0;
	} else {
		iPaneNeeded = 1;
		iNodeNeeded = 2;
	}
	if ( !__xuiDockCanAllocateAfterDetach(pData, pWin, iPaneNeeded, iNodeNeeded) ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	ret = __xuiDockDetachWindow(pWidget, pData, iWindow);
	if ( ret != XUI_OK ) return ret;
	if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ) return XUI_OK;
	pWin = __xuiDockWindowAt(pData, iWindow);
	if ( pWin == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pRegion = &pData->arrRegions[iRegion];
	if ( (iSide == XUI_DOCK_PANEL_SIDE_FILL) || (pRegion->iRootNode < 0) ) {
		if ( pRegion->iRootNode < 0 ) {
			pRegion->iRootNode = __xuiDockAllocPaneNode(pData, iRegion);
			if ( pRegion->iRootNode < 0 ) return XUI_ERROR_OUT_OF_MEMORY;
		}
		paneIndex = __xuiDockFirstPaneInNode(pData, pRegion->iRootNode);
		if ( paneIndex < 0 ) return XUI_ERROR_NOT_INITIALIZED;
		if ( pPane != NULL ) *pPane = paneIndex;
		ret = __xuiDockPaneAddWindow(pWidget, pData, &pData->arrPanes[paneIndex], iWindow);
		if ( ret == XUI_OK && __xuiDockPanelWidgetAlive(pWidget, pData) ) {
			pWin = __xuiDockWindowAt(pData, iWindow);
			if ( pWin != NULL ) pWin->iLastSide = XUI_DOCK_PANEL_SIDE_FILL;
		}
		return ret;
	}
	if ( !__xuiDockSideIsSplit(iSide) ) return XUI_ERROR_INVALID_ARGUMENT;
	oldRoot = pRegion->iRootNode;
	newPaneNode = __xuiDockAllocPaneNode(pData, iRegion);
	if ( newPaneNode < 0 ) return XUI_ERROR_OUT_OF_MEMORY;
	splitNode = __xuiDockAllocNode(pData, XUI_DOCK_NODE_SPLIT);
	if ( splitNode < 0 ) {
		paneIndex = pData->arrNodes[newPaneNode].iPane;
		__xuiDockFreeNode(pData, newPaneNode);
		__xuiDockFreePane(pData, paneIndex);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pSplit = &pData->arrNodes[splitNode];
	pSplit->iOrientation = ((iSide == XUI_DOCK_PANEL_SIDE_LEFT) || (iSide == XUI_DOCK_PANEL_SIDE_RIGHT)) ? XUI_DOCK_ORIENTATION_VERTICAL : XUI_DOCK_ORIENTATION_HORIZONTAL;
	if ( (iSide == XUI_DOCK_PANEL_SIDE_LEFT) || (iSide == XUI_DOCK_PANEL_SIDE_TOP) ) {
		pSplit->iFirst = newPaneNode;
		pSplit->iSecond = oldRoot;
		pSplit->fRatio = fRatio;
	} else {
		oldFirst = oldRoot;
		pSplit->iFirst = oldFirst;
		pSplit->iSecond = newPaneNode;
		pSplit->fRatio = 1.0f - fRatio;
	}
	pData->arrNodes[newPaneNode].iParent = splitNode;
	pData->arrNodes[oldRoot].iParent = splitNode;
	pRegion->iRootNode = splitNode;
	paneIndex = pData->arrNodes[newPaneNode].iPane;
	if ( pPane != NULL ) *pPane = paneIndex;
	ret = __xuiDockPaneAddWindow(pWidget, pData, &pData->arrPanes[paneIndex], iWindow);
	if ( ret == XUI_OK && __xuiDockPanelWidgetAlive(pWidget, pData) ) {
		pWin = __xuiDockWindowAt(pData, iWindow);
		if ( pWin != NULL ) pWin->iLastSide = iSide;
	}
	return ret;
}

static int __xuiDockDockWindowToPaneSide(xui_widget pWidget, xui_dock_panel_data_t* pData, int iWindow, int iPane, int iSide, float fRatio, int* pNewPane)
{
	xui_dock_pane_slot_t* pTargetPane;
	xui_dock_node_slot_t* pTargetNode;
	xui_dock_node_slot_t* pSplit;
	xui_dock_window_slot_t* pWin;
	int targetNode;
	int parentNode;
	int newPaneNode;
	int splitNode;
	int newPane;
	int ret;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiDockSideValid(iSide) ) return XUI_ERROR_INVALID_ARGUMENT;
	pTargetPane = __xuiDockPaneAt(pData, iPane);
	pWin = __xuiDockWindowAt(pData, iWindow);
	if ( (pTargetPane == NULL) || (pWin == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iSide == XUI_DOCK_PANEL_SIDE_NONE ) iSide = XUI_DOCK_PANEL_SIDE_FILL;
	if ( iSide == XUI_DOCK_PANEL_SIDE_FILL ) {
		if ( pWin->iPane == iPane ) {
			if ( pNewPane != NULL ) *pNewPane = iPane;
			return __xuiDockPaneAddWindow(pWidget, pData, pTargetPane, iWindow);
		}
		ret = __xuiDockDetachWindow(pWidget, pData, iWindow);
		if ( ret != XUI_OK ) return ret;
		if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ) return XUI_OK;
		pWin = __xuiDockWindowAt(pData, iWindow);
		pTargetPane = __xuiDockPaneAt(pData, iPane);
		if ( pTargetPane == NULL || pWin == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( pNewPane != NULL ) *pNewPane = iPane;
		return __xuiDockPaneAddWindow(pWidget, pData, pTargetPane, iWindow);
	}
	if ( !__xuiDockSideIsSplit(iSide) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (pWin->iPane == iPane) && (pTargetPane->iWindowCount <= 1) ) return XUI_OK;
	targetNode = pTargetPane->iNode;
	pTargetNode = __xuiDockNodeAt(pData, targetNode);
	if ( (pTargetNode == NULL) || (pTargetNode->iType != XUI_DOCK_NODE_PANE) ) return XUI_ERROR_INVALID_ARGUMENT;
	parentNode = pTargetNode->iParent;
	fRatio = __xuiDockClamp((fRatio > 0.0f) ? fRatio : 0.25f, 0.10f, 0.90f);
	newPaneNode = __xuiDockAllocPaneNode(pData, pTargetPane->iRegion);
	splitNode = __xuiDockAllocNode(pData, XUI_DOCK_NODE_SPLIT);
	if ( (newPaneNode < 0) || (splitNode < 0) ) {
		if ( newPaneNode >= 0 ) {
			newPane = pData->arrNodes[newPaneNode].iPane;
			__xuiDockFreeNode(pData, newPaneNode);
			__xuiDockFreePane(pData, newPane);
		}
		if ( splitNode >= 0 ) __xuiDockFreeNode(pData, splitNode);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	ret = __xuiDockDetachWindow(pWidget, pData, iWindow);
	if ( ret != XUI_OK ) {
		newPane = pData->arrNodes[newPaneNode].iPane;
		__xuiDockFreeNode(pData, newPaneNode);
		__xuiDockFreePane(pData, newPane);
		__xuiDockFreeNode(pData, splitNode);
		return ret;
	}
	if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ) return XUI_OK;
	pWin = __xuiDockWindowAt(pData, iWindow);
	pTargetPane = __xuiDockPaneAt(pData, iPane);
	pTargetNode = __xuiDockNodeAt(pData, targetNode);
	if ( (pWin == NULL) || (pTargetPane == NULL) || (pTargetNode == NULL) || (pTargetNode->iType != XUI_DOCK_NODE_PANE) ) {
		newPane = pData->arrNodes[newPaneNode].iPane;
		__xuiDockFreeNode(pData, newPaneNode);
		__xuiDockFreePane(pData, newPane);
		__xuiDockFreeNode(pData, splitNode);
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSplit = &pData->arrNodes[splitNode];
	pSplit->iParent = parentNode;
	pSplit->iOrientation = ((iSide == XUI_DOCK_PANEL_SIDE_LEFT) || (iSide == XUI_DOCK_PANEL_SIDE_RIGHT)) ? XUI_DOCK_ORIENTATION_VERTICAL : XUI_DOCK_ORIENTATION_HORIZONTAL;
	if ( (iSide == XUI_DOCK_PANEL_SIDE_LEFT) || (iSide == XUI_DOCK_PANEL_SIDE_TOP) ) {
		pSplit->iFirst = newPaneNode;
		pSplit->iSecond = targetNode;
		pSplit->fRatio = fRatio;
	} else {
		pSplit->iFirst = targetNode;
		pSplit->iSecond = newPaneNode;
		pSplit->fRatio = 1.0f - fRatio;
	}
	pData->arrNodes[newPaneNode].iParent = splitNode;
	__xuiDockReplaceRootOrChild(pData, targetNode, splitNode);
	pData->arrNodes[targetNode].iParent = splitNode;
	pData->arrNodes[splitNode].iParent = parentNode;
	newPane = pData->arrNodes[newPaneNode].iPane;
	if ( pNewPane != NULL ) *pNewPane = newPane;
	ret = __xuiDockPaneAddWindow(pWidget, pData, &pData->arrPanes[newPane], iWindow);
	if ( ret == XUI_OK && __xuiDockPanelWidgetAlive(pWidget, pData) ) {
		pWin = __xuiDockWindowAt(pData, iWindow);
		if ( pWin != NULL ) pWin->iLastSide = iSide;
	}
	return ret;
}

static xui_rect_t __xuiDockPreviewRectForSide(xui_rect_t r, int iSide)
{
	float w;
	float h;
	if ( iSide == XUI_DOCK_PANEL_SIDE_FILL || iSide == XUI_DOCK_PANEL_SIDE_NONE ) return __xuiDockInset(r, 4.0f, 4.0f);
	w = __xuiDockClamp(r.fW * 0.28f, 44.0f, __xuiDockMax(44.0f, r.fW - 8.0f));
	h = __xuiDockClamp(r.fH * 0.28f, 36.0f, __xuiDockMax(36.0f, r.fH - 8.0f));
	switch ( iSide ) {
	case XUI_DOCK_PANEL_SIDE_LEFT:
		return __xuiDockRect(r.fX + 4.0f, r.fY + 4.0f, w, __xuiDockMax(0.0f, r.fH - 8.0f));
	case XUI_DOCK_PANEL_SIDE_RIGHT:
		return __xuiDockRect(r.fX + r.fW - w - 4.0f, r.fY + 4.0f, w, __xuiDockMax(0.0f, r.fH - 8.0f));
	case XUI_DOCK_PANEL_SIDE_TOP:
		return __xuiDockRect(r.fX + 4.0f, r.fY + 4.0f, __xuiDockMax(0.0f, r.fW - 8.0f), h);
	case XUI_DOCK_PANEL_SIDE_BOTTOM:
		return __xuiDockRect(r.fX + 4.0f, r.fY + r.fH - h - 4.0f, __xuiDockMax(0.0f, r.fW - 8.0f), h);
	default:
		break;
	}
	return __xuiDockInset(r, 4.0f, 4.0f);
}

static int __xuiDockPaneTabInsertIndex(xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane, float x, float y)
{
	xui_rect_t last;
	int i;
	int lastIndex;
	if ( (pData == NULL) || (pPane == NULL) || (pPane->iWindowCount <= 1) ) return -1;
	if ( !__xuiDockRectContains(pPane->tTabStripRect, x, y) ) return -1;
	if ( __xuiDockRectContains(pPane->tCloseRect, x, y) || __xuiDockRectContains(pPane->tPinRect, x, y) ||
	     __xuiDockRectContains(pPane->tOptionRect, x, y) || __xuiDockRectContains(pPane->tOverflowRect, x, y) ) {
		return -1;
	}
	last = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	lastIndex = -1;
	for ( i = 0; i < pPane->iWindowCount; i++ ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pPane->arrWindows[i]);
		xui_rect_t tab;
		if ( w == NULL ) continue;
		tab = w->tTabRect;
		if ( tab.fW <= 0.0f || tab.fH <= 0.0f ) continue;
		if ( x < tab.fX + tab.fW * 0.5f ) return i;
		if ( x < tab.fX + tab.fW ) return i + 1;
		last = tab;
		lastIndex = i;
	}
	if ( lastIndex >= 0 && x >= last.fX + last.fW ) return lastIndex + 1;
	return -1;
}

static xui_rect_t __xuiDockPaneTabInsertRect(xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane, int iInsert)
{
	xui_rect_t tab;
	float x;
	int i;
	if ( (pData == NULL) || (pPane == NULL) || (pPane->iWindowCount <= 0) ) return __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	if ( iInsert < 0 ) iInsert = 0;
	if ( iInsert > pPane->iWindowCount ) iInsert = pPane->iWindowCount;
	x = -1.0f;
	if ( iInsert < pPane->iWindowCount ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pPane->arrWindows[iInsert]);
		if ( w != NULL && w->tTabRect.fW > 0.0f && w->tTabRect.fH > 0.0f ) x = w->tTabRect.fX;
	}
	if ( x < 0.0f ) {
		for ( i = pPane->iWindowCount - 1; i >= 0; i-- ) {
			xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pPane->arrWindows[i]);
			if ( w == NULL || w->tTabRect.fW <= 0.0f || w->tTabRect.fH <= 0.0f ) continue;
			tab = w->tTabRect;
			x = tab.fX + tab.fW;
			break;
		}
	}
	if ( x < 0.0f ) x = pPane->tTabStripRect.fX + 4.0f;
	return __xuiDockRect(x - 1.0f, pPane->tTabStripRect.fY + 4.0f, 2.0f, __xuiDockMax(0.0f, pPane->tTabStripRect.fH - 8.0f));
}

static int __xuiDockSetTabInsertPreview(xui_widget pWidget, xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane, int iWindow, int iInsert)
{
	xui_dock_drop_info_t info;
	xui_rect_t r;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->iDragInsertIndex = -1;
	(void)__xuiDockSetDragIndicator(pWidget, pData, NULL);
	if ( (pPane == NULL) || (iInsert < 0) ) return __xuiDockSetDragPreview(pWidget, pData, NULL);
	r = __xuiDockPaneTabInsertRect(pData, pPane, iInsert);
	if ( r.fW <= 0.0f || r.fH <= 0.0f ) return __xuiDockSetDragPreview(pWidget, pData, NULL);
	__xuiDockDropInfoReset(&info);
	info.bValid = 1;
	info.iWindow = iWindow;
	info.iPane = pPane->iPane;
	info.iRegion = pPane->iRegion;
	info.iSide = XUI_DOCK_PANEL_SIDE_FILL;
	info.tRect = r;
	pData->iDragInsertIndex = iInsert;
	return __xuiDockSetDragPreview(pWidget, pData, &info);
}

static float __xuiDockEdgeSize(float fSize)
{
	if ( fSize < 120.0f ) return 24.0f;
	if ( fSize > 360.0f ) return 90.0f;
	return fSize * 0.25f;
}

static xui_rect_t __xuiDockIndicatorRect(xui_rect_t tBase, float fW, float fH)
{
	return __xuiDockRect(tBase.fX + (tBase.fW - fW) * 0.5f, tBase.fY + (tBase.fH - fH) * 0.5f, fW, fH);
}

static xui_rect_t __xuiDockPanelIndicatorRect(xui_rect_t tBase, int iRegion)
{
	switch ( iRegion ) {
	case XUI_DOCK_PANEL_REGION_LEFT:
		return __xuiDockRect(tBase.fX + 18.0f, tBase.fY + (tBase.fH - 29.0f) * 0.5f, 31.0f, 29.0f);
	case XUI_DOCK_PANEL_REGION_RIGHT:
		return __xuiDockRect(tBase.fX + tBase.fW - 49.0f, tBase.fY + (tBase.fH - 29.0f) * 0.5f, 31.0f, 29.0f);
	case XUI_DOCK_PANEL_REGION_TOP:
		return __xuiDockRect(tBase.fX + (tBase.fW - 29.0f) * 0.5f, tBase.fY + 18.0f, 29.0f, 32.0f);
	case XUI_DOCK_PANEL_REGION_BOTTOM:
		return __xuiDockRect(tBase.fX + (tBase.fW - 29.0f) * 0.5f, tBase.fY + tBase.fH - 49.0f, 29.0f, 31.0f);
	default:
		break;
	}
	return __xuiDockRect(tBase.fX + (tBase.fW - 31.0f) * 0.5f, tBase.fY + (tBase.fH - 31.0f) * 0.5f, 31.0f, 31.0f);
}

static int __xuiDockPaneIndicatorHitSide(xui_rect_t tIndicator, float x, float y)
{
	xui_rect_t tCenter;
	xui_rect_t tPart;
	float fCell;
	float fGap;
	if ( !__xuiDockRectContains(tIndicator, x, y) ) return XUI_DOCK_PANEL_SIDE_NONE;
	fCell = __xuiDockMin(tIndicator.fW, tIndicator.fH);
	fCell = __xuiDockClamp(fCell * 0.25f, 16.0f, 24.0f);
	fGap = 2.0f;
	tCenter = __xuiDockRect(tIndicator.fX + (tIndicator.fW - fCell) * 0.5f, tIndicator.fY + (tIndicator.fH - fCell) * 0.5f, fCell, fCell);
	if ( __xuiDockRectContains(tCenter, x, y) ) return XUI_DOCK_PANEL_SIDE_FILL;
	tPart = __xuiDockRect(tCenter.fX - fCell - fGap, tCenter.fY, fCell, fCell);
	if ( __xuiDockRectContains(tPart, x, y) ) return XUI_DOCK_PANEL_SIDE_LEFT;
	tPart = __xuiDockRect(tCenter.fX + fCell + fGap, tCenter.fY, fCell, fCell);
	if ( __xuiDockRectContains(tPart, x, y) ) return XUI_DOCK_PANEL_SIDE_RIGHT;
	tPart = __xuiDockRect(tCenter.fX, tCenter.fY - fCell - fGap, fCell, fCell);
	if ( __xuiDockRectContains(tPart, x, y) ) return XUI_DOCK_PANEL_SIDE_TOP;
	tPart = __xuiDockRect(tCenter.fX, tCenter.fY + fCell + fGap, fCell, fCell);
	if ( __xuiDockRectContains(tPart, x, y) ) return XUI_DOCK_PANEL_SIDE_BOTTOM;
	return XUI_DOCK_PANEL_SIDE_NONE;
}

static int __xuiDockPaneSplitSideFromPane(const xui_dock_pane_slot_t* pPane, float x, float y)
{
	xui_rect_t tHit;
	float fEdgeX;
	float fEdgeY;
	if ( (pPane == NULL) || !__xuiDockRectContains(pPane->tRect, x, y) ) return XUI_DOCK_PANEL_SIDE_NONE;
	tHit = pPane->tRect;
	if ( pPane->tClientRect.fW > 0.0f && pPane->tClientRect.fH > 0.0f ) {
		tHit = pPane->tClientRect;
		tHit.fY = pPane->tCaptionRect.fY;
		tHit.fH = (pPane->tClientRect.fY + pPane->tClientRect.fH) - tHit.fY;
	}
	fEdgeX = __xuiDockClamp(__xuiDockEdgeSize(tHit.fW), 18.0f, 48.0f);
	fEdgeY = __xuiDockClamp(__xuiDockEdgeSize(tHit.fH), 18.0f, 48.0f);
	if ( __xuiDockRectContains(pPane->tCaptionRect, x, y) || y < tHit.fY + fEdgeY ) return XUI_DOCK_PANEL_SIDE_TOP;
	if ( y >= tHit.fY + tHit.fH - fEdgeY ) return XUI_DOCK_PANEL_SIDE_BOTTOM;
	if ( x < tHit.fX + fEdgeX ) return XUI_DOCK_PANEL_SIDE_LEFT;
	if ( x >= tHit.fX + tHit.fW - fEdgeX ) return XUI_DOCK_PANEL_SIDE_RIGHT;
	return XUI_DOCK_PANEL_SIDE_NONE;
}

static int __xuiDockGlobalSideFromRect(xui_rect_t tRect, float x, float y)
{
	float fEdgeX;
	float fEdgeY;
	if ( !__xuiDockRectContains(tRect, x, y) ) return XUI_DOCK_PANEL_SIDE_NONE;
	fEdgeX = __xuiDockEdgeSize(tRect.fW);
	fEdgeY = __xuiDockEdgeSize(tRect.fH);
	if ( x < tRect.fX + fEdgeX ) return XUI_DOCK_PANEL_SIDE_LEFT;
	if ( x >= tRect.fX + tRect.fW - fEdgeX ) return XUI_DOCK_PANEL_SIDE_RIGHT;
	if ( y < tRect.fY + fEdgeY ) return XUI_DOCK_PANEL_SIDE_TOP;
	if ( y >= tRect.fY + tRect.fH - fEdgeY ) return XUI_DOCK_PANEL_SIDE_BOTTOM;
	return XUI_DOCK_PANEL_SIDE_NONE;
}

static int __xuiDockFindDropTargetEx(xui_widget pWidget, xui_dock_panel_data_t* pData, int iWindow, float x, float y, xui_dock_drop_info_t* pInfo, xui_dock_drop_info_t* pIndicator)
{
	xui_dock_window_slot_t* pWin;
	xui_dock_pane_slot_t* pHitPane;
	xui_rect_t rPanel;
	xui_rect_t rIndicator;
	int side;
	int indicatorSide;
	int i;
	(void)pWidget;
	if ( pInfo != NULL ) __xuiDockDropInfoReset(pInfo);
	if ( pIndicator != NULL ) __xuiDockDropInfoReset(pIndicator);
	if ( (pData == NULL) || (pInfo == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pWin = __xuiDockWindowAt(pData, iWindow);
	if ( (pWin == NULL) || !pWin->bDockable ) return XUI_OK;
	rPanel = xuiWidgetGetContentRect(pWin->pPanelWidget);
	rPanel.fX = 0.0f;
	rPanel.fY = 0.0f;
	if ( !__xuiDockRectContains(rPanel, x, y) ) return XUI_OK;
	pHitPane = NULL;
	for ( i = 0; i < XUI_DOCK_PANEL_PANE_CAPACITY; i++ ) {
		xui_dock_pane_slot_t* pPane = &pData->arrPanes[i];
		if ( !pPane->bUsed || !__xuiDockRectContains(pPane->tRect, x, y) ) continue;
		pHitPane = pPane;
		break;
	}
	if ( pHitPane != NULL ) {
		rIndicator = __xuiDockIndicatorRect(pHitPane->tRect, 88.0f, 88.0f);
		indicatorSide = __xuiDockPaneIndicatorHitSide(rIndicator, x, y);
		if ( pIndicator != NULL ) {
			pIndicator->bValid = 1;
			pIndicator->iWindow = iWindow;
			pIndicator->iRegion = pHitPane->iRegion;
			pIndicator->iPane = pHitPane->iPane;
			pIndicator->iSide = indicatorSide;
			pIndicator->tRect = pHitPane->tRect;
		}
		side = indicatorSide;
		if ( side == XUI_DOCK_PANEL_SIDE_NONE ) side = __xuiDockPaneSplitSideFromPane(pHitPane, x, y);
		if ( side == XUI_DOCK_PANEL_SIDE_NONE ) return XUI_OK;
		pInfo->bValid = 1;
		pInfo->iWindow = iWindow;
		pInfo->iRegion = pHitPane->iRegion;
		pInfo->iPane = pHitPane->iPane;
		pInfo->iSide = side;
		pInfo->tRect = __xuiDockPreviewRectForSide(pHitPane->tRect, side);
		return XUI_OK;
	}
	side = __xuiDockGlobalSideFromRect(rPanel, x, y);
	pInfo->bValid = 1;
	pInfo->iWindow = iWindow;
	pInfo->iPane = -1;
	pInfo->iSide = XUI_DOCK_PANEL_SIDE_FILL;
	if ( side == XUI_DOCK_PANEL_SIDE_LEFT ) {
		pInfo->iRegion = XUI_DOCK_PANEL_REGION_LEFT;
		pInfo->tRect = __xuiDockPreviewRectForSide(rPanel, XUI_DOCK_PANEL_SIDE_LEFT);
		if ( pIndicator != NULL ) *pIndicator = *pInfo;
		return XUI_OK;
	}
	if ( side == XUI_DOCK_PANEL_SIDE_RIGHT ) {
		pInfo->iRegion = XUI_DOCK_PANEL_REGION_RIGHT;
		pInfo->tRect = __xuiDockPreviewRectForSide(rPanel, XUI_DOCK_PANEL_SIDE_RIGHT);
		if ( pIndicator != NULL ) *pIndicator = *pInfo;
		return XUI_OK;
	}
	if ( side == XUI_DOCK_PANEL_SIDE_TOP ) {
		pInfo->iRegion = XUI_DOCK_PANEL_REGION_TOP;
		pInfo->tRect = __xuiDockPreviewRectForSide(rPanel, XUI_DOCK_PANEL_SIDE_TOP);
		if ( pIndicator != NULL ) *pIndicator = *pInfo;
		return XUI_OK;
	}
	if ( side == XUI_DOCK_PANEL_SIDE_BOTTOM ) {
		pInfo->iRegion = XUI_DOCK_PANEL_REGION_BOTTOM;
		pInfo->tRect = __xuiDockPreviewRectForSide(rPanel, XUI_DOCK_PANEL_SIDE_BOTTOM);
		if ( pIndicator != NULL ) *pIndicator = *pInfo;
		return XUI_OK;
	}
	if ( !__xuiDockRectContains(__xuiDockPanelIndicatorRect(rPanel, XUI_DOCK_PANEL_REGION_DOCUMENT), x, y) ) {
		__xuiDockDropInfoReset(pInfo);
		return XUI_OK;
	}
	pInfo->iRegion = XUI_DOCK_PANEL_REGION_DOCUMENT;
	pInfo->tRect = __xuiDockPreviewRectForSide(pData->arrRegions[XUI_DOCK_PANEL_REGION_DOCUMENT].tRect, XUI_DOCK_PANEL_SIDE_FILL);
	if ( pIndicator != NULL ) *pIndicator = *pInfo;
	return XUI_OK;
}

static int __xuiDockFindDropTarget(xui_widget pWidget, xui_dock_panel_data_t* pData, int iWindow, float x, float y, xui_dock_drop_info_t* pInfo)
{
	return __xuiDockFindDropTargetEx(pWidget, pData, iWindow, x, y, pInfo, NULL);
}

static int __xuiDockCommitDrop(xui_widget pWidget, xui_dock_panel_data_t* pData, const xui_dock_drop_info_t* pInfo)
{
	int pane;
	if ( !pInfo->bValid || pInfo->iWindow < 0 ) return XUI_OK;
	pane = -1;
	if ( pInfo->iPane >= 0 ) {
		return __xuiDockDockWindowToPaneSide(pWidget, pData, pInfo->iWindow, pInfo->iPane, pInfo->iSide, 0.25f, &pane);
	}
	if ( __xuiDockRegionValid(pInfo->iRegion) ) {
		return __xuiDockDockWindowToRegion(pWidget, pData, pInfo->iWindow, pInfo->iRegion, XUI_DOCK_PANEL_SIDE_FILL, 0.25f, &pane);
	}
	return XUI_OK;
}

static int __xuiDockCommitDropPreview(xui_widget pWidget, xui_dock_panel_data_t* pData)
{
	xui_dock_drop_info_t info = pData->tDragPreview;
	(void)__xuiDockSetDragPreview(pWidget, pData, NULL);
	return __xuiDockCommitDrop(pWidget, pData, &info);
}

typedef struct xui_dock_state_window_t {
	int bInState;
	int bInTree;
	int bInFloating;
	int iState;
	int iLastRegion;
	int iAutoHideRegion;
	int iLastSide;
	int iLastTabIndex;
	int bClosable;
	int bDockable;
	int bMovable;
	int bResizable;
	uint32_t iResizeEdges;
	float fMinWidth;
	float fMinHeight;
	xui_rect_t tFloatRect;
	xui_rect_t tLastDockRect;
} xui_dock_state_window_t;

static const char* __xuiDockStateRegionName(int iRegion)
{
	switch ( iRegion ) {
	case XUI_DOCK_PANEL_REGION_DOCUMENT: return "document";
	case XUI_DOCK_PANEL_REGION_LEFT: return "left";
	case XUI_DOCK_PANEL_REGION_RIGHT: return "right";
	case XUI_DOCK_PANEL_REGION_TOP: return "top";
	case XUI_DOCK_PANEL_REGION_BOTTOM: return "bottom";
	default: return "unknown";
	}
}

static const char* __xuiDockStateSideName(int iSide)
{
	switch ( iSide ) {
	case XUI_DOCK_PANEL_SIDE_NONE: return "none";
	case XUI_DOCK_PANEL_SIDE_LEFT: return "left";
	case XUI_DOCK_PANEL_SIDE_RIGHT: return "right";
	case XUI_DOCK_PANEL_SIDE_TOP: return "top";
	case XUI_DOCK_PANEL_SIDE_BOTTOM: return "bottom";
	case XUI_DOCK_PANEL_SIDE_FILL: return "fill";
	default: return "unknown";
	}
}

static const char* __xuiDockStateWindowStateName(int iState)
{
	switch ( iState ) {
	case XUI_DOCK_PANEL_WINDOW_DOCKED: return "docked";
	case XUI_DOCK_PANEL_WINDOW_FLOATING: return "floating";
	case XUI_DOCK_PANEL_WINDOW_AUTO_HIDE: return "autoHide";
	case XUI_DOCK_PANEL_WINDOW_HIDDEN:
	default:
		return "hidden";
	}
}

static const char* __xuiDockStateAxisName(int iOrientation)
{
	return (iOrientation == XUI_DOCK_ORIENTATION_HORIZONTAL) ? "horizontal" : "vertical";
}

static int __xuiDockStateSetText(xvalue* pTable, const char* sKey, const char* sValue)
{
	if ( (pTable == NULL) || (sKey == NULL) || (sValue == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiXrtValueObjectSetText(pTable, sKey, 0, (ptr)(void*)sValue, 0, FALSE) ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiDockStateSetObject(xvalue* pTable, const char* sKey, xvalue* pChild)
{
	if ( (pTable == NULL) || (sKey == NULL) || (pChild == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !xuiXrtValueObjectSetTake(pTable, sKey, 0, pChild, TRUE) ) {
		xrtValueRelease(pChild);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	return XUI_OK;
}

static xvalue* __xuiDockStateCreateRect(xui_rect_t r)
{
	xvalue* pRect = xrtValueArray();
	if ( pRect == NULL ) return NULL;
	if ( !xuiXrtValueArrayAppendFloat(pRect, r.fX) ||
	     !xuiXrtValueArrayAppendFloat(pRect, r.fY) ||
	     !xuiXrtValueArrayAppendFloat(pRect, r.fW) ||
	     !xuiXrtValueArrayAppendFloat(pRect, r.fH) ) {
		xrtValueRelease(pRect);
		return NULL;
	}
	return pRect;
}

static int __xuiDockStateSetRect(xvalue* pTable, const char* sKey, xui_rect_t r)
{
	xvalue* pRect = __xuiDockStateCreateRect(r);
	if ( pRect == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	return __xuiDockStateSetObject(pTable, sKey, pRect);
}

static xvalue* __xuiDockStateCreateNode(xui_dock_panel_data_t* pData, int iNode)
{
	xui_dock_node_slot_t* pNode;
	xui_dock_pane_slot_t* pPane;
	xvalue* pState;
	xvalue* pChild;
	xvalue* pTabs;
	int i;
	if ( iNode < 0 ) return xrtValueNull();
	pNode = __xuiDockNodeAt(pData, iNode);
	if ( pNode == NULL ) return xrtValueNull();
	pState = xrtValueObject();
	if ( pState == NULL ) return NULL;
	if ( pNode->iType == XUI_DOCK_NODE_SPLIT ) {
		if ( (__xuiDockStateSetText(pState, "type", "split") != XUI_OK) ||
		     (__xuiDockStateSetText(pState, "axis", __xuiDockStateAxisName(pNode->iOrientation)) != XUI_OK) ||
		     !xuiXrtValueObjectSetFloat(pState, "ratio", 0, pNode->fRatio) ) {
			xrtValueRelease(pState);
			return NULL;
		}
		pChild = __xuiDockStateCreateNode(pData, pNode->iFirst);
		if ( (pChild == NULL) || (__xuiDockStateSetObject(pState, "first", pChild) != XUI_OK) ) {
			xrtValueRelease(pState);
			return NULL;
		}
		pChild = __xuiDockStateCreateNode(pData, pNode->iSecond);
		if ( (pChild == NULL) || (__xuiDockStateSetObject(pState, "second", pChild) != XUI_OK) ) {
			xrtValueRelease(pState);
			return NULL;
		}
		return pState;
	}
	if ( pNode->iType != XUI_DOCK_NODE_PANE ) {
		xrtValueRelease(pState);
		return xrtValueNull();
	}
	if ( __xuiDockStateSetText(pState, "type", "pane") != XUI_OK ) {
		xrtValueRelease(pState);
		return NULL;
	}
	pPane = __xuiDockPaneAt(pData, pNode->iPane);
	if ( (pPane != NULL) && !xuiXrtValueObjectSetInt(pState, "active", 0, pPane->iActiveIndex) ) {
		xrtValueRelease(pState);
		return NULL;
	}
	pTabs = xrtValueArray();
	if ( pTabs == NULL ) {
		xrtValueRelease(pState);
		return NULL;
	}
	if ( pPane != NULL ) {
		for ( i = 0; i < pPane->iWindowCount; i++ ) {
			if ( !xuiXrtValueArrayAppendInt(pTabs, pPane->arrWindows[i]) ) {
				xrtValueRelease(pTabs);
				xrtValueRelease(pState);
				return NULL;
			}
		}
	}
	if ( __xuiDockStateSetObject(pState, "tabs", pTabs) != XUI_OK ) {
		xrtValueRelease(pState);
		return NULL;
	}
	return pState;
}

static int __xuiDockStateAppendRegion(xui_dock_panel_data_t* pData, xvalue* pRegions, int iRegion)
{
	xui_dock_region_slot_t* pRegion;
	xvalue* pItem;
	xvalue* pRoot;
	int ret;
	if ( (pData == NULL) || (pRegions == NULL) || !__xuiDockRegionValid(iRegion) ) return XUI_ERROR_INVALID_ARGUMENT;
	pRegion = &pData->arrRegions[iRegion];
	pItem = xrtValueObject();
	if ( pItem == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	ret = __xuiDockStateSetText(pItem, "kind", __xuiDockStateRegionName(iRegion));
	if ( ret == XUI_OK && !xuiXrtValueObjectSetFloat(pItem, "value", 0, pRegion->fValue) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK ) ret = __xuiDockStateSetText(pItem, "sizeMode", (pRegion->iSizeMode == XUI_DOCK_PANEL_SIZE_PIXEL) ? "pixel" : "portion");
	if ( ret == XUI_OK && !xuiXrtValueObjectSetFloat(pItem, (pRegion->iSizeMode == XUI_DOCK_PANEL_SIZE_PIXEL) ? "pixelSize" : "portion", 0, pRegion->fValue) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK && !xuiXrtValueObjectSetBool(pItem, "visible", 0, pRegion->bVisible ? TRUE : FALSE) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK ) {
		pRoot = __xuiDockStateCreateNode(pData, pRegion->iRootNode);
		if ( pRoot == NULL ) {
			ret = XUI_ERROR_OUT_OF_MEMORY;
		} else {
			ret = __xuiDockStateSetObject(pItem, "root", pRoot);
		}
	}
	if ( ret == XUI_OK && !xuiXrtValueArrayAppendTake(pRegions, pItem, TRUE) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret != XUI_OK ) xrtValueRelease(pItem);
	return ret;
}

static int __xuiDockStateAppendWindow(xvalue* pWindows, const xui_dock_window_slot_t* pWin)
{
	xvalue* pItem;
	int ret;
	if ( (pWindows == NULL) || (pWin == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pItem = xrtValueObject();
	if ( pItem == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	ret = XUI_OK;
	if ( !xuiXrtValueObjectSetInt(pItem, "id", 0, pWin->iWindow) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK ) ret = __xuiDockStateSetText(pItem, "title", pWin->sTitle);
	if ( ret == XUI_OK ) ret = __xuiDockStateSetText(pItem, "state", __xuiDockStateWindowStateName(pWin->iState));
	if ( ret == XUI_OK ) ret = __xuiDockStateSetText(pItem, "lastRegion", __xuiDockStateRegionName(pWin->iLastRegion));
	if ( ret == XUI_OK ) ret = __xuiDockStateSetText(pItem, "autoHideRegion", __xuiDockStateRegionName(__xuiDockWindowAutoHideRegion(pWin)));
	if ( ret == XUI_OK ) ret = __xuiDockStateSetText(pItem, "lastSide", __xuiDockStateSideName(pWin->iLastSide));
	if ( ret == XUI_OK && !xuiXrtValueObjectSetInt(pItem, "lastTabIndex", 0, pWin->iLastTabIndex) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK && !xuiXrtValueObjectSetBool(pItem, "closable", 0, pWin->bClosable ? TRUE : FALSE) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK && !xuiXrtValueObjectSetBool(pItem, "dockable", 0, pWin->bDockable ? TRUE : FALSE) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK && !xuiXrtValueObjectSetBool(pItem, "movable", 0, pWin->bMovable ? TRUE : FALSE) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK && !xuiXrtValueObjectSetBool(pItem, "resizable", 0, pWin->bResizable ? TRUE : FALSE) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK && !xuiXrtValueObjectSetInt(pItem, "resizeEdges", 0, (int)pWin->iResizeEdges) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK && !xuiXrtValueObjectSetFloat(pItem, "minWidth", 0, pWin->fMinWidth) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK && !xuiXrtValueObjectSetFloat(pItem, "minHeight", 0, pWin->fMinHeight) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK ) ret = __xuiDockStateSetRect(pItem, "floatRect", pWin->tFloatRect);
	if ( ret == XUI_OK ) ret = __xuiDockStateSetRect(pItem, "lastDockRect", pWin->tLastDockRect);
	if ( ret == XUI_OK && !xuiXrtValueArrayAppendTake(pWindows, pItem, TRUE) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret != XUI_OK ) xrtValueRelease(pItem);
	return ret;
}

static int __xuiDockStateAppendFloating(xvalue* pFloating, const xui_dock_window_slot_t* pWin, int iZ)
{
	xvalue* pItem;
	int ret;
	if ( (pFloating == NULL) || (pWin == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pItem = xrtValueObject();
	if ( pItem == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	ret = XUI_OK;
	if ( !xuiXrtValueObjectSetInt(pItem, "id", 0, pWin->iWindow) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK && !xuiXrtValueObjectSetInt(pItem, "z", 0, iZ) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret == XUI_OK ) ret = __xuiDockStateSetRect(pItem, "rect", pWin->tFloatRect);
	if ( ret == XUI_OK && !xuiXrtValueArrayAppendTake(pFloating, pItem, TRUE) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	if ( ret != XUI_OK ) xrtValueRelease(pItem);
	return ret;
}

static xvalue* __xuiDockStateGet(xvalue* pTable, const char* sKey)
{
	if ( (pTable == NULL) || (xuiXrtValueType(pTable) != XVALUE_OBJECT) || (sKey == NULL) ) return NULL;
	return xuiXrtValueObjectGet(pTable, sKey, 0);
}

static const char* __xuiDockStateGetText(xvalue* pValue)
{
	return (pValue != NULL && xuiXrtValueType(pValue) == XVALUE_STRING) ? (const char*)xuiXrtValueGetText(pValue) : NULL;
}

static int __xuiDockStateValueToFloat(xvalue* pValue, float* pOut)
{
	double fValue;
	if ( pOut == NULL || pValue == NULL ) return 0;
	if ( xuiXrtValueType(pValue) == XVALUE_INT ) {
		fValue = (double)xuiXrtValueGetInt(pValue);
	} else if ( xuiXrtValueType(pValue) == XVALUE_FLOAT ) {
		fValue = xuiXrtValueGetFloat(pValue);
	} else {
		return 0;
	}
	if ( !isfinite(fValue) || fValue < -(double)XUI_LAYOUT_UNBOUNDED ||
	     fValue > (double)XUI_LAYOUT_UNBOUNDED ) return 0;
	*pOut = (float)fValue;
	return 1;
}

static int __xuiDockStateValueToInt(xvalue* pValue, int* pOut)
{
	double fValue;
	if ( pOut == NULL || pValue == NULL ) return 0;
	if ( xuiXrtValueType(pValue) == XVALUE_INT ) {
		int64 iValue = xuiXrtValueGetInt(pValue);
		if ( iValue < INT_MIN || iValue > INT_MAX ) return 0;
		*pOut = (int)iValue;
		return 1;
	}
	if ( xuiXrtValueType(pValue) != XVALUE_FLOAT ) return 0;
	fValue = xuiXrtValueGetFloat(pValue);
	if ( !isfinite(fValue) || fValue < (double)INT_MIN || fValue > (double)INT_MAX ||
	     floor(fValue) != fValue ) return 0;
	*pOut = (int)fValue;
	return 1;
}

static int __xuiDockStateValueToBool(xvalue* pValue, int* pOut)
{
	if ( pOut == NULL || pValue == NULL ) return 0;
	if ( xuiXrtValueType(pValue) == XVALUE_BOOL ) {
		*pOut = xuiXrtValueGetBool(pValue) ? 1 : 0;
		return 1;
	}
	if ( xuiXrtValueType(pValue) == XVALUE_INT ) {
		*pOut = (xuiXrtValueGetInt(pValue) != 0) ? 1 : 0;
		return 1;
	}
	return 0;
}

static int __xuiDockStateReadRect(xvalue* pValue, xui_rect_t* pRect)
{
	float fX;
	float fY;
	float fW;
	float fH;

	if ( (pRect == NULL) || (pValue == NULL) || (xuiXrtValueType(pValue) != XVALUE_ARRAY) || (xrtValueCount(pValue) != 4u) ) return 0;
	if ( !__xuiDockStateValueToFloat(xuiXrtValueArrayGet(pValue, 0), &fX) ||
	     !__xuiDockStateValueToFloat(xuiXrtValueArrayGet(pValue, 1), &fY) ||
	     !__xuiDockStateValueToFloat(xuiXrtValueArrayGet(pValue, 2), &fW) ||
	     !__xuiDockStateValueToFloat(xuiXrtValueArrayGet(pValue, 3), &fH) ||
	     !__xuiDockRectValid(__xuiDockRect(fX, fY, fW, fH)) ) return 0;
	*pRect = xuiInternalRectFromFloatNearest(fX, fY, fW, fH);
	return 1;
}

static int __xuiDockStateRegionValue(const char* sText, int* pRegion)
{
	if ( (sText == NULL) || (pRegion == NULL) ) return 0;
	if ( strcmp(sText, "document") == 0 || strcmp(sText, "doc") == 0 || strcmp(sText, "center") == 0 || strcmp(sText, "fill") == 0 ) { *pRegion = XUI_DOCK_PANEL_REGION_DOCUMENT; return 1; }
	if ( strcmp(sText, "left") == 0 ) { *pRegion = XUI_DOCK_PANEL_REGION_LEFT; return 1; }
	if ( strcmp(sText, "right") == 0 ) { *pRegion = XUI_DOCK_PANEL_REGION_RIGHT; return 1; }
	if ( strcmp(sText, "top") == 0 ) { *pRegion = XUI_DOCK_PANEL_REGION_TOP; return 1; }
	if ( strcmp(sText, "bottom") == 0 ) { *pRegion = XUI_DOCK_PANEL_REGION_BOTTOM; return 1; }
	return 0;
}

static int __xuiDockStateSideValue(const char* sText, int* pSide)
{
	if ( (sText == NULL) || (pSide == NULL) ) return 0;
	if ( strcmp(sText, "none") == 0 ) { *pSide = XUI_DOCK_PANEL_SIDE_NONE; return 1; }
	if ( strcmp(sText, "left") == 0 ) { *pSide = XUI_DOCK_PANEL_SIDE_LEFT; return 1; }
	if ( strcmp(sText, "right") == 0 ) { *pSide = XUI_DOCK_PANEL_SIDE_RIGHT; return 1; }
	if ( strcmp(sText, "top") == 0 ) { *pSide = XUI_DOCK_PANEL_SIDE_TOP; return 1; }
	if ( strcmp(sText, "bottom") == 0 ) { *pSide = XUI_DOCK_PANEL_SIDE_BOTTOM; return 1; }
	if ( strcmp(sText, "fill") == 0 || strcmp(sText, "center") == 0 || strcmp(sText, "tab") == 0 ) { *pSide = XUI_DOCK_PANEL_SIDE_FILL; return 1; }
	return 0;
}

static int __xuiDockStateWindowStateValue(const char* sText, int* pState)
{
	if ( (sText == NULL) || (pState == NULL) ) return 0;
	if ( strcmp(sText, "docked") == 0 || strcmp(sText, "dock") == 0 ) { *pState = XUI_DOCK_PANEL_WINDOW_DOCKED; return 1; }
	if ( strcmp(sText, "floating") == 0 || strcmp(sText, "float") == 0 ) { *pState = XUI_DOCK_PANEL_WINDOW_FLOATING; return 1; }
	if ( strcmp(sText, "autoHide") == 0 || strcmp(sText, "auto-hide") == 0 || strcmp(sText, "autohide") == 0 ) { *pState = XUI_DOCK_PANEL_WINDOW_AUTO_HIDE; return 1; }
	if ( strcmp(sText, "hidden") == 0 || strcmp(sText, "hide") == 0 ) { *pState = XUI_DOCK_PANEL_WINDOW_HIDDEN; return 1; }
	return 0;
}

static int __xuiDockStateAxisValue(const char* sText, int* pOrientation)
{
	if ( (sText == NULL) || (pOrientation == NULL) ) return 0;
	if ( strcmp(sText, "horizontal") == 0 ) { *pOrientation = XUI_DOCK_ORIENTATION_HORIZONTAL; return 1; }
	if ( strcmp(sText, "vertical") == 0 ) { *pOrientation = XUI_DOCK_ORIENTATION_VERTICAL; return 1; }
	return 0;
}

static int __xuiDockStateFindWindow(xui_dock_panel_data_t* pData, xvalue* pValue, int* pWindow)
{
	const char* sText;
	int id;
	int i;
	if ( (pData == NULL) || (pValue == NULL) || (pWindow == NULL) ) return 0;
	if ( __xuiDockStateValueToInt(pValue, &id) ) {
		if ( __xuiDockWindowAt(pData, id) == NULL ) return 0;
		*pWindow = id;
		return 1;
	}
	sText = __xuiDockStateGetText(pValue);
	if ( sText == NULL ) return 0;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		if ( pData->arrWindows[i].bUsed && strcmp(pData->arrWindows[i].sTitle, sText) == 0 ) {
			*pWindow = i;
			return 1;
		}
	}
	return 0;
}

static int __xuiDockLoadPrepareWindows(xui_dock_panel_data_t* pData, xvalue* pState, xui_dock_state_window_t* arrInfo)
{
	xvalue* pWindows;
	uint32_t i;
	int w;
	if ( (pData == NULL) || (pState == NULL) || (arrInfo == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( w = 0; w < XUI_DOCK_PANEL_WINDOW_CAPACITY; w++ ) {
		arrInfo[w].iState = XUI_DOCK_PANEL_WINDOW_HIDDEN;
		arrInfo[w].iLastRegion = pData->arrWindows[w].bUsed ? pData->arrWindows[w].iLastRegion : XUI_DOCK_PANEL_REGION_DOCUMENT;
		arrInfo[w].iAutoHideRegion = pData->arrWindows[w].bUsed ? pData->arrWindows[w].iAutoHideRegion : XUI_DOCK_PANEL_REGION_LEFT;
		arrInfo[w].iLastSide = pData->arrWindows[w].bUsed ? pData->arrWindows[w].iLastSide : XUI_DOCK_PANEL_SIDE_FILL;
		arrInfo[w].iLastTabIndex = pData->arrWindows[w].bUsed ? pData->arrWindows[w].iLastTabIndex : -1;
		arrInfo[w].bClosable = pData->arrWindows[w].bUsed ? pData->arrWindows[w].bClosable : 1;
		arrInfo[w].bDockable = pData->arrWindows[w].bUsed ? pData->arrWindows[w].bDockable : 1;
		arrInfo[w].bMovable = pData->arrWindows[w].bUsed ? pData->arrWindows[w].bMovable : 1;
		arrInfo[w].bResizable = pData->arrWindows[w].bUsed ? pData->arrWindows[w].bResizable : 1;
		arrInfo[w].iResizeEdges = pData->arrWindows[w].bUsed ? pData->arrWindows[w].iResizeEdges : XUI_WINDOW_EDGE_ALL;
		arrInfo[w].fMinWidth = pData->arrWindows[w].bUsed ? pData->arrWindows[w].fMinWidth : 160.0f;
		arrInfo[w].fMinHeight = pData->arrWindows[w].bUsed ? pData->arrWindows[w].fMinHeight : 120.0f;
		arrInfo[w].tFloatRect = pData->arrWindows[w].bUsed ? pData->arrWindows[w].tFloatRect : __xuiDockRect(80.0f, 70.0f, 300.0f, 220.0f);
		arrInfo[w].tLastDockRect = pData->arrWindows[w].bUsed ? pData->arrWindows[w].tLastDockRect : __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	}
	pWindows = __xuiDockStateGet(pState, "windows");
	if ( (pWindows == NULL) || (xuiXrtValueType(pWindows) != XVALUE_ARRAY) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0u; i < xrtValueCount(pWindows); i++ ) {
		xvalue* pItem = xuiXrtValueArrayGet(pWindows, i);
		xvalue* pValue;
		const char* sText;
		if ( (pItem == NULL) || (xuiXrtValueType(pItem) != XVALUE_OBJECT) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( !__xuiDockStateFindWindow(pData, __xuiDockStateGet(pItem, "id"), &w) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( arrInfo[w].bInState ) return XUI_ERROR_INVALID_ARGUMENT;
		arrInfo[w].bInState = 1;
		pValue = __xuiDockStateGet(pItem, "state");
		sText = __xuiDockStateGetText(pValue);
		if ( sText != NULL && !__xuiDockStateWindowStateValue(sText, &arrInfo[w].iState) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "lastRegion");
		sText = __xuiDockStateGetText(pValue);
		if ( sText != NULL && !__xuiDockStateRegionValue(sText, &arrInfo[w].iLastRegion) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "autoHideRegion");
		sText = __xuiDockStateGetText(pValue);
		if ( sText != NULL && !__xuiDockStateRegionValue(sText, &arrInfo[w].iAutoHideRegion) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "lastSide");
		sText = __xuiDockStateGetText(pValue);
		if ( sText != NULL && !__xuiDockStateSideValue(sText, &arrInfo[w].iLastSide) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "lastTabIndex");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && !__xuiDockStateValueToInt(pValue, &arrInfo[w].iLastTabIndex) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "closable");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && !__xuiDockStateValueToBool(pValue, &arrInfo[w].bClosable) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "dockable");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && !__xuiDockStateValueToBool(pValue, &arrInfo[w].bDockable) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "movable");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && !__xuiDockStateValueToBool(pValue, &arrInfo[w].bMovable) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "resizable");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && !__xuiDockStateValueToBool(pValue, &arrInfo[w].bResizable) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "resizeEdges");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL ) {
			int edges;
			if ( !__xuiDockStateValueToInt(pValue, &edges) || edges < 0 || ((uint32_t)edges & ~XUI_WINDOW_EDGE_ALL) != 0u ) return XUI_ERROR_INVALID_ARGUMENT;
			arrInfo[w].iResizeEdges = (uint32_t)edges;
		}
		pValue = __xuiDockStateGet(pItem, "minWidth");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && (!__xuiDockStateValueToFloat(pValue, &arrInfo[w].fMinWidth) || !__xuiDockDimensionValid(arrInfo[w].fMinWidth)) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "minHeight");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && (!__xuiDockStateValueToFloat(pValue, &arrInfo[w].fMinHeight) || !__xuiDockDimensionValid(arrInfo[w].fMinHeight)) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "floatRect");
		if ( pValue == NULL ) pValue = __xuiDockStateGet(pItem, "lastFloatRect");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && !__xuiDockStateReadRect(pValue, &arrInfo[w].tFloatRect) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pItem, "lastDockRect");
		if ( pValue == NULL ) pValue = __xuiDockStateGet(pItem, "dockRect");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && !__xuiDockStateReadRect(pValue, &arrInfo[w].tLastDockRect) ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	return XUI_OK;
}

static int __xuiDockLoadValidateNode(xui_dock_panel_data_t* pData, xvalue* pNodeState, xui_dock_state_window_t* arrInfo, int* pNodeCount, int* pPaneCount)
{
	const char* sType;
	xvalue* pValue;
	xvalue* pTabs;
	uint32_t iTabCount;
	uint32_t i;
	int iActive;
	int bHasActive;
	int w;
	(void)pData;
	if ( (pNodeState == NULL) || (xuiXrtValueType(pNodeState) == XVALUE_NULL) ) return XUI_OK;
	if ( xuiXrtValueType(pNodeState) != XVALUE_OBJECT ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (pNodeCount == NULL) || (pPaneCount == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	(*pNodeCount)++;
	if ( *pNodeCount > XUI_DOCK_PANEL_NODE_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
	sType = __xuiDockStateGetText(__xuiDockStateGet(pNodeState, "type"));
	if ( sType == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( strcmp(sType, "split") == 0 ) {
		int orientation = XUI_DOCK_ORIENTATION_VERTICAL;
		int ret;
		xvalue* pFirst;
		xvalue* pSecond;
		pValue = __xuiDockStateGet(pNodeState, "axis");
		if ( __xuiDockStateGetText(pValue) != NULL && !__xuiDockStateAxisValue(__xuiDockStateGetText(pValue), &orientation) ) return XUI_ERROR_INVALID_ARGUMENT;
		pValue = __xuiDockStateGet(pNodeState, "ratio");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL ) {
			float ratio;
			if ( !__xuiDockStateValueToFloat(pValue, &ratio) || ratio < 0.0f || ratio > 1.0f ) return XUI_ERROR_INVALID_ARGUMENT;
		}
		pFirst = __xuiDockStateGet(pNodeState, "first");
		pSecond = __xuiDockStateGet(pNodeState, "second");
		if ( (pFirst == NULL) || (xuiXrtValueType(pFirst) == XVALUE_NULL) || (pSecond == NULL) || (xuiXrtValueType(pSecond) == XVALUE_NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
		ret = __xuiDockLoadValidateNode(pData, pFirst, arrInfo, pNodeCount, pPaneCount);
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockLoadValidateNode(pData, pSecond, arrInfo, pNodeCount, pPaneCount);
		if ( ret != XUI_OK ) return ret;
		return XUI_OK;
	}
	if ( strcmp(sType, "pane") != 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	(*pPaneCount)++;
	if ( *pPaneCount > XUI_DOCK_PANEL_PANE_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
	iActive = -1;
	bHasActive = 0;
	pValue = __xuiDockStateGet(pNodeState, "active");
	if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL ) {
		if ( !__xuiDockStateValueToInt(pValue, &iActive) ) return XUI_ERROR_INVALID_ARGUMENT;
		bHasActive = 1;
	}
	pTabs = __xuiDockStateGet(pNodeState, "tabs");
	if ( (pTabs == NULL) || (xuiXrtValueType(pTabs) != XVALUE_ARRAY) ) return XUI_ERROR_INVALID_ARGUMENT;
	iTabCount = xrtValueCount(pTabs);
	if ( iTabCount == 0u || iTabCount > XUI_DOCK_PANEL_PANE_WINDOW_CAPACITY ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( bHasActive && (iActive < 0 || (uint32_t)iActive >= iTabCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0u; i < iTabCount; i++ ) {
		if ( !__xuiDockStateFindWindow(pData, xuiXrtValueArrayGet(pTabs, i), &w) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( !arrInfo[w].bInState || arrInfo[w].iState != XUI_DOCK_PANEL_WINDOW_DOCKED || arrInfo[w].bInTree || arrInfo[w].bInFloating ) return XUI_ERROR_INVALID_ARGUMENT;
		arrInfo[w].bInTree = 1;
	}
	return XUI_OK;
}

static int __xuiDockLoadValidateRegions(xui_dock_panel_data_t* pData, xvalue* pState, xui_dock_state_window_t* arrInfo, int* pRegionSeen)
{
	xvalue* pRegions;
	uint32_t i;
	int nodeCount;
	int paneCount;
	if ( (pData == NULL) || (pState == NULL) || (arrInfo == NULL) || (pRegionSeen == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pRegions = __xuiDockStateGet(pState, "regions");
	if ( (pRegions == NULL) || (xuiXrtValueType(pRegions) != XVALUE_ARRAY) || (xrtValueCount(pRegions) != XUI_DOCK_PANEL_REGION_COUNT) ) return XUI_ERROR_INVALID_ARGUMENT;
	nodeCount = 0;
	paneCount = 0;
	for ( i = 0u; i < xrtValueCount(pRegions); i++ ) {
		xvalue* pItem = xuiXrtValueArrayGet(pRegions, i);
		const char* sKind;
		int region = (int)i;
		if ( (pItem == NULL) || (xuiXrtValueType(pItem) != XVALUE_OBJECT) ) return XUI_ERROR_INVALID_ARGUMENT;
		sKind = __xuiDockStateGetText(__xuiDockStateGet(pItem, "kind"));
		if ( sKind != NULL && !__xuiDockStateRegionValue(sKind, &region) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( !__xuiDockRegionValid(region) || pRegionSeen[region] ) return XUI_ERROR_INVALID_ARGUMENT;
		{
			xvalue* pValue;
			const char* sText;
			float fValue;
			int bValue;
			sText = __xuiDockStateGetText(__xuiDockStateGet(pItem, "sizeMode"));
			if ( sText != NULL && strcmp(sText, "pixel") != 0 && strcmp(sText, "portion") != 0 ) return XUI_ERROR_INVALID_ARGUMENT;
			pValue = __xuiDockStateGet(pItem, "value");
			if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && (!__xuiDockStateValueToFloat(pValue, &fValue) || !__xuiDockDimensionValid(fValue)) ) return XUI_ERROR_INVALID_ARGUMENT;
			pValue = __xuiDockStateGet(pItem, "pixelSize");
			if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && (!__xuiDockStateValueToFloat(pValue, &fValue) || !__xuiDockDimensionValid(fValue)) ) return XUI_ERROR_INVALID_ARGUMENT;
			pValue = __xuiDockStateGet(pItem, "portion");
			if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && (!__xuiDockStateValueToFloat(pValue, &fValue) || !__xuiDockDimensionValid(fValue)) ) return XUI_ERROR_INVALID_ARGUMENT;
			pValue = __xuiDockStateGet(pItem, "visible");
			if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL && !__xuiDockStateValueToBool(pValue, &bValue) ) return XUI_ERROR_INVALID_ARGUMENT;
		}
		pRegionSeen[region] = 1;
		{
			int ret = __xuiDockLoadValidateNode(pData, __xuiDockStateGet(pItem, "root"), arrInfo, &nodeCount, &paneCount);
			if ( ret != XUI_OK ) return ret;
		}
	}
	for ( i = 0u; i < XUI_DOCK_PANEL_REGION_COUNT; i++ ) {
		if ( !pRegionSeen[i] ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	return XUI_OK;
}

static int __xuiDockLoadValidateFloating(xui_dock_panel_data_t* pData, xvalue* pState, xui_dock_state_window_t* arrInfo)
{
	xvalue* pFloating;
	uint32_t i;
	int w;
	if ( (pData == NULL) || (pState == NULL) || (arrInfo == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pFloating = __xuiDockStateGet(pState, "floating");
	if ( (pFloating == NULL) || (xuiXrtValueType(pFloating) != XVALUE_ARRAY) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0u; i < xrtValueCount(pFloating); i++ ) {
		xvalue* pItem = xuiXrtValueArrayGet(pFloating, i);
		xvalue* pRect;
		if ( (pItem == NULL) || (xuiXrtValueType(pItem) != XVALUE_OBJECT) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( !__xuiDockStateFindWindow(pData, __xuiDockStateGet(pItem, "id"), &w) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( !arrInfo[w].bInState || arrInfo[w].iState != XUI_DOCK_PANEL_WINDOW_FLOATING || arrInfo[w].bInTree || arrInfo[w].bInFloating ) return XUI_ERROR_INVALID_ARGUMENT;
		pRect = __xuiDockStateGet(pItem, "rect");
		if ( pRect != NULL && xuiXrtValueType(pRect) != XVALUE_NULL && !__xuiDockStateReadRect(pRect, &arrInfo[w].tFloatRect) ) return XUI_ERROR_INVALID_ARGUMENT;
		arrInfo[w].bInFloating = 1;
	}
	for ( w = 0; w < XUI_DOCK_PANEL_WINDOW_CAPACITY; w++ ) {
		if ( !arrInfo[w].bInState ) continue;
		if ( !arrInfo[w].bInTree && !arrInfo[w].bInFloating &&
		     arrInfo[w].iState != XUI_DOCK_PANEL_WINDOW_HIDDEN &&
		     arrInfo[w].iState != XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
			return XUI_ERROR_INVALID_ARGUMENT;
		}
	}
	return XUI_OK;
}

static void __xuiDockLoadClearLayout(xui_widget pWidget, xui_dock_panel_data_t* pData)
{
	int i;
	(void)xuiMenuClose(pData->pOptionMenu);
	(void)xuiMenuClose(pData->pOverflowMenu);
	(void)__xuiDockCancelPointerInteraction(pWidget, pData);
	for ( i = 0; i < XUI_DOCK_PANEL_REGION_COUNT; i++ ) pData->arrRegions[i].iRootNode = -1;
	for ( i = 0; i < XUI_DOCK_PANEL_PANE_CAPACITY; i++ ) memset(&pData->arrPanes[i], 0, sizeof(pData->arrPanes[i]));
	for ( i = 0; i < XUI_DOCK_PANEL_NODE_CAPACITY; i++ ) {
		if ( pData->arrNodes[i].bUsed ) __xuiDockDestroyLayoutNode(pData, &pData->arrNodes[i]);
		memset(&pData->arrNodes[i], 0, sizeof(pData->arrNodes[i]));
	}
	pData->iPaneCount = 0;
	pData->iNodeCount = 0;
	pData->iDragType = XUI_DOCK_DRAG_NONE;
	pData->iDragNode = -1;
	pData->iDragRegion = -1;
	pData->iDragPane = -1;
	pData->iDragWindow = -1;
	pData->iDragSourceIndex = -1;
	pData->iDragInsertIndex = -1;
	pData->iDragSide = 0;
	pData->bDragFloating = 0;
	pData->iHoverRegion = -1;
	pData->iMenuPane = -1;
	pData->iAutoHideExpandWindow = -1;
	pData->iAutoHideReturnWindow = -1;
	pData->bAutoHidePointerFocus = 0;
	__xuiDockWatchAutoHideReturnFocus(pData, NULL);
	__xuiDockFloatOrderClear(pData);
	(void)__xuiDockSetDragPreview(pWidget, pData, NULL);
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		if ( !pData->arrWindows[i].bUsed ) continue;
		pData->arrWindows[i].iPane = -1;
		pData->arrWindows[i].tTabRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
		pData->arrWindows[i].tTabCloseRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
		pData->arrWindows[i].tAutoHideRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	}
}

static int __xuiDockLoadBuildNode(xui_widget pWidget, xui_dock_panel_data_t* pData, xvalue* pNodeState, int iRegion, xui_dock_state_window_t* arrInfo, int* pNode)
{
	const char* sType;
	if ( pNode == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pNode = -1;
	if ( (pNodeState == NULL) || (xuiXrtValueType(pNodeState) == XVALUE_NULL) ) return XUI_OK;
	if ( xuiXrtValueType(pNodeState) != XVALUE_OBJECT ) return XUI_ERROR_INVALID_ARGUMENT;
	sType = __xuiDockStateGetText(__xuiDockStateGet(pNodeState, "type"));
	if ( sType == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( strcmp(sType, "split") == 0 ) {
		xui_dock_node_slot_t* pSplit;
		xvalue* pValue;
		float ratio;
		int orientation;
		int first;
		int second;
		int split;
		int ret;
		orientation = XUI_DOCK_ORIENTATION_VERTICAL;
		pValue = __xuiDockStateGet(pNodeState, "axis");
		if ( __xuiDockStateGetText(pValue) != NULL ) (void)__xuiDockStateAxisValue(__xuiDockStateGetText(pValue), &orientation);
		ratio = 0.5f;
		pValue = __xuiDockStateGet(pNodeState, "ratio");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL ) (void)__xuiDockStateValueToFloat(pValue, &ratio);
		ret = __xuiDockLoadBuildNode(pWidget, pData, __xuiDockStateGet(pNodeState, "first"), iRegion, arrInfo, &first);
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockLoadBuildNode(pWidget, pData, __xuiDockStateGet(pNodeState, "second"), iRegion, arrInfo, &second);
		if ( ret != XUI_OK ) return ret;
		if ( first < 0 || second < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
		split = __xuiDockAllocNode(pData, XUI_DOCK_NODE_SPLIT);
		if ( split < 0 ) return XUI_ERROR_OUT_OF_MEMORY;
		pSplit = &pData->arrNodes[split];
		pSplit->iOrientation = orientation;
		pSplit->iFirst = first;
		pSplit->iSecond = second;
		pSplit->fRatio = __xuiDockClamp(ratio, 0.10f, 0.90f);
		pData->arrNodes[first].iParent = split;
		pData->arrNodes[second].iParent = split;
		*pNode = split;
		return XUI_OK;
	}
	if ( strcmp(sType, "pane") == 0 ) {
		xui_dock_pane_slot_t* pPane;
		xvalue* pTabs;
		xvalue* pValue;
		uint32_t i;
		int node;
		int pane;
		int active;
		node = __xuiDockAllocPaneNode(pData, iRegion);
		if ( node < 0 ) return XUI_ERROR_OUT_OF_MEMORY;
		pane = pData->arrNodes[node].iPane;
		pPane = __xuiDockPaneAt(pData, pane);
		if ( pPane == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		active = -1;
		pValue = __xuiDockStateGet(pNodeState, "active");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL ) (void)__xuiDockStateValueToInt(pValue, &active);
		pTabs = __xuiDockStateGet(pNodeState, "tabs");
		if ( (pTabs == NULL) || (xuiXrtValueType(pTabs) != XVALUE_ARRAY) ) return XUI_ERROR_INVALID_ARGUMENT;
		for ( i = 0u; i < xrtValueCount(pTabs); i++ ) {
			xui_dock_window_slot_t* pWin;
			int w;
			if ( !__xuiDockStateFindWindow(pData, xuiXrtValueArrayGet(pTabs, i), &w) ) return XUI_ERROR_INVALID_ARGUMENT;
			if ( pPane->iWindowCount >= XUI_DOCK_PANEL_PANE_WINDOW_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
			pPane->arrWindows[pPane->iWindowCount++] = w;
			pWin = __xuiDockWindowAt(pData, w);
			if ( pWin != NULL ) {
				pWin->iPane = pane;
				pWin->iRegion = iRegion;
				pWin->iLastRegion = iRegion;
				pWin->iAutoHideRegion = arrInfo[w].iAutoHideRegion;
				pWin->iLastSide = arrInfo[w].iLastSide;
				pWin->iLastTabIndex = (int)i;
				pWin->tLastDockRect = arrInfo[w].tLastDockRect;
				if ( !__xuiDockSetWindowState(pWidget, pData, pWin, XUI_DOCK_PANEL_WINDOW_DOCKED) ) {
					return XUI_ERROR_NOT_INITIALIZED;
				}
			}
		}
		if ( pPane->iWindowCount <= 0 ) {
			pPane->iActiveIndex = -1;
		} else {
			pPane->iActiveIndex = (int)__xuiDockClamp((float)((active < 0) ? 0 : active), 0.0f, (float)(pPane->iWindowCount - 1));
		}
		__xuiDockPaneRefreshLastTabIndices(pData, pPane);
		*pNode = node;
		return XUI_OK;
	}
	return XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiDockLoadApplyRegions(xui_widget pWidget, xui_dock_panel_data_t* pData, xvalue* pState, xui_dock_state_window_t* arrInfo)
{
	xvalue* pRegions = __xuiDockStateGet(pState, "regions");
	uint32_t i;
	int ret;
	if ( (pRegions == NULL) || (xuiXrtValueType(pRegions) != XVALUE_ARRAY) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0u; i < xrtValueCount(pRegions); i++ ) {
		xvalue* pItem = xuiXrtValueArrayGet(pRegions, i);
		xvalue* pValue;
		const char* sText;
		float value;
		int region;
		int root;
		int visible;
		int sizeMode;
		if ( (pItem == NULL) || (xuiXrtValueType(pItem) != XVALUE_OBJECT) ) return XUI_ERROR_INVALID_ARGUMENT;
		region = (int)i;
		sText = __xuiDockStateGetText(__xuiDockStateGet(pItem, "kind"));
		if ( sText != NULL ) (void)__xuiDockStateRegionValue(sText, &region);
		sizeMode = pData->arrRegions[region].iSizeMode;
		sText = __xuiDockStateGetText(__xuiDockStateGet(pItem, "sizeMode"));
		if ( sText != NULL ) sizeMode = (strcmp(sText, "pixel") == 0) ? XUI_DOCK_PANEL_SIZE_PIXEL : XUI_DOCK_PANEL_SIZE_PORTION;
		value = pData->arrRegions[region].fValue;
		pValue = __xuiDockStateGet(pItem, "value");
		if ( pValue == NULL || xuiXrtValueType(pValue) == XVALUE_NULL ) pValue = __xuiDockStateGet(pItem, sizeMode == XUI_DOCK_PANEL_SIZE_PIXEL ? "pixelSize" : "portion");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL ) (void)__xuiDockStateValueToFloat(pValue, &value);
		visible = 1;
		pValue = __xuiDockStateGet(pItem, "visible");
		if ( pValue != NULL && xuiXrtValueType(pValue) != XVALUE_NULL ) (void)__xuiDockStateValueToBool(pValue, &visible);
		pData->arrRegions[region].iSizeMode = (region == XUI_DOCK_PANEL_REGION_DOCUMENT) ? XUI_DOCK_PANEL_SIZE_PORTION : sizeMode;
		pData->arrRegions[region].fValue = __xuiDockMax(0.0f, value);
		pData->arrRegions[region].bVisible = visible ? 1 : 0;
		ret = __xuiDockLoadBuildNode(pWidget, pData, __xuiDockStateGet(pItem, "root"), region, arrInfo, &root);
		if ( ret != XUI_OK ) return ret;
		pData->arrRegions[region].iRootNode = root;
	}
	return XUI_OK;
}

static int __xuiDockLoadApplyFloating(xui_widget pWidget, xui_dock_panel_data_t* pData, xvalue* pState, xui_dock_state_window_t* arrInfo)
{
	xvalue* pFloating = __xuiDockStateGet(pState, "floating");
	uint32_t i;
	if ( (pFloating == NULL) || (xuiXrtValueType(pFloating) != XVALUE_ARRAY) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0u; i < xrtValueCount(pFloating); i++ ) {
		xvalue* pItem = xuiXrtValueArrayGet(pFloating, i);
		xui_dock_window_slot_t* pWin;
		int w;
		if ( (pItem == NULL) || (xuiXrtValueType(pItem) != XVALUE_OBJECT) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( !__xuiDockStateFindWindow(pData, __xuiDockStateGet(pItem, "id"), &w) ) return XUI_ERROR_INVALID_ARGUMENT;
		pWin = __xuiDockWindowAt(pData, w);
		if ( pWin == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
		pWin->iPane = -1;
		pWin->tFloatRect = __xuiDockClampFloatRect(pWidget, pWin, arrInfo[w].tFloatRect);
		pWin->iAutoHideRegion = arrInfo[w].iAutoHideRegion;
		pWin->iLastTabIndex = arrInfo[w].iLastTabIndex;
		pWin->tLastDockRect = arrInfo[w].tLastDockRect;
		if ( !__xuiDockSetWindowState(pWidget, pData, pWin, XUI_DOCK_PANEL_WINDOW_FLOATING) ) {
			return XUI_ERROR_NOT_INITIALIZED;
		}
	}
	return XUI_OK;
}

static int __xuiDockAutoHideResizeGrip(const xui_dock_window_slot_t* pWin, xui_rect_t frame, xui_rect_t* pGrip)
{
	int edge;
	int size;
	if ( !pWin->bResizable || frame.fW <= 0 || frame.fH <= 0 ) return 0;
	switch ( __xuiDockWindowAutoHideRegion(pWin) ) {
	case XUI_DOCK_PANEL_REGION_LEFT: edge = XUI_DOCK_RESIZE_RIGHT; break;
	case XUI_DOCK_PANEL_REGION_RIGHT: edge = XUI_DOCK_RESIZE_LEFT; break;
	case XUI_DOCK_PANEL_REGION_TOP: edge = XUI_DOCK_RESIZE_BOTTOM; break;
	case XUI_DOCK_PANEL_REGION_BOTTOM: edge = XUI_DOCK_RESIZE_TOP; break;
	default: return 0;
	}
	if ( (pWin->iResizeEdges & (uint32_t)edge) == 0u ) return 0;
	size = (int)__xuiDockMax(5.0f, pWin->pOwner->tMetrics.fBorderWidth + 5.0f);
	*pGrip = frame;
	/* Leading edges include the pixel at the original hit threshold. */
	switch ( edge ) {
	case XUI_DOCK_RESIZE_LEFT: pGrip->fW = __xuiDockMin(frame.fW, size + 1); break;
	case XUI_DOCK_RESIZE_TOP: pGrip->fH = __xuiDockMin(frame.fH, size + 1); break;
	case XUI_DOCK_RESIZE_RIGHT:
		pGrip->fW = __xuiDockMin(frame.fW, size);
		pGrip->fX += frame.fW - pGrip->fW;
		break;
	case XUI_DOCK_RESIZE_BOTTOM:
		pGrip->fH = __xuiDockMin(frame.fH, size);
		pGrip->fY += frame.fH - pGrip->fH;
		break;
	}
	return edge;
}

static xui_rect_t __xuiDockHostClientLocal(xui_dock_window_slot_t* pWin, const xui_dock_panel_metrics_t* m)
{
	xui_internal_window_frame_metrics_t metrics;
	xui_internal_window_frame_layout_t layout;
	int bAutoHide;
	(void)m;
	if ( (pWin == NULL) || (pWin->pOwner == NULL) ) return __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	bAutoHide = pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE &&
		pWin->pOwner->iAutoHideExpandWindow == pWin->iWindow;
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_FLOATING || bAutoHide ) {
		__xuiDockWindowFrameMetrics(pWin, bAutoHide, &metrics);
		xuiInternalWindowFrameLayout(__xuiDockRect(0.0f, 0.0f, pWin->tRect.fW, pWin->tRect.fH),
			&metrics, &layout);
		if ( bAutoHide ) {
			xui_rect_t grip;
			xui_rect_t* client = &layout.tClientRect;
			/* The resize strip is chrome, not a client pointer target. */
			switch ( __xuiDockAutoHideResizeGrip(pWin, layout.tFrameRect, &grip) ) {
			case XUI_DOCK_RESIZE_LEFT: {
				int x = __xuiDockMax(client->fX, grip.fX + grip.fW);
				client->fW = __xuiDockMax(0, client->fX + client->fW - x);
				client->fX = x;
				break;
			}
			case XUI_DOCK_RESIZE_TOP: {
				int y = __xuiDockMax(client->fY, grip.fY + grip.fH);
				client->fH = __xuiDockMax(0, client->fY + client->fH - y);
				client->fY = y;
				break;
			}
			case XUI_DOCK_RESIZE_RIGHT:
				client->fW = __xuiDockMin(client->fW, __xuiDockMax(0, grip.fX - client->fX));
				break;
			case XUI_DOCK_RESIZE_BOTTOM:
				client->fH = __xuiDockMin(client->fH, __xuiDockMax(0, grip.fY - client->fY));
				break;
			}
		}
		return layout.tClientRect;
	}
	return __xuiDockRect(0.0f, 0.0f, pWin->tRect.fW, pWin->tRect.fH);
}

static int __xuiDockHostLayoutChildren(xui_widget pHost, xui_rect_t tContentRect, void* pUser)
{
	xui_dock_window_slot_t* pWin = (xui_dock_window_slot_t*)pUser;
	xui_internal_window_frame_metrics_t metrics;
	xui_internal_window_frame_layout_t layout;
	xui_rect_t local;
	xui_rect_t frame;
	xui_rect_t buttonRect;
	int bFloating;
	int bAutoHide;
	int bShowClose;
	int bShowPin;
	int buttonIndex;
	(void)tContentRect;
	if ( (pWin == NULL) || (pWin->pHostWidget != pHost) || (pWin->pOwner == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	bFloating = pWin->iState == XUI_DOCK_PANEL_WINDOW_FLOATING;
	bAutoHide = pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE &&
		pWin->pOwner->iAutoHideExpandWindow == pWin->iWindow;
	bShowClose = (bFloating || bAutoHide) && pWin->bClosable;
	bShowPin = bAutoHide && pWin->bDockable;
	(void)xuiWidgetSetVisible(pWin->pCloseButtonWidget, bShowClose);
	(void)xuiWidgetSetVisible(pWin->pPinButtonWidget, bShowPin);
	frame = __xuiDockRect(0.0f, 0.0f, pWin->tRect.fW, pWin->tRect.fH);
	__xuiDockWindowFrameMetrics(pWin, bAutoHide, &metrics);
	xuiInternalWindowFrameLayout(frame, &metrics, &layout);
	buttonIndex = 0;
	if ( bShowClose ) {
		buttonRect = xuiInternalWindowFrameTrailingButton(&layout, &metrics, buttonIndex++);
		if ( xuiLayoutArrangeChild(pHost, pWin->pCloseButtonWidget, buttonRect) != XUI_OK ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( bShowPin ) {
		buttonRect = xuiInternalWindowFrameTrailingButton(&layout, &metrics, buttonIndex++);
		if ( xuiLayoutArrangeChild(pHost, pWin->pPinButtonWidget, buttonRect) != XUI_OK ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pWin->pClientWidget == NULL || !xuiWidgetGetVisible(pWin->pClientWidget) ) return XUI_OK;
	local = __xuiDockHostClientLocal(pWin, &pWin->pOwner->tMetrics);
	pWin->tClientRect = local;
	return xuiLayoutArrangeChild(pHost, pWin->pClientWidget, local);
}

static void __xuiDockLayoutPane(xui_dock_panel_data_t* pData, int iPane, xui_rect_t r)
{
	xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, iPane);
	xui_dock_panel_metrics_t* m = &pData->tMetrics;
	xui_rect_t header;
	float headerH;
	float button;
	float right;
	int bTabs;
	xui_dock_window_slot_t* active;
	if ( pPane == NULL ) return;
	pPane->tRect = xuiInternalSnapRect(r);
	bTabs = __xuiDockPaneUsesTabs(pPane);
	headerH = 0.0f;
	if ( pPane->iWindowCount > 0 ) {
		headerH = __xuiDockMin(bTabs ? m->fTabStripHeight : m->fCaptionHeight, r.fH);
	}
	header = __xuiDockRect(r.fX + m->fBorderWidth, r.fY + m->fBorderWidth, __xuiDockMax(0.0f, r.fW - m->fBorderWidth * 2.0f), headerH);
	pPane->tCaptionRect = header;
	pPane->tTabStripRect = bTabs ? header : __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	pPane->tClientRect = __xuiDockRect(r.fX + m->fBorderWidth, r.fY + headerH + m->fBorderWidth, __xuiDockMax(0.0f, r.fW - m->fBorderWidth * 2.0f), __xuiDockMax(0.0f, r.fH - headerH - m->fBorderWidth * 2.0f));
	pPane->tCloseRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	pPane->tPinRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	pPane->tOptionRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	if ( headerH > 0.0f ) {
		button = __xuiDockMin(m->fButtonSize, __xuiDockMax(0.0f, headerH - 4.0f));
		right = header.fX + header.fW - 4.0f;
		pPane->tOptionRect = __xuiDockRect(right - button, header.fY + (headerH - button) * 0.5f, button, button);
		right -= button + 2.0f;
		pPane->tPinRect = __xuiDockRect(right - button, header.fY + (headerH - button) * 0.5f, button, button);
		right -= button + 2.0f;
		active = __xuiDockWindowAt(pData, __xuiDockPaneActiveWindow(pPane));
		if ( !bTabs && (active != NULL) && active->bClosable ) {
			pPane->tCloseRect = __xuiDockRect(right - button, header.fY + (headerH - button) * 0.5f, button, button);
		}
	}
}

static void __xuiDockLayoutTabs(xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane)
{
	xui_internal_tab_strip_window_t window;
	xui_context pContext;
	xui_font pFont;
	xui_proxy pProxy;
	xui_rect_t strip;
	xui_dock_panel_metrics_t* m;
	float widths[XUI_DOCK_PANEL_PANE_WINDOW_CAPACITY];
	float available;
	float button;
	float gap;
	float x;
	float right;
	int bScrollButtons;
	int i;
	int w;
	if ( pPane == NULL ) return;
	m = &pData->tMetrics;
	strip = pPane->tTabStripRect;
	pPane->tOverflowRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	pPane->tScrollBackwardRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	pPane->tScrollForwardRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	pPane->iVisibleTabCount = 0;
	pPane->iMaxFirstVisibleTab = 0;
	pPane->bOverflow = 0;
	for ( i = 0; i < pPane->iWindowCount; i++ ) {
		w = pPane->arrWindows[i];
		if ( (w >= 0) && (w < XUI_DOCK_PANEL_WINDOW_CAPACITY) ) {
			pData->arrWindows[w].tTabRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
			pData->arrWindows[w].tTabCloseRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
		}
	}
	if ( !__xuiDockPaneUsesTabs(pPane) ) {
		pPane->bRevealActiveTab = 0;
		return;
	}
	if ( strip.fW <= 0.0f || strip.fH <= 0.0f ) return;
	pFont = __xuiDockResolveFont(pData->pWidget, pData->pFont);
	pContext = xuiWidgetGetContext(pData->pWidget);
	pProxy = xuiInternalContextGetProxy(pContext);
	right = strip.fX + strip.fW - 3.0f;
	if ( pPane->tCloseRect.fW > 0.0f && pPane->tCloseRect.fX < right ) right = pPane->tCloseRect.fX - 3.0f;
	if ( pPane->tPinRect.fW > 0.0f && pPane->tPinRect.fX < right ) right = pPane->tPinRect.fX - 3.0f;
	if ( pPane->tOptionRect.fW > 0.0f && pPane->tOptionRect.fX < right ) right = pPane->tOptionRect.fX - 3.0f;
	x = strip.fX + 3.0f;
	available = __xuiDockMax(0.0f, right - x);
	for ( i = 0; i < pPane->iWindowCount; i++ ) {
		xui_dock_window_slot_t* win = __xuiDockWindowAt(pData, pPane->arrWindows[i]);
		float closeW = (win != NULL && win->bClosable) ? (m->fButtonSize + 6.0f) : 0.0f;
		float nw = (win != NULL) ? (__xuiDockMeasureTitle(pProxy, pFont, pContext->iDpiGeneration, win) + m->fTabPaddingX * 2.0f + closeW + 8.0f) : m->fTabMinWidth;
		widths[i] = __xuiDockClamp(nw, m->fTabMinWidth, m->fTabMaxWidth);
	}
	button = __xuiDockMin(m->fButtonSize, __xuiDockMax(0.0f, strip.fH - 4.0f));
	gap = 2.0f;
	bScrollButtons = pData->bTabScrollButtonsVisible && button > 0.5f;
	window = xuiInternalTabStripResolve(widths, pPane->iWindowCount,
		pPane->iFirstVisibleTab, available, 1.0f, bScrollButtons, button, gap);
	if ( pPane->bRevealActiveTab && available > 0.0f ) {
		int active = pPane->iActiveIndex;
		int first = window.iFirst;
		pPane->bRevealActiveTab = 0;
		if ( active >= 0 && active < pPane->iWindowCount ) {
			if ( active < window.iFirst ) {
				first = active;
			} else if ( active >= window.iFirst + window.iVisibleCount ) {
				/* Fit the selected tab and as many preceding tabs as possible between the arrows. */
				float tabAxis = available - (bScrollButtons ? 2.0f * (button + gap) : 0.0f);
				first = xuiInternalTabStripMaxFirst(widths, active + 1, tabAxis, 1.0f);
				if ( first <= window.iFirst ) first = window.iFirst + 1;
			}
		}
		if ( first != window.iFirst ) {
			window = xuiInternalTabStripResolve(widths, pPane->iWindowCount,
				first, available, 1.0f, bScrollButtons, button, gap);
		}
	}
	pPane->bOverflow = window.bOverflow;
	pPane->iFirstVisibleTab = window.iFirst;
	pPane->iVisibleTabCount = window.iVisibleCount;
	pPane->iMaxFirstVisibleTab = window.iMaxFirst;
	if ( window.bShowBackward ) {
		pPane->tScrollBackwardRect = __xuiDockRect(x,
			strip.fY + (strip.fH - button) * 0.5f, button, button);
		x += button + gap;
	}
	if ( window.bShowForward ) {
		pPane->tScrollForwardRect = __xuiDockRect(right - button,
			strip.fY + (strip.fH - button) * 0.5f, button, button);
		right -= button + gap;
	}
	for ( i = 0; i < window.iVisibleCount; i++ ) {
		float tabW;
		w = pPane->arrWindows[window.iFirst + i];
		tabW = widths[window.iFirst + i];
		if ( (w >= 0) && (w < XUI_DOCK_PANEL_WINDOW_CAPACITY) && pData->arrWindows[w].bUsed ) {
			xui_dock_window_slot_t* pWin = &pData->arrWindows[w];
			xui_rect_t tab = __xuiDockRect(x, strip.fY + 2.0f, __xuiDockMin(tabW, __xuiDockMax(0.0f, right - x)), __xuiDockMax(0.0f, strip.fH - 2.0f));
			pWin->tTabRect = tab;
			if ( pWin->bClosable && tab.fW >= m->fButtonSize + 16.0f && tab.fH >= 8.0f ) {
				float button = __xuiDockMin(m->fButtonSize, __xuiDockMax(0.0f, tab.fH - 6.0f));
				pWin->tTabCloseRect = __xuiDockRect(tab.fX + tab.fW - button - 5.0f, tab.fY + (tab.fH - button) * 0.5f, button, button);
			}
		}
		x += tabW - 1.0f;
		if ( x >= right ) break;
	}
}

static int __xuiDockEnsureLayoutHandle(xui_dock_panel_data_t* pData, xui_dock_node_slot_t* pNode, int bDivider)
{
	xlayout_node_t* pHandle = bDivider ? &pNode->iLayoutDivider : &pNode->iLayoutNode;
	if ( xLayoutNodeIsValid(pData->pLayoutContext, *pHandle) ) return XUI_OK;
	*pHandle = xLayoutNodeCreate(pData->pLayoutContext, XLAYOUT_ROLE_LEAF);
	return *pHandle != XLAYOUT_NODE_INVALID ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiDockSetLayoutChildren(
	xui_dock_panel_data_t* pData,
	xlayout_node_t iParent,
	const xlayout_node_t* pChildren,
	int iCount)
{
	xlayout_node_t iCurrent = xLayoutNodeFirstChild(pData->pLayoutContext, iParent);
	int i;
	for ( i = 0; i < iCount && iCurrent != XLAYOUT_NODE_INVALID; ++i ) {
		if ( iCurrent != pChildren[i] ) break;
		iCurrent = xLayoutNodeNextSibling(pData->pLayoutContext, iCurrent);
	}
	if ( i == iCount && iCurrent == XLAYOUT_NODE_INVALID ) return XUI_OK;
	while ( (iCurrent = xLayoutNodeFirstChild(pData->pLayoutContext, iParent)) != XLAYOUT_NODE_INVALID ) {
		(void)xLayoutNodeRemove(pData->pLayoutContext, iCurrent);
	}
	for ( i = 0; i < iCount; ++i ) {
		if ( !xLayoutNodeAppend(pData->pLayoutContext, iParent, pChildren[i]) ) return XUI_ERROR_OUT_OF_MEMORY;
	}
	return XUI_OK;
}

static xlayout_style_t __xuiDockLayoutItemStyle(int iRow, int iColumn)
{
	xlayout_style_t tStyle = xLayoutStyleDefault();
	tStyle.item.row = iRow >= 0 ? (uint32_t)iRow : 0u;
	tStyle.item.column = iColumn >= 0 ? (uint32_t)iColumn : 0u;
	tStyle.item.row_span = 1u;
	tStyle.item.column_span = 1u;
	return tStyle;
}

static int __xuiDockSetLayoutCell(
	xui_dock_panel_data_t* pData,
	xlayout_node_t iNode,
	int iRow,
	int iColumn,
	int iRowSpan,
	int iColumnSpan)
{
	xlayout_style_t tStyle;
	if ( !xLayoutNodeGetStyle(pData->pLayoutContext, iNode, &tStyle) ) return XUI_ERROR_INVALID_ARGUMENT;
	tStyle.item.row = (uint32_t)iRow;
	tStyle.item.column = (uint32_t)iColumn;
	tStyle.item.row_span = (uint32_t)iRowSpan;
	tStyle.item.column_span = (uint32_t)iColumnSpan;
	return xLayoutNodeSetStyle(pData->pLayoutContext, iNode, &tStyle) ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiDockEnsureRegionLayoutHandle(xui_dock_panel_data_t* pData, xlayout_node_t* pNode, xlayout_role_t iRole)
{
	if ( xLayoutNodeIsValid(pData->pLayoutContext, *pNode) ) {
		return xLayoutNodeSetRole(pData->pLayoutContext, *pNode, iRole) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
	}
	*pNode = xLayoutNodeCreate(pData->pLayoutContext, iRole);
	return *pNode != XLAYOUT_NODE_INVALID ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiDockBuildLayoutNode(xui_dock_panel_data_t* pData, int iNode, int iRow, int iColumn)
{
	xui_dock_node_slot_t* pNode = __xuiDockNodeAt(pData, iNode);
	xlayout_style_t tStyle;
	int iRet;
	if ( pNode == NULL || pData->pLayoutContext == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiDockEnsureLayoutHandle(pData, pNode, 0);
	if ( iRet != XUI_OK ) return iRet;
	tStyle = __xuiDockLayoutItemStyle(iRow, iColumn);
	if ( pNode->iType == XUI_DOCK_NODE_PANE ) {
		xlayout_node_t iChild;
		while ( (iChild = xLayoutNodeFirstChild(pData->pLayoutContext, pNode->iLayoutNode)) != XLAYOUT_NODE_INVALID ) {
			(void)xLayoutNodeRemove(pData->pLayoutContext, iChild);
		}
		if ( !xLayoutNodeSetRole(pData->pLayoutContext, pNode->iLayoutNode, XLAYOUT_ROLE_LEAF)
			|| !xLayoutNodeSetStyle(pData->pLayoutContext, pNode->iLayoutNode, &tStyle) ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		return XUI_OK;
	}
	if ( pNode->iType == XUI_DOCK_NODE_SPLIT ) {
		xui_dock_node_slot_t* pFirst = __xuiDockNodeAt(pData, pNode->iFirst);
		xui_dock_node_slot_t* pSecond = __xuiDockNodeAt(pData, pNode->iSecond);
		xlayout_style_t tDividerStyle;
		xlayout_track_t arrColumns[3];
		xlayout_track_t arrRows[3];
		xlayout_node_t arrChildren[3];
		float fMinimumFirst;
		float fMinimumSecond;
		if ( pFirst == NULL || pSecond == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
		iRet = __xuiDockEnsureLayoutHandle(pData, pNode, 1);
		if ( iRet != XUI_OK ) return iRet;
		tStyle.container.format = XLAYOUT_FORMAT_TRACK;
		tStyle.container.align_items = XLAYOUT_ALIGN_STRETCH;
		tStyle.container.justify_items = XLAYOUT_ALIGN_STRETCH;
		fMinimumFirst = __xuiDockNodeMinimumAxis(pData, pNode->iFirst, pNode->iOrientation);
		fMinimumSecond = __xuiDockNodeMinimumAxis(pData, pNode->iSecond, pNode->iOrientation);
		if ( pNode->iOrientation == XUI_DOCK_ORIENTATION_VERTICAL ) {
			arrColumns[0] = xLayoutTrackPercent(pNode->fRatio);
			arrColumns[0].min_size = fMinimumFirst;
			arrColumns[0].shrink = 1.0f;
			arrColumns[1] = xLayoutTrackFixed(pData->tMetrics.fSplitterSize);
			arrColumns[2] = xLayoutTrackFraction(1.0f);
			arrColumns[2].min_size = fMinimumSecond;
			arrColumns[2].shrink = 1.0f;
			arrRows[0] = xLayoutTrackFraction(1.0f);
			tDividerStyle = __xuiDockLayoutItemStyle(0, 1);
			iRet = __xuiDockBuildLayoutNode(pData, pNode->iFirst, 0, 0);
			if ( iRet == XUI_OK ) iRet = __xuiDockBuildLayoutNode(pData, pNode->iSecond, 0, 2);
			if ( iRet == XUI_OK && (!xLayoutNodeSetColumns(pData->pLayoutContext, pNode->iLayoutNode, arrColumns, 3u)
				|| !xLayoutNodeSetRows(pData->pLayoutContext, pNode->iLayoutNode, arrRows, 1u)) ) iRet = XUI_ERROR_OUT_OF_MEMORY;
		} else {
			arrColumns[0] = xLayoutTrackFraction(1.0f);
			arrRows[0] = xLayoutTrackPercent(pNode->fRatio);
			arrRows[0].min_size = fMinimumFirst;
			arrRows[0].shrink = 1.0f;
			arrRows[1] = xLayoutTrackFixed(pData->tMetrics.fSplitterSize);
			arrRows[2] = xLayoutTrackFraction(1.0f);
			arrRows[2].min_size = fMinimumSecond;
			arrRows[2].shrink = 1.0f;
			tDividerStyle = __xuiDockLayoutItemStyle(1, 0);
			iRet = __xuiDockBuildLayoutNode(pData, pNode->iFirst, 0, 0);
			if ( iRet == XUI_OK ) iRet = __xuiDockBuildLayoutNode(pData, pNode->iSecond, 2, 0);
			if ( iRet == XUI_OK && (!xLayoutNodeSetColumns(pData->pLayoutContext, pNode->iLayoutNode, arrColumns, 1u)
				|| !xLayoutNodeSetRows(pData->pLayoutContext, pNode->iLayoutNode, arrRows, 3u)) ) iRet = XUI_ERROR_OUT_OF_MEMORY;
		}
		if ( iRet != XUI_OK ) return iRet;
		if ( !xLayoutNodeSetRole(pData->pLayoutContext, pNode->iLayoutNode, XLAYOUT_ROLE_CONTAINER)
			|| !xLayoutNodeSetStyle(pData->pLayoutContext, pNode->iLayoutNode, &tStyle)
			|| !xLayoutNodeSetStyle(pData->pLayoutContext, pNode->iLayoutDivider, &tDividerStyle) ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		arrChildren[0] = pFirst->iLayoutNode;
		arrChildren[1] = pNode->iLayoutDivider;
		arrChildren[2] = pSecond->iLayoutNode;
		return __xuiDockSetLayoutChildren(pData, pNode->iLayoutNode, arrChildren, 3);
	}
	return XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiDockApplyLayoutNode(xui_dock_panel_data_t* pData, int iNode)
{
	xui_dock_node_slot_t* pNode = __xuiDockNodeAt(pData, iNode);
	xlayout_result_t tResult;
	if ( pNode == NULL || !xLayoutNodeGetResult(pData->pLayoutContext, pNode->iLayoutNode, &tResult) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pNode->tRect = __xuiDockRect(tResult.rect.x, tResult.rect.y, tResult.rect.width, tResult.rect.height);
	if ( pNode->iType == XUI_DOCK_NODE_PANE ) {
		__xuiDockLayoutPane(pData, pNode->iPane, pNode->tRect);
		__xuiDockLayoutTabs(pData, __xuiDockPaneAt(pData, pNode->iPane));
		return XUI_OK;
	}
	if ( pNode->iType == XUI_DOCK_NODE_SPLIT ) {
		if ( !xLayoutNodeGetResult(pData->pLayoutContext, pNode->iLayoutDivider, &tResult) ) {
			return XUI_ERROR_INVALID_ARGUMENT;
		}
		pNode->tSplitterRect = __xuiDockRect(tResult.rect.x, tResult.rect.y, tResult.rect.width, tResult.rect.height);
		if ( __xuiDockApplyLayoutNode(pData, pNode->iFirst) != XUI_OK ) return XUI_ERROR_INVALID_ARGUMENT;
		return __xuiDockApplyLayoutNode(pData, pNode->iSecond);
	}
	return XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiDockRegionHasContent(xui_dock_panel_data_t* pData, int iRegion)
{
	return __xuiDockRegionValid(iRegion) && pData->arrRegions[iRegion].iRootNode >= 0;
}

static int __xuiDockRegionIsSide(int iRegion)
{
	return iRegion == XUI_DOCK_PANEL_REGION_LEFT ||
		iRegion == XUI_DOCK_PANEL_REGION_RIGHT ||
		iRegion == XUI_DOCK_PANEL_REGION_TOP ||
		iRegion == XUI_DOCK_PANEL_REGION_BOTTOM;
}

static float __xuiDockRegionSize(xui_dock_region_slot_t* r, float total)
{
	float v = (r->iSizeMode == XUI_DOCK_PANEL_SIZE_PIXEL) ? r->fValue : total * r->fValue;
	if ( r->fMaxSize > 0.0f ) v = __xuiDockMin(v, r->fMaxSize);
	v = __xuiDockMax(v, r->fMinSize);
	return v;
}

static float __xuiDockRegionDragBasis(xui_widget pWidget, xui_dock_panel_data_t* pData, int iRegion)
{
	xlayout_rect_t r;
	if ( pWidget == NULL ) return 0.0f;
	r = __xuiDockLayoutFloatRect(pData, pData->iRegionLayoutRoot, xuiWidgetGetContentRect(pWidget));
	if ( iRegion == XUI_DOCK_PANEL_REGION_LEFT || iRegion == XUI_DOCK_PANEL_REGION_RIGHT ) return r.width;
	if ( iRegion == XUI_DOCK_PANEL_REGION_TOP || iRegion == XUI_DOCK_PANEL_REGION_BOTTOM ) return r.height;
	return 0.0f;
}

static float __xuiDockRegionCurrentSize(xui_dock_panel_data_t* pData, int iRegion)
{
	xlayout_rect_t r;
	if ( (pData == NULL) || !__xuiDockRegionValid(iRegion) ) return 0.0f;
	r = __xuiDockLayoutFloatRect(pData, pData->arrRegionLayoutAreas[iRegion], pData->arrRegions[iRegion].tRect);
	if ( iRegion == XUI_DOCK_PANEL_REGION_LEFT || iRegion == XUI_DOCK_PANEL_REGION_RIGHT ) return r.width;
	if ( iRegion == XUI_DOCK_PANEL_REGION_TOP || iRegion == XUI_DOCK_PANEL_REGION_BOTTOM ) return r.height;
	return 0.0f;
}

static float __xuiDockNodeMinimumAxis(xui_dock_panel_data_t* pData, int iNode, int iOrientation)
{
	xui_dock_node_slot_t* pNode = __xuiDockNodeAt(pData, iNode);
	float fFirst;
	float fSecond;
	float fMinimum;
	if ( pNode == NULL ) return 0.0f;
	fMinimum = iOrientation == XUI_DOCK_ORIENTATION_VERTICAL ?
		pData->tMetrics.fMinPaneWidth : pData->tMetrics.fMinPaneHeight;
	if ( pNode->iType == XUI_DOCK_NODE_PANE ) return fMinimum;
	if ( pNode->iType != XUI_DOCK_NODE_SPLIT ) return 0.0f;
	fFirst = __xuiDockNodeMinimumAxis(pData, pNode->iFirst, iOrientation);
	fSecond = __xuiDockNodeMinimumAxis(pData, pNode->iSecond, iOrientation);
	if ( pNode->iOrientation == iOrientation ) {
		return fFirst + pData->tMetrics.fSplitterSize + fSecond;
	}
	return __xuiDockMax(fFirst, fSecond);
}

static float __xuiDockClampNodeSplitterStart(xui_dock_panel_data_t* pData,
	xui_dock_node_slot_t* pNode, float fStart, float* pRatio)
{
	xlayout_rect_t r;
	float fNodeStart;
	float fNodeSize;
	float fBasis;
	float fMinimumFirst;
	float fMinimumSecond;
	float fMinimumStart;
	float fMaximumStart;
	if ( (pData == NULL) || (pNode == NULL) || (pNode->iType != XUI_DOCK_NODE_SPLIT) ) {
		if ( pRatio != NULL ) *pRatio = 0.5f;
		return fStart;
	}
	r = __xuiDockLayoutFloatRect(pData, pNode->iLayoutNode, pNode->tRect);
	if ( pNode->iOrientation == XUI_DOCK_ORIENTATION_VERTICAL ) {
		fNodeStart = r.x;
		fNodeSize = r.width;
	} else {
		fNodeStart = r.y;
		fNodeSize = r.height;
	}
	fBasis = __xuiDockMax(0.0f, fNodeSize - pData->tMetrics.fSplitterSize);
	fMinimumFirst = __xuiDockNodeMinimumAxis(pData, pNode->iFirst, pNode->iOrientation);
	fMinimumSecond = __xuiDockNodeMinimumAxis(pData, pNode->iSecond, pNode->iOrientation);
	fMinimumStart = fNodeStart + fMinimumFirst;
	fMaximumStart = fNodeStart + fBasis - fMinimumSecond;
	if ( fMaximumStart < fMinimumStart ) {
		fStart = fMinimumStart;
	} else {
		fStart = __xuiDockClamp(fStart, fMinimumStart, fMaximumStart);
	}
	if ( pRatio != NULL ) {
		*pRatio = fBasis > 0.0f ? __xuiDockClamp((fStart - fNodeStart) / fBasis, 0.0f, 1.0f) : 0.5f;
	}
	return fStart;
}

static float __xuiDockOppositeRegionSpace(xui_dock_panel_data_t* pData, int iRegion)
{
	int iOpposite;
	if ( iRegion == XUI_DOCK_PANEL_REGION_LEFT ) iOpposite = XUI_DOCK_PANEL_REGION_RIGHT;
	else if ( iRegion == XUI_DOCK_PANEL_REGION_RIGHT ) iOpposite = XUI_DOCK_PANEL_REGION_LEFT;
	else if ( iRegion == XUI_DOCK_PANEL_REGION_TOP ) iOpposite = XUI_DOCK_PANEL_REGION_BOTTOM;
	else if ( iRegion == XUI_DOCK_PANEL_REGION_BOTTOM ) iOpposite = XUI_DOCK_PANEL_REGION_TOP;
	else return 0.0f;
	if ( !__xuiDockRegionHasContent(pData, iOpposite) ) return 0.0f;
	return __xuiDockRegionCurrentSize(pData, iOpposite) + pData->tMetrics.fSplitterSize;
}

static float __xuiDockClampRegionDragSize(xui_widget pWidget, xui_dock_panel_data_t* pData, int iRegion, float fSize)
{
	xui_dock_region_slot_t* r;
	float basis;
	float minSize;
	float maxSize;

	if ( (pWidget == NULL) || (pData == NULL) || !__xuiDockRegionIsSide(iRegion) ) return fSize;
	r = &pData->arrRegions[iRegion];
	basis = __xuiDockRegionDragBasis(pWidget, pData, iRegion);
	if ( basis <= 1.0f ) return fSize;
	minSize = __xuiDockMax(r->fMinSize,
		(iRegion == XUI_DOCK_PANEL_REGION_LEFT || iRegion == XUI_DOCK_PANEL_REGION_RIGHT) ?
		pData->tMetrics.fMinPaneWidth : pData->tMetrics.fMinPaneHeight);
	maxSize = basis - pData->tMetrics.fSplitterSize -
		__xuiDockOppositeRegionSpace(pData, iRegion) -
		((iRegion == XUI_DOCK_PANEL_REGION_LEFT || iRegion == XUI_DOCK_PANEL_REGION_RIGHT) ?
		pData->tMetrics.fMinPaneWidth : pData->tMetrics.fMinPaneHeight);
	if ( r->fMaxSize > 0.0f ) maxSize = __xuiDockMin(maxSize, r->fMaxSize);
	return __xuiDockClamp(fSize, minSize, __xuiDockMax(minSize, maxSize));
}

static int __xuiDockSetRegionDragSize(xui_widget pWidget, xui_dock_panel_data_t* pData, int iRegion, float fSize)
{
	xui_dock_region_slot_t* r;
	float basis;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiDockRegionIsSide(iRegion) ) return XUI_ERROR_INVALID_ARGUMENT;
	r = &pData->arrRegions[iRegion];
	basis = __xuiDockRegionDragBasis(pWidget, pData, iRegion);
	if ( basis <= 1.0f ) return XUI_OK;
	fSize = __xuiDockClampRegionDragSize(pWidget, pData, iRegion, fSize);
	if ( r->iSizeMode == XUI_DOCK_PANEL_SIZE_PIXEL ) {
		r->fValue = fSize;
	} else {
		r->fValue = __xuiDockClamp(fSize / basis, 0.0f, 1.0f);
	}
	pData->iLayoutChangeCount++;
	pData->iChangeCount++;
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

static xlayout_track_t __xuiDockRegionTrack(xui_dock_panel_data_t* pData, int iRegion, float fTotal)
{
	xui_dock_region_slot_t* pRegion = &pData->arrRegions[iRegion];
	xlayout_track_t tTrack;
	if ( !__xuiDockRegionHasContent(pData, iRegion) ) return xLayoutTrackFixed(0.0f);
	tTrack = xLayoutTrackFixed(__xuiDockRegionSize(pRegion, fTotal));
	tTrack.min_size = pRegion->fMinSize;
	tTrack.max_size = pRegion->fMaxSize > 0.0f ? pRegion->fMaxSize : XLAYOUT_UNBOUNDED;
	tTrack.shrink = 1.0f;
	return tTrack;
}

static int __xuiDockLayoutRegions(xui_dock_panel_data_t* pData, xui_rect_t r)
{
	static const int arrRows[XUI_DOCK_PANEL_REGION_COUNT] = { 2, 0, 0, 0, 4 };
	static const int arrColumns[XUI_DOCK_PANEL_REGION_COUNT] = { 2, 0, 4, 2, 2 };
	static const int arrRowSpans[XUI_DOCK_PANEL_REGION_COUNT] = { 1, 5, 5, 1, 1 };
	xlayout_track_t arrColumnTracks[5];
	xlayout_track_t arrRowTracks[5];
	xlayout_node_t arrChildren[XUI_DOCK_PANEL_REGION_COUNT + 4];
	xlayout_style_t tStyle;
	xlayout_result_t tResult;
	int iChildCount = 0;
	int iRet;
	int i;
	iRet = __xuiDockEnsureRegionLayoutHandle(pData, &pData->iRegionLayoutRoot, XLAYOUT_ROLE_CONTAINER);
	if ( iRet != XUI_OK ) return iRet;
	tStyle = xLayoutStyleDefault();
	tStyle.container.format = XLAYOUT_FORMAT_TRACK;
	if ( !xLayoutNodeSetStyle(pData->pLayoutContext, pData->iRegionLayoutRoot, &tStyle) ) return XUI_ERROR_OUT_OF_MEMORY;

	arrColumnTracks[0] = __xuiDockRegionTrack(pData, XUI_DOCK_PANEL_REGION_LEFT, r.fW);
	arrColumnTracks[1] = xLayoutTrackFixed(__xuiDockRegionHasContent(pData, XUI_DOCK_PANEL_REGION_LEFT) ? pData->tMetrics.fSplitterSize : 0.0f);
	arrColumnTracks[2] = xLayoutTrackFraction(1.0f);
	arrColumnTracks[2].min_size = pData->tMetrics.fMinPaneWidth;
	arrColumnTracks[3] = xLayoutTrackFixed(__xuiDockRegionHasContent(pData, XUI_DOCK_PANEL_REGION_RIGHT) ? pData->tMetrics.fSplitterSize : 0.0f);
	arrColumnTracks[4] = __xuiDockRegionTrack(pData, XUI_DOCK_PANEL_REGION_RIGHT, r.fW);
	arrRowTracks[0] = __xuiDockRegionTrack(pData, XUI_DOCK_PANEL_REGION_TOP, r.fH);
	arrRowTracks[1] = xLayoutTrackFixed(__xuiDockRegionHasContent(pData, XUI_DOCK_PANEL_REGION_TOP) ? pData->tMetrics.fSplitterSize : 0.0f);
	arrRowTracks[2] = xLayoutTrackFraction(1.0f);
	arrRowTracks[2].min_size = pData->tMetrics.fMinPaneHeight;
	arrRowTracks[3] = xLayoutTrackFixed(__xuiDockRegionHasContent(pData, XUI_DOCK_PANEL_REGION_BOTTOM) ? pData->tMetrics.fSplitterSize : 0.0f);
	arrRowTracks[4] = __xuiDockRegionTrack(pData, XUI_DOCK_PANEL_REGION_BOTTOM, r.fH);
	if ( !xLayoutNodeSetColumns(pData->pLayoutContext, pData->iRegionLayoutRoot, arrColumnTracks, 5u)
		|| !xLayoutNodeSetRows(pData->pLayoutContext, pData->iRegionLayoutRoot, arrRowTracks, 5u) ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}

	for ( i = 0; i < XUI_DOCK_PANEL_REGION_COUNT; ++i ) {
		xlayout_node_t arrAreaChild[1];
		iRet = __xuiDockEnsureRegionLayoutHandle(pData, &pData->arrRegionLayoutAreas[i], XLAYOUT_ROLE_CONTAINER);
		if ( iRet != XUI_OK ) return iRet;
		tStyle = __xuiDockLayoutItemStyle(arrRows[i], arrColumns[i]);
		tStyle.item.row_span = (uint32_t)arrRowSpans[i];
		tStyle.container.format = XLAYOUT_FORMAT_LAYER;
		if ( !xLayoutNodeSetStyle(pData->pLayoutContext, pData->arrRegionLayoutAreas[i], &tStyle) ) return XUI_ERROR_OUT_OF_MEMORY;
		if ( pData->arrRegions[i].iRootNode >= 0 ) {
			xui_dock_node_slot_t* pRootNode;
			iRet = __xuiDockBuildLayoutNode(pData, pData->arrRegions[i].iRootNode, 0, 0);
			if ( iRet != XUI_OK ) return iRet;
			pRootNode = __xuiDockNodeAt(pData, pData->arrRegions[i].iRootNode);
			if ( pRootNode == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
			arrAreaChild[0] = pRootNode->iLayoutNode;
			iRet = __xuiDockSetLayoutChildren(pData, pData->arrRegionLayoutAreas[i], arrAreaChild, 1);
		} else {
			iRet = __xuiDockSetLayoutChildren(pData, pData->arrRegionLayoutAreas[i], NULL, 0);
		}
		if ( iRet != XUI_OK ) return iRet;
		arrChildren[iChildCount++] = pData->arrRegionLayoutAreas[i];
	}

	for ( i = 0; i < 4; ++i ) {
		int iRegion = i + 1;
		int iRow = iRegion == XUI_DOCK_PANEL_REGION_BOTTOM ? 3 : iRegion == XUI_DOCK_PANEL_REGION_TOP ? 1 : 0;
		int iColumn = iRegion == XUI_DOCK_PANEL_REGION_RIGHT ? 3 : iRegion == XUI_DOCK_PANEL_REGION_LEFT ? 1 : 2;
		int iRowSpan = iRegion == XUI_DOCK_PANEL_REGION_LEFT || iRegion == XUI_DOCK_PANEL_REGION_RIGHT ? 5 : 1;
		iRet = __xuiDockEnsureRegionLayoutHandle(pData, &pData->arrRegionLayoutSplitters[i], XLAYOUT_ROLE_LEAF);
		if ( iRet != XUI_OK ) return iRet;
		tStyle = __xuiDockLayoutItemStyle(iRow, iColumn);
		tStyle.item.row_span = (uint32_t)iRowSpan;
		if ( !xLayoutNodeSetStyle(pData->pLayoutContext, pData->arrRegionLayoutSplitters[i], &tStyle) ) return XUI_ERROR_OUT_OF_MEMORY;
		arrChildren[iChildCount++] = pData->arrRegionLayoutSplitters[i];
	}
	iRet = __xuiDockSetLayoutChildren(pData, pData->iRegionLayoutRoot, arrChildren, iChildCount);
	if ( iRet != XUI_OK ) return iRet;
	if ( !xLayoutArrange(pData->pLayoutContext, pData->iRegionLayoutRoot,
		(xlayout_rect_t){ r.fX, r.fY, r.fW, r.fH }) ) return XUI_ERROR_OUT_OF_MEMORY;

	for ( i = 0; i < XUI_DOCK_PANEL_REGION_COUNT; ++i ) {
		if ( !xLayoutNodeGetResult(pData->pLayoutContext, pData->arrRegionLayoutAreas[i], &tResult) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( i == XUI_DOCK_PANEL_REGION_DOCUMENT || __xuiDockRegionHasContent(pData, i) ) {
			pData->arrRegions[i].tRect = __xuiDockRect(tResult.rect.x, tResult.rect.y, tResult.rect.width, tResult.rect.height);
		} else {
			pData->arrRegions[i].tRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
		}
		if ( pData->arrRegions[i].iRootNode >= 0 ) {
			iRet = __xuiDockApplyLayoutNode(pData, pData->arrRegions[i].iRootNode);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	for ( i = 0; i < 4; ++i ) {
		int iRegion = i + 1;
		if ( __xuiDockRegionHasContent(pData, iRegion) ) {
			if ( !xLayoutNodeGetResult(pData->pLayoutContext, pData->arrRegionLayoutSplitters[i], &tResult) ) return XUI_ERROR_INVALID_ARGUMENT;
			pData->arrRegions[iRegion].tSplitterRect = __xuiDockRect(tResult.rect.x, tResult.rect.y, tResult.rect.width, tResult.rect.height);
		} else {
			pData->arrRegions[iRegion].tSplitterRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
		}
	}
	pData->arrRegions[XUI_DOCK_PANEL_REGION_DOCUMENT].tSplitterRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	return XUI_OK;
}

static float __xuiDockAutoHideExpandWidth(const xui_dock_window_slot_t* pWin, xui_rect_t r, float strip)
{
	float room = __xuiDockMax(0.0f, r.fW - strip);
	float target = ((pWin != NULL) && (pWin->tLastDockRect.fW > 0.0f)) ? pWin->tLastDockRect.fW : r.fW * 0.33f;
	float minSize = (pWin != NULL) ? pWin->fMinWidth : 160.0f;
	float maxSize;
	if ( room <= 0.0f ) return 0.0f;
	maxSize = __xuiDockMax(minSize, room - 8.0f);
	return __xuiDockMin(__xuiDockClamp(target, minSize, maxSize), room);
}

static float __xuiDockAutoHideExpandHeight(const xui_dock_window_slot_t* pWin, xui_rect_t r, float strip)
{
	float room = __xuiDockMax(0.0f, r.fH - strip);
	float target = ((pWin != NULL) && (pWin->tLastDockRect.fH > 0.0f)) ? pWin->tLastDockRect.fH : r.fH * 0.36f;
	float minSize = (pWin != NULL) ? pWin->fMinHeight : 120.0f;
	float maxSize;
	if ( room <= 0.0f ) return 0.0f;
	maxSize = __xuiDockMax(minSize, room - 8.0f);
	return __xuiDockMin(__xuiDockClamp(target, minSize, maxSize), room);
}

static int __xuiDockHasAutoHideRegion(const xui_dock_panel_data_t* pData, int iRegion)
{
	int i;
	if ( pData == NULL ) return 0;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		const xui_dock_window_slot_t* w = &pData->arrWindows[i];
		if ( w->bUsed && w->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE &&
		     __xuiDockWindowAutoHideRegion(w) == iRegion ) {
			return 1;
		}
	}
	return 0;
}

static xui_rect_t __xuiDockAutoHideContentRect(const xui_dock_panel_data_t* pData, xui_rect_t r)
{
	float s;
	float take;
	float x = r.fX, y = r.fY, w = r.fW, h = r.fH;
	if ( pData == NULL ) return r;
	s = __xuiDockMax(0.0f, pData->tMetrics.fAutoHideStripSize);
	if ( __xuiDockHasAutoHideRegion(pData, XUI_DOCK_PANEL_REGION_LEFT) ) {
		take = __xuiDockMin(s, w);
		x += take;
		w -= take;
	}
	if ( __xuiDockHasAutoHideRegion(pData, XUI_DOCK_PANEL_REGION_RIGHT) ) {
		take = __xuiDockMin(s, w);
		w -= take;
	}
	if ( __xuiDockHasAutoHideRegion(pData, XUI_DOCK_PANEL_REGION_TOP) ) {
		take = __xuiDockMin(s, h);
		y += take;
		h -= take;
	}
	if ( __xuiDockHasAutoHideRegion(pData, XUI_DOCK_PANEL_REGION_BOTTOM) ) {
		take = __xuiDockMin(s, h);
		h -= take;
	}
	return __xuiDockRect(x, y, w, h);
}

static void __xuiDockLayoutAutoHide(xui_dock_panel_data_t* pData, xui_rect_t r)
{
	xui_context pContext = xuiWidgetGetContext(pData->pWidget);
	xui_font pFont = __xuiDockResolveFont(pData->pWidget, pData->pFont);
	xui_proxy pProxy = xuiInternalContextGetProxy(pContext);
	float s = pData->tMetrics.fAutoHideStripSize;
	const float labelGap = 3.0f;
	float panel;
	xui_rect_t content = __xuiDockAutoHideContentRect(pData, r);
	float yLeft = content.fY;
	float yRight = content.fY;
	float xTop = content.fX;
	float xBottom = content.fX;
	xui_dock_window_slot_t* pExpand;
	int i;
	pData->tAutoHideExpandRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	pData->tAutoHideExpandClientRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	pData->tAutoHidePinRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	pData->tAutoHideCloseRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		xui_dock_window_slot_t* w = &pData->arrWindows[i];
		int iAutoHideRegion;
		float labelLength;
		w->tAutoHideRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
		if ( !w->bUsed || w->iState != XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) continue;
		iAutoHideRegion = __xuiDockWindowAutoHideRegion(w);
		labelLength = (iAutoHideRegion == XUI_DOCK_PANEL_REGION_LEFT || iAutoHideRegion == XUI_DOCK_PANEL_REGION_RIGHT) ?
			__xuiDockClamp(__xuiDockMeasureTitle(pProxy, pFont, pContext->iDpiGeneration, w) + 34.0f, s, 160.0f) : 118.0f;
		switch ( iAutoHideRegion ) {
		case XUI_DOCK_PANEL_REGION_LEFT:
			w->tAutoHideRect = __xuiDockRect(r.fX, yLeft, s, __xuiDockMin(labelLength, __xuiDockMax(0.0f, content.fY + content.fH - yLeft)));
			yLeft += w->tAutoHideRect.fH + labelGap;
			break;
		case XUI_DOCK_PANEL_REGION_RIGHT:
			w->tAutoHideRect = __xuiDockRect(r.fX + r.fW - s, yRight, s, __xuiDockMin(labelLength, __xuiDockMax(0.0f, content.fY + content.fH - yRight)));
			yRight += w->tAutoHideRect.fH + labelGap;
			break;
		case XUI_DOCK_PANEL_REGION_TOP:
			w->tAutoHideRect = __xuiDockRect(xTop, r.fY, __xuiDockMin(labelLength, __xuiDockMax(0.0f, content.fX + content.fW - xTop)), s);
			xTop += w->tAutoHideRect.fW + labelGap;
			break;
		case XUI_DOCK_PANEL_REGION_BOTTOM:
		default:
			w->tAutoHideRect = __xuiDockRect(xBottom, r.fY + r.fH - s, __xuiDockMin(labelLength, __xuiDockMax(0.0f, content.fX + content.fW - xBottom)), s);
			xBottom += w->tAutoHideRect.fW + labelGap;
			break;
		}
	}
	pExpand = __xuiDockWindowAt(pData, pData->iAutoHideExpandWindow);
	if ( pExpand == NULL || pExpand->iState != XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
		if ( pData->iAutoHideExpandWindow >= 0 ) __xuiDockWatchAutoHideReturnFocus(pData, NULL);
		pData->iAutoHideExpandWindow = -1;
		return;
	}
	switch ( __xuiDockWindowAutoHideRegion(pExpand) ) {
	case XUI_DOCK_PANEL_REGION_LEFT:
		panel = __xuiDockAutoHideExpandWidth(pExpand, content, 0.0f);
		pData->tAutoHideExpandRect = __xuiDockRect(content.fX, content.fY, panel, content.fH);
		break;
	case XUI_DOCK_PANEL_REGION_RIGHT:
		panel = __xuiDockAutoHideExpandWidth(pExpand, content, 0.0f);
		pData->tAutoHideExpandRect = __xuiDockRect(content.fX + content.fW - panel, content.fY, panel, content.fH);
		break;
	case XUI_DOCK_PANEL_REGION_TOP:
		panel = __xuiDockAutoHideExpandHeight(pExpand, content, 0.0f);
		pData->tAutoHideExpandRect = __xuiDockRect(content.fX, content.fY, content.fW, panel);
		break;
	case XUI_DOCK_PANEL_REGION_BOTTOM:
	default:
		panel = __xuiDockAutoHideExpandHeight(pExpand, content, 0.0f);
		pData->tAutoHideExpandRect = __xuiDockRect(content.fX, content.fY + content.fH - panel, content.fW, panel);
		break;
	}
	pData->tAutoHideExpandClientRect = __xuiDockRect(pData->tAutoHideExpandRect.fX + pData->tMetrics.fBorderWidth,
		pData->tAutoHideExpandRect.fY + pData->tMetrics.fCaptionHeight + pData->tMetrics.fBorderWidth,
		__xuiDockMax(0.0f, pData->tAutoHideExpandRect.fW - pData->tMetrics.fBorderWidth * 2.0f),
		__xuiDockMax(0.0f, pData->tAutoHideExpandRect.fH - pData->tMetrics.fCaptionHeight - pData->tMetrics.fBorderWidth * 2.0f));
	pData->tAutoHideCloseRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	pData->tAutoHidePinRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	{
		xui_internal_window_frame_metrics_t metrics;
		xui_internal_window_frame_layout_t layout;
		int buttonIndex = 0;
		__xuiDockWindowFrameMetrics(pExpand, 1, &metrics);
		xuiInternalWindowFrameLayout(pData->tAutoHideExpandRect, &metrics, &layout);
		if ( pExpand->bClosable ) {
			pData->tAutoHideCloseRect = xuiInternalWindowFrameTrailingButton(&layout, &metrics, buttonIndex++);
		}
		if ( pExpand->bDockable ) {
			pData->tAutoHidePinRect = xuiInternalWindowFrameTrailingButton(&layout, &metrics, buttonIndex++);
		}
	}
}

static int __xuiDockWindowLogicallyVisible(xui_dock_panel_data_t* pData, xui_dock_window_slot_t* pWin)
{
	if ( (pData == NULL) || (pWin == NULL) || !pWin->bUsed ) return 0;
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_DOCKED ) {
		xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, pWin->iPane);
		return (pPane != NULL) && (__xuiDockPaneActiveWindow(pPane) == pWin->iWindow);
	}
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_FLOATING ) return 1;
	return pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE
		&& pData->iAutoHideExpandWindow == pWin->iWindow;
}

static int __xuiDockPanelPrepare(xui_widget pWidget, void* pUser)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	int i;
	(void)pUser;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iAutoHideReturnWindow >= 0 ) {
		__xuiDockApplyAutoHideReturnFocus(pWidget, pData);
		if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ) return XUI_OK;
	}
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; ++i ) {
		xui_dock_window_slot_t* pWin = &pData->arrWindows[i];
		int bVisible;
		if ( !pWin->bUsed || pWin->pHostWidget == NULL ) continue;
		bVisible = __xuiDockWindowLogicallyVisible(pData, pWin);
		(void)xuiWidgetSetVisible(pWin->pHostWidget, bVisible);
		if ( pWin->pCloseButtonWidget != NULL ) {
			(void)xuiWidgetSetVisible(pWin->pCloseButtonWidget, bVisible && pWin->bClosable &&
				(pWin->iState == XUI_DOCK_PANEL_WINDOW_FLOATING ||
				 (pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && pData->iAutoHideExpandWindow == pWin->iWindow)));
		}
		if ( pWin->pPinButtonWidget != NULL ) {
			(void)xuiWidgetSetVisible(pWin->pPinButtonWidget, bVisible && pWin->bDockable &&
				pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && pData->iAutoHideExpandWindow == pWin->iWindow);
		}
	}
	if ( pData->pDragOverlayWidget != NULL ) {
		(void)xuiWidgetSetVisible(pData->pDragOverlayWidget, __xuiDockDragVisualActive(pData));
	}
	return XUI_OK;
}

static int __xuiDockArrangeWindowHosts(xui_widget pWidget, xui_dock_panel_data_t* pData)
{
	int i;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		xui_dock_window_slot_t* w = &pData->arrWindows[i];
		xui_rect_t tRect = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
		if ( !w->bUsed ) continue;
		if ( w->iState == XUI_DOCK_PANEL_WINDOW_DOCKED ) {
			xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, w->iPane);
			if ( (pPane != NULL) && __xuiDockRectRenderable(pPane->tRect) ) {
				w->tLastDockRect = pPane->tRect;
			}
			if ( (pPane != NULL) && (__xuiDockPaneActiveWindow(pPane) == w->iWindow) ) {
				w->tRect = pPane->tClientRect;
				tRect = w->tRect;
			}
		} else if ( w->iState == XUI_DOCK_PANEL_WINDOW_FLOATING ) {
			w->tRect = w->tFloatRect;
			tRect = w->tRect;
		} else if ( w->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && pData->iAutoHideExpandWindow == w->iWindow ) {
			w->tRect = pData->tAutoHideExpandRect;
			tRect = w->tRect;
		}
		if ( xuiLayoutArrangeChild(pWidget, w->pHostWidget, tRect) != XUI_OK ) {
			return XUI_ERROR_INVALID_ARGUMENT;
		}
	}
	return XUI_OK;
}

static int __xuiDockArrangeDragOverlay(xui_widget pWidget, xui_dock_panel_data_t* pData, xui_rect_t tRect)
{
	xui_rect_t tWorld;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pDragOverlayWidget == NULL ) return XUI_OK;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tRect.fX += tWorld.fX;
	tRect.fY += tWorld.fY;
	return xuiWidgetSetRect(pData->pDragOverlayWidget, xuiInternalSnapRect(tRect));
}

static int __xuiDockPanelLayoutChildren(xui_widget pWidget, xui_rect_t tRect, void* pUser)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_rect_t tDockRect;
	int iRet;
	(void)pUser;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	tRect = xuiInternalSnapRect(tRect);
	tDockRect = __xuiDockAutoHideContentRect(pData, tRect);
	iRet = __xuiDockLayoutRegions(pData, tDockRect);
	if ( iRet != XUI_OK ) return iRet;
	__xuiDockLayoutAutoHide(pData, tRect);
	iRet = __xuiDockArrangeWindowHosts(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiDockArrangeDragOverlay(pWidget, pData, tRect);
}

static int __xuiDockPanelLayoutComplete(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_proxy pProxy;
	xui_font pFont;
	int i;
	(void)tContentRect;
	(void)pUser;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	pFont = __xuiDockResolveFont(pWidget, pData->pFont);
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; ++i ) {
		xui_dock_window_slot_t* pWin = &pData->arrWindows[i];
		if ( !pWin->bUsed || pWin->pHostWidget == NULL ) continue;
		if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
			(void)__xuiDockPrepareAutoHideLabel(pProxy, pFont, pWin);
		}
		__xuiDockSetHostLayer(pWin);
		(void)xuiWidgetInvalidate(pWin->pHostWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( pData->pDragOverlayWidget != NULL ) {
		(void)xuiWidgetSetHitTestVisible(pData->pDragOverlayWidget, 0);
		(void)xuiWidgetSetLayer(pData->pDragOverlayWidget, XUI_LAYER_DRAG, XUI_WINDOW_Z_TOPMOST + 200);
	}
	__xuiDockRefreshHostInputOrder(pData);
	return __xuiDockApplyPendingFocus(pWidget, pData);
}

static int __xuiDockHitLocal(xui_dock_panel_data_t* pData, float x, float y, xui_dock_hit_t* hit)
{
	int i;
	if ( hit != NULL ) {
		memset(hit, 0, sizeof(*hit));
		hit->iSize = sizeof(*hit);
		hit->iType = XUI_DOCK_PANEL_HIT_NONE;
		hit->iWindow = -1;
		hit->iPane = -1;
		hit->iNode = -1;
		hit->iRegion = -1;
	}
	if ( pData->iAutoHideExpandWindow >= 0 && __xuiDockRectContains(pData->tAutoHideExpandRect, x, y) ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pData->iAutoHideExpandWindow);
		if ( w != NULL && __xuiDockRectContains(pData->tAutoHideCloseRect, x, y) ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_AUTO_HIDE_CLOSE;
				hit->iWindow = w->iWindow;
				hit->iRegion = __xuiDockWindowAutoHideRegion(w);
				hit->tRect = pData->tAutoHideCloseRect;
			}
			return 1;
		}
		if ( w != NULL && __xuiDockRectContains(pData->tAutoHidePinRect, x, y) ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_AUTO_HIDE_PIN;
				hit->iWindow = w->iWindow;
				hit->iRegion = __xuiDockWindowAutoHideRegion(w);
				hit->tRect = pData->tAutoHidePinRect;
			}
			return 1;
		}
		if ( w != NULL && __xuiDockRectContains(__xuiDockRect(pData->tAutoHideExpandRect.fX, pData->tAutoHideExpandRect.fY, pData->tAutoHideExpandRect.fW, pData->tMetrics.fCaptionHeight), x, y) ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_AUTO_HIDE_PANEL;
				hit->iWindow = w->iWindow;
				hit->iRegion = __xuiDockWindowAutoHideRegion(w);
				hit->tRect = pData->tAutoHideExpandRect;
			}
			return 1;
		}
		/* The overlay client and resize grip belong to the host, not obscured dock chrome. */
		return 0;
	}
	for ( i = 0; i < XUI_DOCK_PANEL_REGION_COUNT; i++ ) {
		xui_dock_region_slot_t* r = &pData->arrRegions[i];
		xui_rect_t tHitRect;
		if ( !__xuiDockRegionIsSide(i) || !__xuiDockRegionHasContent(pData, i) ) continue;
		tHitRect = __xuiDockSplitterHitRect(pData, r->tSplitterRect,
			(i == XUI_DOCK_PANEL_REGION_LEFT || i == XUI_DOCK_PANEL_REGION_RIGHT) ?
			XUI_DOCK_ORIENTATION_VERTICAL : XUI_DOCK_ORIENTATION_HORIZONTAL);
		if ( __xuiDockRectContains(tHitRect, x, y) && r->tSplitterRect.fW > 0.0f && r->tSplitterRect.fH > 0.0f ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_SPLITTER;
				hit->iNode = -1;
				hit->iRegion = i;
				hit->tRect = r->tSplitterRect;
			}
			return 1;
		}
	}
	for ( i = 0; i < XUI_DOCK_PANEL_NODE_CAPACITY; i++ ) {
		xui_dock_node_slot_t* n = &pData->arrNodes[i];
		xui_rect_t tHitRect;
		if ( !n->bUsed || n->iType != XUI_DOCK_NODE_SPLIT ) continue;
		tHitRect = __xuiDockSplitterHitRect(pData, n->tSplitterRect, n->iOrientation);
		if ( __xuiDockRectContains(tHitRect, x, y) ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_SPLITTER;
				hit->iNode = i;
				hit->tRect = n->tSplitterRect;
			}
			return 1;
		}
	}
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		xui_dock_window_slot_t* w = &pData->arrWindows[i];
		if ( w->bUsed && w->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && __xuiDockRectContains(w->tAutoHideRect, x, y) ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_AUTO_HIDE;
				hit->iWindow = i;
				hit->iRegion = __xuiDockWindowAutoHideRegion(w);
				hit->tRect = w->tAutoHideRect;
			}
			return 1;
		}
	}
	for ( i = 0; i < XUI_DOCK_PANEL_PANE_CAPACITY; i++ ) {
		xui_dock_pane_slot_t* p = &pData->arrPanes[i];
		int j;
		if ( !p->bUsed ) continue;
		if ( __xuiDockRectContains(p->tCloseRect, x, y) && p->tCloseRect.fW > 0.0f ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_PANE_CLOSE;
				hit->iPane = i;
				hit->iWindow = __xuiDockPaneActiveWindow(p);
				hit->iRegion = p->iRegion;
				hit->tRect = p->tCloseRect;
			}
			return 1;
		}
		if ( __xuiDockRectContains(p->tPinRect, x, y) && p->tPinRect.fW > 0.0f ) {
			if ( !__xuiDockPaneCanAutoHide(pData, p) ) return 1;
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_PANE_PIN;
				hit->iPane = i;
				hit->iWindow = __xuiDockPaneActiveWindow(p);
				hit->iRegion = p->iRegion;
				hit->tRect = p->tPinRect;
			}
			return 1;
		}
		if ( __xuiDockRectContains(p->tOptionRect, x, y) && p->tOptionRect.fW > 0.0f ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_PANE_OPTION;
				hit->iPane = i;
				hit->iWindow = __xuiDockPaneActiveWindow(p);
				hit->iRegion = p->iRegion;
				hit->tRect = p->tOptionRect;
			}
			return 1;
		}
		if ( p->bOverflow && __xuiDockRectContains(p->tOverflowRect, x, y) && p->tOverflowRect.fW > 0.0f ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_PANE_OVERFLOW;
				hit->iPane = i;
				hit->iWindow = __xuiDockPaneActiveWindow(p);
				hit->iRegion = p->iRegion;
				hit->tRect = p->tOverflowRect;
			}
			return 1;
		}
		if ( __xuiDockRectContains(p->tScrollBackwardRect, x, y) &&
		     p->tScrollBackwardRect.fW > 0.0f ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_PANE_SCROLL_BACKWARD;
				hit->iPane = i;
				hit->iWindow = __xuiDockPaneActiveWindow(p);
				hit->iRegion = p->iRegion;
				hit->tRect = p->tScrollBackwardRect;
			}
			return 1;
		}
		if ( __xuiDockRectContains(p->tScrollForwardRect, x, y) &&
		     p->tScrollForwardRect.fW > 0.0f ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_PANE_SCROLL_FORWARD;
				hit->iPane = i;
				hit->iWindow = __xuiDockPaneActiveWindow(p);
				hit->iRegion = p->iRegion;
				hit->tRect = p->tScrollForwardRect;
			}
			return 1;
		}
		for ( j = 0; j < p->iWindowCount; j++ ) {
			int widx = p->arrWindows[j];
			xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, widx);
			if ( (w != NULL) && __xuiDockRectContains(w->tTabCloseRect, x, y) && w->tTabCloseRect.fW > 0.0f ) {
				if ( hit != NULL ) {
					hit->iType = XUI_DOCK_PANEL_HIT_PANE_TAB_CLOSE;
					hit->iPane = i;
					hit->iWindow = widx;
					hit->iRegion = p->iRegion;
					hit->tRect = w->tTabCloseRect;
				}
				return 1;
			}
			if ( (w != NULL) && __xuiDockRectContains(w->tTabRect, x, y) ) {
				if ( hit != NULL ) {
					hit->iType = XUI_DOCK_PANEL_HIT_PANE_TAB;
					hit->iPane = i;
					hit->iWindow = widx;
					hit->iRegion = p->iRegion;
					hit->tRect = w->tTabRect;
				}
				return 1;
			}
		}
		if ( __xuiDockRectContains(p->tCaptionRect, x, y) ) {
			if ( hit != NULL ) {
				hit->iType = XUI_DOCK_PANEL_HIT_PANE_CAPTION;
				hit->iPane = i;
				hit->iWindow = __xuiDockPaneActiveWindow(p);
				hit->iRegion = p->iRegion;
				hit->tRect = p->tCaptionRect;
			}
			return 1;
		}
	}
	return 0;
}

static int __xuiDockTooltipFill(xui_tooltip_desc_t* pDesc, const char* sText)
{
	if ( (pDesc == NULL) || (sText == NULL) || (sText[0] == '\0') ) return 0;
	memset(pDesc, 0, sizeof(*pDesc));
	pDesc->iSize = sizeof(*pDesc);
	pDesc->iType = XUI_TOOLTIP_TEXT;
	pDesc->sText = sText;
	pDesc->iAnchor = XUI_TOOLTIP_ANCHOR_CURSOR;
	pDesc->fOffsetX = 8.0f;
	pDesc->fOffsetY = 10.0f;
	pDesc->fDelay = 0.0f;
	pDesc->bFollowCursor = 1;
	return 1;
}

static int __xuiDockTooltipResolve(xui_context pContext, xui_widget pWidget, xui_tooltip_desc_t* pDesc, void* pUser)
{
	xui_dock_panel_data_t* pData;
	xui_dock_window_slot_t* pWin;
	xui_dock_hit_t tHit;
	xui_rect_t tWorld;
	const char* sText;
	float lx;
	float ly;
	(void)pUser;
	if ( (pContext == NULL) || (pWidget == NULL) || (pDesc == NULL) ) return 0;
	pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return 0;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	lx = pContext->fTooltipMouseX - tWorld.fX;
	ly = pContext->fTooltipMouseY - tWorld.fY;
	if ( !__xuiDockHitLocal(pData, lx, ly, &tHit) ) return 0;
	sText = NULL;
	pWin = __xuiDockWindowAt(pData, tHit.iWindow);
	switch ( tHit.iType ) {
	case XUI_DOCK_PANEL_HIT_PANE_TAB:
	case XUI_DOCK_PANEL_HIT_PANE_CAPTION:
		sText = (pWin != NULL) ? pWin->sTitle : NULL;
		break;
	case XUI_DOCK_PANEL_HIT_PANE_TAB_CLOSE:
	case XUI_DOCK_PANEL_HIT_PANE_CLOSE:
	case XUI_DOCK_PANEL_HIT_AUTO_HIDE_CLOSE:
		sText = __xuiDockTooltipTextForId(pContext, pData, XUI_DOCK_PANEL_TOOLTIP_CLOSE);
		break;
	case XUI_DOCK_PANEL_HIT_PANE_PIN:
		sText = __xuiDockTooltipTextForId(pContext, pData, XUI_DOCK_PANEL_TOOLTIP_AUTO_HIDE);
		break;
	case XUI_DOCK_PANEL_HIT_PANE_OPTION:
		sText = __xuiDockTooltipTextForId(pContext, pData, XUI_DOCK_PANEL_TOOLTIP_OPTIONS);
		break;
	case XUI_DOCK_PANEL_HIT_PANE_OVERFLOW:
		sText = __xuiDockTooltipTextForId(pContext, pData, XUI_DOCK_PANEL_TOOLTIP_MORE_TABS);
		break;
	case XUI_DOCK_PANEL_HIT_AUTO_HIDE_PIN:
		sText = __xuiDockTooltipTextForId(pContext, pData, XUI_DOCK_PANEL_TOOLTIP_DOCK);
		break;
	default:
		break;
	}
	return __xuiDockTooltipFill(pDesc, sText);
}

static int __xuiDockCloseWindow(xui_widget pWidget, xui_dock_panel_data_t* pData, int iWindow)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	xui_dock_window_close_proc onClose;
	uint64_t iGeneration;
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !w->bClosable ) return XUI_OK;
	onClose = pData->onClose;
	iGeneration = pData->iModelGeneration;
	if ( onClose != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onClose, xui_dock_window_close_proc, pData->pCloseUser, pWidget, iWindow);
		if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ||
		     pData->iModelGeneration != iGeneration ||
		     __xuiDockWindowAt(pData, iWindow) != w ) {
			return XUI_OK;
		}
	}
	return xuiDockPanelHideWindow(pWidget, iWindow);
}

static int __xuiDockPaneClosableCount(xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane, int iExceptWindow)
{
	int count;
	int i;
	if ( (pData == NULL) || (pPane == NULL) ) return 0;
	count = 0;
	for ( i = 0; i < pPane->iWindowCount; i++ ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pPane->arrWindows[i]);
		if ( (w != NULL) && (w->iWindow != iExceptWindow) && w->bClosable ) count++;
	}
	return count;
}

static int __xuiDockClosePaneWindows(xui_widget pWidget, xui_dock_panel_data_t* pData, int iPane, int iExceptWindow)
{
	xui_dock_pane_slot_t* pPane;
	int arrClose[XUI_DOCK_PANEL_PANE_WINDOW_CAPACITY];
	int arrLastIndex[XUI_DOCK_PANEL_PANE_WINDOW_CAPACITY];
	int count;
	int i;
	int ret;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pPane = __xuiDockPaneAt(pData, iPane);
	if ( pPane == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	count = 0;
	for ( i = 0; i < pPane->iWindowCount && count < XUI_DOCK_PANEL_PANE_WINDOW_CAPACITY; i++ ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pPane->arrWindows[i]);
		if ( (w != NULL) && (w->iWindow != iExceptWindow) && w->bClosable ) {
			arrClose[count] = w->iWindow;
			arrLastIndex[count] = i;
			count++;
		}
	}
	for ( i = 0; i < count; i++ ) {
		ret = __xuiDockCloseWindow(pWidget, pData, arrClose[i]);
		if ( ret != XUI_OK ) return ret;
		if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ) return XUI_OK;
		{
			xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, arrClose[i]);
			if ( w != NULL ) w->iLastTabIndex = arrLastIndex[i];
		}
	}
	return XUI_OK;
}

static xui_menu_item_t __xuiDockMenuItem(const char* sText, int iType, uint32_t iState, int iValue)
{
	xui_menu_item_t item;
	memset(&item, 0, sizeof(item));
	item.sText = sText;
	item.iType = iType;
	item.iState = iState;
	item.iValue = iValue;
	return item;
}

static int __xuiDockMenuTitleIndexForCommand(int iCommand)
{
	switch ( iCommand ) {
	case XUI_DOCK_PANEL_MENU_FLOAT: return 0;
	case XUI_DOCK_PANEL_MENU_AUTO_HIDE: return 1;
	case XUI_DOCK_PANEL_MENU_CLOSE: return 2;
	case XUI_DOCK_PANEL_MENU_CLOSE_OTHERS: return 3;
	case XUI_DOCK_PANEL_MENU_CLOSE_ALL: return 4;
	default: return -1;
	}
}

static int __xuiDockMenuTitleTranslationForCommand(int iCommand)
{
	switch ( iCommand ) {
	case XUI_DOCK_PANEL_MENU_FLOAT: return XUI_TR_DOCK_FLOAT;
	case XUI_DOCK_PANEL_MENU_AUTO_HIDE: return XUI_TR_DOCK_AUTO_HIDE;
	case XUI_DOCK_PANEL_MENU_CLOSE: return XUI_TR_DOCK_CLOSE;
	case XUI_DOCK_PANEL_MENU_CLOSE_OTHERS: return XUI_TR_DOCK_CLOSE_OTHERS;
	case XUI_DOCK_PANEL_MENU_CLOSE_ALL: return XUI_TR_DOCK_CLOSE_ALL;
	default: return 0;
	}
}

static const char* __xuiDockMenuTitleForCommand(xui_widget pWidget, xui_dock_panel_data_t* pData, int iCommand)
{
	xui_context pContext;
	int iIndex;
	int iTranslation;

	if ( pData == NULL ) return "";
	iIndex = __xuiDockMenuTitleIndexForCommand(iCommand);
	if ( iIndex < 0 || iIndex >= XUI_DOCK_PANEL_MENU_TITLE_COUNT ) return "";
	if ( pData->arrMenuTitle[iIndex] != NULL ) return pData->arrMenuTitle[iIndex];
	pContext = (pWidget != NULL) ? xuiWidgetGetContext(pWidget) : NULL;
	iTranslation = __xuiDockMenuTitleTranslationForCommand(iCommand);
	return (iTranslation != 0) ? xuiTranslate(pContext, iTranslation) : "";
}

static int __xuiDockTooltipTextIndexForId(int iTooltip)
{
	switch ( iTooltip ) {
	case XUI_DOCK_PANEL_TOOLTIP_CLOSE: return 0;
	case XUI_DOCK_PANEL_TOOLTIP_AUTO_HIDE: return 1;
	case XUI_DOCK_PANEL_TOOLTIP_OPTIONS: return 2;
	case XUI_DOCK_PANEL_TOOLTIP_MORE_TABS: return 3;
	case XUI_DOCK_PANEL_TOOLTIP_DOCK: return 4;
	default: return -1;
	}
}

static int __xuiDockTooltipTextTranslationForId(int iTooltip)
{
	switch ( iTooltip ) {
	case XUI_DOCK_PANEL_TOOLTIP_CLOSE: return XUI_TR_DOCK_CLOSE;
	case XUI_DOCK_PANEL_TOOLTIP_AUTO_HIDE: return XUI_TR_DOCK_AUTO_HIDE;
	case XUI_DOCK_PANEL_TOOLTIP_OPTIONS: return XUI_TR_DOCK_OPTIONS;
	case XUI_DOCK_PANEL_TOOLTIP_MORE_TABS: return XUI_TR_DOCK_MORE_TABS;
	case XUI_DOCK_PANEL_TOOLTIP_DOCK: return XUI_TR_DOCK_DOCK;
	default: return 0;
	}
}

static const char* __xuiDockTooltipTextForId(xui_context pContext, xui_dock_panel_data_t* pData, int iTooltip)
{
	int iIndex;
	int iTranslation;

	if ( pData == NULL ) return "";
	iIndex = __xuiDockTooltipTextIndexForId(iTooltip);
	if ( iIndex < 0 || iIndex >= XUI_DOCK_PANEL_TOOLTIP_TEXT_COUNT ) return "";
	if ( pData->arrTooltipText[iIndex] != NULL ) return pData->arrTooltipText[iIndex];
	iTranslation = __xuiDockTooltipTextTranslationForId(iTooltip);
	return (iTranslation != 0) ? xuiTranslate(pContext, iTranslation) : "";
}

static int __xuiDockMenuOpenAtLocal(xui_widget pWidget, xui_widget pMenu, xui_rect_t tLocal)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_rect_t world;
	int iRet;
	if ( (pData == NULL) || (pMenu == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiDockSyncMenuFonts(pData, __xuiDockResolveFont(pWidget, pData->pFont), 0);
	if ( iRet != XUI_OK ) return iRet;
	world = xuiWidgetGetWorldRect(pWidget);
	return xuiMenuOpenAt(pMenu, pWidget, world.fX + tLocal.fX, world.fY + tLocal.fY + tLocal.fH);
}

static void __xuiDockMenuSelect(xui_widget pMenu, int iIndex, int iValue, void* pUser)
{
	xui_widget pWidget = (xui_widget)pUser;
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_pane_slot_t* pPane;
	xui_dock_window_slot_t* pWin;
	xui_rect_t tFloat;
	int iWindow;
	(void)pMenu;
	(void)iIndex;
	if ( pData == NULL ) return;
	pPane = __xuiDockPaneAt(pData, pData->iMenuPane);
	if ( pPane == NULL ) return;
	if ( iValue >= XUI_DOCK_PANEL_MENU_WINDOW_BASE ) {
		(void)xuiDockPanelSetPaneActiveWindow(pWidget, pPane->iPane, iValue - XUI_DOCK_PANEL_MENU_WINDOW_BASE);
		return;
	}
	iWindow = __xuiDockPaneActiveWindow(pPane);
	pWin = __xuiDockWindowAt(pData, iWindow);
	if ( pWin == NULL ) return;
	switch ( iValue ) {
	case XUI_DOCK_PANEL_MENU_FLOAT:
		if ( !pWin->bDockable ) break;
		tFloat = pPane->tRect;
		tFloat.fX += 28.0f;
		tFloat.fY += 28.0f;
		tFloat.fW = __xuiDockMax(180.0f, __xuiDockMin(320.0f, tFloat.fW));
		tFloat.fH = __xuiDockMax(120.0f, __xuiDockMin(220.0f, tFloat.fH));
		(void)xuiDockPanelFloatWindow(pWidget, iWindow, tFloat);
		break;
	case XUI_DOCK_PANEL_MENU_AUTO_HIDE:
		(void)xuiDockPanelAutoHideWindow(pWidget, iWindow);
		break;
	case XUI_DOCK_PANEL_MENU_CLOSE:
		(void)__xuiDockCloseWindow(pWidget, pData, iWindow);
		break;
	case XUI_DOCK_PANEL_MENU_CLOSE_OTHERS:
		(void)__xuiDockClosePaneWindows(pWidget, pData, pPane->iPane, iWindow);
		break;
	case XUI_DOCK_PANEL_MENU_CLOSE_ALL:
		(void)__xuiDockClosePaneWindows(pWidget, pData, pPane->iPane, -1);
		break;
	default:
		break;
	}
}

static int __xuiDockBuildPaneMenu(xui_widget pWidget, xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane)
{
	xui_menu_item_t arrItems[XUI_MENU_ITEM_CAPACITY];
	xui_dock_window_slot_t* pActive;
	uint32_t enabled = XUI_MENU_ITEM_ENABLED;
	int activeWindow;
	int closableOthers;
	int activeClosable;
	int canAutoHide;
	int count;
	int i;
	if ( (pWidget == NULL) || (pData == NULL) || (pPane == NULL) || (pData->pOptionMenu == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(arrItems, 0, sizeof(arrItems));
	count = 0;
	activeWindow = __xuiDockPaneActiveWindow(pPane);
	for ( i = 0; i < pPane->iWindowCount && count < XUI_MENU_ITEM_CAPACITY - 7; i++ ) {
		xui_dock_window_slot_t* pWin = __xuiDockWindowAt(pData, pPane->arrWindows[i]);
		if ( pWin == NULL ) continue;
		arrItems[count++] = __xuiDockMenuItem(pWin->sTitle, XUI_MENU_ITEM_RADIO,
			enabled | ((pWin->iWindow == activeWindow) ? XUI_MENU_ITEM_CHECKED : 0u),
			XUI_DOCK_PANEL_MENU_WINDOW_BASE + pWin->iWindow);
	}
	if ( count < XUI_MENU_ITEM_CAPACITY ) {
		arrItems[count++] = __xuiDockMenuItem(NULL, XUI_MENU_ITEM_SEPARATOR, 0u, 0);
	}
	pActive = __xuiDockWindowAt(pData, activeWindow);
	activeClosable = (pActive != NULL && pActive->bClosable) ? 1 : 0;
	canAutoHide = __xuiDockPaneCanAutoHide(pData, pPane);
	closableOthers = __xuiDockPaneClosableCount(pData, pPane, activeWindow);
	if ( count < XUI_MENU_ITEM_CAPACITY ) {
		arrItems[count++] = __xuiDockMenuItem(__xuiDockMenuTitleForCommand(pWidget, pData, XUI_DOCK_PANEL_MENU_FLOAT), XUI_MENU_ITEM_NORMAL, (pActive != NULL && pActive->bDockable) ? enabled : 0u, XUI_DOCK_PANEL_MENU_FLOAT);
	}
	if ( count < XUI_MENU_ITEM_CAPACITY ) {
		arrItems[count++] = __xuiDockMenuItem(__xuiDockMenuTitleForCommand(pWidget, pData, XUI_DOCK_PANEL_MENU_AUTO_HIDE), XUI_MENU_ITEM_NORMAL, canAutoHide ? enabled : 0u, XUI_DOCK_PANEL_MENU_AUTO_HIDE);
	}
	if ( count < XUI_MENU_ITEM_CAPACITY ) {
		arrItems[count++] = __xuiDockMenuItem(__xuiDockMenuTitleForCommand(pWidget, pData, XUI_DOCK_PANEL_MENU_CLOSE), XUI_MENU_ITEM_NORMAL, activeClosable ? (enabled | XUI_MENU_ITEM_DANGER) : 0u, XUI_DOCK_PANEL_MENU_CLOSE);
	}
	if ( count < XUI_MENU_ITEM_CAPACITY ) {
		arrItems[count++] = __xuiDockMenuItem(__xuiDockMenuTitleForCommand(pWidget, pData, XUI_DOCK_PANEL_MENU_CLOSE_OTHERS), XUI_MENU_ITEM_NORMAL, (closableOthers > 0) ? enabled : 0u, XUI_DOCK_PANEL_MENU_CLOSE_OTHERS);
	}
	if ( count < XUI_MENU_ITEM_CAPACITY ) {
		arrItems[count++] = __xuiDockMenuItem(__xuiDockMenuTitleForCommand(pWidget, pData, XUI_DOCK_PANEL_MENU_CLOSE_ALL), XUI_MENU_ITEM_NORMAL, (activeClosable || closableOthers > 0) ? (enabled | XUI_MENU_ITEM_DANGER) : 0u, XUI_DOCK_PANEL_MENU_CLOSE_ALL);
	}
	(void)pWidget;
	return xuiMenuSetItems(pData->pOptionMenu, arrItems, count);
}

static int __xuiDockBuildOverflowMenu(xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane)
{
	xui_menu_item_t arrItems[XUI_MENU_ITEM_CAPACITY];
	int activeWindow;
	int count;
	int i;
	if ( (pData == NULL) || (pPane == NULL) || (pData->pOverflowMenu == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(arrItems, 0, sizeof(arrItems));
	activeWindow = __xuiDockPaneActiveWindow(pPane);
	count = 0;
	for ( i = 0; i < pPane->iWindowCount && count < XUI_MENU_ITEM_CAPACITY; i++ ) {
		xui_dock_window_slot_t* pWin = __xuiDockWindowAt(pData, pPane->arrWindows[i]);
		if ( pWin == NULL ) continue;
		arrItems[count++] = __xuiDockMenuItem(pWin->sTitle, XUI_MENU_ITEM_RADIO,
			XUI_MENU_ITEM_ENABLED | ((pWin->iWindow == activeWindow) ? XUI_MENU_ITEM_CHECKED : 0u),
			XUI_DOCK_PANEL_MENU_WINDOW_BASE + pWin->iWindow);
	}
	return xuiMenuSetItems(pData->pOverflowMenu, arrItems, count);
}

static int __xuiDockOpenPaneMenu(xui_widget pWidget, xui_dock_panel_data_t* pData, int iPane)
{
	xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, iPane);
	xui_rect_t anchor;
	int ret;
	if ( (pWidget == NULL) || (pData == NULL) || (pPane == NULL) || (pData->pOptionMenu == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	ret = __xuiDockBuildPaneMenu(pWidget, pData, pPane);
	if ( ret != XUI_OK ) return ret;
	pData->iMenuPane = iPane;
	anchor = (pPane->tOptionRect.fW > 0.0f) ? pPane->tOptionRect : __xuiDockRect(pPane->tRect.fX + 6.0f, pPane->tRect.fY + 6.0f, 1.0f, pData->tMetrics.fCaptionHeight);
	return __xuiDockMenuOpenAtLocal(pWidget, pData->pOptionMenu, anchor);
}

static int __xuiDockOpenOverflowMenu(xui_widget pWidget, xui_dock_panel_data_t* pData, int iPane)
{
	xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, iPane);
	xui_rect_t anchor;
	int ret;
	if ( (pWidget == NULL) || (pData == NULL) || (pPane == NULL) || (pData->pOverflowMenu == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	ret = __xuiDockBuildOverflowMenu(pData, pPane);
	if ( ret != XUI_OK ) return ret;
	pData->iMenuPane = iPane;
	anchor = (pPane->tOverflowRect.fW > 0.0f) ? pPane->tOverflowRect : pPane->tTabStripRect;
	return __xuiDockMenuOpenAtLocal(pWidget, pData->pOverflowMenu, anchor);
}

static xui_rect_t __xuiDockDockedDragFloatRect(xui_dock_window_slot_t* pWin, float lx, float ly)
{
	xui_rect_t r;
	float w;
	float h;
	if ( pWin == NULL ) return __xuiDockRect(lx - 48.0f, ly - 12.0f, 220.0f, 150.0f);
	r = pWin->tRect;
	if ( r.fW <= 0.0f || r.fH <= 0.0f ) r = pWin->tFloatRect;
	w = __xuiDockClamp((r.fW > 0.0f) ? r.fW : 220.0f, 180.0f, 360.0f);
	h = __xuiDockClamp((r.fH > 0.0f) ? r.fH : 150.0f, 120.0f, 240.0f);
	return __xuiDockRect(lx - __xuiDockMin(72.0f, w * 0.35f), ly - 12.0f, w, h);
}

static int __xuiDockBeginWindowDrag(xui_widget pWidget, xui_dock_panel_data_t* pData,
	int iPane, int iWindow, float lx, float ly, const xui_event_t* pEvent)
{
	xui_dock_window_slot_t* pWin;
	int iRet;
	if ( (pWidget == NULL) || (pData == NULL) || (iWindow < 0) ) return XUI_OK;
	pWin = __xuiDockWindowAt(pData, iWindow);
	if ( (pWin == NULL) || !pWin->bDockable ||
	     (pWin->iState != XUI_DOCK_PANEL_WINDOW_DOCKED && pWin->iState != XUI_DOCK_PANEL_WINDOW_AUTO_HIDE) ) return XUI_OK;
	iRet = __xuiDockBeginPointerInteraction(pData, pWidget, pEvent);
	if ( iRet != XUI_OK ) return iRet;
	pData->iDragType = XUI_DOCK_DRAG_DOCKED;
	pData->iDragNode = -1;
	pData->iDragRegion = -1;
	pData->iDragPane = iPane;
	pData->iDragWindow = iWindow;
	pData->iDragSourceIndex = __xuiDockPaneIndexOfWindow(__xuiDockPaneAt(pData, iPane), iWindow);
	pData->iDragInsertIndex = -1;
	pData->iDragSide = 0;
	pData->bDragFloating = 0;
	pData->fDragStartX = lx;
	pData->fDragStartY = ly;
	pData->tDragStartRect = __xuiDockDockedDragFloatRect(pWin, lx, ly);
	(void)__xuiDockSetDragPreview(pWidget, pData, NULL);
	return XUI_OK;
}

static int __xuiDockWithinWindowDragThreshold(const xui_dock_panel_data_t* pData, float lx, float ly)
{
	return __xuiDockAbs(lx - pData->fDragStartX) < XUI_DOCK_DRAG_THRESHOLD &&
		__xuiDockAbs(ly - pData->fDragStartY) < XUI_DOCK_DRAG_THRESHOLD;
}

static int __xuiDockWidgetIsDescendantOf(xui_widget pWidget, xui_widget pAncestor)
{
	xui_widget pScan;
	if ( (pWidget == NULL) || (pAncestor == NULL) ) return 0;
	for ( pScan = pWidget; pScan != NULL; pScan = xuiWidgetGetParent(pScan) ) {
		if ( pScan == pAncestor ) return 1;
	}
	return 0;
}

static int __xuiDockClientConflicts(const xui_dock_panel_data_t* pData,
	int iWindow, xui_widget pClient)
{
	int i;
	if ( pData == NULL || pClient == NULL ) return 0;
	if ( pClient == pData->pWidget || pClient == pData->pOptionMenu ||
	     pClient == pData->pOverflowMenu || pClient == pData->pDragOverlayWidget ) {
		return 1;
	}
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		const xui_dock_window_slot_t* pWin = &pData->arrWindows[i];
		if ( !pWin->bUsed ) continue;
		if ( pClient == pWin->pHostWidget || pClient == pWin->pCloseButtonWidget ||
		     pClient == pWin->pPinButtonWidget ) {
			return 1;
		}
		if ( i != iWindow && pClient == pWin->pClientWidget ) return 1;
	}
	return 0;
}

static int __xuiDockPointerTargetIsFloatingHost(xui_dock_panel_data_t* pData, xui_widget pTarget)
{
	int i;
	if ( (pData == NULL) || (pTarget == NULL) ) return 0;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		xui_dock_window_slot_t* w = &pData->arrWindows[i];
		if ( !w->bUsed || w->pHostWidget == NULL ) continue;
		if ( w->iState != XUI_DOCK_PANEL_WINDOW_FLOATING &&
		     !(w->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && pData->iAutoHideExpandWindow == w->iWindow) ) {
			continue;
		}
		if ( __xuiDockWidgetIsDescendantOf(pTarget, w->pHostWidget) ) return 1;
	}
	return 0;
}

static xui_dock_pane_slot_t* __xuiDockPaneForTarget(xui_dock_panel_data_t* pData, xui_widget pTarget)
{
	xui_dock_window_slot_t* pWin;
	xui_dock_pane_slot_t* pPane;
	int i;
	if ( pData == NULL ) return NULL;
	if ( pTarget != NULL ) {
		for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
			pWin = &pData->arrWindows[i];
			if ( !pWin->bUsed || pWin->iState != XUI_DOCK_PANEL_WINDOW_DOCKED || pWin->iPane < 0 ) continue;
			if ( pTarget == pWin->pHostWidget || __xuiDockWidgetIsDescendantOf(pTarget, pWin->pHostWidget) ) {
				return __xuiDockPaneAt(pData, pWin->iPane);
			}
		}
	}
	pPane = __xuiDockPaneAt(pData, pData->iHoverPane);
	if ( pPane != NULL ) return pPane;
	for ( i = 0; i < XUI_DOCK_PANEL_PANE_CAPACITY; i++ ) {
		pPane = __xuiDockPaneAt(pData, i);
		if ( pPane != NULL && pPane->iRegion == XUI_DOCK_PANEL_REGION_DOCUMENT && pPane->iWindowCount > 0 ) return pPane;
	}
	for ( i = 0; i < XUI_DOCK_PANEL_PANE_CAPACITY; i++ ) {
		pPane = __xuiDockPaneAt(pData, i);
		if ( pPane != NULL && pPane->iWindowCount > 0 ) return pPane;
	}
	return NULL;
}

static int __xuiDockScrollPaneTabs(xui_widget pWidget,
	xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane, int iDirection)
{
	int iFirst;

	if ( pWidget == NULL || pData == NULL || pPane == NULL ||
	     !pPane->bOverflow || iDirection == 0 ) return XUI_OK;
	iFirst = pPane->iFirstVisibleTab + (iDirection < 0 ? -1 : 1);
	if ( iFirst < 0 ) iFirst = 0;
	if ( iFirst > pPane->iMaxFirstVisibleTab ) iFirst = pPane->iMaxFirstVisibleTab;
	if ( iFirst == pPane->iFirstVisibleTab ) return XUI_OK;
	pPane->iFirstVisibleTab = iFirst;
	pPane->bRevealActiveTab = 0;
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

static void __xuiDockUpdateSplitterDrag(xui_widget pWidget, xui_dock_panel_data_t* pData, float lx, float ly)
{
	const xui_rect_t start = pData->tDragStartRect;
	const int region = pData->iDragRegion;
	const float dx = lx - pData->fDragStartX;
	const float dy = ly - pData->fDragStartY;
	xlayout_rect_t raw = {start.fX, start.fY, start.fW, start.fH};
	pData->fDragPendingValue = pData->fDragStartRatio;
	if ( region >= 0 ) {
		const int bHorizontal = region == XUI_DOCK_PANEL_REGION_LEFT || region == XUI_DOCK_PANEL_REGION_RIGHT;
		const int bFromEnd = region == XUI_DOCK_PANEL_REGION_RIGHT || region == XUI_DOCK_PANEL_REGION_BOTTOM;
		float delta = bHorizontal ? dx : dy;
		if ( bFromEnd ) delta = -delta;
		if ( delta != 0.0f ) {
			raw = __xuiDockLayoutFloatRect(pData, pData->arrRegionLayoutSplitters[region - 1], start);
			pData->fDragPendingValue = __xuiDockClampRegionDragSize(pWidget, pData, region,
				pData->fDragStartRatio + delta);
			delta = pData->fDragPendingValue - pData->fDragStartRatio;
			if ( bFromEnd ) delta = -delta;
			if ( bHorizontal ) raw.x += delta;
			else raw.y += delta;
		}
	} else {
		xui_dock_node_slot_t* n = __xuiDockNodeAt(pData, pData->iDragNode);
		if ( n != NULL ) {
			const int bVertical = n->iOrientation == XUI_DOCK_ORIENTATION_VERTICAL;
			const float delta = bVertical ? dx : dy;
			if ( delta != 0.0f ) {
				raw = __xuiDockLayoutFloatRect(pData, n->iLayoutDivider, start);
				if ( bVertical ) raw.x = __xuiDockClampNodeSplitterStart(pData, n, raw.x + delta, &pData->fDragPendingValue);
				else raw.y = __xuiDockClampNodeSplitterStart(pData, n, raw.y + delta, &pData->fDragPendingValue);
			}
		}
	}
	pData->tDragPendingRect = __xuiDockRect(raw.x, raw.y, raw.width, raw.height);
}

static int __xuiDockPanelEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_dock_panel_data_t* pData;
	xui_dock_hit_t hit;
	xui_rect_t world;
	float lx;
	float ly;
	int left;
	int middle;
	(void)pUser;
	pData = __xuiDockPanelGetData(pWidget);
	if ( (pWidget == NULL) || (pEvent == NULL) || (pData == NULL) ) return XUI_OK;
	if ( pData->tPointerOwner.bActive &&
	     (pEvent->iType == XUI_EVENT_POINTER_DOWN ||
	      pEvent->iType == XUI_EVENT_POINTER_MOVE ||
	      pEvent->iType == XUI_EVENT_POINTER_UP ||
	      pEvent->iType == XUI_EVENT_POINTER_LEAVE) &&
	     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
		return XUI_OK;
	}
	if ( pData->tPointerOwner.bActive && pEvent->iType == XUI_EVENT_CONTEXT_MENU )
		return XUI_OK;
	if ( (pEvent->iType == XUI_EVENT_POINTER_DOWN ||
	      pEvent->iType == XUI_EVENT_POINTER_MOVE ||
	      pEvent->iType == XUI_EVENT_POINTER_UP ||
	      pEvent->iType == XUI_EVENT_POINTER_WHEEL ||
	      pEvent->iType == XUI_EVENT_POINTER_LEAVE ||
	      pEvent->iType == XUI_EVENT_CONTEXT_MENU) &&
	     (pEvent->pTarget != pWidget) &&
	     (pData->pPointerCaptureWidget != pWidget) &&
	     __xuiDockPointerTargetIsFloatingHost(pData, pEvent->pTarget) ) {
		return XUI_OK;
	}
	world = xuiWidgetGetWorldRect(pWidget);
	lx = pEvent->fX - world.fX;
	ly = pEvent->fY - world.fY;
	left = (pEvent->iButton == 0) || (pEvent->iButton == XUI_POINTER_BUTTON_LEFT);
	middle = (pEvent->iButton == XUI_POINTER_BUTTON_MIDDLE);
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_WHEEL:
		if ( __xuiDockHitLocal(pData, lx, ly, &hit) && hit.iPane >= 0 ) {
			xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, hit.iPane);
			float fDelta = pEvent->fWheelX != 0.0f ? pEvent->fWheelX : -pEvent->fWheelY;
			if ( pPane != NULL && pPane->bOverflow && fDelta != 0.0f &&
			     __xuiDockRectContains(pPane->tTabStripRect, lx, ly) ) {
				int iOldFirst = pPane->iFirstVisibleTab;
				(void)__xuiDockScrollPaneTabs(pWidget, pData, pPane,
					fDelta > 0.0f ? 1 : -1);
				if ( iOldFirst != pPane->iFirstVisibleTab ) return XUI_EVENT_DISPATCH_STOP;
			}
		}
		return XUI_OK;
	case XUI_EVENT_CONTEXT_MENU:
	{
		xui_rect_t tAnchor = world;
		float fMenuX;
		float fMenuY;
		int iRet;
		memset(&hit, 0, sizeof(hit));
		hit.iSize = sizeof(hit);
		hit.iType = XUI_DOCK_PANEL_HIT_NONE;
		hit.iWindow = -1;
		hit.iPane = -1;
		hit.iNode = -1;
		hit.iRegion = -1;
		if ( pEvent->iKey == XUI_KEY_CONTEXT_MENU ) {
			int iPane = pData->iHoverPane;
			int i;
			if ( __xuiDockPaneAt(pData, iPane) == NULL ) {
				for ( i = 0; i < XUI_DOCK_PANEL_PANE_CAPACITY; i++ ) {
					if ( pData->arrPanes[i].bUsed && __xuiDockPaneActiveWindow(&pData->arrPanes[i]) >= 0 ) { iPane = i; break; }
				}
			}
			if ( __xuiDockPaneAt(pData, iPane) != NULL ) {
				xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, iPane);
				hit.iType = (pPane->iWindowCount > 1) ? XUI_DOCK_PANEL_HIT_PANE_TAB : XUI_DOCK_PANEL_HIT_PANE_CAPTION;
				hit.iPane = iPane;
				hit.iWindow = __xuiDockPaneActiveWindow(pPane);
				hit.iRegion = pPane->iRegion;
				hit.tRect = (hit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB && hit.iWindow >= 0) ?
					pData->arrWindows[hit.iWindow].tTabRect : pPane->tCaptionRect;
			}
		} else {
			(void)__xuiDockHitLocal(pData, lx, ly, &hit);
		}
		if ( hit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB && hit.iPane >= 0 && hit.iWindow >= 0 ) {
			xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, hit.iPane);
			int iIndex = __xuiDockPaneIndexOfWindow(pPane, hit.iWindow);
			if ( iIndex >= 0 ) (void)__xuiDockPaneSetActiveIndex(pWidget, pData, pPane, iIndex);
			if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		}
		if ( hit.tRect.fW > 0 && hit.tRect.fH > 0 ) {
			tAnchor = hit.tRect;
			tAnchor.fX += world.fX;
			tAnchor.fY += world.fY;
		}
		xuiInternalContextMenuPoint(pEvent, tAnchor, &fMenuX, &fMenuY);
		if ( pData->onContext != NULL ) {
			xui_dock_context_proc onContext = pData->onContext;
			void* pContextUser = pData->pContextUser;
			uint64_t iGeneration = pData->iModelGeneration;
			iRet = __xuiOwnedInvoke_xuiDockPanelSetContextMenu(pWidget,pData,onContext,pContextUser ,&hit,fMenuX,fMenuY);
			if ( (iRet & XUI_EVENT_DISPATCH_STOP) != 0 || iRet != XUI_OK ) return iRet;
			if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
			if ( pData->iModelGeneration != iGeneration ) return XUI_EVENT_DISPATCH_STOP;
		}
		if ( hit.iPane >= 0 && (hit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB || hit.iType == XUI_DOCK_PANEL_HIT_PANE_CAPTION) ) {
			(void)__xuiDockOpenPaneMenu(pWidget, pData, hit.iPane);
			return XUI_EVENT_DISPATCH_STOP;
		}
		return XUI_OK;
	}
	case XUI_EVENT_POINTER_DOWN: {
		int iDismiss = pData->bAutoHidePointerFocus ? XUI_DOCK_AUTO_HIDE_POINTER_DISMISS : XUI_DOCK_AUTO_HIDE_DISMISS;
		pData->bAutoHidePointerFocus = 0;
		if ( !left && !middle ) break;
		if ( pData->tPointerOwner.bActive ) return XUI_OK;
		if ( __xuiDockHitLocal(pData, lx, ly, &hit) ) {
			if ( middle ) {
				if ( hit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB || hit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB_CLOSE ) {
					(void)__xuiDockCloseWindow(pWidget, pData, hit.iWindow);
					return XUI_EVENT_DISPATCH_STOP;
				}
				break;
			}
			if ( pData->iAutoHideExpandWindow >= 0 &&
			     hit.iType != XUI_DOCK_PANEL_HIT_AUTO_HIDE_PANEL &&
			     hit.iType != XUI_DOCK_PANEL_HIT_AUTO_HIDE_PIN &&
			     hit.iType != XUI_DOCK_PANEL_HIT_AUTO_HIDE_CLOSE &&
			     hit.iType != XUI_DOCK_PANEL_HIT_AUTO_HIDE ) {
				__xuiDockCollapseAutoHide(pWidget, pData, iDismiss);
				if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
			} else if ( hit.iType != XUI_DOCK_PANEL_HIT_AUTO_HIDE &&
			            hit.iType != XUI_DOCK_PANEL_HIT_AUTO_HIDE_CLOSE ) {
				(void)xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
			}
			if ( hit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB_CLOSE ) {
				(void)__xuiDockCloseWindow(pWidget, pData, hit.iWindow);
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB ) {
				xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, hit.iPane);
				int idx = __xuiDockPaneIndexOfWindow(pPane, hit.iWindow);
				if ( idx >= 0 ) (void)__xuiDockPaneSetActiveIndex(pWidget, pData, pPane, idx);
				if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
				{
					int ret = __xuiDockBeginWindowDrag(pWidget, pData, hit.iPane,
						hit.iWindow, lx, ly, pEvent);
					if ( ret != XUI_OK ) return ret;
				}
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_PANE_CAPTION ) {
				int ret = __xuiDockBeginWindowDrag(pWidget, pData, hit.iPane,
					hit.iWindow, lx, ly, pEvent);
				if ( ret != XUI_OK ) return ret;
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_PANE_CLOSE ) {
				(void)__xuiDockCloseWindow(pWidget, pData, hit.iWindow);
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_PANE_PIN ) {
				(void)xuiDockPanelAutoHideWindow(pWidget, hit.iWindow);
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_PANE_OPTION ) {
				(void)__xuiDockOpenPaneMenu(pWidget, pData, hit.iPane);
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_PANE_OVERFLOW ) {
				(void)__xuiDockOpenOverflowMenu(pWidget, pData, hit.iPane);
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_PANE_SCROLL_BACKWARD ||
			            hit.iType == XUI_DOCK_PANEL_HIT_PANE_SCROLL_FORWARD ) {
				(void)__xuiDockScrollPaneTabs(pWidget, pData,
					__xuiDockPaneAt(pData, hit.iPane),
					hit.iType == XUI_DOCK_PANEL_HIT_PANE_SCROLL_BACKWARD ? -1 : 1);
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_AUTO_HIDE ) {
				(void)xuiDockPanelExpandAutoHideWindow(pWidget, hit.iWindow);
				{
					int ret = __xuiDockBeginWindowDrag(pWidget, pData, -1,
						hit.iWindow, lx, ly, pEvent);
					if ( ret != XUI_OK ) return ret;
				}
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_AUTO_HIDE_PIN ) {
				(void)xuiDockPanelDockAutoHideWindow(pWidget, hit.iWindow);
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_AUTO_HIDE_CLOSE ) {
				(void)xuiDockPanelHideWindow(pWidget, hit.iWindow);
			} else if ( hit.iType == XUI_DOCK_PANEL_HIT_SPLITTER ) {
				int ret = __xuiDockBeginPointerInteraction(pData, pWidget, pEvent);
				if ( ret != XUI_OK ) return ret;
				pData->iDragType = XUI_DOCK_DRAG_SPLITTER;
				pData->iDragNode = -1;
				pData->iDragRegion = -1;
				pData->iDragSide = 0;
				pData->fDragStartX = lx;
				pData->fDragStartY = ly;
				pData->tDragStartRect = hit.tRect;
				pData->tDragPendingRect = hit.tRect;
				if ( hit.iNode >= 0 ) {
					xui_dock_node_slot_t* n = __xuiDockNodeAt(pData, hit.iNode);
					pData->iDragNode = hit.iNode;
					pData->fDragStartRatio = (n != NULL) ? n->fRatio : 0.5f;
					pData->fDragPendingValue = pData->fDragStartRatio;
				} else if ( __xuiDockRegionIsSide(hit.iRegion) ) {
					pData->iDragRegion = hit.iRegion;
					pData->fDragStartRatio = __xuiDockRegionCurrentSize(pData, hit.iRegion);
					pData->fDragPendingValue = pData->fDragStartRatio;
				}
				(void)__xuiDockShowAdorner(pWidget, pData, hit.tRect,
					XUI_DRAG_ADORNER_RECT_FILL, __xuiDockColors(pData)->iSplitterActiveColor, 0.0f);
			}
			return XUI_EVENT_DISPATCH_STOP;
		} else if ( pData->iAutoHideExpandWindow >= 0 ) {
			if ( !__xuiDockRectContains(pData->tAutoHideExpandRect, lx, ly) ) {
				__xuiDockCollapseAutoHide(pWidget, pData, iDismiss);
				/* Dismissing the overlay must not consume a docked client's press. */
				if ( pEvent->pTarget == pWidget ) return XUI_EVENT_DISPATCH_STOP;
			}
		} else if ( pEvent->pTarget == pWidget ) {
			(void)xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
		}
		break;
	}
	case XUI_EVENT_POINTER_MOVE:
		if ( pData->iDragType != XUI_DOCK_DRAG_NONE &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) &&
		     pData->pPointerCaptureWidget == pWidget &&
		     (pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) == 0u ) {
			int ret = __xuiDockCancelPointerInteraction(pWidget, pData);
			return ret == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : ret;
		}
		if ( (pData->iDragType == XUI_DOCK_DRAG_SPLITTER) &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) &&
		     pData->pPointerCaptureWidget == pWidget ) {
			__xuiDockUpdateSplitterDrag(pWidget, pData, lx, ly);
			(void)__xuiDockShowAdorner(pWidget, pData, pData->tDragPendingRect,
				XUI_DRAG_ADORNER_RECT_FILL, __xuiDockColors(pData)->iSplitterActiveColor, 0.0f);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( (pData->iDragType == XUI_DOCK_DRAG_DOCKED) &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) &&
		     pData->pPointerCaptureWidget == pWidget ) {
			xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pData->iDragWindow);
			xui_dock_drop_info_t drop;
			xui_dock_drop_info_t indicator;
			xui_rect_t r;
			float dx;
			float dy;
			int ret;
			if ( w == NULL ) return XUI_EVENT_DISPATCH_STOP;
			if ( __xuiDockWithinWindowDragThreshold(pData, lx, ly) ) {
				pData->bDragFloating = 0;
				pData->iDragInsertIndex = -1;
				__xuiDockHideAdorner(pWidget);
				(void)__xuiDockSetDragPreview(pWidget, pData, NULL);
				return XUI_EVENT_DISPATCH_STOP;
			}
			dx = lx - pData->fDragStartX;
			dy = ly - pData->fDragStartY;
			{
				xui_dock_pane_slot_t* pSourcePane = __xuiDockPaneAt(pData, pData->iDragPane);
				int insert = -1;
				if ( pSourcePane != NULL && __xuiDockRectContains(pSourcePane->tTabStripRect, lx, ly) ) {
					float fZone = __xuiDockMax(18.0f, pData->tMetrics.fButtonSize + 4.0f);
					float fRight = pSourcePane->tOptionRect.fW > 0.0f ?
						pSourcePane->tOptionRect.fX :
						pSourcePane->tTabStripRect.fX + pSourcePane->tTabStripRect.fW;
					int iOldFirst = pSourcePane->iFirstVisibleTab;
					if ( lx <= pSourcePane->tTabStripRect.fX + fZone ) {
						(void)__xuiDockScrollPaneTabs(pWidget, pData, pSourcePane, -1);
					} else if ( lx >= fRight - fZone ) {
						(void)__xuiDockScrollPaneTabs(pWidget, pData, pSourcePane, 1);
					}
					if ( iOldFirst != pSourcePane->iFirstVisibleTab ) {
						pData->bDragFloating = 0;
						pData->iDragInsertIndex = -1;
						return XUI_EVENT_DISPATCH_STOP;
					}
					insert = ((pEvent->iModifiers & XUI_MOD_CTRL) == 0u) ?
						__xuiDockPaneTabInsertIndex(pData, pSourcePane, lx, ly) : -1;
					if ( insert == pData->iDragSourceIndex || insert == pData->iDragSourceIndex + 1 ) insert = -1;
					pData->bDragFloating = 0;
					ret = __xuiDockSetTabInsertPreview(pWidget, pData, pSourcePane, w->iWindow, insert);
					if ( ret != XUI_OK ) return ret;
					__xuiDockHideAdorner(pWidget);
					__xuiDockInvalidate(pWidget, 0);
					return XUI_EVENT_DISPATCH_STOP;
				}
			}
			pData->bDragFloating = 1;
			pData->iDragInsertIndex = -1;
			r = pData->tDragStartRect;
			r = __xuiDockRect(r.fX + dx, r.fY + dy, r.fW, r.fH);
			pData->tDragPendingRect = __xuiDockClampFloatRect(pWidget, w, r);
			(void)__xuiDockShowAdorner(pWidget, pData, pData->tDragPendingRect,
				XUI_DRAG_ADORNER_RECT_STROKE, __xuiDockColors(pData)->iFloatBorderColor, 1.5f);
			if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0u ) {
				ret = __xuiDockSetDragPreview(pWidget, pData, NULL);
			} else {
				ret = __xuiDockFindDropTargetEx(pWidget, pData, w->iWindow, lx, ly, &drop, &indicator);
				if ( ret == XUI_OK ) ret = __xuiDockSetDragPreview(pWidget, pData, &drop);
				if ( ret == XUI_OK ) ret = __xuiDockSetDragIndicator(pWidget, pData, &indicator);
			}
			if ( ret != XUI_OK ) return ret;
			__xuiDockInvalidate(pWidget, 0);
			return XUI_EVENT_DISPATCH_STOP;
		}
		(void)__xuiDockHitLocal(pData, lx, ly, &hit);
		if ( (pData->iHoverType != hit.iType) || (pData->iHoverWindow != hit.iWindow) || (pData->iHoverPane != hit.iPane) || (pData->iHoverNode != hit.iNode) || (pData->iHoverRegion != hit.iRegion) ) {
			pData->iHoverType = hit.iType;
			pData->iHoverWindow = hit.iWindow;
			pData->iHoverPane = hit.iPane;
			pData->iHoverNode = hit.iNode;
			pData->iHoverRegion = hit.iRegion;
			__xuiDockInvalidate(pWidget, 0);
		}
		break;
	case XUI_EVENT_POINTER_UP:
		if ( left && pData->iDragType != XUI_DOCK_DRAG_NONE &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
			int ret = XUI_OK;
			if ( pData->iDragType == XUI_DOCK_DRAG_SPLITTER ) {
				/* A button-up need not be preceded by a move at the same coordinate. */
				__xuiDockUpdateSplitterDrag(pWidget, pData, lx, ly);
				if ( pData->iDragRegion >= 0 ) {
					if ( __xuiDockAbs(pData->fDragStartRatio - pData->fDragPendingValue) > 0.0001f )
						ret = __xuiDockSetRegionDragSize(pWidget, pData, pData->iDragRegion, pData->fDragPendingValue);
				} else {
					xui_dock_node_slot_t* n = __xuiDockNodeAt(pData, pData->iDragNode);
					if ( n != NULL && __xuiDockAbs(n->fRatio - pData->fDragPendingValue) > 0.0001f ) {
						n->fRatio = pData->fDragPendingValue;
						pData->iLayoutChangeCount++;
						pData->iChangeCount++;
						__xuiDockInvalidate(pWidget, 1);
					}
				}
			} else if ( pData->iDragType == XUI_DOCK_DRAG_DOCKED &&
			            !__xuiDockWithinWindowDragThreshold(pData, lx, ly) ) {
				if ( pData->bDragFloating ) {
					if ( pData->tDragPreview.bValid ) ret = __xuiDockCommitDropPreview(pWidget, pData);
					else ret = xuiDockPanelFloatWindow(pWidget, pData->iDragWindow, pData->tDragPendingRect);
				} else if ( pData->iDragInsertIndex >= 0 ) {
					ret = __xuiDockPaneMoveWindow(pWidget, pData, __xuiDockPaneAt(pData, pData->iDragPane), pData->iDragSourceIndex, pData->iDragInsertIndex);
				}
			}
			(void)__xuiDockCancelPointerInteraction(pWidget, pData);
			if ( ret != XUI_OK ) return ret;
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_LEAVE:
		if ( pData->iDragType == XUI_DOCK_DRAG_NONE ) {
			pData->iHoverType = XUI_DOCK_PANEL_HIT_NONE;
			pData->iHoverWindow = -1;
			pData->iHoverPane = -1;
			pData->iHoverNode = -1;
			pData->iHoverRegion = -1;
			__xuiDockInvalidate(pWidget, 0);
		}
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( __xuiDockPointerCaptureLost(pWidget, pData, pEvent) )
			return XUI_EVENT_DISPATCH_STOP;
		break;
	case XUI_EVENT_KEY_DOWN:
		if ( pEvent->iKey == XUI_KEY_TAB && (pEvent->iModifiers & XUI_MOD_CTRL) != 0u ) {
			xui_dock_pane_slot_t* pPane = __xuiDockPaneForTarget(pData, pEvent->pTarget);
			if ( pPane != NULL && pPane->iWindowCount > 1 ) {
				int iStep = ((pEvent->iModifiers & XUI_MOD_SHIFT) != 0u) ? -1 : 1;
				int iNext = (pPane->iActiveIndex + iStep + pPane->iWindowCount) % pPane->iWindowCount;
				int iRet = __xuiDockPaneSetActiveIndex(pWidget, pData, pPane, iNext);
				if ( iRet != XUI_OK ) return iRet;
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		if ( (pEvent->iKey == XUI_KEY_ESCAPE) && (pData->iDragType != XUI_DOCK_DRAG_NONE) ) {
			(void)__xuiDockCancelPointerInteraction(pWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iKey == XUI_KEY_ESCAPE && pData->iAutoHideExpandWindow >= 0 &&
		     (pEvent->pTarget == pWidget || __xuiDockFocusInAutoHideHost(pData, pData->iAutoHideExpandWindow, pEvent->pTarget)) ) {
			(void)xuiDockPanelCollapseAutoHide(pWidget);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_FOCUS:
	case XUI_EVENT_BLUR:
		if ( pEvent->pTarget == pWidget ) {
			/* A blank client press focuses its DockPanel ancestor before pointer dispatch. */
			pData->bAutoHidePointerFocus = pEvent->iType == XUI_EVENT_FOCUS &&
				(pEvent->iFlags & XUI_INTERNAL_EVENT_FOCUS_POINTER) != 0u &&
				(pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) != 0u &&
				__xuiDockFocusInAutoHideHost(pData, pData->iAutoHideExpandWindow, pEvent->pRelated);
		}
		__xuiDockInvalidate(pWidget, 0);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			(void)__xuiDockCancelPointerInteraction(pWidget, pData);
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static void __xuiDockWindowFrameMetrics(xui_dock_window_slot_t* pWin,
	int bAutoHide, xui_internal_window_frame_metrics_t* pMetrics)
{
	xui_dock_panel_data_t* pData;
	memset(pMetrics, 0, sizeof(*pMetrics));
	if ( (pWin == NULL) || (pWin->pOwner == NULL) ) return;
	pData = pWin->pOwner;
	pMetrics->fTitleBarHeight = bAutoHide ? pData->tMetrics.fCaptionHeight : pData->tMetrics.fFloatTitleHeight;
	pMetrics->fBorderWidth = bAutoHide ? pData->tMetrics.fBorderWidth : pData->tMetrics.fFloatBorderWidth;
	pMetrics->fResizeGrip = __xuiDockMax(5.0f, pMetrics->fBorderWidth + 5.0f);
	pMetrics->fButtonSize = pData->tMetrics.fButtonSize;
	pMetrics->fButtonGap = pData->tMetrics.fButtonGap;
	pMetrics->fButtonInset = pData->tMetrics.fButtonGap;
	pMetrics->iResizeEdges = pWin->iResizeEdges;
	pMetrics->bShowTitleBar = 1;
	pMetrics->bResizable = pWin->bResizable;
}

static xui_rect_t __xuiDockClampFloatRect(xui_widget pPanel, xui_dock_window_slot_t* pWin, xui_rect_t r)
{
	xui_rect_t pr = xuiWidgetGetRect(pPanel);
	float minW = (pWin != NULL) ? pWin->fMinWidth : 160.0f;
	float minH = (pWin != NULL) ? pWin->fMinHeight : 120.0f;
	pr.fX = 0.0f;
	pr.fY = 0.0f;
	return xuiInternalWindowFrameClamp(r, pr, minW, minH);
}

static xui_rect_t __xuiDockFloatDragRect(xui_dock_window_slot_t* w, const xui_dock_panel_data_t* pData,
	const xui_event_t* pEvent)
{
	xui_rect_t r = pData->tDragStartRect;
	return __xuiDockClampFloatRect(w->pPanelWidget, w,
		__xuiDockRect(r.fX + pEvent->fX - pData->fDragStartX,
			r.fY + pEvent->fY - pData->fDragStartY, r.fW, r.fH));
}

static int __xuiDockFloatDragAtStart(const xui_dock_panel_data_t* pData, const xui_event_t* pEvent)
{
	return pEvent->fX == pData->fDragStartX && pEvent->fY == pData->fDragStartY;
}

static int __xuiDockFindFloatDragTarget(xui_dock_window_slot_t* w, xui_dock_panel_data_t* pData,
	const xui_event_t* pEvent, xui_dock_drop_info_t* pDrop, xui_dock_drop_info_t* pIndicator)
{
	xui_rect_t world;
	if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0u || __xuiDockFloatDragAtStart(pData, pEvent) ) {
		__xuiDockDropInfoReset(pDrop);
		if ( pIndicator != NULL ) __xuiDockDropInfoReset(pIndicator);
		return XUI_OK;
	}
	world = xuiWidgetGetWorldRect(w->pPanelWidget);
	return __xuiDockFindDropTargetEx(w->pPanelWidget, pData, w->iWindow,
		pEvent->fX - world.fX, pEvent->fY - world.fY, pDrop, pIndicator);
}

static int __xuiDockFloatResizeSide(xui_dock_window_slot_t* pWin, xui_rect_t r, float lx, float ly)
{
	xui_internal_window_frame_metrics_t metrics;
	if ( (pWin == NULL) || (r.fW <= 0.0f) || (r.fH <= 0.0f) ) return 0;
	__xuiDockWindowFrameMetrics(pWin, 0, &metrics);
	return (int)xuiInternalWindowFrameResizeEdgesAt(r, &metrics, lx, ly);
}

static int __xuiDockAutoHideResizeSide(xui_dock_window_slot_t* pWin, xui_rect_t r, float lx, float ly)
{
	xui_rect_t grip;
	int edge = __xuiDockAutoHideResizeGrip(pWin, r, &grip);
	return edge != 0 && __xuiDockRectContains(grip, lx, ly) ? edge : 0;
}

static float __xuiDockClampAutoHideExtent(xui_widget pPanel, xui_dock_panel_data_t* pData,
	xui_dock_window_slot_t* pWin, int iRegion, float fExtent)
{
	xui_rect_t panel;
	xui_rect_t content;
	float room;
	float minSize;
	float maxSize;
	if ( (pPanel == NULL) || (pData == NULL) || (pWin == NULL) ) return 0.0f;
	panel = xuiWidgetGetRect(pPanel);
	content = __xuiDockAutoHideContentRect(pData, __xuiDockRect(0.0f, 0.0f, panel.fW, panel.fH));
	if ( iRegion == XUI_DOCK_PANEL_REGION_LEFT || iRegion == XUI_DOCK_PANEL_REGION_RIGHT ) {
		room = content.fW;
		minSize = pWin->fMinWidth;
	} else {
		room = content.fH;
		minSize = pWin->fMinHeight;
	}
	if ( room <= 0.0f ) return 0.0f;
	maxSize = __xuiDockMax(minSize, room - 8.0f);
	return __xuiDockMin(__xuiDockClamp(fExtent, minSize, maxSize), room);
}

static xui_rect_t __xuiDockResizeAutoHideRect(xui_widget pPanel, xui_dock_panel_data_t* pData,
	xui_dock_window_slot_t* pWin, xui_rect_t r, int iRegion, float dx, float dy)
{
	float right = r.fX + r.fW;
	float bottom = r.fY + r.fH;
	float extent;
	switch ( iRegion ) {
	case XUI_DOCK_PANEL_REGION_LEFT:
		extent = __xuiDockClampAutoHideExtent(pPanel, pData, pWin, iRegion, r.fW + dx);
		return __xuiDockRect(r.fX, r.fY, extent, r.fH);
	case XUI_DOCK_PANEL_REGION_RIGHT:
		extent = __xuiDockClampAutoHideExtent(pPanel, pData, pWin, iRegion, r.fW - dx);
		return __xuiDockRect(right - extent, r.fY, extent, r.fH);
	case XUI_DOCK_PANEL_REGION_TOP:
		extent = __xuiDockClampAutoHideExtent(pPanel, pData, pWin, iRegion, r.fH + dy);
		return __xuiDockRect(r.fX, r.fY, r.fW, extent);
	case XUI_DOCK_PANEL_REGION_BOTTOM:
		extent = __xuiDockClampAutoHideExtent(pPanel, pData, pWin, iRegion, r.fH - dy);
		return __xuiDockRect(r.fX, bottom - extent, r.fW, extent);
	default:
		break;
	}
	return xuiInternalSnapRect(r);
}

static xui_rect_t __xuiDockAutoHideResizeAdornerRect(xui_dock_panel_data_t* pData,
	xui_rect_t r, int iRegion)
{
	float size = __xuiDockMax(1.0f, pData->tMetrics.fSplitterSize);
	switch ( iRegion ) {
	case XUI_DOCK_PANEL_REGION_LEFT:
		return __xuiDockRect(r.fX + r.fW - size * 0.5f, r.fY, size, r.fH);
	case XUI_DOCK_PANEL_REGION_RIGHT:
		return __xuiDockRect(r.fX - size * 0.5f, r.fY, size, r.fH);
	case XUI_DOCK_PANEL_REGION_TOP:
		return __xuiDockRect(r.fX, r.fY + r.fH - size * 0.5f, r.fW, size);
	case XUI_DOCK_PANEL_REGION_BOTTOM:
		return __xuiDockRect(r.fX, r.fY - size * 0.5f, r.fW, size);
	default:
		return __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	}
}

static int __xuiDockHostQueryCursor(xui_widget pHost, int iX, int iY, void* pUser)
{
	xui_dock_window_slot_t* w = (xui_dock_window_slot_t*)pUser;
	xui_dock_panel_data_t* pData;
	xui_rect_t world;
	float lx;
	float ly;
	int side;
	if ( pHost == NULL || w == NULL || w->pOwner == NULL ) return XUI_CURSOR_INHERIT;
	pData = w->pOwner;
	world = xuiWidgetGetWorldRect(pHost);
	lx = (float)iX - world.fX;
	ly = (float)iY - world.fY;
	if ( w->iState == XUI_DOCK_PANEL_WINDOW_FLOATING ) {
		side = __xuiDockFloatResizeSide(w, __xuiDockRect(0.0f, 0.0f, world.fW, world.fH), lx, ly);
		if ( side != 0 ) return xuiInternalWindowFrameResizeCursor((uint32_t)side);
		if ( w->bMovable && ly >= 0.0f && ly < pData->tMetrics.fFloatTitleHeight ) return XUI_CURSOR_MOVE;
	} else if ( w->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE &&
	            pData->iAutoHideExpandWindow == w->iWindow ) {
		side = __xuiDockAutoHideResizeSide(w,
			__xuiDockRect(0.0f, 0.0f, world.fW, world.fH), lx, ly);
		if ( side != 0 ) return xuiInternalWindowFrameResizeCursor((uint32_t)side);
		if ( w->bMovable && ly >= 0.0f && ly < pData->tMetrics.fCaptionHeight ) return XUI_CURSOR_MOVE;
	}
	return XUI_CURSOR_INHERIT;
}

static int __xuiDockHostButtonQueryCursor(xui_widget pButton, int iX, int iY, void* pUser)
{
	(void)pButton;
	(void)iX;
	(void)iY;
	(void)pUser;
	return XUI_CURSOR_ARROW;
}

static xui_rect_t __xuiDockResizeFloatRect(xui_widget pPanel, xui_dock_window_slot_t* pWin,
	xui_rect_t r, int iSide, float dx, float dy)
{
	xui_rect_t pr;
	if ( (pPanel == NULL) || (pWin == NULL) ) return r;
	pr = xuiWidgetGetRect(pPanel);
	pr.fX = 0.0f;
	pr.fY = 0.0f;
	return xuiInternalWindowFrameResize(r, pr, (uint32_t)iSide, dx, dy, pWin->fMinWidth, pWin->fMinHeight);
}

static int __xuiDockHostEvent(xui_widget pHost, const xui_event_t* pEvent, void* pUser)
{
	xui_dock_window_slot_t* w = (xui_dock_window_slot_t*)pUser;
	xui_dock_panel_data_t* pData;
	xui_rect_t panelWorld;
	xui_rect_t world;
	xui_rect_t title;
	int resizeSide;
	int bFloating;
	int bAutoHide;
	float lx;
	float ly;
	int left;
	if ( (pHost == NULL) || (pEvent == NULL) || (w == NULL) || (w->pOwner == NULL) ) return XUI_OK;
	pData = w->pOwner;
	bFloating = (w->iState == XUI_DOCK_PANEL_WINDOW_FLOATING);
	bAutoHide = (w->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && pData->iAutoHideExpandWindow == w->iWindow);
	if ( !bFloating && !bAutoHide ) return XUI_OK;
	if ( pData->tPointerOwner.bActive &&
	     (pEvent->iType == XUI_EVENT_POINTER_DOWN ||
	      pEvent->iType == XUI_EVENT_POINTER_MOVE ||
	      pEvent->iType == XUI_EVENT_POINTER_UP ||
	      pEvent->iType == XUI_EVENT_POINTER_LEAVE) &&
	     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
		return XUI_OK;
	}
	if ( pData->tPointerOwner.bActive && pEvent->iType == XUI_EVENT_CONTEXT_MENU )
		return XUI_OK;
	world = xuiWidgetGetWorldRect(pHost);
	lx = pEvent->fX - world.fX;
	ly = pEvent->fY - world.fY;
	if ( bFloating ) {
		title = __xuiDockRect(0.0f, 0.0f, world.fW, pData->tMetrics.fFloatTitleHeight);
		resizeSide = __xuiDockFloatResizeSide(w, __xuiDockRect(0.0f, 0.0f, world.fW, world.fH), lx, ly);
	} else {
		title = __xuiDockRect(0.0f, 0.0f, world.fW, pData->tMetrics.fCaptionHeight);
		resizeSide = __xuiDockAutoHideResizeSide(w,
			__xuiDockRect(0.0f, 0.0f, world.fW, world.fH), lx, ly);
	}
	if ( pEvent->pTarget != pHost &&
	     pData->pPointerCaptureWidget != pHost ) {
		if ( pEvent->pTarget == w->pCloseButtonWidget || pEvent->pTarget == w->pPinButtonWidget ||
		     resizeSide == 0 ) {
			return XUI_OK;
		}
	}
	left = (pEvent->iButton == 0) || (pEvent->iButton == XUI_POINTER_BUTTON_LEFT);
	switch ( pEvent->iType ) {
	case XUI_EVENT_CONTEXT_MENU:
		if ( pEvent->iPhase != XUI_EVENT_PHASE_CAPTURE &&
		     (pEvent->iKey == XUI_KEY_CONTEXT_MENU || __xuiDockRectContains(title, lx, ly)) ) {
			xui_dock_hit_t tHit;
			xui_dock_context_proc onContext;
			xui_widget pPanelWidget;
			void* pContextUser;
			uint64_t iGeneration;
			int iWindow;
			float fMenuX;
			float fMenuY;
			int iRet;
			pPanelWidget = w->pPanelWidget;
			iWindow = w->iWindow;
			memset(&tHit, 0, sizeof(tHit));
			tHit.iSize = sizeof(tHit);
			tHit.iType = XUI_DOCK_PANEL_HIT_FLOAT_TITLE;
			tHit.iWindow = iWindow;
			tHit.iPane = -1;
			tHit.iNode = -1;
			tHit.iRegion = -1;
			tHit.tRect = w->tFloatRect;
			title.fX += world.fX;
			title.fY += world.fY;
			xuiInternalContextMenuPoint(pEvent, title, &fMenuX, &fMenuY);
			(void)__xuiDockFloatOrderBringToFront(pData, iWindow);
			(void)__xuiDockRequestFocusWindow(pPanelWidget, pData, iWindow);
			onContext = pData->onContext;
			pContextUser = pData->pContextUser;
			iGeneration = pData->iModelGeneration;
			if ( onContext != NULL ) {
				iRet = __xuiOwnedInvoke_xuiDockPanelSetContextMenu(pPanelWidget,pData,onContext,pContextUser ,&tHit,fMenuX,fMenuY);
				if ( iRet != XUI_OK ) return iRet;
				if ( !__xuiDockPanelWidgetAlive(pPanelWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
				if ( pData->iModelGeneration != iGeneration ) return XUI_EVENT_DISPATCH_STOP;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_DOWN:
		if ( pData->tPointerOwner.bActive ) return XUI_OK;
		if ( left ) {
			if ( bFloating ) (void)__xuiDockFloatOrderBringToFront(pData, w->iWindow);
			(void)__xuiDockRequestFocusWindow(w->pPanelWidget, pData, w->iWindow);
			__xuiDockInvalidate(w->pPanelWidget, 1);
		}
		if ( left && bAutoHide && resizeSide != 0 ) {
			int ret = __xuiDockBeginPointerInteraction(pData, pHost, pEvent);
			if ( ret != XUI_OK ) return ret;
			pData->iDragType = XUI_DOCK_DRAG_AUTO_HIDE_RESIZE;
			pData->iDragNode = -1;
			pData->iDragRegion = __xuiDockWindowAutoHideRegion(w);
			pData->iDragPane = -1;
			pData->iDragWindow = w->iWindow;
			pData->iDragSourceIndex = -1;
			pData->iDragInsertIndex = -1;
			pData->iDragSide = resizeSide;
			pData->bDragFloating = 0;
			pData->fDragStartX = pEvent->fX;
			pData->fDragStartY = pEvent->fY;
			pData->tDragStartRect = pData->tAutoHideExpandRect;
			pData->tDragPendingRect = pData->tAutoHideExpandRect;
			(void)__xuiDockSetDragPreview(w->pPanelWidget, pData, NULL);
			(void)__xuiDockShowAdorner(w->pPanelWidget, pData,
				__xuiDockAutoHideResizeAdornerRect(pData, pData->tDragPendingRect, pData->iDragRegion),
				XUI_DRAG_ADORNER_RECT_FILL, __xuiDockColors(pData)->iSplitterActiveColor, 0.0f);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( left && bFloating && resizeSide != 0 ) {
			int ret = __xuiDockBeginPointerInteraction(pData, pHost, pEvent);
			if ( ret != XUI_OK ) return ret;
			pData->iDragType = XUI_DOCK_DRAG_FLOAT_RESIZE;
			pData->iDragNode = -1;
			pData->iDragRegion = -1;
			pData->iDragPane = -1;
			pData->iDragWindow = w->iWindow;
			pData->iDragSourceIndex = -1;
			pData->iDragInsertIndex = -1;
			pData->iDragSide = resizeSide;
			pData->bDragFloating = 1;
			pData->fDragStartX = pEvent->fX;
			pData->fDragStartY = pEvent->fY;
			pData->tDragStartRect = w->tFloatRect;
			pData->tDragPendingRect = w->tFloatRect;
			(void)__xuiDockSetDragPreview(w->pPanelWidget, pData, NULL);
			(void)__xuiDockShowAdorner(w->pPanelWidget, pData, w->tFloatRect,
				XUI_DRAG_ADORNER_RECT_STROKE, __xuiDockColors(pData)->iFloatBorderColor, 1.5f);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( left && w->bMovable && __xuiDockRectContains(title, lx, ly) ) {
			if ( bAutoHide ) {
				int ret;
				panelWorld = xuiWidgetGetWorldRect(w->pPanelWidget);
				ret = __xuiDockBeginWindowDrag(w->pPanelWidget, pData, -1,
					w->iWindow, pEvent->fX - panelWorld.fX,
					pEvent->fY - panelWorld.fY, pEvent);
				if ( ret != XUI_OK ) return ret;
			} else {
				int ret = __xuiDockBeginPointerInteraction(pData, pHost, pEvent);
				if ( ret != XUI_OK ) return ret;
				pData->iDragType = XUI_DOCK_DRAG_FLOAT;
				pData->iDragNode = -1;
				pData->iDragRegion = -1;
				pData->iDragPane = -1;
				pData->iDragWindow = w->iWindow;
				pData->iDragSourceIndex = -1;
				pData->iDragInsertIndex = -1;
				pData->iDragSide = 0;
				pData->bDragFloating = 1;
				pData->fDragStartX = pEvent->fX;
				pData->fDragStartY = pEvent->fY;
				pData->tDragStartRect = w->tFloatRect;
				(void)__xuiDockSetDragPreview(w->pPanelWidget, pData, NULL);
				(void)__xuiDockShowAdorner(w->pPanelWidget, pData, w->tFloatRect,
					XUI_DRAG_ADORNER_RECT_STROKE, __xuiDockColors(pData)->iFloatBorderColor, 1.5f);
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_MOVE:
		if ( pData->iDragType != XUI_DOCK_DRAG_NONE &&
		     pData->iDragWindow == w->iWindow &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) &&
		     pData->pPointerCaptureWidget == pHost &&
		     (pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) == 0u ) {
			int ret = __xuiDockCancelPointerInteraction(w->pPanelWidget, pData);
			return ret == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : ret;
		}
		if ( (pData->iDragType == XUI_DOCK_DRAG_AUTO_HIDE_RESIZE) &&
		     (pData->iDragWindow == w->iWindow) &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) &&
		     pData->pPointerCaptureWidget == pHost ) {
			pData->tDragPendingRect = __xuiDockResizeAutoHideRect(w->pPanelWidget, pData, w,
				pData->tDragStartRect, pData->iDragRegion,
				pEvent->fX - pData->fDragStartX, pEvent->fY - pData->fDragStartY);
			(void)__xuiDockSetDragPreview(w->pPanelWidget, pData, NULL);
			(void)__xuiDockShowAdorner(w->pPanelWidget, pData,
				__xuiDockAutoHideResizeAdornerRect(pData, pData->tDragPendingRect, pData->iDragRegion),
				XUI_DRAG_ADORNER_RECT_FILL, __xuiDockColors(pData)->iSplitterActiveColor, 0.0f);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( (pData->iDragType == XUI_DOCK_DRAG_FLOAT_RESIZE) &&
		     (pData->iDragWindow == w->iWindow) &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) &&
		     pData->pPointerCaptureWidget == pHost ) {
			pData->tDragPendingRect = __xuiDockResizeFloatRect(w->pPanelWidget, w, pData->tDragStartRect,
				pData->iDragSide, pEvent->fX - pData->fDragStartX, pEvent->fY - pData->fDragStartY);
			(void)__xuiDockSetDragPreview(w->pPanelWidget, pData, NULL);
			(void)__xuiDockShowAdorner(w->pPanelWidget, pData, pData->tDragPendingRect,
				XUI_DRAG_ADORNER_RECT_STROKE, __xuiDockColors(pData)->iFloatBorderColor, 1.5f);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( (pData->iDragType == XUI_DOCK_DRAG_FLOAT) &&
		     (pData->iDragWindow == w->iWindow) &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) &&
		     pData->pPointerCaptureWidget == pHost ) {
			xui_dock_drop_info_t drop;
			xui_dock_drop_info_t indicator;
			int ret;
			(void)__xuiDockShowAdorner(w->pPanelWidget, pData, __xuiDockFloatDragRect(w, pData, pEvent),
				XUI_DRAG_ADORNER_RECT_STROKE, __xuiDockColors(pData)->iFloatBorderColor, 1.5f);
			ret = __xuiDockFindFloatDragTarget(w, pData, pEvent, &drop, &indicator);
			if ( ret == XUI_OK ) ret = __xuiDockSetDragPreview(w->pPanelWidget, pData, &drop);
			if ( ret == XUI_OK ) ret = __xuiDockSetDragIndicator(w->pPanelWidget, pData, &indicator);
			if ( ret != XUI_OK ) return ret;
			__xuiDockInvalidate(w->pPanelWidget, 0);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( bAutoHide && pData->iDragType == XUI_DOCK_DRAG_NONE ) {
			int hoverType = __xuiDockRectContains(title, lx, ly) ?
				XUI_DOCK_PANEL_HIT_AUTO_HIDE_PANEL : XUI_DOCK_PANEL_HIT_NONE;
			if ( pData->iHoverType != hoverType || pData->iHoverWindow != w->iWindow ) {
				pData->iHoverType = hoverType;
				pData->iHoverWindow = (hoverType != XUI_DOCK_PANEL_HIT_NONE) ? w->iWindow : -1;
				pData->iHoverPane = -1;
				pData->iHoverNode = -1;
				pData->iHoverRegion = (hoverType != XUI_DOCK_PANEL_HIT_NONE) ? __xuiDockWindowAutoHideRegion(w) : -1;
				__xuiDockInvalidate(w->pPanelWidget, 0);
			}
		}
		break;
	case XUI_EVENT_POINTER_UP:
		if ( left && (pData->iDragType == XUI_DOCK_DRAG_AUTO_HIDE_RESIZE) &&
		     (pData->iDragWindow == w->iWindow) &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
			/* The release can carry a newer position than the last preview. */
			xui_rect_t final = __xuiDockResizeAutoHideRect(w->pPanelWidget, pData, w,
				pData->tDragStartRect, pData->iDragRegion,
				pEvent->fX - pData->fDragStartX, pEvent->fY - pData->fDragStartY);
			if ( pData->iDragRegion == XUI_DOCK_PANEL_REGION_LEFT ||
			     pData->iDragRegion == XUI_DOCK_PANEL_REGION_RIGHT ) {
				w->tLastDockRect.fW = final.fW;
			} else {
				w->tLastDockRect.fH = final.fH;
			}
			pData->iChangeCount++;
			pData->iLayoutChangeCount++;
			__xuiDockInvalidate(w->pPanelWidget, 1);
			(void)__xuiDockCancelPointerInteraction(w->pPanelWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( left && (pData->iDragType == XUI_DOCK_DRAG_FLOAT_RESIZE) &&
		     (pData->iDragWindow == w->iWindow) &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
			w->tFloatRect = __xuiDockResizeFloatRect(w->pPanelWidget, w, pData->tDragStartRect,
				pData->iDragSide, pEvent->fX - pData->fDragStartX, pEvent->fY - pData->fDragStartY);
			pData->iChangeCount++;
			pData->iLayoutChangeCount++;
			__xuiDockInvalidate(w->pPanelWidget, 1);
			(void)__xuiDockCancelPointerInteraction(w->pPanelWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( left && (pData->iDragType == XUI_DOCK_DRAG_FLOAT) &&
		     (pData->iDragWindow == w->iWindow) &&
		     pData->pPointerCaptureWidget == pHost &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
			xui_widget pPanel = w->pPanelWidget;
			xui_dock_drop_info_t drop;
			int ret = __xuiDockFindFloatDragTarget(w, pData, pEvent, &drop, NULL);
			if ( ret == XUI_OK && !drop.bValid && !__xuiDockFloatDragAtStart(pData, pEvent) ) {
				w->tFloatRect = __xuiDockFloatDragRect(w, pData, pEvent);
				pData->iChangeCount++;
				pData->iLayoutChangeCount++;
				__xuiDockInvalidate(pPanel, 1);
			}
			/* Retire the preview and capture before docking can call application code. */
			(void)__xuiDockCancelPointerInteraction(pPanel, pData);
			if ( ret == XUI_OK && drop.bValid && __xuiDockPanelWidgetAlive(pPanel, pData) )
				ret = __xuiDockCommitDrop(pPanel, pData, &drop);
			if ( ret != XUI_OK ) return ret;
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( __xuiDockPointerCaptureLost(w->pPanelWidget, pData, pEvent) )
			return XUI_EVENT_DISPATCH_STOP;
		break;
	case XUI_EVENT_POINTER_LEAVE:
		if ( bAutoHide && pData->iDragType == XUI_DOCK_DRAG_NONE && pData->iHoverWindow == w->iWindow ) {
			pData->iHoverType = XUI_DOCK_PANEL_HIT_NONE;
			pData->iHoverWindow = -1;
			pData->iHoverPane = -1;
			pData->iHoverNode = -1;
			pData->iHoverRegion = -1;
			__xuiDockInvalidate(w->pPanelWidget, 0);
		}
		break;
	case XUI_EVENT_KEY_DOWN:
		if ( (pEvent->iKey == XUI_KEY_ESCAPE) && (pData->iDragWindow == w->iWindow) &&
		     (pData->iDragType == XUI_DOCK_DRAG_FLOAT ||
		      pData->iDragType == XUI_DOCK_DRAG_FLOAT_RESIZE ||
		      pData->iDragType == XUI_DOCK_DRAG_AUTO_HIDE_RESIZE) ) {
			(void)__xuiDockCancelPointerInteraction(w->pPanelWidget, pData);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( !xuiWidgetGetEffectiveEnabled(pHost) ||
		     !xuiWidgetGetEffectiveVisible(pHost) ) {
			(void)__xuiDockCancelPointerInteraction(w->pPanelWidget, pData);
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiDockHostTooltipResolve(xui_context pContext, xui_widget pHost, xui_tooltip_desc_t* pDesc, void* pUser)
{
	xui_dock_window_slot_t* w = (xui_dock_window_slot_t*)pUser;
	xui_dock_panel_data_t* pData;
	xui_rect_t world;
	xui_rect_t title;
	float lx;
	float ly;
	if ( (pContext == NULL) || (pHost == NULL) || (pDesc == NULL) || (w == NULL) || (w->pOwner == NULL) ) return 0;
	if ( w->iState != XUI_DOCK_PANEL_WINDOW_FLOATING &&
	     !(w->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE && w->pOwner->iAutoHideExpandWindow == w->iWindow) ) return 0;
	pData = w->pOwner;
	world = xuiWidgetGetWorldRect(pHost);
	lx = pContext->fTooltipMouseX - world.fX;
	ly = pContext->fTooltipMouseY - world.fY;
	title = __xuiDockRect(0.0f, 0.0f, world.fW,
		(w->iState == XUI_DOCK_PANEL_WINDOW_FLOATING) ? pData->tMetrics.fFloatTitleHeight : pData->tMetrics.fCaptionHeight);
	if ( __xuiDockRectContains(title, lx, ly) ) return __xuiDockTooltipFill(pDesc, w->sTitle);
	return 0;
}

static int __xuiDockHostButtonIsClose(xui_dock_window_slot_t* pWin, xui_widget pButton)
{
	return pWin != NULL && pButton == pWin->pCloseButtonWidget;
}

static int __xuiDockHostButtonRender(xui_widget pButton, xui_draw_context pDraw,
	uint32_t iStateId, void* pUser)
{
	xui_dock_window_slot_t* pWin = (xui_dock_window_slot_t*)pUser;
	xui_dock_panel_data_t* pData;
	xui_proxy pProxy;
	xui_rect_t rect;
	xui_rect_t icon;
	uint32_t fill;
	uint32_t color;
	const char* asset;
	int ret;
	if ( (pButton == NULL) || (pDraw == NULL) || (pWin == NULL) || (pWin->pOwner == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = pWin->pOwner;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pButton));
	if ( pProxy == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	rect = xuiWidgetGetRect(pButton);
	rect.fX = 0.0f;
	rect.fY = 0.0f;
	fill = __xuiDockColors(pData)->iButtonColor;
	if ( (iStateId & XUI_WIDGET_STATE_ACTIVE) != 0u ) fill = __xuiDockColors(pData)->iButtonActiveColor;
	else if ( (iStateId & XUI_WIDGET_STATE_HOVER) != 0u ) fill = __xuiDockColors(pData)->iButtonHoverColor;
	ret = __xuiDockDrawRectFill(pProxy, pDraw, rect, fill);
	if ( ret != XUI_OK ) return ret;
	icon.fW = __xuiDockMin(12.0f, __xuiDockMax(0.0f, rect.fW - 4.0f));
	icon.fH = __xuiDockMin(12.0f, __xuiDockMax(0.0f, rect.fH - 4.0f));
	icon = __xuiDockRect((rect.fW - icon.fW) * 0.5f,
		(rect.fH - icon.fH) * 0.5f, icon.fW, icon.fH);
	asset = __xuiDockHostButtonIsClose(pWin, pButton) ? "dock_pane_close" : "dock_pane_dock";
	color = __xuiDockStyleColor(pData, __xuiDockHostButtonIsClose(pWin, pButton) ?
		"dockpanel.button.close_icon_color" : "dockpanel.button.icon_color",
		__xuiDockHostButtonIsClose(pWin, pButton) ? XUI_COLOR_RGBA(171, 72, 76, 255) :
		__xuiDockColors(pData)->iActiveCaptionTextColor);
	if ( __xuiDockHasStyleColor(pData, __xuiDockHostButtonIsClose(pWin, pButton) ?
		"dockpanel.button.close_icon_color" : "dockpanel.button.icon_color") ) {
		return __xuiDockDrawPaneIconFallback(pProxy, pDraw, asset, icon, color);
	}
	ret = __xuiDockDrawBuiltinAsset(pWin->pPanelWidget, pProxy, pDraw, asset, icon, color);
	if ( ret != XUI_OK ) ret = __xuiDockDrawPaneIconFallback(pProxy, pDraw, asset, icon, color);
	return ret;
}

static int __xuiDockHostButtonEvent(xui_widget pButton, const xui_event_t* pEvent, void* pUser)
{
	xui_dock_window_slot_t* pWin = (xui_dock_window_slot_t*)pUser;
	xui_dock_panel_data_t* pData;
	int bLeft;
	int iRet;
	if ( (pButton == NULL) || (pEvent == NULL) || (pWin == NULL) || (pWin->pOwner == NULL) ) return XUI_OK;
	pData = pWin->pOwner;
	bLeft = pEvent->iButton == 0 || pEvent->iButton == XUI_POINTER_BUTTON_LEFT;
	if ( pData->tPointerOwner.bActive &&
	     (pEvent->iType == XUI_EVENT_POINTER_DOWN ||
	      pEvent->iType == XUI_EVENT_POINTER_MOVE ||
	      pEvent->iType == XUI_EVENT_POINTER_UP ||
	      pEvent->iType == XUI_EVENT_POINTER_LEAVE) &&
	     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
		return XUI_OK;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_DOWN:
		if ( bLeft && !pData->tPointerOwner.bActive ) {
			if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_FLOATING ) {
				(void)__xuiDockFloatOrderBringToFront(pData, pWin->iWindow);
			}
			if ( pWin->iState != XUI_DOCK_PANEL_WINDOW_AUTO_HIDE || !__xuiDockHostButtonIsClose(pWin, pButton) ) {
				(void)__xuiDockRequestFocusWindow(pWin->pPanelWidget, pData, pWin->iWindow);
			}
			iRet = __xuiDockBeginPointerInteraction(pData, pButton, pEvent);
			if ( iRet != XUI_OK ) return iRet;
			pData->pPressedHostButton = pButton;
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_MOVE:
		if ( pData->pPressedHostButton == pButton &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) &&
		     (pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) == 0u ) {
			iRet = __xuiDockCancelPointerInteraction(pWin->pPanelWidget, pData);
			return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		break;
	case XUI_EVENT_POINTER_UP:
		if ( bLeft && pData->pPressedHostButton == pButton &&
		     xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
			xui_rect_t world = xuiWidgetGetWorldRect(pButton);
			int bInside = __xuiDockRectContains(world, pEvent->fX, pEvent->fY);
			int bClose = __xuiDockHostButtonIsClose(pWin, pButton);
			(void)__xuiDockCancelPointerInteraction(pWin->pPanelWidget, pData);
			if ( bInside ) {
				if ( bClose && pWin->bClosable ) {
					(void)__xuiDockCloseWindow(pWin->pPanelWidget, pData, pWin->iWindow);
				} else if ( !bClose && pWin->bDockable &&
				            pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
					(void)xuiDockPanelDockAutoHideWindow(pWin->pPanelWidget, pWin->iWindow);
				}
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( __xuiDockPointerCaptureLost(pWin->pPanelWidget, pData, pEvent) )
			return XUI_EVENT_DISPATCH_STOP;
		break;
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( pData->pPressedHostButton == pButton &&
		     (!xuiWidgetGetEffectiveEnabled(pButton) ||
		      !xuiWidgetGetEffectiveVisible(pButton)) ) {
			(void)__xuiDockCancelPointerInteraction(pWin->pPanelWidget, pData);
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiDockHostButtonTooltipResolve(xui_context pContext, xui_widget pButton,
	xui_tooltip_desc_t* pDesc, void* pUser)
{
	xui_dock_window_slot_t* pWin = (xui_dock_window_slot_t*)pUser;
	int id;
	if ( (pContext == NULL) || (pButton == NULL) || (pDesc == NULL) ||
	     (pWin == NULL) || (pWin->pOwner == NULL) ) return 0;
	id = __xuiDockHostButtonIsClose(pWin, pButton) ? XUI_DOCK_PANEL_TOOLTIP_CLOSE : XUI_DOCK_PANEL_TOOLTIP_DOCK;
	return __xuiDockTooltipFill(pDesc, __xuiDockTooltipTextForId(pContext, pWin->pOwner, id));
}

static xui_dock_window_slot_t* __xuiDockAccessibleWindowAt(xui_dock_panel_data_t* pData, int iIndex)
{
	int i;
	if ( pData == NULL || iIndex < 0 ) return NULL;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		xui_dock_window_slot_t* pWin = &pData->arrWindows[i];
		if ( !pWin->bUsed || pWin->iState == XUI_DOCK_PANEL_WINDOW_HIDDEN ) continue;
		if ( iIndex-- == 0 ) return pWin;
	}
	return NULL;
}

static int __xuiDockAccessibleWindowSelected(xui_dock_panel_data_t* pData,
	xui_dock_window_slot_t* pWin)
{
	xui_dock_pane_slot_t* pPane;
	if ( pData == NULL || pWin == NULL ) return 0;
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_FLOATING ) return 1;
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
		return pData->iAutoHideExpandWindow == pWin->iWindow;
	}
	pPane = __xuiDockPaneAt(pData, pWin->iPane);
	return pPane != NULL && __xuiDockPaneActiveWindow(pPane) == pWin->iWindow;
}

static xui_rect_t __xuiDockAccessibleWindowBounds(xui_widget pWidget,
	xui_dock_panel_data_t* pData, xui_dock_window_slot_t* pWin)
{
	xui_dock_pane_slot_t* pPane;
	xui_rect_t tBounds;
	xui_rect_t tWorld;
	if ( pWin->pHostWidget != NULL && xuiWidgetGetEffectiveVisible(pWin->pHostWidget) &&
	     (pWin->iState == XUI_DOCK_PANEL_WINDOW_FLOATING ||
	      (pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE &&
	       pData->iAutoHideExpandWindow == pWin->iWindow)) ) {
		return xuiWidgetGetWorldRect(pWin->pHostWidget);
	}
	tBounds = pWin->tTabRect;
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
		tBounds = pWin->tAutoHideRect;
	} else if ( !__xuiDockRectRenderable(tBounds) ) {
		pPane = __xuiDockPaneAt(pData, pWin->iPane);
		tBounds = (pPane != NULL && __xuiDockRectRenderable(pPane->tCaptionRect)) ?
			pPane->tCaptionRect : pWin->tRect;
	}
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tBounds.fX += tWorld.fX;
	tBounds.fY += tWorld.fY;
	return tBounds;
}

static int __xuiDockAccessibleCount(xui_widget pWidget, void* pUser)
{
	xui_dock_panel_data_t* pData = (xui_dock_panel_data_t*)pUser;
	int iCount = 1;
	int i;
	(void)pWidget;
	if ( pData == NULL ) return 0;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		if ( pData->arrWindows[i].bUsed &&
		     pData->arrWindows[i].iState != XUI_DOCK_PANEL_WINDOW_HIDDEN ) iCount++;
	}
	return iCount;
}

static int __xuiDockAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_dock_panel_data_t* pData = (xui_dock_panel_data_t*)pUser;
	xui_dock_window_slot_t* pWin;
	xui_dock_pane_slot_t* pPane;
	xui_widget pFocus;
	int bSelected;
	if ( pData == NULL || pNode == NULL || iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	pFocus = xuiGetFocusWidget(xuiWidgetGetContext(pWidget));
	if ( iIndex == 0 ) {
		pNode->iId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
			xuiWidgetGetAccessibleName(pWidget) : "Dock panel";
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		pNode->tBounds = xuiWidgetGetWorldRect(pWidget);
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
		if ( pFocus == pWidget || __xuiDockWidgetIsDescendantOf(pFocus, pWidget) ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		}
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
			pNode->iActions = 0;
		}
		return XUI_OK;
	}
	pWin = __xuiDockAccessibleWindowAt(pData, iIndex - 1);
	if ( pWin == NULL ) return XUI_ERROR_NOT_FOUND;
	pPane = __xuiDockPaneAt(pData, pWin->iPane);
	bSelected = __xuiDockAccessibleWindowSelected(pData, pWin);
	pNode->iId = (uint64_t)pWin->iWindow + 2u;
	pNode->iParentId = 1;
	pNode->iRole = ((pWin->iState == XUI_DOCK_PANEL_WINDOW_DOCKED &&
		pPane != NULL && pPane->iWindowCount > 1) ||
		pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE) ?
		XUI_ACCESSIBLE_ROLE_TAB : XUI_ACCESSIBLE_ROLE_WINDOW;
	pNode->sName = pWin->sTitle;
	pNode->tBounds = __xuiDockAccessibleWindowBounds(pWidget, pData, pWin);
	pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_SELECTABLE;
	if ( bSelected ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
	if ( pFocus == pWin->pHostWidget || __xuiDockWidgetIsDescendantOf(pFocus, pWin->pHostWidget) ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
	}
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
		pNode->iState |= bSelected ? XUI_ACCESSIBLE_STATE_EXPANDED : XUI_ACCESSIBLE_STATE_COLLAPSED;
	}
	if ( !__xuiDockRectRenderable(pNode->tBounds) ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
	if ( pWin->bClosable ) pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_CLOSE);
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
		pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(bSelected ?
			XUI_ACCESSIBLE_ACTION_COLLAPSE : XUI_ACCESSIBLE_ACTION_EXPAND);
	}
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
		pNode->iActions = 0;
	}
	return XUI_OK;
}

static int __xuiDockAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_dock_panel_data_t* pData = (xui_dock_panel_data_t*)pUser;
	xui_dock_window_slot_t* pWin;
	int iWindow;
	(void)pPayload;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) return XUI_ERROR_INVALID_STATE;
	if ( iNodeId == 0u || iNodeId == 1u ) {
		return iAction == XUI_ACCESSIBLE_ACTION_FOCUS ?
			xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget) : XUI_ERROR_UNSUPPORTED;
	}
	if ( iNodeId < 2u || iNodeId > (uint64_t)XUI_DOCK_PANEL_WINDOW_CAPACITY + 1u ) {
		return XUI_ERROR_NOT_FOUND;
	}
	iWindow = (int)(iNodeId - 2u);
	pWin = __xuiDockWindowAt(pData, iWindow);
	if ( pWin == NULL || pWin->iState == XUI_DOCK_PANEL_WINDOW_HIDDEN ) return XUI_ERROR_NOT_FOUND;
	if ( iAction == XUI_ACCESSIBLE_ACTION_CLOSE ) {
		return pWin->bClosable ? __xuiDockCloseWindow(pWidget, pData, iWindow) : XUI_ERROR_INVALID_STATE;
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_EXPAND ) {
		return pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ?
			xuiDockPanelExpandAutoHideWindow(pWidget, iWindow) : XUI_ERROR_UNSUPPORTED;
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_COLLAPSE ) {
		return pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE &&
			pData->iAutoHideExpandWindow == iWindow ?
			xuiDockPanelCollapseAutoHide(pWidget) : XUI_ERROR_UNSUPPORTED;
	}
	if ( iAction != XUI_ACCESSIBLE_ACTION_FOCUS &&
	     iAction != XUI_ACCESSIBLE_ACTION_SET_SELECTION &&
	     iAction != XUI_ACCESSIBLE_ACTION_ACTIVATE ) return XUI_ERROR_UNSUPPORTED;
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_DOCKED ) {
		return xuiDockPanelSetPaneActiveWindow(pWidget, pWin->iPane, iWindow);
	}
	if ( pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
		return xuiDockPanelExpandAutoHideWindow(pWidget, iWindow);
	}
	(void)__xuiDockFloatOrderBringToFront(pData, iWindow);
	return __xuiDockRequestFocusWindow(pWidget, pData, iWindow);
}

static int __xuiDockHostRender(xui_widget pHost, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_dock_window_slot_t* w = (xui_dock_window_slot_t*)pUser;
	xui_dock_panel_data_t* pData;
	xui_proxy pProxy;
	xui_font pFont;
	xui_rect_t r;
	xui_rect_t title;
	xui_rect_t text;
	xui_rect_t icon;
	uint32_t titleColor;
	uint32_t titleTextColor;
	uint32_t borderColor;
	float borderWidth;
	float textRight;
	int bFloating;
	int bAutoHide;
	int bActive;
	int ret;
	(void)iStateId;
	if ( (pHost == NULL) || (pDraw == NULL) || (w == NULL) || (w->pOwner == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = w->pOwner;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pHost));
	r = xuiWidgetGetContentRect(pHost);
	r.fX = 0.0f;
	r.fY = 0.0f;
	bFloating = w->iState == XUI_DOCK_PANEL_WINDOW_FLOATING;
	bAutoHide = w->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE &&
		pData->iAutoHideExpandWindow == w->iWindow;
	if ( !bFloating && !bAutoHide ) return XUI_OK;
	pFont = __xuiDockResolveFont(pData->pWidget, pData->pFont);
	bActive = bAutoHide || (pData->iFloatCount > 0 &&
		pData->arrFloatOrder[pData->iFloatCount - 1] == w->iWindow);
	titleColor = bActive ? (bAutoHide ? __xuiDockColors(pData)->iActiveCaptionColor :
		__xuiDockColors(pData)->iFloatTitleColor) : __xuiDockColors(pData)->iCaptionColor;
	titleTextColor = bActive ? __xuiDockColors(pData)->iActiveCaptionTextColor : __xuiDockColors(pData)->iCaptionTextColor;
	borderColor = bActive ? __xuiDockColors(pData)->iFloatBorderColor : __xuiDockColors(pData)->iBorderColor;
	borderWidth = bAutoHide ? pData->tMetrics.fBorderWidth : pData->tMetrics.fFloatBorderWidth;
	ret = __xuiDockDrawRectFill(pProxy, pDraw, r, __xuiDockColors(pData)->iClientColor);
	if ( ret != XUI_OK ) return ret;
	title = __xuiDockRect(0.0f, 0.0f, r.fW,
		bAutoHide ? pData->tMetrics.fCaptionHeight : pData->tMetrics.fFloatTitleHeight);
	ret = __xuiDockDrawFill(pProxy, pDraw, title, titleColor);
	if ( ret != XUI_OK ) return ret;
	text = title;
	text.fX += 8.0f;
	text.fW -= 16.0f;
	textRight = title.fX + title.fW - 8.0f;
	if ( w->pCloseButtonWidget != NULL && xuiWidgetGetVisible(w->pCloseButtonWidget) ) {
		xui_rect_t button = xuiWidgetGetRect(w->pCloseButtonWidget);
		textRight = button.fX - 6.0f;
	}
	if ( w->pPinButtonWidget != NULL && xuiWidgetGetVisible(w->pPinButtonWidget) ) {
		xui_rect_t button = xuiWidgetGetRect(w->pPinButtonWidget);
		if ( button.fX < textRight ) textRight = button.fX - 6.0f;
	}
	text.fW = __xuiDockMax(0.0f, textRight - text.fX);
	if ( w->bHasIcon && w->pIconSurface != NULL && pProxy->drawSurface != NULL ) {
		icon.fW = __xuiDockMin(16.0f, __xuiDockMax(0.0f, title.fH - 6.0f));
		icon.fH = icon.fW;
		icon = __xuiDockRect(title.fX + 8.0f,
			title.fY + (title.fH - icon.fH) * 0.5f, icon.fW, icon.fH);
		ret = pProxy->drawSurface(pProxy, pDraw, w->pIconSurface, w->tIconSrc,
			xuiInternalSnapRect(icon), XUI_COLOR_RGBA(255, 255, 255, 255), 0);
		if ( ret != XUI_OK ) return ret;
		text.fX = icon.fX + icon.fW + 6.0f;
		text.fW = __xuiDockMax(0.0f, textRight - text.fX);
	}
	ret = __xuiDockDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=w->sTitle, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, text, titleTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
	if ( ret != XUI_OK ) return ret;
	return __xuiDockDrawRectStroke(pProxy, pDraw, r, borderWidth, borderColor);
}

static int __xuiDockDrawPane(xui_widget pWidget, xui_draw_context pDraw, xui_dock_panel_data_t* pData, xui_dock_pane_slot_t* pPane, xui_proxy pProxy)
{
	const xui_dock_panel_colors_t* c = __xuiDockColors(pData);
	xui_dock_panel_metrics_t* m = &pData->tMetrics;
	xui_rect_t activeTab;
	xui_rect_t line;
	xui_font pFont;
	int activeWindow;
	int bTabs;
	int ret;
	int i;
	if ( (pPane == NULL) || !pPane->bUsed ) return XUI_OK;
	pFont = __xuiDockResolveFont(pWidget, pData->pFont);
	activeWindow = __xuiDockPaneActiveWindow(pPane);
	bTabs = __xuiDockPaneUsesTabs(pPane);
	ret = __xuiDockDrawFill(pProxy, pDraw, pPane->tRect, c->iPaneColor);
	if ( ret != XUI_OK ) return ret;
	if ( pPane->tClientRect.fW > 0.0f && pPane->tClientRect.fH > 0.0f ) {
		ret = __xuiDockDrawFill(pProxy, pDraw, pPane->tClientRect, c->iClientColor);
		if ( ret != XUI_OK ) return ret;
	}
	if ( !bTabs && __xuiDockRectRenderable(pPane->tCaptionRect) ) {
		xui_dock_window_slot_t* active = __xuiDockWindowAt(pData, activeWindow);
		xui_rect_t caption = pPane->tCaptionRect;
		float textRight = caption.fX + caption.fW - 8.0f;
		if ( pPane->tOptionRect.fW > 0.0f && pPane->tOptionRect.fX < textRight ) textRight = pPane->tOptionRect.fX - 4.0f;
		if ( pPane->tPinRect.fW > 0.0f && pPane->tPinRect.fX < textRight ) textRight = pPane->tPinRect.fX - 4.0f;
		if ( pPane->tCloseRect.fW > 0.0f && pPane->tCloseRect.fX < textRight ) textRight = pPane->tCloseRect.fX - 4.0f;
		ret = __xuiDockDrawFill(pProxy, pDraw, caption, c->iCaptionColor);
		if ( ret != XUI_OK ) return ret;
		if ( active != NULL ) {
			ret = __xuiDockDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=active->sTitle, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, __xuiDockRect(caption.fX + 8.0f, caption.fY, __xuiDockMax(0.0f, textRight - caption.fX - 8.0f), caption.fH), c->iCaptionTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
			if ( ret != XUI_OK ) return ret;
		}
		ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockRect(caption.fX, caption.fY + caption.fH - 1.0f, caption.fW, 1.0f), c->iBorderColor);
		if ( ret != XUI_OK ) return ret;
	}
	if ( __xuiDockRectRenderable(pPane->tTabStripRect) ) {
		ret = __xuiDockDrawFill(pProxy, pDraw, pPane->tTabStripRect, c->iPaneColor);
		if ( ret != XUI_OK ) return ret;
	}
	activeTab = __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
	for ( i = 0; i < pPane->iWindowCount; i++ ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pPane->arrWindows[i]);
		if ( (w != NULL) && (w->iWindow == activeWindow) && __xuiDockRectRenderable(w->tTabRect) ) {
			activeTab = w->tTabRect;
			activeTab.fY -= 2.0f;
			activeTab.fH += 2.0f;
			activeTab = xuiInternalSnapRect(activeTab);
			break;
		}
	}
	if ( __xuiDockRectRenderable(pPane->tTabStripRect) ) {
		line = __xuiDockRect(pPane->tTabStripRect.fX, pPane->tTabStripRect.fY + pPane->tTabStripRect.fH - 1.0f, pPane->tTabStripRect.fW, 1.0f);
		if ( __xuiDockRectRenderable(activeTab) ) {
			if ( activeTab.fX > pPane->tTabStripRect.fX ) {
				ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockRect(pPane->tTabStripRect.fX, line.fY, activeTab.fX - pPane->tTabStripRect.fX, 1.0f), c->iBorderColor);
				if ( ret != XUI_OK ) return ret;
			}
			if ( activeTab.fX + activeTab.fW < pPane->tTabStripRect.fX + pPane->tTabStripRect.fW ) {
				ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockRect(activeTab.fX + activeTab.fW, line.fY, pPane->tTabStripRect.fX + pPane->tTabStripRect.fW - (activeTab.fX + activeTab.fW), 1.0f), c->iBorderColor);
				if ( ret != XUI_OK ) return ret;
			}
		} else {
			ret = __xuiDockDrawFill(pProxy, pDraw, line, c->iBorderColor);
			if ( ret != XUI_OK ) return ret;
		}
	}
	for ( i = 0; i < pPane->iWindowCount; i++ ) {
		xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, pPane->arrWindows[i]);
		xui_rect_t tab;
		uint32_t fill;
		uint32_t border;
		uint32_t text;
		xui_rect_t close;
		float textRight;
		if ( w == NULL || w->tTabRect.fW <= 0.0f || w->tTabRect.fH <= 0.0f ) continue;
		if ( w->iWindow == activeWindow ) continue;
		tab = w->tTabRect;
		fill = ((pData->iHoverType == XUI_DOCK_PANEL_HIT_PANE_TAB || pData->iHoverType == XUI_DOCK_PANEL_HIT_PANE_TAB_CLOSE) && pData->iHoverWindow == w->iWindow) ? c->iTabHoverColor : c->iTabColor;
		border = c->iBorderColor;
		text = c->iTabTextColor;
		if ( !w->bDockable ) {
			border = __xuiDockStyleColor(pData, "dockpanel.tab.disabled_border_color", XUI_COLOR_RGBA(150, 174, 198, 155));
			text = __xuiDockStyleColor(pData, "dockpanel.tab.disabled_text_color", XUI_COLOR_RGBA(112, 132, 154, 185));
		}
		ret = __xuiDockDrawFill(pProxy, pDraw, tab, fill);
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockDrawEdgeRect(pProxy, pDraw, tab, border, 1, 1, 1, 1);
		if ( ret != XUI_OK ) return ret;
		close = w->tTabCloseRect;
		textRight = tab.fX + tab.fW - m->fTabPaddingX;
		if ( __xuiDockRectRenderable(close) && close.fX < textRight ) textRight = close.fX - 3.0f;
		ret = __xuiDockDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=w->sTitle, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, __xuiDockRect(tab.fX + m->fTabPaddingX, tab.fY, __xuiDockMax(0.0f, textRight - tab.fX - m->fTabPaddingX), tab.fH), text, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockDrawTabCloseButton(pProxy, pDraw, pData, close, text, pData->iHoverType == XUI_DOCK_PANEL_HIT_PANE_TAB_CLOSE && pData->iHoverWindow == w->iWindow);
		if ( ret != XUI_OK ) return ret;
	}
	if ( __xuiDockRectRenderable(activeTab) ) {
		xui_dock_window_slot_t* active = __xuiDockWindowAt(pData, activeWindow);
		ret = __xuiDockDrawFill(pProxy, pDraw, activeTab, c->iActiveTabColor);
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockDrawEdgeRect(pProxy, pDraw, activeTab, c->iBorderColor, 1, 1, 1, 0);
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockRect(activeTab.fX + 1.0f, activeTab.fY + 1.0f, __xuiDockMax(0.0f, activeTab.fW - 2.0f), 2.0f),
			__xuiDockStyleColor(pData, "dockpanel.tab.indicator_color", XUI_COLOR_RGBA(238, 126, 24, 255)));
		if ( ret != XUI_OK ) return ret;
		if ( active != NULL ) {
			xui_rect_t close = active->tTabCloseRect;
			float textRight = activeTab.fX + activeTab.fW - m->fTabPaddingX;
			if ( __xuiDockRectRenderable(close) && close.fX < textRight ) textRight = close.fX - 3.0f;
			ret = __xuiDockDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=active->sTitle, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, __xuiDockRect(activeTab.fX + m->fTabPaddingX, activeTab.fY + 2.0f, __xuiDockMax(0.0f, textRight - activeTab.fX - m->fTabPaddingX), __xuiDockMax(0.0f, activeTab.fH - 2.0f)), c->iActiveTabTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
			if ( ret != XUI_OK ) return ret;
			ret = __xuiDockDrawTabCloseButton(pProxy, pDraw, pData, close, c->iActiveTabTextColor, pData->iHoverType == XUI_DOCK_PANEL_HIT_PANE_TAB_CLOSE && pData->iHoverWindow == active->iWindow);
			if ( ret != XUI_OK ) return ret;
		}
	}
	if ( pPane->bOverflow && pPane->tOverflowRect.fW > 0.0f && pPane->tOverflowRect.fH > 0.0f ) {
		ret = __xuiDockDrawPaneButton(pWidget, pProxy, pDraw, pData, pPane->tOverflowRect, "dock_pane_option_overflow", pData->iHoverType == XUI_DOCK_PANEL_HIT_PANE_OVERFLOW && pData->iHoverPane == pPane->iPane, 1);
		if ( ret != XUI_OK ) return ret;
	}
	ret = __xuiDockDrawTabScrollButton(pProxy, pDraw, pData,
		pPane->tScrollBackwardRect, -1,
		pData->iHoverType == XUI_DOCK_PANEL_HIT_PANE_SCROLL_BACKWARD &&
		pData->iHoverPane == pPane->iPane);
	if ( ret != XUI_OK ) return ret;
	ret = __xuiDockDrawTabScrollButton(pProxy, pDraw, pData,
		pPane->tScrollForwardRect, 1,
		pData->iHoverType == XUI_DOCK_PANEL_HIT_PANE_SCROLL_FORWARD &&
		pData->iHoverPane == pPane->iPane);
	if ( ret != XUI_OK ) return ret;
	ret = __xuiDockDrawPaneButton(pWidget, pProxy, pDraw, pData, pPane->tCloseRect, "dock_pane_close", pData->iHoverType == XUI_DOCK_PANEL_HIT_PANE_CLOSE && pData->iHoverPane == pPane->iPane, 1);
	if ( ret != XUI_OK ) return ret;
	ret = __xuiDockDrawPaneButton(pWidget, pProxy, pDraw, pData, pPane->tPinRect, "dock_pane_auto_hide", pData->iHoverType == XUI_DOCK_PANEL_HIT_PANE_PIN && pData->iHoverPane == pPane->iPane, __xuiDockPaneCanAutoHide(pData, pPane));
	if ( ret != XUI_OK ) return ret;
	ret = __xuiDockDrawPaneButton(pWidget, pProxy, pDraw, pData, pPane->tOptionRect, "dock_pane_option", pData->iHoverType == XUI_DOCK_PANEL_HIT_PANE_OPTION && pData->iHoverPane == pPane->iPane, 1);
	if ( ret != XUI_OK ) return ret;
	ret = __xuiDockDrawStroke(pProxy, pDraw, pPane->tRect, m->fBorderWidth, c->iBorderColor);
	return ret;
}

static int __xuiDockDrawAutoHide(xui_widget pWidget, xui_draw_context pDraw, xui_dock_panel_data_t* pData, xui_proxy pProxy)
{
	xui_font pFont = __xuiDockResolveFont(pWidget, pData->pFont);
	int i;
	int ret;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		xui_dock_window_slot_t* w = &pData->arrWindows[i];
		uint32_t fill;
		uint32_t border;
		xui_rect_t icon;
		xui_rect_t text;
		int iRegion;
		int hot;
		int active;
		if ( !w->bUsed || w->iState != XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) continue;
		if ( !__xuiDockRectRenderable(w->tAutoHideRect) ) continue;
		iRegion = __xuiDockWindowAutoHideRegion(w);
		hot = (pData->iHoverType == XUI_DOCK_PANEL_HIT_AUTO_HIDE && pData->iHoverWindow == i);
		active = (pData->iAutoHideExpandWindow == w->iWindow);
		fill = (hot || active) ? __xuiDockColors(pData)->iAutoHideHoverColor : __xuiDockColors(pData)->iAutoHideColor;
		border = (hot || active) ? __xuiDockStyleColor(pData, "dockpanel.auto_hide.border_color",
			XUI_COLOR_RGBA(229, 195, 101, 255)) : __xuiDockColors(pData)->iBorderColor;
		ret = __xuiDockDrawFill(pProxy, pDraw, w->tAutoHideRect, fill);
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockDrawStroke(pProxy, pDraw, w->tAutoHideRect, 1.0f, border);
		if ( ret != XUI_OK ) return ret;
		if ( iRegion == XUI_DOCK_PANEL_REGION_RIGHT ) {
			icon = __xuiDockRect(w->tAutoHideRect.fX + (w->tAutoHideRect.fW - 16.0f) * 0.5f,
				w->tAutoHideRect.fY + 3.0f, 16.0f, 15.0f);
		} else if ( iRegion == XUI_DOCK_PANEL_REGION_LEFT ) {
			icon = __xuiDockRect(w->tAutoHideRect.fX + (w->tAutoHideRect.fW - 16.0f) * 0.5f,
				w->tAutoHideRect.fY + w->tAutoHideRect.fH - 18.0f, 16.0f, 15.0f);
		} else {
			icon = __xuiDockRect(w->tAutoHideRect.fX + 3.0f, w->tAutoHideRect.fY + 3.0f, 16.0f, 15.0f);
		}
		if ( icon.fX + icon.fW <= w->tAutoHideRect.fX + w->tAutoHideRect.fW && icon.fY + icon.fH <= w->tAutoHideRect.fY + w->tAutoHideRect.fH ) {
			if ( __xuiDockHasStyleColor(pData, "dockpanel.button.icon_color") ) {
				ret = __xuiDockDrawPaneIconFallback(pProxy, pDraw, "dock_pane_dock", icon,
					__xuiDockStyleColor(pData, "dockpanel.button.icon_color", XUI_COLOR_WHITE));
			} else {
				ret = __xuiDockDrawBuiltinAsset(pWidget, pProxy, pDraw, "dock_pane_dock", icon, XUI_COLOR_WHITE);
			}
			if ( ret != XUI_OK ) ret = __xuiDockDrawPaneIconFallback(pProxy, pDraw, "dock_pane_dock", icon,
				__xuiDockStyleColor(pData, "dockpanel.button.icon_color", __xuiDockColors(pData)->iButtonColor));
			if ( ret != XUI_OK ) return ret;
		}
		if ( iRegion == XUI_DOCK_PANEL_REGION_LEFT || iRegion == XUI_DOCK_PANEL_REGION_RIGHT ) {
			if ( pFont == NULL || w->bAutoHideLabelDirty || w->pAutoHideLabelFont != pFont ) continue;
			ret = __xuiDockDrawAutoHideSideTitle(pProxy, pDraw, w, iRegion, __xuiDockColors(pData)->iTabTextColor);
			if ( ret != XUI_OK ) return ret;
		} else {
			text = __xuiDockRect(w->tAutoHideRect.fX + 22.0f, w->tAutoHideRect.fY, __xuiDockMax(0.0f, w->tAutoHideRect.fW - 26.0f), w->tAutoHideRect.fH);
			if ( text.fW > 8.0f ) {
				ret = __xuiDockDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=w->sTitle, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, text, __xuiDockColors(pData)->iTabTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
				if ( ret != XUI_OK ) return ret;
			}
		}
	}
	return XUI_OK;
}

static int __xuiDockDrawDragPreview(xui_widget pWidget, xui_draw_context pDraw, xui_dock_panel_data_t* pData, xui_proxy pProxy, float fOffsetX, float fOffsetY)
{
	xui_rect_t r;
	xui_dock_drop_info_t indicator;
	int bHasPreview;
	int ret;
	if ( pData == NULL ) return XUI_OK;
	bHasPreview = pData->tDragPreview.bValid && pData->tDragPreview.tRect.fW > 0.0f && pData->tDragPreview.tRect.fH > 0.0f;
	if ( !bHasPreview && !pData->tDragIndicator.bValid ) return XUI_OK;
	if ( bHasPreview ) {
		r = __xuiDockOffsetRect(pData->tDragPreview.tRect, fOffsetX, fOffsetY);
		if ( pData->iDragInsertIndex >= 0 ) {
			ret = __xuiDockDrawFill(pProxy, pDraw, __xuiDockInset(r, -1.0f, 0.0f),
				__xuiDockStyleColor(pData, "dockpanel.drag.insert_border_color", XUI_COLOR_RGBA(255, 255, 255, 210)));
			if ( ret != XUI_OK ) return ret;
			return __xuiDockDrawFill(pProxy, pDraw, r, __xuiDockColors(pData)->iFocusColor);
		}
		ret = __xuiDockDrawFill(pProxy, pDraw, r,
			__xuiDockStyleColor(pData, "dockpanel.drag.preview_color", XUI_COLOR_RGBA(47, 125, 214, 54)));
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockDrawStroke(pProxy, pDraw, r, 2.0f,
			__xuiDockStyleColor(pData, "dockpanel.drag.preview_border_color", XUI_COLOR_RGBA(47, 125, 214, 220)));
		if ( ret != XUI_OK ) return ret;
		ret = __xuiDockDrawStroke(pProxy, pDraw, __xuiDockInset(r, 3.0f, 3.0f), 1.0f,
			__xuiDockStyleColor(pData, "dockpanel.drag.preview_inner_border_color", XUI_COLOR_RGBA(255, 255, 255, 150)));
		if ( ret != XUI_OK ) return ret;
	}
	indicator = pData->tDragIndicator;
	if ( !indicator.bValid && bHasPreview ) indicator = pData->tDragPreview;
	if ( pWidget != NULL && indicator.bValid ) {
		xui_rect_t target;
		xui_rect_t dst;
		const char* asset;
		if ( indicator.iPane >= 0 && indicator.iPane < XUI_DOCK_PANEL_PANE_CAPACITY && pData->arrPanes[indicator.iPane].bUsed ) {
			target = __xuiDockOffsetRect(pData->arrPanes[indicator.iPane].tRect, fOffsetX, fOffsetY);
			dst = __xuiDockRect(target.fX + (target.fW - 88.0f) * 0.5f, target.fY + (target.fH - 88.0f) * 0.5f, 88.0f, 88.0f);
			asset = __xuiDockPaneIndicatorAssetName(indicator.iSide);
			(void)__xuiDockDrawBuiltinAsset(pWidget, pProxy, pDraw, asset, dst,
				__xuiDockStyleColor(pData, "dockpanel.drag.indicator_color", XUI_COLOR_WHITE));
		} else {
			target = __xuiDockOffsetRect(xuiWidgetGetContentRect(pWidget), fOffsetX, fOffsetY);
			switch ( indicator.iRegion ) {
			case XUI_DOCK_PANEL_REGION_LEFT:
				dst = __xuiDockRect(target.fX + 18.0f, target.fY + (target.fH - 29.0f) * 0.5f, 31.0f, 29.0f);
				break;
			case XUI_DOCK_PANEL_REGION_RIGHT:
				dst = __xuiDockRect(target.fX + target.fW - 49.0f, target.fY + (target.fH - 29.0f) * 0.5f, 31.0f, 29.0f);
				break;
			case XUI_DOCK_PANEL_REGION_TOP:
				dst = __xuiDockRect(target.fX + (target.fW - 29.0f) * 0.5f, target.fY + 18.0f, 29.0f, 32.0f);
				break;
			case XUI_DOCK_PANEL_REGION_BOTTOM:
				dst = __xuiDockRect(target.fX + (target.fW - 29.0f) * 0.5f, target.fY + target.fH - 49.0f, 29.0f, 31.0f);
				break;
			default:
				dst = __xuiDockRect(target.fX + (target.fW - 31.0f) * 0.5f, target.fY + (target.fH - 31.0f) * 0.5f, 31.0f, 31.0f);
				break;
			}
			asset = __xuiDockPanelIndicatorAssetName(indicator.iRegion);
			(void)__xuiDockDrawBuiltinAsset(pWidget, pProxy, pDraw, asset, dst,
				__xuiDockStyleColor(pData, "dockpanel.drag.indicator_color", XUI_COLOR_WHITE));
		}
	}
	return XUI_OK;
}


static int __xuiDockPreparePaint(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_font pFont;
	int bFontChanged;
	int iRet;
	if ( pData == NULL ) return XUI_OK;
	pFont = __xuiDockResolveFont(pWidget, pData->pFont);
	bFontChanged = pFont != pData->pMenuFont;
	iRet = __xuiDockSyncMenuFonts(pData, pFont, 0);
	if ( iRet != XUI_OK ) return iRet;
	if ( bFontChanged ) {
		xui_proxy pProxy = xuiInternalContextGetProxy(pContext);
		for ( int i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; ++i ) {
			xui_dock_window_slot_t* pWin = &pData->arrWindows[i];
			if ( pWin->bUsed && pWin->iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE )
				(void)__xuiDockPrepareAutoHideLabel(pProxy, pFont, pWin);
		}
	}
	(void)__xuiDockColors(pData);
	if ( !bFontChanged && !pData->bChromeColorsDirty ) return XUI_OK;
	__xuiDockInvalidate(pWidget, 0);
	/* Detached overlays are prepared after the owner's root, not as child caches. */
	if ( pData->pDragOverlayWidget != NULL )
		(void)xuiWidgetInvalidate(pData->pDragOverlayWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( pContext->pDragAdornerOwner == pData->pWidget && pContext->iDragAdornerPrimitiveCount == 1 ) {
		uint32_t iColor = pContext->arrDragAdornerPrimitives[0].iType == XUI_DRAG_ADORNER_RECT_FILL ?
			__xuiDockColors(pData)->iSplitterActiveColor : __xuiDockColors(pData)->iFloatBorderColor;
		(void)xuiInternalDragAdornerSetColor(pContext, pData->pWidget, 0, iColor);
	}
	pData->bChromeColorsDirty = 0;
	return XUI_OK;
}

static int __xuiDockCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_dock_panel_data_t* pData;
	xui_proxy pProxy;
	xui_rect_t r;
	int i;
	int ret;
	(void)iStateId;
	pData = (xui_dock_panel_data_t*)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	r = xuiWidgetGetContentRect(pWidget);
	ret = __xuiDockDrawFill(pProxy, pDraw, r, __xuiDockColors(pData)->iBackgroundColor);
	if ( ret != XUI_OK ) return ret;
	for ( i = 0; i < XUI_DOCK_PANEL_REGION_COUNT; i++ ) {
		if ( pData->arrRegions[i].iRootNode >= 0 ) {
			ret = __xuiDockDrawFill(pProxy, pDraw, pData->arrRegions[i].tRect, __xuiDockColors(pData)->iPaneColor);
			if ( ret != XUI_OK ) return ret;
		}
		if ( pData->arrRegions[i].tSplitterRect.fW > 0.0f && pData->arrRegions[i].tSplitterRect.fH > 0.0f ) {
			uint32_t color = (pData->iDragType == XUI_DOCK_DRAG_SPLITTER && pData->iDragRegion == i) ? __xuiDockColors(pData)->iSplitterActiveColor :
				((pData->iHoverType == XUI_DOCK_PANEL_HIT_SPLITTER && pData->iHoverRegion == i) ? __xuiDockColors(pData)->iSplitterHoverColor : __xuiDockColors(pData)->iSplitterColor);
			ret = __xuiDockDrawFill(pProxy, pDraw, pData->arrRegions[i].tSplitterRect, color);
			if ( ret != XUI_OK ) return ret;
		}
	}
	for ( i = 0; i < XUI_DOCK_PANEL_NODE_CAPACITY; i++ ) {
		xui_dock_node_slot_t* n = &pData->arrNodes[i];
		uint32_t color;
		if ( !n->bUsed || n->iType != XUI_DOCK_NODE_SPLIT ) continue;
		color = (pData->iDragType == XUI_DOCK_DRAG_SPLITTER && pData->iDragNode == i) ? __xuiDockColors(pData)->iSplitterActiveColor :
			((pData->iHoverType == XUI_DOCK_PANEL_HIT_SPLITTER && pData->iHoverNode == i) ? __xuiDockColors(pData)->iSplitterHoverColor : __xuiDockColors(pData)->iSplitterColor);
		ret = __xuiDockDrawFill(pProxy, pDraw, n->tSplitterRect, color);
		if ( ret != XUI_OK ) return ret;
	}
	for ( i = 0; i < XUI_DOCK_PANEL_PANE_CAPACITY; i++ ) {
		ret = __xuiDockDrawPane(pWidget, pDraw, pData, &pData->arrPanes[i], pProxy);
		if ( ret != XUI_OK ) return ret;
	}
	ret = __xuiDockDrawAutoHide(pWidget, pDraw, pData, pProxy);
	if ( ret != XUI_OK ) return ret;
	return XUI_OK;
}

static int __xuiDockDragOverlayRender(xui_widget pOverlay, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_widget pWidget;
	xui_dock_panel_data_t* pData;
	xui_proxy pProxy;
	(void)iStateId;
	pWidget = (xui_widget)pUser;
	if ( (pOverlay == NULL) || (pDraw == NULL) || (pWidget == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return __xuiDockDrawDragPreview(pWidget, pDraw, pData, pProxy, 0.0f, 0.0f);
}

static void __xuiDockDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_OVERLAY;
	pLayout->iWidthMode = XUI_SIZE_FILL;
	pLayout->iHeightMode = XUI_SIZE_FILL;
	pLayout->iFlowMode = XUI_FLOW_ABSOLUTE;
	pLayout->iOverflow = XUI_OVERFLOW_CLIP;
	pLayout->iAlignX = XUI_ALIGN_STRETCH;
	pLayout->iAlignY = XUI_ALIGN_STRETCH;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fPreferredWidth = 640.0f;
	pLayout->fPreferredHeight = 420.0f;
	pLayout->fMinWidth = 240.0f;
	pLayout->fMinHeight = 160.0f;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fGrow = 1.0f;
	pLayout->fShrink = 1.0f;
}

static void __xuiDockDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiDockPanelInitEvents(xui_widget pWidget)
{
	int ret;
	ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_WHEEL, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_CONTEXT_MENU, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiDockPanelEvent, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiDockPanelEvent, NULL);
	return ret;
}

static int __xuiDockPanelInitMenus(xui_widget pWidget, xui_dock_panel_data_t* pData)
{
	xui_menu_desc_t desc;
	int ret;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(&desc, 0, sizeof(desc));
	desc.iSize = sizeof(desc);
	desc.pOwner = pWidget;
	pData->pMenuFont = desc.pFont = __xuiDockResolveFont(pWidget, pData->pFont);
	ret = xuiInternalMenuCreatePart(pWidget,&pData->pOptionMenu,&desc);
	if ( ret != XUI_OK ) return ret;
	ret = xuiMenuSetSelect(pData->pOptionMenu, __xuiDockMenuSelect, pWidget);
	if ( ret == XUI_OK ) ret = xuiInternalMenuCreatePart(pWidget,&pData->pOverflowMenu,&desc);
	if ( ret == XUI_OK ) ret = xuiMenuSetSelect(pData->pOverflowMenu, __xuiDockMenuSelect, pWidget);
	if ( ret != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pOptionMenu);
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pOverflowMenu);
		pData->pOptionMenu = NULL;
		pData->pOverflowMenu = NULL;
		return ret;
	}
	return XUI_OK;
}

static int __xuiDockPanelInitDragOverlay(xui_widget pWidget, xui_dock_panel_data_t* pData)
{
	xui_cache_policy_t policy;
	xui_widget pOverlay;
	int ret;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pDragOverlayWidget != NULL ) return XUI_OK;
	pOverlay = NULL;
	ret = xuiInternalWidgetCreatePart(pWidget,NULL,&pOverlay,NULL);
	if ( ret != XUI_OK ) return ret;
	__xuiDockDefaultCachePolicy(&policy);
	(void)xuiWidgetSetLayoutType(pOverlay, XUI_LAYOUT_MANUAL);
	(void)xuiWidgetSetFlowMode(pOverlay, XUI_FLOW_ABSOLUTE);
	(void)xuiWidgetSetOverflow(pOverlay, XUI_OVERFLOW_VISIBLE);
	(void)xuiWidgetSetFocusable(pOverlay, 0);
	(void)xuiWidgetSetTabStop(pOverlay, 0);
	(void)xuiWidgetSetEnabled(pOverlay, 0);
	(void)xuiWidgetSetHitTestVisible(pOverlay, 0);
	(void)xuiWidgetSetLayer(pOverlay, XUI_LAYER_DRAG, XUI_WINDOW_Z_TOPMOST + 200);
	(void)xuiWidgetSetCachePolicy(pOverlay, &policy);
	(void)xuiWidgetSetCacheRenderCallback(pOverlay, __xuiDockDragOverlayRender, pWidget);
	(void)xuiWidgetSetVisible(pOverlay, 0);
	ret = xuiInternalWidgetOverlayAttachPart(pWidget,pWidget,pOverlay,
		XUI_LAYER_DRAG, XUI_WINDOW_Z_TOPMOST + 200);
	if ( ret != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pOverlay);
		return ret;
	}
	pData->pDragOverlayWidget = pOverlay;
	(void)xuiInternalWidgetBindPartSlot(pWidget,pOverlay,&pData->pDragOverlayWidget);
	return XUI_OK;
}

static int __xuiDockPanelInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_dock_panel_data_t* pData;
	int ret;
	(void)pUser;
	if ( (pWidget == NULL) || (pTypeData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = (xui_dock_panel_data_t*)pTypeData;
	__xuiDockDefaults(pData);
	pData->pWidget = pWidget;
	pData->pLayoutContext = pWidget->pContext->pLayoutContext;
	__xuiDockApplyDesc(pData, (const xui_dock_panel_desc_t*)pCreateData);
	(void)xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_OVERLAY);
	(void)xuiWidgetSetFlowMode(pWidget, XUI_FLOW_ABSOLUTE);
	(void)xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	(void)xuiWidgetSetFocusable(pWidget, 1);
	(void)xuiWidgetSetTabStop(pWidget, 1);
	ret = __xuiDockPanelInitMenus(pWidget, pData);
	if ( ret == XUI_OK ) ret = __xuiDockPanelInitDragOverlay(pWidget, pData);
	if ( ret == XUI_OK ) ret = __xuiDockPanelInitEvents(pWidget);
	if ( ret == XUI_OK ) ret = xuiWidgetSetTooltipResolver(pWidget, __xuiDockTooltipResolve, NULL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetAccessibilityProvider(pWidget,
		__xuiDockAccessibleCount, __xuiDockAccessibleGet,
		__xuiDockAccessibleAction, pData);
	return ret;
}

static void __xuiDockPanelDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_dock_panel_data_t* pData = (xui_dock_panel_data_t*)pTypeData;
	xui_proxy pProxy = (pWidget != NULL) ? xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget)) : NULL;
	int i;
	(void)pUser;
	if ( pData != NULL ) {
		__xuiDockWatchAutoHideReturnFocus(pData, NULL);
		(void)__xuiDockCancelPointerInteraction(pWidget, pData);
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pOptionMenu);
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pOverflowMenu);
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pDragOverlayWidget);
		pData->pDragOverlayWidget = NULL;
		for ( i = 0; i < XUI_DOCK_PANEL_MENU_TITLE_COUNT; ++i ) {
			xrtFree(pData->arrMenuTitle[i]);
			pData->arrMenuTitle[i] = NULL;
		}
		for ( i = 0; i < XUI_DOCK_PANEL_TOOLTIP_TEXT_COUNT; ++i ) {
			xrtFree(pData->arrTooltipText[i]);
			pData->arrTooltipText[i] = NULL;
		}
		for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; ++i ) {
			__xuiDockReleaseAutoHideLabel(pProxy, &pData->arrWindows[i]);
		}
		for ( i = 0; i < XUI_DOCK_PANEL_NODE_CAPACITY; ++i ) {
			if ( pData->arrNodes[i].bUsed ) __xuiDockDestroyLayoutNode(pData, &pData->arrNodes[i]);
		}
		if ( xLayoutNodeIsValid(pData->pLayoutContext, pData->iRegionLayoutRoot) ) {
			xLayoutNodeDestroy(pData->pLayoutContext, pData->iRegionLayoutRoot);
		}
		memset(pData, 0, sizeof(*pData));
	}
}

static void __xuiDockSurfaceSlots(xui_widget widget,void* raw,xui_surface_slot_array_t* slots)
{
    (void)widget;
    xui_dock_panel_data_t* data=raw;
    static const size_t offsets[]={offsetof(xui_dock_window_slot_t,pIconSurface)};
    *slots=(xui_surface_slot_array_t){data->arrWindows,XUI_DOCK_PANEL_WINDOW_CAPACITY,sizeof(data->arrWindows[0]),offsets,1};
}
static bool __xuiDockWindowValueReady(xvalue* pValue)
{
	if ( pValue == NULL ) return true;
	xrtownershipref ref = xrtValueOwnership(pValue);
	size_t count = 0;
	return ref.Ops->Count(ref.Data, &count);
}

static bool __xuiDockWindowValuesReady(const xui_dock_panel_data_t* pData)
{
	if ( pData == NULL || pData->ppWindowValues == NULL ) return true;
	for ( int i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; ++i )
		if ( !__xuiDockWindowValueReady(pData->ppWindowValues[i]) ) return false;
	return true;
}

static void __xuiDockDropWindowValues(xui_context context, xvalue** ppValues, int* status, xerror** first)
{
	if ( ppValues == NULL ) return;
	for ( int i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; ++i ) {
		if ( ppValues[i] == NULL ) continue;
		xrtValueRelease(ppValues[i]);
		xuiInternalContextCleanupOutcome(context, XUI_OK, status, first);
	}
	xrtFree(ppValues);
}

static bool __xuiDockTraceCaches(xui_widget widget,const void* raw,xrtownershipvisitor visit,void* user)
{
    const xui_dock_panel_data_t* data=raw;
    if(!data)return true;
    if(data->ppWindowValues)
        for(int i=0;i<XUI_DOCK_PANEL_WINDOW_CAPACITY;++i){
            xvalue* value=data->ppWindowValues[i];
            if(value && !visit(xrtValueOwnership(value),user))return false;
        }
    if(!widget->pContext->pOwnedProxy)return true;
    for(size_t i=0;i<XUI_DOCK_PANEL_WINDOW_CAPACITY;++i){
        const xui_dock_window_slot_t* window=&data->arrWindows[i];
        if(window->bAutoHideLabelUpdating)return false;
        if(window->pAutoHideLabelSurface && !visit(xuiSurfaceOwnership(window->pAutoHideLabelSurface),user))return false;
    }
    return true;
}
static int __xuiDockDestroyReady(xui_widget widget,const void* raw)
{
    (void)widget;const xui_dock_panel_data_t* data=raw;
    if(!data)return XUI_OK;
    if(data->bClearingWindowValues)return XUI_ERROR_BUSY;
    for(size_t i=0;i<XUI_DOCK_PANEL_WINDOW_CAPACITY;++i)
        if(data->arrWindows[i].bAutoHideLabelUpdating)return XUI_ERROR_BUSY;
    return __xuiDockWindowValuesReady(data) ? XUI_OK : XUI_ERROR_BUSY;
}
static int __xuiDockDestroyPrepare(xui_widget widget,void* raw,bool* complete)
{
    xui_dock_panel_data_t* data=raw;
    xui_proxy proxy=xuiInternalContextGetProxy(widget->pContext);
    if(proxy && xuiProxyIsOwned(proxy) && !xuiInternalProxyCreator(proxy)){
        *complete=false;return XUI_ERROR_BUSY;
    }
    int status=XUI_OK;xerror* first=NULL;*complete=true;
    for(size_t i=0;i<XUI_DOCK_PANEL_WINDOW_CAPACITY;++i){
        int next=__xuiDockReleaseAutoHideLabel(proxy,&data->arrWindows[i]);
        xuiInternalContextCleanupOutcome(widget->pContext,next,&status,&first);
        if(data->arrWindows[i].pAutoHideLabelSurface || data->arrWindows[i].bAutoHideLabelUpdating){
            *complete=false;break;
        }
    }
    if(*complete && data->ppWindowValues){
        xrtownershipscope mutation={0};
        xvalue** ppRetired=NULL;
        if(xrtOwnershipMutationBegin(&mutation)){
            if(__xuiDockWindowValuesReady(data)){
                ppRetired=data->ppWindowValues;
                data->ppWindowValues=NULL;
            }
            if(!xrtOwnershipScopeEnd(&mutation))abort();
        }
        if(ppRetired){
            __xuiDockDropWindowValues(widget->pContext,ppRetired,&status,&first);
        }else{
            *complete=false;
            xuiInternalContextCleanupOutcome(widget->pContext,XUI_ERROR_BUSY,&status,&first);
        }
    }
    xrtSetErrorTake(first);return status;
}

static xui_dock_panel_data_t* __xuiDockPanelGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;
	if ( !xuiInternalWidgetIsValid(pWidget) ) return NULL;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "dockpanel");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) return NULL;
	return (xui_dock_panel_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiDockPanelQueryCursor(xui_widget pWidget, int iX, int iY, void* pUser)
{
	xui_dock_panel_data_t* pData = (xui_dock_panel_data_t*)pUser;
	xui_dock_hit_t tHit;
	xui_rect_t tWorld;
	int iOrientation = -1;

	if ( pData == NULL ) return XUI_CURSOR_INHERIT;
	if ( !xuiWidgetGetEnabled(pWidget) ) return XUI_CURSOR_NOT_ALLOWED;
	if ( pData->iDragType == XUI_DOCK_DRAG_SPLITTER ) {
		if ( pData->iDragNode >= 0 ) {
			xui_dock_node_slot_t* pNode = __xuiDockNodeAt(pData, pData->iDragNode);
			if ( pNode != NULL ) iOrientation = pNode->iOrientation;
		} else if ( pData->iDragRegion == XUI_DOCK_PANEL_REGION_LEFT ||
		            pData->iDragRegion == XUI_DOCK_PANEL_REGION_RIGHT ) {
			iOrientation = XUI_DOCK_ORIENTATION_VERTICAL;
		} else if ( pData->iDragRegion == XUI_DOCK_PANEL_REGION_TOP ||
		            pData->iDragRegion == XUI_DOCK_PANEL_REGION_BOTTOM ) {
			iOrientation = XUI_DOCK_ORIENTATION_HORIZONTAL;
		}
	} else if ( pData->iDragType == XUI_DOCK_DRAG_AUTO_HIDE_RESIZE ) {
		if ( pData->iDragRegion == XUI_DOCK_PANEL_REGION_LEFT ||
		     pData->iDragRegion == XUI_DOCK_PANEL_REGION_RIGHT ) {
			iOrientation = XUI_DOCK_ORIENTATION_VERTICAL;
		} else if ( pData->iDragRegion == XUI_DOCK_PANEL_REGION_TOP ||
		            pData->iDragRegion == XUI_DOCK_PANEL_REGION_BOTTOM ) {
			iOrientation = XUI_DOCK_ORIENTATION_HORIZONTAL;
		}
	} else {
		tWorld = xuiWidgetGetWorldRect(pWidget);
		if ( __xuiDockHitLocal(pData, (float)iX - tWorld.fX, (float)iY - tWorld.fY, &tHit) ) {
			if ( tHit.iType == XUI_DOCK_PANEL_HIT_PANE_CLOSE ||
			     tHit.iType == XUI_DOCK_PANEL_HIT_PANE_PIN ||
			     tHit.iType == XUI_DOCK_PANEL_HIT_PANE_OPTION ||
			     tHit.iType == XUI_DOCK_PANEL_HIT_PANE_OVERFLOW ||
			     tHit.iType == XUI_DOCK_PANEL_HIT_PANE_SCROLL_BACKWARD ||
			     tHit.iType == XUI_DOCK_PANEL_HIT_PANE_SCROLL_FORWARD ||
			     tHit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB_CLOSE ||
			     tHit.iType == XUI_DOCK_PANEL_HIT_AUTO_HIDE_PIN ||
			     tHit.iType == XUI_DOCK_PANEL_HIT_AUTO_HIDE_CLOSE ) {
				return XUI_CURSOR_ARROW;
			}
			if ( tHit.iType == XUI_DOCK_PANEL_HIT_AUTO_HIDE || tHit.iType == XUI_DOCK_PANEL_HIT_AUTO_HIDE_PANEL ) {
				return XUI_CURSOR_MOVE;
			}
			if ( tHit.iType == XUI_DOCK_PANEL_HIT_SPLITTER ) {
				if ( tHit.iNode >= 0 ) {
					xui_dock_node_slot_t* pNode = __xuiDockNodeAt(pData, tHit.iNode);
					if ( pNode != NULL ) iOrientation = pNode->iOrientation;
				} else if ( tHit.iRegion == XUI_DOCK_PANEL_REGION_LEFT ||
				            tHit.iRegion == XUI_DOCK_PANEL_REGION_RIGHT ) {
					iOrientation = XUI_DOCK_ORIENTATION_VERTICAL;
				} else if ( tHit.iRegion == XUI_DOCK_PANEL_REGION_TOP ||
				            tHit.iRegion == XUI_DOCK_PANEL_REGION_BOTTOM ) {
					iOrientation = XUI_DOCK_ORIENTATION_HORIZONTAL;
				}
			}
		}
	}
	if ( iOrientation == XUI_DOCK_ORIENTATION_VERTICAL ) return XUI_CURSOR_RESIZE_EW;
	if ( iOrientation == XUI_DOCK_ORIENTATION_HORIZONTAL ) return XUI_CURSOR_RESIZE_NS;
	return XUI_CURSOR_INHERIT;
}

XUI_API xui_widget_type xuiDockPanelGetType(xui_context pContext)
{
	xui_widget_type pType;
	xui_widget_type_desc_t desc;
	xui_layout_t layout;
	xui_cache_policy_t policy;
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "dockpanel");
	if ( pType != NULL ) {
		pType->onPreparePaint = __xuiDockPreparePaint;
		__xuiDockRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&desc, 0, sizeof(desc));
	desc.iSize = sizeof(desc);
	desc.sName = "dockpanel";
	desc.pParent = xuiWidgetGetBaseType();
	desc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	desc.iTypeDataSize = sizeof(xui_dock_panel_data_t);
	desc.onInit = __xuiDockPanelInit;
	desc.onDestroy = __xuiDockPanelDestroy;
	desc.onLayoutPrepare = __xuiDockPanelPrepare;
	desc.onLayoutChildren = __xuiDockPanelLayoutChildren;
	desc.onLayoutComplete = __xuiDockPanelLayoutComplete;
	desc.onCacheRender = __xuiDockCacheRender;
	desc.onQueryCursor = __xuiDockPanelQueryCursor;
	__xuiDockDefaultLayout(&layout);
	__xuiDockDefaultCachePolicy(&policy);
	desc.tLayout = layout;
	desc.tCachePolicy = policy;
	if ( xuiWidgetRegisterType(pContext, &pType, &desc) != XUI_OK ) return NULL;
	/* Rail presses need the focused editor until expansion records its return target. */
	pType->iFlags |= XUI_INTERNAL_WIDGET_TYPE_PRESERVE_POINTER_FOCUS;
	pType->onPreparePaint = __xuiDockPreparePaint;
	__xuiDockRegisterStyleProperties(pContext, pType);
	    static const size_t fontOffsets[]={offsetof(xui_dock_panel_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	/* Pane and window titles all use this slot. The public menus are synced separately. */
	pType->iDefaultFontSlot = 1;
    pType->onSurfaceSlots=__xuiDockSurfaceSlots;
    pType->onTraceOwnership=__xuiDockTraceCaches;
    pType->onDestroyReady=__xuiDockDestroyReady;
    pType->onDestroyPrepare=__xuiDockDestroyPrepare;
    return pType;
}

XUI_API int xuiDockPanelCreate(xui_context pContext, xui_widget* ppWidget, const xui_dock_panel_desc_t* pDesc)
{
	xui_widget_type pType;
	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiDockDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiDockPanelGetType(pContext);
	if ( pType == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

static int __xuiDockClear(xui_widget pWidget, xui_dock_panel_data_t* pData, xvalue*** pppRetired)
{
	xui_proxy pProxy;
	xlayout_context_t* pLayoutContext;
	xui_font pFont;
	xui_font pMenuFont;
	int bOptionMenuFontOverride;
	int bOverflowMenuFontOverride;
	xui_dock_panel_metrics_t metrics;
	xui_dock_panel_colors_t colors;
	xui_dock_window_state_proc onStateChanged;
	void* pStateUser;
	xui_dock_active_proc onActiveChanged;
	void* pActiveUser;
	xui_dock_window_close_proc onClose;
	void* pCloseUser;
	xui_dock_context_proc onContext;
	void* pContextUser;
	xui_widget pOptionMenu;
	xui_widget pOverflowMenu;
	xui_widget pDragOverlayWidget;
	char* arrMenuTitle[XUI_DOCK_PANEL_MENU_TITLE_COUNT];
	char* arrTooltipText[XUI_DOCK_PANEL_TOOLTIP_TEXT_COUNT];
	uint64_t iModelGeneration;
	int iChangeCount;
	int iLayoutChangeCount;
	int iWindowChangeCount;
	int bTabScrollButtonsVisible;
	int i;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pData->pFont,pWidget->bTypeInitialized!=0,true,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
    xui_surface_slot_update_t surfaces[XUI_DOCK_PANEL_WINDOW_CAPACITY]={0};
    xui_surface* slots[XUI_DOCK_PANEL_WINDOW_CAPACITY];
    xui_surface values[XUI_DOCK_PANEL_WINDOW_CAPACITY]={0};
    for(i=0;i<XUI_DOCK_PANEL_WINDOW_CAPACITY;++i)slots[i]=&pData->arrWindows[i].pIconSurface;
    int surfaceStatus=xuiInternalSurfaceSlotsPrepare(pWidget,XUI_DOCK_PANEL_WINDOW_CAPACITY,slots,values,surfaces);
    if(surfaceStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,surfaceStatus);
	(void)__xuiDockCancelPointerInteraction(pWidget, pData);
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
    for(i=0;i<XUI_DOCK_PANEL_WINDOW_CAPACITY;++i){
        surfaceStatus=__xuiDockReleaseAutoHideLabel(pProxy,&pData->arrWindows[i]);
        if(surfaceStatus!=XUI_OK){
            surfaceStatus=xuiInternalSurfaceSlotsEnd(surfaces,XUI_DOCK_PANEL_WINDOW_CAPACITY,false,surfaceStatus);
            return xuiInternalFontSlotEnd(&fontUpdate,true,surfaceStatus);
        }
    }
	pLayoutContext = pData->pLayoutContext;
	pFont = pData->pFont;
	pMenuFont = pData->pMenuFont;
	bOptionMenuFontOverride = pData->bOptionMenuFontOverride;
	bOverflowMenuFontOverride = pData->bOverflowMenuFontOverride;
	metrics = pData->tMetrics;
	colors = pData->tColors;
	onStateChanged = pData->onStateChanged;
	pStateUser = pData->pStateUser;
	onActiveChanged = pData->onActiveChanged;
	pActiveUser = pData->pActiveUser;
	onClose = pData->onClose;
	pCloseUser = pData->pCloseUser;
	onContext = pData->onContext;
	pContextUser = pData->pContextUser;
	pOptionMenu = pData->pOptionMenu;
	pOverflowMenu = pData->pOverflowMenu;
	pDragOverlayWidget = pData->pDragOverlayWidget;
	iModelGeneration = pData->iModelGeneration;
	iChangeCount = pData->iChangeCount;
	iLayoutChangeCount = pData->iLayoutChangeCount;
	iWindowChangeCount = pData->iWindowChangeCount;
	bTabScrollButtonsVisible = pData->bTabScrollButtonsVisible;
	memcpy(arrMenuTitle, pData->arrMenuTitle, sizeof(arrMenuTitle));
	memcpy(arrTooltipText, pData->arrTooltipText, sizeof(arrTooltipText));
    xrtownershipscope valueMutation={0};
    bool valuesLocked=false;
    if(pData->ppWindowValues){
        valuesLocked=xrtOwnershipMutationBegin(&valueMutation);
        if(!valuesLocked || !__xuiDockWindowValuesReady(pData))surfaceStatus=XUI_ERROR_BUSY;
    }
    if(surfaceStatus==XUI_OK)surfaceStatus=xuiInternalSurfaceSlotsPublish(surfaces,XUI_DOCK_PANEL_WINDOW_CAPACITY);
    if(surfaceStatus==XUI_OK)surfaceStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(surfaceStatus==XUI_OK){
        *pppRetired=pData->ppWindowValues;
        pData->ppWindowValues=NULL;
    }
    if(valuesLocked && !xrtOwnershipScopeEnd(&valueMutation))abort();
    if(surfaceStatus!=XUI_OK){
        surfaceStatus=xuiInternalSurfaceSlotsEnd(surfaces,XUI_DOCK_PANEL_WINDOW_CAPACITY,false,surfaceStatus);
        return xuiInternalFontSlotEnd(&fontUpdate,true,surfaceStatus);
    }
	(void)xuiMenuClose(pOptionMenu);
	(void)xuiMenuClose(pOverflowMenu);
	(void)xuiMenuClear(pOptionMenu);
	(void)xuiMenuClear(pOverflowMenu);
	__xuiDockWatchAutoHideReturnFocus(pData, NULL);
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		if ( pData->arrWindows[i].bUsed ) {
			if ( pData->arrWindows[i].pClientWidget != NULL && xuiWidgetGetParent(pData->arrWindows[i].pClientWidget) == pData->arrWindows[i].pHostWidget ) {
				__xuiDockSetWidgetTreeLayer(pData->arrWindows[i].pClientWidget, XUI_LAYER_NORMAL, 0);
				(void)xuiWidgetRemoveFromParent(pData->arrWindows[i].pClientWidget);
			}
			(void)xuiInternalWidgetDestroyPart(pWidget,pData->arrWindows[i].pHostWidget);
		}
	}
	if ( xLayoutNodeIsValid(pData->pLayoutContext, pData->iRegionLayoutRoot) ) {
		xLayoutNodeDestroy(pData->pLayoutContext, pData->iRegionLayoutRoot);
	}
	__xuiDockDefaults(pData);
	pData->pWidget = pWidget;
	pData->pLayoutContext = pLayoutContext;
	pData->pFont = pFont;
	pData->pMenuFont = pMenuFont;
	pData->bOptionMenuFontOverride = bOptionMenuFontOverride;
	pData->bOverflowMenuFontOverride = bOverflowMenuFontOverride;
	pData->tMetrics = metrics;
	pData->tColors = colors;
	pData->onStateChanged = onStateChanged;
	pData->pStateUser = pStateUser;
	pData->onActiveChanged = onActiveChanged;
	pData->pActiveUser = pActiveUser;
	pData->onClose = onClose;
	pData->pCloseUser = pCloseUser;
	pData->onContext = onContext;
	pData->pContextUser = pContextUser;
	pData->pOptionMenu = pOptionMenu;
	pData->pOverflowMenu = pOverflowMenu;
	pData->pDragOverlayWidget = pDragOverlayWidget;
	pData->iModelGeneration = iModelGeneration;
	__xuiDockModelChanged(pData);
	pData->iChangeCount = iChangeCount + 1;
	pData->iLayoutChangeCount = iLayoutChangeCount + 1;
	pData->iWindowChangeCount = iWindowChangeCount + 1;
	pData->bTabScrollButtonsVisible = bTabScrollButtonsVisible;
	memcpy(pData->arrMenuTitle, arrMenuTitle, sizeof(pData->arrMenuTitle));
	memcpy(pData->arrTooltipText, arrTooltipText, sizeof(pData->arrTooltipText));
	(void)__xuiDockSetDragPreview(pWidget, pData, NULL);
	__xuiDockInvalidate(pWidget, 1);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
    surfaceStatus=xuiInternalSurfaceSlotsEnd(surfaces,XUI_DOCK_PANEL_WINDOW_CAPACITY,true,XUI_OK);
	return xuiInternalFontSlotEnd(&fontUpdate,true,surfaceStatus);
}

XUI_API int xuiDockPanelClear(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context context = pWidget->pContext;
	xui_call_scope_t scope = {0};
	int status = xuiCallScopeBegin(context, &scope);
	if ( status != XUI_OK ) return status;
	if ( pData->bClearingWindowValues || !__xuiDockWindowValuesReady(pData) )
		return xuiInternalCallScopeEndRestored(&scope, XUI_ERROR_BUSY, xrtTakeError());
	xvalue** ppRetired = NULL;
	pData->bClearingWindowValues = true;
	status = __xuiDockClear(pWidget, pData, &ppRetired);
	pData->bClearingWindowValues = false;
	xerror* first = xrtTakeError();
	if ( status == XUI_OK && first != NULL ) status = XUI_ERROR_CALLBACK_FAILED;
	__xuiDockDropWindowValues(context, ppRetired, &status, &first);
	return xuiInternalCallScopeEndRestored(&scope, status, first);
}

static int __xuiDockGetChromeType(xui_context pContext, xui_widget_type* ppType)
{
	xui_widget_type_desc_t desc = {0};
	int ret;
	*ppType = xuiWidgetFindType(pContext, "dockpanel-chrome");
	if ( *ppType != NULL ) return XUI_OK;
	desc.iSize = sizeof(desc);
	desc.sName = "dockpanel-chrome";
	desc.pParent = xuiWidgetGetBaseType();
	ret = xuiWidgetRegisterType(pContext, ppType, &desc);
	if ( ret == XUI_OK ) (*ppType)->iFlags |= XUI_INTERNAL_WIDGET_TYPE_PRESERVE_POINTER_FOCUS;
	return ret;
}

XUI_API int xuiDockPanelAddWindow(xui_widget pWidget, const char* sTitle, xui_widget pClient, int* pWindow)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w;
	xui_widget_type pChromeType;
	xui_widget host = NULL;
	xui_widget closeButton = NULL;
	xui_widget pinButton = NULL;
	xui_cache_policy_t policy;
	int bWindowSlotInitialized = 0;
	int bWindowCounted = 0;
	int i;
	int ret;
	if ( pWindow != NULL ) *pWindow = -1;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bClearingWindowValues ) return XUI_ERROR_BUSY;
	if ( pClient != NULL &&
	     (!xuiInternalWidgetIsValid(pClient) ||
	      xuiWidgetGetContext(pClient) != xuiWidgetGetContext(pWidget) ||
	      __xuiDockWidgetIsDescendantOf(pWidget, pClient) ||
	      __xuiDockClientConflicts(pData, -1, pClient)) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		if ( !pData->arrWindows[i].bUsed ) break;
	}
	if ( i >= XUI_DOCK_PANEL_WINDOW_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
	ret = __xuiDockGetChromeType(xuiWidgetGetContext(pWidget), &pChromeType);
	if ( ret != XUI_OK ) return ret;
	ret = xuiInternalWidgetCreatePart(pWidget,pChromeType,&host,NULL);
	if ( ret == XUI_OK ) ret = xuiInternalWidgetCreatePart(pWidget,pChromeType,&closeButton,NULL);
	if ( ret == XUI_OK ) ret = xuiInternalWidgetCreatePart(pWidget,pChromeType,&pinButton,NULL);
	if ( ret != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,host);
		(void)xuiInternalWidgetDestroyPart(pWidget,closeButton);
		(void)xuiInternalWidgetDestroyPart(pWidget,pinButton);
		return ret;
	}
	__xuiDockDefaultCachePolicy(&policy);
	ret = xuiWidgetSetLayoutType(host, XUI_LAYOUT_OVERLAY);
	if ( ret == XUI_OK ) ret = xuiWidgetSetFlowMode(host, XUI_FLOW_ABSOLUTE);
	if ( ret == XUI_OK ) ret = xuiWidgetSetOverflow(host, XUI_OVERFLOW_CLIP);
	if ( ret == XUI_OK ) ret = xuiWidgetSetFocusable(host, 0);
	if ( ret == XUI_OK ) ret = xuiWidgetSetTabStop(host, 0);
	if ( ret == XUI_OK ) ret = xuiWidgetSetCachePolicy(host, &policy);
	if ( ret == XUI_OK ) ret = xuiWidgetSetLayoutType(closeButton, XUI_LAYOUT_MANUAL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetLayoutType(pinButton, XUI_LAYOUT_MANUAL);
	if ( ret == XUI_OK ) ret = xuiWidgetSetSizeMode(closeButton, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	if ( ret == XUI_OK ) ret = xuiWidgetSetSizeMode(pinButton, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	if ( ret == XUI_OK ) ret = xuiWidgetSetFocusable(closeButton, 0);
	if ( ret == XUI_OK ) ret = xuiWidgetSetFocusable(pinButton, 0);
	if ( ret == XUI_OK ) ret = xuiWidgetSetTabStop(closeButton, 0);
	if ( ret == XUI_OK ) ret = xuiWidgetSetTabStop(pinButton, 0);
	if ( ret == XUI_OK ) ret = xuiWidgetSetCachePolicy(closeButton, &policy);
	if ( ret == XUI_OK ) ret = xuiWidgetSetCachePolicy(pinButton, &policy);
	if ( ret == XUI_OK ) ret = xuiInternalWidgetInsertPart(pWidget,host,closeButton,NULL);
	if ( ret == XUI_OK ) ret = xuiInternalWidgetInsertPart(pWidget,host,pinButton,NULL);
	if ( ret == XUI_OK ) ret = xuiInternalWidgetInsertPart(pWidget,pWidget,host,NULL);
	if ( ret != XUI_OK ) goto failed;
	w = &pData->arrWindows[i];
	memset(w, 0, sizeof(*w));
	bWindowSlotInitialized = 1;
	w->bUsed = 1;
	w->iWindow = i;
	w->iPane = -1;
	w->iState = XUI_DOCK_PANEL_WINDOW_HIDDEN;
	w->iRegion = XUI_DOCK_PANEL_REGION_DOCUMENT;
	w->iLastRegion = XUI_DOCK_PANEL_REGION_DOCUMENT;
	w->iAutoHideRegion = XUI_DOCK_PANEL_REGION_LEFT;
	w->iLastSide = XUI_DOCK_PANEL_SIDE_FILL;
	w->iLastTabIndex = -1;
	w->bClosable = 1;
	w->bDockable = 1;
	w->bMovable = 1;
	w->bResizable = 1;
	w->iResizeEdges = XUI_WINDOW_EDGE_ALL;
	w->fMinWidth = 160.0f;
	w->fMinHeight = 120.0f;
	w->bAutoHideLabelDirty = 1;
	w->pPanelWidget = pWidget;
	w->pHostWidget = host;
	(void)xuiInternalWidgetBindPartSlot(pWidget,host,&w->pHostWidget);
	w->pCloseButtonWidget = closeButton;
	(void)xuiInternalWidgetBindPartSlot(pWidget,closeButton,&w->pCloseButtonWidget);
	w->pPinButtonWidget = pinButton;
	(void)xuiInternalWidgetBindPartSlot(pWidget,pinButton,&w->pPinButtonWidget);
	w->pOwner = pData;
	w->tFloatRect = __xuiDockRect(80.0f + (float)(i % 8) * 18.0f, 70.0f + (float)(i % 6) * 18.0f, 300.0f, 220.0f);
	__xuiDockCopy(w->sTitle, XUI_DOCK_PANEL_TITLE_CAPACITY, sTitle);
	ret = xuiWidgetSetCacheRenderCallback(host, __xuiDockHostRender, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(host, XUI_EVENT_POINTER_DOWN, __xuiDockHostEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(host, XUI_EVENT_POINTER_MOVE, __xuiDockHostEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(host, XUI_EVENT_POINTER_UP, __xuiDockHostEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(host, XUI_EVENT_POINTER_LEAVE, __xuiDockHostEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(host, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiDockHostEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(host, XUI_EVENT_CONTEXT_MENU, __xuiDockHostEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(host, XUI_EVENT_KEY_DOWN, __xuiDockHostEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(host, XUI_EVENT_ENABLED_CHANGED, __xuiDockHostEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(host, XUI_EVENT_VISIBLE_CHANGED, __xuiDockHostEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetTooltipResolver(host, __xuiDockHostTooltipResolve, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetCursorQueryCallback(host, __xuiDockHostQueryCursor, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetLayoutChildrenCallback(host, __xuiDockHostLayoutChildren, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetCacheRenderCallback(closeButton, __xuiDockHostButtonRender, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetCacheRenderCallback(pinButton, __xuiDockHostButtonRender, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(closeButton, XUI_EVENT_POINTER_DOWN, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(closeButton, XUI_EVENT_POINTER_MOVE, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(closeButton, XUI_EVENT_POINTER_UP, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(closeButton, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(closeButton, XUI_EVENT_ENABLED_CHANGED, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(closeButton, XUI_EVENT_VISIBLE_CHANGED, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pinButton, XUI_EVENT_POINTER_DOWN, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pinButton, XUI_EVENT_POINTER_MOVE, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pinButton, XUI_EVENT_POINTER_UP, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pinButton, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pinButton, XUI_EVENT_ENABLED_CHANGED, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetEventHandler(pinButton, XUI_EVENT_VISIBLE_CHANGED, __xuiDockHostButtonEvent, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetTooltipResolver(closeButton, __xuiDockHostButtonTooltipResolve, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetTooltipResolver(pinButton, __xuiDockHostButtonTooltipResolve, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetCursorQueryCallback(closeButton, __xuiDockHostButtonQueryCursor, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetCursorQueryCallback(pinButton, __xuiDockHostButtonQueryCursor, w);
	if ( ret == XUI_OK ) ret = xuiWidgetSetVisible(host, 0);
	if ( ret == XUI_OK ) ret = xuiWidgetSetVisible(closeButton, 0);
	if ( ret == XUI_OK ) ret = xuiWidgetSetVisible(pinButton, 0);
	if ( ret != XUI_OK ) goto failed;
	pData->iWindowCount++;
	bWindowCounted = 1;
	if ( pClient != NULL ) {
		ret = xuiDockPanelSetWindowClient(pWidget, i, pClient);
		if ( ret != XUI_OK ) goto failed;
	}
	w->bValueReady = true;
	if ( pWindow != NULL ) *pWindow = i;
	__xuiDockModelChanged(pData);
	pData->iChangeCount++;
	pData->iWindowChangeCount++;
	__xuiDockInvalidate(pWidget, 1);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return XUI_OK;

failed:
	if ( bWindowCounted ) pData->iWindowCount--;
	if ( bWindowSlotInitialized ) memset(&pData->arrWindows[i], 0, sizeof(pData->arrWindows[i]));
	if ( closeButton != NULL && xuiWidgetGetParent(closeButton) != host ) (void)xuiInternalWidgetDestroyPart(pWidget,closeButton);
	if ( pinButton != NULL && xuiWidgetGetParent(pinButton) != host ) (void)xuiInternalWidgetDestroyPart(pWidget,pinButton);
	(void)xuiInternalWidgetDestroyPart(pWidget,host);
	__xuiDockInvalidate(pWidget, 1);
	return ret;
}

XUI_API int xuiDockPanelSetWindowClient(xui_widget pWidget, int iWindow, xui_widget pClient)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	xui_widget pOldClient;
	xui_widget pNewParent;
	int bOldAttached;
	int ret;
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( w->pClientWidget == pClient ) return XUI_OK;
	if ( pClient != NULL &&
	     (!xuiInternalWidgetIsValid(pClient) ||
	      xuiWidgetGetContext(pClient) != xuiWidgetGetContext(pWidget) ||
	      pClient == w->pHostWidget ||
	      __xuiDockWidgetIsDescendantOf(w->pHostWidget, pClient) ||
	      __xuiDockClientConflicts(pData, iWindow, pClient)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pOldClient = w->pClientWidget;
	bOldAttached = pOldClient != NULL && xuiWidgetGetParent(pOldClient) == w->pHostWidget;
	pNewParent = (pClient != NULL) ? xuiWidgetGetParent(pClient) : NULL;
	if ( pClient != NULL ) {
		if ( pNewParent != NULL ) {
			ret = xuiWidgetRemoveFromParent(pClient);
			if ( ret != XUI_OK ) return ret;
		}
	}
	if ( bOldAttached ) {
		__xuiDockSetWidgetTreeLayer(pOldClient, XUI_LAYER_NORMAL, 0);
		ret = xuiWidgetRemoveFromParent(pOldClient);
		if ( ret != XUI_OK ) {
			if ( pClient != NULL && pNewParent != NULL ) (void)xuiWidgetAddChild(pNewParent, pClient);
			return ret;
		}
	}
	if ( pClient != NULL ) {
		ret = xuiWidgetAddChild(w->pHostWidget, pClient);
		if ( ret != XUI_OK ) {
			if ( bOldAttached ) {
				(void)xuiWidgetAddChild(w->pHostWidget, pOldClient);
				__xuiDockSetHostLayer(w);
			}
			if ( pNewParent != NULL ) (void)xuiWidgetAddChild(pNewParent, pClient);
			return ret;
		}
		__xuiDockSetHostLayer(w);
	}
	w->pClientWidget = pClient;
	__xuiDockModelChanged(pData);
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

XUI_API xui_widget xuiDockPanelGetWindowClient(xui_widget pWidget, int iWindow)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	return (w != NULL) ? w->pClientWidget : NULL;
}

XUI_API int xuiDockPanelSetWindowTitle(xui_widget pWidget, int iWindow, const char* sTitle)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	char sNewTitle[XUI_DOCK_PANEL_TITLE_CAPACITY];
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiDockCopy(sNewTitle, XUI_DOCK_PANEL_TITLE_CAPACITY, sTitle);
	if ( strcmp(w->sTitle, sNewTitle) == 0 ) return XUI_OK;
	memcpy(w->sTitle, sNewTitle, sizeof(w->sTitle));
	w->pTitleWidthFont = NULL;
	w->bAutoHideLabelDirty = 1;
	if ( w->pHostWidget != NULL ) (void)xuiWidgetInvalidate(w->pHostWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	__xuiDockInvalidate(pWidget, 1);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API const char* xuiDockPanelGetWindowTitle(xui_widget pWidget, int iWindow)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	return (w != NULL) ? w->sTitle : NULL;
}

XUI_API int xuiDockPanelSetWindowFlags(xui_widget pWidget, int iWindow, int bClosable, int bDockable)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bClosable = bClosable ? 1 : 0;
	bDockable = bDockable ? 1 : 0;
	if ( w->bClosable == bClosable && w->bDockable == bDockable ) return XUI_OK;
	w->bClosable = bClosable;
	w->bDockable = bDockable;
	if ( w->pHostWidget != NULL ) {
		(void)xuiWidgetInvalidate(w->pHostWidget,
			XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

XUI_API int xuiDockPanelSetWindowMovable(xui_widget pWidget, int iWindow, int bMovable)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(__xuiDockPanelGetData(pWidget), iWindow);
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bMovable = bMovable ? 1 : 0;
	if ( w->bMovable == bMovable ) return XUI_OK;
	w->bMovable = bMovable;
	return XUI_OK;
}

XUI_API int xuiDockPanelGetWindowMovable(xui_widget pWidget, int iWindow)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(__xuiDockPanelGetData(pWidget), iWindow);
	return (w != NULL) ? w->bMovable : 0;
}

XUI_API int xuiDockPanelSetWindowResizable(xui_widget pWidget, int iWindow, int bResizable)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bResizable = bResizable ? 1 : 0;
	if ( w->bResizable == bResizable ) return XUI_OK;
	w->bResizable = bResizable;
	if ( pData->iAutoHideExpandWindow == iWindow ) __xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

XUI_API int xuiDockPanelGetWindowResizable(xui_widget pWidget, int iWindow)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(__xuiDockPanelGetData(pWidget), iWindow);
	return (w != NULL) ? w->bResizable : 0;
}

XUI_API int xuiDockPanelSetWindowResizeEdges(xui_widget pWidget, int iWindow, uint32_t iEdges)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iEdges &= XUI_WINDOW_EDGE_ALL;
	if ( w->iResizeEdges == iEdges ) return XUI_OK;
	w->iResizeEdges = iEdges;
	if ( pData->iAutoHideExpandWindow == iWindow ) __xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

XUI_API uint32_t xuiDockPanelGetWindowResizeEdges(xui_widget pWidget, int iWindow)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(__xuiDockPanelGetData(pWidget), iWindow);
	return (w != NULL) ? w->iResizeEdges : 0u;
}

XUI_API int xuiDockPanelSetWindowMinSize(xui_widget pWidget, int iWindow,
	float fMinWidth, float fMinHeight)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	if ( w == NULL || !__xuiDockDimensionValid(fMinWidth) || !__xuiDockDimensionValid(fMinHeight) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( w->fMinWidth == fMinWidth && w->fMinHeight == fMinHeight ) return XUI_OK;
	w->fMinWidth = fMinWidth;
	w->fMinHeight = fMinHeight;
	if ( w->iState == XUI_DOCK_PANEL_WINDOW_FLOATING ) {
		w->tFloatRect = __xuiDockClampFloatRect(pWidget, w, w->tFloatRect);
	}
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

XUI_API int xuiDockPanelGetWindowMinSize(xui_widget pWidget, int iWindow,
	float* pMinWidth, float* pMinHeight)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(__xuiDockPanelGetData(pWidget), iWindow);
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pMinWidth != NULL ) *pMinWidth = w->fMinWidth;
	if ( pMinHeight != NULL ) *pMinHeight = w->fMinHeight;
	return XUI_OK;
}

XUI_API int xuiDockPanelSetWindowIcon(xui_widget pWidget, int iWindow,
	xui_surface pSurface, xui_rect_t tSrc)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(__xuiDockPanelGetData(pWidget), iWindow);
	if ( w == NULL || !__xuiDockRectValid(tSrc) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( w->pIconSurface == pSurface && memcmp(&w->tIconSrc, &tSrc, sizeof(tSrc)) == 0 ) return XUI_OK;
    xui_rect_t previous=w->tIconSrc;int hadIcon=w->bHasIcon;
    xui_surface_slot_update_t update={.widget=pWidget};
    int status=xuiInternalSurfaceSlotBegin(pWidget->pContext,&w->pIconSurface,pSurface,pWidget->bTypeInitialized!=0,&update);
    if(status!=XUI_OK)return status;
	w->tIconSrc = tSrc;
	w->bHasIcon = pSurface != NULL;
	if ( w->pHostWidget != NULL ) {
		status=xuiWidgetInvalidate(w->pHostWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
    if(status!=XUI_OK){w->tIconSrc=previous;w->bHasIcon=hadIcon;}
	return xuiInternalSurfaceSlotEnd(&update,status==XUI_OK,status);
}

XUI_API xui_surface xuiDockPanelGetWindowIconSurface(xui_widget pWidget, int iWindow)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(__xuiDockPanelGetData(pWidget), iWindow);
	return (w != NULL) ? w->pIconSurface : NULL;
}

XUI_API xui_rect_t xuiDockPanelGetWindowIconSource(xui_widget pWidget, int iWindow)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(__xuiDockPanelGetData(pWidget), iWindow);
	return (w != NULL) ? w->tIconSrc : __xuiDockRect(0.0f, 0.0f, 0.0f, 0.0f);
}

XUI_API xui_widget xuiDockPanelGetWindowCloseButtonWidget(xui_widget pWidget, int iWindow)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(__xuiDockPanelGetData(pWidget), iWindow);
	return (w != NULL) ? w->pCloseButtonWidget : NULL;
}

XUI_API xui_widget xuiDockPanelGetWindowPinButtonWidget(xui_widget pWidget, int iWindow)
{
	xui_dock_window_slot_t* w = __xuiDockWindowAt(__xuiDockPanelGetData(pWidget), iWindow);
	return (w != NULL) ? w->pPinButtonWidget : NULL;
}

XUI_API int xuiDockPanelSetWindowUserData(xui_widget pWidget, int iWindow, void* pUser)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	w->pUser = pUser;
	return XUI_OK;
}

XUI_API void* xuiDockPanelGetWindowUserData(xui_widget pWidget, int iWindow)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	return (w != NULL) ? w->pUser : NULL;
}

XUI_API int xuiDockPanelSetWindowValue(xui_widget pWidget, int iWindow, xvalue* pValue)
{
	if ( !xuiInternalWidgetIsValid(pWidget) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context context = pWidget->pContext;
	xui_call_scope_t scope = {0};
	int status = xuiCallScopeBegin(context, &scope);
	if ( status != XUI_OK ) return status;
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	const xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	if ( w == NULL )
		return xuiInternalCallScopeEndRestored(&scope, XUI_ERROR_INVALID_ARGUMENT, xrtTakeError());
	xvalue** ppNew = NULL;
	xvalue* pRetired = NULL;
	if ( pData->bClearingWindowValues || !w->bValueReady ) {
		status = XUI_ERROR_BUSY;
		goto done;
	}
	if ( pValue != NULL && xrtValueIs(pValue, XVALUE_NULL) ) pValue = NULL;
	xvalue* pCurrent = pData->ppWindowValues == NULL ? NULL : pData->ppWindowValues[iWindow];
	if ( pCurrent == pValue ) goto done;
	if ( pData->ppWindowValues == NULL ) {
		ppNew = xrtCalloc(XUI_DOCK_PANEL_WINDOW_CAPACITY, sizeof(*ppNew));
		if ( ppNew == NULL ) {
			status = XUI_ERROR_OUT_OF_MEMORY;
			goto done;
		}
	}
	xrtownershipscope mutation = {0};
	if ( !xrtOwnershipMutationBegin(&mutation) ) {
		status = XUI_ERROR_BUSY;
		goto done;
	}
	if ( !__xuiDockWindowValueReady(pCurrent) ) status = XUI_ERROR_BUSY;
	else if ( pValue != NULL && xrtValueRetain(pValue) == NULL ) status = XUI_ERROR_INVALID_STATE;
	else {
		if ( ppNew != NULL ) {
			pData->ppWindowValues = ppNew;
			ppNew = NULL;
		}
		pData->ppWindowValues[iWindow] = pValue;
		pRetired = pCurrent;
	}
	if ( !xrtOwnershipScopeEnd(&mutation) ) abort();

done:
	xrtFree(ppNew);
	xerror* first = xrtTakeError();
	if ( pRetired != NULL ) {
		xrtValueRelease(pRetired);
		xuiInternalContextCleanupOutcome(context, XUI_OK, &status, &first);
	}
	return xuiInternalCallScopeEndRestored(&scope, status, first);
}

XUI_API int xuiDockPanelGetWindowValue(xui_widget pWidget, int iWindow, xvalue** ppValue)
{
	if ( ppValue == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppValue = NULL;
	if ( !xuiInternalWidgetIsValid(pWidget) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_proxy proxy = pWidget->pContext->pOwnedProxy;
	if ( proxy != NULL && !xuiInternalProxyCreator(proxy) ) return XUI_ERROR_BUSY;
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	const xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bClearingWindowValues || !w->bValueReady ) return XUI_ERROR_BUSY;
	xvalue* pValue = pData->ppWindowValues == NULL ? NULL : pData->ppWindowValues[iWindow];
	if ( pValue != NULL && (*ppValue = xrtValueRetain(pValue)) == NULL ) return XUI_ERROR_INVALID_STATE;
	return XUI_OK;
}

XUI_API int xuiDockPanelSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	int ret;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pFont == pData->pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,true,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	ret = __xuiDockSyncMenuFonts(pData, __xuiDockResolveFont(pWidget, pFont), 1);
	if ( ret != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,ret);
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	__xuiDockInvalidate(pWidget, 1);
	return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_OK);
}

XUI_API xui_font xuiDockPanelGetFont(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return pData == NULL ? NULL : (pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget)));
}

XUI_API int xuiDockPanelDockWindow(xui_widget pWidget, int iWindow, int iRegion, int iSide, float fRatio, int* pPane)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	xui_context pContext;
	int iRet;
	if ( pPane != NULL ) *pPane = -1;
	if ( (pData == NULL) || (w == NULL) || !w->bDockable || !isfinite(fRatio) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiDockDockWindowToRegion(pWidget, pData, iWindow, iRegion, iSide, fRatio, pPane);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiDockPanelDockWindowToPane(xui_widget pWidget, int iWindow, int iPane)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	xui_context pContext;
	int iRet;
	if ( (pData == NULL) || (w == NULL) || !w->bDockable ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiDockDockWindowToPaneSide(pWidget, pData, iWindow, iPane, XUI_DOCK_PANEL_SIDE_FILL, 0.0f, NULL);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiDockPanelDockWindowToPaneSide(xui_widget pWidget, int iWindow, int iPane, int iSide, float fRatio, int* pPane)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	xui_context pContext;
	int iRet;
	if ( pPane != NULL ) *pPane = -1;
	if ( (pData == NULL) || (w == NULL) || !w->bDockable || !isfinite(fRatio) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiDockDockWindowToPaneSide(pWidget, pData, iWindow, iPane, iSide, fRatio, pPane);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiDockPanelFloatWindow(xui_widget pWidget, int iWindow, xui_rect_t tRect)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	xui_context pContext;
	int ret;
	if ( w == NULL || !__xuiDockRectValid(tRect) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !w->bDockable ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	__xuiDockRememberLastDockRect(pData, w);
	ret = __xuiDockDetachWindow(pWidget, pData, iWindow);
	if ( ret != XUI_OK || !__xuiDockPanelWidgetAlive(pWidget, pData) ) goto done;
	w = __xuiDockWindowAt(pData, iWindow);
	if ( w == NULL ) {
		ret = XUI_ERROR_INVALID_ARGUMENT;
		goto done;
	}
	w->tFloatRect = __xuiDockClampFloatRect(pWidget, w, tRect);
	w->iLastSide = XUI_DOCK_PANEL_SIDE_FILL;
	if ( !__xuiDockSetWindowState(pWidget, pData, w, XUI_DOCK_PANEL_WINDOW_FLOATING) ) goto done;
	(void)__xuiDockRequestFocusWindow(pWidget, pData, iWindow);
	__xuiDockInvalidate(pWidget, 1);
	done:
	xuiInternalOperationLeave(pContext);
	return ret;
}

XUI_API int xuiDockPanelHideWindow(xui_widget pWidget, int iWindow)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	xui_context pContext;
	int ret;
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	__xuiDockRememberLastDockRect(pData, w);
	ret = __xuiDockDetachWindow(pWidget, pData, iWindow);
	if ( ret != XUI_OK || !__xuiDockPanelWidgetAlive(pWidget, pData) ) goto done;
	w = __xuiDockWindowAt(pData, iWindow);
	if ( w == NULL ) {
		ret = XUI_ERROR_INVALID_ARGUMENT;
		goto done;
	}
	if ( !__xuiDockSetWindowState(pWidget, pData, w, XUI_DOCK_PANEL_WINDOW_HIDDEN) ) goto done;
	__xuiDockInvalidate(pWidget, 1);
	done:
	xuiInternalOperationLeave(pContext);
	return ret;
}

XUI_API int xuiDockPanelAutoHideWindow(xui_widget pWidget, int iWindow)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	xui_context pContext;
	int iStripRegion = -1;
	int ret;
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (w->iState != XUI_DOCK_PANEL_WINDOW_DOCKED) || !w->bDockable ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iStripRegion = __xuiDockWindowAutoHideStripRegionFromPane(pData, w);
	if ( w->iPane >= 0 ) {
		xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, w->iPane);
		if ( pPane != NULL ) {
			if ( pPane->iRegion != XUI_DOCK_PANEL_REGION_DOCUMENT ) {
				w->iLastRegion = pPane->iRegion;
			}
		}
	}
	if ( !__xuiDockRegionIsAutoHideSide(iStripRegion) ) {
		ret = XUI_ERROR_INVALID_ARGUMENT;
		goto done;
	}
	w->iAutoHideRegion = iStripRegion;
	__xuiDockRememberLastDockRect(pData, w);
	ret = __xuiDockDetachWindow(pWidget, pData, iWindow);
	if ( ret != XUI_OK || !__xuiDockPanelWidgetAlive(pWidget, pData) ) goto done;
	w = __xuiDockWindowAt(pData, iWindow);
	if ( w == NULL ) {
		ret = XUI_ERROR_INVALID_ARGUMENT;
		goto done;
	}
	if ( !__xuiDockSetWindowState(pWidget, pData, w, XUI_DOCK_PANEL_WINDOW_AUTO_HIDE) ) goto done;
	__xuiDockInvalidate(pWidget, 1);
	done:
	xuiInternalOperationLeave(pContext);
	return ret;
}

XUI_API int xuiDockPanelExpandAutoHideWindow(xui_widget pWidget, int iWindow)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	xui_context pContext;
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( w->iState != XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) return XUI_OK;
	if ( pData->iAutoHideExpandWindow == iWindow ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	if ( __xuiDockSetAutoHideExpansion(pWidget, pData, iWindow, XUI_DOCK_AUTO_HIDE_REPLACE) ) {
		(void)__xuiDockRequestFocusWindow(pWidget, pData, iWindow);
		pData->iChangeCount++;
		__xuiDockInvalidate(pWidget, 1);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	}
	xuiInternalOperationLeave(pContext);
	return XUI_OK;
}

XUI_API int xuiDockPanelCollapseAutoHide(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_context pContext;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iAutoHideExpandWindow < 0 ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	__xuiDockCollapseAutoHide(pWidget, pData, XUI_DOCK_AUTO_HIDE_DISMISS);
	xuiInternalOperationLeave(pContext);
	return XUI_OK;
}

XUI_API int xuiDockPanelGetAutoHideExpandedWindow(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return (pData != NULL) ? pData->iAutoHideExpandWindow : -1;
}

XUI_API xui_rect_t xuiDockPanelGetAutoHideExpandRect(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return (pData != NULL) ? pData->tAutoHideExpandRect : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API int xuiDockPanelDockAutoHideWindow(xui_widget pWidget, int iWindow)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	xui_context pContext;
	int region;
	int side;
	int pane = -1;
	int iRet;
	if ( w == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !w->bDockable ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( w->iState != XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) return XUI_OK;
	region = __xuiDockRegionValid(w->iLastRegion) ? w->iLastRegion : XUI_DOCK_PANEL_REGION_DOCUMENT;
	side = __xuiDockSideIsSplit(w->iLastSide) ? w->iLastSide : XUI_DOCK_PANEL_SIDE_FILL;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiDockDockWindowToRegion(pWidget, pData, iWindow, region, side, 0.25f, &pane);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiDockPanelSetPaneActiveWindow(xui_widget pWidget, int iPane, int iWindow)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, iPane);
	int idx = __xuiDockPaneIndexOfWindow(pPane, iWindow);
	xui_context pContext;
	int iRet;
	if ( (pData == NULL) || (pPane == NULL) || (idx < 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiDockPaneSetActiveIndex(pWidget, pData, pPane, idx);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiDockPanelGetPaneActiveWindow(xui_widget pWidget, int iPane)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return __xuiDockPaneActiveWindow(__xuiDockPaneAt(pData, iPane));
}

XUI_API int xuiDockPanelGetPaneWindowCount(xui_widget pWidget, int iPane)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, iPane);
	return (pPane != NULL) ? pPane->iWindowCount : 0;
}

XUI_API int xuiDockPanelGetPaneWindow(xui_widget pWidget, int iPane, int iIndex)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, iPane);
	if ( (pPane == NULL) || (iIndex < 0) || (iIndex >= pPane->iWindowCount) ) return -1;
	return pPane->arrWindows[iIndex];
}

XUI_API int xuiDockPanelGetWindowCount(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return (pData != NULL) ? pData->iWindowCount : 0;
}

XUI_API int xuiDockPanelGetPaneCount(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return (pData != NULL) ? pData->iPaneCount : 0;
}

XUI_API int xuiDockPanelGetWindowInfo(xui_widget pWidget, int iWindow, xui_dock_window_info_t* pInfo)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_window_slot_t* w = __xuiDockWindowAt(pData, iWindow);
	if ( (w == NULL) || (pInfo == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pInfo, 0, sizeof(*pInfo));
	pInfo->iSize = sizeof(*pInfo);
	pInfo->iWindow = w->iWindow;
	pInfo->iPane = w->iPane;
	pInfo->iState = w->iState;
	pInfo->iRegion = w->iRegion;
	pInfo->iLastRegion = w->iLastRegion;
	pInfo->iLastSide = w->iLastSide;
	pInfo->iLastTabIndex = w->iLastTabIndex;
	pInfo->bClosable = w->bClosable;
	pInfo->bDockable = w->bDockable;
	pInfo->bMovable = w->bMovable;
	pInfo->bResizable = w->bResizable;
	pInfo->iResizeEdges = w->iResizeEdges;
	pInfo->fMinWidth = w->fMinWidth;
	pInfo->fMinHeight = w->fMinHeight;
	__xuiDockCopy(pInfo->sTitle, XUI_DOCK_PANEL_TITLE_CAPACITY, w->sTitle);
	pInfo->pHostWidget = w->pHostWidget;
	pInfo->pClientWidget = w->pClientWidget;
	pInfo->pCloseButtonWidget = w->pCloseButtonWidget;
	pInfo->pPinButtonWidget = w->pPinButtonWidget;
	pInfo->pIconSurface = w->pIconSurface;
	pInfo->tIconSrc = w->tIconSrc;
	pInfo->tRect = w->tRect;
	pInfo->tClientRect = w->tClientRect;
	pInfo->tTabRect = w->tTabRect;
	pInfo->tAutoHideRect = w->tAutoHideRect;
	pInfo->pUser = w->pUser;
	return XUI_OK;
}

XUI_API int xuiDockPanelGetPaneInfo(xui_widget pWidget, int iPane, xui_dock_pane_info_t* pInfo)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, iPane);
	if ( (pPane == NULL) || (pInfo == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pInfo, 0, sizeof(*pInfo));
	pInfo->iSize = sizeof(*pInfo);
	pInfo->iPane = pPane->iPane;
	pInfo->iRegion = pPane->iRegion;
	pInfo->iWindowCount = pPane->iWindowCount;
	pInfo->iActiveIndex = pPane->iActiveIndex;
	pInfo->iActiveWindow = __xuiDockPaneActiveWindow(pPane);
	pInfo->iFirstVisibleTab = pPane->iFirstVisibleTab;
	pInfo->iVisibleTabCount = pPane->iVisibleTabCount;
	pInfo->bOverflow = pPane->bOverflow;
	pInfo->tRect = pPane->tRect;
	pInfo->tCaptionRect = pPane->tCaptionRect;
	pInfo->tTabStripRect = pPane->tTabStripRect;
	pInfo->tClientRect = pPane->tClientRect;
	pInfo->tOptionRect = pPane->tOptionRect;
	pInfo->tOverflowRect = pPane->tOverflowRect;
	return XUI_OK;
}

XUI_API int xuiDockPanelSetTabScrollButtonsVisible(xui_widget pWidget, int bVisible)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bVisible = bVisible ? 1 : 0;
	if ( pData->bTabScrollButtonsVisible == bVisible ) return XUI_OK;
	pData->bTabScrollButtonsVisible = bVisible;
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

XUI_API int xuiDockPanelGetTabScrollButtonsVisible(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return pData != NULL ? pData->bTabScrollButtonsVisible : 0;
}

XUI_API int xuiDockPanelGetPaneTabScrollRects(xui_widget pWidget, int iPane,
	xui_rect_t* pBackward, xui_rect_t* pForward)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_pane_slot_t* pPane = __xuiDockPaneAt(pData, iPane);
	if ( pPane == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pBackward != NULL ) *pBackward = pPane->tScrollBackwardRect;
	if ( pForward != NULL ) *pForward = pPane->tScrollForwardRect;
	return XUI_OK;
}

XUI_API int xuiDockPanelSetRegionSize(xui_widget pWidget, int iRegion, int iSizeMode, float fValue)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( (pData == NULL) || !__xuiDockRegionValid(iRegion) || !__xuiDockDimensionValid(fValue) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (iSizeMode != XUI_DOCK_PANEL_SIZE_PORTION) && (iSizeMode != XUI_DOCK_PANEL_SIZE_PIXEL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrRegions[iRegion].iSizeMode == iSizeMode && pData->arrRegions[iRegion].fValue == fValue ) return XUI_OK;
	pData->arrRegions[iRegion].iSizeMode = iSizeMode;
	pData->arrRegions[iRegion].fValue = fValue;
	pData->iLayoutChangeCount++;
	pData->iChangeCount++;
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

XUI_API int xuiDockPanelGetRegionSize(xui_widget pWidget, int iRegion, int* pSizeMode, float* pValue)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( (pData == NULL) || !__xuiDockRegionValid(iRegion) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pSizeMode != NULL ) *pSizeMode = pData->arrRegions[iRegion].iSizeMode;
	if ( pValue != NULL ) *pValue = pData->arrRegions[iRegion].fValue;
	return XUI_OK;
}

XUI_API int xuiDockPanelSetMetrics(xui_widget pWidget, const xui_dock_panel_metrics_t* pMetrics)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_panel_metrics_t tMetrics;
	if ( (pData == NULL) || !__xuiDockMetricsValid(pMetrics) ) return XUI_ERROR_INVALID_ARGUMENT;
	tMetrics = *pMetrics;
	tMetrics.iSize = sizeof(tMetrics);
	if ( memcmp(&pData->tMetrics, &tMetrics, sizeof(tMetrics)) == 0 ) return XUI_OK;
	pData->tMetrics = tMetrics;
	__xuiDockInvalidate(pWidget, 1);
	return XUI_OK;
}

XUI_API int xuiDockPanelGetMetrics(xui_widget pWidget, xui_dock_panel_metrics_t* pMetrics)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( (pData == NULL) || (pMetrics == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pMetrics = pData->tMetrics;
	pMetrics->iSize = sizeof(*pMetrics);
	return XUI_OK;
}

XUI_API int xuiDockPanelSetColors(xui_widget pWidget, const xui_dock_panel_colors_t* pColors)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( (pData == NULL) || (pColors == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( memcmp(&pData->tColors, pColors, sizeof(*pColors)) == 0 ) return XUI_OK;
	pData->tColors = *pColors;
	pData->bPaintColorsValid = 0;
	__xuiDockInvalidate(pWidget, 0);
	return XUI_OK;
}

XUI_API int xuiDockPanelGetColors(xui_widget pWidget, xui_dock_panel_colors_t* pColors)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( (pData == NULL) || (pColors == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pColors = pData->tColors;
	return XUI_OK;
}

XUI_API int xuiDockPanelSetWindowStateChangedOwned(xui_widget pWidget, xui_dock_window_state_proc onState, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onStateChanged, onState != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onStateChanged = onState;
	pData->pStateUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiDockPanelSetWindowStateChanged(xui_widget pWidget, xui_dock_window_state_proc onState, void* pUser)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onStateChanged) )
		return xuiDockPanelSetWindowStateChangedOwned(pWidget, onState, pUser, NULL);
	pData->onStateChanged = onState;
	pData->pStateUser = pUser;
	return XUI_OK;
}

XUI_API int xuiDockPanelSetActiveChangedOwned(xui_widget pWidget, xui_dock_active_proc onActive, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onActiveChanged, onActive != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onActiveChanged = onActive;
	pData->pActiveUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiDockPanelSetActiveChanged(xui_widget pWidget, xui_dock_active_proc onActive, void* pUser)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onActiveChanged) )
		return xuiDockPanelSetActiveChangedOwned(pWidget, onActive, pUser, NULL);
	pData->onActiveChanged = onActive;
	pData->pActiveUser = pUser;
	return XUI_OK;
}

XUI_API int xuiDockPanelSetWindowCloseOwned(xui_widget pWidget, xui_dock_window_close_proc onClose, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onClose, onClose != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onClose = onClose;
	pData->pCloseUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiDockPanelSetWindowClose(xui_widget pWidget, xui_dock_window_close_proc onClose, void* pUser)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onClose) )
		return xuiDockPanelSetWindowCloseOwned(pWidget, onClose, pUser, NULL);
	pData->onClose = onClose;
	pData->pCloseUser = pUser;
	return XUI_OK;
}

XUI_API int xuiDockPanelSetContextMenuOwned(xui_widget pWidget, xui_dock_context_proc onContext, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t ownedUpdate={0};
    int ownedStatus=xuiInternalCallbackUpdateBegin(pWidget,&pData->onContext,onContext!=NULL,pUser,pOwner,&ownedUpdate);
    if(ownedStatus!=XUI_OK)return ownedStatus;
    pData->onContext = onContext;
	pData->pContextUser = pUser;
    xuiInternalCallbackUpdatePublish(&ownedUpdate);
	return xuiInternalCallbackUpdateEnd(&ownedUpdate,XUI_OK);
}

XUI_API int xuiDockPanelSetContextMenu(xui_widget pWidget, xui_dock_context_proc onContext, void* pUser)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if(xuiInternalCallbackSlotOwned(pWidget,&pData->onContext))return xuiDockPanelSetContextMenuOwned(pWidget,onContext,pUser,NULL);
    pData->onContext = onContext;
	pData->pContextUser = pUser;
	return XUI_OK;
}

XUI_API int xuiDockPanelHitTest(xui_widget pWidget, float fX, float fY, xui_dock_hit_t* pHit)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( (pData == NULL) || (pHit == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	(void)__xuiDockHitLocal(pData, fX, fY, pHit);
	return XUI_OK;
}

XUI_API int xuiDockPanelFindDropTarget(xui_widget pWidget, int iWindow, float fX, float fY, xui_dock_drop_info_t* pInfo)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( (pData == NULL) || (pInfo == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiDockFindDropTarget(pWidget, pData, iWindow, fX, fY, pInfo);
}

XUI_API int xuiDockPanelGetDragPreview(xui_widget pWidget, xui_dock_drop_info_t* pInfo)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( (pData == NULL) || (pInfo == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pInfo = pData->tDragPreview;
	pInfo->iSize = sizeof(*pInfo);
	return XUI_OK;
}

XUI_API xui_widget xuiDockPanelGetOptionMenu(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return (pData != NULL) ? pData->pOptionMenu : NULL;
}

XUI_API xui_widget xuiDockPanelGetOverflowMenu(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return (pData != NULL) ? pData->pOverflowMenu : NULL;
}

XUI_API int xuiDockPanelSetMenuTitle(xui_widget pWidget, int iCommand, const char* sTitle)
{
	xui_dock_panel_data_t* pData;
	xui_dock_pane_slot_t* pPane;
	char* sNew;
	int iIndex;

	pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiDockMenuTitleIndexForCommand(iCommand);
	if ( iIndex < 0 || iIndex >= XUI_DOCK_PANEL_MENU_TITLE_COUNT ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sTitle == NULL || sTitle[0] == '\0' ) {
		xrtFree(pData->arrMenuTitle[iIndex]);
		pData->arrMenuTitle[iIndex] = NULL;
	} else {
		sNew = xrtStrDup(sTitle);
		if ( sNew == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		xrtFree(pData->arrMenuTitle[iIndex]);
		pData->arrMenuTitle[iIndex] = sNew;
	}
	if ( pData->pOptionMenu != NULL ) {
		pPane = (pData->iMenuPane >= 0) ? __xuiDockPaneAt(pData, pData->iMenuPane) : NULL;
		if ( pPane != NULL ) (void)__xuiDockBuildPaneMenu(pWidget, pData, pPane);
		else (void)xuiMenuClear(pData->pOptionMenu);
	}
	return XUI_OK;
}

XUI_API const char* xuiDockPanelGetMenuTitle(xui_widget pWidget, int iCommand)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return __xuiDockMenuTitleForCommand(pWidget, pData, iCommand);
}

XUI_API int xuiDockPanelSetTooltipText(xui_widget pWidget, int iTooltip, const char* sText)
{
	xui_dock_panel_data_t* pData;
	char* sNew;
	int iIndex;

	pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiDockTooltipTextIndexForId(iTooltip);
	if ( iIndex < 0 || iIndex >= XUI_DOCK_PANEL_TOOLTIP_TEXT_COUNT ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sText == NULL || sText[0] == '\0' ) {
		xrtFree(pData->arrTooltipText[iIndex]);
		pData->arrTooltipText[iIndex] = NULL;
		return XUI_OK;
	}
	sNew = xrtStrDup(sText);
	if ( sNew == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	xrtFree(pData->arrTooltipText[iIndex]);
	pData->arrTooltipText[iIndex] = sNew;
	return XUI_OK;
}

XUI_API const char* xuiDockPanelGetTooltipText(xui_widget pWidget, int iTooltip)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_context pContext = (pWidget != NULL) ? xuiWidgetGetContext(pWidget) : NULL;
	return __xuiDockTooltipTextForId(pContext, pData, iTooltip);
}

XUI_API int xuiDockPanelOpenPaneMenu(xui_widget pWidget, int iPane)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiDockOpenPaneMenu(pWidget, pData, iPane);
}

XUI_API int xuiDockPanelOpenOverflowMenu(xui_widget pWidget, int iPane)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiDockOpenOverflowMenu(pWidget, pData, iPane);
}

XUI_API int xuiDockPanelSaveState(xui_widget pWidget, xvalue** ppState)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xvalue* pRoot;
	xvalue* pRegions;
	xvalue* pWindows;
	xvalue* pFloating;
	int ret;
	int i;
	if ( (pData == NULL) || (ppState == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppState = NULL;
	pRoot = xrtValueObject();
	pRegions = xrtValueArray();
	pWindows = xrtValueArray();
	pFloating = xrtValueArray();
	if ( (pRoot == NULL) || (pRegions == NULL) || (pWindows == NULL) || (pFloating == NULL) ) {
		if ( pRoot != NULL ) xrtValueRelease(pRoot);
		if ( pRegions != NULL ) xrtValueRelease(pRegions);
		if ( pWindows != NULL ) xrtValueRelease(pWindows);
		if ( pFloating != NULL ) xrtValueRelease(pFloating);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	ret = __xuiDockStateSetText(pRoot, "kind", "xui.dockpanel");
	if ( ret == XUI_OK && !xuiXrtValueObjectSetInt(pRoot, "version", 0, 1) ) ret = XUI_ERROR_OUT_OF_MEMORY;
	for ( i = 0; ret == XUI_OK && i < XUI_DOCK_PANEL_REGION_COUNT; i++ ) {
		ret = __xuiDockStateAppendRegion(pData, pRegions, i);
	}
	for ( i = 0; ret == XUI_OK && i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		if ( pData->arrWindows[i].bUsed ) ret = __xuiDockStateAppendWindow(pWindows, &pData->arrWindows[i]);
	}
	for ( i = 0; ret == XUI_OK && i < pData->iFloatCount && i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		int w = pData->arrFloatOrder[i];
		if ( w >= 0 && w < XUI_DOCK_PANEL_WINDOW_CAPACITY && pData->arrWindows[w].bUsed && pData->arrWindows[w].iState == XUI_DOCK_PANEL_WINDOW_FLOATING ) {
			ret = __xuiDockStateAppendFloating(pFloating, &pData->arrWindows[w], i);
		}
	}
	for ( i = 0; ret == XUI_OK && i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		if ( pData->arrWindows[i].bUsed &&
		     pData->arrWindows[i].iState == XUI_DOCK_PANEL_WINDOW_FLOATING &&
		     __xuiDockFloatOrderIndex(pData, i) < 0 ) {
			ret = __xuiDockStateAppendFloating(pFloating, &pData->arrWindows[i], pData->iFloatCount + i);
		}
	}
	if ( ret == XUI_OK ) {
		if ( !xuiXrtValueObjectSetTake(pRoot, "regions", 0, pRegions, TRUE) ) {
			ret = XUI_ERROR_OUT_OF_MEMORY;
		} else {
			pRegions = NULL;
		}
	}
	if ( ret == XUI_OK ) {
		if ( !xuiXrtValueObjectSetTake(pRoot, "windows", 0, pWindows, TRUE) ) {
			ret = XUI_ERROR_OUT_OF_MEMORY;
		} else {
			pWindows = NULL;
		}
	}
	if ( ret == XUI_OK ) {
		if ( !xuiXrtValueObjectSetTake(pRoot, "floating", 0, pFloating, TRUE) ) {
			ret = XUI_ERROR_OUT_OF_MEMORY;
		} else {
			pFloating = NULL;
		}
	}
	if ( ret != XUI_OK ) {
		if ( pRegions != NULL ) xrtValueRelease(pRegions);
		if ( pWindows != NULL ) xrtValueRelease(pWindows);
		if ( pFloating != NULL ) xrtValueRelease(pFloating);
		xrtValueRelease(pRoot);
		return ret;
	}
	*ppState = pRoot;
	return XUI_OK;
}

XUI_API int xuiDockPanelLoadState(xui_widget pWidget, xvalue* pState)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	xui_dock_state_window_t arrInfo[XUI_DOCK_PANEL_WINDOW_CAPACITY];
	int arrRegionSeen[XUI_DOCK_PANEL_REGION_COUNT];
	xui_context pContext;
	xvalue* pValue;
	const char* sKind;
	int version;
	int ret;
	int i;
	if ( (pData == NULL) || (pState == NULL) || (xuiXrtValueType(pState) != XVALUE_OBJECT) ) return XUI_ERROR_INVALID_ARGUMENT;
	sKind = __xuiDockStateGetText(__xuiDockStateGet(pState, "kind"));
	if ( sKind != NULL && strcmp(sKind, "xui.dockpanel") != 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	pValue = __xuiDockStateGet(pState, "version");
	if ( (pValue == NULL) || !__xuiDockStateValueToInt(pValue, &version) || (version != 1) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(arrInfo, 0, sizeof(arrInfo));
	memset(arrRegionSeen, 0, sizeof(arrRegionSeen));
	ret = __xuiDockLoadPrepareWindows(pData, pState, arrInfo);
	if ( ret != XUI_OK ) return ret;
	ret = __xuiDockLoadValidateRegions(pData, pState, arrInfo, arrRegionSeen);
	if ( ret != XUI_OK ) return ret;
	ret = __xuiDockLoadValidateFloating(pData, pState, arrInfo);
	if ( ret != XUI_OK ) return ret;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	__xuiDockLoadClearLayout(pWidget, pData);
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		xui_dock_window_slot_t* pWin;
		if ( !pData->arrWindows[i].bUsed ) continue;
		pWin = &pData->arrWindows[i];
		pWin->iRegion = XUI_DOCK_PANEL_REGION_DOCUMENT;
		pWin->iLastRegion = arrInfo[i].iLastRegion;
		pWin->iAutoHideRegion = arrInfo[i].iAutoHideRegion;
		pWin->iLastSide = arrInfo[i].iLastSide;
		pWin->iLastTabIndex = arrInfo[i].iLastTabIndex;
		pWin->bClosable = arrInfo[i].bClosable;
		pWin->bDockable = arrInfo[i].bDockable;
		pWin->bMovable = arrInfo[i].bMovable;
		pWin->bResizable = arrInfo[i].bResizable;
		pWin->iResizeEdges = arrInfo[i].iResizeEdges;
		pWin->fMinWidth = arrInfo[i].fMinWidth;
		pWin->fMinHeight = arrInfo[i].fMinHeight;
		pWin->tFloatRect = arrInfo[i].tFloatRect;
		pWin->tLastDockRect = arrInfo[i].tLastDockRect;
		if ( !__xuiDockSetWindowState(pWidget, pData, pWin, XUI_DOCK_PANEL_WINDOW_HIDDEN) ) {
			ret = XUI_OK;
			goto done;
		}
	}
	ret = __xuiDockLoadApplyRegions(pWidget, pData, pState, arrInfo);
	if ( ret == XUI_OK ) ret = __xuiDockLoadApplyFloating(pWidget, pData, pState, arrInfo);
	if ( ret != XUI_OK ) {
		if ( !__xuiDockPanelWidgetAlive(pWidget, pData) ) {
			ret = XUI_OK;
			goto done;
		}
		__xuiDockLoadClearLayout(pWidget, pData);
		__xuiDockInvalidate(pWidget, 1);
		goto done;
	}
	for ( i = 0; i < XUI_DOCK_PANEL_WINDOW_CAPACITY; i++ ) {
		xui_dock_window_slot_t* pWin;
		if ( !pData->arrWindows[i].bUsed || !arrInfo[i].bInState || arrInfo[i].bInTree || arrInfo[i].bInFloating ) continue;
		pWin = &pData->arrWindows[i];
		if ( arrInfo[i].iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) {
			if ( !__xuiDockRegionIsAutoHideSide(pWin->iAutoHideRegion) ) {
				pWin->iAutoHideRegion = __xuiDockAutoHideRegionFromLast(pWin->iLastRegion, pWin->iLastSide);
			}
			if ( !__xuiDockRegionIsAutoHideSide(pWin->iAutoHideRegion) ) {
				pWin->iAutoHideRegion = XUI_DOCK_PANEL_REGION_LEFT;
			}
			if ( pWin->iLastSide == XUI_DOCK_PANEL_SIDE_NONE ) pWin->iLastSide = XUI_DOCK_PANEL_SIDE_FILL;
			if ( !__xuiDockSetWindowState(pWidget, pData, pWin, XUI_DOCK_PANEL_WINDOW_AUTO_HIDE) ) {
				ret = XUI_OK;
				goto done;
			}
		} else {
			if ( !__xuiDockSetWindowState(pWidget, pData, pWin, XUI_DOCK_PANEL_WINDOW_HIDDEN) ) {
				ret = XUI_OK;
				goto done;
			}
		}
	}
	pData->iChangeCount++;
	pData->iLayoutChangeCount++;
	pData->iWindowChangeCount++;
	__xuiDockInvalidate(pWidget, 1);
	ret = XUI_OK;
done:
	xuiInternalOperationLeave(pContext);
	return ret;
}

XUI_API void xuiDockPanelStateFree(xvalue* pState)
{
	if ( pState != NULL ) xrtValueRelease(pState);
}

XUI_API int xuiDockPanelStateGetCounts(xvalue* pState, int* pRegionCount, int* pWindowCount, int* pFloatingCount)
{
	xvalue* pRegions;
	xvalue* pWindows;
	xvalue* pFloating;
	if ( (pState == NULL) || (xuiXrtValueType(pState) != XVALUE_OBJECT) ) return XUI_ERROR_INVALID_ARGUMENT;
	pRegions = __xuiDockStateGet(pState, "regions");
	pWindows = __xuiDockStateGet(pState, "windows");
	pFloating = __xuiDockStateGet(pState, "floating");
	if ( (pRegions == NULL) || (xuiXrtValueType(pRegions) != XVALUE_ARRAY) ||
	     (pWindows == NULL) || (xuiXrtValueType(pWindows) != XVALUE_ARRAY) ||
	     (pFloating == NULL) || (xuiXrtValueType(pFloating) != XVALUE_ARRAY) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pRegionCount != NULL ) *pRegionCount = (int)xrtValueCount(pRegions);
	if ( pWindowCount != NULL ) *pWindowCount = (int)xrtValueCount(pWindows);
	if ( pFloatingCount != NULL ) *pFloatingCount = (int)xrtValueCount(pFloating);
	return XUI_OK;
}

XUI_API int xuiDockPanelSaveXSONFile(xui_widget pWidget, const char* sPath)
{
	xvalue* pState;
	int ret;
	if ( (sPath == NULL) || (sPath[0] == 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	ret = xuiDockPanelSaveState(pWidget, &pState);
	if ( ret != XUI_OK ) return ret;
	ret = xrtXlonStringifyFile(sPath, pState, true) ? XUI_OK : XUI_ERROR_RESOURCE_FAILED;
	xrtValueRelease(pState);
	return ret;
}

XUI_API int xuiDockPanelLoadXSONFile(xui_widget pWidget, const char* sPath)
{
	xvalue* pState;
	int ret;
	if ( (sPath == NULL) || (sPath[0] == 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = xrtXlonParseFile(sPath);
	if ( (pState == NULL) || (xuiXrtValueType(pState) == XVALUE_NULL) ) {
		if ( pState != NULL ) xrtValueRelease(pState);
		return XUI_ERROR_RESOURCE_FAILED;
	}
	ret = xuiDockPanelLoadState(pWidget, pState);
	xrtValueRelease(pState);
	return ret;
}

XUI_API int xuiDockPanelGetChangeCount(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

XUI_API int xuiDockPanelGetLayoutChangeCount(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return (pData != NULL) ? pData->iLayoutChangeCount : 0;
}

XUI_API int xuiDockPanelGetWindowChangeCount(xui_widget pWidget)
{
	xui_dock_panel_data_t* pData = __xuiDockPanelGetData(pWidget);
	return (pData != NULL) ? pData->iWindowChangeCount : 0;
}

#endif
