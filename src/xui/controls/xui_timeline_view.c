#include "xui_config.h"
#if XUI_ENABLE_TIMELINE_VIEW
#include "xui_internal.h"
#include "xui_pointer_press_internal.h"
#include "xui_native_accessibility_internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XUI_TIMELINE_DEFAULT_FRAME_COUNT 120
#define XUI_TIMELINE_DEFAULT_FRAME_RATE 24.0f
#define XUI_TIMELINE_DEFAULT_LAYER_WIDTH 160.0f
#define XUI_TIMELINE_DEFAULT_FRAME_WIDTH 12.0f
#define XUI_TIMELINE_DEFAULT_MIN_FRAME_WIDTH 6.0f
#define XUI_TIMELINE_DEFAULT_MAX_FRAME_WIDTH 40.0f
#define XUI_TIMELINE_DEFAULT_ROW_HEIGHT 22.0f
#define XUI_TIMELINE_DEFAULT_RULER_HEIGHT 24.0f
#define XUI_TIMELINE_MENU_TITLE_COUNT 14
#define XUI_TIMELINE_RULER_WIDTH_CACHE 256
#define XUI_TIMELINE_RENDER_ABORTED 1
#define XUI_TIMELINE_ACCESSIBLE_CELL_BIT (UINT64_C(1) << 63)

typedef struct xui_timeline_value_t {
	xvalue* pValue;
	struct xui_timeline_value_t* pNext;
} xui_timeline_value_t;

/* Allocated only when the first value is installed. Native pUser stays intact. */
typedef struct xui_timeline_values_t {
	xui_timeline_value_t* arrLayers[XUI_TIMELINE_LAYER_CAPACITY];
	xui_timeline_value_t* arrFrames[XUI_TIMELINE_FRAME_CAPACITY];
	xui_timeline_value_t* arrSpans[XUI_TIMELINE_SPAN_CAPACITY];
} xui_timeline_values_t;

typedef struct xui_timeline_retirement_t {
	xui_call_scope_t tCall;
	xrtownershipscope tMutation;
	xui_timeline_value_t* pRetired;
} xui_timeline_retirement_t;

typedef struct xui_timeline_ruler_width_t {
	int iLabel;
	float fWidth;
} xui_timeline_ruler_width_t;

typedef struct xui_timeline_view_data_t {
	xui_timeline_values_t* pValues;
	xui_widget pFrame;
	xui_widget pViewport;
	xui_widget pLayerMenu;
	xui_widget pFrameMenu;
	char* arrMenuTitle[XUI_TIMELINE_MENU_TITLE_COUNT];
	xui_font pFont;
	xui_timeline_layer_t arrLayers[XUI_TIMELINE_LAYER_CAPACITY];
	xui_timeline_frame_t arrFrames[XUI_TIMELINE_FRAME_CAPACITY];
	xui_timeline_span_t arrSpans[XUI_TIMELINE_SPAN_CAPACITY];
	unsigned char arrLayerCustomColor[XUI_TIMELINE_LAYER_CAPACITY];
	unsigned char arrSpanCustomColor[XUI_TIMELINE_SPAN_CAPACITY];
	uint32_t iPreparedStyleHash;
	xui_font pPreparedFont;
	xui_font pRulerWidthFont;
	uint32_t iRulerWidthDpiGeneration;
	xui_timeline_ruler_width_t arrRulerWidths[XUI_TIMELINE_RULER_WIDTH_CACHE];
	int bPaintStylePrepared;
	xui_timeline_selection_t arrSelection[XUI_TIMELINE_SELECTION_CAPACITY];
	xui_timeline_selection_t arrDragBaseSelection[XUI_TIMELINE_SELECTION_CAPACITY];
	int iLayerCount;
	int iFrameRecordCount;
	int iSpanCount;
	int iSelectionCount;
	int iDragBaseSelectionCount;
	int iNextLayerId;
	int iNextSpanId;
	int iTotalFrames;
	float fFrameRate;
	int iCurrentFrame;
	int iActiveLayer;
	uint32_t iAccessibleTrackEpoch;
	uint64_t iAccessibleActiveTrack;
	uint64_t iAccessibleCellSerial;
	int iAccessibleFrame;
	char sAccessibleCellName[XUI_TIMELINE_NAME_CAPACITY + 32];
	int iAnchorLayer;
	int iAnchorFrame;
	int iHoverLayer;
	int iHoverFrame;
	int iHoverSpanId;
	int bDraggingPlayhead;
	int bDraggingSelection;
	xui_pointer_owner_t tPointerOwner;
	/* A callback can cancel an in-flight gesture while leaving the widget alive. */
	uint32_t iInteractionGeneration;
	int bDragMoved;
	int bDragSelectingState;
	int iDragLayer;
	int iDragFrame;
	uint32_t iDragModifiers;
	float fDragStartX;
	float fDragStartY;
	double fPlayheadGrabOffsetX;
	xui_timeline_hit_t tHoverHit;
	xui_timeline_hit_t tContextHit;
	float fLayerHeaderWidth;
	float fFrameWidth;
	float fMinFrameWidth;
	float fMaxFrameWidth;
	float fRowHeight;
	float fRulerHeight;
	int iScrollbarMode;
	int bShowVisibilityFeature;
	int bShowLockFeature;
	xui_timeline_view_colors_t tColors;
	xui_timeline_current_frame_changing_proc onCurrentChanging;
	xui_timeline_current_frame_changed_proc onCurrentChanged;
	void* pCurrentChangingUser;
	void* pCurrentChangedUser;
	xui_timeline_layer_changing_proc onLayerChanging;
	xui_timeline_layer_changed_proc onLayerChanged;
	void* pLayerChangingUser;
	void* pLayerChangedUser;
	xui_timeline_frame_changing_proc onFrameChanging;
	xui_timeline_frame_changed_proc onFrameChanged;
	void* pFrameChangingUser;
	void* pFrameChangedUser;
	xui_timeline_span_changing_proc onSpanChanging;
	xui_timeline_span_changed_proc onSpanChanged;
	void* pSpanChangingUser;
	void* pSpanChangedUser;
	xui_timeline_layer_selected_proc onLayerSelected;
	void* pLayerSelectedUser;
	xui_timeline_context_opening_proc onContextOpening;
	xui_timeline_context_command_proc onContextCommand;
	void* pContextOpeningUser;
	void* pContextCommandUser;
	xui_timeline_frame_click_proc onFrameClick;
	xui_timeline_frame_click_proc onFrameDoubleClick;
	void* pFrameClickUser;
	void* pFrameDoubleClickUser;
	xui_timeline_selection_proc onSelection;
	void* pSelectionUser;
	xui_timeline_layer_renderer_proc onLayerRender;
	xui_timeline_ruler_renderer_proc onRulerRender;
	xui_timeline_frame_renderer_proc onFrameRender;
	xui_timeline_span_renderer_proc onSpanRender;
	void* pLayerRenderUser;
	void* pRulerRenderUser;
	void* pFrameRenderUser;
	void* pSpanRenderUser;
	int iChangeCount;
	int iCurrentFrameChangeCount;
	int iLayerChangeCount;
	int iFrameChangeCount;
	int iSpanChangeCount;
	int iSelectionChangeCount;
	int iClickCount;
} xui_timeline_view_data_t;

typedef struct xui_timeline_paint_t {
    xui_timeline_view_colors_t tColors;
    uint32_t iLayerAccentColor;
    xui_font pFont;
} xui_timeline_paint_t;

static xui_font __xuiTimeLineResolveFont(xui_widget pWidget, xui_font pOverride)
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

static int __xuiTimeLineSyncMenuFonts(xui_timeline_view_data_t* pData, xui_font pFont)
{
	xui_font pOldFont = xuiInternalMenuGetFontOverride(pData->pLayerMenu);
	int iRet = pData->pLayerMenu != NULL ? xuiMenuSetFont(pData->pLayerMenu, pFont) : XUI_OK;
	if ( iRet == XUI_OK && pData->pFrameMenu != NULL ) {
		iRet = xuiMenuSetFont(pData->pFrameMenu, pFont);
		if ( iRet != XUI_OK && pData->pLayerMenu != NULL ) (void)xuiMenuSetFont(pData->pLayerMenu, pOldFont);
	}
	return iRet;
}

static void __xuiTimeLineStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
{
    xui_style_property_t tProperty;
    memset(&tProperty, 0, sizeof(tProperty));
    tProperty.iSize = sizeof(tProperty);
    if ( xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty) == XUI_OK &&
         tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) *pColor = tProperty.tValue.iColor;
}

static void __xuiTimeLineResolvePaint(xui_widget pWidget, const xui_timeline_view_data_t* pData, xui_timeline_paint_t* pPaint)
{
    pPaint->tColors = pData->tColors;
    pPaint->pFont = __xuiTimeLineResolveFont(pWidget, pData->pFont);
    pPaint->iLayerAccentColor = XUI_COLOR_RGBA(74, 144, 226, 255);
    __xuiTimeLineStyleColor(pWidget, "timelineview.background.color", &pPaint->tColors.iBackgroundColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.corner.color", &pPaint->tColors.iCornerColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.ruler.color", &pPaint->tColors.iRulerColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.layer.color", &pPaint->tColors.iLayerColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.layer.alt_color", &pPaint->tColors.iLayerAltColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.grid.color", &pPaint->tColors.iGridColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.grid.strong_color", &pPaint->tColors.iGridStrongColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.text.color", &pPaint->tColors.iTextColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.text.muted_color", &pPaint->tColors.iMutedTextColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.selection.color", &pPaint->tColors.iSelectedColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.hover.color", &pPaint->tColors.iHoverColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.current.color", &pPaint->tColors.iCurrentColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.frame.color", &pPaint->tColors.iFrameColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.frame.key_color", &pPaint->tColors.iKeyFrameColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.frame.blank_key_color", &pPaint->tColors.iBlankKeyFrameColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.span.color", &pPaint->tColors.iSpanColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.span.text_color", &pPaint->tColors.iSpanTextColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.icon.color", &pPaint->tColors.iIconColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.icon.hidden_color", &pPaint->tColors.iHiddenIconColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.icon.locked_color", &pPaint->tColors.iLockedIconColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.border.color", &pPaint->tColors.iBorderColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.focus.color", &pPaint->tColors.iFocusColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.disabled.color", &pPaint->tColors.iDisabledColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.scrollbar.track_color", &pPaint->tColors.iTrackColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.scrollbar.thumb_color", &pPaint->tColors.iThumbColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.scrollbar.hover_color", &pPaint->tColors.iScrollbarHoverColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.scrollbar.active_color", &pPaint->tColors.iScrollbarActiveColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.scrollbar.focus_color", &pPaint->tColors.iScrollbarFocusColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.scrollbar.disabled_color", &pPaint->tColors.iScrollbarDisabledColor);
    __xuiTimeLineStyleColor(pWidget, "timelineview.layer.accent_color", &pPaint->iLayerAccentColor);
}

static void __xuiTimeLineRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
    static const char* const arrKeys[] = {
        "timelineview.background.color",
        "timelineview.corner.color",
        "timelineview.ruler.color",
        "timelineview.layer.color",
        "timelineview.layer.alt_color",
        "timelineview.grid.color",
        "timelineview.grid.strong_color",
        "timelineview.text.color",
        "timelineview.text.muted_color",
        "timelineview.selection.color",
        "timelineview.hover.color",
        "timelineview.current.color",
        "timelineview.frame.color",
        "timelineview.frame.key_color",
        "timelineview.frame.blank_key_color",
        "timelineview.span.color",
        "timelineview.span.text_color",
        "timelineview.icon.color",
        "timelineview.icon.hidden_color",
        "timelineview.icon.locked_color",
        "timelineview.border.color",
        "timelineview.focus.color",
        "timelineview.disabled.color",
        "timelineview.scrollbar.track_color",
        "timelineview.scrollbar.thumb_color",
        "timelineview.scrollbar.hover_color",
        "timelineview.scrollbar.active_color",
        "timelineview.scrollbar.focus_color",
        "timelineview.scrollbar.disabled_color",
        "timelineview.layer.accent_color"
    };
    xui_style_property_info_t tInfo;
    size_t i;
    if ( xuiStyleFindProperty(pContext, "font.name") == 0 ) {
        tInfo = (xui_style_property_info_t){.iSize = sizeof(tInfo), .sName = "font.name",
            .iValueType = XUI_STYLE_VALUE_STRING, .iFlags = XUI_STYLE_PROPERTY_INHERITED,
            .iDirtyFlags = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER};
        (void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
    }
    for ( i = 0; i < sizeof(arrKeys) / sizeof(arrKeys[0]); i++ ) {
        if ( xuiStyleFindProperty(pContext, arrKeys[i]) != 0 ) continue;
        memset(&tInfo, 0, sizeof(tInfo));
        tInfo.iSize = sizeof(tInfo);
        tInfo.sName = arrKeys[i];
        tInfo.iValueType = XUI_STYLE_VALUE_COLOR;
        tInfo.iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
        tInfo.pWidgetType = pType;
        (void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
    }
}

static xui_timeline_view_data_t* __xuiTimeLineViewGetData(xui_widget pWidget);
static void __xuiTimeLineMenuSelect(xui_widget pMenu, int iIndex, int iValue, void* pUser);
static int __xuiTimeLineRunContextCommand(xui_widget pWidget, xui_timeline_view_data_t* pData, int iCommand);
static float __xuiTimeLineLayerHeight(const xui_timeline_view_data_t* pData, int iLayer);
static int __xuiTimeLineEnsureFrameVisible(xui_widget pWidget, xui_timeline_view_data_t* pData, int iLayer, int iFrame);
static int __xuiTimeLineSyncOffset(xui_context pContext, xui_widget pWidget, xui_timeline_view_data_t* pData,
	float fOldX, float fOldY, int iResult);

static int __xuiTimeLineAlive(xui_context pContext, xui_widget pWidget,
	const xui_timeline_view_data_t* pExpected)
{
	return xuiInternalContextIsValid(pContext) &&
		!xuiInternalContextDestroyPending(pContext) &&
		xuiInternalWidgetIsValid(pWidget) &&
		__xuiTimeLineViewGetData(pWidget) == pExpected;
}

static int __xuiTimeLineCanInteract(xui_widget pWidget)
{
	return xuiWidgetGetEffectiveEnabled(pWidget) &&
		xuiWidgetGetEffectiveVisible(pWidget);
}

static int __xuiTimeLineInteractionContinues(xui_context pContext, xui_widget pWidget,
	const xui_timeline_view_data_t* pData, uint32_t iGeneration)
{
	return __xuiTimeLineAlive(pContext, pWidget, pData) && __xuiTimeLineCanInteract(pWidget) &&
		pData->iInteractionGeneration == iGeneration;
}

static float __xuiTimeLineMax(float a, float b) { return (a > b) ? a : b; }
static float __xuiTimeLineMin(float a, float b) { return (a < b) ? a : b; }
static int __xuiTimeLineClampInt(int v, int mn, int mx) { if ( v < mn ) return mn; if ( v > mx ) return mx; return v; }
static float __xuiTimeLineClampFloat(float v, float mn, float mx) { if ( v < mn ) return mn; if ( v > mx ) return mx; return v; }
static int __xuiTimeLineAlpha(uint32_t c) { return (int)(c & 0xffu); }

static int __xuiTimeLineMetricValid(float fValue)
{
	return (fValue == fValue) && (fValue > 0.0f) && (fValue <= XUI_LAYOUT_UNBOUNDED);
}

static int __xuiTimeLineCoordinateValid(float fValue)
{
	return (fValue == fValue) && (fValue >= -XUI_LAYOUT_UNBOUNDED) && (fValue <= XUI_LAYOUT_UNBOUNDED);
}

static int __xuiTimeLineFrameExtentValid(int iFrameCount, float fFrameWidth)
{
	double fExtent;
	if ( (iFrameCount <= 0) || !__xuiTimeLineMetricValid(fFrameWidth) ) return 0;
	fExtent = (double)iFrameCount * (double)fFrameWidth;
	return fExtent <= (double)XUI_LAYOUT_UNBOUNDED;
}

static int __xuiTimeLineHeightExtentValid(const xui_timeline_view_data_t* pData,
	int iOverrideLayer, float fOverrideHeight)
{
	double fHeight;
	int i;
	if ( pData == NULL ) return 0;
	fHeight = 0.0;
	for ( i = 0; i < pData->iLayerCount; ++i ) {
		float fLayerHeight = (i == iOverrideLayer) ? fOverrideHeight : __xuiTimeLineLayerHeight(pData, i);
		if ( !__xuiTimeLineMetricValid(fLayerHeight) ) return 0;
		fHeight += (double)fLayerHeight;
		if ( fHeight > (double)XUI_LAYOUT_UNBOUNDED ) return 0;
	}
	return 1;
}

static int __xuiTimeLineFrameTypeNormalize(int iType)
{
	if ( (iType < XUI_TIMELINE_FRAME_EMPTY) || (iType > XUI_TIMELINE_FRAME_BLANK_KEY) ) return XUI_TIMELINE_FRAME_EMPTY;
	return iType;
}

static int __xuiTimeLineFrameTypeValid(int iType)
{
	return iType >= XUI_TIMELINE_FRAME_EMPTY && iType <= XUI_TIMELINE_FRAME_BLANK_KEY;
}

static int __xuiTimeLineSpanTypeNormalize(int iType)
{
	if ( (iType < XUI_TIMELINE_SPAN_CUSTOM) || (iType > XUI_TIMELINE_SPAN_HOLD) ) return XUI_TIMELINE_SPAN_CUSTOM;
	return iType;
}

static int __xuiTimeLineSpanTypeValid(int iType)
{
	return iType >= XUI_TIMELINE_SPAN_CUSTOM && iType <= XUI_TIMELINE_SPAN_HOLD;
}

static int __xuiTimeLineScrollbarModeValid(int iMode)
{
	return (iMode == XUI_SCROLLBAR_MODE_FULL) || (iMode == XUI_SCROLLBAR_MODE_COMPACT);
}

static void __xuiTimeLineCopy(char* sDst, int iCapacity, const char* sSrc)
{
	size_t iLength;
	size_t iMaxLength;
	if ( (sDst == NULL) || (iCapacity <= 0) ) return;
	if ( sSrc == NULL ) sSrc = "";
	iMaxLength = (size_t)iCapacity - 1u;
	iLength = strlen(sSrc);
	if ( iLength > iMaxLength ) iLength = iMaxLength;
	if ( iLength > 0u ) memcpy(sDst, sSrc, iLength);
	sDst[iLength] = '\0';
	xuiInternalUtf8TrimIncomplete(sDst);
}

static void __xuiTimeLineDefaultColors(xui_timeline_view_colors_t* pColors)
{
	memset(pColors, 0, sizeof(*pColors));
	pColors->iBackgroundColor = XUI_COLOR_RGBA(248, 251, 255, 255);
	pColors->iCornerColor = XUI_COLOR_RGBA(235, 242, 250, 255);
	pColors->iRulerColor = XUI_COLOR_RGBA(241, 247, 253, 255);
	pColors->iLayerColor = XUI_COLOR_RGBA(246, 250, 254, 255);
	pColors->iLayerAltColor = XUI_COLOR_RGBA(239, 246, 253, 255);
	pColors->iGridColor = XUI_COLOR_RGBA(217, 229, 241, 255);
	pColors->iGridStrongColor = XUI_COLOR_RGBA(190, 211, 230, 255);
	pColors->iTextColor = XUI_COLOR_RGBA(36, 52, 72, 255);
	pColors->iMutedTextColor = XUI_COLOR_RGBA(112, 133, 156, 255);
	pColors->iSelectedColor = XUI_COLOR_RGBA(48, 126, 215, 72);
	pColors->iHoverColor = XUI_COLOR_RGBA(111, 178, 239, 42);
	pColors->iCurrentColor = XUI_COLOR_RGBA(225, 66, 80, 255);
	pColors->iFrameColor = XUI_COLOR_RGBA(94, 143, 188, 255);
	pColors->iKeyFrameColor = XUI_COLOR_RGBA(42, 116, 204, 255);
	pColors->iBlankKeyFrameColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	pColors->iSpanColor = XUI_COLOR_RGBA(72, 151, 215, 185);
	pColors->iSpanTextColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	pColors->iIconColor = XUI_COLOR_RGBA(78, 106, 135, 255);
	pColors->iHiddenIconColor = XUI_COLOR_RGBA(172, 190, 207, 255);
	pColors->iLockedIconColor = XUI_COLOR_RGBA(212, 118, 74, 255);
	pColors->iBorderColor = XUI_COLOR_RGBA(151, 178, 205, 255);
	pColors->iFocusColor = XUI_COLOR_RGBA(47, 125, 214, 255);
	pColors->iDisabledColor = XUI_COLOR_RGBA(154, 172, 190, 255);
	pColors->iTrackColor = XUI_COLOR_RGBA(220, 232, 244, 255);
	pColors->iThumbColor = XUI_COLOR_RGBA(128, 166, 202, 255);
	pColors->iScrollbarHoverColor = XUI_COLOR_RGBA(105, 152, 195, 255);
	pColors->iScrollbarActiveColor = XUI_COLOR_RGBA(62, 126, 184, 255);
	pColors->iScrollbarFocusColor = XUI_COLOR_RGBA(47, 125, 214, 255);
	pColors->iScrollbarDisabledColor = XUI_COLOR_RGBA(210, 220, 230, 255);
}

static void __xuiTimeLineDefaults(xui_timeline_view_data_t* pData)
{
	memset(pData, 0, sizeof(*pData));
	pData->iNextLayerId = 1;
	pData->iNextSpanId = 1;
	pData->iTotalFrames = XUI_TIMELINE_DEFAULT_FRAME_COUNT;
	pData->fFrameRate = XUI_TIMELINE_DEFAULT_FRAME_RATE;
	pData->iCurrentFrame = 0;
	pData->iActiveLayer = -1;
	pData->iAnchorLayer = -1;
	pData->iAnchorFrame = -1;
	pData->iDragBaseSelectionCount = 0;
	pData->bDragSelectingState = 0;
	pData->iHoverLayer = -1;
	pData->iHoverFrame = -1;
	pData->iHoverSpanId = -1;
	pData->iDragLayer = -1;
	pData->iDragFrame = -1;
	pData->iDragModifiers = 0;
	pData->fLayerHeaderWidth = XUI_TIMELINE_DEFAULT_LAYER_WIDTH;
	pData->fFrameWidth = XUI_TIMELINE_DEFAULT_FRAME_WIDTH;
	pData->fMinFrameWidth = XUI_TIMELINE_DEFAULT_MIN_FRAME_WIDTH;
	pData->fMaxFrameWidth = XUI_TIMELINE_DEFAULT_MAX_FRAME_WIDTH;
	pData->fRowHeight = XUI_TIMELINE_DEFAULT_ROW_HEIGHT;
	pData->fRulerHeight = XUI_TIMELINE_DEFAULT_RULER_HEIGHT;
	pData->iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	pData->bShowVisibilityFeature = 1;
	pData->bShowLockFeature = 1;
	__xuiTimeLineDefaultColors(&pData->tColors);
}

static int __xuiTimeLineDescValid(const xui_timeline_view_desc_t* pDesc)
{
	float fFrameWidth;
	float fMinFrameWidth;
	float fMaxFrameWidth;
	int iFrameCount;
	if ( pDesc == NULL ) return 1;
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(xui_timeline_view_desc_t)) ) return 0;
	if ( pDesc->iFrameCount < 0 || pDesc->fFrameRate < 0.0f ||
	     pDesc->fLayerHeaderWidth < 0.0f || pDesc->fFrameWidth < 0.0f ||
	     pDesc->fMinFrameWidth < 0.0f || pDesc->fMaxFrameWidth < 0.0f ||
	     pDesc->fRowHeight < 0.0f || pDesc->fRulerHeight < 0.0f ) return 0;
	if ( (pDesc->fFrameRate != 0.0f && !__xuiTimeLineMetricValid(pDesc->fFrameRate)) ||
	     (pDesc->fLayerHeaderWidth != 0.0f && !__xuiTimeLineMetricValid(pDesc->fLayerHeaderWidth)) ||
	     (pDesc->fFrameWidth != 0.0f && !__xuiTimeLineMetricValid(pDesc->fFrameWidth)) ||
	     (pDesc->fMinFrameWidth != 0.0f && !__xuiTimeLineMetricValid(pDesc->fMinFrameWidth)) ||
	     (pDesc->fMaxFrameWidth != 0.0f && !__xuiTimeLineMetricValid(pDesc->fMaxFrameWidth)) ||
	     (pDesc->fRowHeight != 0.0f && !__xuiTimeLineMetricValid(pDesc->fRowHeight)) ||
	     (pDesc->fRulerHeight != 0.0f && !__xuiTimeLineMetricValid(pDesc->fRulerHeight)) ) return 0;
	fMinFrameWidth = (pDesc->fMinFrameWidth > 0.0f) ? pDesc->fMinFrameWidth : XUI_TIMELINE_DEFAULT_MIN_FRAME_WIDTH;
	fMaxFrameWidth = (pDesc->fMaxFrameWidth > 0.0f) ? pDesc->fMaxFrameWidth : XUI_TIMELINE_DEFAULT_MAX_FRAME_WIDTH;
	if ( fMinFrameWidth > fMaxFrameWidth ) return 0;
	fFrameWidth = (pDesc->fFrameWidth > 0.0f) ? pDesc->fFrameWidth : XUI_TIMELINE_DEFAULT_FRAME_WIDTH;
	fFrameWidth = __xuiTimeLineClampFloat(fFrameWidth, fMinFrameWidth, fMaxFrameWidth);
	iFrameCount = (pDesc->iFrameCount > 0) ? pDesc->iFrameCount : XUI_TIMELINE_DEFAULT_FRAME_COUNT;
	if ( !__xuiTimeLineFrameExtentValid(iFrameCount, fFrameWidth) ) return 0;
	if ( !__xuiTimeLineScrollbarModeValid(pDesc->iScrollbarMode) ) return 0;
	return 1;
}

static void __xuiTimeLineApplyDesc(xui_timeline_view_data_t* pData, const xui_timeline_view_desc_t* pDesc)
{
	if ( pDesc == NULL ) return;
	if ( pDesc->pFont != NULL ) pData->pFont = pDesc->pFont;
	if ( pDesc->iFrameCount > 0 ) pData->iTotalFrames = pDesc->iFrameCount;
	if ( pDesc->fFrameRate > 0.0f ) pData->fFrameRate = pDesc->fFrameRate;
	if ( pDesc->iCurrentFrame >= 0 ) pData->iCurrentFrame = __xuiTimeLineClampInt(pDesc->iCurrentFrame, 0, pData->iTotalFrames - 1);
	if ( pDesc->fLayerHeaderWidth > 0.0f ) pData->fLayerHeaderWidth = pDesc->fLayerHeaderWidth;
	if ( pDesc->fFrameWidth > 0.0f ) pData->fFrameWidth = pDesc->fFrameWidth;
	if ( pDesc->fMinFrameWidth > 0.0f ) pData->fMinFrameWidth = pDesc->fMinFrameWidth;
	if ( pDesc->fMaxFrameWidth > 0.0f ) pData->fMaxFrameWidth = pDesc->fMaxFrameWidth;
	pData->fFrameWidth = __xuiTimeLineClampFloat(pData->fFrameWidth, pData->fMinFrameWidth, pData->fMaxFrameWidth);
	if ( pDesc->fRowHeight > 0.0f ) pData->fRowHeight = pDesc->fRowHeight;
	if ( pDesc->fRulerHeight > 0.0f ) pData->fRulerHeight = pDesc->fRulerHeight;
	pData->iScrollbarMode = pDesc->iScrollbarMode;
	if ( pDesc->bShowVisibilityFeature != 0 ) pData->bShowVisibilityFeature = 1;
	if ( pDesc->bShowLockFeature != 0 ) pData->bShowLockFeature = 1;
	if ( pDesc->tColors.iBackgroundColor != 0 ) pData->tColors = pDesc->tColors;
}

static xui_rect_t __xuiTimeLineLocalRect(xui_widget pWidget)
{
	xui_rect_t tRect;
	tRect = xuiWidgetGetRect(pWidget);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	return tRect;
}

static xui_rect_t __xuiTimeLineViewportRect(xui_widget pWidget, const xui_timeline_view_data_t* pData)
{
	xui_rect_t tRect;
	if ( pData->pFrame != NULL ) {
		xui_rect_t tFrame = xuiWidgetGetRect(pData->pFrame);
		tRect = xuiScrollFrameGetViewportRect(pData->pFrame);
		tRect.fX += tFrame.fX;
		tRect.fY += tFrame.fY;
		return tRect;
	}
	tRect = __xuiTimeLineLocalRect(pWidget);
	tRect.fX += pData->fLayerHeaderWidth;
	tRect.fY += pData->fRulerHeight;
	tRect.fW = __xuiTimeLineMax(1.0f, tRect.fW - pData->fLayerHeaderWidth);
	tRect.fH = __xuiTimeLineMax(1.0f, tRect.fH - pData->fRulerHeight);
	return xuiInternalSnapRect(tRect);
}

static xui_rect_t __xuiTimeLineRulerRect(xui_widget pWidget, const xui_timeline_view_data_t* pData)
{
	xui_rect_t tRect;
	tRect = __xuiTimeLineLocalRect(pWidget);
	tRect.fX = pData->fLayerHeaderWidth;
	tRect.fY = 0.0f;
	tRect.fW = __xuiTimeLineMax(0.0f, tRect.fW - pData->fLayerHeaderWidth);
	tRect.fH = pData->fRulerHeight;
	return xuiInternalSnapRect(tRect);
}

static xui_rect_t __xuiTimeLineLayerRect(xui_widget pWidget, const xui_timeline_view_data_t* pData)
{
	xui_rect_t tRect;
	tRect = __xuiTimeLineLocalRect(pWidget);
	tRect.fX = 0.0f;
	tRect.fY = pData->fRulerHeight;
	tRect.fW = pData->fLayerHeaderWidth;
	tRect.fH = __xuiTimeLineMax(0.0f, tRect.fH - pData->fRulerHeight);
	return xuiInternalSnapRect(tRect);
}

static float __xuiTimeLineLayerHeight(const xui_timeline_view_data_t* pData, int iLayer)
{
	if ( (iLayer < 0) || (iLayer >= pData->iLayerCount) ) return pData->fRowHeight;
	return (pData->arrLayers[iLayer].fHeight > 0.0f) ? pData->arrLayers[iLayer].fHeight : pData->fRowHeight;
}

static float __xuiTimeLineLayerTop(const xui_timeline_view_data_t* pData, int iLayer)
{
	float fY;
	int i;
	fY = 0.0f;
	for ( i = 0; i < iLayer && i < pData->iLayerCount; i++ ) {
		fY += __xuiTimeLineLayerHeight(pData, i);
	}
	return fY;
}

static void __xuiTimeLineBuildLayerTops(const xui_timeline_view_data_t* pData,
	float arrLayerTop[XUI_TIMELINE_LAYER_CAPACITY + 1])
{
	int i;
	arrLayerTop[0] = 0.0f;
	for ( i = 0; i < pData->iLayerCount; ++i ) {
		arrLayerTop[i + 1] = arrLayerTop[i] + __xuiTimeLineLayerHeight(pData, i);
	}
}

static float __xuiTimeLineContentHeight(const xui_timeline_view_data_t* pData)
{
	return __xuiTimeLineLayerTop(pData, pData->iLayerCount);
}

static int __xuiTimeLineLayerAt(const xui_timeline_view_data_t* pData, float fContentY)
{
	float fY;
	float fH;
	int i;
	fY = 0.0f;
	for ( i = 0; i < pData->iLayerCount; i++ ) {
		fH = __xuiTimeLineLayerHeight(pData, i);
		if ( (fContentY >= fY) && (fContentY < fY + fH) ) return i;
		fY += fH;
	}
	return -1;
}

static int __xuiTimeLineFrameAt(const xui_timeline_view_data_t* pData, double fContentX, int bClamp)
{
	double fFrame = fContentX / pData->fFrameWidth;
	if ( fFrame >= 0.0 && fFrame < pData->iTotalFrames ) return (int)fFrame;
	if ( bClamp ) {
		if ( fFrame < 0.0 ) return 0;
		if ( fFrame >= pData->iTotalFrames ) return pData->iTotalFrames - 1;
	}
	return -1;
}

static void __xuiTimeLineVisibleFrames(const xui_timeline_view_data_t* pData,
	double fOffset, float fWidth, int* pFirst, int* pEnd)
{
	double fFirst = fOffset / pData->fFrameWidth;
	double fEnd = (fOffset + fWidth) / pData->fFrameWidth;
	*pFirst = fFirst >= pData->iTotalFrames ? pData->iTotalFrames : (int)fFirst;
	*pEnd = fEnd >= pData->iTotalFrames ? pData->iTotalFrames : (int)ceil(fEnd);
}

static int __xuiTimeLineGridStep(const xui_timeline_view_data_t* pData)
{
	/* At subpixel zoom, sample grid lines rather than visiting every frame. */
	double fStep = ceil(1.0 / pData->fFrameWidth);
	return fStep >= pData->iTotalFrames ? pData->iTotalFrames : (int)fStep;
}

static int64_t __xuiTimeLineAlignFrame(int iFirst, int64_t iStep)
{
	return ((iFirst + iStep - 1) / iStep) * iStep;
}

static float __xuiTimeLineFrameX(const xui_timeline_view_data_t* pData, int iFrame, double fOffset)
{
	return (float)((double)iFrame * pData->fFrameWidth - fOffset);
}

static xui_rect_t __xuiTimeLineCellRect(const xui_timeline_view_data_t* pData, xui_rect_t tViewport,
	int iLayer, int iFrame, double fOffsetX, float fOffsetY)
{
	return (xui_rect_t){
		tViewport.fX + __xuiTimeLineFrameX(pData, iFrame, fOffsetX),
		tViewport.fY + (__xuiTimeLineLayerTop(pData, iLayer) - fOffsetY),
		pData->fFrameWidth,
		__xuiTimeLineLayerHeight(pData, iLayer)
	};
}

static xui_rect_t __xuiTimeLineSpanRect(const xui_timeline_view_data_t* pData, const xui_timeline_span_t* pSpan,
	double fOffsetX, float fRowY, float fRowH)
{
	/* Narrow directly to the integer rectangle. A float origin and width
	 * can each lose pixels before they cancel at the visible right edge. */
	double fLeft = (double)pSpan->iStartFrame * pData->fFrameWidth - fOffsetX + 2.0;
	double fWidth = (double)(pSpan->iEndFrame - pSpan->iStartFrame + 1) * pData->fFrameWidth - 4.0;
	return xuiInternalSnapRect((xui_rect_t){
		(int)fLeft,
		fRowY + 4.0f,
		fWidth >= 1.0 ? (int)fWidth : 1,
		__xuiTimeLineMax(1.0f, fRowH - 8.0f)
	});
}

static int __xuiTimeLineContains(xui_rect_t tRect, float fX, float fY)
{
	return fX >= tRect.fX && fY >= tRect.fY &&
		fX < tRect.fX + tRect.fW && fY < tRect.fY + tRect.fH;
}

static int __xuiTimeLineFindFrame(const xui_timeline_view_data_t* pData, int iLayer, int iFrame)
{
	int i;
	for ( i = 0; i < pData->iFrameRecordCount; i++ ) {
		if ( (pData->arrFrames[i].iLayer == iLayer) && (pData->arrFrames[i].iFrame == iFrame) ) return i;
	}
	return -1;
}

static int __xuiTimeLineFindLayerId(const xui_timeline_view_data_t* pData, int iLayerId)
{
	int i;
	if ( pData == NULL || iLayerId <= 0 ) return -1;
	for ( i = 0; i < pData->iLayerCount; ++i ) {
		if ( pData->arrLayers[i].iId == iLayerId ) return i;
	}
	return -1;
}

static int __xuiTimeLineFindSpan(const xui_timeline_view_data_t* pData, int iSpanId)
{
	int i;
	for ( i = 0; i < pData->iSpanCount; i++ ) {
		if ( pData->arrSpans[i].iId == iSpanId ) return i;
	}
	return -1;
}

static bool __xuiTimeLineValueReady(const xui_timeline_value_t* pNode)
{
	if ( pNode == NULL ) return true;
	xrtownershipref tRef = xrtValueOwnership(pNode->pValue);
	size_t iCount = 0;
	return tRef.Ops->Count(tRef.Data, &iCount);
}

static bool __xuiTimeLineValuesReady(xui_timeline_value_t* const* arrValues, int iCount)
{
	for ( int i = 0; i < iCount; ++i )
		if ( !__xuiTimeLineValueReady(arrValues[i]) ) return false;
	return true;
}

static int __xuiTimeLineDestroyReady(xui_widget pWidget, const void* pTypeData)
{
	const xui_timeline_view_data_t* pData = pTypeData;
	(void)pWidget;
	const xui_timeline_values_t* pValues = pData != NULL ? pData->pValues : NULL;
	if ( pValues == NULL ) return XUI_OK;
	return __xuiTimeLineValuesReady(pValues->arrLayers, pData->iLayerCount) &&
	       __xuiTimeLineValuesReady(pValues->arrFrames, pData->iFrameRecordCount) &&
	       __xuiTimeLineValuesReady(pValues->arrSpans, pData->iSpanCount)
	       ? XUI_OK : XUI_ERROR_BUSY;
}

static void __xuiTimeLineRetireSlot(xui_timeline_value_t** ppSlot, xui_timeline_value_t** ppRetired)
{
	xui_timeline_value_t* pNode = *ppSlot;
	if ( pNode != NULL ) {
		*ppSlot = NULL;
		pNode->pNext = *ppRetired;
		*ppRetired = pNode;
	}
}

static void __xuiTimeLineRemoveValue(xui_timeline_value_t** arrValues, int iIndex, int iLast,
	xui_timeline_retirement_t* pRetirement)
{
	__xuiTimeLineRetireSlot(&arrValues[iIndex], &pRetirement->pRetired);
	arrValues[iIndex] = arrValues[iLast];
	arrValues[iLast] = NULL;
}

static void __xuiTimeLineDetachValues(xui_timeline_view_data_t* pData, xui_timeline_value_t** ppRetired)
{
	xui_timeline_values_t* pValues = pData->pValues;
	if ( pValues == NULL ) return;
	pData->pValues = NULL;
	for ( int i = 0; i < pData->iLayerCount; ++i ) __xuiTimeLineRetireSlot(&pValues->arrLayers[i], ppRetired);
	for ( int i = 0; i < pData->iFrameRecordCount; ++i ) __xuiTimeLineRetireSlot(&pValues->arrFrames[i], ppRetired);
	for ( int i = 0; i < pData->iSpanCount; ++i ) __xuiTimeLineRetireSlot(&pValues->arrSpans[i], ppRetired);
	xrtFree(pValues);
}

static void __xuiTimeLineDropValues(xui_context pContext, xui_timeline_value_t* pNode, int* pStatus,
	xerror** ppFirst)
{
	while ( pNode != NULL ) {
		xui_timeline_value_t* pNext = pNode->pNext;
		xrtValueRelease(pNode->pValue);
		xuiInternalContextCleanupOutcome(pContext, XUI_OK, pStatus, ppFirst);
		xrtFree(pNode);
		pNode = pNext;
	}
}

static int __xuiTimeLineDestroyPrepare(xui_widget pWidget, void* pTypeData, bool* pComplete)
{
	xui_timeline_view_data_t* pData = pTypeData;
	*pComplete = true;
	if ( pData == NULL || pData->pValues == NULL ) return XUI_OK;
	xrtownershipscope tMutation = {0};
	if ( !xrtOwnershipMutationBegin(&tMutation) ) {
		*pComplete = false;
		return XUI_ERROR_BUSY;
	}
	if ( __xuiTimeLineDestroyReady(pWidget, pData) != XUI_OK ) {
		if ( !xrtOwnershipScopeEnd(&tMutation) ) abort();
		*pComplete = false;
		return XUI_ERROR_BUSY;
	}
	xui_timeline_value_t* pRetired = NULL;
	__xuiTimeLineDetachValues(pData, &pRetired);
	if ( !xrtOwnershipScopeEnd(&tMutation) ) abort();
	int iStatus = XUI_OK;
	xerror* pFirst = xrtTakeError();
	__xuiTimeLineDropValues(pWidget->pContext, pRetired, &iStatus, &pFirst);
	xrtSetErrorTake(pFirst);
	return iStatus;
}

static bool __xuiTimeLineTraceValueSlots(xui_timeline_value_t* const* arrSlots, int iCapacity,
	xrtownershipvisitor onVisit, void* pUser)
{
	for ( int i = 0; i < iCapacity; ++i ) {
		const xui_timeline_value_t* pNode = arrSlots[i];
		if ( pNode != NULL && !onVisit(xrtValueOwnership(pNode->pValue), pUser) ) return false;
	}
	return true;
}

static bool __xuiTimeLineTraceValues(xui_widget pWidget, const void* pTypeData,
	xrtownershipvisitor onVisit, void* pUser)
{
	const xui_timeline_view_data_t* pData = pTypeData;
	(void)pWidget;
	const xui_timeline_values_t* pValues = pData != NULL ? pData->pValues : NULL;
	return pValues == NULL ||
	       (__xuiTimeLineTraceValueSlots(pValues->arrLayers, XUI_TIMELINE_LAYER_CAPACITY, onVisit, pUser) &&
	        __xuiTimeLineTraceValueSlots(pValues->arrFrames, XUI_TIMELINE_FRAME_CAPACITY, onVisit, pUser) &&
	        __xuiTimeLineTraceValueSlots(pValues->arrSpans, XUI_TIMELINE_SPAN_CAPACITY, onVisit, pUser));
}

static int __xuiTimeLineFinishRetirement(xui_timeline_retirement_t* pRetirement, int iStatus)
{
	xui_call_scope_t* pCall = &pRetirement->tCall;
	if ( pCall->pSelf == NULL ) return iStatus;
	xerror* pFirst = xrtTakeError();
	__xuiTimeLineDropValues(pCall->pContext, pRetirement->pRetired, &iStatus, &pFirst);
	return xuiInternalCallScopeEndRestored(pCall, iStatus, pFirst);
}

static int __xuiTimeLineBeginRetirement(xui_widget pWidget, const xui_timeline_view_data_t* pData,
	xui_timeline_retirement_t* pRetirement)
{
	if ( pData->pValues == NULL ) return XUI_OK;
	int iStatus = xuiCallScopeBegin(pWidget->pContext, &pRetirement->tCall);
	if ( iStatus != XUI_OK ) return iStatus;
	if ( !xrtOwnershipMutationBegin(&pRetirement->tMutation) )
		return __xuiTimeLineFinishRetirement(pRetirement, XUI_ERROR_BUSY);
	return XUI_OK;
}

static void __xuiTimeLineEndRetirementMutation(xui_timeline_retirement_t* pRetirement)
{
	if ( pRetirement->tCall.pSelf != NULL && !xrtOwnershipScopeEnd(&pRetirement->tMutation) ) abort();
}

static int __xuiTimeLineFindSelection(const xui_timeline_view_data_t* pData, int iLayer, int iFrame)
{
	int i;
	for ( i = 0; i < pData->iSelectionCount; i++ ) {
		if ( (pData->arrSelection[i].iLayer == iLayer) && (pData->arrSelection[i].iFrame == iFrame) ) return i;
	}
	return -1;
}

static int __xuiTimeLineInvalidate(xui_widget pWidget, xui_timeline_view_data_t* pData, uint32_t iFlags)
{
	if ( pData != NULL && pData->pViewport != NULL ) {
		(void)xuiWidgetInvalidate(pData->pViewport, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return xuiWidgetInvalidate(pWidget, iFlags);
}

static int __xuiTimeLineChanged(xui_widget pWidget, xui_timeline_view_data_t* pData, uint32_t iFlags)
{
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->iChangeCount++;
	return __xuiTimeLineInvalidate(pWidget, pData, iFlags);
}

static int __xuiTimeLineUpdateContentSize(xui_widget pWidget, xui_timeline_view_data_t* pData)
{
	float fWidth;
	float fHeight;
	double fWidthDouble;
	double fHeightDouble;
	int i;
	int iRet;
	if ( (pWidget == NULL) || (pData == NULL) || (pData->pFrame == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiTimeLineFrameExtentValid(pData->iTotalFrames, pData->fFrameWidth) ) return XUI_ERROR_INVALID_ARGUMENT;
	fWidthDouble = (double)pData->iTotalFrames * (double)pData->fFrameWidth;
	fHeightDouble = 0.0;
	for ( i = 0; i < pData->iLayerCount; ++i ) {
		float fLayerHeight = __xuiTimeLineLayerHeight(pData, i);
		if ( !__xuiTimeLineMetricValid(fLayerHeight) ) return XUI_ERROR_INVALID_ARGUMENT;
		fHeightDouble += (double)fLayerHeight;
		if ( fHeightDouble > (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	fWidth = (float)fWidthDouble;
	fHeight = (float)fHeightDouble;
	iRet = xuiScrollFrameSetContentSize(pData->pFrame, fWidth, fHeight);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetWheelStep(pData->pFrame, pData->fRowHeight * 3.0f);
	return iRet;
}

static int __xuiTimeLineApplyFrameStyle(xui_widget pWidget, xui_timeline_view_data_t* pData)
{
	xui_timeline_paint_t tPaint;
	int iRet;
	if ( (pWidget == NULL) || (pData == NULL) || (pData->pFrame == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiTimeLineResolvePaint(pWidget, pData, &tPaint);
	iRet = xuiScrollFrameSetScrollbarMode(pData->pFrame, pData->iScrollbarMode);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetMetrics(pData->pFrame, 8.0f, 18.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetColors(pData->pFrame,
		tPaint.tColors.iTrackColor, tPaint.tColors.iThumbColor,
		tPaint.tColors.iScrollbarHoverColor, tPaint.tColors.iScrollbarActiveColor,
		tPaint.tColors.iScrollbarFocusColor, tPaint.tColors.iScrollbarDisabledColor);
	return iRet;
}

static void __xuiTimeLineScrollOffset(xui_timeline_view_data_t* pData, float* pX, float* pY)
{
	float fX;
	float fY;
	fX = 0.0f;
	fY = 0.0f;
	if ( (pData != NULL) && (pData->pFrame != NULL) ) {
		(void)xuiScrollFrameGetOffset(pData->pFrame, &fX, &fY);
	}
	if ( pX != NULL ) *pX = fX;
	if ( pY != NULL ) *pY = fY;
}

static double __xuiTimeLineFrameOffset(xui_timeline_view_data_t* pData, float* pY)
{
	const xui_scroll_model_t* pModel = xuiScrollFrameGetModel(pData->pFrame);
	float fX = pModel != NULL ? pModel->fScrollX : 0.0f;
	if ( pY != NULL ) *pY = pModel != NULL ? pModel->fScrollY : 0.0f;
	if ( fX > 0.0f ) {
		float fMaxX;
		/* Keep the logical tail aligned at the scroll limit even when the
		 * float scroll model rounds its width and maximum offset. */
		if ( xuiScrollModelGetMaxOffset(pModel, &fMaxX, NULL) == XUI_OK && fX == fMaxX ) {
			double fLogicalMax = (double)pData->iTotalFrames * pData->fFrameWidth - pModel->tViewportRect.fW;
			return fLogicalMax > 0.0 ? fLogicalMax : 0.0;
		}
	}
	return fX;
}

static uint64_t __xuiTimeLineAccessibleTrackId(const xui_timeline_view_data_t* pData, int iLayer)
{
	return ((uint64_t)pData->iAccessibleTrackEpoch << 32) | ((uint32_t)pData->arrLayers[iLayer].iId + 1u);
}

static uint64_t __xuiTimeLineAccessibleCellId(const xui_timeline_view_data_t* pData)
{
	return pData->iAccessibleActiveTrack != 0 && pData->iCurrentFrame < pData->iTotalFrames ?
		XUI_TIMELINE_ACCESSIBLE_CELL_BIT | pData->iAccessibleCellSerial : 0;
}

static int __xuiTimeLineAccessibleGet(xui_widget pWidget, int iIndex, xui_accessible_node_t* pNode, void* pUser);

static void __xuiTimeLineAccessibleQueue(xui_widget pWidget, int iEvent)
{
	if ( pWidget->onAccessibleGet == __xuiTimeLineAccessibleGet )
		xuiInternalAccessibilityQueue(pWidget, iEvent);
}

static xui_accessible_range_t __xuiTimeLineAccessibleRange(int iFrame, int iFrameCount)
{
	/* The ruler and frame names display one-based frame numbers. */
	return (xui_accessible_range_t){.iSize = sizeof(xui_accessible_range_t),
		.fValue = (double)iFrame + 1, .fMin = 1, .fMax = iFrameCount, .fStep = 1};
}

static void __xuiTimeLineAccessibleRangeChanged(xui_widget pWidget, xui_timeline_view_data_t* pData,
	int iOldFrame, int iOldCount)
{
	if ( pWidget->onAccessibleGet != __xuiTimeLineAccessibleGet || pWidget->pAccessibleUser != pData ) return;
	int bValue = iOldFrame != pData->iCurrentFrame, bBounds = iOldCount != pData->iTotalFrames;
#ifdef _WIN32
	if ( bValue || bBounds ) {
		const xui_accessible_range_t tBefore = __xuiTimeLineAccessibleRange(iOldFrame, iOldCount);
		xuiInternalNativeAccessibilityTrackPublishedRange(pWidget, &tBefore, bValue, bBounds);
	}
#endif
	if ( bValue ) __xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	if ( bBounds ) __xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
}

static void __xuiTimeLineAccessibleRetire(xui_widget pWidget, uint64_t iFirst, uint64_t iLast)
{
#if defined(_WIN32)
	if ( pWidget->onAccessibleGet == __xuiTimeLineAccessibleGet )
		xuiInternalNativeAccessibilityRetireVirtualNodes(pWidget, iFirst, iLast);
#else
	(void)pWidget;
	(void)iFirst;
	(void)iLast;
#endif
}

/* Only the active cell is materialized. Returning to a previous coordinate
 * must not bring a retained UIA element for the old visit back to life. */
static void __xuiTimeLineAccessibleCursorChanged(xui_widget pWidget, xui_timeline_view_data_t* pData,
	int bTracksChanged)
{
	uint64_t iOldTrack = pData->iAccessibleActiveTrack;
	uint64_t iTrack = pData->iActiveLayer < 0 ? 0 : __xuiTimeLineAccessibleTrackId(pData, pData->iActiveLayer);
	if ( iTrack == iOldTrack && (iTrack == 0 || pData->iAccessibleFrame == pData->iCurrentFrame) ) {
		if ( bTracksChanged ) __xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
		return;
	}
	uint64_t iOldCell = XUI_TIMELINE_ACCESSIBLE_CELL_BIT | pData->iAccessibleCellSerial;
	pData->iAccessibleActiveTrack = iTrack;
	pData->iAccessibleFrame = pData->iCurrentFrame;
	pData->iAccessibleCellSerial++;
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	if ( iTrack != iOldTrack ) {
#if defined(_WIN32)
		if ( pWidget->onAccessibleGet == __xuiTimeLineAccessibleGet )
			xuiInternalNativeAccessibilityTrackVirtualSelection(pWidget, iOldTrack, iTrack, pData->iActiveLayer + 1);
#endif
		__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	}
	if ( xuiGetFocusWidget(pWidget->pContext) == pWidget )
		__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	if ( iOldTrack != 0 ) __xuiTimeLineAccessibleRetire(pWidget, iOldCell, iOldCell);
}

static int __xuiTimeLineSetActiveLayer(xui_widget pWidget, xui_timeline_view_data_t* pData, int iLayer)
{
	xui_context pContext;
	xui_timeline_layer_changing_proc onChanging;
	xui_timeline_layer_changed_proc onChanged;
	xui_timeline_layer_selected_proc onSelected;
	int iGeneration;
	int iLayerId;
	int iOld;
	int bAllowed;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->iLayerCount <= 0 ) iLayer = -1;
	else iLayer = __xuiTimeLineClampInt(iLayer, 0, pData->iLayerCount - 1);
	iOld = pData->iActiveLayer;
	if ( iOld == iLayer ) return XUI_OK;
	iLayerId = (iLayer >= 0) ? pData->arrLayers[iLayer].iId : -1;
	iGeneration = pData->iLayerChangeCount;
	onChanging = pData->onLayerChanging;
	if ( onChanging != NULL ) {
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onLayerChanging, xui_timeline_layer_changing_proc, pData->pLayerChangingUser, bAllowed, 0, pWidget, iLayer, XUI_TIMELINE_LAYER_CHANGE_SELECT);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( !bAllowed || pData->iLayerChangeCount != iGeneration ) return XUI_OK;
		if ( iLayerId > 0 ) {
			iLayer = __xuiTimeLineFindLayerId(pData, iLayerId);
			if ( iLayer < 0 ) return XUI_OK;
		}
		iOld = pData->iActiveLayer;
		if ( iOld == iLayer ) return XUI_OK;
	}
	if ( iOld >= 0 && iOld < pData->iLayerCount ) pData->arrLayers[iOld].bSelected = 0;
	pData->iActiveLayer = iLayer;
	if ( iLayer >= 0 && iLayer < pData->iLayerCount ) {
		pData->arrLayers[iLayer].bSelected = 1;
	}
	pData->iLayerChangeCount++;
	pData->iChangeCount++;
	iGeneration = pData->iLayerChangeCount;
	__xuiTimeLineAccessibleCursorChanged(pWidget, pData, 0);
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) || pData->iLayerChangeCount != iGeneration ) return XUI_OK;
	onChanged = pData->onLayerChanged;
	if ( onChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onLayerChanged, xui_timeline_layer_changed_proc, pData->pLayerChangedUser, pWidget, iLayer, XUI_TIMELINE_LAYER_CHANGE_SELECT);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( iLayerId > 0 ) {
			iLayer = __xuiTimeLineFindLayerId(pData, iLayerId);
			if ( iLayer < 0 || pData->iActiveLayer != iLayer ) return XUI_OK;
		}
	}
	onSelected = pData->onLayerSelected;
	if ( iLayer >= 0 && onSelected != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onLayerSelected, xui_timeline_layer_selected_proc, pData->pLayerSelectedUser, pWidget, iLayer);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiTimeLineSelectionNotify(xui_widget pWidget, xui_timeline_view_data_t* pData)
{
	xui_context pContext;
	xui_timeline_selection_proc onSelection;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	pData->iSelectionChangeCount++;
	pData->iChangeCount++;
	onSelection = pData->onSelection;
	if ( onSelection != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onSelection, xui_timeline_selection_proc, pData->pSelectionUser, pWidget);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiTimeLineSelectFrameRaw(xui_timeline_view_data_t* pData, int iLayer, int iFrame, int bSelected)
{
	int iIndex;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) || (iFrame < 0) || (iFrame >= pData->iTotalFrames) ) return 0;
	iIndex = __xuiTimeLineFindSelection(pData, iLayer, iFrame);
	if ( bSelected ) {
		if ( iIndex >= 0 ) return 0;
		if ( pData->iSelectionCount >= XUI_TIMELINE_SELECTION_CAPACITY ) return 0;
		pData->arrSelection[pData->iSelectionCount].iLayer = iLayer;
		pData->arrSelection[pData->iSelectionCount].iFrame = iFrame;
		pData->iSelectionCount++;
		return 1;
	}
	if ( iIndex < 0 ) return 0;
	pData->arrSelection[iIndex] = pData->arrSelection[pData->iSelectionCount - 1];
	pData->iSelectionCount--;
	return 1;
}

typedef enum xui_timeline_range_op_t {
	XUI_TIMELINE_RANGE_REMOVE,
	XUI_TIMELINE_RANGE_ADD,
	XUI_TIMELINE_RANGE_REPLACE
} xui_timeline_range_op_t;

static int __xuiTimeLineApplyRangeRaw(xui_timeline_view_data_t* pData,
	int iLayer0, int iFrame0, int iLayer1, int iFrame1, xui_timeline_range_op_t iOperation)
{
	int iLayerMin;
	int iLayerMax;
	int iFrameMin;
	int iFrameMax;
	int iLayer;
	int iFrame;
	int i;
	int iExisting;
	int bChanged;
	uint64_t iCellCount;
	if ( pData == NULL || pData->iLayerCount <= 0 || pData->iTotalFrames <= 0 ) return 0;
	iLayerMin = (iLayer0 < iLayer1) ? iLayer0 : iLayer1;
	iLayerMax = (iLayer0 > iLayer1) ? iLayer0 : iLayer1;
	iFrameMin = (iFrame0 < iFrame1) ? iFrame0 : iFrame1;
	iFrameMax = (iFrame0 > iFrame1) ? iFrame0 : iFrame1;
	iLayerMin = __xuiTimeLineClampInt(iLayerMin, 0, pData->iLayerCount - 1);
	iLayerMax = __xuiTimeLineClampInt(iLayerMax, 0, pData->iLayerCount - 1);
	iFrameMin = __xuiTimeLineClampInt(iFrameMin, 0, pData->iTotalFrames - 1);
	iFrameMax = __xuiTimeLineClampInt(iFrameMax, 0, pData->iTotalFrames - 1);
	if ( iOperation == XUI_TIMELINE_RANGE_REMOVE ) {
		bChanged = 0;
		for ( i = pData->iSelectionCount - 1; i >= 0; --i ) {
			const xui_timeline_selection_t* pSelection = &pData->arrSelection[i];
			if ( pSelection->iLayer >= iLayerMin && pSelection->iLayer <= iLayerMax &&
			     pSelection->iFrame >= iFrameMin && pSelection->iFrame <= iFrameMax ) {
				pData->arrSelection[i] = pData->arrSelection[--pData->iSelectionCount];
				bChanged = 1;
			}
		}
		return bChanged;
	}
	iCellCount = (uint64_t)(iLayerMax - iLayerMin + 1) *
		(uint64_t)(iFrameMax - iFrameMin + 1);
	iExisting = 0;
	for ( i = 0; i < pData->iSelectionCount; ++i ) {
		const xui_timeline_selection_t* pSelection = &pData->arrSelection[i];
		if ( pSelection->iLayer >= iLayerMin && pSelection->iLayer <= iLayerMax &&
		     pSelection->iFrame >= iFrameMin && pSelection->iFrame <= iFrameMax ) iExisting++;
	}
	if ( iOperation == XUI_TIMELINE_RANGE_REPLACE ) {
		if ( iCellCount > XUI_TIMELINE_SELECTION_CAPACITY ) return -1;
		if ( iCellCount == (uint64_t)iExisting && iExisting == pData->iSelectionCount ) return 0;
		pData->iSelectionCount = 0;
		for ( iLayer = iLayerMin; iLayer <= iLayerMax; iLayer++ ) {
			for ( iFrame = iFrameMin; iFrame <= iFrameMax; iFrame++ ) {
				pData->arrSelection[pData->iSelectionCount++] = (xui_timeline_selection_t){iLayer, iFrame};
			}
		}
		return 1;
	}
	if ( iCellCount - (uint64_t)iExisting >
	     (uint64_t)(XUI_TIMELINE_SELECTION_CAPACITY - pData->iSelectionCount) ) return -1;
	bChanged = 0;
	for ( iLayer = iLayerMin; iLayer <= iLayerMax; iLayer++ ) {
		for ( iFrame = iFrameMin; iFrame <= iFrameMax; iFrame++ ) {
			bChanged |= __xuiTimeLineSelectFrameRaw(pData, iLayer, iFrame, 1);
		}
	}
	return bChanged;
}

static int __xuiTimeLineSelectRangeRaw(xui_timeline_view_data_t* pData, int iLayer0, int iFrame0, int iLayer1, int iFrame1, int bSelected)
{
	return __xuiTimeLineApplyRangeRaw(pData, iLayer0, iFrame0, iLayer1, iFrame1,
		bSelected ? XUI_TIMELINE_RANGE_ADD : XUI_TIMELINE_RANGE_REMOVE);
}

static int __xuiTimeLineSelectionRangeFits(const xui_timeline_view_data_t* pData,
	const xui_timeline_selection_t* pSelection, int iSelectionCount,
	int iLayer0, int iFrame0, int iLayer1, int iFrame1, int bSelected)
{
	int iLayerMin;
	int iLayerMax;
	int iFrameMin;
	int iFrameMax;
	int iExisting;
	int i;
	uint64_t iCellCount;
	if ( !bSelected ) return 1;
	if ( pData == NULL || pData->iLayerCount <= 0 || pData->iTotalFrames <= 0 ||
	     iSelectionCount < 0 || iSelectionCount > XUI_TIMELINE_SELECTION_CAPACITY ) return 0;
	iLayerMin = __xuiTimeLineClampInt((iLayer0 < iLayer1) ? iLayer0 : iLayer1, 0, pData->iLayerCount - 1);
	iLayerMax = __xuiTimeLineClampInt((iLayer0 > iLayer1) ? iLayer0 : iLayer1, 0, pData->iLayerCount - 1);
	iFrameMin = __xuiTimeLineClampInt((iFrame0 < iFrame1) ? iFrame0 : iFrame1, 0, pData->iTotalFrames - 1);
	iFrameMax = __xuiTimeLineClampInt((iFrame0 > iFrame1) ? iFrame0 : iFrame1, 0, pData->iTotalFrames - 1);
	iCellCount = (uint64_t)(iLayerMax - iLayerMin + 1) *
		(uint64_t)(iFrameMax - iFrameMin + 1);
	iExisting = 0;
	for ( i = 0; i < iSelectionCount; ++i ) {
		if ( pSelection[i].iLayer >= iLayerMin && pSelection[i].iLayer <= iLayerMax &&
		     pSelection[i].iFrame >= iFrameMin && pSelection[i].iFrame <= iFrameMax ) iExisting++;
	}
	return iCellCount - (uint64_t)iExisting <=
		(uint64_t)(XUI_TIMELINE_SELECTION_CAPACITY - iSelectionCount);
}

static int __xuiTimeLineClearSelectionRaw(xui_timeline_view_data_t* pData)
{
	if ( (pData == NULL) || (pData->iSelectionCount <= 0) ) return 0;
	pData->iSelectionCount = 0;
	return 1;
}

static int __xuiTimeLineFindSelectionArray(const xui_timeline_selection_t* pSelection, int iCount, int iLayer, int iFrame)
{
	int i;
	if ( pSelection == NULL ) return -1;
	for ( i = 0; i < iCount; i++ ) {
		if ( (pSelection[i].iLayer == iLayer) && (pSelection[i].iFrame == iFrame) ) return i;
	}
	return -1;
}

static void __xuiTimeLineStoreSelection(const xui_timeline_view_data_t* pData, xui_timeline_selection_t* pSelection, int* pCount)
{
	int i;
	int iCount;
	if ( pCount != NULL ) *pCount = 0;
	if ( (pData == NULL) || (pSelection == NULL) || (pCount == NULL) ) return;
	iCount = pData->iSelectionCount;
	if ( iCount > XUI_TIMELINE_SELECTION_CAPACITY ) iCount = XUI_TIMELINE_SELECTION_CAPACITY;
	for ( i = 0; i < iCount; i++ ) pSelection[i] = pData->arrSelection[i];
	*pCount = iCount;
}

static int __xuiTimeLineSelectionMatchesArray(const xui_timeline_view_data_t* pData, const xui_timeline_selection_t* pSelection, int iCount)
{
	int i;
	if ( pData == NULL ) return (iCount == 0);
	if ( iCount < 0 ) iCount = 0;
	if ( iCount > XUI_TIMELINE_SELECTION_CAPACITY ) iCount = XUI_TIMELINE_SELECTION_CAPACITY;
	if ( pData->iSelectionCount != iCount ) return 0;
	for ( i = 0; i < pData->iSelectionCount; i++ ) {
		if ( __xuiTimeLineFindSelectionArray(pSelection, iCount, pData->arrSelection[i].iLayer, pData->arrSelection[i].iFrame) < 0 ) return 0;
	}
	return 1;
}

static int __xuiTimeLineRestoreSelectionRaw(xui_timeline_view_data_t* pData, const xui_timeline_selection_t* pSelection, int iCount)
{
	int i;
	int bChanged;
	if ( pData == NULL ) return 0;
	if ( (pSelection == NULL) || (iCount < 0) ) iCount = 0;
	if ( iCount > XUI_TIMELINE_SELECTION_CAPACITY ) iCount = XUI_TIMELINE_SELECTION_CAPACITY;
	bChanged = !__xuiTimeLineSelectionMatchesArray(pData, pSelection, iCount);
	pData->iSelectionCount = 0;
	for ( i = 0; i < iCount; i++ ) {
		(void)__xuiTimeLineSelectFrameRaw(pData, pSelection[i].iLayer, pSelection[i].iFrame, 1);
	}
	return bChanged;
}

static void __xuiTimeLineResetDragSelection(xui_timeline_view_data_t* pData)
{
	if ( pData == NULL ) return;
	pData->bDraggingSelection = 0;
	pData->bDragMoved = 0;
	pData->bDragSelectingState = 0;
	pData->iDragLayer = -1;
	pData->iDragFrame = -1;
	pData->iDragModifiers = 0;
	pData->iDragBaseSelectionCount = 0;
}

static int __xuiTimeLineApplyDragSelection(xui_widget pWidget, xui_timeline_view_data_t* pData,
	int iLayer, int iFrame)
{
	int bChanged;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (pData->iAnchorLayer < 0) || (pData->iAnchorFrame < 0) ) return XUI_OK;
	if ( (pData->iDragModifiers & (XUI_MOD_SHIFT | XUI_MOD_CTRL)) == XUI_MOD_CTRL ) {
		if ( !__xuiTimeLineSelectionRangeFits(pData, pData->arrDragBaseSelection,
		     pData->iDragBaseSelectionCount, pData->iAnchorLayer, pData->iAnchorFrame,
		     iLayer, iFrame, pData->bDragSelectingState) ) return XUI_ERROR_OUT_OF_MEMORY;
		bChanged = __xuiTimeLineRestoreSelectionRaw(pData, pData->arrDragBaseSelection, pData->iDragBaseSelectionCount);
		bChanged |= __xuiTimeLineSelectRangeRaw(pData, pData->iAnchorLayer, pData->iAnchorFrame,
			iLayer, iFrame, pData->bDragSelectingState);
	} else {
		bChanged = __xuiTimeLineApplyRangeRaw(pData, pData->iAnchorLayer, pData->iAnchorFrame,
			iLayer, iFrame, XUI_TIMELINE_RANGE_REPLACE);
	}
	if ( bChanged < 0 ) return XUI_ERROR_OUT_OF_MEMORY;
	pData->iDragLayer = iLayer;
	pData->iDragFrame = iFrame;
	if ( bChanged ) return __xuiTimeLineSelectionNotify(pWidget, pData);
	return XUI_OK;
}

static int __xuiTimeLineSelectionRangeForLayer(const xui_timeline_view_data_t* pData, int iLayer, int* pStartFrame, int* pEndFrame)
{
	int i;
	int iStart;
	int iEnd;
	int bFound;

	if ( pStartFrame != NULL ) *pStartFrame = -1;
	if ( pEndFrame != NULL ) *pEndFrame = -1;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ) return 0;
	iStart = 0;
	iEnd = 0;
	bFound = 0;
	for ( i = 0; i < pData->iSelectionCount; i++ ) {
		if ( pData->arrSelection[i].iLayer != iLayer ) continue;
		if ( !bFound ) {
			iStart = pData->arrSelection[i].iFrame;
			iEnd = pData->arrSelection[i].iFrame;
			bFound = 1;
		} else {
			if ( pData->arrSelection[i].iFrame < iStart ) iStart = pData->arrSelection[i].iFrame;
			if ( pData->arrSelection[i].iFrame > iEnd ) iEnd = pData->arrSelection[i].iFrame;
		}
	}
	if ( !bFound ) return 0;
	if ( pStartFrame != NULL ) *pStartFrame = iStart;
	if ( pEndFrame != NULL ) *pEndFrame = iEnd;
	return 1;
}

enum xui_timeline_frame_origin { XUI_TIMELINE_FRAME_PROGRAM, XUI_TIMELINE_FRAME_INPUT, XUI_TIMELINE_FRAME_ACCESSIBLE };

static int __xuiTimeLineSetCurrentFrameInternal(xui_widget pWidget, xui_timeline_view_data_t* pData,
	int iFrame, enum xui_timeline_frame_origin iOrigin)
{
	xui_context pContext;
	xui_timeline_current_frame_changing_proc onChanging;
	xui_timeline_current_frame_changed_proc onChanged;
	int iGeneration;
	int iOld;
	if ( (pWidget == NULL) || (pData == NULL) || (pData->iTotalFrames <= 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	iFrame = __xuiTimeLineClampInt(iFrame, 0, pData->iTotalFrames - 1);
	iOld = pData->iCurrentFrame;
	if ( iOld == iFrame ) return XUI_OK;
	onChanging = pData->onCurrentChanging;
	iGeneration = pData->iCurrentFrameChangeCount;
	if ( onChanging != NULL ) {
		uint32_t iInteractionGeneration = pData->iInteractionGeneration;
		uint64_t iProviderGeneration = pWidget->iAccessibleProviderGeneration;
		int bAllowed;
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onCurrentChanging, xui_timeline_current_frame_changing_proc, pData->pCurrentChangingUser, bAllowed, 0, pWidget, iOld, iFrame);
		if ( iOrigin != XUI_TIMELINE_FRAME_PROGRAM ? !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iInteractionGeneration) :
		     !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( iOrigin == XUI_TIMELINE_FRAME_ACCESSIBLE &&
		     (pWidget->iAccessibleProviderGeneration != iProviderGeneration ||
		      !xuiInternalAccessibilityCanAct(pWidget)) ) return XUI_ERROR_NOT_FOUND;
		if ( !bAllowed || pData->iCurrentFrameChangeCount != iGeneration ||
		     pData->iCurrentFrame != iOld || iFrame >= pData->iTotalFrames ) return XUI_OK;
	}
	pData->iCurrentFrame = iFrame;
	pData->iCurrentFrameChangeCount++;
	pData->iChangeCount++;
	iGeneration = pData->iCurrentFrameChangeCount;
	__xuiTimeLineAccessibleRangeChanged(pWidget, pData, iOld, pData->iTotalFrames);
	__xuiTimeLineAccessibleCursorChanged(pWidget, pData, 0);
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) || pData->iCurrentFrameChangeCount != iGeneration ) return XUI_OK;
	onChanged = pData->onCurrentChanged;
	if ( onChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onCurrentChanged, xui_timeline_current_frame_changed_proc, pData->pCurrentChangedUser, pWidget, iOld, iFrame);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiTimeLineDrawFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( __xuiTimeLineAlpha(iColor) == 0 ) return XUI_OK;
	if ( (pProxy == NULL) || (pProxy->drawRectFill == NULL) ) return XUI_OK;
	return pProxy->drawRectFill(pProxy, pDraw, xuiInternalSnapRect(tRect), iColor);
}

static int __xuiTimeLineDrawStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (fWidth <= 0.0f) || (__xuiTimeLineAlpha(iColor) == 0) ) return XUI_OK;
	if ( (pProxy == NULL) || (pProxy->drawRectStroke == NULL) ) return XUI_OK;
	return pProxy->drawRectStroke(pProxy, pDraw, xuiInternalSnapRect(tRect), fWidth, iColor);
}

static int __xuiTimeLineDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( __xuiTimeLineAlpha(iColor) == 0 ) return XUI_OK;
	if ( (pProxy != NULL) && (pProxy->drawRectFill != NULL) ) {
		return pProxy->drawRectFill(pProxy, pDraw, xuiInternalSnapRect(tRect), iColor);
	}
	return __xuiTimeLineDrawFill(pProxy, pDraw, tRect, iColor);
}

static int __xuiTimeLineDrawRectStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (fWidth <= 0.0f) || (__xuiTimeLineAlpha(iColor) == 0) ) return XUI_OK;
	if ( (pProxy != NULL) && (pProxy->drawRectStroke != NULL) ) {
		return pProxy->drawRectStroke(pProxy, pDraw, xuiInternalSnapRect(tRect), fWidth, iColor);
	}
	return __xuiTimeLineDrawStroke(pProxy, pDraw, tRect, fWidth, iColor);
}

static int __xuiTimeLineDrawLine(xui_proxy pProxy, xui_draw_context pDraw, float x0, float y0, float x1, float y1, float fWidth, uint32_t iColor)
{
	if ( (pProxy == NULL) || (pProxy->drawLine == NULL) || (__xuiTimeLineAlpha(iColor) == 0) ) return XUI_OK;
	return pProxy->drawLine(pProxy, pDraw, x0, y0, x1, y1, fWidth, iColor);
}

static int __xuiTimeLineDrawText(xui_proxy pProxy, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	if ( (pProxy == NULL) || (pProxy->drawText == NULL) || (pFont == NULL) || (sText == NULL) || (sText[0] == '\0') || (__xuiTimeLineAlpha(iColor) == 0) ||
	     (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) return XUI_OK;
	return pProxy->drawText(pProxy, pDraw, pTextItem, xuiInternalSnapRect(tRect), iColor, iFlags);
}

static xui_rect_t __xuiTimeLineLayerIconRect(const xui_timeline_view_data_t* pData, int iIcon, float fRowY, float fRowH)
{
	float fRight;
	float fSize;
	int iSlot;
	fSize = 14.0f;
	fRight = pData->fLayerHeaderWidth - 8.0f;
	iSlot = (iIcon == XUI_TIMELINE_HIT_LAYER_LOCK && pData->bShowVisibilityFeature) ? 1 : 0;
	fRight -= (float)iSlot * 20.0f;
	return xuiInternalSnapRect((xui_rect_t){fRight - fSize, fRowY + (fRowH - fSize) * 0.5f, fSize, fSize});
}

static float __xuiTimeLineLayerTextRight(const xui_timeline_view_data_t* pData)
{
	int iIconCount;
	if ( pData == NULL ) return 0.0f;
	iIconCount = (pData->bShowVisibilityFeature ? 1 : 0) + (pData->bShowLockFeature ? 1 : 0);
	return __xuiTimeLineMax(10.0f, pData->fLayerHeaderWidth - 8.0f - (float)iIconCount * 20.0f);
}

static int __xuiTimeLineDrawEyeIcon(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor, int bVisible)
{
	int iRet;
	if ( !bVisible ) {
		iRet = __xuiTimeLineDrawStroke(pProxy, pDraw, tRect, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		return __xuiTimeLineDrawLine(pProxy, pDraw, tRect.fX + 2.0f, tRect.fY + tRect.fH - 2.0f, tRect.fX + tRect.fW - 2.0f, tRect.fY + 2.0f, 1.2f, iColor);
	}
	iRet = __xuiTimeLineDrawRectStroke(pProxy, pDraw, (xui_rect_t){tRect.fX + 1.0f, tRect.fY + 3.0f, tRect.fW - 2.0f, tRect.fH - 6.0f}, 1.0f, iColor);
	if ( iRet != XUI_OK ) return iRet;
	if ( (pProxy != NULL) && (pProxy->drawCircleFill != NULL) ) {
		return pProxy->drawCircleFill(pProxy, pDraw, tRect.fX + tRect.fW * 0.5f, tRect.fY + tRect.fH * 0.5f, 2.2f, iColor);
	}
	return XUI_OK;
}

static int __xuiTimeLineDrawLockIcon(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor, int bLocked)
{
	int iRet;
	if ( bLocked ) {
		iRet = __xuiTimeLineDrawRectStroke(pProxy, pDraw, (xui_rect_t){tRect.fX + 3.0f, tRect.fY + 1.0f, tRect.fW - 6.0f, 8.0f}, 1.2f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		return __xuiTimeLineDrawRectFill(pProxy, pDraw, (xui_rect_t){tRect.fX + 2.0f, tRect.fY + 6.0f, tRect.fW - 4.0f, 7.0f}, iColor);
	}
	iRet = __xuiTimeLineDrawRectStroke(pProxy, pDraw, (xui_rect_t){tRect.fX + 5.0f, tRect.fY + 1.0f, tRect.fW - 6.0f, 7.0f}, 1.2f, iColor);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiTimeLineDrawRectStroke(pProxy, pDraw, (xui_rect_t){tRect.fX + 2.0f, tRect.fY + 6.0f, tRect.fW - 4.0f, 7.0f}, 1.0f, iColor);
}

static int __xuiTimeLineLayerState(const xui_timeline_view_data_t* pData, int iLayer)
{
	int iState;
	iState = 0;
	if ( pData->iHoverLayer == iLayer ) iState |= XUI_TIMELINE_STATE_HOVER;
	if ( pData->iActiveLayer == iLayer || pData->arrLayers[iLayer].bSelected ) iState |= XUI_TIMELINE_STATE_SELECTED;
	if ( pData->arrLayers[iLayer].bLocked ) iState |= XUI_TIMELINE_STATE_LOCKED;
	if ( !pData->arrLayers[iLayer].bVisible ) iState |= XUI_TIMELINE_STATE_HIDDEN;
	return iState;
}

static int __xuiTimeLineFrameState(const xui_timeline_view_data_t* pData, int iLayer, int iFrame, int iType, int iSpanId)
{
	int iState;
	iState = 0;
	if ( (pData->iHoverLayer == iLayer) && (pData->iHoverFrame == iFrame) ) iState |= XUI_TIMELINE_STATE_HOVER;
	if ( __xuiTimeLineFindSelection(pData, iLayer, iFrame) >= 0 ) iState |= XUI_TIMELINE_STATE_SELECTED;
	if ( pData->iCurrentFrame == iFrame ) iState |= XUI_TIMELINE_STATE_CURRENT;
	if ( iType == XUI_TIMELINE_FRAME_KEY ) iState |= XUI_TIMELINE_STATE_KEY;
	if ( iType == XUI_TIMELINE_FRAME_BLANK_KEY ) iState |= XUI_TIMELINE_STATE_BLANK_KEY;
	if ( iSpanId >= 0 ) iState |= XUI_TIMELINE_STATE_SPAN;
	if ( (iLayer >= 0) && (iLayer < pData->iLayerCount) ) {
		if ( pData->arrLayers[iLayer].bLocked ) iState |= XUI_TIMELINE_STATE_LOCKED;
		if ( !pData->arrLayers[iLayer].bVisible ) iState |= XUI_TIMELINE_STATE_HIDDEN;
	}
	return iState;
}

static int __xuiTimeLineRenderLayers(xui_widget pWidget, xui_draw_context pDraw, xui_timeline_view_data_t* pData, xui_proxy pProxy, const xui_timeline_paint_t* pPaint)
{
	xui_context pContext;
	xui_rect_t tLayerRect;
	xui_rect_t tRow;
	xui_rect_t tText;
	xui_rect_t tIcon;
	float fOffsetY;
	float fY;
	float fH;
	float arrLayerTop[XUI_TIMELINE_LAYER_CAPACITY + 1];
	uint32_t iFill;
	int i;
	int iRet;
	int iState;
	int iGeneration;
	int bHandled;

	pContext = xuiWidgetGetContext(pWidget);
	tLayerRect = __xuiTimeLineLayerRect(pWidget, pData);
	__xuiTimeLineScrollOffset(pData, NULL, &fOffsetY);
	__xuiTimeLineBuildLayerTops(pData, arrLayerTop);
	iRet = __xuiTimeLineDrawFill(pProxy, pDraw, tLayerRect, pPaint->tColors.iLayerColor);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < pData->iLayerCount; i++ ) {
		fH = __xuiTimeLineLayerHeight(pData, i);
		fY = tLayerRect.fY + arrLayerTop[i] - fOffsetY;
		if ( fY + fH <= tLayerRect.fY || fY >= tLayerRect.fY + tLayerRect.fH ) continue;
		tRow = xuiInternalSnapRect((xui_rect_t){tLayerRect.fX, fY, tLayerRect.fW, fH});
		iState = __xuiTimeLineLayerState(pData, i);
		iFill = ((i & 1) != 0) ? pPaint->tColors.iLayerAltColor : pPaint->tColors.iLayerColor;
		if ( (iState & XUI_TIMELINE_STATE_SELECTED) != 0 ) iFill = pPaint->tColors.iSelectedColor;
		else if ( (iState & XUI_TIMELINE_STATE_HOVER) != 0 ) iFill = pPaint->tColors.iHoverColor;
		if ( pData->onLayerRender != NULL ) {
			xui_timeline_layer_renderer_proc onRender = pData->onLayerRender;
			void* pUser = pData->pLayerRenderUser;
			xui_callback_snapshot_t tSnapshot = {0};
			iGeneration = pData->iChangeCount;
			iRet = xuiInternalCallbackSnapshotBeginReturned(pWidget, &pData->onLayerRender, &pUser, &tSnapshot);
			if ( iRet != XUI_OK ) return iRet;
			bHandled = 0;
			if ( pData->iChangeCount == iGeneration ) {
				const xui_timeline_layer_t tLayer = pData->arrLayers[i];
				bHandled = onRender(pWidget, i, &tLayer, pDraw, tRow, iState, pUser);
			}
			iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, XUI_OK);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiTimeLineAlive(pContext, pWidget, pData) || pData->iChangeCount != iGeneration ) return XUI_TIMELINE_RENDER_ABORTED;
			if ( bHandled ) continue;
		}
		iRet = __xuiTimeLineDrawFill(pProxy, pDraw, tRow, iFill);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiTimeLineDrawFill(pProxy, pDraw, (xui_rect_t){tRow.fX, tRow.fY, 3.0f, tRow.fH}, pData->arrLayerCustomColor[i] ? pData->arrLayers[i].iColor : pPaint->iLayerAccentColor);
		if ( iRet != XUI_OK ) return iRet;
		tText = xuiInternalSnapRect((xui_rect_t){tRow.fX + 10.0f, tRow.fY, __xuiTimeLineMax(0.0f, __xuiTimeLineLayerTextRight(pData) - 10.0f), tRow.fH});
		iRet = __xuiTimeLineDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pPaint->pFont, .sText=pData->arrLayers[i].sName, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, !xuiWidgetGetEffectiveEnabled(pWidget) ? pPaint->tColors.iDisabledColor : (((iState & XUI_TIMELINE_STATE_HIDDEN) != 0) ? pPaint->tColors.iMutedTextColor : pPaint->tColors.iTextColor), XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) return iRet;
		if ( pData->bShowLockFeature ) {
			tIcon = __xuiTimeLineLayerIconRect(pData, XUI_TIMELINE_HIT_LAYER_LOCK, tRow.fY, tRow.fH);
			iRet = __xuiTimeLineDrawLockIcon(pProxy, pDraw, tIcon, pData->arrLayers[i].bLocked ? pPaint->tColors.iLockedIconColor : pPaint->tColors.iIconColor, pData->arrLayers[i].bLocked);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( pData->bShowVisibilityFeature ) {
			tIcon = __xuiTimeLineLayerIconRect(pData, XUI_TIMELINE_HIT_LAYER_VISIBLE, tRow.fY, tRow.fH);
			iRet = __xuiTimeLineDrawEyeIcon(pProxy, pDraw, tIcon, pData->arrLayers[i].bVisible ? pPaint->tColors.iIconColor : pPaint->tColors.iHiddenIconColor, pData->arrLayers[i].bVisible);
			if ( iRet != XUI_OK ) return iRet;
		}
		iRet = __xuiTimeLineDrawLine(pProxy, pDraw, tRow.fX, tRow.fY + tRow.fH - 0.5f, tRow.fX + tRow.fW, tRow.fY + tRow.fH - 0.5f, 1.0f, pPaint->tColors.iGridColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	iRet = __xuiTimeLineDrawLine(pProxy, pDraw, tLayerRect.fX + tLayerRect.fW - 0.5f, tLayerRect.fY, tLayerRect.fX + tLayerRect.fW - 0.5f, tLayerRect.fY + tLayerRect.fH, 1.0f, pPaint->tColors.iBorderColor);
	return iRet;
}

static float __xuiTimeLineMeasureRulerLabel(xui_timeline_view_data_t* pData, xui_proxy pProxy,
	const xui_text_item_t* pItem, int iLabel, int64_t iLabelStep)
{
	xui_timeline_ruler_width_t* pWidth = &pData->arrRulerWidths[((iLabel - 1) / iLabelStep) % XUI_TIMELINE_RULER_WIDTH_CACHE];
	xui_vec2_t tSize;
	if ( pWidth->iLabel == iLabel ) return pWidth->fWidth;
	if ( pItem->pFont != NULL && pProxy->textMeasure != NULL &&
	     pProxy->textMeasure(pProxy, pItem, &tSize) == XUI_OK && isfinite(tSize.fX) && tSize.fX >= 0.0f ) {
		pWidth->iLabel = iLabel;
		pWidth->fWidth = tSize.fX;
		return tSize.fX;
	}
	return 0.0f;
}

static int __xuiTimeLineRenderRuler(xui_widget pWidget, xui_draw_context pDraw, xui_timeline_view_data_t* pData, xui_proxy pProxy, const xui_timeline_paint_t* pPaint)
{
	xui_context pContext;
	xui_rect_t tRuler;
	xui_rect_t tTick;
	double fOffsetX;
	float fX;
	float fLabelWidth;
	int iFrame0;
	int iFrame1;
	int iGridStep;
	int64_t iFrame;
	int64_t iLabelStep;
	int iRet;
	int iGeneration;
	int bHandled;
	char sText[32];
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->pRulerWidthFont != pPaint->pFont || pData->iRulerWidthDpiGeneration != pContext->iDpiGeneration ) {
		memset(pData->arrRulerWidths, 0, sizeof(pData->arrRulerWidths));
		pData->pRulerWidthFont = pPaint->pFont;
		pData->iRulerWidthDpiGeneration = pContext->iDpiGeneration;
	}
	tRuler = __xuiTimeLineRulerRect(pWidget, pData);
	fOffsetX = __xuiTimeLineFrameOffset(pData, NULL);
	iRet = __xuiTimeLineDrawFill(pProxy, pDraw, tRuler, pPaint->tColors.iRulerColor);
	if ( iRet != XUI_OK ) return iRet;
	__xuiTimeLineVisibleFrames(pData, fOffsetX, tRuler.fW, &iFrame0, &iFrame1);
	iGridStep = __xuiTimeLineGridStep(pData);
	iLabelStep = (pData->fFrameWidth < 1.0f) ? (int64_t)iGridStep * 80 :
		(pData->fFrameWidth < 8.0f) ? 10 : (pData->fFrameWidth < 14.0f) ? 5 : 1;
	fLabelWidth = (pData->fFrameWidth < 1.0f) ?
		(float)((double)iLabelStep * pData->fFrameWidth) : pData->fFrameWidth;
	for ( iFrame = __xuiTimeLineAlignFrame(iFrame0, iGridStep); iFrame < iFrame1; iFrame += iGridStep ) {
		int bStrong = (iFrame / iGridStep % 5) == 0;
		fX = tRuler.fX + __xuiTimeLineFrameX(pData, (int)iFrame, fOffsetX);
		if ( (iFrame % iLabelStep) == 0 ) {
			tTick = xuiInternalSnapRect((xui_rect_t){fX, tRuler.fY + 1.0f, fLabelWidth, tRuler.fH - 2.0f});
			if ( pData->onRulerRender != NULL ) {
				xui_timeline_ruler_renderer_proc onRender = pData->onRulerRender;
				void* pUser = pData->pRulerRenderUser;
				xui_callback_snapshot_t tSnapshot = {0};
				iGeneration = pData->iChangeCount;
				iRet = xuiInternalCallbackSnapshotBeginReturned(pWidget, &pData->onRulerRender, &pUser, &tSnapshot);
				if ( iRet != XUI_OK ) return iRet;
				bHandled = 0;
				if ( pData->iChangeCount == iGeneration )
					bHandled = onRender(pWidget, (int)iFrame, pDraw, tTick,
						(iFrame == pData->iCurrentFrame) ? XUI_TIMELINE_STATE_CURRENT : 0, pUser);
				iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, XUI_OK);
				if ( iRet != XUI_OK ) return iRet;
				if ( !__xuiTimeLineAlive(pContext, pWidget, pData) || pData->iChangeCount != iGeneration ) return XUI_TIMELINE_RENDER_ABORTED;
				if ( bHandled ) continue;
			}
			snprintf(sText, sizeof(sText), "%d", (int)iFrame + 1);
			xui_text_item_t tItem = {.iSize = sizeof(tItem), .pFont = pPaint->pFont, .sText = sText,
				.iTextSize = -1, .iFlags = XUI_TEXT_SHAPE_DEFAULT};
			float fRoom = __xuiTimeLineMin((float)((double)iLabelStep * pData->fFrameWidth),
				tRuler.fX + tRuler.fW - tTick.fX);
			/* Use the spare width before the next label without moving ticks or custom renderers. */
			if ( fRoom > tTick.fW ) {
				float fWidth = __xuiTimeLineMeasureRulerLabel(pData, pProxy, &tItem, (int)iFrame + 1, iLabelStep);
				if ( fWidth > tTick.fW ) tTick.fW = __xuiTimeLineMin(fRoom, ceilf(fWidth));
			}
			iRet = __xuiTimeLineDrawText(pProxy, pDraw, &tItem, tTick, pPaint->tColors.iMutedTextColor,
				XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
			if ( iRet != XUI_OK ) return iRet;
		}
		iRet = __xuiTimeLineDrawLine(pProxy, pDraw, fX, tRuler.fY + tRuler.fH - (bStrong ? 9.0f : 5.0f), fX, tRuler.fY + tRuler.fH, 1.0f, bStrong ? pPaint->tColors.iGridStrongColor : pPaint->tColors.iGridColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	fX = tRuler.fX + __xuiTimeLineFrameX(pData, pData->iCurrentFrame, fOffsetX);
	if ( (fX >= tRuler.fX - 4.0f) && (fX <= tRuler.fX + tRuler.fW + 4.0f) ) {
		iRet = __xuiTimeLineDrawLine(pProxy, pDraw, fX + 0.5f, tRuler.fY, fX + 0.5f, tRuler.fY + tRuler.fH, 2.0f, pPaint->tColors.iCurrentColor);
		if ( iRet != XUI_OK ) return iRet;
		if ( pProxy->drawTriangleFill != NULL ) {
			xui_vec2_t a = {fX + 0.5f, tRuler.fY + tRuler.fH - 2.0f};
			xui_vec2_t b = {fX - 5.0f, tRuler.fY + tRuler.fH - 9.0f};
			xui_vec2_t c = {fX + 6.0f, tRuler.fY + tRuler.fH - 9.0f};
			iRet = pProxy->drawTriangleFill(pProxy, pDraw, a, b, c, pPaint->tColors.iCurrentColor);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	iRet = __xuiTimeLineDrawLine(pProxy, pDraw, tRuler.fX, tRuler.fY + tRuler.fH - 0.5f, tRuler.fX + tRuler.fW, tRuler.fY + tRuler.fH - 0.5f, 1.0f, pPaint->tColors.iBorderColor);
	return iRet;
}

static int __xuiTimeLineRenderHeader(xui_widget pWidget, xui_draw_context pDraw,
	xui_timeline_view_data_t* pData, xui_proxy pProxy, const xui_timeline_paint_t* pPaint,
	xui_rect_t tRegion, int bRuler)
{
	xui_rect_t tOldClip = {0};
	xui_rect_t tClip = xuiInternalRectIntersect(tRegion, __xuiTimeLineLocalRect(pWidget));
	int bHadClip = 0;
	int bCanClip = pProxy->drawClipGet && pProxy->drawClipSet && pProxy->drawClipClear;
	int iRet;
	if ( bCanClip ) {
		iRet = pProxy->drawClipGet(pProxy, pDraw, &tOldClip, &bHadClip);
		if ( iRet != XUI_OK ) return iRet;
		if ( bHadClip ) tClip = xuiInternalRectIntersect(tClip, tOldClip);
	}
	if ( tClip.fW <= 0.0f || tClip.fH <= 0.0f ) return XUI_OK;
	if ( bCanClip ) {
		iRet = pProxy->drawClipSet(pProxy, pDraw, tClip);
		if ( iRet != XUI_OK ) return iRet;
	}
	iRet = bRuler ? __xuiTimeLineRenderRuler(pWidget, pDraw, pData, pProxy, pPaint) :
		__xuiTimeLineRenderLayers(pWidget, pDraw, pData, pProxy, pPaint);
	if ( bCanClip ) {
		int iRestore = bHadClip ? pProxy->drawClipSet(pProxy, pDraw, tOldClip) : pProxy->drawClipClear(pProxy, pDraw);
		if ( iRestore != XUI_OK && (iRet == XUI_OK || iRet == XUI_TIMELINE_RENDER_ABORTED) ) return iRestore;
	}
	return iRet;
}

static int __xuiTimeLinePreparePaint(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_timeline_paint_t tResolved;
	xui_font pFont;
	uint32_t iStyleHash;
	int bStyleChanged;
	int iRet;
	if ( pData == NULL || pData->pFrame == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pFont = __xuiTimeLineResolveFont(pWidget, pData->pFont);
	iStyleHash = xuiWidgetGetStyleHash(pWidget);
	bStyleChanged = !pData->bPaintStylePrepared || pData->iPreparedStyleHash != iStyleHash;
	if ( !bStyleChanged && pData->pPreparedFont == pFont ) return XUI_OK;
	if ( bStyleChanged ) {
		__xuiTimeLineResolvePaint(pWidget, pData, &tResolved);
		iRet = xuiScrollFrameSetColors(pData->pFrame, tResolved.tColors.iTrackColor, tResolved.tColors.iThumbColor, tResolved.tColors.iScrollbarHoverColor, tResolved.tColors.iScrollbarActiveColor, tResolved.tColors.iScrollbarFocusColor, tResolved.tColors.iScrollbarDisabledColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	iRet = __xuiTimeLineSyncMenuFonts(pData, pFont);
	if ( iRet != XUI_OK ) return iRet;
	pData->pPreparedFont = pFont;
	pData->iPreparedStyleHash = iStyleHash;
	pData->bPaintStylePrepared = 1;
	return xuiWidgetInvalidate(pData->pViewport, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiTimeLineCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_timeline_view_data_t* pData;
	xui_timeline_paint_t tPaint;
	const xui_timeline_paint_t* pPaint = &tPaint;
	xui_proxy pProxy;
	xui_rect_t tRect;
	xui_rect_t tCorner;
	uint32_t iBorder;
	int iRet;
	(void)iStateId;
	pData = (xui_timeline_view_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	__xuiTimeLineResolvePaint(pWidget, pData, &tPaint);
	tRect = __xuiTimeLineLocalRect(pWidget);
	tCorner = xuiInternalSnapRect((xui_rect_t){0.0f, 0.0f, pData->fLayerHeaderWidth, pData->fRulerHeight});
	iRet = __xuiTimeLineDrawFill(pProxy, pDraw, tRect, pPaint->tColors.iBackgroundColor);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiTimeLineDrawFill(pProxy, pDraw, tCorner, pPaint->tColors.iCornerColor);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiTimeLineRenderHeader(pWidget, pDraw, pData, pProxy, pPaint, __xuiTimeLineRulerRect(pWidget, pData), 1);
	if ( iRet == XUI_TIMELINE_RENDER_ABORTED ) return XUI_OK;
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiTimeLineRenderHeader(pWidget, pDraw, pData, pProxy, pPaint, __xuiTimeLineLayerRect(pWidget, pData), 0);
	if ( iRet == XUI_TIMELINE_RENDER_ABORTED ) return XUI_OK;
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiTimeLineDrawLine(pProxy, pDraw, tCorner.fX, tCorner.fY + tCorner.fH - 0.5f, tCorner.fX + tCorner.fW, tCorner.fY + tCorner.fH - 0.5f, 1.0f, pPaint->tColors.iBorderColor);
	if ( iRet != XUI_OK ) return iRet;
	iBorder = (xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget) ? pPaint->tColors.iFocusColor : pPaint->tColors.iBorderColor;
	return __xuiTimeLineDrawStroke(pProxy, pDraw, tRect, 1.0f, iBorder);
}

static int __xuiTimeLineDrawFrameMarker(xui_widget pWidget, xui_draw_context pDraw, xui_timeline_view_data_t* pData, xui_proxy pProxy, int iLayer, int iFrame, const xui_timeline_frame_t* pFrame, xui_rect_t tCell, const xui_timeline_paint_t* pPaint)
{
	xui_context pContext;
	xui_rect_t tMark;
	uint32_t iColor;
	int iState;
	int iType;
	int iRet;
	int iGeneration;
	int bHandled;
	pContext = xuiWidgetGetContext(pWidget);
	iType = (pFrame != NULL) ? pFrame->iType : XUI_TIMELINE_FRAME_EMPTY;
	iState = __xuiTimeLineFrameState(pData, iLayer, iFrame, iType, -1);
	if ( pData->onFrameRender != NULL ) {
		xui_timeline_frame_renderer_proc onRender = pData->onFrameRender;
		void* pUser = pData->pFrameRenderUser;
		xui_callback_snapshot_t tSnapshot = {0};
		iGeneration = pData->iChangeCount;
		iRet = xuiInternalCallbackSnapshotBeginReturned(pWidget, &pData->onFrameRender, &pUser, &tSnapshot);
		if ( iRet != XUI_OK ) return iRet;
		bHandled = 0;
		if ( pData->iChangeCount == iGeneration ) {
			const xui_timeline_frame_t tFrame = pFrame != NULL ? *pFrame : (xui_timeline_frame_t){0};
			bHandled = onRender(pWidget, iLayer, iFrame, pFrame != NULL ? &tFrame : NULL, pDraw, tCell, iState, pUser);
		}
		iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, XUI_OK);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) || pData->iChangeCount != iGeneration ) return XUI_TIMELINE_RENDER_ABORTED;
		if ( bHandled ) return XUI_OK;
	}
	if ( iType == XUI_TIMELINE_FRAME_EMPTY ) return XUI_OK;
	iColor = (iType == XUI_TIMELINE_FRAME_KEY) ? pPaint->tColors.iKeyFrameColor : ((iType == XUI_TIMELINE_FRAME_BLANK_KEY) ? pPaint->tColors.iBlankKeyFrameColor : pPaint->tColors.iFrameColor);
	tMark = xuiInternalSnapRect((xui_rect_t){tCell.fX + __xuiTimeLineMax(2.0f, (tCell.fW - 8.0f) * 0.5f), tCell.fY + __xuiTimeLineMax(2.0f, (tCell.fH - 8.0f) * 0.5f), __xuiTimeLineMin(8.0f, tCell.fW - 3.0f), __xuiTimeLineMin(8.0f, tCell.fH - 4.0f)});
	if ( iType == XUI_TIMELINE_FRAME_BLANK_KEY ) {
		iRet = __xuiTimeLineDrawRectFill(pProxy, pDraw, tMark, pPaint->tColors.iBlankKeyFrameColor);
		if ( iRet != XUI_OK ) return iRet;
		return __xuiTimeLineDrawRectStroke(pProxy, pDraw, tMark, 1.0f, pPaint->tColors.iKeyFrameColor);
	}
	return __xuiTimeLineDrawRectFill(pProxy, pDraw, tMark, iColor);
}

static int __xuiTimeLineViewportRender(xui_widget pViewport, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_widget pWidget;
	xui_context pContext;
	xui_timeline_view_data_t* pData;
	xui_timeline_paint_t tPaint;
	const xui_timeline_paint_t* pPaint = &tPaint;
	xui_proxy pProxy;
	xui_rect_t tView;
	xui_rect_t tRow;
	xui_rect_t tCell;
	xui_rect_t tSpan;
	double fOffsetX;
	float fOffsetY;
	float fY;
	float fH;
	float fX;
	float arrLayerTop[XUI_TIMELINE_LAYER_CAPACITY + 1];
	int iLayer;
	int iFrame0;
	int iFrame1;
	int iGridStep;
	int64_t iFirstLine;
	int i;
	int iRet;
	int iState;
	int iGeneration;
	int bHandled;
	uint32_t iRowColor;
	(void)iStateId;
	pWidget = (xui_widget)pUser;
	pData = __xuiTimeLineViewGetData(pWidget);
	if ( (pViewport == NULL) || (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	pProxy = xuiInternalContextGetProxy(pContext);
	if ( pProxy == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	__xuiTimeLineResolvePaint(pWidget, pData, &tPaint);
	__xuiTimeLineBuildLayerTops(pData, arrLayerTop);
	tView = xuiWidgetGetRect(pViewport);
	tView.fX = 0.0f;
	tView.fY = 0.0f;
	fOffsetX = __xuiTimeLineFrameOffset(pData, &fOffsetY);
	iRet = __xuiTimeLineDrawFill(pProxy, pDraw, tView, pPaint->tColors.iBackgroundColor);
	if ( iRet != XUI_OK ) return iRet;
	if ( tView.fW <= 0.0f || tView.fH <= 0.0f ) return XUI_OK;
	__xuiTimeLineVisibleFrames(pData, fOffsetX, tView.fW, &iFrame0, &iFrame1);
	iGridStep = __xuiTimeLineGridStep(pData);
	iFirstLine = __xuiTimeLineAlignFrame(iFrame0, iGridStep);
	for ( iLayer = 0; iLayer < pData->iLayerCount; iLayer++ ) {
		fH = __xuiTimeLineLayerHeight(pData, iLayer);
		fY = arrLayerTop[iLayer] - fOffsetY;
		if ( fY + fH <= 0.0f || fY >= tView.fH ) continue;
		tRow = xuiInternalSnapRect((xui_rect_t){0.0f, fY, tView.fW, fH});
		iRowColor = ((iLayer & 1) != 0) ? pPaint->tColors.iLayerAltColor : pPaint->tColors.iBackgroundColor;
		iRet = __xuiTimeLineDrawFill(pProxy, pDraw, tRow, iRowColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiTimeLineDrawLine(pProxy, pDraw, 0.0f, tRow.fY + tRow.fH - 0.5f, tView.fW, tRow.fY + tRow.fH - 0.5f, 1.0f, pPaint->tColors.iGridColor);
		if ( iRet != XUI_OK ) return iRet;
		for ( int64_t iFrame = iFirstLine; iFrame < iFrame1; iFrame += iGridStep ) {
			fX = __xuiTimeLineFrameX(pData, (int)iFrame, fOffsetX);
			iRet = __xuiTimeLineDrawLine(pProxy, pDraw, fX, tRow.fY, fX, tRow.fY + tRow.fH, 1.0f, ((iFrame / iGridStep % 5) == 0) ? pPaint->tColors.iGridStrongColor : pPaint->tColors.iGridColor);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	for ( i = 0; i < pData->iSpanCount; i++ ) {
		xui_timeline_span_t* pSpan = &pData->arrSpans[i];
		if ( (pSpan->iLayer < 0) || (pSpan->iLayer >= pData->iLayerCount) ) continue;
		fH = __xuiTimeLineLayerHeight(pData, pSpan->iLayer);
		fY = arrLayerTop[pSpan->iLayer] - fOffsetY;
		if ( fY + fH <= 0.0f || fY >= tView.fH ) continue;
		tSpan = __xuiTimeLineSpanRect(pData, pSpan, fOffsetX, fY, fH);
		if ( tSpan.fX + tSpan.fW <= 0.0f || tSpan.fX >= tView.fW ) continue;
		iState = __xuiTimeLineFrameState(pData, pSpan->iLayer, pSpan->iStartFrame, XUI_TIMELINE_FRAME_EMPTY, pSpan->iId);
		if ( pData->onSpanRender != NULL ) {
			xui_timeline_span_renderer_proc onRender = pData->onSpanRender;
			void* pUser = pData->pSpanRenderUser;
			xui_callback_snapshot_t tSnapshot = {0};
			iGeneration = pData->iChangeCount;
			iRet = xuiInternalCallbackSnapshotBeginReturned(pWidget, &pData->onSpanRender, &pUser, &tSnapshot);
			if ( iRet != XUI_OK ) return iRet;
			bHandled = 0;
			if ( pData->iChangeCount == iGeneration ) {
				const xui_timeline_span_t tValue = *pSpan;
				bHandled = onRender(pWidget, tValue.iLayer, tValue.iId, &tValue, pDraw, tSpan, iState, pUser);
			}
			iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, XUI_OK);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiTimeLineAlive(pContext, pWidget, pData) || pData->iChangeCount != iGeneration ) return XUI_OK;
			if ( bHandled ) continue;
		}
		/* Keep the custom-renderer and label origin, but submit a local fill
		 * so a float-based renderer cannot lose the far-scrolled edge again. */
		iRet = __xuiTimeLineDrawRectFill(pProxy, pDraw, xuiInternalRectIntersect(tSpan, tView),
			(pData->arrSpanCustomColor[i] && pSpan->iColor != 0) ? pSpan->iColor : pPaint->tColors.iSpanColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiTimeLineDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pPaint->pFont, .sText=pSpan->sLabel, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, (xui_rect_t){tSpan.fX + 6.0f, tSpan.fY, __xuiTimeLineMax(0.0f, tSpan.fW - 12.0f), tSpan.fH}, pPaint->tColors.iSpanTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 0; i < pData->iSelectionCount; i++ ) {
		xui_timeline_selection_t* pSel = &pData->arrSelection[i];
		if ( (pSel->iLayer < 0) || (pSel->iLayer >= pData->iLayerCount) || (pSel->iFrame < iFrame0) || (pSel->iFrame >= iFrame1) ) continue;
		fH = __xuiTimeLineLayerHeight(pData, pSel->iLayer);
		fY = arrLayerTop[pSel->iLayer] - fOffsetY;
		if ( fY + fH <= 0.0f || fY >= tView.fH ) continue;
		tCell = xuiInternalSnapRect((xui_rect_t){__xuiTimeLineFrameX(pData, pSel->iFrame, fOffsetX) + 1.0f, fY + 2.0f, __xuiTimeLineMax(1.0f, pData->fFrameWidth - 2.0f), __xuiTimeLineMax(1.0f, fH - 4.0f)});
		iRet = __xuiTimeLineDrawFill(pProxy, pDraw, tCell, pPaint->tColors.iSelectedColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 0; i < pData->iFrameRecordCount; i++ ) {
		xui_timeline_frame_t* pFrame = &pData->arrFrames[i];
		if ( (pFrame->iLayer < 0) || (pFrame->iLayer >= pData->iLayerCount) || (pFrame->iFrame < iFrame0) || (pFrame->iFrame >= iFrame1) ) continue;
		fH = __xuiTimeLineLayerHeight(pData, pFrame->iLayer);
		fY = arrLayerTop[pFrame->iLayer] - fOffsetY;
		if ( fY + fH <= 0.0f || fY >= tView.fH ) continue;
		tCell = xuiInternalSnapRect((xui_rect_t){__xuiTimeLineFrameX(pData, pFrame->iFrame, fOffsetX), fY, pData->fFrameWidth, fH});
		iRet = __xuiTimeLineDrawFrameMarker(pWidget, pDraw, pData, pProxy, pFrame->iLayer, pFrame->iFrame, pFrame, tCell, pPaint);
		if ( iRet == XUI_TIMELINE_RENDER_ABORTED ) return XUI_OK;
		if ( iRet != XUI_OK ) return iRet;
	}
	fX = __xuiTimeLineFrameX(pData, pData->iCurrentFrame, fOffsetX);
	if ( (fX >= -4.0f) && (fX <= tView.fW + 4.0f) ) {
		iRet = __xuiTimeLineDrawLine(pProxy, pDraw, fX + 0.5f, 0.0f, fX + 0.5f, tView.fH, 2.0f, pPaint->tColors.iCurrentColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiTimeLineHitSpan(const xui_timeline_view_data_t* pData, xui_rect_t tViewport,
	double fOffsetX, float fOffsetY, float fX, float fY, xui_timeline_hit_t* pHit)
{
	float arrLayerTop[XUI_TIMELINE_LAYER_CAPACITY + 1];
	if ( pData->iSpanCount == 0 ) return 0;
	__xuiTimeLineBuildLayerTops(pData, arrLayerTop);
	/* Walk backwards so an overlap targets the last-painted span. */
	for ( int i = pData->iSpanCount - 1; i >= 0; --i ) {
		const xui_timeline_span_t* pSpan = &pData->arrSpans[i];
		int iLayer = pSpan->iLayer;
		if ( iLayer < 0 || iLayer >= pData->iLayerCount ) continue;
		float fRowY = arrLayerTop[iLayer] - fOffsetY;
		float fRowH = __xuiTimeLineLayerHeight(pData, iLayer);
		if ( fRowY + fRowH <= 0.0f || fRowY >= tViewport.fH ) continue;
		xui_rect_t tSpan = __xuiTimeLineSpanRect(pData, pSpan, fOffsetX, fRowY, fRowH);
		tSpan.fX += tViewport.fX;
		tSpan.fY += tViewport.fY;
		if ( !__xuiTimeLineContains(tSpan, fX, fY) ) continue;
		pHit->iType = XUI_TIMELINE_HIT_SPAN;
		pHit->iLayer = iLayer;
		pHit->iLayerId = pData->arrLayers[iLayer].iId;
		/* At small zoom a minimum-width span can paint beyond its frame range. */
		pHit->iFrame = __xuiTimeLineClampInt(__xuiTimeLineFrameAt(pData, (double)fX - tViewport.fX + fOffsetX, 1),
			pSpan->iStartFrame, pSpan->iEndFrame);
		pHit->iSpanId = pSpan->iId;
		pHit->tRect = tSpan;
		return 1;
	}
	return 0;
}

static int __xuiTimeLineHitLocal(xui_widget pWidget, xui_timeline_view_data_t* pData, float fX, float fY, xui_timeline_hit_t* pHit)
{
	xui_rect_t tRect;
	xui_rect_t tRuler;
	xui_rect_t tLayer;
	xui_rect_t tViewport;
	xui_rect_t tBar;
	double fOffsetX;
	float fOffsetY;
	double fContentX;
	float fContentY;
	float fRowY;
	float fRowH;
	float fPlayheadX;
	int iLayer;
	int iFrame;
	if ( (pWidget == NULL) || (pData == NULL) || (pHit == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pHit, 0, sizeof(*pHit));
	pHit->iType = XUI_TIMELINE_HIT_NONE;
	pHit->iLayer = -1;
	pHit->iLayerId = -1;
	pHit->iFrame = -1;
	pHit->iSpanId = -1;
	tRect = __xuiTimeLineLocalRect(pWidget);
	if ( !__xuiTimeLineContains(tRect, fX, fY) ) return XUI_OK;
	fOffsetX = __xuiTimeLineFrameOffset(pData, &fOffsetY);
	tRuler = __xuiTimeLineRulerRect(pWidget, pData);
	tLayer = __xuiTimeLineLayerRect(pWidget, pData);
	tViewport = __xuiTimeLineViewportRect(pWidget, pData);
	if ( pData->pFrame != NULL ) {
		xui_rect_t tFrame = xuiWidgetGetRect(pData->pFrame);
		if ( xuiScrollFrameIsHScrollBarVisible(pData->pFrame) ) {
			xui_widget pBar = xuiScrollFrameGetHScrollBarWidget(pData->pFrame);
			if ( pBar != NULL ) {
				tBar = xuiWidgetGetRect(pBar);
				tBar.fX += tFrame.fX;
				tBar.fY += tFrame.fY;
				if ( __xuiTimeLineContains(tBar, fX, fY) ) {
					pHit->iType = XUI_TIMELINE_HIT_HSCROLLBAR;
					pHit->tRect = tBar;
					return XUI_OK;
				}
			}
		}
		if ( xuiScrollFrameIsVScrollBarVisible(pData->pFrame) ) {
			xui_widget pBar = xuiScrollFrameGetVScrollBarWidget(pData->pFrame);
			if ( pBar != NULL ) {
				tBar = xuiWidgetGetRect(pBar);
				tBar.fX += tFrame.fX;
				tBar.fY += tFrame.fY;
				if ( __xuiTimeLineContains(tBar, fX, fY) ) {
					pHit->iType = XUI_TIMELINE_HIT_VSCROLLBAR;
					pHit->tRect = tBar;
					return XUI_OK;
				}
			}
		}
	}
	if ( fX < tRuler.fX && fY < tLayer.fY ) {
		pHit->iType = XUI_TIMELINE_HIT_CORNER;
		pHit->tRect = (xui_rect_t){0.0f, 0.0f, tRuler.fX, tLayer.fY};
		return XUI_OK;
	}
	if ( __xuiTimeLineContains(tRuler, fX, fY) ) {
		fPlayheadX = tRuler.fX + __xuiTimeLineFrameX(pData, pData->iCurrentFrame, fOffsetX);
		pHit->iType = (fabsf(fX - fPlayheadX) <= 5.0f) ? XUI_TIMELINE_HIT_PLAYHEAD : XUI_TIMELINE_HIT_RULER;
		iFrame = pHit->iType == XUI_TIMELINE_HIT_PLAYHEAD ? pData->iCurrentFrame :
			__xuiTimeLineFrameAt(pData, (double)fX - tRuler.fX + fOffsetX, 0);
		pHit->iFrame = iFrame;
		pHit->tRect = iFrame >= 0 ? (xui_rect_t){tRuler.fX + __xuiTimeLineFrameX(pData, iFrame, fOffsetX), tRuler.fY, pData->fFrameWidth, tRuler.fH} : tRuler;
		return XUI_OK;
	}
	if ( __xuiTimeLineContains(tLayer, fX, fY) ) {
		fContentY = fY - tLayer.fY + fOffsetY;
		iLayer = __xuiTimeLineLayerAt(pData, fContentY);
		if ( iLayer >= 0 ) {
			fRowY = tLayer.fY + __xuiTimeLineLayerTop(pData, iLayer) - fOffsetY;
			fRowH = __xuiTimeLineLayerHeight(pData, iLayer);
			pHit->iLayer = iLayer;
			pHit->iLayerId = pData->arrLayers[iLayer].iId;
			pHit->tRect = (xui_rect_t){tLayer.fX, fRowY, tLayer.fW, fRowH};
			if ( pData->bShowVisibilityFeature ) {
				xui_rect_t tIcon = __xuiTimeLineLayerIconRect(pData, XUI_TIMELINE_HIT_LAYER_VISIBLE, fRowY, fRowH);
				if ( (fX >= tIcon.fX) && (fY >= tIcon.fY) && (fX <= tIcon.fX + tIcon.fW) && (fY <= tIcon.fY + tIcon.fH) ) {
					pHit->iType = XUI_TIMELINE_HIT_LAYER_VISIBLE;
					pHit->tRect = tIcon;
					return XUI_OK;
				}
			}
			if ( pData->bShowLockFeature ) {
				xui_rect_t tIcon = __xuiTimeLineLayerIconRect(pData, XUI_TIMELINE_HIT_LAYER_LOCK, fRowY, fRowH);
				if ( (fX >= tIcon.fX) && (fY >= tIcon.fY) && (fX <= tIcon.fX + tIcon.fW) && (fY <= tIcon.fY + tIcon.fH) ) {
					pHit->iType = XUI_TIMELINE_HIT_LAYER_LOCK;
					pHit->tRect = tIcon;
					return XUI_OK;
				}
			}
			pHit->iType = (fX < tLayer.fX + __xuiTimeLineLayerTextRight(pData)) ? XUI_TIMELINE_HIT_LAYER_NAME : XUI_TIMELINE_HIT_LAYER_ROW;
			return XUI_OK;
		}
	}
	if ( __xuiTimeLineContains(tViewport, fX, fY) ) {
		if ( __xuiTimeLineHitSpan(pData, tViewport, fOffsetX, fOffsetY, fX, fY, pHit) ) return XUI_OK;
		fContentX = (double)fX - tViewport.fX + fOffsetX;
		fContentY = fY - tViewport.fY + fOffsetY;
		iLayer = __xuiTimeLineLayerAt(pData, fContentY);
		iFrame = __xuiTimeLineFrameAt(pData, fContentX, 0);
		if ( (iLayer >= 0) && (iFrame >= 0) ) {
			pHit->iType = XUI_TIMELINE_HIT_FRAME;
			pHit->iLayer = iLayer;
			pHit->iLayerId = pData->arrLayers[iLayer].iId;
			pHit->iFrame = iFrame;
			pHit->tRect = __xuiTimeLineCellRect(pData, tViewport, iLayer, iFrame, fOffsetX, fOffsetY);
			if ( __xuiTimeLineFindSelection(pData, iLayer, iFrame) >= 0 ) {
				pHit->iType = XUI_TIMELINE_HIT_SELECTION;
			}
			return XUI_OK;
		}
	}
	return XUI_OK;
}

static int __xuiTimeLineHitWorld(xui_widget pWidget, xui_timeline_view_data_t* pData, float fWorldX, float fWorldY, xui_timeline_hit_t* pHit)
{
	xui_rect_t tWorld;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	return __xuiTimeLineHitLocal(pWidget, pData, fWorldX - tWorld.fX, fWorldY - tWorld.fY, pHit);
}

static double __xuiTimeLineRulerContentX(xui_widget pWidget, xui_timeline_view_data_t* pData, float fWorldX)
{
	double fOffsetX = __xuiTimeLineFrameOffset(pData, NULL);
	return (double)fWorldX - xuiWidgetGetWorldRect(pWidget).fX -
		__xuiTimeLineRulerRect(pWidget, pData).fX + fOffsetX;
}

static int __xuiTimeLineUpdateDrag(xui_widget pWidget, xui_timeline_view_data_t* pData, const xui_event_t* pEvent)
{
	xui_timeline_hit_t tHit;
	if ( pData->bDraggingPlayhead ) {
		int iFrame = __xuiTimeLineFrameAt(pData,
			__xuiTimeLineRulerContentX(pWidget, pData, pEvent->fX) - pData->fPlayheadGrabOffsetX, 1);
		return iFrame < 0 ? XUI_OK : __xuiTimeLineSetCurrentFrameInternal(pWidget, pData, iFrame, XUI_TIMELINE_FRAME_INPUT);
	}
	if ( !pData->bDraggingSelection ) return XUI_OK;
	if ( fabsf(pEvent->fX - pData->fDragStartX) > 3.0f || fabsf(pEvent->fY - pData->fDragStartY) > 3.0f )
		pData->bDragMoved = 1;
	if ( !pData->bDragMoved ) return XUI_OK;
	(void)__xuiTimeLineHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, &tHit);
	if ( tHit.iLayer < 0 || tHit.iFrame < 0 ||
	     (pData->iDragLayer == tHit.iLayer && pData->iDragFrame == tHit.iFrame) ) return XUI_OK;
	return __xuiTimeLineApplyDragSelection(pWidget, pData, tHit.iLayer, tHit.iFrame);
}

static int __xuiTimeLinePointerMove(xui_widget pWidget, xui_timeline_view_data_t* pData, const xui_event_t* pEvent)
{
	xui_timeline_hit_t tHit;
	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) return XUI_OK;
	if ( pData->tPointerOwner.bActive ) {
		if ( !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) return XUI_OK;
		if ( pData->bDraggingPlayhead || pData->bDraggingSelection ) {
			int iRet = __xuiTimeLineUpdateDrag(pWidget, pData, pEvent);
			return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
	}
	(void)__xuiTimeLineHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, &tHit);
	if ( (tHit.iLayer != pData->iHoverLayer) || (tHit.iFrame != pData->iHoverFrame) || (tHit.iSpanId != pData->iHoverSpanId) || (tHit.iType != pData->tHoverHit.iType) ) {
		pData->tHoverHit = tHit;
		pData->iHoverLayer = tHit.iLayer;
		pData->iHoverFrame = tHit.iFrame;
		pData->iHoverSpanId = tHit.iSpanId;
		(void)__xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return XUI_OK;
}

static int __xuiTimeLinePointerDown(xui_widget pWidget, xui_timeline_view_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	xui_timeline_hit_t tHit;
	xui_timeline_frame_click_proc onClick;
	uint32_t iGeneration;
	int iRet;
	if ( (pEvent == NULL) || (pEvent->iButton != XUI_POINTER_BUTTON_LEFT) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->tPointerOwner.bActive ) {
		return xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ?
			XUI_EVENT_DISPATCH_STOP : XUI_OK;
	}
	iGeneration = pData->iInteractionGeneration;
	iRet = xuiSetFocusWidget(pContext, pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
	(void)__xuiTimeLineHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, &tHit);
	pData->tContextHit = tHit;
	if ( tHit.iType == XUI_TIMELINE_HIT_RULER || tHit.iType == XUI_TIMELINE_HIT_PLAYHEAD ) {
		if ( tHit.iFrame < 0 ) return XUI_EVENT_DISPATCH_STOP;
		iRet = __xuiTimeLineSetCurrentFrameInternal(pWidget, pData, tHit.iFrame, XUI_TIMELINE_FRAME_INPUT);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
		/* Picking up the handle keeps the pointer's offset; a ruler seek remains absolute. */
		pData->fPlayheadGrabOffsetX = tHit.iType == XUI_TIMELINE_HIT_PLAYHEAD ?
			__xuiTimeLineRulerContentX(pWidget, pData, pEvent->fX) - (double)tHit.iFrame * pData->fFrameWidth : 0.0;
		pData->bDraggingPlayhead = 1;
		iRet = xuiInternalPointerOwnerBegin(pContext, pWidget, pEvent,
			&pData->tPointerOwner);
		if ( iRet != XUI_OK ) pData->bDraggingPlayhead = 0;
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( tHit.iType == XUI_TIMELINE_HIT_LAYER_VISIBLE ) {
		iRet = xuiTimeLineViewSetLayerVisible(pWidget, tHit.iLayer, !pData->arrLayers[tHit.iLayer].bVisible);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( tHit.iType == XUI_TIMELINE_HIT_LAYER_LOCK ) {
		iRet = xuiTimeLineViewSetLayerLocked(pWidget, tHit.iLayer, !pData->arrLayers[tHit.iLayer].bLocked);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( tHit.iType == XUI_TIMELINE_HIT_LAYER_ROW || tHit.iType == XUI_TIMELINE_HIT_LAYER_NAME ) {
		iRet = __xuiTimeLineSetActiveLayer(pWidget, pData, tHit.iLayer);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( tHit.iLayer >= 0 && tHit.iFrame >= 0 ) {
		int bChanged;
		if ( (pEvent->iModifiers & XUI_MOD_SHIFT) != 0 && pData->iAnchorLayer >= 0 && pData->iAnchorFrame >= 0 &&
		     !__xuiTimeLineSelectionRangeFits(pData, NULL, 0, pData->iAnchorLayer,
		     pData->iAnchorFrame, tHit.iLayer, tHit.iFrame, 1) ) return XUI_ERROR_OUT_OF_MEMORY;
		if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0 &&
		     __xuiTimeLineFindSelection(pData, tHit.iLayer, tHit.iFrame) < 0 &&
		     pData->iSelectionCount >= XUI_TIMELINE_SELECTION_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
		iRet = __xuiTimeLineSetCurrentFrameInternal(pWidget, pData, tHit.iFrame, XUI_TIMELINE_FRAME_INPUT);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
		iRet = __xuiTimeLineSetActiveLayer(pWidget, pData, tHit.iLayer);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
		pData->iDragModifiers = pEvent->iModifiers;
		pData->bDragSelectingState = 1;
		if ( (pEvent->iModifiers & XUI_MOD_SHIFT) != 0 && pData->iAnchorLayer >= 0 && pData->iAnchorFrame >= 0 ) {
			bChanged = __xuiTimeLineApplyRangeRaw(pData, pData->iAnchorLayer, pData->iAnchorFrame,
				tHit.iLayer, tHit.iFrame, XUI_TIMELINE_RANGE_REPLACE);
		} else if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0 ) {
			int bSelected = !xuiTimeLineViewIsFrameSelected(pWidget, tHit.iLayer, tHit.iFrame);
			__xuiTimeLineStoreSelection(pData, pData->arrDragBaseSelection, &pData->iDragBaseSelectionCount);
			pData->bDragSelectingState = bSelected;
			pData->iAnchorLayer = tHit.iLayer;
			pData->iAnchorFrame = tHit.iFrame;
			bChanged = __xuiTimeLineSelectFrameRaw(pData, tHit.iLayer, tHit.iFrame, bSelected);
		} else {
			pData->iAnchorLayer = tHit.iLayer;
			pData->iAnchorFrame = tHit.iFrame;
			bChanged = __xuiTimeLineApplyRangeRaw(pData, tHit.iLayer, tHit.iFrame,
				tHit.iLayer, tHit.iFrame, XUI_TIMELINE_RANGE_REPLACE);
		}
		if ( bChanged < 0 ) return XUI_ERROR_OUT_OF_MEMORY;
		if ( bChanged ) {
			iRet = __xuiTimeLineSelectionNotify(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
		pData->iClickCount++;
		onClick = pData->onFrameClick;
		if ( onClick != NULL ) {
			XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onFrameClick, xui_timeline_frame_click_proc, pData->pFrameClickUser, pWidget, tHit.iLayer, tHit.iFrame, pEvent->iButton, pEvent->iModifiers);
			if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
		}
		pData->bDraggingSelection = 1;
		pData->bDragMoved = 0;
		pData->iDragLayer = tHit.iLayer;
		pData->iDragFrame = tHit.iFrame;
		pData->fDragStartX = pEvent->fX;
		pData->fDragStartY = pEvent->fY;
		iRet = xuiInternalPointerOwnerBegin(pContext, pWidget, pEvent,
			&pData->tPointerOwner);
		if ( iRet != XUI_OK ) __xuiTimeLineResetDragSelection(pData);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	return XUI_OK;
}

static int __xuiTimeLinePointerUp(xui_widget pWidget, xui_timeline_view_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	int iRet;
	int iInvalidateRet;
	if ( (pEvent == NULL) || (pEvent->iButton != XUI_POINTER_BUTTON_LEFT) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) return XUI_OK;
	iRet = __xuiTimeLineUpdateDrag(pWidget, pData, pEvent);
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
	if ( !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) )
		return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	pData->bDraggingPlayhead = 0;
	__xuiTimeLineResetDragSelection(pData);
	{
		int iReleaseRet = xuiInternalPointerOwnerEnd(pContext, pWidget, pEvent,
			&pData->tPointerOwner);
		if ( iRet == XUI_OK ) iRet = iReleaseRet;
	}
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
	iInvalidateRet = __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	if ( iInvalidateRet != XUI_OK ) return iInvalidateRet;
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiTimeLineDoubleClick(xui_widget pWidget, xui_timeline_view_data_t* pData, const xui_event_t* pEvent)
{
	xui_timeline_hit_t tHit;
	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) return XUI_OK;
	(void)__xuiTimeLineHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, &tHit);
	if ( tHit.iLayer >= 0 && tHit.iFrame >= 0 ) {
		xui_timeline_frame_click_proc onDoubleClick = pData->onFrameDoubleClick;
		pData->iClickCount++;
		if ( onDoubleClick != NULL ) XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onFrameDoubleClick, xui_timeline_frame_click_proc, pData->pFrameDoubleClickUser, pWidget, tHit.iLayer, tHit.iFrame, pEvent->iButton, pEvent->iModifiers);
		return XUI_EVENT_DISPATCH_STOP;
	}
	return XUI_OK;
}

static int __xuiTimeLineMenuItem(xui_widget pMenu, const char* sText, int iType, uint32_t iState, int iValue)
{
	xui_menu_item_t tItem;

	memset(&tItem, 0, sizeof(tItem));
	tItem.sText = sText;
	tItem.iType = iType;
	tItem.iState = iState;
	tItem.iValue = iValue;
	return xuiMenuAddItem(pMenu, &tItem);
}

static uint32_t __xuiTimeLineMenuState(int bEnabled)
{
	return bEnabled ? XUI_MENU_ITEM_ENABLED : 0u;
}

static int __xuiTimeLineMenuTitleIndexForCommand(int iCommand)
{
	switch ( iCommand ) {
	case XUI_TIMELINE_MENU_LAYER_RENAME: return 0;
	case XUI_TIMELINE_MENU_LAYER_SHOW_HIDE: return 1;
	case XUI_TIMELINE_MENU_LAYER_LOCK_UNLOCK: return 2;
	case XUI_TIMELINE_MENU_LAYER_ADD: return 3;
	case XUI_TIMELINE_MENU_LAYER_DELETE: return 4;
	case XUI_TIMELINE_MENU_LAYER_MOVE_UP: return 5;
	case XUI_TIMELINE_MENU_LAYER_MOVE_DOWN: return 6;
	case XUI_TIMELINE_MENU_FRAME_INSERT: return 7;
	case XUI_TIMELINE_MENU_FRAME_KEY: return 8;
	case XUI_TIMELINE_MENU_FRAME_BLANK_KEY: return 9;
	case XUI_TIMELINE_MENU_FRAME_CLEAR: return 10;
	case XUI_TIMELINE_MENU_SPAN_CREATE: return 11;
	case XUI_TIMELINE_MENU_SPAN_CLEAR: return 12;
	case XUI_TIMELINE_MENU_SPAN_CREATE_FROM_SELECTION: return 13;
	default: return -1;
	}
}

static int __xuiTimeLineMenuTitleTranslationForCommand(int iCommand)
{
	switch ( iCommand ) {
	case XUI_TIMELINE_MENU_LAYER_RENAME: return XUI_TR_TIMELINE_RENAME;
	case XUI_TIMELINE_MENU_LAYER_SHOW_HIDE: return XUI_TR_TIMELINE_VISIBLE;
	case XUI_TIMELINE_MENU_LAYER_LOCK_UNLOCK: return XUI_TR_TIMELINE_LOCKED;
	case XUI_TIMELINE_MENU_LAYER_ADD: return XUI_TR_TIMELINE_ADD_LAYER;
	case XUI_TIMELINE_MENU_LAYER_DELETE: return XUI_TR_TIMELINE_DELETE_LAYER;
	case XUI_TIMELINE_MENU_LAYER_MOVE_UP: return XUI_TR_TIMELINE_MOVE_UP;
	case XUI_TIMELINE_MENU_LAYER_MOVE_DOWN: return XUI_TR_TIMELINE_MOVE_DOWN;
	case XUI_TIMELINE_MENU_FRAME_INSERT: return XUI_TR_TIMELINE_INSERT_FRAME;
	case XUI_TIMELINE_MENU_FRAME_KEY: return XUI_TR_TIMELINE_INSERT_KEYFRAME;
	case XUI_TIMELINE_MENU_FRAME_BLANK_KEY: return XUI_TR_TIMELINE_INSERT_BLANK_KEYFRAME;
	case XUI_TIMELINE_MENU_FRAME_CLEAR: return XUI_TR_TIMELINE_CLEAR_KEYFRAME;
	case XUI_TIMELINE_MENU_SPAN_CREATE: return XUI_TR_TIMELINE_CREATE_SPAN;
	case XUI_TIMELINE_MENU_SPAN_CLEAR: return XUI_TR_TIMELINE_CLEAR_SPAN;
	case XUI_TIMELINE_MENU_SPAN_CREATE_FROM_SELECTION: return XUI_TR_TIMELINE_CREATE_SPAN_FROM_SELECTION;
	default: return 0;
	}
}

static const char* __xuiTimeLineMenuTitleForCommand(xui_widget pWidget, xui_timeline_view_data_t* pData, int iCommand)
{
	xui_context pContext;
	int iIndex;
	int iTranslation;

	if ( pData == NULL ) return "";
	iIndex = __xuiTimeLineMenuTitleIndexForCommand(iCommand);
	if ( iIndex < 0 || iIndex >= XUI_TIMELINE_MENU_TITLE_COUNT ) return "";
	if ( pData->arrMenuTitle[iIndex] != NULL ) return pData->arrMenuTitle[iIndex];
	pContext = (pWidget != NULL) ? xuiWidgetGetContext(pWidget) : NULL;
	iTranslation = __xuiTimeLineMenuTitleTranslationForCommand(iCommand);
	return (iTranslation != 0) ? xuiTranslate(pContext, iTranslation) : "";
}

static int __xuiTimeLineCloseMenus(xui_timeline_view_data_t* pData)
{
	int bClosed;

	if ( pData == NULL ) return 0;
	bClosed = 0;
	if ( (pData->pLayerMenu != NULL) && xuiMenuIsOpen(pData->pLayerMenu) ) {
		(void)xuiMenuClose(pData->pLayerMenu);
		bClosed = 1;
	}
	if ( (pData->pFrameMenu != NULL) && xuiMenuIsOpen(pData->pFrameMenu) ) {
		(void)xuiMenuClose(pData->pFrameMenu);
		bClosed = 1;
	}
	return bClosed;
}

static int __xuiTimeLineCancelInteraction(xui_widget pWidget, xui_timeline_view_data_t* pData)
{
	xui_context pContext;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	pData->iInteractionGeneration++;
	pData->bDraggingPlayhead = 0;
	__xuiTimeLineResetDragSelection(pData);
	pData->iHoverLayer = -1;
	pData->iHoverFrame = -1;
	pData->iHoverSpanId = -1;
	memset(&pData->tHoverHit, 0, sizeof(pData->tHoverHit));
	memset(&pData->tContextHit, 0, sizeof(pData->tContextHit));
	pData->tHoverHit.iLayer = -1;
	pData->tHoverHit.iFrame = -1;
	pData->tHoverHit.iSpanId = -1;
	pData->tContextHit.iLayer = -1;
	pData->tContextHit.iFrame = -1;
	pData->tContextHit.iSpanId = -1;
	(void)__xuiTimeLineCloseMenus(pData);
	return xuiInternalPointerOwnerCancel(pContext, pWidget, &pData->tPointerOwner);
}

static int __xuiTimeLineBuildLayerMenu(xui_widget pWidget, xui_timeline_view_data_t* pData, const xui_timeline_hit_t* pHit)
{
	xui_timeline_layer_t* pLayer;
	uint32_t iState;
	int iRet;

	if ( (pData == NULL) || (pData->pLayerMenu == NULL) || (pHit == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiMenuClear(pData->pLayerMenu);
	if ( iRet != XUI_OK ) return iRet;
	if ( (pHit->iLayer < 0) || (pHit->iLayer >= pData->iLayerCount) ) return XUI_OK;
	pLayer = &pData->arrLayers[pHit->iLayer];
	iRet = __xuiTimeLineMenuItem(pData->pLayerMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_LAYER_RENAME), XUI_MENU_ITEM_NORMAL, XUI_MENU_ITEM_ENABLED, XUI_TIMELINE_MENU_LAYER_RENAME);
	if ( iRet != XUI_OK ) return iRet;
	iState = __xuiTimeLineMenuState(pData->bShowVisibilityFeature);
	if ( pLayer->bVisible ) iState |= XUI_MENU_ITEM_CHECKED;
	iRet = __xuiTimeLineMenuItem(pData->pLayerMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_LAYER_SHOW_HIDE), XUI_MENU_ITEM_CHECK, iState, XUI_TIMELINE_MENU_LAYER_SHOW_HIDE);
	if ( iRet != XUI_OK ) return iRet;
	iState = __xuiTimeLineMenuState(pData->bShowLockFeature);
	if ( pLayer->bLocked ) iState |= XUI_MENU_ITEM_CHECKED;
	iRet = __xuiTimeLineMenuItem(pData->pLayerMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_LAYER_LOCK_UNLOCK), XUI_MENU_ITEM_CHECK, iState, XUI_TIMELINE_MENU_LAYER_LOCK_UNLOCK);
	if ( iRet == XUI_OK ) iRet = xuiMenuAddSeparator(pData->pLayerMenu);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineMenuItem(pData->pLayerMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_LAYER_ADD), XUI_MENU_ITEM_NORMAL, XUI_MENU_ITEM_ENABLED, XUI_TIMELINE_MENU_LAYER_ADD);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineMenuItem(pData->pLayerMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_LAYER_DELETE), XUI_MENU_ITEM_NORMAL, __xuiTimeLineMenuState(pData->iLayerCount > 1), XUI_TIMELINE_MENU_LAYER_DELETE);
	if ( iRet == XUI_OK ) iRet = xuiMenuAddSeparator(pData->pLayerMenu);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineMenuItem(pData->pLayerMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_LAYER_MOVE_UP), XUI_MENU_ITEM_NORMAL, __xuiTimeLineMenuState(pHit->iLayer > 0), XUI_TIMELINE_MENU_LAYER_MOVE_UP);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineMenuItem(pData->pLayerMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_LAYER_MOVE_DOWN), XUI_MENU_ITEM_NORMAL, __xuiTimeLineMenuState((pHit->iLayer + 1) < pData->iLayerCount), XUI_TIMELINE_MENU_LAYER_MOVE_DOWN);
	return iRet;
}

static int __xuiTimeLineBuildFrameMenu(xui_widget pWidget, xui_timeline_view_data_t* pData, const xui_timeline_hit_t* pHit)
{
	xui_timeline_layer_t* pLayer;
	int bEditable;
	int bSpanSelection;
	int iStart;
	int iEnd;
	int iRet;

	if ( (pData == NULL) || (pData->pFrameMenu == NULL) || (pHit == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiMenuClear(pData->pFrameMenu);
	if ( iRet != XUI_OK ) return iRet;
	pLayer = (pHit->iLayer >= 0 && pHit->iLayer < pData->iLayerCount) ? &pData->arrLayers[pHit->iLayer] : NULL;
	bEditable = (pLayer != NULL) && (pLayer->bLocked == 0) && (pHit->iFrame >= 0) && (pHit->iFrame < pData->iTotalFrames);
	bSpanSelection = bEditable &&
		(__xuiTimeLineFindSelection(pData, pHit->iLayer, pHit->iFrame) >= 0) &&
		__xuiTimeLineSelectionRangeForLayer(pData, pHit->iLayer, &iStart, &iEnd) &&
		(iEnd > iStart);
	iRet = __xuiTimeLineMenuItem(pData->pFrameMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_FRAME_INSERT), XUI_MENU_ITEM_NORMAL, __xuiTimeLineMenuState(bEditable), XUI_TIMELINE_MENU_FRAME_INSERT);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineMenuItem(pData->pFrameMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_FRAME_KEY), XUI_MENU_ITEM_NORMAL, __xuiTimeLineMenuState(bEditable), XUI_TIMELINE_MENU_FRAME_KEY);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineMenuItem(pData->pFrameMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_FRAME_BLANK_KEY), XUI_MENU_ITEM_NORMAL, __xuiTimeLineMenuState(bEditable), XUI_TIMELINE_MENU_FRAME_BLANK_KEY);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineMenuItem(pData->pFrameMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_FRAME_CLEAR), XUI_MENU_ITEM_NORMAL, __xuiTimeLineMenuState(bEditable), XUI_TIMELINE_MENU_FRAME_CLEAR);
	if ( iRet == XUI_OK ) iRet = xuiMenuAddSeparator(pData->pFrameMenu);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineMenuItem(pData->pFrameMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, bSpanSelection ? XUI_TIMELINE_MENU_SPAN_CREATE_FROM_SELECTION : XUI_TIMELINE_MENU_SPAN_CREATE), XUI_MENU_ITEM_NORMAL, __xuiTimeLineMenuState(bEditable), XUI_TIMELINE_MENU_SPAN_CREATE);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineMenuItem(pData->pFrameMenu, __xuiTimeLineMenuTitleForCommand(pWidget, pData, XUI_TIMELINE_MENU_SPAN_CLEAR), XUI_MENU_ITEM_NORMAL, __xuiTimeLineMenuState(bEditable && pHit->iSpanId > 0), XUI_TIMELINE_MENU_SPAN_CLEAR);
	return iRet;
}

static xui_widget __xuiTimeLineMenuForHit(const xui_timeline_view_data_t* pData, const xui_timeline_hit_t* pHit)
{
	if ( (pData == NULL) || (pHit == NULL) ) return NULL;
	if ( (pHit->iType == XUI_TIMELINE_HIT_LAYER_ROW) ||
	     (pHit->iType == XUI_TIMELINE_HIT_LAYER_NAME) ||
	     (pHit->iType == XUI_TIMELINE_HIT_LAYER_VISIBLE) ||
	     (pHit->iType == XUI_TIMELINE_HIT_LAYER_LOCK) ) {
		return pData->pLayerMenu;
	}
	if ( (pHit->iType == XUI_TIMELINE_HIT_FRAME) ||
	     (pHit->iType == XUI_TIMELINE_HIT_SELECTION) ||
	     (pHit->iType == XUI_TIMELINE_HIT_SPAN) ) {
		return pData->pFrameMenu;
	}
	return NULL;
}

static int __xuiTimeLineOpenContextMenuAt(xui_widget pWidget, xui_timeline_view_data_t* pData,
	const xui_timeline_hit_t* pHit, float fX, float fY, int bKeyboard)
{
	xui_context pContext;
	xui_widget pMenu;
	xui_timeline_context_opening_proc onOpening;
	xui_timeline_hit_t tHit;
	int iGeneration;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pHit == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	tHit = *pHit;
	pMenu = __xuiTimeLineMenuForHit(pData, pHit);
	(void)__xuiTimeLineCloseMenus(pData);
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
	if ( pMenu == NULL ) return XUI_OK;
	iRet = __xuiTimeLineSyncMenuFonts(pData, __xuiTimeLineResolveFont(pWidget, pData->pFont));
	if ( iRet != XUI_OK ) return iRet;
	pData->tContextHit = tHit;
	if ( pMenu == pData->pLayerMenu ) {
		iRet = __xuiTimeLineBuildLayerMenu(pWidget, pData, pHit);
	} else {
		iRet = __xuiTimeLineBuildFrameMenu(pWidget, pData, pHit);
	}
	if ( iRet != XUI_OK ) return iRet;
	onOpening = pData->onContextOpening;
	iGeneration = pData->iChangeCount;
	if ( onOpening != NULL ) {
		int bOpen;
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onContextOpening, xui_timeline_context_opening_proc, pData->pContextOpeningUser, bOpen, 0, pWidget, &tHit);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( !bOpen || !__xuiTimeLineCanInteract(pWidget) || pData->iChangeCount != iGeneration ) return XUI_OK;
	}
	if ( bKeyboard && xuiGetFocusWidget(pContext) != pWidget ) return XUI_OK;
	return xuiMenuOpenAt(pMenu, pWidget, fX, fY);
}

static void __xuiTimeLineNotifyContextCommand(xui_widget pWidget, xui_timeline_view_data_t* pData,
	int iCommand, const xui_timeline_hit_t* pHit)
{
	if ( (pData != NULL) && (pData->onContextCommand != NULL) ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onContextCommand, xui_timeline_context_command_proc, pData->pContextCommandUser, pWidget, iCommand, pHit);
	}
}

static int __xuiTimeLineRunContextCommand(xui_widget pWidget, xui_timeline_view_data_t* pData, int iCommand)
{
	xui_context pContext;
	xui_timeline_hit_t tContextHit;
	xui_timeline_layer_t* pLayer;
	int iLayer;
	int iFrame;
	int iRet;
	int iNewLayer;
	int iStart;
	int iEnd;
	int bEditable;
	int bUseSelectionRange;
	char sName[64];

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	iRet = XUI_OK;
	tContextHit = pData->tContextHit;
	iLayer = tContextHit.iLayer;
	iFrame = tContextHit.iFrame;
	pLayer = (iLayer >= 0 && iLayer < pData->iLayerCount) ? &pData->arrLayers[iLayer] : NULL;
	bEditable = (pLayer != NULL) && (pLayer->bLocked == 0) && (iFrame >= 0) && (iFrame < pData->iTotalFrames);
	switch ( iCommand ) {
	case XUI_TIMELINE_MENU_LAYER_RENAME:
		break;
	case XUI_TIMELINE_MENU_LAYER_SHOW_HIDE:
		if ( (pLayer != NULL) && pData->bShowVisibilityFeature ) {
			iRet = xuiTimeLineViewSetLayerVisible(pWidget, iLayer, !pLayer->bVisible);
		}
		break;
	case XUI_TIMELINE_MENU_LAYER_LOCK_UNLOCK:
		if ( (pLayer != NULL) && pData->bShowLockFeature ) {
			iRet = xuiTimeLineViewSetLayerLocked(pWidget, iLayer, !pLayer->bLocked);
		}
		break;
	case XUI_TIMELINE_MENU_LAYER_ADD:
		snprintf(sName, sizeof(sName), "Layer %d", pData->iLayerCount + 1);
		iRet = xuiTimeLineViewAddLayer(pWidget, sName, &iNewLayer);
		if ( (iRet == XUI_OK) && (iNewLayer >= 0) && (iLayer >= 0) && (iLayer + 1 < pData->iLayerCount) ) {
			iRet = xuiTimeLineViewMoveLayer(pWidget, iNewLayer, iLayer + 1);
			iNewLayer = iLayer + 1;
		}
		if ( (iRet == XUI_OK) && (iNewLayer >= 0) ) {
			iRet = __xuiTimeLineSetActiveLayer(pWidget, pData, iNewLayer);
		}
		break;
	case XUI_TIMELINE_MENU_LAYER_DELETE:
		if ( (pLayer != NULL) && (pData->iLayerCount > 1) ) {
			iRet = xuiTimeLineViewRemoveLayer(pWidget, iLayer);
			if ( iRet == XUI_OK ) {
				iRet = __xuiTimeLineSetActiveLayer(pWidget, pData, __xuiTimeLineClampInt(iLayer, 0, pData->iLayerCount - 1));
			}
		}
		break;
	case XUI_TIMELINE_MENU_LAYER_MOVE_UP:
		if ( (pLayer != NULL) && (iLayer > 0) ) {
			iRet = xuiTimeLineViewMoveLayer(pWidget, iLayer, iLayer - 1);
			if ( iRet == XUI_OK ) iRet = __xuiTimeLineSetActiveLayer(pWidget, pData, iLayer - 1);
		}
		break;
	case XUI_TIMELINE_MENU_LAYER_MOVE_DOWN:
		if ( (pLayer != NULL) && (iLayer + 1 < pData->iLayerCount) ) {
			iRet = xuiTimeLineViewMoveLayer(pWidget, iLayer, iLayer + 1);
			if ( iRet == XUI_OK ) iRet = __xuiTimeLineSetActiveLayer(pWidget, pData, iLayer + 1);
		}
		break;
	case XUI_TIMELINE_MENU_FRAME_INSERT:
		if ( bEditable ) iRet = xuiTimeLineViewSetFrame(pWidget, iLayer, iFrame, XUI_TIMELINE_FRAME_NORMAL, NULL);
		break;
	case XUI_TIMELINE_MENU_FRAME_KEY:
		if ( bEditable ) iRet = xuiTimeLineViewSetFrame(pWidget, iLayer, iFrame, XUI_TIMELINE_FRAME_KEY, NULL);
		break;
	case XUI_TIMELINE_MENU_FRAME_BLANK_KEY:
		if ( bEditable ) iRet = xuiTimeLineViewSetFrame(pWidget, iLayer, iFrame, XUI_TIMELINE_FRAME_BLANK_KEY, NULL);
		break;
	case XUI_TIMELINE_MENU_FRAME_CLEAR:
		if ( bEditable ) iRet = xuiTimeLineViewClearFrame(pWidget, iLayer, iFrame);
		break;
	case XUI_TIMELINE_MENU_SPAN_CREATE:
	case XUI_TIMELINE_MENU_SPAN_CREATE_FROM_SELECTION:
		if ( bEditable ) {
			bUseSelectionRange = (__xuiTimeLineFindSelection(pData, iLayer, iFrame) >= 0) &&
				__xuiTimeLineSelectionRangeForLayer(pData, iLayer, &iStart, &iEnd) &&
				(iEnd > iStart);
			if ( !bUseSelectionRange ) {
				iStart = iFrame;
				iEnd = __xuiTimeLineClampInt(iFrame + 5, 0, pData->iTotalFrames - 1);
			}
			iRet = xuiTimeLineViewAddSpan(pWidget, iLayer, iStart, iEnd, XUI_TIMELINE_SPAN_HOLD, "Span", NULL);
		}
		break;
	case XUI_TIMELINE_MENU_SPAN_CLEAR:
		if ( tContextHit.iSpanId > 0 ) iRet = xuiTimeLineViewRemoveSpan(pWidget, tContextHit.iSpanId);
		break;
	default:
		break;
	}
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return iRet;
	__xuiTimeLineNotifyContextCommand(pWidget, pData, iCommand, &tContextHit);
	return iRet;
}

static void __xuiTimeLineMenuSelect(xui_widget pMenu, int iIndex, int iValue, void* pUser)
{
	xui_widget pWidget;
	xui_timeline_view_data_t* pData;

	(void)pMenu;
	(void)iIndex;
	pWidget = (xui_widget)pUser;
	pData = __xuiTimeLineViewGetData(pWidget);
	(void)__xuiTimeLineRunContextCommand(pWidget, pData, iValue);
}

static int __xuiTimeLineKeyboardContextMenu(xui_widget pWidget, xui_timeline_view_data_t* pData)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_timeline_hit_t tHit = {0};
	xui_rect_t tViewport;
	xui_rect_t tWorld;
	xui_rect_t tAnchor;
	double fOffsetX;
	float fOffsetY;
	int iRet;
	if ( pData->iLayerCount <= 0 || xuiGetFocusWidget(pContext) != pWidget ) return XUI_OK;
	tHit.iType = XUI_TIMELINE_HIT_FRAME;
	tHit.iLayer = __xuiTimeLineClampInt(pData->iActiveLayer, 0, pData->iLayerCount - 1);
	tHit.iLayerId = pData->arrLayers[tHit.iLayer].iId;
	tHit.iFrame = __xuiTimeLineClampInt(pData->iCurrentFrame, 0, pData->iTotalFrames - 1);
	tHit.iSpanId = -1;
	tViewport = __xuiTimeLineViewportRect(pWidget, pData);
	if ( tViewport.fW <= 0 || tViewport.fH <= 0 ) return XUI_EVENT_DISPATCH_STOP;
	fOffsetX = __xuiTimeLineFrameOffset(pData, &fOffsetY);
	tHit.tRect = __xuiTimeLineCellRect(pData, tViewport, tHit.iLayer, tHit.iFrame, fOffsetX, fOffsetY);
	tAnchor = xuiInternalRectIntersect(tHit.tRect, tViewport);
	/* A partly visible cell already has an anchor. Oversized rows need not scroll on every open. */
	if ( tAnchor.fW <= 0 || tAnchor.fH <= 0 ) {
		const uint32_t iGeneration = pData->iInteractionGeneration;
		iRet = __xuiTimeLineEnsureFrameVisible(pWidget, pData, tHit.iLayer, tHit.iFrame);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ||
		     xuiGetFocusWidget(pContext) != pWidget || tHit.iLayer >= pData->iLayerCount ||
		     pData->arrLayers[tHit.iLayer].iId != tHit.iLayerId || pData->iActiveLayer != tHit.iLayer ||
		     pData->iCurrentFrame != tHit.iFrame ) return XUI_EVENT_DISPATCH_STOP;
		tViewport = __xuiTimeLineViewportRect(pWidget, pData);
		fOffsetX = __xuiTimeLineFrameOffset(pData, &fOffsetY);
		tHit.tRect = __xuiTimeLineCellRect(pData, tViewport, tHit.iLayer, tHit.iFrame, fOffsetX, fOffsetY);
		tAnchor = xuiInternalRectIntersect(tHit.tRect, tViewport);
	}
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tAnchor.fX += tWorld.fX;
	tAnchor.fY += tWorld.fY;
	tAnchor = xuiInternalRectIntersect(tAnchor,
		xuiInternalWidgetVisibleWorldRect(pData->pViewport, xuiWidgetGetWorldRect(pData->pViewport)));
	if ( tAnchor.fW <= 0 || tAnchor.fH <= 0 ) return XUI_EVENT_DISPATCH_STOP;
	iRet = __xuiTimeLineOpenContextMenuAt(pWidget, pData, &tHit,
		tAnchor.fX, tAnchor.fY + tAnchor.fH, 1);
	return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
}

static int __xuiTimeLineContextMenu(xui_widget pWidget, xui_timeline_view_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	xui_timeline_hit_t tHit;
	int iRet;
	uint32_t iGeneration;
	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) return XUI_OK;
	if ( pEvent->iKey == XUI_KEY_CONTEXT_MENU ) return __xuiTimeLineKeyboardContextMenu(pWidget, pData);
	pContext = xuiWidgetGetContext(pWidget);
	(void)__xuiTimeLineHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, &tHit);
	if ( __xuiTimeLineMenuForHit(pData, &tHit) == NULL ) return XUI_OK;
	iGeneration = pData->iInteractionGeneration;
	if ( tHit.iLayer >= 0 && tHit.iLayer < pData->iLayerCount ) {
		iRet = __xuiTimeLineSetActiveLayer(pWidget, pData, tHit.iLayer);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
	}
	if ( tHit.iFrame >= 0 && tHit.iFrame < pData->iTotalFrames ) {
		iRet = __xuiTimeLineSetCurrentFrameInternal(pWidget, pData, tHit.iFrame, XUI_TIMELINE_FRAME_INPUT);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
		if ( __xuiTimeLineFindSelection(pData, tHit.iLayer, tHit.iFrame) < 0 ) {
			int bChanged = __xuiTimeLineClearSelectionRaw(pData);
			bChanged |= __xuiTimeLineSelectFrameRaw(pData, tHit.iLayer, tHit.iFrame, 1);
			if ( bChanged ) {
				iRet = __xuiTimeLineSelectionNotify(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
				if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
			}
		}
	}
	iRet = __xuiTimeLineOpenContextMenuAt(pWidget, pData, &tHit, pEvent->fX, pEvent->fY, 0);
	if ( iRet != XUI_OK ) return iRet;
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiTimeLineKeyDown(xui_widget pWidget, xui_timeline_view_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	int iLayer;
	int iFrame;
	int iOldLayer;
	int iOldFrame;
	int iRet;
	int iRangeResult;
	int bShift;
	uint32_t iGeneration;
	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	if ( xuiGetFocusWidget(pContext) != pWidget ) return XUI_OK;
	iGeneration = pData->iInteractionGeneration;
	iLayer = (pData->iActiveLayer >= 0) ? pData->iActiveLayer : 0;
	iFrame = pData->iCurrentFrame;
	iOldLayer = iLayer;
	iOldFrame = iFrame;
	switch ( pEvent->iKey ) {
	case XUI_KEY_LEFT:
		iFrame = pData->iCurrentFrame - 1;
		break;
	case XUI_KEY_RIGHT:
		iFrame = pData->iCurrentFrame + 1;
		break;
	case XUI_KEY_HOME:
		iFrame = 0;
		break;
	case XUI_KEY_END:
		iFrame = pData->iTotalFrames - 1;
		break;
	case XUI_KEY_UP:
		if ( pData->iLayerCount == 0 ) return XUI_EVENT_DISPATCH_STOP;
		iLayer = iLayer - 1;
		break;
	case XUI_KEY_DOWN:
		if ( pData->iLayerCount == 0 ) return XUI_EVENT_DISPATCH_STOP;
		iLayer = iLayer + 1;
		break;
	default:
		return XUI_OK;
	}
	iFrame = __xuiTimeLineClampInt(iFrame, 0, pData->iTotalFrames - 1);
	if ( pData->iLayerCount > 0 ) iLayer = __xuiTimeLineClampInt(iLayer, 0, pData->iLayerCount - 1);
	bShift = (pEvent->iModifiers & XUI_MOD_SHIFT) != 0;
	if ( bShift && pData->iLayerCount > 0 ) {
		if ( pData->iAnchorLayer < 0 || pData->iAnchorFrame < 0 ) {
			pData->iAnchorLayer = __xuiTimeLineClampInt(iOldLayer, 0, pData->iLayerCount - 1);
			pData->iAnchorFrame = __xuiTimeLineClampInt(iOldFrame, 0, pData->iTotalFrames - 1);
		}
		if ( !__xuiTimeLineSelectionRangeFits(pData, NULL, 0, pData->iAnchorLayer,
		     pData->iAnchorFrame, iLayer, iFrame, 1) ) return XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( iFrame != pData->iCurrentFrame ) {
		iRet = __xuiTimeLineSetCurrentFrameInternal(pWidget, pData, iFrame, XUI_TIMELINE_FRAME_INPUT);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
	}
	if ( iLayer != pData->iActiveLayer && pData->iLayerCount > 0 ) {
		iRet = __xuiTimeLineSetActiveLayer(pWidget, pData, iLayer);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
	}
	if ( bShift && pData->iLayerCount > 0 && pData->iAnchorLayer >= 0 && pData->iAnchorFrame >= 0 ) {
		iRangeResult = __xuiTimeLineApplyRangeRaw(pData, pData->iAnchorLayer, pData->iAnchorFrame,
			pData->iActiveLayer, pData->iCurrentFrame, XUI_TIMELINE_RANGE_REPLACE);
		if ( iRangeResult < 0 ) return XUI_ERROR_OUT_OF_MEMORY;
		if ( iRangeResult ) {
			iRet = __xuiTimeLineSelectionNotify(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiTimeLineInteractionContinues(pContext, pWidget, pData, iGeneration) ) return XUI_EVENT_DISPATCH_STOP;
		}
	}
	iRet = __xuiTimeLineEnsureFrameVisible(pWidget, pData, pData->iActiveLayer, pData->iCurrentFrame);
	if ( iRet != XUI_OK ) return iRet;
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiTimeLineWheel(xui_widget pWidget, xui_timeline_view_data_t* pData, const xui_event_t* pEvent)
{
	xui_rect_t tWorld;
	double fOffsetX;
	float fOffsetY;
	float fLocalX;
	double fAnchorFrame;
	float fNewWidth;
	float fOldWidth;
	int iRet;
	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) return XUI_OK;
	if ( (pEvent->iModifiers & XUI_MOD_CTRL) == 0 ) {
		pData->iHoverLayer = -1;
		pData->iHoverFrame = -1;
		pData->iHoverSpanId = -1;
		return XUI_OK;
	}
	if ( pEvent->fWheelY == 0.0f ) return XUI_OK;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	fLocalX = pEvent->fX - tWorld.fX - pData->fLayerHeaderWidth;
	if ( fLocalX < 0.0f ) fLocalX = 0.0f;
	fOffsetX = __xuiTimeLineFrameOffset(pData, &fOffsetY);
	fAnchorFrame = (fOffsetX + fLocalX) / pData->fFrameWidth;
	fNewWidth = pData->fFrameWidth * ((pEvent->fWheelY > 0.0f) ? 1.12f : 0.88f);
	fNewWidth = __xuiTimeLineClampFloat(fNewWidth, pData->fMinFrameWidth, pData->fMaxFrameWidth);
	if ( fNewWidth == pData->fFrameWidth ) return XUI_EVENT_DISPATCH_STOP;
	if ( !__xuiTimeLineFrameExtentValid(pData->iTotalFrames, fNewWidth) ) return XUI_EVENT_DISPATCH_STOP;
	fOldWidth = pData->fFrameWidth;
	pData->fFrameWidth = fNewWidth;
	iRet = __xuiTimeLineUpdateContentSize(pWidget, pData);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetOffset(pData->pFrame, fAnchorFrame * pData->fFrameWidth - fLocalX, fOffsetY);
	if ( iRet != XUI_OK ) {
		pData->fFrameWidth = fOldWidth;
		(void)__xuiTimeLineUpdateContentSize(pWidget, pData);
		return iRet;
	}
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	iRet = __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiTimeLineQueryCursor(xui_widget pWidget, int iX, int iY, void* pUser)
{
	xui_timeline_view_data_t* pData;
	xui_timeline_hit_t tHit;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) return XUI_CURSOR_NOT_ALLOWED;
	pData = (xui_timeline_view_data_t*)pUser;
	if ( pData == NULL ) pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_CURSOR_ARROW;
	if ( pData->bDraggingPlayhead ) return XUI_CURSOR_RESIZE_EW;
	if ( __xuiTimeLineHitWorld(pWidget, pData, (float)iX, (float)iY, &tHit) == XUI_OK &&
	     tHit.iType == XUI_TIMELINE_HIT_PLAYHEAD ) return XUI_CURSOR_RESIZE_EW;
	return XUI_CURSOR_ARROW;
}

static int __xuiTimeLineEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_timeline_view_data_t* pData;
	(void)pUser;
	pData = __xuiTimeLineViewGetData(pWidget);
	if ( (pData == NULL) || (pEvent == NULL) ) return XUI_OK;
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_MOVE:
	case XUI_EVENT_POINTER_DOWN:
	case XUI_EVENT_POINTER_UP:
	case XUI_EVENT_POINTER_DOUBLE_CLICK:
	case XUI_EVENT_CONTEXT_MENU:
	case XUI_EVENT_KEY_DOWN:
	case XUI_EVENT_POINTER_WHEEL:
		if ( !__xuiTimeLineCanInteract(pWidget) ) {
			if ( pData->tPointerOwner.bActive ) {
				int iRet = __xuiTimeLineCancelInteraction(pWidget, pData);
				if ( iRet != XUI_OK ) return iRet;
				return __xuiTimeLineInvalidate(pWidget, pData,
					XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			}
			return XUI_OK;
		}
		break;
	default:
		break;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_MOVE:
		return __xuiTimeLinePointerMove(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_LEAVE:
		if ( !pData->bDraggingSelection && !pData->bDraggingPlayhead ) {
			pData->iHoverLayer = -1;
			pData->iHoverFrame = -1;
			pData->iHoverSpanId = -1;
			(void)__xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
		return XUI_OK;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( !xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) ) {
			return XUI_OK;
		}
		pData->bDraggingPlayhead = 0;
		__xuiTimeLineResetDragSelection(pData);
		return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	case XUI_EVENT_POINTER_DOWN:
		return __xuiTimeLinePointerDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_UP:
		return __xuiTimeLinePointerUp(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_DOUBLE_CLICK:
		return __xuiTimeLineDoubleClick(pWidget, pData, pEvent);
	case XUI_EVENT_CONTEXT_MENU:
		return __xuiTimeLineContextMenu(pWidget, pData, pEvent);
	case XUI_EVENT_KEY_DOWN:
		return __xuiTimeLineKeyDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_WHEEL:
		return __xuiTimeLineWheel(pWidget, pData, pEvent);
	case XUI_EVENT_FOCUS:
	case XUI_EVENT_BLUR:
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( !__xuiTimeLineCanInteract(pWidget) ) {
			int iRet = __xuiTimeLineCancelInteraction(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
		}
		return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	case XUI_EVENT_BOUNDS_CHANGED:
		(void)__xuiTimeLineUpdateContentSize(pWidget, pData);
		return XUI_OK;
	default:
		return XUI_OK;
	}
}

static int __xuiTimeLineOffsetChanged(xui_widget pWidget, xui_timeline_view_data_t* pData)
{
	pData->iHoverLayer = -1;
	pData->iHoverFrame = -1;
	pData->iHoverSpanId = -1;
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static void __xuiTimeLineFrameChanged(xui_widget pFrame, float fOffsetX, float fOffsetY, void* pUser)
{
	xui_widget pWidget = (xui_widget)pUser;
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	(void)pFrame;
	(void)fOffsetX;
	(void)fOffsetY;
	if ( pData != NULL ) (void)__xuiTimeLineOffsetChanged(pWidget, pData);
}

static int __xuiTimeLineSyncOffset(xui_context pContext, xui_widget pWidget, xui_timeline_view_data_t* pData,
	float fOldX, float fOldY, int iResult)
{
	float fNewX;
	float fNewY;
	if ( iResult != XUI_OK || !__xuiTimeLineAlive(pContext, pWidget, pData) ) return iResult;
	__xuiTimeLineScrollOffset(pData, &fNewX, &fNewY);
	/* Programmatic ScrollFrame changes do not notify the owner. */
	if ( fOldX != fNewX || fOldY != fNewY ) return __xuiTimeLineOffsetChanged(pWidget, pData);
	return XUI_OK;
}

static int __xuiTimeLineAccessibleCount(xui_widget pWidget, void* pUser)
{
	const xui_timeline_view_data_t* pData = pUser;
	(void)pWidget;
	return 1 + pData->iLayerCount + (__xuiTimeLineAccessibleCellId(pData) != 0);
}

static int __xuiTimeLineAccessibleFocus(xui_widget pWidget, uint64_t* pId, void* pUser)
{
	uint64_t iCell = __xuiTimeLineAccessibleCellId(pUser);
	*pId = iCell != 0 && xuiGetFocusWidget(pWidget->pContext) == pWidget ? iCell : 1;
	return XUI_OK;
}

static int __xuiTimeLineAccessibleGet(xui_widget pWidget, int iIndex, xui_accessible_node_t* pNode, void* pUser)
{
	xui_timeline_view_data_t* pData = pUser;
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	uint64_t iCell = __xuiTimeLineAccessibleCellId(pData);
	if ( iIndex == 0 ) {
		pNode->iId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_LIST;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget);
		if ( pNode->sName == NULL ) pNode->sName = "Timeline";
		pNode->tBounds = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
		pNode->iRowCount = pData->iLayerCount;
		pNode->tRange = __xuiTimeLineAccessibleRange(pData->iCurrentFrame, pData->iTotalFrames);
		pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE);
	} else {
		int bCell = iCell != 0 && iIndex == pData->iLayerCount + 1;
		int iRow = bCell ? pData->iActiveLayer : iIndex - 1;
		if ( iRow < 0 || iRow >= pData->iLayerCount ) return XUI_ERROR_INVALID_ARGUMENT;
		const char* sTrack = pData->arrLayers[iRow].sName;
		if ( !*sTrack ) sTrack = "Track";
		uint64_t iTrack = __xuiTimeLineAccessibleTrackId(pData, iRow);
		float fY;
		pNode->iRow = iRow;
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW);
		if ( bCell ) {
			double fX = __xuiTimeLineFrameOffset(pData, &fY);
			xui_rect_t tViewport = __xuiTimeLineViewportRect(pWidget, pData);
			xui_rect_t tCell = __xuiTimeLineCellRect(pData, tViewport, iRow, pData->iCurrentFrame, fX, fY);
			tCell.fX += tWorld.fX;
			tCell.fY += tWorld.fY;
			pNode->tBounds = xuiInternalRectIntersect(tCell,
				xuiInternalWidgetVisibleWorldRect(pData->pViewport, xuiWidgetGetWorldRect(pData->pViewport)));
			pNode->iId = iCell;
			pNode->iParentId = iTrack;
			pNode->iRole = XUI_ACCESSIBLE_ROLE_TEXT;
			pNode->iColumn = pData->iCurrentFrame;
			snprintf(pData->sAccessibleCellName, sizeof(pData->sAccessibleCellName), "%s, frame %d",
				sTrack, pData->iCurrentFrame + 1);
			pNode->sName = pData->sAccessibleCellName;
			pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
			if ( xuiGetFocusWidget(pWidget->pContext) == pWidget ) pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		} else {
			__xuiTimeLineScrollOffset(pData, NULL, &fY);
			xui_rect_t tHeader = __xuiTimeLineLayerRect(pWidget, pData);
			tHeader.fX += tWorld.fX;
			tHeader.fY += tWorld.fY;
			xui_rect_t tRow = xuiInternalSnapRect((xui_rect_t){
				tHeader.fX, tHeader.fY + __xuiTimeLineLayerTop(pData, iRow) - fY,
				tHeader.fW, __xuiTimeLineLayerHeight(pData, iRow)});
			pNode->tBounds = xuiInternalRectIntersect(tRow, xuiInternalWidgetVisibleWorldRect(pWidget, tHeader));
			pNode->iId = iTrack;
			pNode->iParentId = 1;
			pNode->iRole = XUI_ACCESSIBLE_ROLE_LIST_ITEM;
			pNode->sName = sTrack;
			pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
			if ( iRow == pData->iActiveLayer ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
			pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION);
		}
	}
	if ( pNode->tBounds.fW <= 0 || pNode->tBounds.fH <= 0 ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	return XUI_OK;
}

static int __xuiTimeLineAccessibleTrackIndex(const xui_timeline_view_data_t* pData, uint64_t iId)
{
	uint32_t iSlot = (uint32_t)iId;
	if ( (iId >> 32) != pData->iAccessibleTrackEpoch || iSlot < 2u || iSlot - 1u > INT32_MAX ) return -1;
	return __xuiTimeLineFindLayerId(pData, (int)(iSlot - 1u));
}

static int __xuiTimeLineAccessibleSeek(xui_widget pWidget, xui_timeline_view_data_t* pData,
	const xui_accessible_value_t* pValue)
{
	if ( pValue == NULL || pValue->iSize < sizeof(*pValue) || pValue->iType != XUI_ACCESSIBLE_VALUE_NUMBER )
		return XUI_ERROR_INVALID_ARGUMENT;
	const double fFrame = pValue->fNumber;
	if ( !(fFrame >= 1 && fFrame <= pData->iTotalFrames) || fFrame != floor(fFrame) )
		return XUI_ERROR_INVALID_ARGUMENT;
	const int iFrame = (int)fFrame - 1;
	if ( iFrame == pData->iCurrentFrame ) return XUI_OK;
	xui_context pContext = pWidget->pContext;
	uint64_t iProviderGeneration = pWidget->iAccessibleProviderGeneration;
	int iRet = __xuiTimeLineSetCurrentFrameInternal(pWidget, pData, iFrame, XUI_TIMELINE_FRAME_ACCESSIBLE);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ||
	     pWidget->iAccessibleProviderGeneration != iProviderGeneration ) return XUI_ERROR_NOT_FOUND;
	if ( !xuiInternalAccessibilityCanAct(pWidget) || iFrame != pData->iCurrentFrame ) return XUI_ERROR_INVALID_STATE;
	iRet = __xuiTimeLineEnsureFrameVisible(pWidget, pData, pData->iActiveLayer, iFrame);
	if ( iRet == XUI_OK && (!__xuiTimeLineAlive(pContext, pWidget, pData) ||
	     pWidget->iAccessibleProviderGeneration != iProviderGeneration) ) return XUI_ERROR_NOT_FOUND;
	if ( iRet == XUI_OK && iFrame != pData->iCurrentFrame ) return XUI_ERROR_INVALID_STATE;
	return iRet;
}

static int __xuiTimeLineAccessibleAction(xui_widget pWidget, uint64_t iId, int iAction, const void* pPayload, void* pUser)
{
	xui_timeline_view_data_t* pData = pUser;
	xui_context pContext = pWidget->pContext;
	int bRoot = iId <= 1;
	int bCell = iId != 0 && iId == __xuiTimeLineAccessibleCellId(pData);
	if ( bRoot && iAction == XUI_ACCESSIBLE_ACTION_SET_VALUE ) return __xuiTimeLineAccessibleSeek(pWidget, pData, pPayload);
	if ( bRoot || bCell ) {
		if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS ) {
			int iRet = xuiSetFocusWidget(pContext, pWidget);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ||
			     pWidget->onAccessibleGet != __xuiTimeLineAccessibleGet ||
			     (bCell && iId != __xuiTimeLineAccessibleCellId(pData)) ) return XUI_ERROR_NOT_FOUND;
			return xuiGetFocusWidget(pContext) == pWidget ? XUI_OK : XUI_ERROR_INVALID_STATE;
		}
		if ( bRoot || iAction != XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW ) return XUI_ERROR_UNSUPPORTED;
		int iRet = __xuiTimeLineEnsureFrameVisible(pWidget, pData, pData->iActiveLayer, pData->iCurrentFrame);
		if ( iRet == XUI_OK && (!__xuiTimeLineAlive(pContext, pWidget, pData) ||
		     pWidget->onAccessibleGet != __xuiTimeLineAccessibleGet ||
		     iId != __xuiTimeLineAccessibleCellId(pData)) ) return XUI_ERROR_NOT_FOUND;
		return iRet;
	}
	int iRow = __xuiTimeLineAccessibleTrackIndex(pData, iId);
	if ( iRow < 0 ) return XUI_ERROR_NOT_FOUND;
	int iRet;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION ) {
		iRet = __xuiTimeLineSetActiveLayer(pWidget, pData, iRow);
	} else if ( iAction == XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW ) {
		float fX, fY;
		__xuiTimeLineScrollOffset(pData, &fX, &fY);
		iRet = xuiScrollFrameEnsureRectVisible(pData->pFrame,
			(xui_rect_t){fX, __xuiTimeLineLayerTop(pData, iRow), 0, __xuiTimeLineLayerHeight(pData, iRow)});
		iRet = __xuiTimeLineSyncOffset(pContext, pWidget, pData, fX, fY, iRet);
	} else return XUI_ERROR_UNSUPPORTED;
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ||
	     pWidget->onAccessibleGet != __xuiTimeLineAccessibleGet ) return XUI_ERROR_NOT_FOUND;
	iRow = __xuiTimeLineAccessibleTrackIndex(pData, iId);
	if ( iRow < 0 ) return XUI_ERROR_NOT_FOUND;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION &&
	     (iRow != pData->iActiveLayer || !xuiInternalAccessibilityCanAct(pWidget)) ) return XUI_ERROR_INVALID_STATE;
	return XUI_OK;
}

static int __xuiTimeLineContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_timeline_view_data_t* pData;
	float fRows;
	(void)pWidget;
	pData = (xui_timeline_view_data_t*)pUser;
	if ( (pData == NULL) || (pSize == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	fRows = (float)((pData->iLayerCount > 0 && pData->iLayerCount < 8) ? pData->iLayerCount : 8);
	if ( fRows < 3.0f ) fRows = 3.0f;
	pSize->fX = xuiInternalSnapSize(pData->fLayerHeaderWidth + 360.0f);
	pSize->fY = xuiInternalSnapSize(pData->fRulerHeight + pData->fRowHeight * fRows + 12.0f);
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

static int __xuiTimeLinePrepare(xui_widget pWidget, void* pUser)
{
	xui_timeline_view_data_t* pData;
	xui_thickness_t tMargin;
	int iRet;
	pData = (xui_timeline_view_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) || (pData->pFrame == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	tMargin = (xui_thickness_t){pData->fLayerHeaderWidth, pData->fRulerHeight, 0.0f, 0.0f};
	iRet = xuiWidgetSetMargin(pData->pFrame, tMargin);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiTimeLineApplyFrameStyle(pWidget, pData);
}

static int __xuiTimeLineLayoutComplete(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	xui_timeline_view_data_t* pData;
	int iRet;
	(void)tContentRect;
	pData = (xui_timeline_view_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) || (pData->pFrame == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiTimeLineUpdateContentSize(pWidget, pData);
	return iRet;
}

static void __xuiTimeLineDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iMeasureContainment = XUI_MEASURE_CONTAIN_BOTH;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
}

static void __xuiTimeLineDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiTimeLineInitViewport(xui_widget pWidget, xui_timeline_view_data_t* pData)
{
	xui_cache_policy_t tPolicy;
	if ( (pWidget == NULL) || (pData == NULL) || (pData->pViewport == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(&tPolicy, 0, sizeof(tPolicy));
	tPolicy.iSize = sizeof(tPolicy);
	tPolicy.iPolicy = XUI_CACHE_POLICY_SELF;
	tPolicy.iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	tPolicy.iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	(void)xuiWidgetSetLayoutType(pData->pViewport, XUI_LAYOUT_MANUAL);
	(void)xuiWidgetSetFlowMode(pData->pViewport, XUI_FLOW_ABSOLUTE);
	(void)xuiWidgetSetFocusable(pData->pViewport, 0);
	(void)xuiWidgetSetTabStop(pData->pViewport, 0);
	(void)xuiWidgetSetCachePolicy(pData->pViewport, &tPolicy);
	return xuiWidgetSetCacheRenderCallback(pData->pViewport, __xuiTimeLineViewportRender, pWidget);
}

static int __xuiTimeLineCreateFrame(xui_widget pWidget, xui_timeline_view_data_t* pData)
{
	xui_scroll_frame_desc_t tFrameDesc;
	int iRet;
	memset(&tFrameDesc, 0, sizeof(tFrameDesc));
	tFrameDesc.iSize = sizeof(tFrameDesc);
	tFrameDesc.iPolicyX = XUI_SCROLLBAR_POLICY_AUTO;
	tFrameDesc.iPolicyY = XUI_SCROLLBAR_POLICY_AUTO;
	tFrameDesc.iScrollbarMode = pData->iScrollbarMode;
	tFrameDesc.iWheelAxis = XUI_WHEEL_AXIS_VERTICAL;
	tFrameDesc.iCornerMode = XUI_SCROLL_FRAME_CORNER_AUTO;
	tFrameDesc.bContentDragEnabled = 0;
	tFrameDesc.fScrollbarSize = 8.0f;
	tFrameDesc.fMinThumbSize = 18.0f;
	tFrameDesc.fWheelStep = pData->fRowHeight * 3.0f;
	tFrameDesc.iTrackColor = pData->tColors.iTrackColor;
	tFrameDesc.iThumbColor = pData->tColors.iThumbColor;
	tFrameDesc.iHoverColor = pData->tColors.iScrollbarHoverColor;
	tFrameDesc.iActiveColor = pData->tColors.iScrollbarActiveColor;
	tFrameDesc.iFocusColor = pData->tColors.iScrollbarFocusColor;
	tFrameDesc.iDisabledColor = pData->tColors.iScrollbarDisabledColor;
	iRet = xuiInternalScrollFrameCreatePart(pWidget,&pData->pFrame,&tFrameDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pData->pFrame,NULL);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return iRet;
	}
	(void)xuiWidgetSetFlowMode(pData->pFrame, XUI_FLOW_BLOCK);
	(void)xuiWidgetSetSizeMode(pData->pFrame, XUI_SIZE_FILL, XUI_SIZE_FILL);
	(void)xuiWidgetSetAlign(pData->pFrame, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	pData->pViewport = xuiScrollFrameGetViewportWidget(pData->pFrame);
	if ( pData->pViewport == NULL ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return XUI_ERROR_NOT_INITIALIZED;
	}
	iRet = xuiScrollFrameSetChange(pData->pFrame, __xuiTimeLineFrameChanged, pWidget);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineInitViewport(pWidget, pData);
	if ( iRet == XUI_OK ) iRet = __xuiTimeLineApplyFrameStyle(pWidget, pData);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		pData->pViewport = NULL;
	}
	return iRet;
}

static void __xuiTimeLineDestroyMenu(xui_widget pWidget,xui_widget* ppMenu)
{
	xui_widget pPopup;

	if ( (ppMenu == NULL) || (*ppMenu == NULL) ) return;
	pPopup = xuiMenuGetPopupWidget(*ppMenu);
	if ( pPopup != NULL ) {
		(void)xuiInternalWidgetDestroyPart(*ppMenu,pPopup);
	} else {
		(void)xuiInternalWidgetDestroyPart(pWidget,*ppMenu);
	}
	*ppMenu = NULL;
}

static int __xuiTimeLineInitMenus(xui_widget pWidget, xui_timeline_view_data_t* pData)
{
	xui_menu_desc_t tDesc;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pOwner = pWidget;
	tDesc.pFont = __xuiTimeLineResolveFont(pWidget, pData->pFont);
	iRet = xuiInternalMenuCreatePart(pWidget,&pData->pLayerMenu,&tDesc);
	if ( iRet == XUI_OK ) iRet = xuiMenuSetSelect(pData->pLayerMenu, __xuiTimeLineMenuSelect, pWidget);
	if ( iRet == XUI_OK ) iRet = xuiInternalMenuCreatePart(pWidget,&pData->pFrameMenu,&tDesc);
	if ( iRet == XUI_OK ) iRet = xuiMenuSetSelect(pData->pFrameMenu, __xuiTimeLineMenuSelect, pWidget);
	if ( iRet != XUI_OK ) {
		__xuiTimeLineDestroyMenu(pWidget,&pData->pLayerMenu);
		__xuiTimeLineDestroyMenu(pWidget,&pData->pFrameMenu);
	}
	return iRet;
}

static int __xuiTimeLineInitEvents(xui_widget pWidget)
{
	int iRet;
	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOUBLE_CLICK, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_CONTEXT_MENU, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_WHEEL, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BOUNDS_CHANGED, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiTimeLineEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiTimeLineEvent, NULL);
	return iRet;
}

static int __xuiTimeLineInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_timeline_view_data_t* pData;
	const xui_timeline_view_desc_t* pDesc;
	int iRet;
	(void)pUser;
	pData = (xui_timeline_view_data_t*)pTypeData;
	pDesc = (const xui_timeline_view_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiTimeLineDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiTimeLineDefaults(pData);
	__xuiTimeLineApplyDesc(pData, pDesc);
	(void)xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_OVERLAY);
	(void)xuiWidgetSetFlowMode(pWidget, XUI_FLOW_ABSOLUTE);
	(void)xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	(void)xuiWidgetSetFocusable(pWidget, 1);
	(void)xuiWidgetSetTabStop(pWidget, 1);
	(void)xuiWidgetSetPadding(pWidget, (xui_thickness_t){0.0f, 0.0f, 0.0f, 0.0f});
	iRet = __xuiTimeLineCreateFrame(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiTimeLineInitMenus(pWidget, pData);
	if ( iRet != XUI_OK ) {
		if ( pData->pFrame != NULL ) (void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		pData->pViewport = NULL;
		return iRet;
	}
	iRet = __xuiTimeLineInitEvents(pWidget);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAccessibilityProvider(pWidget,
		__xuiTimeLineAccessibleCount, __xuiTimeLineAccessibleGet, __xuiTimeLineAccessibleAction, pData);
	if ( iRet == XUI_OK ) iRet = xuiInternalAccessibilitySetFocusResolver(pWidget, __xuiTimeLineAccessibleFocus);
	if ( iRet != XUI_OK ) {
		__xuiTimeLineDestroyMenu(pWidget,&pData->pLayerMenu);
		__xuiTimeLineDestroyMenu(pWidget,&pData->pFrameMenu);
		if ( pData->pFrame != NULL ) (void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		pData->pViewport = NULL;
		return iRet;
	}
	return __xuiTimeLineUpdateContentSize(pWidget, pData);
}

static void __xuiTimeLineDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_timeline_view_data_t* pData;
	int i;
	(void)pUser;
	pData = (xui_timeline_view_data_t*)pTypeData;
	if ( pData != NULL ) {
		(void)xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget), pWidget,
			&pData->tPointerOwner);
		__xuiTimeLineDestroyMenu(pWidget,&pData->pLayerMenu);
		__xuiTimeLineDestroyMenu(pWidget,&pData->pFrameMenu);
		for ( i = 0; i < XUI_TIMELINE_MENU_TITLE_COUNT; ++i ) {
			xrtFree(pData->arrMenuTitle[i]);
			pData->arrMenuTitle[i] = NULL;
		}
		memset(pData, 0, sizeof(*pData));
	}
}

static xui_timeline_view_data_t* __xuiTimeLineViewGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;
	if ( !xuiInternalWidgetIsValid(pWidget) ) return NULL;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "timelineview");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) return NULL;
	return (xui_timeline_view_data_t*)xuiWidgetGetTypeData(pWidget);
}

XUI_API xui_widget_type xuiTimeLineViewGetType(xui_context pContext)
{
	xui_widget_type pType;
	xui_widget_type_desc_t tDesc;
	xui_layout_t tLayout;
	xui_cache_policy_t tPolicy;
	int iRet;
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "timelineview");
	if ( pType != NULL ) return pType;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "timelineview";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_timeline_view_data_t);
	tDesc.onInit = __xuiTimeLineInit;
	tDesc.onDestroy = __xuiTimeLineDestroy;
	tDesc.onContentMeasure = __xuiTimeLineContentMeasure;
	tDesc.onLayoutPrepare = __xuiTimeLinePrepare;
	tDesc.onLayoutComplete = __xuiTimeLineLayoutComplete;
	tDesc.onCacheRender = __xuiTimeLineCacheRender;
	tDesc.onQueryCursor = __xuiTimeLineQueryCursor;
	__xuiTimeLineDefaultLayout(&tLayout);
	__xuiTimeLineDefaultCachePolicy(&tPolicy);
	tDesc.tLayout = tLayout;
	tDesc.tCachePolicy = tPolicy;
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) return NULL;
	__xuiTimeLineRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiTimeLinePreparePaint;
	pType->onTraceOwnership = __xuiTimeLineTraceValues;
	pType->onDestroyReady = __xuiTimeLineDestroyReady;
	pType->onDestroyPrepare = __xuiTimeLineDestroyPrepare;
	    static const size_t fontOffsets[]={offsetof(xui_timeline_view_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;
    return pType;
}

XUI_API int xuiTimeLineViewCreate(xui_context pContext, xui_widget* ppWidget, const xui_timeline_view_desc_t* pDesc)
{
	xui_widget_type pType;
	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiTimeLineDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiTimeLineViewGetType(pContext);
	if ( pType == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API xui_widget xuiTimeLineViewGetFrameWidget(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->pFrame : NULL;
}

XUI_API xui_widget xuiTimeLineViewGetViewportWidget(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->pViewport : NULL;
}

XUI_API xui_scroll_model_t* xuiTimeLineViewGetModel(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL && pData->pFrame != NULL) ? xuiScrollFrameGetModel(pData->pFrame) : NULL;
}

XUI_API int xuiTimeLineViewGetScrollSnapshot(xui_widget pWidget, xui_scroll_model_t* pSnapshot)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL || pData->pFrame == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetScrollSnapshot(pData->pFrame, pSnapshot);
}

XUI_API int xuiTimeLineViewClear(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	int bSelectionChanged;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iLayerCount == 0 && pData->iFrameRecordCount == 0 &&
	     pData->iSpanCount == 0 && pData->iSelectionCount == 0 ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	bSelectionChanged = pData->iSelectionCount > 0;
	iRet = __xuiTimeLineCancelInteraction(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	xui_timeline_retirement_t tRetirement = {0};
	int iStatus = __xuiTimeLineBeginRetirement(pWidget, pData, &tRetirement);
	if ( iStatus != XUI_OK ) return iStatus;
	if ( __xuiTimeLineDestroyReady(pWidget, pData) != XUI_OK ) {
		__xuiTimeLineEndRetirementMutation(&tRetirement);
		return __xuiTimeLineFinishRetirement(&tRetirement, XUI_ERROR_BUSY);
	}
	__xuiTimeLineDetachValues(pData, &tRetirement.pRetired);
	pData->iLayerCount = 0;
	pData->iFrameRecordCount = 0;
	pData->iSpanCount = 0;
	pData->iSelectionCount = 0;
	pData->iDragBaseSelectionCount = 0;
	pData->iActiveLayer = -1;
	pData->iAnchorLayer = -1;
	pData->iAnchorFrame = -1;
	pData->iHoverLayer = -1;
	pData->iHoverFrame = -1;
	pData->iHoverSpanId = -1;
	__xuiTimeLineResetDragSelection(pData);
	pData->iNextLayerId = 1;
	pData->iNextSpanId = 1;
	uint64_t iOldTrackBase = (uint64_t)pData->iAccessibleTrackEpoch++ << 32;
	pData->iChangeCount++;
	__xuiTimeLineEndRetirementMutation(&tRetirement);
	__xuiTimeLineAccessibleCursorChanged(pWidget, pData, 1);
	__xuiTimeLineAccessibleRetire(pWidget, iOldTrackBase + 2, iOldTrackBase + UINT32_MAX);
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return __xuiTimeLineFinishRetirement(&tRetirement, XUI_OK);
	iRet = __xuiTimeLineUpdateContentSize(pWidget, pData);
	if ( iRet != XUI_OK ) return __xuiTimeLineFinishRetirement(&tRetirement, iRet);
	if ( bSelectionChanged ) {
		iRet = __xuiTimeLineSelectionNotify(pWidget, pData);
		if ( iRet != XUI_OK || !__xuiTimeLineAlive(pContext, pWidget, pData) ) return __xuiTimeLineFinishRetirement(&tRetirement, iRet);
	}
	return __xuiTimeLineFinishRetirement(&tRetirement, __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API int xuiTimeLineViewSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pFont == pData->pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,true,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	iRet = __xuiTimeLineSyncMenuFonts(pData, __xuiTimeLineResolveFont(pWidget, pFont));
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	return xuiInternalFontSlotEnd(&fontUpdate,true,__xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API xui_font xuiTimeLineViewGetFont(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return pData == NULL ? NULL : (pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget)));
}

XUI_API int xuiTimeLineViewSetFrameCount(xui_widget pWidget, int iFrameCount)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	xui_timeline_current_frame_changed_proc onCurrentChanged;
	int iOldFrameCount;
	int iOldCurrentFrame;
	int iOldFrameRecordCount;
	int iOldSpanCount;
	int iOldSelectionCount;
	int iRet;
	int i;
	if ( (pData == NULL) || !__xuiTimeLineFrameExtentValid(iFrameCount, pData->fFrameWidth) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iTotalFrames == iFrameCount ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	iRet = __xuiTimeLineCancelInteraction(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	iOldFrameCount = pData->iTotalFrames;
	iOldCurrentFrame = pData->iCurrentFrame;
	iOldFrameRecordCount = pData->iFrameRecordCount;
	iOldSpanCount = pData->iSpanCount;
	iOldSelectionCount = pData->iSelectionCount;
	pData->iTotalFrames = iFrameCount;
	iRet = __xuiTimeLineUpdateContentSize(pWidget, pData);
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return iRet;
	if ( iRet != XUI_OK ) {
		pData->iTotalFrames = iOldFrameCount;
		(void)__xuiTimeLineUpdateContentSize(pWidget, pData);
		return iRet;
	}
	/* Scroll notifications may modify the timeline. Read the value slots only
	 * after returning to the current model. */
	if ( pData->iTotalFrames != iFrameCount ) return XUI_OK;
	xui_timeline_retirement_t tRetirement = {0};
	int iStatus = __xuiTimeLineBeginRetirement(pWidget, pData, &tRetirement);
	xui_timeline_values_t* pValues = pData->pValues;
	if ( iStatus == XUI_OK && pValues != NULL ) {
		for ( int i = 0; i < pData->iFrameRecordCount; ++i ) {
			if ( pData->arrFrames[i].iFrame >= iFrameCount && !__xuiTimeLineValueReady(pValues->arrFrames[i]) ) {
				iStatus = XUI_ERROR_BUSY;
				break;
			}
		}
		for ( int i = 0; iStatus == XUI_OK && i < pData->iSpanCount; ++i ) {
			if ( pData->arrSpans[i].iStartFrame >= iFrameCount && !__xuiTimeLineValueReady(pValues->arrSpans[i]) ) {
				iStatus = XUI_ERROR_BUSY;
				break;
			}
		}
	}
	if ( iStatus != XUI_OK ) {
		if ( tRetirement.tCall.pSelf != NULL ) __xuiTimeLineEndRetirementMutation(&tRetirement);
		pData->iTotalFrames = iOldFrameCount;
		(void)__xuiTimeLineUpdateContentSize(pWidget, pData);
		return __xuiTimeLineFinishRetirement(&tRetirement, iStatus);
	}
	const int iBeforeClamp = pData->iCurrentFrame;
	pData->iCurrentFrame = __xuiTimeLineClampInt(iBeforeClamp, 0, pData->iTotalFrames - 1);
	for ( i = 0; i < pData->iFrameRecordCount; ) {
		if ( pData->arrFrames[i].iFrame >= pData->iTotalFrames ) {
			pData->arrFrames[i] = pData->arrFrames[--pData->iFrameRecordCount];
			if ( pValues != NULL ) __xuiTimeLineRemoveValue(pValues->arrFrames, i, pData->iFrameRecordCount, &tRetirement);
		}
		else i++;
	}
	for ( i = 0; i < pData->iSpanCount; ) {
		if ( pData->arrSpans[i].iStartFrame >= pData->iTotalFrames ) {
			pData->arrSpans[i] = pData->arrSpans[--pData->iSpanCount];
			if ( pValues != NULL ) __xuiTimeLineRemoveValue(pValues->arrSpans, i, pData->iSpanCount, &tRetirement);
			pData->arrSpanCustomColor[i] = pData->arrSpanCustomColor[pData->iSpanCount];
		}
		else {
			if ( pData->arrSpans[i].iEndFrame >= pData->iTotalFrames ) pData->arrSpans[i].iEndFrame = pData->iTotalFrames - 1;
			i++;
		}
	}
	for ( i = 0; i < pData->iSelectionCount; ) {
		if ( pData->arrSelection[i].iFrame >= pData->iTotalFrames ) pData->arrSelection[i] = pData->arrSelection[--pData->iSelectionCount];
		else i++;
	}
	if ( pData->iAnchorFrame >= pData->iTotalFrames ) pData->iAnchorFrame = pData->iTotalFrames - 1;
	if ( pData->iFrameRecordCount != iOldFrameRecordCount ) pData->iFrameChangeCount++;
	if ( pData->iSpanCount != iOldSpanCount ) pData->iSpanChangeCount++;
	if ( pData->iCurrentFrame != iOldCurrentFrame ) pData->iCurrentFrameChangeCount++;
	pData->iChangeCount++;
	__xuiTimeLineEndRetirementMutation(&tRetirement);
	__xuiTimeLineAccessibleRangeChanged(pWidget, pData, iBeforeClamp, iOldFrameCount);
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	__xuiTimeLineAccessibleCursorChanged(pWidget, pData, 0);
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return __xuiTimeLineFinishRetirement(&tRetirement, XUI_OK);
	if ( pData->iCurrentFrame != iOldCurrentFrame ) {
		onCurrentChanged = pData->onCurrentChanged;
		if ( onCurrentChanged != NULL ) {
			XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onCurrentChanged, xui_timeline_current_frame_changed_proc, pData->pCurrentChangedUser, pWidget, iOldCurrentFrame, pData->iCurrentFrame);
			if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return __xuiTimeLineFinishRetirement(&tRetirement, XUI_OK);
		}
	}
	if ( pData->iSelectionCount != iOldSelectionCount ) {
		iRet = __xuiTimeLineSelectionNotify(pWidget, pData);
		if ( iRet != XUI_OK || !__xuiTimeLineAlive(pContext, pWidget, pData) ) return __xuiTimeLineFinishRetirement(&tRetirement, iRet);
	}
	return __xuiTimeLineFinishRetirement(&tRetirement, __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API int xuiTimeLineViewGetFrameCount(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iTotalFrames : 0;
}

XUI_API int xuiTimeLineViewSetFrameRate(xui_widget pWidget, float fFrameRate)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( (pData == NULL) || !__xuiTimeLineMetricValid(fFrameRate) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fFrameRate == fFrameRate ) return XUI_OK;
	pData->fFrameRate = fFrameRate;
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API float xuiTimeLineViewGetFrameRate(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->fFrameRate : 0.0f;
}

XUI_API int xuiTimeLineViewSetCurrentFrame(xui_widget pWidget, int iFrame)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	int iRet = __xuiTimeLineSetCurrentFrameInternal(pWidget, pData, iFrame, XUI_TIMELINE_FRAME_PROGRAM);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiTimeLineViewGetCurrentFrame(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iCurrentFrame : -1;
}

XUI_API int xuiTimeLineViewSetMetrics(xui_widget pWidget, float fLayerHeaderWidth, float fFrameWidth, float fRowHeight, float fRulerHeight)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	float fOldLayerHeaderWidth;
	float fOldFrameWidth;
	float fOldRowHeight;
	float fOldRulerHeight;
	float fNewFrameWidth;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (fLayerHeaderWidth != 0.0f && !__xuiTimeLineMetricValid(fLayerHeaderWidth)) ||
	     (fFrameWidth != 0.0f && !__xuiTimeLineMetricValid(fFrameWidth)) ||
	     (fRowHeight != 0.0f && !__xuiTimeLineMetricValid(fRowHeight)) ||
	     (fRulerHeight != 0.0f && !__xuiTimeLineMetricValid(fRulerHeight)) ) return XUI_ERROR_INVALID_ARGUMENT;
	fNewFrameWidth = (fFrameWidth > 0.0f) ?
		__xuiTimeLineClampFloat(fFrameWidth, pData->fMinFrameWidth, pData->fMaxFrameWidth) : pData->fFrameWidth;
	if ( !__xuiTimeLineFrameExtentValid(pData->iTotalFrames, fNewFrameWidth) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( fLayerHeaderWidth == 0.0f && fFrameWidth == 0.0f && fRowHeight == 0.0f && fRulerHeight == 0.0f ) return XUI_OK;
	fOldLayerHeaderWidth = pData->fLayerHeaderWidth;
	fOldFrameWidth = pData->fFrameWidth;
	fOldRowHeight = pData->fRowHeight;
	fOldRulerHeight = pData->fRulerHeight;
	if ( fLayerHeaderWidth > 0.0f ) pData->fLayerHeaderWidth = fLayerHeaderWidth;
	pData->fFrameWidth = fNewFrameWidth;
	if ( fRowHeight > 0.0f ) pData->fRowHeight = fRowHeight;
	if ( fRulerHeight > 0.0f ) pData->fRulerHeight = fRulerHeight;
	if ( pData->fLayerHeaderWidth == fOldLayerHeaderWidth && pData->fFrameWidth == fOldFrameWidth &&
	     pData->fRowHeight == fOldRowHeight && pData->fRulerHeight == fOldRulerHeight ) return XUI_OK;
	iRet = __xuiTimeLineUpdateContentSize(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->fLayerHeaderWidth = fOldLayerHeaderWidth;
		pData->fFrameWidth = fOldFrameWidth;
		pData->fRowHeight = fOldRowHeight;
		pData->fRulerHeight = fOldRulerHeight;
		(void)__xuiTimeLineUpdateContentSize(pWidget, pData);
		return iRet;
	}
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewGetMetrics(xui_widget pWidget, float* pLayerHeaderWidth, float* pFrameWidth, float* pRowHeight, float* pRulerHeight)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pLayerHeaderWidth != NULL ) *pLayerHeaderWidth = pData->fLayerHeaderWidth;
	if ( pFrameWidth != NULL ) *pFrameWidth = pData->fFrameWidth;
	if ( pRowHeight != NULL ) *pRowHeight = pData->fRowHeight;
	if ( pRulerHeight != NULL ) *pRulerHeight = pData->fRulerHeight;
	return XUI_OK;
}

XUI_API int xuiTimeLineViewSetFrameWidthRange(xui_widget pWidget, float fMinFrameWidth, float fMaxFrameWidth)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	float fOldMin;
	float fOldMax;
	float fNewWidth;
	int bWidthChanged;
	int iRet;
	if ( (pData == NULL) || !__xuiTimeLineMetricValid(fMinFrameWidth) ||
	     !__xuiTimeLineMetricValid(fMaxFrameWidth) || (fMaxFrameWidth < fMinFrameWidth) ) return XUI_ERROR_INVALID_ARGUMENT;
	fNewWidth = __xuiTimeLineClampFloat(pData->fFrameWidth, fMinFrameWidth, fMaxFrameWidth);
	if ( !__xuiTimeLineFrameExtentValid(pData->iTotalFrames, fNewWidth) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fMinFrameWidth == fMinFrameWidth && pData->fMaxFrameWidth == fMaxFrameWidth ) return XUI_OK;
	fOldMin = pData->fMinFrameWidth;
	fOldMax = pData->fMaxFrameWidth;
	bWidthChanged = pData->fFrameWidth != fNewWidth;
	pData->fMinFrameWidth = fMinFrameWidth;
	pData->fMaxFrameWidth = fMaxFrameWidth;
	iRet = xuiTimeLineViewSetFrameWidth(pWidget, fNewWidth);
	if ( iRet != XUI_OK ) {
		pData->fMinFrameWidth = fOldMin;
		pData->fMaxFrameWidth = fOldMax;
	}
	else if ( !bWidthChanged ) pData->iChangeCount++;
	return iRet;
}

XUI_API int xuiTimeLineViewGetFrameWidthRange(xui_widget pWidget, float* pMinFrameWidth, float* pMaxFrameWidth)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pMinFrameWidth != NULL ) *pMinFrameWidth = pData->fMinFrameWidth;
	if ( pMaxFrameWidth != NULL ) *pMaxFrameWidth = pData->fMaxFrameWidth;
	return XUI_OK;
}

XUI_API int xuiTimeLineViewSetFrameWidth(xui_widget pWidget, float fFrameWidth)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	float fOldWidth;
	float fNewWidth;
	int iRet;
	if ( (pData == NULL) || !__xuiTimeLineMetricValid(fFrameWidth) ) return XUI_ERROR_INVALID_ARGUMENT;
	fNewWidth = __xuiTimeLineClampFloat(fFrameWidth, pData->fMinFrameWidth, pData->fMaxFrameWidth);
	if ( !__xuiTimeLineFrameExtentValid(pData->iTotalFrames, fNewWidth) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fFrameWidth == fNewWidth ) return XUI_OK;
	fOldWidth = pData->fFrameWidth;
	pData->fFrameWidth = fNewWidth;
	iRet = __xuiTimeLineUpdateContentSize(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->fFrameWidth = fOldWidth;
		(void)__xuiTimeLineUpdateContentSize(pWidget, pData);
		return iRet;
	}
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API float xuiTimeLineViewGetFrameWidth(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->fFrameWidth : 0.0f;
}

XUI_API int xuiTimeLineViewSetFeatureFlags(xui_widget pWidget, int bShowVisibility, int bShowLock)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bShowVisibility = bShowVisibility ? 1 : 0;
	bShowLock = bShowLock ? 1 : 0;
	if ( pData->bShowVisibilityFeature == bShowVisibility && pData->bShowLockFeature == bShowLock ) return XUI_OK;
	pData->bShowVisibilityFeature = bShowVisibility;
	pData->bShowLockFeature = bShowLock;
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewGetFeatureFlags(xui_widget pWidget, int* pShowVisibility, int* pShowLock)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pShowVisibility != NULL ) *pShowVisibility = pData->bShowVisibilityFeature;
	if ( pShowLock != NULL ) *pShowLock = pData->bShowLockFeature;
	return XUI_OK;
}

XUI_API int xuiTimeLineViewSetScrollbarMode(xui_widget pWidget, int iMode)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiTimeLineScrollbarModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iScrollbarMode == iMode ) return XUI_OK;
	iRet = (pData->pFrame != NULL) ? xuiScrollFrameSetScrollbarMode(pData->pFrame, iMode) : XUI_OK;
	if ( iRet != XUI_OK ) return iRet;
	pData->iScrollbarMode = iMode;
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewGetScrollbarMode(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iScrollbarMode : XUI_SCROLLBAR_MODE_COMPACT;
}

XUI_API int xuiTimeLineViewAddLayer(xui_widget pWidget, const char* sName, int* pLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_timeline_layer_t* pNew;
	int iOldActiveLayer;
	int iOldNextLayerId;
	int iRet;
	int iLayer;
	if ( pLayer != NULL ) *pLayer = -1;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiTimeLineHeightExtentValid(pData, -1, 0.0f) ||
	     (double)__xuiTimeLineContentHeight(pData) + (double)pData->fRowHeight > (double)XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iLayerCount >= XUI_TIMELINE_LAYER_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
	iOldActiveLayer = pData->iActiveLayer;
	iOldNextLayerId = pData->iNextLayerId;
	iLayer = pData->iLayerCount++;
	pNew = &pData->arrLayers[iLayer];
	memset(pNew, 0, sizeof(*pNew));
	pNew->iId = pData->iNextLayerId++;
	__xuiTimeLineCopy(pNew->sName, XUI_TIMELINE_NAME_CAPACITY, (sName != NULL) ? sName : "Layer");
	pNew->bVisible = 1;
	pNew->bLocked = 0;
	pNew->bSelected = (pData->iActiveLayer < 0);
	pNew->fHeight = pData->fRowHeight;
	pNew->iColor = XUI_COLOR_RGBA(74, 144, 226, 255);
	pData->arrLayerCustomColor[iLayer] = 0;
	if ( pData->iActiveLayer < 0 ) pData->iActiveLayer = iLayer;
	iRet = __xuiTimeLineUpdateContentSize(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->iLayerCount--;
		pData->iActiveLayer = iOldActiveLayer;
		pData->iNextLayerId = iOldNextLayerId;
		memset(&pData->arrLayers[iLayer], 0, sizeof(pData->arrLayers[iLayer]));
		return iRet;
	}
	if ( pLayer != NULL ) *pLayer = iLayer;
	pData->iLayerChangeCount++;
	pData->iChangeCount++;
	__xuiTimeLineAccessibleCursorChanged(pWidget, pData, 1);
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewRemoveLayer(xui_widget pWidget, int iLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	int iOldFrameRecordCount;
	int iOldSpanCount;
	int bSelectionChanged;
	int iRet;
	int i;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	iOldFrameRecordCount = pData->iFrameRecordCount;
	iOldSpanCount = pData->iSpanCount;
	bSelectionChanged = 0;
	iRet = __xuiTimeLineCancelInteraction(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	xui_timeline_retirement_t tRetirement = {0};
	int iStatus = __xuiTimeLineBeginRetirement(pWidget, pData, &tRetirement);
	if ( iStatus != XUI_OK ) return iStatus;
	xui_timeline_values_t* pValues = pData->pValues;
	if ( pValues != NULL ) {
		if ( !__xuiTimeLineValueReady(pValues->arrLayers[iLayer]) ) {
			__xuiTimeLineEndRetirementMutation(&tRetirement);
			return __xuiTimeLineFinishRetirement(&tRetirement, XUI_ERROR_BUSY);
		}
		for ( int i = 0; i < pData->iFrameRecordCount; ++i ) {
			if ( pData->arrFrames[i].iLayer == iLayer && !__xuiTimeLineValueReady(pValues->arrFrames[i]) ) {
				__xuiTimeLineEndRetirementMutation(&tRetirement);
				return __xuiTimeLineFinishRetirement(&tRetirement, XUI_ERROR_BUSY);
			}
		}
		for ( int i = 0; i < pData->iSpanCount; ++i ) {
			if ( pData->arrSpans[i].iLayer == iLayer && !__xuiTimeLineValueReady(pValues->arrSpans[i]) ) {
				__xuiTimeLineEndRetirementMutation(&tRetirement);
				return __xuiTimeLineFinishRetirement(&tRetirement, XUI_ERROR_BUSY);
			}
		}
		__xuiTimeLineRetireSlot(&pValues->arrLayers[iLayer], &tRetirement.pRetired);
	}
	uint64_t iRetiredTrack = __xuiTimeLineAccessibleTrackId(pData, iLayer);
	for ( i = 0; i < pData->iFrameRecordCount; ) {
		if ( pData->arrFrames[i].iLayer == iLayer ) {
			pData->arrFrames[i] = pData->arrFrames[--pData->iFrameRecordCount];
			if ( pValues != NULL ) __xuiTimeLineRemoveValue(pValues->arrFrames, i, pData->iFrameRecordCount, &tRetirement);
		}
		else {
			if ( pData->arrFrames[i].iLayer > iLayer ) pData->arrFrames[i].iLayer--;
			i++;
		}
	}
	for ( i = 0; i < pData->iSpanCount; ) {
		if ( pData->arrSpans[i].iLayer == iLayer ) {
			pData->arrSpans[i] = pData->arrSpans[--pData->iSpanCount];
			if ( pValues != NULL ) __xuiTimeLineRemoveValue(pValues->arrSpans, i, pData->iSpanCount, &tRetirement);
			pData->arrSpanCustomColor[i] = pData->arrSpanCustomColor[pData->iSpanCount];
		}
		else {
			if ( pData->arrSpans[i].iLayer > iLayer ) pData->arrSpans[i].iLayer--;
			i++;
		}
	}
	for ( i = 0; i < pData->iSelectionCount; ) {
		if ( pData->arrSelection[i].iLayer == iLayer ) {
			pData->arrSelection[i] = pData->arrSelection[--pData->iSelectionCount];
			bSelectionChanged = 1;
		}
		else {
			if ( pData->arrSelection[i].iLayer > iLayer ) {
				pData->arrSelection[i].iLayer--;
				bSelectionChanged = 1;
			}
			i++;
		}
	}
	for ( i = iLayer; i < pData->iLayerCount - 1; i++ ) {
		pData->arrLayers[i] = pData->arrLayers[i + 1];
		if ( pValues != NULL ) pValues->arrLayers[i] = pValues->arrLayers[i + 1];
		pData->arrLayerCustomColor[i] = pData->arrLayerCustomColor[i + 1];
	}
	pData->iLayerCount--;
	if ( pValues != NULL ) pValues->arrLayers[pData->iLayerCount] = NULL;
	if ( pData->iActiveLayer == iLayer ) pData->iActiveLayer = __xuiTimeLineClampInt(iLayer, 0, pData->iLayerCount - 1);
	else if ( pData->iActiveLayer > iLayer ) pData->iActiveLayer--;
	if ( pData->iLayerCount <= 0 ) pData->iActiveLayer = -1;
	if ( pData->iAnchorLayer == iLayer ) {
		pData->iAnchorLayer = -1;
		pData->iAnchorFrame = -1;
	} else if ( pData->iAnchorLayer > iLayer ) {
		pData->iAnchorLayer--;
	}
	for ( i = 0; i < pData->iLayerCount; i++ ) pData->arrLayers[i].bSelected = (i == pData->iActiveLayer);
	if ( pData->iFrameRecordCount != iOldFrameRecordCount ) pData->iFrameChangeCount++;
	if ( pData->iSpanCount != iOldSpanCount ) pData->iSpanChangeCount++;
	pData->iLayerChangeCount++;
	pData->iChangeCount++;
	__xuiTimeLineEndRetirementMutation(&tRetirement);
	__xuiTimeLineAccessibleCursorChanged(pWidget, pData, 1);
	__xuiTimeLineAccessibleRetire(pWidget, iRetiredTrack, iRetiredTrack);
	if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return __xuiTimeLineFinishRetirement(&tRetirement, XUI_OK);
	iRet = __xuiTimeLineUpdateContentSize(pWidget, pData);
	if ( iRet != XUI_OK ) return __xuiTimeLineFinishRetirement(&tRetirement, iRet);
	if ( bSelectionChanged ) {
		iRet = __xuiTimeLineSelectionNotify(pWidget, pData);
		if ( iRet != XUI_OK || !__xuiTimeLineAlive(pContext, pWidget, pData) ) return __xuiTimeLineFinishRetirement(&tRetirement, iRet);
	}
	return __xuiTimeLineFinishRetirement(&tRetirement, __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API int xuiTimeLineViewMoveLayer(xui_widget pWidget, int iLayer, int iToLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_timeline_layer_t tMove;
	unsigned char bCustomColor;
	int iRet;
	int i;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) || (iToLayer < 0) || (iToLayer >= pData->iLayerCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iLayer == iToLayer ) return XUI_OK;
	iRet = __xuiTimeLineCancelInteraction(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	xui_timeline_values_t* pValues = pData->pValues;
	if ( pValues != NULL ) {
		xrtownershipscope tMutation = {0};
		if ( !xrtOwnershipMutationBegin(&tMutation) ) return XUI_ERROR_BUSY;
		xui_timeline_value_t* pMove = pValues->arrLayers[iLayer];
		if ( iLayer < iToLayer )
			memmove(&pValues->arrLayers[iLayer], &pValues->arrLayers[iLayer + 1],
				(size_t)(iToLayer - iLayer) * sizeof(pMove));
		else
			memmove(&pValues->arrLayers[iToLayer + 1], &pValues->arrLayers[iToLayer],
				(size_t)(iLayer - iToLayer) * sizeof(pMove));
		pValues->arrLayers[iToLayer] = pMove;
		if ( !xrtOwnershipScopeEnd(&tMutation) ) abort();
	}
	tMove = pData->arrLayers[iLayer];
	bCustomColor = pData->arrLayerCustomColor[iLayer];
	if ( iLayer < iToLayer ) {
		for ( i = iLayer; i < iToLayer; i++ ) {
			pData->arrLayers[i] = pData->arrLayers[i + 1];
			pData->arrLayerCustomColor[i] = pData->arrLayerCustomColor[i + 1];
		}
	} else {
		for ( i = iLayer; i > iToLayer; i-- ) {
			pData->arrLayers[i] = pData->arrLayers[i - 1];
			pData->arrLayerCustomColor[i] = pData->arrLayerCustomColor[i - 1];
		}
	}
	pData->arrLayers[iToLayer] = tMove;
	pData->arrLayerCustomColor[iToLayer] = bCustomColor;
#define XUI_TIMELINE_REMAP_LAYER(v) do { if ((v) == iLayer) (v) = iToLayer; else if (iLayer < iToLayer && (v) > iLayer && (v) <= iToLayer) (v)--; else if (iToLayer < iLayer && (v) >= iToLayer && (v) < iLayer) (v)++; } while (0)
	for ( i = 0; i < pData->iFrameRecordCount; i++ ) XUI_TIMELINE_REMAP_LAYER(pData->arrFrames[i].iLayer);
	for ( i = 0; i < pData->iSpanCount; i++ ) XUI_TIMELINE_REMAP_LAYER(pData->arrSpans[i].iLayer);
	for ( i = 0; i < pData->iSelectionCount; i++ ) XUI_TIMELINE_REMAP_LAYER(pData->arrSelection[i].iLayer);
	XUI_TIMELINE_REMAP_LAYER(pData->iActiveLayer);
	XUI_TIMELINE_REMAP_LAYER(pData->iAnchorLayer);
#undef XUI_TIMELINE_REMAP_LAYER
	pData->iLayerChangeCount++;
	pData->iChangeCount++;
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewGetLayerCount(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iLayerCount : 0;
}

XUI_API int xuiTimeLineViewGetLayer(xui_widget pWidget, int iLayer, xui_timeline_layer_t* pLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( (pData == NULL) || (pLayer == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pLayer = pData->arrLayers[iLayer];
	return XUI_OK;
}

XUI_API int xuiTimeLineViewGetLayerDescriptor(xui_widget pWidget, int iLayer, xui_timeline_layer_desc_t* pLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL || pLayer == NULL || iLayer < 0 || iLayer >= pData->iLayerCount ) return XUI_ERROR_INVALID_ARGUMENT;
	const xui_timeline_layer_t* pSource = &pData->arrLayers[iLayer];
	*pLayer = (xui_timeline_layer_desc_t){
		.iId = pSource->iId, .sName = pSource->sName, .bVisible = pSource->bVisible,
		.bLocked = pSource->bLocked, .bSelected = pSource->bSelected,
		.fHeight = pSource->fHeight, .iColor = pSource->iColor
	};
	return XUI_OK;
}

XUI_API int xuiTimeLineViewSetLayerName(xui_widget pWidget, int iLayer, const char* sName)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	xui_timeline_layer_changing_proc onChanging;
	xui_timeline_layer_changed_proc onChanged;
	char sNewName[XUI_TIMELINE_NAME_CAPACITY];
	int iLayerId;
	int iGeneration;
	int bAllowed;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiTimeLineCopy(sNewName, sizeof(sNewName), sName);
	if ( strcmp(pData->arrLayers[iLayer].sName, sNewName) == 0 ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	iLayerId = pData->arrLayers[iLayer].iId;
	iGeneration = pData->iLayerChangeCount;
	onChanging = pData->onLayerChanging;
	if ( onChanging != NULL ) {
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onLayerChanging, xui_timeline_layer_changing_proc, pData->pLayerChangingUser, bAllowed, 0, pWidget, iLayer, XUI_TIMELINE_LAYER_CHANGE_NAME);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( !bAllowed || pData->iLayerChangeCount != iGeneration ) return XUI_OK;
		iLayer = __xuiTimeLineFindLayerId(pData, iLayerId);
		if ( iLayer < 0 ) return XUI_OK;
	}
	__xuiTimeLineCopy(pData->arrLayers[iLayer].sName, XUI_TIMELINE_NAME_CAPACITY, sNewName);
	pData->iLayerChangeCount++;
	pData->iChangeCount++;
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	onChanged = pData->onLayerChanged;
	if ( onChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onLayerChanged, xui_timeline_layer_changed_proc, pData->pLayerChangedUser, pWidget, iLayer, XUI_TIMELINE_LAYER_CHANGE_NAME);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API const char* xuiTimeLineViewGetLayerName(xui_widget pWidget, int iLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL && iLayer >= 0 && iLayer < pData->iLayerCount) ? pData->arrLayers[iLayer].sName : NULL;
}

XUI_API int xuiTimeLineViewSetLayerVisible(xui_widget pWidget, int iLayer, int bVisible)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	xui_timeline_layer_changing_proc onChanging;
	xui_timeline_layer_changed_proc onChanged;
	int iLayerId;
	int iGeneration;
	int bAllowed;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	bVisible = bVisible ? 1 : 0;
	if ( pData->arrLayers[iLayer].bVisible == bVisible ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	iLayerId = pData->arrLayers[iLayer].iId;
	iGeneration = pData->iLayerChangeCount;
	onChanging = pData->onLayerChanging;
	if ( onChanging != NULL ) {
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onLayerChanging, xui_timeline_layer_changing_proc, pData->pLayerChangingUser, bAllowed, 0, pWidget, iLayer, XUI_TIMELINE_LAYER_CHANGE_VISIBLE);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( !bAllowed || pData->iLayerChangeCount != iGeneration ) return XUI_OK;
		iLayer = __xuiTimeLineFindLayerId(pData, iLayerId);
		if ( iLayer < 0 ) return XUI_OK;
	}
	pData->arrLayers[iLayer].bVisible = bVisible;
	pData->iLayerChangeCount++;
	pData->iChangeCount++;
	onChanged = pData->onLayerChanged;
	if ( onChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onLayerChanged, xui_timeline_layer_changed_proc, pData->pLayerChangedUser, pWidget, iLayer, XUI_TIMELINE_LAYER_CHANGE_VISIBLE);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewGetLayerVisible(xui_widget pWidget, int iLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL && iLayer >= 0 && iLayer < pData->iLayerCount) ? pData->arrLayers[iLayer].bVisible : 0;
}

XUI_API int xuiTimeLineViewSetLayerLocked(xui_widget pWidget, int iLayer, int bLocked)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	xui_timeline_layer_changing_proc onChanging;
	xui_timeline_layer_changed_proc onChanged;
	int iLayerId;
	int iGeneration;
	int bAllowed;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	bLocked = bLocked ? 1 : 0;
	if ( pData->arrLayers[iLayer].bLocked == bLocked ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	iLayerId = pData->arrLayers[iLayer].iId;
	iGeneration = pData->iLayerChangeCount;
	onChanging = pData->onLayerChanging;
	if ( onChanging != NULL ) {
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onLayerChanging, xui_timeline_layer_changing_proc, pData->pLayerChangingUser, bAllowed, 0, pWidget, iLayer, XUI_TIMELINE_LAYER_CHANGE_LOCKED);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( !bAllowed || pData->iLayerChangeCount != iGeneration ) return XUI_OK;
		iLayer = __xuiTimeLineFindLayerId(pData, iLayerId);
		if ( iLayer < 0 ) return XUI_OK;
	}
	pData->arrLayers[iLayer].bLocked = bLocked;
	pData->iLayerChangeCount++;
	pData->iChangeCount++;
	onChanged = pData->onLayerChanged;
	if ( onChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onLayerChanged, xui_timeline_layer_changed_proc, pData->pLayerChangedUser, pWidget, iLayer, XUI_TIMELINE_LAYER_CHANGE_LOCKED);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewGetLayerLocked(xui_widget pWidget, int iLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL && iLayer >= 0 && iLayer < pData->iLayerCount) ? pData->arrLayers[iLayer].bLocked : 0;
}

XUI_API int xuiTimeLineViewSetLayerHeight(xui_widget pWidget, int iLayer, float fHeight)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	float fOldHeight;
	int iRet;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ||
	     !__xuiTimeLineMetricValid(fHeight) || !__xuiTimeLineHeightExtentValid(pData, iLayer, fHeight) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrLayers[iLayer].fHeight == fHeight ) return XUI_OK;
	fOldHeight = pData->arrLayers[iLayer].fHeight;
	pData->arrLayers[iLayer].fHeight = fHeight;
	iRet = __xuiTimeLineUpdateContentSize(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->arrLayers[iLayer].fHeight = fOldHeight;
		(void)__xuiTimeLineUpdateContentSize(pWidget, pData);
		return iRet;
	}
	pData->iLayerChangeCount++;
	__xuiTimeLineAccessibleQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API float xuiTimeLineViewGetLayerHeight(xui_widget pWidget, int iLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL && iLayer >= 0 && iLayer < pData->iLayerCount) ? __xuiTimeLineLayerHeight(pData, iLayer) : 0.0f;
}

XUI_API int xuiTimeLineViewSetLayerColor(xui_widget pWidget, int iLayer, uint32_t iColor)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrLayers[iLayer].iColor == iColor && pData->arrLayerCustomColor[iLayer] ) return XUI_OK;
	pData->arrLayers[iLayer].iColor = iColor;
	pData->arrLayerCustomColor[iLayer] = 1;
	pData->iLayerChangeCount++;
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API uint32_t xuiTimeLineViewGetLayerColor(xui_widget pWidget, int iLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL && iLayer >= 0 && iLayer < pData->iLayerCount) ? pData->arrLayers[iLayer].iColor : 0;
}

XUI_API int xuiTimeLineViewSetLayerUserData(xui_widget pWidget, int iLayer, void* pUser)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrLayers[iLayer].pUser == pUser ) return XUI_OK;
	pData->arrLayers[iLayer].pUser = pUser;
	pData->iLayerChangeCount++;
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API void* xuiTimeLineViewGetLayerUserData(xui_widget pWidget, int iLayer)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL && iLayer >= 0 && iLayer < pData->iLayerCount) ? pData->arrLayers[iLayer].pUser : NULL;
}

XUI_API int xuiTimeLineViewSetFrame(xui_widget pWidget, int iLayer, int iFrame, int iType, void* pUser)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	xui_timeline_frame_changing_proc onChanging;
	xui_timeline_frame_changed_proc onChanged;
	int iIndex;
	int iOldType;
	int iLayerId;
	int iLayerGeneration;
	int iFrameGeneration;
	int bAllowed;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ||
	     (iFrame < 0) || (iFrame >= pData->iTotalFrames) || !__xuiTimeLineFrameTypeValid(iType) ) return XUI_ERROR_INVALID_ARGUMENT;
	iType = __xuiTimeLineFrameTypeNormalize(iType);
	if ( iType == XUI_TIMELINE_FRAME_EMPTY ) return xuiTimeLineViewClearFrame(pWidget, iLayer, iFrame);
	iIndex = __xuiTimeLineFindFrame(pData, iLayer, iFrame);
	iOldType = (iIndex >= 0) ? pData->arrFrames[iIndex].iType : XUI_TIMELINE_FRAME_EMPTY;
	if ( iIndex >= 0 && pData->arrFrames[iIndex].iType == iType && pData->arrFrames[iIndex].pUser == pUser ) return XUI_OK;
	if ( iIndex < 0 && pData->iFrameRecordCount >= XUI_TIMELINE_FRAME_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
	pContext = xuiWidgetGetContext(pWidget);
	iLayerId = pData->arrLayers[iLayer].iId;
	iLayerGeneration = pData->iLayerChangeCount;
	iFrameGeneration = pData->iFrameChangeCount;
	onChanging = pData->onFrameChanging;
	if ( onChanging != NULL ) {
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onFrameChanging, xui_timeline_frame_changing_proc, pData->pFrameChangingUser, bAllowed, 0, pWidget, iLayer, iFrame, iOldType, iType);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( !bAllowed || pData->iLayerChangeCount != iLayerGeneration ||
		     pData->iFrameChangeCount != iFrameGeneration ) return XUI_OK;
		iLayer = __xuiTimeLineFindLayerId(pData, iLayerId);
		if ( iLayer < 0 ) return XUI_OK;
		iIndex = __xuiTimeLineFindFrame(pData, iLayer, iFrame);
	}
	if ( iIndex < 0 ) {
		iIndex = pData->iFrameRecordCount++;
	}
	pData->arrFrames[iIndex].iLayer = iLayer;
	pData->arrFrames[iIndex].iFrame = iFrame;
	pData->arrFrames[iIndex].iType = iType;
	pData->arrFrames[iIndex].pUser = pUser;
	pData->iFrameChangeCount++;
	pData->iChangeCount++;
	onChanged = pData->onFrameChanged;
	if ( onChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onFrameChanged, xui_timeline_frame_changed_proc, pData->pFrameChangedUser, pWidget, iLayer, iFrame, iOldType, iType);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewGetFrame(xui_widget pWidget, int iLayer, int iFrame, xui_timeline_frame_t* pFrame)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	int iIndex;
	if ( (pData == NULL) || (pFrame == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) || (iFrame < 0) || (iFrame >= pData->iTotalFrames) ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiTimeLineFindFrame(pData, iLayer, iFrame);
	if ( iIndex >= 0 ) *pFrame = pData->arrFrames[iIndex];
	else {
		memset(pFrame, 0, sizeof(*pFrame));
		pFrame->iLayer = iLayer;
		pFrame->iFrame = iFrame;
		pFrame->iType = XUI_TIMELINE_FRAME_EMPTY;
	}
	return XUI_OK;
}

XUI_API int xuiTimeLineViewClearFrame(xui_widget pWidget, int iLayer, int iFrame)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	xui_timeline_frame_changing_proc onChanging;
	xui_timeline_frame_changed_proc onChanged;
	int iIndex;
	int iOldType;
	int iLayerId;
	int iLayerGeneration;
	int iFrameGeneration;
	int bAllowed;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) || (iFrame < 0) || (iFrame >= pData->iTotalFrames) ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiTimeLineFindFrame(pData, iLayer, iFrame);
	if ( iIndex < 0 ) return XUI_OK;
	iOldType = pData->arrFrames[iIndex].iType;
	pContext = xuiWidgetGetContext(pWidget);
	iLayerId = pData->arrLayers[iLayer].iId;
	iLayerGeneration = pData->iLayerChangeCount;
	iFrameGeneration = pData->iFrameChangeCount;
	onChanging = pData->onFrameChanging;
	if ( onChanging != NULL ) {
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onFrameChanging, xui_timeline_frame_changing_proc, pData->pFrameChangingUser, bAllowed, 0, pWidget, iLayer, iFrame, iOldType, XUI_TIMELINE_FRAME_EMPTY);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( !bAllowed || pData->iLayerChangeCount != iLayerGeneration ||
		     pData->iFrameChangeCount != iFrameGeneration ) return XUI_OK;
		iLayer = __xuiTimeLineFindLayerId(pData, iLayerId);
		if ( iLayer < 0 ) return XUI_OK;
		iIndex = __xuiTimeLineFindFrame(pData, iLayer, iFrame);
		if ( iIndex < 0 ) return XUI_OK;
	}
	xui_timeline_retirement_t tRetirement = {0};
	int iStatus = __xuiTimeLineBeginRetirement(pWidget, pData, &tRetirement);
	if ( iStatus != XUI_OK ) return iStatus;
	xui_timeline_values_t* pValues = pData->pValues;
	if ( pValues != NULL && !__xuiTimeLineValueReady(pValues->arrFrames[iIndex]) ) {
		__xuiTimeLineEndRetirementMutation(&tRetirement);
		return __xuiTimeLineFinishRetirement(&tRetirement, XUI_ERROR_BUSY);
	}
	pData->arrFrames[iIndex] = pData->arrFrames[--pData->iFrameRecordCount];
	if ( pValues != NULL ) __xuiTimeLineRemoveValue(pValues->arrFrames, iIndex, pData->iFrameRecordCount, &tRetirement);
	__xuiTimeLineEndRetirementMutation(&tRetirement);
	pData->iFrameChangeCount++;
	pData->iChangeCount++;
	onChanged = pData->onFrameChanged;
	if ( onChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onFrameChanged, xui_timeline_frame_changed_proc, pData->pFrameChangedUser, pWidget, iLayer, iFrame, iOldType, XUI_TIMELINE_FRAME_EMPTY);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return __xuiTimeLineFinishRetirement(&tRetirement, XUI_OK);
	}
	return __xuiTimeLineFinishRetirement(&tRetirement, __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API int xuiTimeLineViewSetFrameUserData(xui_widget pWidget, int iLayer, int iFrame, void* pUser)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	int iIndex;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) || (iFrame < 0) || (iFrame >= pData->iTotalFrames) ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiTimeLineFindFrame(pData, iLayer, iFrame);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrFrames[iIndex].pUser == pUser ) return XUI_OK;
	pData->arrFrames[iIndex].pUser = pUser;
	pData->iFrameChangeCount++;
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API void* xuiTimeLineViewGetFrameUserData(xui_widget pWidget, int iLayer, int iFrame)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	int iIndex;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) || (iFrame < 0) || (iFrame >= pData->iTotalFrames) ) return NULL;
	iIndex = __xuiTimeLineFindFrame(pData, iLayer, iFrame);
	return (iIndex >= 0) ? pData->arrFrames[iIndex].pUser : NULL;
}

XUI_API int xuiTimeLineViewAddSpan(xui_widget pWidget, int iLayer, int iStartFrame, int iEndFrame, int iType, const char* sLabel, int* pSpanId)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	xui_timeline_span_changing_proc onChanging;
	xui_timeline_span_changed_proc onChanged;
	xui_timeline_span_t* pSpan;
	int iLayerId;
	int iLayerGeneration;
	int iSpanGeneration;
	int iNewSpanId;
	int iTmp;
	int bAllowed;
	if ( pSpanId != NULL ) *pSpanId = -1;
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) ||
	     !__xuiTimeLineSpanTypeValid(iType) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iSpanCount >= XUI_TIMELINE_SPAN_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( iStartFrame > iEndFrame ) { iTmp = iStartFrame; iStartFrame = iEndFrame; iEndFrame = iTmp; }
	iStartFrame = __xuiTimeLineClampInt(iStartFrame, 0, pData->iTotalFrames - 1);
	iEndFrame = __xuiTimeLineClampInt(iEndFrame, 0, pData->iTotalFrames - 1);
	pContext = xuiWidgetGetContext(pWidget);
	iLayerId = pData->arrLayers[iLayer].iId;
	iLayerGeneration = pData->iLayerChangeCount;
	iSpanGeneration = pData->iSpanChangeCount;
	onChanging = pData->onSpanChanging;
	if ( onChanging != NULL ) {
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onSpanChanging, xui_timeline_span_changing_proc, pData->pSpanChangingUser, bAllowed, 0, pWidget, -1, XUI_TIMELINE_SPAN_CHANGE_ADD);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( !bAllowed || pData->iLayerChangeCount != iLayerGeneration ||
		     pData->iSpanChangeCount != iSpanGeneration ) return XUI_OK;
		iLayer = __xuiTimeLineFindLayerId(pData, iLayerId);
		if ( iLayer < 0 ) return XUI_OK;
		if ( pData->iSpanCount >= XUI_TIMELINE_SPAN_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
	}
	pData->arrSpanCustomColor[pData->iSpanCount] = 0;
	pSpan = &pData->arrSpans[pData->iSpanCount++];
	memset(pSpan, 0, sizeof(*pSpan));
	pSpan->iLayer = iLayer;
	pSpan->iId = pData->iNextSpanId++;
	iNewSpanId = pSpan->iId;
	pSpan->iStartFrame = iStartFrame;
	pSpan->iEndFrame = iEndFrame;
	pSpan->iType = __xuiTimeLineSpanTypeNormalize(iType);
	__xuiTimeLineCopy(pSpan->sLabel, XUI_TIMELINE_LABEL_CAPACITY, sLabel);
	pSpan->iColor = pData->tColors.iSpanColor;
	if ( pSpanId != NULL ) *pSpanId = iNewSpanId;
	pData->iSpanChangeCount++;
	pData->iChangeCount++;
	onChanged = pData->onSpanChanged;
	if ( onChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onSpanChanged, xui_timeline_span_changed_proc, pData->pSpanChangedUser, pWidget, iNewSpanId, XUI_TIMELINE_SPAN_CHANGE_ADD);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewRemoveSpan(xui_widget pWidget, int iSpanId)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	xui_timeline_span_changing_proc onChanging;
	xui_timeline_span_changed_proc onChanged;
	int iIndex;
	int iGeneration;
	int bAllowed;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiTimeLineFindSpan(pData, iSpanId);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	iGeneration = pData->iSpanChangeCount;
	onChanging = pData->onSpanChanging;
	if ( onChanging != NULL ) {
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onSpanChanging, xui_timeline_span_changing_proc, pData->pSpanChangingUser, bAllowed, 0, pWidget, iSpanId, XUI_TIMELINE_SPAN_CHANGE_REMOVE);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( !bAllowed || pData->iSpanChangeCount != iGeneration ) return XUI_OK;
		iIndex = __xuiTimeLineFindSpan(pData, iSpanId);
		if ( iIndex < 0 ) return XUI_OK;
	}
	xui_timeline_retirement_t tRetirement = {0};
	int iStatus = __xuiTimeLineBeginRetirement(pWidget, pData, &tRetirement);
	if ( iStatus != XUI_OK ) return iStatus;
	xui_timeline_values_t* pValues = pData->pValues;
	if ( pValues != NULL && !__xuiTimeLineValueReady(pValues->arrSpans[iIndex]) ) {
		__xuiTimeLineEndRetirementMutation(&tRetirement);
		return __xuiTimeLineFinishRetirement(&tRetirement, XUI_ERROR_BUSY);
	}
	pData->arrSpans[iIndex] = pData->arrSpans[--pData->iSpanCount];
	if ( pValues != NULL ) __xuiTimeLineRemoveValue(pValues->arrSpans, iIndex, pData->iSpanCount, &tRetirement);
	__xuiTimeLineEndRetirementMutation(&tRetirement);
	pData->arrSpanCustomColor[iIndex] = pData->arrSpanCustomColor[pData->iSpanCount];
	pData->iSpanChangeCount++;
	pData->iChangeCount++;
	onChanged = pData->onSpanChanged;
	if ( onChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onSpanChanged, xui_timeline_span_changed_proc, pData->pSpanChangedUser, pWidget, iSpanId, XUI_TIMELINE_SPAN_CHANGE_REMOVE);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return __xuiTimeLineFinishRetirement(&tRetirement, XUI_OK);
	}
	return __xuiTimeLineFinishRetirement(&tRetirement, __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API int xuiTimeLineViewSetSpan(xui_widget pWidget, int iSpanId, int iStartFrame, int iEndFrame, int iType, const char* sLabel)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	xui_timeline_span_changing_proc onChanging;
	xui_timeline_span_changed_proc onChanged;
	xui_timeline_span_t* pSpan;
	char sNewLabel[XUI_TIMELINE_LABEL_CAPACITY];
	int iIndex;
	int iTmp;
	int iGeneration;
	int iNormalizedType;
	int bAllowed;
	if ( pData == NULL || !__xuiTimeLineSpanTypeValid(iType) ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiTimeLineFindSpan(pData, iSpanId);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iStartFrame > iEndFrame ) { iTmp = iStartFrame; iStartFrame = iEndFrame; iEndFrame = iTmp; }
	iStartFrame = __xuiTimeLineClampInt(iStartFrame, 0, pData->iTotalFrames - 1);
	iEndFrame = __xuiTimeLineClampInt(iEndFrame, 0, pData->iTotalFrames - 1);
	iNormalizedType = __xuiTimeLineSpanTypeNormalize(iType);
	__xuiTimeLineCopy(sNewLabel, sizeof(sNewLabel), sLabel);
	pSpan = &pData->arrSpans[iIndex];
	if ( pSpan->iStartFrame == iStartFrame && pSpan->iEndFrame == iEndFrame &&
	     pSpan->iType == iNormalizedType && strcmp(pSpan->sLabel, sNewLabel) == 0 ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	iGeneration = pData->iSpanChangeCount;
	onChanging = pData->onSpanChanging;
	if ( onChanging != NULL ) {
		XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onSpanChanging, xui_timeline_span_changing_proc, pData->pSpanChangingUser, bAllowed, 0, pWidget, iSpanId, XUI_TIMELINE_SPAN_CHANGE_SET);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
		if ( !bAllowed || pData->iSpanChangeCount != iGeneration ) return XUI_OK;
		iIndex = __xuiTimeLineFindSpan(pData, iSpanId);
		if ( iIndex < 0 ) return XUI_OK;
	}
	pSpan = &pData->arrSpans[iIndex];
	pSpan->iStartFrame = iStartFrame;
	pSpan->iEndFrame = iEndFrame;
	pSpan->iType = iNormalizedType;
	__xuiTimeLineCopy(pSpan->sLabel, XUI_TIMELINE_LABEL_CAPACITY, sNewLabel);
	pData->iSpanChangeCount++;
	pData->iChangeCount++;
	onChanged = pData->onSpanChanged;
	if ( onChanged != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onSpanChanged, xui_timeline_span_changed_proc, pData->pSpanChangedUser, pWidget, iSpanId, XUI_TIMELINE_SPAN_CHANGE_SET);
		if ( !__xuiTimeLineAlive(pContext, pWidget, pData) ) return XUI_OK;
	}
	return __xuiTimeLineInvalidate(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewGetSpan(xui_widget pWidget, int iSpanId, xui_timeline_span_t* pSpan)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	int iIndex;
	if ( (pData == NULL) || (pSpan == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiTimeLineFindSpan(pData, iSpanId);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	*pSpan = pData->arrSpans[iIndex];
	return XUI_OK;
}

XUI_API int xuiTimeLineViewGetSpanDescriptor(xui_widget pWidget, int iSpanId, xui_timeline_span_desc_t* pSpan)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL || pSpan == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	int iIndex = __xuiTimeLineFindSpan(pData, iSpanId);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	const xui_timeline_span_t* pSource = &pData->arrSpans[iIndex];
	*pSpan = (xui_timeline_span_desc_t){
		.iLayer = pSource->iLayer, .iId = pSource->iId, .iStartFrame = pSource->iStartFrame,
		.iEndFrame = pSource->iEndFrame, .iType = pSource->iType,
		.sCustomType = pSource->sCustomType, .sLabel = pSource->sLabel, .iColor = pSource->iColor
	};
	return XUI_OK;
}

XUI_API int xuiTimeLineViewSetSpanColor(xui_widget pWidget, int iSpanId, uint32_t iColor)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	int iIndex;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiTimeLineFindSpan(pData, iSpanId);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrSpans[iIndex].iColor == iColor && pData->arrSpanCustomColor[iIndex] == (iColor != 0) ) return XUI_OK;
	pData->arrSpans[iIndex].iColor = iColor;
	pData->arrSpanCustomColor[iIndex] = (iColor != 0);
	pData->iSpanChangeCount++;
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewSetSpanCustomType(xui_widget pWidget, int iSpanId, const char* sCustomType)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	char sNewType[XUI_TIMELINE_TYPE_CAPACITY];
	int iIndex;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiTimeLineFindSpan(pData, iSpanId);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiTimeLineCopy(sNewType, sizeof(sNewType), sCustomType);
	if ( strcmp(pData->arrSpans[iIndex].sCustomType, sNewType) == 0 ) return XUI_OK;
	__xuiTimeLineCopy(pData->arrSpans[iIndex].sCustomType, XUI_TIMELINE_TYPE_CAPACITY, sNewType);
	pData->iSpanChangeCount++;
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewSetSpanUserData(xui_widget pWidget, int iSpanId, void* pUser)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	int iIndex;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiTimeLineFindSpan(pData, iSpanId);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrSpans[iIndex].pUser == pUser ) return XUI_OK;
	pData->arrSpans[iIndex].pUser = pUser;
	pData->iSpanChangeCount++;
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API void* xuiTimeLineViewGetSpanUserData(xui_widget pWidget, int iSpanId)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	int iIndex;
	if ( pData == NULL ) return NULL;
	iIndex = __xuiTimeLineFindSpan(pData, iSpanId);
	return (iIndex >= 0) ? pData->arrSpans[iIndex].pUser : NULL;
}

typedef enum xui_timeline_value_kind_t {
	XUI_TIMELINE_VALUE_LAYER,
	XUI_TIMELINE_VALUE_FRAME,
	XUI_TIMELINE_VALUE_SPAN
} xui_timeline_value_kind_t;

static int __xuiTimeLineLocateValue(xui_widget pWidget, xui_timeline_value_kind_t iKind,
	int iKey, int iFrame, xui_timeline_view_data_t** ppData, int* pIndex)
{
	if ( !xuiInternalWidgetIsValid(pWidget) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = pWidget->pContext;
	if ( pContext->pOwnedProxy != NULL && !xuiInternalProxyCreator(pContext->pOwnedProxy) )
		return XUI_ERROR_BUSY;
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppData = pData;
	if ( iKind == XUI_TIMELINE_VALUE_SPAN ) {
		*pIndex = __xuiTimeLineFindSpan(pData, iKey);
		return *pIndex >= 0 ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iKey < 0 || iKey >= pData->iLayerCount ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iKind == XUI_TIMELINE_VALUE_LAYER ) {
		*pIndex = iKey;
		return XUI_OK;
	}
	if ( iFrame < 0 || iFrame >= pData->iTotalFrames ) return XUI_ERROR_INVALID_ARGUMENT;
	*pIndex = __xuiTimeLineFindFrame(pData, iKey, iFrame);
	return XUI_OK;
}

static xui_timeline_value_t** __xuiTimeLineValueSlot(xui_timeline_values_t* pValues,
	xui_timeline_value_kind_t iKind, int iIndex)
{
	if ( iKind == XUI_TIMELINE_VALUE_LAYER ) return &pValues->arrLayers[iIndex];
	if ( iKind == XUI_TIMELINE_VALUE_FRAME ) return &pValues->arrFrames[iIndex];
	return &pValues->arrSpans[iIndex];
}

static int __xuiTimeLineGetValue(xui_widget pWidget, xui_timeline_value_kind_t iKind,
	int iKey, int iFrame, xvalue** ppOutput)
{
	if ( ppOutput == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppOutput = NULL;
	xui_timeline_view_data_t* pData;
	int iIndex;
	int iStatus = __xuiTimeLineLocateValue(pWidget, iKind, iKey, iFrame, &pData, &iIndex);
	if ( iStatus != XUI_OK || iIndex < 0 || pData->pValues == NULL ) return iStatus;
	xui_timeline_value_t* pNode = *__xuiTimeLineValueSlot(pData->pValues, iKind, iIndex);
	if ( pNode != NULL && (*ppOutput = xrtValueRetain(pNode->pValue)) == NULL )
		return XUI_ERROR_INVALID_STATE;
	return XUI_OK;
}

static int __xuiTimeLineSetValue(xui_widget pWidget, xui_timeline_value_kind_t iKind,
	int iKey, int iFrame, xvalue* pValue)
{
	xui_timeline_view_data_t* pData;
	int iIndex;
	int iStatus = __xuiTimeLineLocateValue(pWidget, iKind, iKey, iFrame, &pData, &iIndex);
	if ( iStatus != XUI_OK ) return iStatus;
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pValue != NULL && xrtValueIs(pValue, XVALUE_NULL) ) pValue = NULL;

	xui_timeline_values_t* pValues = pData->pValues;
	xui_timeline_value_t** ppSlot = pValues == NULL ? NULL : __xuiTimeLineValueSlot(pValues, iKind, iIndex);
	xui_timeline_value_t* pNode = ppSlot == NULL ? NULL : *ppSlot;
	if ( (pNode == NULL ? NULL : pNode->pValue) == pValue ) return XUI_OK;
	xui_context pContext = pWidget->pContext;
	xui_call_scope_t tCall = {0};
	iStatus = xuiCallScopeBegin(pContext, &tCall);
	if ( iStatus != XUI_OK ) return iStatus;

	xui_timeline_values_t* pNewValues = NULL;
	xui_timeline_value_t* pNewNode = NULL;
	xvalue* pOldValue = NULL;
	if ( pValues == NULL ) {
		pNewValues = xrtMalloc(sizeof(*pNewValues));
		if ( pNewValues == NULL ) {
			iStatus = XUI_ERROR_OUT_OF_MEMORY;
			goto finish;
		}
		memset(pNewValues, 0, sizeof(*pNewValues));
		ppSlot = __xuiTimeLineValueSlot(pNewValues, iKind, iIndex);
	}
	if ( pNode == NULL ) {
		pNewNode = xrtMalloc(sizeof(*pNewNode));
		if ( pNewNode == NULL ) {
			iStatus = XUI_ERROR_OUT_OF_MEMORY;
			goto finish;
		}
	}
	xrtownershipscope tMutation = {0};
	if ( !xrtOwnershipMutationBegin(&tMutation) ) {
		iStatus = XUI_ERROR_BUSY;
		goto finish;
	}
	if ( !__xuiTimeLineValueReady(pNode) ) iStatus = XUI_ERROR_BUSY;
	else if ( pValue != NULL && xrtValueRetain(pValue) == NULL ) iStatus = XUI_ERROR_INVALID_STATE;
	else {
		if ( pNode != NULL ) pOldValue = pNode->pValue;
		if ( pValue == NULL ) {
			*ppSlot = NULL;
			xrtFree(pNode);
		} else {
			if ( pNode == NULL ) {
				pNode = pNewNode;
				pNewNode = NULL;
				pNode->pNext = NULL;
				*ppSlot = pNode;
			}
			pNode->pValue = pValue;
			if ( pNewValues != NULL ) {
				pData->pValues = pNewValues;
				pNewValues = NULL;
			}
		}
	}
	if ( !xrtOwnershipScopeEnd(&tMutation) ) abort();
	if ( iStatus == XUI_OK ) {
		if ( iKind == XUI_TIMELINE_VALUE_LAYER ) pData->iLayerChangeCount++;
		else if ( iKind == XUI_TIMELINE_VALUE_FRAME ) pData->iFrameChangeCount++;
		else pData->iSpanChangeCount++;
		iStatus = __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}

finish:
	xrtFree(pNewNode);
	xrtFree(pNewValues);
	xerror* pFirst = xrtTakeError();
	if ( pOldValue != NULL ) {
		xrtValueRelease(pOldValue);
		xuiInternalContextCleanupOutcome(pContext, XUI_OK, &iStatus, &pFirst);
	}
	return xuiInternalCallScopeEndRestored(&tCall, iStatus, pFirst);
}

XUI_API int xuiTimeLineViewSetLayerValue(xui_widget pWidget, int iLayer, xvalue* pValue)
{
	return __xuiTimeLineSetValue(pWidget, XUI_TIMELINE_VALUE_LAYER, iLayer, 0, pValue);
}

XUI_API int xuiTimeLineViewGetLayerValue(xui_widget pWidget, int iLayer, xvalue** ppValue)
{
	return __xuiTimeLineGetValue(pWidget, XUI_TIMELINE_VALUE_LAYER, iLayer, 0, ppValue);
}

XUI_API int xuiTimeLineViewSetFrameValue(xui_widget pWidget, int iLayer, int iFrame, xvalue* pValue)
{
	return __xuiTimeLineSetValue(pWidget, XUI_TIMELINE_VALUE_FRAME, iLayer, iFrame, pValue);
}

XUI_API int xuiTimeLineViewGetFrameValue(xui_widget pWidget, int iLayer, int iFrame, xvalue** ppValue)
{
	return __xuiTimeLineGetValue(pWidget, XUI_TIMELINE_VALUE_FRAME, iLayer, iFrame, ppValue);
}

XUI_API int xuiTimeLineViewSetSpanValue(xui_widget pWidget, int iSpanId, xvalue* pValue)
{
	return __xuiTimeLineSetValue(pWidget, XUI_TIMELINE_VALUE_SPAN, iSpanId, 0, pValue);
}

XUI_API int xuiTimeLineViewGetSpanValue(xui_widget pWidget, int iSpanId, xvalue** ppValue)
{
	return __xuiTimeLineGetValue(pWidget, XUI_TIMELINE_VALUE_SPAN, iSpanId, 0, ppValue);
}

XUI_API int xuiTimeLineViewClearSelection(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiTimeLineClearSelectionRaw(pData) ) return XUI_OK;
	return __xuiTimeLineSelectionNotify(pWidget, pData);
}

XUI_API int xuiTimeLineViewSelectFrame(xui_widget pWidget, int iLayer, int iFrame, int bSelected)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( (pData == NULL) || (iLayer < 0) || (iLayer >= pData->iLayerCount) || (iFrame < 0) || (iFrame >= pData->iTotalFrames) ) return XUI_ERROR_INVALID_ARGUMENT;
	bSelected = bSelected ? 1 : 0;
	if ( bSelected && __xuiTimeLineFindSelection(pData, iLayer, iFrame) < 0 &&
	     pData->iSelectionCount >= XUI_TIMELINE_SELECTION_CAPACITY ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( !__xuiTimeLineSelectFrameRaw(pData, iLayer, iFrame, bSelected) ) return XUI_OK;
	return __xuiTimeLineSelectionNotify(pWidget, pData);
}

XUI_API int xuiTimeLineViewSelectRange(xui_widget pWidget, int iLayer0, int iFrame0, int iLayer1, int iFrame1, int bSelected)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	int iChanged;
	if ( (pData == NULL) || (pData->iLayerCount <= 0) || (pData->iTotalFrames <= 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	iChanged = __xuiTimeLineSelectRangeRaw(pData, iLayer0, iFrame0, iLayer1, iFrame1, bSelected);
	if ( iChanged < 0 ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( !iChanged ) return XUI_OK;
	return __xuiTimeLineSelectionNotify(pWidget, pData);
}

XUI_API int xuiTimeLineViewIsFrameSelected(xui_widget pWidget, int iLayer, int iFrame)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL && __xuiTimeLineFindSelection(pData, iLayer, iFrame) >= 0) ? 1 : 0;
}

XUI_API int xuiTimeLineViewGetSelectionCount(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iSelectionCount : 0;
}

XUI_API int xuiTimeLineViewGetSelection(xui_widget pWidget, int iIndex, xui_timeline_selection_t* pSelection)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( (pData == NULL) || (pSelection == NULL) || (iIndex < 0) || (iIndex >= pData->iSelectionCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pSelection = pData->arrSelection[iIndex];
	return XUI_OK;
}

XUI_API int xuiTimeLineViewSetCurrentFrameCallbacksOwned(xui_widget pWidget, xui_timeline_current_frame_changing_proc onChanging, void* pUser0, const xui_callback_owner_t* pOwner0, xui_timeline_current_frame_changed_proc onChanged, void* pUser1, const xui_callback_owner_t* pOwner1)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_group_entry_t entries[]={
        {.pSlot=&pData->onCurrentChanging,.bHasCallback=onChanging!=NULL,.pUser=pUser0,.pOwner=pOwner0},
        {.pSlot=&pData->onCurrentChanged,.bHasCallback=onChanged!=NULL,.pUser=pUser1,.pOwner=pOwner1},
    };
    xui_callback_group_update_t update={0};
    int result=xuiInternalCallbackGroupUpdateBegin(pWidget,entries,2,&update);
    if(result!=XUI_OK)return result;
    pData->onCurrentChanging=onChanging;pData->pCurrentChangingUser=pUser0;
    pData->onCurrentChanged=onChanged;pData->pCurrentChangedUser=pUser1;
    xuiInternalCallbackGroupUpdatePublish(&update);
    return xuiInternalCallbackGroupUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiTimeLineViewSetCurrentFrameCallbacks(xui_widget pWidget, xui_timeline_current_frame_changing_proc onChanging, xui_timeline_current_frame_changed_proc onChanged, void* pUser)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onCurrentChanging) || xuiInternalCallbackSlotOwned(pWidget,&pData->onCurrentChanged))
        return xuiTimeLineViewSetCurrentFrameCallbacksOwned(pWidget,onChanging, pUser, NULL, onChanged, pUser, NULL);
    pData->onCurrentChanging=onChanging;pData->pCurrentChangingUser=pUser;
    pData->onCurrentChanged=onChanged;pData->pCurrentChangedUser=pUser;
    return XUI_OK;
}


XUI_API int xuiTimeLineViewSetLayerCallbacksOwned(xui_widget pWidget, xui_timeline_layer_changing_proc onChanging, void* pUser0, const xui_callback_owner_t* pOwner0, xui_timeline_layer_changed_proc onChanged, void* pUser1, const xui_callback_owner_t* pOwner1)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_group_entry_t entries[]={
        {.pSlot=&pData->onLayerChanging,.bHasCallback=onChanging!=NULL,.pUser=pUser0,.pOwner=pOwner0},
        {.pSlot=&pData->onLayerChanged,.bHasCallback=onChanged!=NULL,.pUser=pUser1,.pOwner=pOwner1},
    };
    xui_callback_group_update_t update={0};
    int result=xuiInternalCallbackGroupUpdateBegin(pWidget,entries,2,&update);
    if(result!=XUI_OK)return result;
    pData->onLayerChanging=onChanging;pData->pLayerChangingUser=pUser0;
    pData->onLayerChanged=onChanged;pData->pLayerChangedUser=pUser1;
    xuiInternalCallbackGroupUpdatePublish(&update);
    return xuiInternalCallbackGroupUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiTimeLineViewSetLayerCallbacks(xui_widget pWidget, xui_timeline_layer_changing_proc onChanging, xui_timeline_layer_changed_proc onChanged, void* pUser)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onLayerChanging) || xuiInternalCallbackSlotOwned(pWidget,&pData->onLayerChanged))
        return xuiTimeLineViewSetLayerCallbacksOwned(pWidget,onChanging, pUser, NULL, onChanged, pUser, NULL);
    pData->onLayerChanging=onChanging;pData->pLayerChangingUser=pUser;
    pData->onLayerChanged=onChanged;pData->pLayerChangedUser=pUser;
    return XUI_OK;
}


XUI_API int xuiTimeLineViewSetFrameCallbacksOwned(xui_widget pWidget, xui_timeline_frame_changing_proc onChanging, void* pUser0, const xui_callback_owner_t* pOwner0, xui_timeline_frame_changed_proc onChanged, void* pUser1, const xui_callback_owner_t* pOwner1)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_group_entry_t entries[]={
        {.pSlot=&pData->onFrameChanging,.bHasCallback=onChanging!=NULL,.pUser=pUser0,.pOwner=pOwner0},
        {.pSlot=&pData->onFrameChanged,.bHasCallback=onChanged!=NULL,.pUser=pUser1,.pOwner=pOwner1},
    };
    xui_callback_group_update_t update={0};
    int result=xuiInternalCallbackGroupUpdateBegin(pWidget,entries,2,&update);
    if(result!=XUI_OK)return result;
    pData->onFrameChanging=onChanging;pData->pFrameChangingUser=pUser0;
    pData->onFrameChanged=onChanged;pData->pFrameChangedUser=pUser1;
    xuiInternalCallbackGroupUpdatePublish(&update);
    return xuiInternalCallbackGroupUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiTimeLineViewSetFrameCallbacks(xui_widget pWidget, xui_timeline_frame_changing_proc onChanging, xui_timeline_frame_changed_proc onChanged, void* pUser)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onFrameChanging) || xuiInternalCallbackSlotOwned(pWidget,&pData->onFrameChanged))
        return xuiTimeLineViewSetFrameCallbacksOwned(pWidget,onChanging, pUser, NULL, onChanged, pUser, NULL);
    pData->onFrameChanging=onChanging;pData->pFrameChangingUser=pUser;
    pData->onFrameChanged=onChanged;pData->pFrameChangedUser=pUser;
    return XUI_OK;
}


XUI_API int xuiTimeLineViewSetSpanCallbacksOwned(xui_widget pWidget, xui_timeline_span_changing_proc onChanging, void* pUser0, const xui_callback_owner_t* pOwner0, xui_timeline_span_changed_proc onChanged, void* pUser1, const xui_callback_owner_t* pOwner1)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_group_entry_t entries[]={
        {.pSlot=&pData->onSpanChanging,.bHasCallback=onChanging!=NULL,.pUser=pUser0,.pOwner=pOwner0},
        {.pSlot=&pData->onSpanChanged,.bHasCallback=onChanged!=NULL,.pUser=pUser1,.pOwner=pOwner1},
    };
    xui_callback_group_update_t update={0};
    int result=xuiInternalCallbackGroupUpdateBegin(pWidget,entries,2,&update);
    if(result!=XUI_OK)return result;
    pData->onSpanChanging=onChanging;pData->pSpanChangingUser=pUser0;
    pData->onSpanChanged=onChanged;pData->pSpanChangedUser=pUser1;
    xuiInternalCallbackGroupUpdatePublish(&update);
    return xuiInternalCallbackGroupUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiTimeLineViewSetSpanCallbacks(xui_widget pWidget, xui_timeline_span_changing_proc onChanging, xui_timeline_span_changed_proc onChanged, void* pUser)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onSpanChanging) || xuiInternalCallbackSlotOwned(pWidget,&pData->onSpanChanged))
        return xuiTimeLineViewSetSpanCallbacksOwned(pWidget,onChanging, pUser, NULL, onChanged, pUser, NULL);
    pData->onSpanChanging=onChanging;pData->pSpanChangingUser=pUser;
    pData->onSpanChanged=onChanged;pData->pSpanChangedUser=pUser;
    return XUI_OK;
}


XUI_API int xuiTimeLineViewSetLayerSelectedOwned(xui_widget pWidget, xui_timeline_layer_selected_proc onSelected, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onLayerSelected, onSelected != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onLayerSelected = onSelected;
	pData->pLayerSelectedUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiTimeLineViewSetLayerSelected(xui_widget pWidget, xui_timeline_layer_selected_proc onSelected, void* pUser)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onLayerSelected) )
		return xuiTimeLineViewSetLayerSelectedOwned(pWidget, onSelected, pUser, NULL);
	pData->onLayerSelected = onSelected;
	pData->pLayerSelectedUser = pUser;
	return XUI_OK;
}

XUI_API int xuiTimeLineViewSetContextMenuOwned(xui_widget pWidget, xui_timeline_context_opening_proc onOpening, void* pUser0, const xui_callback_owner_t* pOwner0, xui_timeline_context_command_proc onCommand, void* pUser1, const xui_callback_owner_t* pOwner1)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_group_entry_t entries[]={
        {.pSlot=&pData->onContextOpening,.bHasCallback=onOpening!=NULL,.pUser=pUser0,.pOwner=pOwner0},
        {.pSlot=&pData->onContextCommand,.bHasCallback=onCommand!=NULL,.pUser=pUser1,.pOwner=pOwner1},
    };
    xui_callback_group_update_t update={0};
    int result=xuiInternalCallbackGroupUpdateBegin(pWidget,entries,2,&update);
    if(result!=XUI_OK)return result;
    pData->onContextOpening=onOpening;pData->pContextOpeningUser=pUser0;
    pData->onContextCommand=onCommand;pData->pContextCommandUser=pUser1;
    xuiInternalCallbackGroupUpdatePublish(&update);
    return xuiInternalCallbackGroupUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiTimeLineViewSetContextMenu(xui_widget pWidget, xui_timeline_context_opening_proc onOpening, xui_timeline_context_command_proc onCommand, void* pUser)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onContextOpening) || xuiInternalCallbackSlotOwned(pWidget,&pData->onContextCommand))
        return xuiTimeLineViewSetContextMenuOwned(pWidget,onOpening, pUser, NULL, onCommand, pUser, NULL);
    pData->onContextOpening=onOpening;pData->pContextOpeningUser=pUser;
    pData->onContextCommand=onCommand;pData->pContextCommandUser=pUser;
    return XUI_OK;
}


XUI_API int xuiTimeLineViewSetMenuTitle(xui_widget pWidget, int iCommand, const char* sTitle)
{
	xui_timeline_view_data_t* pData;
	char* sNew;
	int iIndex;

	pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiTimeLineMenuTitleIndexForCommand(iCommand);
	if ( iIndex < 0 || iIndex >= XUI_TIMELINE_MENU_TITLE_COUNT ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (sTitle == NULL || sTitle[0] == '\0') && pData->arrMenuTitle[iIndex] == NULL ) return XUI_OK;
	if ( sTitle != NULL && sTitle[0] != '\0' && pData->arrMenuTitle[iIndex] != NULL &&
	     strcmp(pData->arrMenuTitle[iIndex], sTitle) == 0 ) return XUI_OK;
	if ( sTitle == NULL || sTitle[0] == '\0' ) {
		xrtFree(pData->arrMenuTitle[iIndex]);
		pData->arrMenuTitle[iIndex] = NULL;
	} else {
		sNew = xrtStrDup(sTitle);
		if ( sNew == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		xrtFree(pData->arrMenuTitle[iIndex]);
		pData->arrMenuTitle[iIndex] = sNew;
	}
	if ( (pData->pLayerMenu != NULL) && xuiMenuIsOpen(pData->pLayerMenu) ) {
		int iRet = __xuiTimeLineBuildLayerMenu(pWidget, pData, &pData->tContextHit);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( (pData->pFrameMenu != NULL) && xuiMenuIsOpen(pData->pFrameMenu) ) {
		int iRet = __xuiTimeLineBuildFrameMenu(pWidget, pData, &pData->tContextHit);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

XUI_API const char* xuiTimeLineViewGetMenuTitle(xui_widget pWidget, int iCommand)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return __xuiTimeLineMenuTitleForCommand(pWidget, pData, iCommand);
}

XUI_API int xuiTimeLineViewRunContextCommand(xui_widget pWidget, int iCommand)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	int iRet = __xuiTimeLineRunContextCommand(pWidget, pData, iCommand);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiTimeLineViewSetFrameClickOwned(xui_widget pWidget, xui_timeline_frame_click_proc onClick, void* pUser0, const xui_callback_owner_t* pOwner0, xui_timeline_frame_click_proc onDoubleClick, void* pUser1, const xui_callback_owner_t* pOwner1)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_group_entry_t entries[]={
        {.pSlot=&pData->onFrameClick,.bHasCallback=onClick!=NULL,.pUser=pUser0,.pOwner=pOwner0},
        {.pSlot=&pData->onFrameDoubleClick,.bHasCallback=onDoubleClick!=NULL,.pUser=pUser1,.pOwner=pOwner1},
    };
    xui_callback_group_update_t update={0};
    int result=xuiInternalCallbackGroupUpdateBegin(pWidget,entries,2,&update);
    if(result!=XUI_OK)return result;
    pData->onFrameClick=onClick;pData->pFrameClickUser=pUser0;
    pData->onFrameDoubleClick=onDoubleClick;pData->pFrameDoubleClickUser=pUser1;
    xuiInternalCallbackGroupUpdatePublish(&update);
    return xuiInternalCallbackGroupUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiTimeLineViewSetFrameClick(xui_widget pWidget, xui_timeline_frame_click_proc onClick, xui_timeline_frame_click_proc onDoubleClick, void* pUser)
{
    xui_timeline_view_data_t* pData=__xuiTimeLineViewGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onFrameClick) || xuiInternalCallbackSlotOwned(pWidget,&pData->onFrameDoubleClick))
        return xuiTimeLineViewSetFrameClickOwned(pWidget,onClick, pUser, NULL, onDoubleClick, pUser, NULL);
    pData->onFrameClick=onClick;pData->pFrameClickUser=pUser;
    pData->onFrameDoubleClick=onDoubleClick;pData->pFrameDoubleClickUser=pUser;
    return XUI_OK;
}


XUI_API int xuiTimeLineViewSetSelectionChangeOwned(xui_widget pWidget, xui_timeline_selection_proc onSelection, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onSelection, onSelection != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onSelection = onSelection;
	pData->pSelectionUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiTimeLineViewSetSelectionChange(xui_widget pWidget, xui_timeline_selection_proc onSelection, void* pUser)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onSelection) )
		return xuiTimeLineViewSetSelectionChangeOwned(pWidget, onSelection, pUser, NULL);
	pData->onSelection = onSelection;
	pData->pSelectionUser = pUser;
	return XUI_OK;
}

XUI_API int xuiTimeLineViewSetRenderersOwned(xui_widget pWidget,
	xui_timeline_layer_renderer_proc onLayer, void* pLayerUser, const xui_callback_owner_t* pLayerOwner,
	xui_timeline_ruler_renderer_proc onRuler, void* pRulerUser, const xui_callback_owner_t* pRulerOwner,
	xui_timeline_frame_renderer_proc onFrame, void* pFrameUser, const xui_callback_owner_t* pFrameOwner,
	xui_timeline_span_renderer_proc onSpan, void* pSpanUser, const xui_callback_owner_t* pSpanOwner)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_group_entry_t arrEntries[] = {
		{.pSlot=&pData->onLayerRender,.bHasCallback=onLayer!=NULL,.pUser=pLayerUser,.pOwner=pLayerOwner},
		{.pSlot=&pData->onRulerRender,.bHasCallback=onRuler!=NULL,.pUser=pRulerUser,.pOwner=pRulerOwner},
		{.pSlot=&pData->onFrameRender,.bHasCallback=onFrame!=NULL,.pUser=pFrameUser,.pOwner=pFrameOwner},
		{.pSlot=&pData->onSpanRender,.bHasCallback=onSpan!=NULL,.pUser=pSpanUser,.pOwner=pSpanOwner},
	};
	xui_callback_group_update_t tUpdate = {0};
	int iRet = xuiInternalCallbackGroupUpdateBegin(pWidget, arrEntries, sizeof(arrEntries)/sizeof(arrEntries[0]), &tUpdate);
	if ( iRet != XUI_OK ) return iRet;
	pData->onLayerRender = onLayer;
	pData->onRulerRender = onRuler;
	pData->onFrameRender = onFrame;
	pData->onSpanRender = onSpan;
	pData->pLayerRenderUser = pLayerUser;
	pData->pRulerRenderUser = pRulerUser;
	pData->pFrameRenderUser = pFrameUser;
	pData->pSpanRenderUser = pSpanUser;
	xuiInternalCallbackGroupUpdatePublish(&tUpdate);
	iRet = __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	return xuiInternalCallbackGroupUpdateEnd(&tUpdate, iRet);
}

XUI_API int xuiTimeLineViewSetRenderers(xui_widget pWidget, xui_timeline_layer_renderer_proc onLayer, xui_timeline_ruler_renderer_proc onRuler, xui_timeline_frame_renderer_proc onFrame, xui_timeline_span_renderer_proc onSpan, void* pUser)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->onLayerRender == onLayer && pData->onRulerRender == onRuler &&
	     pData->onFrameRender == onFrame && pData->onSpanRender == onSpan &&
	     pData->pLayerRenderUser == pUser && pData->pRulerRenderUser == pUser &&
	     pData->pFrameRenderUser == pUser && pData->pSpanRenderUser == pUser &&
	     !xuiInternalCallbackSlotOwned(pWidget, &pData->onLayerRender) &&
	     !xuiInternalCallbackSlotOwned(pWidget, &pData->onRulerRender) &&
	     !xuiInternalCallbackSlotOwned(pWidget, &pData->onFrameRender) &&
	     !xuiInternalCallbackSlotOwned(pWidget, &pData->onSpanRender) ) return XUI_OK;
	return xuiTimeLineViewSetRenderersOwned(pWidget, onLayer, pUser, NULL,
		onRuler, pUser, NULL, onFrame, pUser, NULL, onSpan, pUser, NULL);
}

XUI_API int xuiTimeLineViewSetColors(xui_widget pWidget, const xui_timeline_view_colors_t* pColors)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_timeline_view_colors_t tOldColors;
	int iRet;
	if ( (pData == NULL) || (pColors == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( memcmp(&pData->tColors, pColors, sizeof(*pColors)) == 0 ) return XUI_OK;
	tOldColors = pData->tColors;
	pData->tColors = *pColors;
	iRet = __xuiTimeLineApplyFrameStyle(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->tColors = tOldColors;
		(void)__xuiTimeLineApplyFrameStyle(pWidget, pData);
		return iRet;
	}
	return __xuiTimeLineChanged(pWidget, pData, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiTimeLineViewGetColors(xui_widget pWidget, xui_timeline_view_colors_t* pColors)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( (pData == NULL) || (pColors == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pColors = pData->tColors;
	return XUI_OK;
}

static float __xuiTimeLineRevealFrameX(xui_timeline_view_data_t* pData, const xui_scroll_model_t* pModel, int iFrame)
{
	double fWidth = pData->fFrameWidth;
	double fView = pModel->tViewportRect.fW;
	double fLeft = (double)iFrame * fWidth;
	double fMin = (double)(iFrame + 1) * fWidth - fView;
	double fOffset = __xuiTimeLineFrameOffset(pData, NULL);
	double fLogicalMax = (double)pData->iTotalFrames * fWidth - fView;
	float fMax;
	if ( fOffset >= fMin && fOffset <= fLeft ) return pModel->fScrollX;
	if ( xuiScrollModelGetMaxOffset(pModel, &fMax, NULL) != XUI_OK ) return pModel->fScrollX;
	/* Round toward the interval that contains the whole cell, rather than
	 * rounding the absolute cell rectangle before making the comparison. */
	float fFirst = 0.0f, fLast = fMax;
	if ( fMin > 0.0 ) {
		fFirst = (float)fMin;
		if ( fFirst < fMin ) fFirst = nextafterf(fFirst, INFINITY);
		if ( fMin >= fLogicalMax || fFirst > fMax ) fFirst = fMax;
	}
	if ( fLeft < fLogicalMax ) {
		fLast = (float)fLeft;
		if ( fLast > fLeft ) fLast = nextafterf(fLast, 0.0f);
		if ( fLast >= fMax ) fLast = nextafterf(fMax, 0.0f);
	}
	if ( fFirst <= fLast ) return fOffset < fMin ? fFirst : fLast;
	/* When neither offset fits, favor the one that clips less. Using the same
	 * fallback in both directions keeps repeated reveals from oscillating. */
	double fAfter = fFirst == fMax ? fLogicalMax : fFirst;
	return fAfter - fLeft < fMin - fLast ? fFirst : fLast;
}

static int __xuiTimeLineEnsureFrameVisible(xui_widget pWidget, xui_timeline_view_data_t* pData, int iLayer, int iFrame)
{
	xui_context pContext;
	xui_rect_t tRect;
	float fOldX;
	float fOldY;
	int iRet;
	if ( (pData == NULL) || (pData->pFrame == NULL) || (iLayer < -1) || (iLayer >= pData->iLayerCount) || (iFrame < 0) || (iFrame >= pData->iTotalFrames) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	__xuiTimeLineScrollOffset(pData, &fOldX, &fOldY);
	tRect.fX = __xuiTimeLineFrameX(pData, iFrame, 0.0f);
	tRect.fW = pData->fFrameWidth;
	/* The layerless ruler only needs horizontal scrolling. */
	tRect.fY = iLayer >= 0 ? __xuiTimeLineLayerTop(pData, iLayer) : fOldY;
	tRect.fH = iLayer >= 0 ? __xuiTimeLineLayerHeight(pData, iLayer) : 0.0f;
	const xui_scroll_model_t* pModel = xuiScrollFrameGetModel(pData->pFrame);
	if ( pModel != NULL && pModel->tViewportRect.fW >= pData->fFrameWidth ) {
		xui_scroll_model_t tNext = *pModel;
		float fTargetX = __xuiTimeLineRevealFrameX(pData, pModel, iFrame);
		tRect.fX = fOldX;
		tRect.fW = 0.0f;
		iRet = xuiScrollModelEnsureRectVisible(&tNext, tRect);
		if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetOffset(pData->pFrame, fTargetX, tNext.fScrollY);
	} else iRet = xuiScrollFrameEnsureRectVisible(pData->pFrame, tRect);
	return __xuiTimeLineSyncOffset(pContext, pWidget, pData, fOldX, fOldY, iRet);
}

XUI_API int xuiTimeLineViewEnsureFrameVisible(xui_widget pWidget, int iLayer, int iFrame)
{
	if ( iLayer < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiTimeLineEnsureFrameVisible(pWidget, __xuiTimeLineViewGetData(pWidget), iLayer, iFrame);
}

XUI_API int xuiTimeLineViewHitTest(xui_widget pWidget, float fX, float fY, xui_timeline_hit_t* pHit)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( pData == NULL || pHit == NULL || !__xuiTimeLineCoordinateValid(fX) ||
	     !__xuiTimeLineCoordinateValid(fY) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiTimeLineHitLocal(pWidget, pData, fX, fY, pHit);
}

XUI_API int xuiTimeLineViewSetOffset(xui_widget pWidget, float fOffsetX, float fOffsetY)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	xui_context pContext;
	float fOldX;
	float fOldY;
	int iRet;
	if ( (pData == NULL) || (pData->pFrame == NULL) || !__xuiTimeLineCoordinateValid(fOffsetX) ||
	     !__xuiTimeLineCoordinateValid(fOffsetY) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	__xuiTimeLineScrollOffset(pData, &fOldX, &fOldY);
	iRet = xuiScrollFrameSetOffset(pData->pFrame, fOffsetX, fOffsetY);
	return __xuiTimeLineSyncOffset(pContext, pWidget, pData, fOldX, fOldY, iRet);
}

XUI_API int xuiTimeLineViewGetOffset(xui_widget pWidget, float* pOffsetX, float* pOffsetY)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	if ( (pData == NULL) || (pData->pFrame == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetOffset(pData->pFrame, pOffsetX, pOffsetY);
}

XUI_API int xuiTimeLineViewGetChangeCount(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

XUI_API int xuiTimeLineViewGetCurrentFrameChangeCount(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iCurrentFrameChangeCount : 0;
}

XUI_API int xuiTimeLineViewGetLayerChangeCount(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iLayerChangeCount : 0;
}

XUI_API int xuiTimeLineViewGetFrameChangeCount(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iFrameChangeCount : 0;
}

XUI_API int xuiTimeLineViewGetSpanChangeCount(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iSpanChangeCount : 0;
}

XUI_API int xuiTimeLineViewGetSelectionChangeCount(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iSelectionChangeCount : 0;
}

XUI_API int xuiTimeLineViewGetClickCount(xui_widget pWidget)
{
	xui_timeline_view_data_t* pData = __xuiTimeLineViewGetData(pWidget);
	return (pData != NULL) ? pData->iClickCount : 0;
}

#endif
