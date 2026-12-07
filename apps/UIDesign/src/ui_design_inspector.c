#include "ui_design_inspector.h"
#include "ui_design_registry.h"
#include "ui_design_codegen.h"
#include "ui_design_canvas.h"
#include "ui_design_document.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UI_DESIGN_INSPECTOR_SPLIT_MIN 150.0f
#define UI_DESIGN_INSPECTOR_GAP 6.0f
#define UI_DESIGN_COMPLEX_EDITOR_W 1080.0f
#define UI_DESIGN_COMPLEX_EDITOR_H 700.0f

#define UI_DESIGN_COUNT_OF(a) ((int)(sizeof(a) / sizeof((a)[0])))

static int __uiDesignComplexEditorApply(ui_design_app_t* pApp);
static void __uiDesignComplexEditorRefreshMembers(ui_design_app_t* pApp);
static void __uiDesignComplexEditorRefreshDetails(ui_design_app_t* pApp);
static void __uiDesignComplexEditorRefreshPreview(ui_design_app_t* pApp);
static void __uiDesignComplexEditorCancel(xui_widget pWidget, void* pUser);
static void __uiDesignComplexEditorDeleteRow(xui_widget pWidget, void* pUser);
static void __uiDesignComplexEditorLoadProperty(ui_design_app_t* pApp, const ui_design_node_t* pNode, const char* sId, const char* sValue);
static void __uiDesignComplexEditorAddRow(xui_widget pWidget, void* pUser);
static int __uiDesignComplexValidateCapacity(ui_design_app_t* pApp, int iRow, int iColumn, const char* sValue);
static int __uiDesignComplexGridValidate(xui_widget pWidget, int iRow, int iColumn, const char* sValue, int iType, void* pUser);
static void __uiDesignComplexEditorSetStructuredVisible(ui_design_app_t* pApp);

enum {
	UI_DESIGN_MEMBER_EDITOR_NONE, UI_DESIGN_MEMBER_EDITOR_LIST, UI_DESIGN_MEMBER_EDITOR_DOCK,
	UI_DESIGN_MEMBER_EDITOR_COLUMNS, UI_DESIGN_MEMBER_EDITOR_ROWS, UI_DESIGN_MEMBER_EDITOR_MERGES
};

static const char* const g_arrTableEditorProperties[] = {"data.columns", "data.rows", "data.merges"};
static const char* const g_arrTableEditorNames[] = {"Columns", "Sample data", "Merged cells"};

static int __uiDesignMemberEditor(const ui_design_node_t* pNode, const char* sId)
{
	if ( pNode == NULL ) return UI_DESIGN_MEMBER_EDITOR_NONE;
	if ( pNode->iType == UI_DESIGN_NODE_LISTVIEW && strcmp(sId, "data.items") == 0 ) return UI_DESIGN_MEMBER_EDITOR_LIST;
	if ( pNode->iType == UI_DESIGN_NODE_DOCK_PANEL && strcmp(sId, "data.windows") == 0 ) return UI_DESIGN_MEMBER_EDITOR_DOCK;
	if ( pNode->iType == UI_DESIGN_NODE_TABLEGRID ) {
		for ( int i = 0; i < UI_DESIGN_COUNT_OF(g_arrTableEditorProperties); ++i )
			if ( strcmp(sId, g_arrTableEditorProperties[i]) == 0 ) return UI_DESIGN_MEMBER_EDITOR_COLUMNS + i;
	}
	return UI_DESIGN_MEMBER_EDITOR_NONE;
}

static int __uiDesignMemberTextVisible(const ui_design_app_t* pApp)
{
	return pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST ||
		pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK || pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS;
}

static int __uiDesignMemberTextLimit(const ui_design_app_t* pApp)
{
	return (pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK ?
		XUI_DOCK_PANEL_TITLE_CAPACITY : UI_DESIGN_RUNTIME_TEXT_CAPACITY) - 1;
}

static int __uiDesignMemberUsesCodec(const ui_design_app_t* pApp)
{
	return pApp->iMemberEditor != UI_DESIGN_MEMBER_EDITOR_NONE && pApp->iMemberEditor != UI_DESIGN_MEMBER_EDITOR_MERGES;
}

#define UI_DESIGN_TREE_MENU_COPY 1
#define UI_DESIGN_TREE_MENU_CUT 2
#define UI_DESIGN_TREE_MENU_PASTE_CHILD 3
#define UI_DESIGN_TREE_MENU_DELETE 4
#define UI_DESIGN_TREE_MENU_MOVE_UP 5
#define UI_DESIGN_TREE_MENU_MOVE_DOWN 6
#define UI_DESIGN_TREE_MENU_PROMOTE 7

static const xui_combobox_item_t g_arrLayoutTypeEnum[] = {
	{"Manual", XUI_LAYOUT_MANUAL, 1, 0, 0, NULL},
	{"Overlay", XUI_LAYOUT_OVERLAY, 1, 0, 0, NULL},
	{"Row", XUI_LAYOUT_ROW, 1, 0, 0, NULL},
	{"Column", XUI_LAYOUT_COLUMN, 1, 0, 0, NULL},
	{"Flow", XUI_LAYOUT_FLOW, 1, 0, 0, NULL},
	{"Table", XUI_LAYOUT_TABLE, 1, 0, 0, NULL},
	{"Dock", XUI_LAYOUT_DOCK, 1, 0, 0, NULL},
	{"Grid", XUI_LAYOUT_GRID, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrSizeModeEnum[] = {
	{"Fixed", XUI_SIZE_FIXED, 1, 0, 0, NULL},
	{"Content", XUI_SIZE_CONTENT, 1, 0, 0, NULL},
	{"Fill", XUI_SIZE_FILL, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrFlowModeEnum[] = {
	{"Block", XUI_FLOW_BLOCK, 1, 0, 0, NULL},
	{"Inline", XUI_FLOW_INLINE, 1, 0, 0, NULL},
	{"Inline Block", XUI_FLOW_INLINE_BLOCK, 1, 0, 0, NULL},
	{"None", XUI_FLOW_NONE, 1, 0, 0, NULL},
	{"Absolute", XUI_FLOW_ABSOLUTE, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrDockEnum[] = {
	{"None", 0, 1, 0, 0, NULL},
	{"Left", XUI_DOCK_LEFT, 1, 0, 0, NULL},
	{"Top", XUI_DOCK_TOP, 1, 0, 0, NULL},
	{"Right", XUI_DOCK_RIGHT, 1, 0, 0, NULL},
	{"Bottom", XUI_DOCK_BOTTOM, 1, 0, 0, NULL},
	{"Fill", XUI_DOCK_FILL, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrOverflowEnum[] = {
	{"Visible", XUI_OVERFLOW_VISIBLE, 1, 0, 0, NULL},
	{"Hidden", XUI_OVERFLOW_HIDDEN, 1, 0, 0, NULL},
	{"Clip", XUI_OVERFLOW_CLIP, 1, 0, 0, NULL},
	{"Report", XUI_OVERFLOW_REPORT, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrAlignEnum[] = {
	{"Start", XUI_ALIGN_START, 1, 0, 0, NULL},
	{"Center", XUI_ALIGN_CENTER, 1, 0, 0, NULL},
	{"End", XUI_ALIGN_END, 1, 0, 0, NULL},
	{"Stretch", XUI_ALIGN_STRETCH, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrLayerEnum[] = {
	{"Normal", XUI_LAYER_NORMAL, 1, 0, 0, NULL},
	{"Floating", XUI_LAYER_FLOATING, 1, 0, 0, NULL},
	{"Popup", XUI_LAYER_POPUP, 1, 0, 0, NULL},
	{"Modal", XUI_LAYER_MODAL, 1, 0, 0, NULL},
	{"Tooltip", XUI_LAYER_TOOLTIP, 1, 0, 0, NULL},
	{"Drag", XUI_LAYER_DRAG, 1, 0, 0, NULL},
	{"Debug", XUI_LAYER_DEBUG, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrImeModeEnum[] = {
	{"Disabled", XUI_IME_DISABLED, 1, 0, 0, NULL},
	{"Enabled", XUI_IME_ENABLED, 1, 0, 0, NULL},
	{"Auto", XUI_IME_AUTO, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrTooltipAnchorEnum[] = {
	{"Widget Bottom", XUI_TOOLTIP_ANCHOR_WIDGET_BOTTOM, 1, 0, 0, NULL},
	{"Widget Top", XUI_TOOLTIP_ANCHOR_WIDGET_TOP, 1, 0, 0, NULL},
	{"Widget Right", XUI_TOOLTIP_ANCHOR_WIDGET_RIGHT, 1, 0, 0, NULL},
	{"Widget Left", XUI_TOOLTIP_ANCHOR_WIDGET_LEFT, 1, 0, 0, NULL},
	{"Cursor", XUI_TOOLTIP_ANCHOR_CURSOR, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrCachePolicyEnum[] = {
	{"None", XUI_CACHE_POLICY_NONE, 1, 0, 0, NULL},
	{"Self", XUI_CACHE_POLICY_SELF, 1, 0, 0, NULL},
	{"Subtree", XUI_CACHE_POLICY_SUBTREE, 1, 0, 0, NULL},
	{"Auto", XUI_CACHE_POLICY_AUTO, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrFontFormatEnum[] = {
	{"Auto", 0, 1, 0, 0, NULL},
	{"TTF", XUI_FONT_FORMAT_TTF, 1, 0, 0, NULL},
	{"XRF", XUI_FONT_FORMAT_XRF, 1, 0, 0, NULL}
};

typedef struct ui_design_layout_property_def_t {
	const char* sId;
	const char* sName;
	const char* sDescription;
	const char* sDefaultValue;
	int iType;
	const xui_combobox_item_t* pEnumItems;
	int iEnumCount;
} ui_design_layout_property_def_t;

static const ui_design_layout_property_def_t g_arrLayoutProperties[] = {
	{"layout.type", "Layout Type", "Child layout algorithm used by this widget.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrLayoutTypeEnum, UI_DESIGN_COUNT_OF(g_arrLayoutTypeEnum)},
	{"layout.widthMode", "Width Mode", "How parent layouts resolve this widget width.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrSizeModeEnum, UI_DESIGN_COUNT_OF(g_arrSizeModeEnum)},
	{"layout.heightMode", "Height Mode", "How parent layouts resolve this widget height.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrSizeModeEnum, UI_DESIGN_COUNT_OF(g_arrSizeModeEnum)},
	{"layout.flowMode", "Flow Mode", "Flow layout participation mode.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrFlowModeEnum, UI_DESIGN_COUNT_OF(g_arrFlowModeEnum)},
	{"layout.dock", "Dock", "Dock side when parent layout is dock.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrDockEnum, UI_DESIGN_COUNT_OF(g_arrDockEnum)},
	{"layout.overflow", "Overflow", "Overflow policy for child content.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrOverflowEnum, UI_DESIGN_COUNT_OF(g_arrOverflowEnum)},
	{"layout.alignX", "Align X", "Horizontal alignment in parent layouts.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrAlignEnum, UI_DESIGN_COUNT_OF(g_arrAlignEnum)},
	{"layout.alignY", "Align Y", "Vertical alignment in parent layouts.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrAlignEnum, UI_DESIGN_COUNT_OF(g_arrAlignEnum)},
	{"layout.flexGrow", "Flex Grow", "Flex grow factor.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.flexShrink", "Flex Shrink", "Flex shrink factor.", "1", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.gap", "Gap", "Child gap for layout containers.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.gridColumns", "Grid Columns", "Grid layout column count.", "1", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.gridItemWidth", "Grid Item Width", "Grid layout item width.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.gridItemHeight", "Grid Item Height", "Grid layout item height.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.layer", "Layer", "Overlay/rendering layer.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrLayerEnum, UI_DESIGN_COUNT_OF(g_arrLayerEnum)},
	{"layout.zIndex", "Z Index", "Ordering inside the layer.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.preferredWidth", "Preferred Width", "Preferred width for layout measurement. 0 keeps the default.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.preferredHeight", "Preferred Height", "Preferred height for layout measurement. 0 keeps the default.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.minWidth", "Min Width", "Minimum layout width.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.minHeight", "Min Height", "Minimum layout height.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.maxWidth", "Max Width", "Maximum layout width. 0 means unbounded.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.maxHeight", "Max Height", "Maximum layout height. 0 means unbounded.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.marginLeft", "Margin Left", "Left margin.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.marginTop", "Margin Top", "Top margin.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.marginRight", "Margin Right", "Right margin.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.marginBottom", "Margin Bottom", "Bottom margin.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.paddingLeft", "Padding Left", "Left padding.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.paddingTop", "Padding Top", "Top padding.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.paddingRight", "Padding Right", "Right padding.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.paddingBottom", "Padding Bottom", "Bottom padding.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.tableRows", "Table Rows", "Row count for table layout containers.", "1", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.tableColumns", "Table Columns", "Column count for table layout containers.", "1", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.tableRowsConfig", "Table Rows Config", "Rows: index|mode|value|min|max|weight for all table layout rows.", "", XUI_TABLE_CELL_TYPE_CUSTOM, NULL, 0},
	{"layout.tableColumnsConfig", "Table Columns Config", "Rows: index|mode|value|min|max|weight for all table layout columns.", "", XUI_TABLE_CELL_TYPE_CUSTOM, NULL, 0},
	{"layout.tableTrackRow", "Table Track Row", "Row index configured by Table Row Size Mode/Value.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.tableRowSizeMode", "Table Row Size Mode", "Track sizing mode for the selected table row.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrSizeModeEnum, UI_DESIGN_COUNT_OF(g_arrSizeModeEnum)},
	{"layout.tableRowValue", "Table Row Value", "Track value for the selected table row.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.tableTrackColumn", "Table Track Column", "Column index configured by Table Column Size Mode/Value.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.tableColumnSizeMode", "Table Column Size Mode", "Track sizing mode for the selected table column.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrSizeModeEnum, UI_DESIGN_COUNT_OF(g_arrSizeModeEnum)},
	{"layout.tableColumnValue", "Table Column Value", "Track value for the selected table column.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"layout.tableCellRow", "Cell Row", "Table row used by this widget in a table-layout parent.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.tableCellColumn", "Cell Column", "Table column used by this widget in a table-layout parent.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.tableCellRowSpan", "Row Span", "Table row span.", "1", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.tableCellColumnSpan", "Column Span", "Table column span.", "1", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.carouselPage", "Carousel Page", "Page index used when this widget is inside a Carousel parent.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.splitPane", "Split Pane", "Pane index used when this widget is inside a SplitLayout parent.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.tabPage", "Tab Page", "Page index used when this widget is inside a Tabs parent.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.accordionSection", "Accordion Section", "Section index used when this widget is inside an Accordion parent.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"layout.dockWindow", "Dock Window", "Window index used when this widget is inside a DockPanel parent.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0}
};

static const ui_design_layout_property_def_t g_arrCommonWidgetProperties[] = {
	{"common.hitTestVisible", "Hit Test", "Participates in pointer hit-testing.", "true", XUI_TABLE_CELL_TYPE_BOOL, NULL, 0},
	{"common.focusable", "Focusable", "Can receive keyboard focus.", "false", XUI_TABLE_CELL_TYPE_BOOL, NULL, 0},
	{"common.tabStop", "Tab Stop", "Can be reached by tab navigation.", "false", XUI_TABLE_CELL_TYPE_BOOL, NULL, 0},
	{"common.tabIndex", "Tab Index", "Tab navigation order.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"common.focusScope", "Focus Scope", "Creates an independent focus scope.", "false", XUI_TABLE_CELL_TYPE_BOOL, NULL, 0},
	{"common.dragEnabled", "Drag Enabled", "Enables widget drag events.", "false", XUI_TABLE_CELL_TYPE_BOOL, NULL, 0},
	{"common.imeMode", "IME Mode", "Input method mode.", "2", XUI_TABLE_CELL_TYPE_ENUM, g_arrImeModeEnum, UI_DESIGN_COUNT_OF(g_arrImeModeEnum)},
	{"common.tooltipText", "Tooltip", "Text shown by the built-in tooltip.", "", XUI_TABLE_CELL_TYPE_TEXT, NULL, 0},
	{"common.tooltipAnchor", "Tooltip Anchor", "Tooltip placement anchor.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrTooltipAnchorEnum, UI_DESIGN_COUNT_OF(g_arrTooltipAnchorEnum)},
	{"common.tooltipFollowCursor", "Tooltip Follow Cursor", "Repositions the tooltip while the pointer moves.", "false", XUI_TABLE_CELL_TYPE_BOOL, NULL, 0},
	{"common.tooltipDelay", "Tooltip Delay", "Hover delay before opening the tooltip, in seconds.", "0.35", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"common.tooltipOffsetX", "Tooltip Offset X", "Horizontal tooltip offset.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"common.tooltipOffsetY", "Tooltip Offset Y", "Vertical tooltip offset.", "6", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"common.tooltipCustomAnchor", "Tooltip Custom Anchor", "Use an explicit anchor rectangle instead of the widget rectangle.", "false", XUI_TABLE_CELL_TYPE_BOOL, NULL, 0},
	{"common.tooltipAnchorX", "Tooltip Anchor X", "Custom tooltip anchor rectangle X.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"common.tooltipAnchorY", "Tooltip Anchor Y", "Custom tooltip anchor rectangle Y.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"common.tooltipAnchorW", "Tooltip Anchor W", "Custom tooltip anchor rectangle width.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"common.tooltipAnchorH", "Tooltip Anchor H", "Custom tooltip anchor rectangle height.", "0", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"style.name", "Style Name", "Named XUI style applied to this widget.", "", XUI_TABLE_CELL_TYPE_TEXT, NULL, 0},
	{"style.classes", "Style Classes", "Whitespace, comma, or semicolon separated style classes.", "", XUI_TABLE_CELL_TYPE_TEXT, NULL, 0},
	{"style.stateId", "State Id", "Style preview state bitmask: hover=1, active=2, focus=4, disabled=8.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"style.inlineProperties", "Inline Style", "Rows: name|type|value|dirtyFlags. Types: int, float, color, bool, string, token, none.", "", XUI_TABLE_CELL_TYPE_CUSTOM, NULL, 0},
	{"cache.policy", "Cache Policy", "Widget cache policy. Empty/default keeps the control type policy.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrCachePolicyEnum, UI_DESIGN_COUNT_OF(g_arrCachePolicyEnum)},
	{"cache.updateAllStates", "Cache All States", "Update all cached states together.", "false", XUI_TABLE_CELL_TYPE_BOOL, NULL, 0},
	{"cache.clearOnUpdate", "Cache Clear Update", "Clear cache surface before redraw.", "false", XUI_TABLE_CELL_TYPE_BOOL, NULL, 0},
	{"cache.pinned", "Cache Pinned", "Keep cache surfaces pinned in the cache budget.", "false", XUI_TABLE_CELL_TYPE_BOOL, NULL, 0},
	{"cache.clearColor", "Cache Clear Color", "Clear color used when cache clearing is enabled.", "#00000000", XUI_TABLE_CELL_TYPE_COLOR, NULL, 0},
	{"cache.tileWidth", "Cache Tile Width", "Tile width for tiled subtree caching. 0 keeps XUI default.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"cache.tileHeight", "Cache Tile Height", "Tile height for tiled subtree caching. 0 keeps XUI default.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"cache.maxBytes", "Cache Max Bytes", "Maximum bytes for this widget cache. 0 keeps XUI default.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"cache.stateCount", "Cache State Count", "Number of cache states. 0 keeps XUI default.", "0", XUI_TABLE_CELL_TYPE_INT, NULL, 0},
	{"cache.stateIds", "Cache State Ids", "Rows: index|stateId.", "", XUI_TABLE_CELL_TYPE_CUSTOM, NULL, 0}
};

static const ui_design_layout_property_def_t g_arrFontProperties[] = {
	{"font.name", "Registered Name", "Name registered in the XUI context. Empty uses the default font.", "", XUI_TABLE_CELL_TYPE_TEXT, NULL, 0},
	{"font.path", "Font File", "TTF/XRF font file used by this control. When set, it overrides Registered Name.", "", XUI_TABLE_CELL_TYPE_FILE, NULL, 0},
	{"font.size", "Size", "Font size used when Font File is set.", "13", XUI_TABLE_CELL_TYPE_FLOAT, NULL, 0},
	{"font.format", "Format", "Font file format. Auto infers from the file extension.", "0", XUI_TABLE_CELL_TYPE_ENUM, g_arrFontFormatEnum, UI_DESIGN_COUNT_OF(g_arrFontFormatEnum)}
};

static int __uiDesignInspectorHasChildren(ui_design_app_t* pApp, int iNodeId)
{
	int i;

	if ( pApp == NULL ) return 0;
	for ( i = 0; i < pApp->pSession->tModel.iNodeCount; i++ ) {
		if ( pApp->pSession->tModel.arrNodes[i].iParentId == iNodeId ) return 1;
	}
	return 0;
}

static const char* __uiDesignInspectorControlTitle(ui_design_node_type_t iType)
{
	const ui_design_control_desc_t* pDesc;

	pDesc = uiDesignRegistryFind(iType);
	return (pDesc != NULL && pDesc->sTitle != NULL) ? pDesc->sTitle : uiDesignNodeTypeName(iType);
}

static int __uiDesignInspectorMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	(void)pWidget;
	(void)pUser;
	if ( pSize == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pSize = tConstraint;
	if ( pSize->fX <= 0.0f || pSize->fX >= XUI_LAYOUT_UNBOUNDED ) pSize->fX = 300.0f;
	if ( pSize->fY <= 0.0f || pSize->fY >= XUI_LAYOUT_UNBOUNDED ) pSize->fY = 520.0f;
	return XUI_OK;
}

static int __uiDesignInspectorLayoutChildren(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	ui_design_app_t* pApp;
	xui_rect_t tTree;
	xui_rect_t tProps;
	float fTreeH;
	int iRet;

	pApp = (ui_design_app_t*)pUser;
	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	fTreeH = tContentRect.fH * 0.42f;
	if ( fTreeH < UI_DESIGN_INSPECTOR_SPLIT_MIN ) fTreeH = UI_DESIGN_INSPECTOR_SPLIT_MIN;
	if ( fTreeH > tContentRect.fH - UI_DESIGN_INSPECTOR_SPLIT_MIN ) fTreeH = tContentRect.fH - UI_DESIGN_INSPECTOR_SPLIT_MIN;
	if ( fTreeH < 80.0f ) fTreeH = tContentRect.fH * 0.5f;
	tTree = (xui_rect_t){tContentRect.fX, tContentRect.fY, tContentRect.fW, fTreeH};
	tProps = (xui_rect_t){tContentRect.fX, tContentRect.fY + fTreeH + UI_DESIGN_INSPECTOR_GAP, tContentRect.fW, tContentRect.fH - fTreeH - UI_DESIGN_INSPECTOR_GAP};
	if ( pApp->pTree != NULL ) {
		iRet = xuiLayoutArrangeChild(pWidget, pApp->pTree, tTree);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pApp->pPropertyGrid != NULL ) {
		iRet = xuiLayoutArrangeChild(pWidget, pApp->pPropertyGrid, tProps);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static void __uiDesignInspectorFormatNode(const ui_design_node_t* pNode, char* sBuffer, int iCapacity)
{
	if ( (sBuffer == NULL) || (iCapacity <= 0) ) return;
	if ( pNode == NULL ) {
		snprintf(sBuffer, (size_t)iCapacity, "Root");
		return;
	}
	snprintf(sBuffer, (size_t)iCapacity, "%s  %s", __uiDesignInspectorControlTitle(pNode->iType), pNode->sText);
	sBuffer[iCapacity - 1] = '\0';
}

static const ui_design_tree_part_t* __uiDesignInspectorTreePart(const ui_design_app_t* pApp, int iTreeId)
{
	for ( int i = 0; i < pApp->iTreePartCount; ++i ) {
		if ( pApp->pTreeParts[i].iTreeId == iTreeId ) return &pApp->pTreeParts[i];
	}
	return NULL;
}

static int __uiDesignInspectorPartCount(const ui_design_node_t* pNode)
{
	if ( pNode->iType == UI_DESIGN_NODE_SPLIT_LAYOUT ) {
		ui_design_split_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
		return uiDesignSplitReadPanes(pNode, arrPanes);
	}
	if ( pNode->pWidget == NULL ) return 0;
	switch ( pNode->iType ) {
	case UI_DESIGN_NODE_DOCK_PANEL: return xuiDockPanelGetWindowCount(pNode->pWidget);
	case UI_DESIGN_NODE_ACCORDION: return xuiAccordionGetSectionCount(pNode->pWidget);
	case UI_DESIGN_NODE_TABS: return xuiTabsGetItemCount(pNode->pWidget);
	case UI_DESIGN_NODE_TABLEVIEW:
	case UI_DESIGN_NODE_TABLEGRID: return xuiTableViewGetColumnCount(uiDesignRegistryTableView(pNode));
	default: return 0;
	}
}

static const char* __uiDesignInspectorPartTitle(const ui_design_node_t* pNode, int iPart)
{
	switch ( pNode->iType ) {
	case UI_DESIGN_NODE_DOCK_PANEL: return xuiDockPanelGetWindowTitle(pNode->pWidget, iPart);
	case UI_DESIGN_NODE_ACCORDION: return xuiAccordionGetSectionTitle(pNode->pWidget, iPart);
	case UI_DESIGN_NODE_TABS: return xuiTabsGetItemText(pNode->pWidget, iPart);
	case UI_DESIGN_NODE_TABLEVIEW:
	case UI_DESIGN_NODE_TABLEGRID: {
		const xui_table_view_column_t* pColumn = xuiTableViewGetColumn(uiDesignRegistryTableView(pNode), iPart);
		return pColumn != NULL ? pColumn->sTitle : NULL;
	}
	default: return NULL;
	}
}

static int __uiDesignInspectorChildPart(const ui_design_node_t* pParent, const ui_design_node_t* pChild, int iCount)
{
	if ( pParent->iType == UI_DESIGN_NODE_SPLIT_LAYOUT ) return uiDesignSplitChildPane(pParent, pChild);
	xui_widget pAttached = pChild->pWidget != NULL ? xuiWidgetGetParent(pChild->pWidget) : NULL;
	for ( int i = 0; pAttached != NULL && i < iCount; ++i ) {
		xui_widget pHost = NULL;
		if ( pParent->iType == UI_DESIGN_NODE_DOCK_PANEL ) pHost = xuiDockPanelGetWindowClient(pParent->pWidget, i);
		else if ( pParent->iType == UI_DESIGN_NODE_ACCORDION ) pHost = xuiAccordionGetSectionWidget(pParent->pWidget, i);
		else if ( pParent->iType == UI_DESIGN_NODE_TABS ) pHost = xuiTabsGetPageWidget(pParent->pWidget, i);
		if ( pHost == pAttached ) return i;
	}
	return -1;
}

static int __uiDesignInspectorRefreshTree(ui_design_app_t* pApp)
{
	ui_design_split_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
	int arrPaneStarts[UI_DESIGN_MAX_NODES] = {0};
	int arrPaneCounts[UI_DESIGN_MAX_NODES] = {0};
	unsigned char arrAdded[UI_DESIGN_MAX_NODES] = {0};
	int iNextTreeId = INT_MAX;
	int iSelected;
	int iCapacity;
	int iRemaining;
	int iCount = 1;
	int iRet;
	xui_tree_view_node_t* pRows;
	char (*pText)[160];
	const ui_design_model_t* pModel;

	if ( pApp == NULL || pApp->pTree == NULL ) return XUI_OK;
	pModel = &pApp->pSession->tModel;
	iRemaining = pModel->iNodeCount;
	iSelected = pModel->iSelectedId;
	iCapacity = 1 + iRemaining;
	for ( int i = 0; i < iRemaining; ++i ) {
		arrPaneCounts[i] = __uiDesignInspectorPartCount(&pModel->arrNodes[i]);
		iCapacity += arrPaneCounts[i];
	}
	int iPartCount = iCapacity - 1 - iRemaining;
	if ( iPartCount > pApp->iTreePartCapacity ) {
		ui_design_tree_part_t* pParts = realloc(pApp->pTreeParts, sizeof(*pParts) * (size_t)iPartCount);
		if ( pParts == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		pApp->pTreeParts = pParts;
		pApp->iTreePartCapacity = iPartCount;
	}
	pRows = calloc((size_t)iCapacity, sizeof(*pRows));
	pText = calloc((size_t)iCapacity, sizeof(*pText));
	if ( pRows == NULL || pText == NULL ) {
		free(pRows);
		free(pText);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pApp->iTreePartCount = 0;
	pRows[0].iParent = -1;
	pRows[0].sText = "Root";
	pRows[0].bExpanded = pRows[0].bEnabled = pRows[0].bIconReserved = 1;
	pRows[0].bHasChildren = iRemaining > 0;
	while ( iRemaining > 0 ) {
		int iBefore = iRemaining;
		for ( int i = 0; i < pModel->iNodeCount; ++i ) {
			const ui_design_node_t* pNode = &pModel->arrNodes[i];
			const ui_design_node_t* pParent;
			int iParent = pNode->iParentId;
			if ( arrAdded[i] ) continue;
			pParent = uiDesignModelGetNodeConst(pModel, iParent);
			if ( pParent != NULL ) {
				int iIndex = (int)(pParent - pModel->arrNodes);
				if ( !arrAdded[iIndex] ) continue;
				if ( arrPaneCounts[iIndex] > 0 ) {
					int iPart = __uiDesignInspectorChildPart(pParent, pNode, arrPaneCounts[iIndex]);
					if ( iPart >= 0 && iPart < arrPaneCounts[iIndex] ) {
						const ui_design_tree_part_t* pPane = &pApp->pTreeParts[arrPaneStarts[iIndex] + iPart];
						iParent = pPane->iTreeId;
						pRows[pPane->iRow].bHasChildren = 1;
					}
				}
			}
			__uiDesignInspectorFormatNode(pNode, pText[iCount], sizeof(pText[iCount]));
			pRows[iCount].iId = pNode->iId;
			pRows[iCount].iParent = iParent;
			pRows[iCount].sText = pText[iCount];
			pRows[iCount].bExpanded = pRows[iCount].bEnabled = pRows[iCount].bIconReserved = 1;
			pRows[iCount].bHasChildren = arrPaneCounts[i] > 0 || __uiDesignInspectorHasChildren(pApp, pNode->iId);
			++iCount;
			if ( arrPaneCounts[i] > 0 ) {
				int bSplit = pNode->iType == UI_DESIGN_NODE_SPLIT_LAYOUT;
				if ( bSplit ) (void)uiDesignSplitReadPanes(pNode, arrPanes);
				arrPaneStarts[i] = pApp->iTreePartCount;
				for ( int j = 0; j < arrPaneCounts[i]; ++j ) {
					ui_design_tree_part_t* pPane = &pApp->pTreeParts[pApp->iTreePartCount++];
					while ( uiDesignModelGetNodeConst(pModel, iNextTreeId) != NULL ) --iNextTreeId;
					*pPane = (ui_design_tree_part_t){iNextTreeId--, pNode->iId, bSplit ? arrPanes[j].iId : j + 1, iCount};
					const char* sTitle = bSplit ? arrPanes[j].sTitle : __uiDesignInspectorPartTitle(pNode, j);
					if ( sTitle != NULL && sTitle[0] != '\0' ) snprintf(pText[iCount], sizeof(*pText), "%.*s", (int)sizeof(*pText) - 1, sTitle);
					else snprintf(pText[iCount], sizeof(*pText), "Item %d", j + 1);
					pRows[iCount].iId = pPane->iTreeId;
					pRows[iCount].iParent = pNode->iId;
					pRows[iCount].sText = pText[iCount];
					pRows[iCount].bExpanded = pRows[iCount].bEnabled = pRows[iCount].bIconReserved = 1;
					if ( pNode->iId == pModel->iSelectedId && pNode->iId == pApp->iSelectedPartNodeId &&
					     pPane->iPaneId == pApp->iSelectedPartId ) iSelected = pPane->iTreeId;
					++iCount;
				}
			}
			arrAdded[i] = 1;
			--iRemaining;
		}
		if ( iRemaining == iBefore ) break;
	}
	pApp->bSyncingTree = 1;
	iRet = xuiTreeViewSetNodes(pApp->pTree, pRows, iCount);
	if ( iRet == XUI_OK ) iRet = xuiTreeViewSetSelected(pApp->pTree, iSelected);
	if ( iRet == XUI_OK ) (void)xuiTreeViewEnsureVisible(pApp->pTree, iSelected);
	pApp->bSyncingTree = 0;
	free(pRows);
	free(pText);
	return iRet;
}

static int __uiDesignInspectorAddProperty(xui_widget pGrid, int iCategory, const char* sId, const char* sName, const char* sDescription, int iType, const char* sValue, int iFlags)
{
	xui_property_desc_t tProp;

	if ( pGrid == NULL ) return -1;
	memset(&tProp, 0, sizeof(tProp));
	tProp.sId = sId;
	tProp.sName = sName;
	tProp.sDescription = sDescription;
	tProp.iType = iType;
	tProp.sValue = sValue;
	tProp.sDefaultValue = sValue;
	tProp.iFlags = iFlags;
	return xuiPropertyGridAddProperty(pGrid, iCategory, &tProp);
}

/* Help and Reset share the registry's default, not the currently edited value. */
static int __uiDesignInspectorAddMetadataProperty(xui_widget grid, int category,
	const char* id, const char* name, const char* description, int type,
	const char* value, const char* defaultValue)
{
	xui_property_desc_t property = {0};
	char help[XUI_PROPERTY_GRID_DESCRIPTION_CAPACITY];
	snprintf(help, sizeof(help), "Default: %.60s\n%.170s", defaultValue ? defaultValue : "", description ? description : "");
	property.sId = id;
	property.sName = name;
	property.sDescription = help;
	property.iType = type;
	property.sValue = value;
	property.sDefaultValue = defaultValue;
	return xuiPropertyGridAddProperty(grid, category, &property);
}

static int __uiDesignInspectorEnsureCategory(xui_widget pGrid, const char* sId, const char* sName)
{
	int iCategory;

	if ( (pGrid == NULL) || (sId == NULL) || (sName == NULL) ) return -1;
	iCategory = xuiPropertyGridFindCategory(pGrid, sId);
	if ( iCategory >= 0 ) return iCategory;
	return xuiPropertyGridAddCategory(pGrid, sId, sName, 1);
}

static void __uiDesignInspectorSetEnumConfig(xui_widget pGrid, int iProperty, const xui_combobox_item_t* pItems, int iCount, const char* sValue)
{
	xui_table_grid_editor_config_t tConfig;

	if ( (pGrid == NULL) || (iProperty < 0) || (pItems == NULL) || (iCount <= 0) ) return;
	memset(&tConfig, 0, sizeof(tConfig));
	tConfig.arrEnumItemData = pItems;
	tConfig.iEnumItemCount = iCount;
	tConfig.bEnumUseValue = 1;
	tConfig.iEnumSelectedValue = (sValue != NULL) ? atoi(sValue) : 0;
	(void)xuiPropertyGridSetEditorConfig(pGrid, iProperty, &tConfig);
}

typedef struct ui_design_complex_schema_t {
	int bStructured;
	char cDelimiter;
	const char* sColumns;
	int bExplodeCommaRows;
	int bTreeIndentRows;
	int bCascaderPathRows;
} ui_design_complex_schema_t;

typedef struct ui_design_complex_column_config_t {
	int iType;
	int bRequired;
	int bRangeSet;
	float fMin;
	float fMax;
	int iPrecision;
	const xui_combobox_item_t* pEnumItems;
	int iEnumCount;
	int bEnumUseValue;
} ui_design_complex_column_config_t;

static const xui_combobox_item_t g_arrComplexAlignEnum[] = {
	{"left", 0, 1, 0, 0, NULL},
	{"center", 0, 1, 0, 0, NULL},
	{"right", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexInputDecorationSideEnum[] = {
	{"leading", 0, 1, 0, 0, NULL},
	{"trailing", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexInputDecorationKindEnum[] = {
	{"none", 0, 1, 0, 0, NULL},
	{"icon", 0, 1, 0, 0, NULL},
	{"text", 0, 1, 0, 0, NULL},
	{"texture", 0, 1, 0, 0, NULL},
	{"clear", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexInputDecorationVisibleEnum[] = {
	{"always", 0, 1, 0, 0, NULL},
	{"notEmpty", 0, 1, 0, 0, NULL},
	{"focused", 0, 1, 0, 0, NULL},
	{"focusedNotEmpty", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexInputDecorationIconEnum[] = {
	{"none", 0, 1, 0, 0, NULL},
	{"search", 0, 1, 0, 0, NULL},
	{"user", 0, 1, 0, 0, NULL},
	{"lock", 0, 1, 0, 0, NULL},
	{"eye", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexInputMenuCommandEnum[] = {
	{"undo", 0, 1, 0, 0, NULL},
	{"redo", 0, 1, 0, 0, NULL},
	{"cut", 0, 1, 0, 0, NULL},
	{"copy", 0, 1, 0, 0, NULL},
	{"paste", 0, 1, 0, 0, NULL},
	{"delete", 0, 1, 0, 0, NULL},
	{"selectAll", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexCodeEditMenuCommandEnum[] = {
	{"undo", 0, 1, 0, 0, NULL},
	{"redo", 0, 1, 0, 0, NULL},
	{"cut", 0, 1, 0, 0, NULL},
	{"copy", 0, 1, 0, 0, NULL},
	{"paste", 0, 1, 0, 0, NULL},
	{"delete", 0, 1, 0, 0, NULL},
	{"selectAll", 0, 1, 0, 0, NULL},
	{"find", 0, 1, 0, 0, NULL},
	{"replace", 0, 1, 0, 0, NULL},
	{"gotoLine", 0, 1, 0, 0, NULL},
	{"toggleComment", 0, 1, 0, 0, NULL},
	{"toggleFold", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexTerminalMenuCommandEnum[] = {
	{"copy", 0, 1, 0, 0, NULL},
	{"paste", 0, 1, 0, 0, NULL},
	{"selectAll", 0, 1, 0, 0, NULL},
	{"clearScreen", 0, 1, 0, 0, NULL},
	{"clearScrollback", 0, 1, 0, 0, NULL},
	{"find", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexDockPanelMenuCommandEnum[] = {
	{"float", 0, 1, 0, 0, NULL},
	{"autoHide", 0, 1, 0, 0, NULL},
	{"close", 0, 1, 0, 0, NULL},
	{"closeOthers", 0, 1, 0, 0, NULL},
	{"closeAll", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexDockPanelTooltipEnum[] = {
	{"close", 0, 1, 0, 0, NULL},
	{"autoHide", 0, 1, 0, 0, NULL},
	{"options", 0, 1, 0, 0, NULL},
	{"moreTabs", 0, 1, 0, 0, NULL},
	{"dock", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexMsgBoxButtonTitleEnum[] = {
	{"ok", 0, 1, 0, 0, NULL},
	{"cancel", 0, 1, 0, 0, NULL},
	{"yes", 0, 1, 0, 0, NULL},
	{"no", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexFileDialogTextTargetEnum[] = {
	{"ok", 0, 1, 0, 0, NULL},
	{"cancel", 0, 1, 0, 0, NULL},
	{"up", 0, 1, 0, 0, NULL},
	{"refresh", 0, 1, 0, 0, NULL},
	{"path", 0, 1, 0, 0, NULL},
	{"file", 0, 1, 0, 0, NULL},
	{"folder", 0, 1, 0, 0, NULL},
	{"type", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexFileDialogEntryKindEnum[] = {
	{"file", 0, 1, 0, 0, NULL},
	{"folder", 0, 1, 0, 0, NULL},
	{"image", 0, 1, 0, 0, NULL},
	{"script", 0, 1, 0, 0, NULL},
	{"document", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexTimelineMenuCommandEnum[] = {
	{"rename", 0, 1, 0, 0, NULL},
	{"visible", 0, 1, 0, 0, NULL},
	{"locked", 0, 1, 0, 0, NULL},
	{"addLayer", 0, 1, 0, 0, NULL},
	{"deleteLayer", 0, 1, 0, 0, NULL},
	{"moveUp", 0, 1, 0, 0, NULL},
	{"moveDown", 0, 1, 0, 0, NULL},
	{"insertFrame", 0, 1, 0, 0, NULL},
	{"insertKeyframe", 0, 1, 0, 0, NULL},
	{"insertBlankKeyframe", 0, 1, 0, 0, NULL},
	{"clearKeyframe", 0, 1, 0, 0, NULL},
	{"createSpan", 0, 1, 0, 0, NULL},
	{"createSpanFromSelection", 0, 1, 0, 0, NULL},
	{"clearSpan", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexStyleValueTypeEnum[] = {
	{"none", 0, 1, 0, 0, NULL},
	{"int", 0, 1, 0, 0, NULL},
	{"float", 0, 1, 0, 0, NULL},
	{"color", 0, 1, 0, 0, NULL},
	{"bool", 0, 1, 0, 0, NULL},
	{"string", 0, 1, 0, 0, NULL},
	{"token", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexSplitPaneModeEnum[] = {
	{"grow", 0, 1, 0, 0, NULL},
	{"fixed", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexDockSideEnum[] = {
	{"fill", 0, 1, 0, 0, NULL},
	{"left", 0, 1, 0, 0, NULL},
	{"right", 0, 1, 0, 0, NULL},
	{"top", 0, 1, 0, 0, NULL},
	{"bottom", 0, 1, 0, 0, NULL},
	{"none", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexDockRegionEnum[] = {
	{"document", 0, 1, 0, 0, NULL},
	{"left", 0, 1, 0, 0, NULL},
	{"right", 0, 1, 0, 0, NULL},
	{"top", 0, 1, 0, 0, NULL},
	{"bottom", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexDockSizeModeEnum[] = {
	{"portion", 0, 1, 0, 0, NULL},
	{"pixel", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexTimelineKindEnum[] = {
	{"layer", 0, 1, 0, 0, NULL},
	{"frame", 0, 1, 0, 0, NULL},
	{"span", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexTimelineFrameEnum[] = {
	{"empty", 0, 1, 0, 0, NULL},
	{"normal", 0, 1, 0, 0, NULL},
	{"key", 0, 1, 0, 0, NULL},
	{"blank", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexTimelineSpanEnum[] = {
	{"custom", 0, 1, 0, 0, NULL},
	{"motion", 0, 1, 0, 0, NULL},
	{"shape", 0, 1, 0, 0, NULL},
	{"event", 0, 1, 0, 0, NULL},
	{"audio", 0, 1, 0, 0, NULL},
	{"hold", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexMessageTypeEnum[] = {
	{"other", 0, 1, 0, 0, NULL},
	{"self", 0, 1, 0, 0, NULL},
	{"system", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexChartSeriesTypeEnum[] = {
	{"line", 0, 1, 0, 0, NULL},
	{"bar", 0, 1, 0, 0, NULL},
	{"pie", 0, 1, 0, 0, NULL},
	{"scatter", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexChartSymbolEnum[] = {
	{"none", 0, 1, 0, 0, NULL},
	{"circle", 0, 1, 0, 0, NULL},
	{"rect", 0, 1, 0, 0, NULL},
	{"triangle", 0, 1, 0, 0, NULL},
	{"diamond", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexCanvasCommandEnum[] = {
	{"clear", 0, 1, 0, 0, NULL},
	{"clearRect", 0, 1, 0, 0, NULL},
	{"surface", 0, 1, 0, 0, NULL},
	{"point", 0, 1, 0, 0, NULL},
	{"line", 0, 1, 0, 0, NULL},
	{"rect", 0, 1, 0, 0, NULL},
	{"rectFill", 0, 1, 0, 0, NULL},
	{"circle", 0, 1, 0, 0, NULL},
	{"circleFill", 0, 1, 0, 0, NULL},
	{"triangle", 0, 1, 0, 0, NULL},
	{"triangleFill", 0, 1, 0, 0, NULL},
	{"text", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexToastTypeEnum[] = {
	{"info", 0, 1, 0, 0, NULL},
	{"success", 0, 1, 0, 0, NULL},
	{"warning", 0, 1, 0, 0, NULL},
	{"error", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexPropertyTypeEnum[] = {
	{"text", 0, 1, 0, 0, NULL},
	{"int", 0, 1, 0, 0, NULL},
	{"float", 0, 1, 0, 0, NULL},
	{"bool", 0, 1, 0, 0, NULL},
	{"textarea", 0, 1, 0, 0, NULL},
	{"date", 0, 1, 0, 0, NULL},
	{"time", 0, 1, 0, 0, NULL},
	{"datetime", 0, 1, 0, 0, NULL},
	{"enum", 0, 1, 0, 0, NULL},
	{"color", 0, 1, 0, 0, NULL},
	{"picker", 0, 1, 0, 0, NULL},
	{"custom", 0, 1, 0, 0, NULL},
	{"file", 0, 1, 0, 0, NULL},
	{"image", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexDateModeEnum[] = {
	{"date", XUI_DATE_PICKER_MODE_DATE, 1, 0, 0, NULL},
	{"time", XUI_DATE_PICKER_MODE_TIME, 1, 0, 0, NULL},
	{"datetime", XUI_DATE_PICKER_MODE_DATETIME, 1, 0, 0, NULL},
	{"dateRange", XUI_DATE_PICKER_MODE_DATE_RANGE, 1, 0, 0, NULL},
	{"timeRange", XUI_DATE_PICKER_MODE_TIME_RANGE, 1, 0, 0, NULL},
	{"datetimeRange", XUI_DATE_PICKER_MODE_DATETIME_RANGE, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexJoystickChannelEnum[] = {
	{"left", XUI_VIRTUAL_JOYSTICK_CHANNEL_LEFT, 1, 0, 0, NULL},
	{"right", XUI_VIRTUAL_JOYSTICK_CHANNEL_RIGHT, 1, 0, 0, NULL},
	{"up", XUI_VIRTUAL_JOYSTICK_CHANNEL_UP, 1, 0, 0, NULL},
	{"down", XUI_VIRTUAL_JOYSTICK_CHANNEL_DOWN, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexFlowRouteEnum[] = {
	{"Auto", XUI_FLOW_ROUTE_AUTO, 1, 0, 0, NULL},
	{"Straight", XUI_FLOW_ROUTE_STRAIGHT, 1, 0, 0, NULL},
	{"Orthogonal", XUI_FLOW_ROUTE_ORTHOGONAL, 1, 0, 0, NULL},
	{"Bezier", XUI_FLOW_ROUTE_BEZIER, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexFlowDirectionEnum[] = {
	{"input", XUI_FLOW_PORT_INPUT, 1, 0, 0, NULL},
	{"output", XUI_FLOW_PORT_OUTPUT, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexFlowKindEnum[] = {
	{"control", XUI_FLOW_PORT_CONTROL, 1, 0, 0, NULL},
	{"data", XUI_FLOW_PORT_DATA, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexFlowNodeRunEnum[] = {
	{"idle", XUI_WORKFLOW_NODE_RUN_IDLE, 1, 0, 0, NULL},
	{"queued", XUI_WORKFLOW_NODE_RUN_QUEUED, 1, 0, 0, NULL},
	{"running", XUI_WORKFLOW_NODE_RUN_RUNNING, 1, 0, 0, NULL},
	{"success", XUI_WORKFLOW_NODE_RUN_SUCCESS, 1, 0, 0, NULL},
	{"failed", XUI_WORKFLOW_NODE_RUN_FAILED, 1, 0, 0, NULL},
	{"skipped", XUI_WORKFLOW_NODE_RUN_SKIPPED, 1, 0, 0, NULL},
	{"warning", XUI_WORKFLOW_NODE_RUN_WARNING, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexFlowEdgeRunEnum[] = {
	{"idle", XUI_WORKFLOW_EDGE_RUN_IDLE, 1, 0, 0, NULL},
	{"active", XUI_WORKFLOW_EDGE_RUN_ACTIVE, 1, 0, 0, NULL},
	{"taken", XUI_WORKFLOW_EDGE_RUN_TAKEN, 1, 0, 0, NULL},
	{"skipped", XUI_WORKFLOW_EDGE_RUN_SKIPPED, 1, 0, 0, NULL},
	{"invalid", XUI_WORKFLOW_EDGE_RUN_INVALID, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexWorkflowConfigKindEnum[] = {
	{"string", XUI_WORKFLOW_CONFIG_FIELD_STRING, 1, 0, 0, NULL},
	{"textarea", XUI_WORKFLOW_CONFIG_FIELD_TEXTAREA, 1, 0, 0, NULL},
	{"int", XUI_WORKFLOW_CONFIG_FIELD_INT, 1, 0, 0, NULL},
	{"float", XUI_WORKFLOW_CONFIG_FIELD_FLOAT, 1, 0, 0, NULL},
	{"bool", XUI_WORKFLOW_CONFIG_FIELD_BOOL, 1, 0, 0, NULL},
	{"expression", XUI_WORKFLOW_CONFIG_FIELD_EXPRESSION, 1, 0, 0, NULL},
	{"select", XUI_WORKFLOW_CONFIG_FIELD_SELECT, 1, 0, 0, NULL},
	{"multiSelect", XUI_WORKFLOW_CONFIG_FIELD_MULTI_SELECT, 1, 0, 0, NULL},
	{"variableRef", XUI_WORKFLOW_CONFIG_FIELD_VARIABLE_REF, 1, 0, 0, NULL},
	{"nodeOutputRef", XUI_WORKFLOW_CONFIG_FIELD_NODE_OUTPUT_REF, 1, 0, 0, NULL},
	{"object", XUI_WORKFLOW_CONFIG_FIELD_OBJECT, 1, 0, 0, NULL},
	{"array", XUI_WORKFLOW_CONFIG_FIELD_ARRAY, 1, 0, 0, NULL},
	{"group", XUI_WORKFLOW_CONFIG_FIELD_GROUP, 1, 0, 0, NULL},
	{"tabs", XUI_WORKFLOW_CONFIG_FIELD_TABS, 1, 0, 0, NULL},
	{"conditionBuilder", XUI_WORKFLOW_CONFIG_FIELD_CONDITION_BUILDER, 1, 0, 0, NULL},
	{"mappingBuilder", XUI_WORKFLOW_CONFIG_FIELD_MAPPING_BUILDER, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexDiagnosticSeverityEnum[] = {
	{"error", XUI_CODE_DIAGNOSTIC_ERROR, 1, 0, 0, NULL},
	{"warning", XUI_CODE_DIAGNOSTIC_WARNING, 1, 0, 0, NULL},
	{"info", XUI_CODE_DIAGNOSTIC_INFO, 1, 0, 0, NULL},
	{"hint", XUI_CODE_DIAGNOSTIC_HINT, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexCodeStyleEnum[] = {
	{"default", XUI_CODE_STYLE_DEFAULT, 1, 0, 0, NULL},
	{"keyword", XUI_CODE_STYLE_KEYWORD, 1, 0, 0, NULL},
	{"type", XUI_CODE_STYLE_TYPE, 1, 0, 0, NULL},
	{"identifier", XUI_CODE_STYLE_IDENTIFIER, 1, 0, 0, NULL},
	{"number", XUI_CODE_STYLE_NUMBER, 1, 0, 0, NULL},
	{"string", XUI_CODE_STYLE_STRING, 1, 0, 0, NULL},
	{"char", XUI_CODE_STYLE_CHAR, 1, 0, 0, NULL},
	{"comment", XUI_CODE_STYLE_COMMENT, 1, 0, 0, NULL},
	{"preprocessor", XUI_CODE_STYLE_PREPROCESSOR, 1, 0, 0, NULL},
	{"operator", XUI_CODE_STYLE_OPERATOR, 1, 0, 0, NULL},
	{"brace", XUI_CODE_STYLE_BRACE, 1, 0, 0, NULL},
	{"error", XUI_CODE_STYLE_ERROR, 1, 0, 0, NULL},
	{"selection", XUI_CODE_STYLE_SELECTION, 1, 0, 0, NULL},
	{"currentLine", XUI_CODE_STYLE_CURRENT_LINE, 1, 0, 0, NULL},
	{"searchResult", XUI_CODE_STYLE_SEARCH_RESULT, 1, 0, 0, NULL},
	{"matchedBrace", XUI_CODE_STYLE_MATCHED_BRACE, 1, 0, 0, NULL},
	{"margin", XUI_CODE_STYLE_MARGIN, 1, 0, 0, NULL},
	{"lineNumber", XUI_CODE_STYLE_LINE_NUMBER, 1, 0, 0, NULL},
	{"foldIcon", XUI_CODE_STYLE_FOLD_ICON, 1, 0, 0, NULL},
	{"marker", XUI_CODE_STYLE_MARKER, 1, 0, 0, NULL},
	{"diagnosticError", XUI_CODE_STYLE_DIAGNOSTIC_ERROR, 1, 0, 0, NULL},
	{"diagnosticWarning", XUI_CODE_STYLE_DIAGNOSTIC_WARNING, 1, 0, 0, NULL},
	{"diagnosticInfo", XUI_CODE_STYLE_DIAGNOSTIC_INFO, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexCodeTokenEnum[] = {
	{"text", XUI_CODE_TOKEN_TEXT, 1, 0, 0, NULL},
	{"keyword", XUI_CODE_TOKEN_KEYWORD, 1, 0, 0, NULL},
	{"type", XUI_CODE_TOKEN_TYPE, 1, 0, 0, NULL},
	{"identifier", XUI_CODE_TOKEN_IDENTIFIER, 1, 0, 0, NULL},
	{"number", XUI_CODE_TOKEN_NUMBER, 1, 0, 0, NULL},
	{"string", XUI_CODE_TOKEN_STRING, 1, 0, 0, NULL},
	{"char", XUI_CODE_TOKEN_CHAR, 1, 0, 0, NULL},
	{"comment", XUI_CODE_TOKEN_COMMENT, 1, 0, 0, NULL},
	{"preprocessor", XUI_CODE_TOKEN_PREPROCESSOR, 1, 0, 0, NULL},
	{"operator", XUI_CODE_TOKEN_OPERATOR, 1, 0, 0, NULL},
	{"brace", XUI_CODE_TOKEN_BRACE, 1, 0, 0, NULL},
	{"error", XUI_CODE_TOKEN_ERROR, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexCodeMarkerEnum[] = {
	{"breakpoint", XUI_CODE_MARKER_BREAKPOINT, 1, 0, 0, NULL},
	{"breakpointDisabled", XUI_CODE_MARKER_BREAKPOINT_DISABLED, 1, 0, 0, NULL},
	{"executionLine", XUI_CODE_MARKER_EXECUTION_LINE, 1, 0, 0, NULL},
	{"bookmark", XUI_CODE_MARKER_BOOKMARK, 1, 0, 0, NULL},
	{"modifiedLine", XUI_CODE_MARKER_MODIFIED_LINE, 1, 0, 0, NULL},
	{"savedLine", XUI_CODE_MARKER_SAVED_LINE, 1, 0, 0, NULL},
	{"errorLine", XUI_CODE_MARKER_ERROR_LINE, 1, 0, 0, NULL},
	{"warningLine", XUI_CODE_MARKER_WARNING_LINE, 1, 0, 0, NULL},
	{"infoLine", XUI_CODE_MARKER_INFO_LINE, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexCodeIndicatorStyleEnum[] = {
	{"squiggle", XUI_CODE_INDICATOR_SQUIGGLE, 1, 0, 0, NULL},
	{"underline", XUI_CODE_INDICATOR_UNDERLINE, 1, 0, 0, NULL},
	{"box", XUI_CODE_INDICATOR_BOX, 1, 0, 0, NULL},
	{"roundedBox", XUI_CODE_INDICATOR_ROUNDED_BOX, 1, 0, 0, NULL},
	{"background", XUI_CODE_INDICATOR_BACKGROUND, 1, 0, 0, NULL},
	{"textForeground", XUI_CODE_INDICATOR_TEXT_FOREGROUND, 1, 0, 0, NULL},
	{"searchResult", XUI_CODE_INDICATOR_SEARCH_RESULT, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexCodeMarginKindEnum[] = {
	{"change", XUI_CODE_MARGIN_CHANGE, 1, 0, 0, NULL},
	{"marker", XUI_CODE_MARGIN_MARKER, 1, 0, 0, NULL},
	{"fold", XUI_CODE_MARGIN_FOLD, 1, 0, 0, NULL},
	{"lineNumber", XUI_CODE_MARGIN_LINE_NUMBER, 1, 0, 0, NULL},
	{"diagnostic", XUI_CODE_MARGIN_DIAGNOSTIC, 1, 0, 0, NULL},
	{"custom", XUI_CODE_MARGIN_CUSTOM, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexStatusSectionEnum[] = {
	{"left", 0, 1, 0, 0, NULL},
	{"center", 0, 1, 0, 0, NULL},
	{"right", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexStatusTypeEnum[] = {
	{"text", 0, 1, 0, 0, NULL},
	{"progress", 0, 1, 0, 0, NULL},
	{"spacer", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexToolbarTypeEnum[] = {
	{"button", 0, 1, 0, 0, NULL},
	{"toggle", 0, 1, 0, 0, NULL},
	{"separator", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexMenuTypeEnum[] = {
	{"normal", 0, 1, 0, 0, NULL},
	{"check", 0, 1, 0, 0, NULL},
	{"radio", 0, 1, 0, 0, NULL},
	{"separator", 0, 1, 0, 0, NULL},
	{"submenu", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexButtonSemanticEnum[] = {
	{"default", 0, 1, 0, 0, NULL},
	{"primary", 0, 1, 0, 0, NULL},
	{"danger", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexButtonPatchStateEnum[] = {
	{"normal", 0, 1, 0, 0, NULL},
	{"hover", 0, 1, 0, 0, NULL},
	{"active", 0, 1, 0, 0, NULL},
	{"focus", 0, 1, 0, 0, NULL},
	{"disabled", 0, 1, 0, 0, NULL},
	{"checked", 0, 1, 0, 0, NULL}
};

static const xui_combobox_item_t g_arrComplexNinePatchModeEnum[] = {
	{"stretch", 0, 1, 0, 0, NULL},
	{"tile", 0, 1, 0, 0, NULL}
};

static int __uiDesignComplexLower(int c)
{
	if ( c >= 'A' && c <= 'Z' ) return c - 'A' + 'a';
	return c;
}

static int __uiDesignComplexEquals(const char* sA, const char* sB)
{
	if ( (sA == NULL) || (sB == NULL) ) return 0;
	return strcmp(sA, sB) == 0;
}

static int __uiDesignComplexTextEqualsNoCase(const char* sA, const char* sB)
{
	int a;
	int b;

	if ( (sA == NULL) || (sB == NULL) ) return 0;
	while ( sA[0] != 0 && sB[0] != 0 ) {
		a = __uiDesignComplexLower((unsigned char)sA[0]);
		b = __uiDesignComplexLower((unsigned char)sB[0]);
		if ( a != b ) return 0;
		++sA;
		++sB;
	}
	return sA[0] == 0 && sB[0] == 0;
}

static int __uiDesignComplexContainsNoCase(const char* sText, const char* sNeedle)
{
	char sHay[128];
	char sSub[64];
	int i;

	if ( (sText == NULL) || (sNeedle == NULL) ) return 0;
	for ( i = 0; sText[i] != 0 && i < (int)sizeof(sHay) - 1; ++i ) {
		sHay[i] = (char)__uiDesignComplexLower((unsigned char)sText[i]);
	}
	sHay[i] = 0;
	for ( i = 0; sNeedle[i] != 0 && i < (int)sizeof(sSub) - 1; ++i ) {
		sSub[i] = (char)__uiDesignComplexLower((unsigned char)sNeedle[i]);
	}
	sSub[i] = 0;
	return strstr(sHay, sSub) != NULL;
}

static void __uiDesignComplexCopy(char* sDst, int iCapacity, const char* sSrc)
{
	if ( (sDst == NULL) || (iCapacity <= 0) ) return;
	if ( sSrc == NULL ) sSrc = "";
	snprintf(sDst, (size_t)iCapacity, "%s", sSrc);
	sDst[iCapacity - 1] = '\0';
}

static void __uiDesignComplexTrim(char* sText)
{
	char* sStart;
	char* sEnd;
	size_t n;

	if ( sText == NULL ) return;
	sStart = sText;
	while ( sStart[0] == ' ' || sStart[0] == '\t' || sStart[0] == '\r' ) ++sStart;
	sEnd = sStart + strlen(sStart);
	while ( sEnd > sStart && (sEnd[-1] == ' ' || sEnd[-1] == '\t' || sEnd[-1] == '\r') ) --sEnd;
	n = (size_t)(sEnd - sStart);
	if ( sStart != sText && n > 0 ) memmove(sText, sStart, n);
	sText[n] = '\0';
}

static int __uiDesignComplexColumnType(const char* sTitle)
{
	if ( __uiDesignComplexContainsNoCase(sTitle, "color") || __uiDesignComplexContainsNoCase(sTitle, "colour") ) {
		return XUI_TABLE_CELL_TYPE_COLOR;
	}
	if ( __uiDesignComplexContainsNoCase(sTitle, "visible") ||
	     __uiDesignComplexContainsNoCase(sTitle, "enabled") ||
	     __uiDesignComplexContainsNoCase(sTitle, "disabled") ||
	     __uiDesignComplexContainsNoCase(sTitle, "checked") ||
	     __uiDesignComplexContainsNoCase(sTitle, "expanded") ||
	     __uiDesignComplexContainsNoCase(sTitle, "locked") ||
	     __uiDesignComplexContainsNoCase(sTitle, "leaf") ||
	     __uiDesignComplexContainsNoCase(sTitle, "closable") ||
	     __uiDesignComplexContainsNoCase(sTitle, "dockable") ||
	     __uiDesignComplexContainsNoCase(sTitle, "dirty") ) {
		return XUI_TABLE_CELL_TYPE_BOOL;
	}
	if ( __uiDesignComplexContainsNoCase(sTitle, "line") ||
	     __uiDesignComplexContainsNoCase(sTitle, "offset") ||
	     __uiDesignComplexContainsNoCase(sTitle, "column") ||
	     __uiDesignComplexContainsNoCase(sTitle, "level") ) {
		return XUI_TABLE_CELL_TYPE_INT;
	}
	if ( __uiDesignComplexTextEqualsNoCase(sTitle, "x") ||
	     __uiDesignComplexTextEqualsNoCase(sTitle, "y") ||
	     __uiDesignComplexTextEqualsNoCase(sTitle, "w") ||
	     __uiDesignComplexTextEqualsNoCase(sTitle, "h") ||
	     __uiDesignComplexContainsNoCase(sTitle, "width") ||
	     __uiDesignComplexContainsNoCase(sTitle, "height") ||
	     __uiDesignComplexContainsNoCase(sTitle, "rate") ||
	     __uiDesignComplexContainsNoCase(sTitle, "ratio") ||
	     __uiDesignComplexContainsNoCase(sTitle, "weight") ||
	     __uiDesignComplexContainsNoCase(sTitle, "fixed") ||
	     __uiDesignComplexTextEqualsNoCase(sTitle, "min") ||
	     __uiDesignComplexTextEqualsNoCase(sTitle, "max") ||
	     __uiDesignComplexContainsNoCase(sTitle, "flex") ||
	     __uiDesignComplexContainsNoCase(sTitle, "start") ||
	     __uiDesignComplexContainsNoCase(sTitle, "end") ) {
		return XUI_TABLE_CELL_TYPE_FLOAT;
	}
	if ( __uiDesignComplexContainsNoCase(sTitle, "count") ||
	     __uiDesignComplexContainsNoCase(sTitle, "hotkey") ||
	     __uiDesignComplexContainsNoCase(sTitle, "index") ||
	     __uiDesignComplexContainsNoCase(sTitle, "frame") ||
	     __uiDesignComplexContainsNoCase(sTitle, "route") ||
	     __uiDesignComplexContainsNoCase(sTitle, "state") ||
	     __uiDesignComplexContainsNoCase(sTitle, "flags") ||
	     __uiDesignComplexContainsNoCase(sTitle, "group") ||
	     __uiDesignComplexTextEqualsNoCase(sTitle, "id") ||
	     __uiDesignComplexContainsNoCase(sTitle, "itemid") ||
	     __uiDesignComplexContainsNoCase(sTitle, "parent") ) {
		return XUI_TABLE_CELL_TYPE_INT;
	}
	return XUI_TABLE_CELL_TYPE_TEXT;
}

static void __uiDesignComplexColumnSetEnum(ui_design_complex_column_config_t* pConfig,
	const xui_combobox_item_t* pItems, int iCount, int bUseValue)
{
	if ( (pConfig == NULL) || (pItems == NULL) || (iCount <= 0) ) return;
	pConfig->iType = XUI_TABLE_CELL_TYPE_ENUM;
	pConfig->pEnumItems = pItems;
	pConfig->iEnumCount = iCount;
	pConfig->bEnumUseValue = bUseValue;
}

static void __uiDesignComplexColumnSetRange(ui_design_complex_column_config_t* pConfig, float fMin, float fMax, int iPrecision)
{
	if ( pConfig == NULL ) return;
	pConfig->bRangeSet = 1;
	pConfig->fMin = fMin;
	pConfig->fMax = fMax;
	pConfig->iPrecision = iPrecision;
}

static void __uiDesignComplexColumnConfig(const ui_design_node_t* pNode, const char* sId, int iColumn,
	const char* sTitle, ui_design_complex_column_config_t* pConfig)
{
	if ( pConfig == NULL ) return;
	memset(pConfig, 0, sizeof(*pConfig));
	pConfig->iType = __uiDesignComplexColumnType(sTitle);
	pConfig->iPrecision = -1;
	pConfig->bRequired = (iColumn == 0);
	if ( sId == NULL ) return;
	if ( __uiDesignComplexEquals(sId, "data.source") ) {
		pConfig->iType = XUI_TABLE_CELL_TYPE_FILE;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.commands") ) {
		if ( iColumn == 0 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexCanvasCommandEnum, UI_DESIGN_COUNT_OF(g_arrComplexCanvasCommandEnum), 0);
		} else if ( iColumn == 1 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FILE;
		} else if ( iColumn >= 2 && iColumn <= 16 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, -1000000.0f, 1000000.0f, 3);
		} else if ( iColumn == 17 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		} else if ( iColumn == 18 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		} else if ( iColumn == 19 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.statePatches") ) {
		if ( iColumn == 0 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexButtonPatchStateEnum, UI_DESIGN_COUNT_OF(g_arrComplexButtonPatchStateEnum), 0);
		} else if ( iColumn == 1 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FILE;
		} else if ( iColumn >= 2 && iColumn <= 9 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 100000.0f, 2);
		} else if ( iColumn == 10 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		} else if ( iColumn == 11 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexNinePatchModeEnum, UI_DESIGN_COUNT_OF(g_arrComplexNinePatchModeEnum), 0);
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.decorations") ) {
		if ( iColumn == 0 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexInputDecorationSideEnum, UI_DESIGN_COUNT_OF(g_arrComplexInputDecorationSideEnum), 0);
		} else if ( iColumn == 1 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexInputDecorationKindEnum, UI_DESIGN_COUNT_OF(g_arrComplexInputDecorationKindEnum), 0);
		} else if ( iColumn == 2 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexInputDecorationVisibleEnum, UI_DESIGN_COUNT_OF(g_arrComplexInputDecorationVisibleEnum), 0);
		} else if ( iColumn == 3 || iColumn == 4 || (iColumn >= 8 && iColumn <= 11) ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 100000.0f, 2);
		} else if ( iColumn == 5 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexInputDecorationIconEnum, UI_DESIGN_COUNT_OF(g_arrComplexInputDecorationIconEnum), 0);
		} else if ( iColumn == 7 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FILE;
		} else if ( iColumn >= 12 && iColumn <= 15 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.menuTitles") ) {
		if ( iColumn == 0 ) {
			if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
				__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexCodeEditMenuCommandEnum, UI_DESIGN_COUNT_OF(g_arrComplexCodeEditMenuCommandEnum), 0);
			} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_TERMINAL ) {
				__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexTerminalMenuCommandEnum, UI_DESIGN_COUNT_OF(g_arrComplexTerminalMenuCommandEnum), 0);
			} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_DOCK_PANEL ) {
				__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexDockPanelMenuCommandEnum, UI_DESIGN_COUNT_OF(g_arrComplexDockPanelMenuCommandEnum), 0);
			} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_TIMELINE_VIEW ) {
				__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexTimelineMenuCommandEnum, UI_DESIGN_COUNT_OF(g_arrComplexTimelineMenuCommandEnum), 0);
			} else {
				__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexInputMenuCommandEnum, UI_DESIGN_COUNT_OF(g_arrComplexInputMenuCommandEnum), 0);
			}
		} else if ( iColumn == 1 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.tooltips") ) {
		if ( iColumn == 0 ) {
			if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_DOCK_PANEL ) {
				__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexDockPanelTooltipEnum, UI_DESIGN_COUNT_OF(g_arrComplexDockPanelTooltipEnum), 0);
			} else {
				pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
			}
		} else if ( iColumn == 1 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "style.inlineProperties") ) {
		if ( iColumn == 1 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexStyleValueTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexStyleValueTypeEnum), 0);
		} else if ( iColumn == 2 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		} else if ( iColumn == 3 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "cache.stateIds") ) {
		if ( iColumn == 0 || iColumn == 1 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 2147483647.0f, 0);
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "layout.tableRowsConfig") || __uiDesignComplexEquals(sId, "layout.tableColumnsConfig") ) {
		if ( iColumn == 0 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 2147483647.0f, 0);
		} else if ( iColumn == 1 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrSizeModeEnum, UI_DESIGN_COUNT_OF(g_arrSizeModeEnum), 0);
		} else if ( iColumn >= 2 && iColumn <= 5 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 1000000.0f, 2);
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.palette") ) {
		if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_TERMINAL ) {
			if ( iColumn == 0 ) {
				pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
				__uiDesignComplexColumnSetRange(pConfig, 0.0f, 255.0f, 0);
			} else if ( iColumn == 1 ) {
				pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
			}
		} else if ( iColumn == 0 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.slots") ) {
		if ( iColumn == 1 || iColumn == 5 || iColumn == 6 || iColumn == 7 || iColumn == 10 || iColumn == 11 || iColumn == 18 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		} else if ( iColumn == 4 || iColumn == 12 || iColumn == 20 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		} else if ( iColumn == 8 || iColumn == 9 || (iColumn >= 14 && iColumn <= 17) || iColumn == 19 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 1000000.0f, 3);
		} else if ( iColumn == 13 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FILE;
		} else {
			pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.selectedSlots") ) {
		if ( iColumn == 0 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 1 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.selection") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_TERMINAL ) {
		pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.channels") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_VIRTUAL_JOYSTICK ) {
		if ( iColumn == 0 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexJoystickChannelEnum, UI_DESIGN_COUNT_OF(g_arrComplexJoystickChannelEnum), 0);
		} else if ( iColumn == 1 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		} else if ( iColumn == 2 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 1.0f, 2);
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.options") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_RADIO_GROUP ) {
		if ( iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.seriesList") ) {
		if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexChartSeriesTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexChartSeriesTypeEnum), 0);
		if ( iColumn == 3 || iColumn == 5 || iColumn == 7 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn == 4 || iColumn == 6 || iColumn == 13 || iColumn == 14 ) pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		if ( iColumn == 9 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexChartSymbolEnum, UI_DESIGN_COUNT_OF(g_arrComplexChartSymbolEnum), 0);
		if ( iColumn >= 10 && iColumn <= 12 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 1000000.0f, 3);
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.series") ) {
		if ( iColumn >= 2 && iColumn <= 4 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, -1000000.0f, 1000000.0f, 3);
		}
		if ( iColumn == 5 ) pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.columns") ) {
		if ( iColumn == 0 || iColumn == 3 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		} else if ( iColumn == 1 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 1.0f, 10000.0f, 0);
		} else if ( iColumn == 2 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexPropertyTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexPropertyTypeEnum), 0);
		} else if ( iColumn == 4 || iColumn == 5 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		} else if ( iColumn == 6 ) {
			__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexAlignEnum, UI_DESIGN_COUNT_OF(g_arrComplexAlignEnum), 0);
		} else if ( iColumn == 7 || iColumn == 8 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 10000.0f, 0);
		} else if ( iColumn >= 9 && iColumn <= 11 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.rowStyles") ) {
		if ( iColumn == 0 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 1 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 1.0f, 10000.0f, 0);
		}
		if ( iColumn == 2 || iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn >= 4 && iColumn <= 6 ) pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.cellStyles") ) {
		if ( iColumn == 0 || iColumn == 1 || iColumn == 4 || iColumn == 5 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 2 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexPropertyTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexPropertyTypeEnum), 0);
		if ( iColumn >= 6 && iColumn <= 9 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn >= 10 && iColumn <= 12 ) pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.merges") ) {
		if ( iColumn >= 0 && iColumn <= 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.editorConfigs") ) {
		if ( iColumn == 0 || iColumn == 1 || iColumn == 7 || iColumn == 22 || iColumn == 24 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 2 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexPropertyTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexPropertyTypeEnum), 0);
		if ( iColumn >= 4 && iColumn <= 6 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, -1000000.0f, 1000000.0f, 3);
		}
		if ( iColumn == 8 || iColumn == 9 || iColumn == 13 || iColumn == 23 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn == 12 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexDateModeEnum, UI_DESIGN_COUNT_OF(g_arrComplexDateModeEnum), 0);
		if ( iColumn == 15 || iColumn == 16 ) pConfig->iType = XUI_TABLE_CELL_TYPE_DATETIME;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.panes") ) {
		if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexSplitPaneModeEnum, UI_DESIGN_COUNT_OF(g_arrComplexSplitPaneModeEnum), 0);
		if ( iColumn >= 2 && iColumn <= 5 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 100000.0f, 2);
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.sections") ) {
		if ( iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.messages") ) {
		if ( iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		if ( iColumn == 3 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexMessageTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexMessageTypeEnum), 0);
		if ( iColumn == 5 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.timelineLayers") ) {
		if ( iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn == 3 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 1.0f, 10000.0f, 1);
		}
		if ( iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.timelineFrames") ) {
		if ( iColumn == 1 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 2 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexTimelineFrameEnum, UI_DESIGN_COUNT_OF(g_arrComplexTimelineFrameEnum), 0);
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.timelineSpans") ) {
		if ( iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 3 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexTimelineSpanEnum, UI_DESIGN_COUNT_OF(g_arrComplexTimelineSpanEnum), 0);
		if ( iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		if ( iColumn == 5 ) pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.layers") ) {
		if ( iColumn == 0 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexTimelineKindEnum, UI_DESIGN_COUNT_OF(g_arrComplexTimelineKindEnum), 0);
		if ( iColumn == 6 ) pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.selection") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_TIMELINE_VIEW ) {
		if ( iColumn == 1 || iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.properties") ) {
		if ( iColumn == 7 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		if ( iColumn == 2 || iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		if ( iColumn == 3 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexPropertyTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexPropertyTypeEnum), 0);
		if ( iColumn == 8 || iColumn == 14 || iColumn == 15 || iColumn == 19 || iColumn == 29 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn >= 10 && iColumn <= 12 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, -1000000.0f, 1000000.0f, 3);
		}
		if ( iColumn == 13 || iColumn == 28 || iColumn == 30 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 18 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexDateModeEnum, UI_DESIGN_COUNT_OF(g_arrComplexDateModeEnum), 0);
		if ( iColumn == 21 || iColumn == 22 ) pConfig->iType = XUI_TABLE_CELL_TYPE_DATETIME;
		if ( iColumn == 25 || iColumn == 26 || iColumn == 27 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.windows") ) {
		if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexDockSideEnum, UI_DESIGN_COUNT_OF(g_arrComplexDockSideEnum), 0);
		if ( iColumn == 2 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 1.0f, 2);
		}
		if ( iColumn == 3 || iColumn == 4 || iColumn == 7 || iColumn == 8 || iColumn == 10 || iColumn == 11 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn == 9 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexDockRegionEnum, UI_DESIGN_COUNT_OF(g_arrComplexDockRegionEnum), 0);
		if ( iColumn >= 12 && iColumn <= 15 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, -100000.0f, 100000.0f, 1);
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.regions") ) {
		if ( iColumn == 0 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexDockRegionEnum, UI_DESIGN_COUNT_OF(g_arrComplexDockRegionEnum), 0);
		if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexDockSizeModeEnum, UI_DESIGN_COUNT_OF(g_arrComplexDockSizeModeEnum), 0);
		if ( iColumn == 2 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 100000.0f, 2);
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.content") ) {
		if ( iColumn >= 1 && iColumn <= 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
		if ( iColumn == 5 ) pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		if ( iColumn == 6 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexAlignEnum, UI_DESIGN_COUNT_OF(g_arrComplexAlignEnum), 0);
		return;
	}
	if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_FILE_DIALOG && __uiDesignComplexEquals(sId, "data.entries") ) {
		if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexFileDialogEntryKindEnum, UI_DESIGN_COUNT_OF(g_arrComplexFileDialogEntryKindEnum), 0);
		if ( iColumn == 4 || iColumn == 5 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		return;
	}
	if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_FILE_DIALOG && __uiDesignComplexEquals(sId, "data.roots") ) {
		if ( iColumn == 2 || iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.buttonTitles") ) {
		if ( iColumn == 0 ) {
			if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_FILE_DIALOG ) {
				__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexFileDialogTextTargetEnum, UI_DESIGN_COUNT_OF(g_arrComplexFileDialogTextTargetEnum), 0);
			} else {
				__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexMsgBoxButtonTitleEnum, UI_DESIGN_COUNT_OF(g_arrComplexMsgBoxButtonTitleEnum), 0);
			}
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.customButtons") ) {
		if ( iColumn == 1 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 2 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexButtonSemanticEnum, UI_DESIGN_COUNT_OF(g_arrComplexButtonSemanticEnum), 0);
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.toasts") ) {
		if ( iColumn == 0 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexToastTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexToastTypeEnum), 0);
		if ( iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		if ( iColumn == 3 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 3600.0f, 1);
		}
		if ( iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn == 5 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 1.0f, 2);
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.nodeTypes") ) {
		if ( iColumn == 0 || iColumn == 1 || iColumn == 2 || iColumn == 3 || iColumn == 4 || iColumn == 7 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		if ( iColumn == 5 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		if ( iColumn == 6 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.configFields") ) {
		if ( iColumn == 3 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexWorkflowConfigKindEnum, UI_DESIGN_COUNT_OF(g_arrComplexWorkflowConfigKindEnum), 1);
		else if ( iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		else if ( iColumn == 6 || iColumn == 7 ) pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
		else if ( iColumn == 9 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		else pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.nodeConfigs") ) {
		if ( iColumn == 2 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexWorkflowConfigKindEnum, UI_DESIGN_COUNT_OF(g_arrComplexWorkflowConfigKindEnum), 1);
		else if ( iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		else pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.variables") ) {
		if ( iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		else pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.ports") || __uiDesignComplexEquals(sId, "data.typePorts") ) {
		if ( iColumn == 3 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexFlowDirectionEnum, UI_DESIGN_COUNT_OF(g_arrComplexFlowDirectionEnum), 1);
		else if ( iColumn == 4 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexFlowKindEnum, UI_DESIGN_COUNT_OF(g_arrComplexFlowKindEnum), 1);
		else if ( iColumn >= 5 && iColumn <= 7 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		else pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.styles") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		if ( iColumn == 0 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexCodeStyleEnum, UI_DESIGN_COUNT_OF(g_arrComplexCodeStyleEnum), 0);
		else if ( iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_COLOR;
		else if ( iColumn >= 3 && iColumn <= 6 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.tokenStyles") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		if ( iColumn == 0 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexCodeTokenEnum, UI_DESIGN_COUNT_OF(g_arrComplexCodeTokenEnum), 0);
		else if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexCodeStyleEnum, UI_DESIGN_COUNT_OF(g_arrComplexCodeStyleEnum), 0);
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.markers") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		if ( iColumn == 0 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		else if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexCodeMarkerEnum, UI_DESIGN_COUNT_OF(g_arrComplexCodeMarkerEnum), 0);
		else if ( iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.indicators") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		if ( iColumn == 0 || iColumn == 2 || iColumn == 3 || iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		else if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexCodeIndicatorStyleEnum, UI_DESIGN_COUNT_OF(g_arrComplexCodeIndicatorStyleEnum), 0);
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.margins") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		if ( iColumn == 0 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		else if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexCodeMarginKindEnum, UI_DESIGN_COUNT_OF(g_arrComplexCodeMarginKindEnum), 0);
		else if ( iColumn == 2 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			__uiDesignComplexColumnSetRange(pConfig, 0.0f, 10000.0f, 1);
		} else if ( iColumn >= 3 && iColumn <= 5 ) {
			pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.selections") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		if ( iColumn >= 0 && iColumn <= 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		else if ( iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.folds") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		if ( iColumn >= 0 && iColumn <= 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		else if ( iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.diagnostics") ) {
		if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
			if ( iColumn == 0 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexDiagnosticSeverityEnum, UI_DESIGN_COUNT_OF(g_arrComplexDiagnosticSeverityEnum), 0);
			else if ( iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
			else if ( iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
			else pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		} else {
			if ( iColumn == 0 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexDiagnosticSeverityEnum, UI_DESIGN_COUNT_OF(g_arrComplexDiagnosticSeverityEnum), 1);
			else if ( iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
			else pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.nodes") ) {
		if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_FLOW_GRAPH ) {
			if ( iColumn == 0 || iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
			if ( iColumn >= 3 && iColumn <= 6 ) pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			if ( iColumn == 7 || iColumn == 9 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
			if ( iColumn == 8 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexFlowNodeRunEnum, UI_DESIGN_COUNT_OF(g_arrComplexFlowNodeRunEnum), 1);
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_WORKFLOW ) {
			if ( iColumn == 0 || iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
			if ( iColumn >= 3 && iColumn <= 6 ) pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			if ( iColumn == 7 || iColumn == 9 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
			if ( iColumn == 8 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexFlowNodeRunEnum, UI_DESIGN_COUNT_OF(g_arrComplexFlowNodeRunEnum), 1);
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_TREEVIEW ) {
			if ( iColumn == 0 || iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
			if ( iColumn >= 4 && iColumn <= 8 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.edges") ) {
		if ( iColumn >= 0 && iColumn <= 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXT;
		if ( iColumn == 5 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexFlowRouteEnum, UI_DESIGN_COUNT_OF(g_arrComplexFlowRouteEnum), 1);
		if ( iColumn == 6 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexFlowKindEnum, UI_DESIGN_COUNT_OF(g_arrComplexFlowKindEnum), 1);
		if ( iColumn == 7 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexFlowEdgeRunEnum, UI_DESIGN_COUNT_OF(g_arrComplexFlowEdgeRunEnum), 1);
		if ( iColumn == 8 ) pConfig->iType = XUI_TABLE_CELL_TYPE_TEXTAREA;
		if ( iColumn >= 9 && iColumn <= 11 ) pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.items") ) {
		if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_BREADCRUMB ) {
			if ( iColumn == 1 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
			if ( iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_COMBOBOX ) {
			if ( iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
			if ( iColumn == 3 || iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
			if ( iColumn == 5 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_LISTVIEW ) {
			if ( iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_MENU_BAR ) {
			if ( iColumn == 1 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
			if ( iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_TOOLBAR ) {
			if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexToolbarTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexToolbarTypeEnum), 0);
			if ( iColumn == 2 || iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
			if ( iColumn == 5 || iColumn == 6 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
			if ( iColumn == 7 ) pConfig->iType = XUI_TABLE_CELL_TYPE_FILE;
			if ( iColumn >= 8 && iColumn <= 11 ) pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_TABS ) {
			if ( iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
			if ( iColumn == 3 ) pConfig->iType = XUI_TABLE_CELL_TYPE_FILE;
			if ( iColumn >= 4 && iColumn <= 7 ) pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_STATUS_BAR ) {
			if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexStatusTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexStatusTypeEnum), 0);
			if ( iColumn == 2 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexStatusSectionEnum, UI_DESIGN_COUNT_OF(g_arrComplexStatusSectionEnum), 0);
			if ( iColumn == 3 || iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
			if ( iColumn >= 5 && iColumn <= 9 ) pConfig->iType = XUI_TABLE_CELL_TYPE_FLOAT;
			if ( iColumn == 10 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_MENU ) {
			if ( iColumn == 1 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexMenuTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexMenuTypeEnum), 0);
			if ( iColumn >= 2 && iColumn <= 5 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
			if ( iColumn == 7 || iColumn == 8 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_CASCADER ) {
			if ( iColumn == 1 || iColumn == 2 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
			if ( iColumn == 3 || iColumn == 4 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		}
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.menus") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_MENU_BAR ) {
		if ( iColumn == 2 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexMenuTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexMenuTypeEnum), 0);
		if ( iColumn >= 3 && iColumn <= 6 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn == 8 || iColumn == 9 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.submenus") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_MENU_BAR ) {
		if ( iColumn == 3 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexMenuTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexMenuTypeEnum), 0);
		if ( iColumn >= 4 && iColumn <= 7 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn == 9 || iColumn == 10 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.submenus") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_MENU ) {
		if ( iColumn == 2 ) __uiDesignComplexColumnSetEnum(pConfig, g_arrComplexMenuTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexMenuTypeEnum), 0);
		if ( iColumn >= 3 && iColumn <= 6 ) pConfig->iType = XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn == 8 || iColumn == 9 ) pConfig->iType = XUI_TABLE_CELL_TYPE_INT;
		return;
	}
	if ( __uiDesignComplexTextEqualsNoCase(sTitle, "Type") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_STATUS_BAR ) {
		__uiDesignComplexColumnSetEnum(pConfig, g_arrComplexStatusTypeEnum, UI_DESIGN_COUNT_OF(g_arrComplexStatusTypeEnum), 0);
	}
}

static ui_design_complex_schema_t __uiDesignComplexSchema(const ui_design_node_t* pNode, const char* sId)
{
	ui_design_complex_schema_t tSchema;

	memset(&tSchema, 0, sizeof(tSchema));
	tSchema.bStructured = 1;
	tSchema.cDelimiter = '|';
	tSchema.sColumns = "Text";
	if ( sId == NULL ) return tSchema;
	if ( __uiDesignComplexEquals(sId, "data.commands") ) {
		tSchema.sColumns = "Type|Source|X|Y|W|H|X2|Y2|X3|Y3|SrcX|SrcY|SrcW|SrcH|Radius|Size|LineWidth|Text|Color|Flags";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.source") ) {
		tSchema.sColumns = "Source";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.statePatches") ) {
		tSchema.sColumns = "State|Source|X|Y|W|H|SliceLeft|SliceTop|SliceRight|SliceBottom|Color|Mode";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.decorations") ) {
		tSchema.sColumns = "Side|Kind|Visible|Width|Padding|Icon|Text|Source|SourceX|SourceY|SourceW|SourceH|Color|HoverColor|ActiveColor|DisabledColor";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.menuTitles") ) {
		tSchema.sColumns = "Command|Title";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.tooltips") ) {
		tSchema.sColumns = "Target|Text";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "style.inlineProperties") ) {
		tSchema.sColumns = "Name|Type|Value|DirtyFlags";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "cache.stateIds") ) {
		tSchema.sColumns = "Index|StateId";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "layout.tableRowsConfig") || __uiDesignComplexEquals(sId, "layout.tableColumnsConfig") ) {
		tSchema.sColumns = "Index|Mode|Value|Min|Max|Weight";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.palette") ) {
		tSchema.sColumns = (pNode != NULL && pNode->iType == UI_DESIGN_NODE_TERMINAL) ? "Index|Color" : "Color";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.seriesList") ) {
		tSchema.sColumns = "Id|Type|Name|Visible|Color|AreaFill|AreaColor|Smooth|Dash|Symbol|SymbolSize|RadiusMin|RadiusMax|ValueMinColor|ValueMaxColor";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.series") ) {
		tSchema.sColumns = "Series|Label|X|Y|Value|Color";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.columns") ) {
		tSchema.sColumns = __uiDesignMemberEditor(pNode, sId) == UI_DESIGN_MEMBER_EDITOR_COLUMNS ?
			"Title|Width|Type|Id|Visible|Resizable|Align|Min|Max|Background|Text|Grid|Minimum value|Maximum value|Precision|Allow empty" :
			"Title|Width|Type|Id|Visible|Resizable|Align|Min|Max|Background|Text|Grid";
		tSchema.bExplodeCommaRows = 1;
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.rowStyles") ) {
		tSchema.sColumns = "Row|Height|Selected|Disabled|Background|Text|Grid";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.cellStyles") ) {
		tSchema.sColumns = "Row|Column|Type|Tooltip|RowSpan|ColSpan|Disabled|Editing|Invalid|Dirty|Background|Text|Grid";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.merges") ) {
		tSchema.sColumns = "Row|Column|RowSpan|ColSpan|Enabled";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.editorConfigs") ) {
		tSchema.sColumns = "Row|Column|Type|Options|Min|Max|Step|Precision|Nullable|Alpha|ActionText|FileFilter|DateMode|ShowSecond|DateFormat|DateMin|DateMax|DefaultSpan|RangeSeparator|Palette|EnumValues|EnumEnabled|EnumSelected|EnumUseValue|EnumSelectedValue";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.rows") ) {
		tSchema.cDelimiter = ',';
		tSchema.sColumns = "Cell 1|Cell 2|Cell 3|Cell 4|Cell 5|Cell 6|Cell 7|Cell 8";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.tags") || __uiDesignComplexEquals(sId, "data.steps") ) {
		tSchema.sColumns = "Text";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.options") ) {
		tSchema.sColumns = (pNode != NULL && pNode->iType == UI_DESIGN_NODE_RADIO_GROUP) ? "Text|Enabled|Checked" : "Text";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.slots") ) {
		tSchema.sColumns = "Text|Count|Hotkey|Flags|QualityColor|ItemId|MaxCount|SlotId|CooldownRate|DurabilityRate|SlotType|ItemType|IconTint|IconSource|IconX|IconY|IconW|IconH|AnimationFlags|AnimationScale|AnimationTint";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.selectedSlots") ) {
		tSchema.sColumns = "Slot|Selected";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.channels") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_VIRTUAL_JOYSTICK ) {
		tSchema.sColumns = "Channel|Pressed|Value";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.panes") ) {
		tSchema.sColumns = "Title|Mode|Weight|Fixed|Min|Max|Pane Id";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.sections") ) {
		tSchema.sColumns = "Title|Expanded|Disabled|Id";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.messages") ) {
		tSchema.sColumns = "Sender|Time|Message|Type|Id|Flags";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.timelineLayers") ) {
		tSchema.sColumns = "Name|Visible|Locked|Height|Color";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.timelineFrames") ) {
		tSchema.sColumns = "Layer|Frame|Type";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.timelineSpans") ) {
		tSchema.sColumns = "Layer|Start|End|Type|Label|Color|CustomType";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.layers") ) {
		tSchema.sColumns = "Kind|Layer|Frame/Start|Type/End|Type|Label|Color|CustomType";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.selection") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_TIMELINE_VIEW ) {
		tSchema.sColumns = "Layer|Frame|EndLayer|EndFrame|Selected";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.selection") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_TERMINAL ) {
		tSchema.sColumns = "AnchorLine|AnchorColumn|EndLine|EndColumn";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.properties") ) {
		tSchema.sColumns = "Category|Name|Value|Type|Description|Default|Flags|Id|Expanded|Options|Min|Max|Step|Precision|Nullable|Alpha|ActionText|FileFilter|DateMode|ShowSecond|DateFormat|DateMin|DateMax|DefaultSpan|RangeSeparator|Palette|EnumValues|EnumEnabled|EnumSelected|EnumUseValue|EnumSelectedValue";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.windows") ) {
		tSchema.sColumns = "Title|Side|Ratio|Closable|Dockable|Content|Pane|Active|AutoHide|Region|Hidden|Floating|Float X|Float Y|Float W|Float H";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.regions") ) {
		tSchema.sColumns = "Region|Mode|Value";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.content") ) {
		tSchema.sColumns = "Text|X|Y|W|H|Color|Align";
		return tSchema;
	}
	if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_FILE_DIALOG && __uiDesignComplexEquals(sId, "data.entries") ) {
		tSchema.sColumns = "Name|Kind|Size|Modified|Selected|Enabled";
		return tSchema;
	}
	if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_FILE_DIALOG && __uiDesignComplexEquals(sId, "data.roots") ) {
		tSchema.sColumns = "Label|Path|Selected|Enabled";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.buttonTitles") ) {
		tSchema.sColumns = (pNode != NULL && pNode->iType == UI_DESIGN_NODE_FILE_DIALOG) ? "Target|Text" : "Button|Title";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.customButtons") ) {
		tSchema.sColumns = "Text|Result|Semantic";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.toasts") ) {
		tSchema.sColumns = "Type|Title|Message|Duration|Clickable|Progress";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.filter") ) {
		tSchema.sColumns = "Name|Pattern";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.nodeTypes") ) {
		tSchema.sColumns = "Id|Title|Category|Inputs|Outputs|Version|Description|Icon";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.configFields") ) {
		tSchema.sColumns = "Type|Id|Title|Kind|Required|Default|Min|Max|Options|Children|ExpressionLanguage|RefScope|RefType|Group|Tab";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.nodeConfigs") ) {
		tSchema.sColumns = "Node|Key|Type|Value";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.typePorts") ) {
		tSchema.sColumns = "Type|Id|Title|Direction|Kind|Required|Multi|Dynamic|DataType";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.ports") ) {
		tSchema.sColumns = "Node|Id|Title|Direction|Kind|Required|Multi|Dynamic|DataType";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.styles") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		tSchema.sColumns = "Style|Foreground|Background|Bold|Italic|Underline|Strike";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.tokenStyles") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		tSchema.sColumns = "Token|Style";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.markers") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		tSchema.sColumns = "Line|Marker|Flags|Tooltip";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.indicators") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		tSchema.sColumns = "Indicator|Style|StartOffset|EndOffset|Flags";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.margins") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		tSchema.sColumns = "Id|Kind|Width|Visible|Clickable|Resizable";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.selections") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		tSchema.sColumns = "Anchor|Caret|PreferredColumn|Flags";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.folds") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
		tSchema.sColumns = "StartLine|EndLine|Level|Flags";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.diagnostics") ) {
		tSchema.sColumns = (pNode != NULL && pNode->iType == UI_DESIGN_NODE_CODE_EDIT) ?
			"Severity|StartOffset|EndOffset|Code|Message|Source" : "Severity|Code|Message|Node|Edge|Path";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.variables") ) {
		tSchema.sColumns = "Id|Title|Type|Scope|Default";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.nodes") ) {
		if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_FLOW_GRAPH ) {
			tSchema.sColumns = "Id|Type|Title|X|Y|W|H|Summary|RunState|RunPreview";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_WORKFLOW ) {
			tSchema.sColumns = "Type|Id|Title|X|Y|W|H|Summary|RunState|RunPreview";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_TREEVIEW ) {
			tSchema.sColumns = "Id|Parent|Depth|Text|Expanded|Enabled|Icon|CheckBox|Checked";
			tSchema.bTreeIndentRows = 1;
		} else {
			tSchema.sColumns = "Text";
		}
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.edges") ) {
		if ( pNode != NULL && (pNode->iType == UI_DESIGN_NODE_FLOW_GRAPH || pNode->iType == UI_DESIGN_NODE_WORKFLOW) ) {
			tSchema.sColumns = "Id|FromNode|FromPort|ToNode|ToPort|Route|Kind|RunState|RunPreview|RouteBias|SourceOffset|TargetOffset";
		} else {
			tSchema.sColumns = "Id|FromNode|FromPort|ToNode|ToPort|Route";
		}
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.items") ) {
		if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_BREADCRUMB ) {
			tSchema.sColumns = "Text|Clickable|Value";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_COMBOBOX ) {
			tSchema.sColumns = "Text|Enabled|Selected|Value|Icon|Separator";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_LISTVIEW ) {
			tSchema.sColumns = "Text|Enabled|Selected";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_TABS ) {
			tSchema.sColumns = "Title|Enabled|Dirty|IconSource|IconX|IconY|IconW|IconH";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_MENU_BAR ) {
			tSchema.sColumns = "Text|Enabled|Mnemonic|Value";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_TOOLBAR ) {
			tSchema.sColumns = "Text|Type|Enabled|Checked|Tooltip|Group|Value|IconSource|IconX|IconY|IconW|IconH";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_STATUS_BAR ) {
			tSchema.sColumns = "Text|Type|Section|Enabled|Clickable|Width|Flex|Min|Max|Progress|Value";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_MENU ) {
			tSchema.sColumns = "Text|Type|Enabled|Checked|Default|Danger|Shortcut|Value|Icon";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_CASCADER ) {
			tSchema.sColumns = "Text|Value|ParentIndex|Leaf|Disabled";
			tSchema.bCascaderPathRows = 1;
		} else {
			tSchema.sColumns = "Text";
		}
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.menus") && pNode != NULL && pNode->iType == UI_DESIGN_NODE_MENU_BAR ) {
		tSchema.sColumns = "Menu|Text|Type|Enabled|Checked|Default|Danger|Shortcut|Value|Icon";
		return tSchema;
	}
	if ( __uiDesignComplexEquals(sId, "data.submenus") ) {
		if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_MENU_BAR ) {
			tSchema.sColumns = "Menu|Parent|Text|Type|Enabled|Checked|Default|Danger|Shortcut|Value|Icon";
		} else if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_MENU ) {
			tSchema.sColumns = "Parent|Text|Type|Enabled|Checked|Default|Danger|Shortcut|Value|Icon";
		} else {
			tSchema.sColumns = "Parent|Text";
		}
		return tSchema;
	}
	return tSchema;
}

static int __uiDesignComplexNextLine(const char** ppText, char* sLine, int iCapacity)
{
	const char* sText;
	int i;

	if ( (ppText == NULL) || (sLine == NULL) || (iCapacity <= 0) ) return 0;
	sText = *ppText;
	if ( (sText == NULL) || (sText[0] == 0) ) return 0;
	i = 0;
	while ( sText[0] != 0 && sText[0] != '\n' ) {
		if ( i < iCapacity - 1 ) sLine[i++] = sText[0];
		++sText;
	}
	if ( sText[0] == '\n' ) ++sText;
	sLine[i] = 0;
	if ( i > 0 && sLine[i - 1] == '\r' ) sLine[i - 1] = 0;
	*ppText = sText;
	return 1;
}

static int __uiDesignComplexSplit(char* sLine, char cDelimiter, char** arrFields, int iCapacity, int bTrimFields)
{
	char* sCursor;
	int iCount;
	int i;

	if ( (sLine == NULL) || (arrFields == NULL) || (iCapacity <= 0) ) return 0;
	iCount = 0;
	arrFields[iCount++] = sLine;
	if ( cDelimiter != 0 ) {
		sCursor = sLine;
		while ( sCursor[0] != 0 ) {
			if ( sCursor[0] == cDelimiter ) {
				sCursor[0] = 0;
				if ( iCount < iCapacity ) arrFields[iCount++] = sCursor + 1;
			}
			++sCursor;
		}
	}
	if ( bTrimFields ) {
		for ( i = 0; i < iCount; ++i ) __uiDesignComplexTrim(arrFields[i]);
	}
	return iCount;
}

static float __uiDesignComplexFloatOrDefault(const char* sText, float fDefault)
{
	char sWork[96];
	char* pEnd;
	double fValue;

	if ( sText == NULL ) return fDefault;
	__uiDesignComplexCopy(sWork, sizeof(sWork), sText);
	__uiDesignComplexTrim(sWork);
	if ( sWork[0] == '\0' ) return fDefault;
	fValue = strtod(sWork, &pEnd);
	if ( pEnd == sWork ) return fDefault;
	while ( pEnd[0] == ' ' || pEnd[0] == '\t' ) ++pEnd;
	if ( pEnd[0] != '\0' ) return fDefault;
	return (float)fValue;
}

static int __uiDesignComplexTableCellTypeFromText(const char* sText, int iDefault)
{
	char* sEnd;
	long iValue;
	if ( sText == NULL || sText[0] == '\0' ) return iDefault;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "text") ) return XUI_TABLE_CELL_TYPE_TEXT;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "int") || __uiDesignComplexTextEqualsNoCase(sText, "integer") ) return XUI_TABLE_CELL_TYPE_INT;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "float") || __uiDesignComplexTextEqualsNoCase(sText, "number") ) return XUI_TABLE_CELL_TYPE_FLOAT;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "bool") || __uiDesignComplexTextEqualsNoCase(sText, "boolean") ) return XUI_TABLE_CELL_TYPE_BOOL;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "textarea") || __uiDesignComplexTextEqualsNoCase(sText, "multiline") ) return XUI_TABLE_CELL_TYPE_TEXTAREA;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "date") ) return XUI_TABLE_CELL_TYPE_DATE;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "time") ) return XUI_TABLE_CELL_TYPE_TIME;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "datetime") ) return XUI_TABLE_CELL_TYPE_DATETIME;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "enum") || __uiDesignComplexTextEqualsNoCase(sText, "combo") ) return XUI_TABLE_CELL_TYPE_ENUM;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "color") || __uiDesignComplexTextEqualsNoCase(sText, "colour") ) return XUI_TABLE_CELL_TYPE_COLOR;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "picker") ) return XUI_TABLE_CELL_TYPE_PICKER;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "custom") ) return XUI_TABLE_CELL_TYPE_CUSTOM;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "file") ) return XUI_TABLE_CELL_TYPE_FILE;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "image") ) return XUI_TABLE_CELL_TYPE_IMAGE;
	iValue = strtol(sText, &sEnd, 10);
	if ( sEnd != sText && *sEnd == '\0' && iValue >= XUI_TABLE_CELL_TYPE_TEXT && iValue <= XUI_TABLE_CELL_TYPE_IMAGE ) return (int)iValue;
	return iDefault;
}

static int __uiDesignComplexDefaultTableCellType(const char* sTitle, int iColumn, int bGrid)
{
	if ( bGrid && sTitle != NULL ) {
		if ( __uiDesignComplexContainsNoCase(sTitle, "color") || __uiDesignComplexContainsNoCase(sTitle, "colour") ) return XUI_TABLE_CELL_TYPE_COLOR;
		if ( __uiDesignComplexContainsNoCase(sTitle, "visible") || __uiDesignComplexContainsNoCase(sTitle, "enabled") ||
		     __uiDesignComplexContainsNoCase(sTitle, "checked") ) return XUI_TABLE_CELL_TYPE_BOOL;
		if ( iColumn > 0 &&
		     (__uiDesignComplexContainsNoCase(sTitle, "width") ||
		      __uiDesignComplexContainsNoCase(sTitle, "height") ||
		      __uiDesignComplexTextEqualsNoCase(sTitle, "x") ||
		      __uiDesignComplexTextEqualsNoCase(sTitle, "y") ||
		      __uiDesignComplexContainsNoCase(sTitle, "size") ||
		      __uiDesignComplexContainsNoCase(sTitle, "value")) ) {
			return XUI_TABLE_CELL_TYPE_FLOAT;
		}
	}
	return XUI_TABLE_CELL_TYPE_TEXT;
}

static int __uiDesignComplexIsTableRowEditor(const ui_design_node_t* pNode, const char* sId)
{
	return (pNode != NULL) &&
	       (pNode->iType == UI_DESIGN_NODE_TABLEVIEW || pNode->iType == UI_DESIGN_NODE_TABLEGRID) &&
	       __uiDesignComplexEquals(sId, "data.rows");
}

static int __uiDesignComplexAppend(char* sBuffer, int iCapacity, int* pLength, const char* sText)
{
	int iLen;
	int iCopy;

	if ( (sBuffer == NULL) || (pLength == NULL) || (iCapacity <= 0) || (*pLength >= iCapacity - 1) ) return 0;
	if ( sText == NULL ) sText = "";
	iLen = (int)strlen(sText);
	iCopy = iCapacity - 1 - *pLength;
	if ( iCopy > iLen ) iCopy = iLen;
	if ( iCopy > 0 ) {
		memcpy(sBuffer + *pLength, sText, (size_t)iCopy);
		*pLength += iCopy;
		sBuffer[*pLength] = 0;
	}
	return iCopy == iLen;
}

static int __uiDesignComplexEditorSelectedRow(ui_design_app_t* pApp)
{
	xui_widget pTable;
	int iRow;

	if ( (pApp == NULL) || (pApp->pComplexEditorGrid == NULL) ) return -1;
	if ( pApp->bComplexEditorCollection ) return pApp->iComplexEditorSelected;
	pTable = xuiTableGridGetTableView(pApp->pComplexEditorGrid);
	if ( pTable == NULL ) return -1;
	iRow = xuiTableViewGetSelectedRow(pTable);
	if ( iRow < 0 || iRow >= pApp->iComplexEditorRowCount ) return -1;
	return iRow;
}

static int __uiDesignComplexRowKindIs(ui_design_app_t* pApp, int iRow, const char* sKind)
{
	if ( (pApp == NULL) || (sKind == NULL) || (iRow < 0) || (iRow >= pApp->iComplexEditorRowCount) ) return 0;
	return __uiDesignComplexTextEqualsNoCase(pApp->arrComplexEditorCellText[iRow][0], sKind);
}

static int __uiDesignComplexStyleValueTypeFromText(const char* sText)
{
	if ( sText == NULL || sText[0] == '\0' ) return XUI_STYLE_VALUE_STRING;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "none") || strcmp(sText, "0") == 0 ) return XUI_STYLE_VALUE_NONE;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "int") || __uiDesignComplexTextEqualsNoCase(sText, "integer") || strcmp(sText, "1") == 0 ) return XUI_STYLE_VALUE_INT;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "float") || __uiDesignComplexTextEqualsNoCase(sText, "number") || strcmp(sText, "2") == 0 ) return XUI_STYLE_VALUE_FLOAT;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "color") || __uiDesignComplexTextEqualsNoCase(sText, "colour") || strcmp(sText, "3") == 0 ) return XUI_STYLE_VALUE_COLOR;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "bool") || __uiDesignComplexTextEqualsNoCase(sText, "boolean") || strcmp(sText, "4") == 0 ) return XUI_STYLE_VALUE_BOOL;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "string") || __uiDesignComplexTextEqualsNoCase(sText, "text") || strcmp(sText, "5") == 0 ) return XUI_STYLE_VALUE_STRING;
	if ( __uiDesignComplexTextEqualsNoCase(sText, "token") || strcmp(sText, "6") == 0 ) return XUI_STYLE_VALUE_TOKEN;
	return XUI_STYLE_VALUE_STRING;
}

static int __uiDesignComplexStyleValueCellType(const char* sType)
{
	switch ( __uiDesignComplexStyleValueTypeFromText(sType) ) {
	case XUI_STYLE_VALUE_INT:
		return XUI_TABLE_CELL_TYPE_INT;
	case XUI_STYLE_VALUE_FLOAT:
		return XUI_TABLE_CELL_TYPE_FLOAT;
	case XUI_STYLE_VALUE_COLOR:
		return XUI_TABLE_CELL_TYPE_COLOR;
	case XUI_STYLE_VALUE_BOOL:
		return XUI_TABLE_CELL_TYPE_BOOL;
	default:
		return XUI_TABLE_CELL_TYPE_TEXT;
	}
}

static int __uiDesignComplexCellType(ui_design_app_t* pApp, int iRow, int iColumn)
{
	if ( (pApp == NULL) || (iColumn < 0) || (iColumn >= pApp->iComplexEditorColumnCount) ) return XUI_TABLE_CELL_TYPE_TEXT;
	if ( __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.layers") ) {
		if ( iColumn == 0 ) return XUI_TABLE_CELL_TYPE_ENUM;
		if ( __uiDesignComplexRowKindIs(pApp, iRow, "layer") ) {
			if ( iColumn == 2 || iColumn == 3 ) return XUI_TABLE_CELL_TYPE_BOOL;
			if ( iColumn == 4 ) return XUI_TABLE_CELL_TYPE_FLOAT;
			if ( iColumn == 5 ) return XUI_TABLE_CELL_TYPE_COLOR;
			return XUI_TABLE_CELL_TYPE_TEXT;
		}
		if ( __uiDesignComplexRowKindIs(pApp, iRow, "frame") ) {
			if ( iColumn == 2 ) return XUI_TABLE_CELL_TYPE_INT;
			if ( iColumn == 3 ) return XUI_TABLE_CELL_TYPE_ENUM;
			return XUI_TABLE_CELL_TYPE_TEXT;
		}
		if ( __uiDesignComplexRowKindIs(pApp, iRow, "span") ) {
			if ( iColumn == 2 || iColumn == 3 ) return XUI_TABLE_CELL_TYPE_INT;
			if ( iColumn == 4 ) return XUI_TABLE_CELL_TYPE_ENUM;
			if ( iColumn == 6 ) return XUI_TABLE_CELL_TYPE_COLOR;
			return XUI_TABLE_CELL_TYPE_TEXT;
		}
	}
	if ( __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "style.inlineProperties") ) {
		if ( iColumn == 2 ) return __uiDesignComplexStyleValueCellType(pApp->arrComplexEditorCellText[iRow][1]);
	}
	return pApp->arrComplexEditorColumnType[iColumn];
}

static const xui_combobox_item_t* __uiDesignComplexCellEnumItems(ui_design_app_t* pApp, int iRow, int iColumn, int* pCount, int* pUseValue)
{
	if ( pCount != NULL ) *pCount = 0;
	if ( pUseValue != NULL ) *pUseValue = 0;
	if ( (pApp == NULL) || (iColumn < 0) || (iColumn >= pApp->iComplexEditorColumnCount) ) return NULL;
	if ( __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.layers") ) {
		if ( iColumn == 0 ) {
			if ( pCount != NULL ) *pCount = UI_DESIGN_COUNT_OF(g_arrComplexTimelineKindEnum);
			return g_arrComplexTimelineKindEnum;
		}
		if ( __uiDesignComplexRowKindIs(pApp, iRow, "frame") && iColumn == 3 ) {
			if ( pCount != NULL ) *pCount = UI_DESIGN_COUNT_OF(g_arrComplexTimelineFrameEnum);
			return g_arrComplexTimelineFrameEnum;
		}
		if ( __uiDesignComplexRowKindIs(pApp, iRow, "span") && iColumn == 4 ) {
			if ( pCount != NULL ) *pCount = UI_DESIGN_COUNT_OF(g_arrComplexTimelineSpanEnum);
			return g_arrComplexTimelineSpanEnum;
		}
	}
	if ( pCount != NULL ) *pCount = pApp->arrComplexEditorColumnEnumCount[iColumn];
	if ( pUseValue != NULL ) *pUseValue = pApp->arrComplexEditorColumnEnumUseValue[iColumn];
	return pApp->arrComplexEditorColumnEnumItems[iColumn];
}

static void __uiDesignComplexEditorRefreshGrid(ui_design_app_t* pApp)
{
	xui_widget pTable;

	if ( (pApp == NULL) || (pApp->pComplexEditorGrid == NULL) ) return;
	(void)xuiTableGridSetColumns(pApp->pComplexEditorGrid, pApp->arrComplexEditorColumns, pApp->iComplexEditorColumnCount);
	(void)xuiTableGridSetRows(pApp->pComplexEditorGrid, pApp->arrComplexEditorRows, pApp->iComplexEditorRowCount);
	pTable = xuiTableGridGetTableView(pApp->pComplexEditorGrid);
	if ( pTable != NULL ) {
		(void)xuiTableViewRefreshAdapter(pTable);
	}
	(void)xuiWidgetInvalidate(pApp->pComplexEditorGrid, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __uiDesignComplexGridCount(xui_widget pWidget, void* pUser)
{
	ui_design_app_t* pApp;

	(void)pWidget;
	pApp = (ui_design_app_t*)pUser;
	return (pApp != NULL && pApp->bComplexEditorStructured) ? pApp->iComplexEditorRowCount : 0;
}

static int __uiDesignComplexGridCell(xui_widget pWidget, int iRow, int iColumn, xui_table_view_cell_t* pCell, void* pUser)
{
	ui_design_app_t* pApp;

	(void)pWidget;
	pApp = (ui_design_app_t*)pUser;
	if ( (pApp == NULL) || (pCell == NULL) ||
	     (iRow < 0) || (iRow >= pApp->iComplexEditorRowCount) ||
	     (iColumn < 0) || (iColumn >= pApp->iComplexEditorColumnCount) ) {
		return 0;
	}
	memset(pCell, 0, sizeof(*pCell));
	pCell->sText = pApp->arrComplexEditorCellText[iRow][iColumn];
	pCell->iType = __uiDesignComplexCellType(pApp, iRow, iColumn);
	return 1;
}

static void __uiDesignComplexGridSet(xui_widget pWidget, int iRow, int iColumn, const char* sValue, int iType, void* pUser)
{
	ui_design_app_t* pApp;

	(void)pWidget;
	(void)iType;
	pApp = (ui_design_app_t*)pUser;
	if ( (pApp == NULL) ||
	     (iRow < 0) || (iRow >= UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS) ||
	     (iColumn < 0) || (iColumn >= UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS) ) {
		return;
	}
	__uiDesignComplexCopy(pApp->arrComplexEditorCellText[iRow][iColumn], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, sValue);
	pApp->bComplexEditorModified = 1;
	__uiDesignComplexEditorRefreshMembers(pApp);
	(void)__uiDesignComplexEditorApply(pApp);
	pApp->bComplexEditorRefreshDetails = 1;
	if ( __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "style.inlineProperties") && iColumn == 1 ) {
		__uiDesignComplexEditorRefreshGrid(pApp);
	}
}

static int __uiDesignComplexParseFloatStrict(const char* sText, float* pValue)
{
	char sWork[96];
	char* pEnd;
	double fValue;

	if ( (sText == NULL) || (pValue == NULL) ) return 0;
	__uiDesignComplexCopy(sWork, sizeof(sWork), sText);
	__uiDesignComplexTrim(sWork);
	if ( sWork[0] == '\0' ) return 0;
	fValue = strtod(sWork, &pEnd);
	if ( pEnd == sWork ) return 0;
	while ( pEnd[0] == ' ' || pEnd[0] == '\t' ) ++pEnd;
	if ( pEnd[0] != '\0' ) return 0;
	*pValue = (float)fValue;
	return 1;
}

static int __uiDesignComplexParseIntStrict(const char* sText, int* pValue)
{
	char sWork[96];
	char* pEnd;
	long iValue;

	if ( (sText == NULL) || (pValue == NULL) ) return 0;
	__uiDesignComplexCopy(sWork, sizeof(sWork), sText);
	__uiDesignComplexTrim(sWork);
	if ( sWork[0] == '\0' ) return 0;
	iValue = strtol(sWork, &pEnd, 10);
	if ( pEnd == sWork ) return 0;
	while ( pEnd[0] == ' ' || pEnd[0] == '\t' ) ++pEnd;
	if ( pEnd[0] != '\0' ) return 0;
	*pValue = (int)iValue;
	return 1;
}

static int __uiDesignComplexIsBoolText(const char* sText)
{
	return __uiDesignComplexTextEqualsNoCase(sText, "true") ||
	       __uiDesignComplexTextEqualsNoCase(sText, "false") ||
	       __uiDesignComplexTextEqualsNoCase(sText, "yes") ||
	       __uiDesignComplexTextEqualsNoCase(sText, "no") ||
	       __uiDesignComplexTextEqualsNoCase(sText, "on") ||
	       __uiDesignComplexTextEqualsNoCase(sText, "off") ||
	       __uiDesignComplexTextEqualsNoCase(sText, "1") ||
	       __uiDesignComplexTextEqualsNoCase(sText, "0");
}

static int __uiDesignComplexIsHexDigit(int c)
{
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int __uiDesignComplexIsColorText(const char* sText)
{
	int iLen;
	int i;

	if ( sText == NULL ) return 0;
	if ( sText[0] != '#' ) return 0;
	iLen = (int)strlen(sText);
	if ( iLen != 7 && iLen != 9 ) return 0;
	for ( i = 1; i < iLen; ++i ) {
		if ( !__uiDesignComplexIsHexDigit((unsigned char)sText[i]) ) return 0;
	}
	return 1;
}

static int __uiDesignComplexEnumIndex(const xui_combobox_item_t* pItems, int iCount, const char* sValue)
{
	int iValue;
	int iParsedValue;
	int i;

	if ( (pItems == NULL) || (iCount <= 0) || (sValue == NULL) ) return -1;
	iParsedValue = __uiDesignComplexParseIntStrict(sValue, &iValue);
	for ( i = 0; i < iCount; ++i ) {
		if ( pItems[i].sText != NULL && __uiDesignComplexTextEqualsNoCase(pItems[i].sText, sValue) ) return i;
		if ( iParsedValue && pItems[i].iValue == iValue ) return i;
	}
	return -1;
}

static int __uiDesignComplexGridValidate(xui_widget pWidget, int iRow, int iColumn, const char* sValue, int iType, void* pUser)
{
	ui_design_app_t* pApp;
	char sWork[UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY];
	const xui_combobox_item_t* pEnumItems;
	float fValue;
	int iValue;
	int iEnumCount;
	int iUseValue;
	int iCellType;
	int i;

	(void)pWidget;
	pApp = (ui_design_app_t*)pUser;
	if ( (pApp == NULL) || (iRow < 0) || (iColumn < 0) || (iColumn >= pApp->iComplexEditorColumnCount) ) return 0;
	if ( sValue != NULL && (strlen(sValue) >= UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY ||
	     (!__uiDesignMemberUsesCodec(pApp) && (strpbrk(sValue, "\r\n") != NULL ||
	     (pApp->cComplexEditorDelimiter != 0 && strchr(sValue, pApp->cComplexEditorDelimiter) != NULL)))) ) {
		(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Value is too long or contains a reserved row/field separator.");
		return 0;
	}
	if ( pWidget != NULL && !__uiDesignComplexValidateCapacity(pApp, iRow, iColumn, sValue) ) return 0;
	iCellType = __uiDesignComplexCellType(pApp, iRow, iColumn);
	__uiDesignComplexCopy(sWork, sizeof(sWork), sValue);
	__uiDesignComplexTrim(sWork);
	if ( sWork[0] == '\0' ) {
		if ( !pApp->arrComplexEditorColumnRequired[iColumn] ) return 1;
		for ( i = 0; i < pApp->iComplexEditorColumnCount; ++i ) {
			if ( i != iColumn && pApp->arrComplexEditorCellText[iRow][i][0] != '\0' ) return 0;
		}
		return 1;
	}
	if ( iCellType == XUI_TABLE_CELL_TYPE_INT ) {
		if ( !__uiDesignComplexParseIntStrict(sWork, &iValue) ) return 0;
		if ( pApp->arrComplexEditorColumnRangeSet[iColumn] ) {
			if ( (float)iValue < pApp->arrComplexEditorColumnMin[iColumn] || (float)iValue > pApp->arrComplexEditorColumnMax[iColumn] ) return 0;
		}
		return 1;
	}
	if ( iCellType == XUI_TABLE_CELL_TYPE_FLOAT ) {
		if ( !__uiDesignComplexParseFloatStrict(sWork, &fValue) ) return 0;
		if ( pApp->arrComplexEditorColumnRangeSet[iColumn] ) {
			if ( fValue < pApp->arrComplexEditorColumnMin[iColumn] || fValue > pApp->arrComplexEditorColumnMax[iColumn] ) return 0;
		}
		return 1;
	}
	if ( iCellType == XUI_TABLE_CELL_TYPE_BOOL ) {
		return __uiDesignComplexIsBoolText(sWork);
	}
	if ( iCellType == XUI_TABLE_CELL_TYPE_COLOR ) {
		return __uiDesignComplexIsColorText(sWork);
	}
	if ( iCellType == XUI_TABLE_CELL_TYPE_ENUM ) {
		pEnumItems = __uiDesignComplexCellEnumItems(pApp, iRow, iColumn, &iEnumCount, &iUseValue);
		(void)iUseValue;
		return (iEnumCount <= 0) || (__uiDesignComplexEnumIndex(pEnumItems, iEnumCount, sWork) >= 0);
	}
	(void)iType;
	return 1;
}

static int __uiDesignComplexGridEditorConfig(xui_widget pWidget, int iRow, int iColumn, int iType, xui_table_grid_editor_config_t* pConfig, void* pUser)
{
	ui_design_app_t* pApp;
	const xui_combobox_item_t* pEnumItems;
	const char* sValue;
	int iEnumCount;
	int iSelected;
	int iUseValue;
	int iCellType;

	(void)pWidget;
	(void)iType;
	pApp = (ui_design_app_t*)pUser;
	if ( (pApp == NULL) || (pConfig == NULL) || (iRow < 0) || (iColumn < 0) ||
	     (iRow >= pApp->iComplexEditorRowCount) || (iColumn >= pApp->iComplexEditorColumnCount) ) {
		return 0;
	}
	iCellType = __uiDesignComplexCellType(pApp, iRow, iColumn);
	sValue = pApp->arrComplexEditorCellText[iRow][iColumn];
	pEnumItems = __uiDesignComplexCellEnumItems(pApp, iRow, iColumn, &iEnumCount, &iUseValue);
	if ( iEnumCount > 0 ) {
		pConfig->arrEnumItemData = pEnumItems;
		pConfig->iEnumItemCount = iEnumCount;
		pConfig->bEnumUseValue = iUseValue;
		pConfig->iEnumSelected = -1;
		if ( pConfig->bEnumUseValue ) {
			pConfig->iEnumSelectedValue = (sValue != NULL) ? atoi(sValue) : 0;
		} else {
			iSelected = __uiDesignComplexEnumIndex(pConfig->arrEnumItemData, pConfig->iEnumItemCount, sValue);
			pConfig->iEnumSelected = iSelected;
		}
	}
	if ( pApp->arrComplexEditorColumnRangeSet[iColumn] ) {
		pConfig->fMin = pApp->arrComplexEditorColumnMin[iColumn];
		pConfig->fMax = pApp->arrComplexEditorColumnMax[iColumn];
	}
	if ( pApp->arrComplexEditorColumnPrecision[iColumn] >= 0 ) {
		pConfig->iPrecision = pApp->arrComplexEditorColumnPrecision[iColumn];
	}
	if ( iCellType == XUI_TABLE_CELL_TYPE_INT ) {
		pConfig->fStep = 1.0f;
	}
	if ( iCellType == XUI_TABLE_CELL_TYPE_COLOR ) {
		pConfig->bAlphaEnabled = 1;
	}
	if ( iCellType == XUI_TABLE_CELL_TYPE_FILE ) {
		pConfig->sActionText = "...";
		pConfig->sFileFilter = "All Files (*.*)|*.*";
	}
	if ( __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.rows") ) {
		ui_design_node_t* pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iComplexEditorNodeId);
		xui_table_grid_editor_config_t tResolved;
		if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_TABLEGRID &&
		     uiDesignRegistryResolveTableGridEditorConfig(pNode, NULL, iRow, iColumn, iCellType, &tResolved) == XUI_OK ) {
			*pConfig = tResolved;
		}
	}
	return 1;
}

static void __uiDesignComplexEditorInitColumn(ui_design_app_t* pApp, int iColumn, const char* sTitle, const char* sId, int iType, float fWidth)
{
	if ( (pApp == NULL) || (iColumn < 0) || (iColumn >= UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS) ) return;
	if ( sTitle == NULL || sTitle[0] == '\0' ) sTitle = "Column";
	__uiDesignComplexCopy(pApp->arrComplexEditorColumnTitle[iColumn], UI_DESIGN_COMPLEX_EDITOR_COLUMN_CAPACITY, sTitle);
	if ( sId != NULL && sId[0] != '\0' ) {
		__uiDesignComplexCopy(pApp->arrComplexEditorColumnId[iColumn], UI_DESIGN_COMPLEX_EDITOR_COLUMN_CAPACITY, sId);
	} else {
		snprintf(pApp->arrComplexEditorColumnId[iColumn], UI_DESIGN_COMPLEX_EDITOR_COLUMN_CAPACITY, "c%d", iColumn + 1);
		pApp->arrComplexEditorColumnId[iColumn][UI_DESIGN_COMPLEX_EDITOR_COLUMN_CAPACITY - 1] = '\0';
	}
	if ( fWidth < 52.0f ) fWidth = (iColumn == 0) ? 160.0f : 112.0f;
	pApp->arrComplexEditorColumnType[iColumn] = iType;
	pApp->arrComplexEditorColumnRequired[iColumn] = (iColumn == 0);
	pApp->arrComplexEditorColumnPrecision[iColumn] = -1;
	if ( iType == XUI_TABLE_CELL_TYPE_INT ) {
		pApp->arrComplexEditorColumnPrecision[iColumn] = 0;
	}
	if ( iType == XUI_TABLE_CELL_TYPE_FLOAT ) {
		pApp->arrComplexEditorColumnPrecision[iColumn] = 2;
	}
	if ( iType == XUI_TABLE_CELL_TYPE_BOOL ) fWidth = 76.0f;
	if ( iType == XUI_TABLE_CELL_TYPE_COLOR ) fWidth = 116.0f;
	if ( iType == XUI_TABLE_CELL_TYPE_TEXTAREA ) fWidth = 180.0f;
	pApp->arrComplexEditorColumns[iColumn].iId = iColumn + 1;
	pApp->arrComplexEditorColumns[iColumn].sId = pApp->arrComplexEditorColumnId[iColumn];
	pApp->arrComplexEditorColumns[iColumn].sTitle = pApp->arrComplexEditorColumnTitle[iColumn];
	pApp->arrComplexEditorColumns[iColumn].fWidth = fWidth;
	pApp->arrComplexEditorColumns[iColumn].fMinWidth = 52.0f;
	pApp->arrComplexEditorColumns[iColumn].bVisible = 1;
	pApp->arrComplexEditorColumns[iColumn].bVisibleSet = 1;
	pApp->arrComplexEditorColumns[iColumn].bResizable = 1;
	pApp->arrComplexEditorColumns[iColumn].bResizableSet = 1;
	pApp->arrComplexEditorColumns[iColumn].iAlign = (iType == XUI_TABLE_CELL_TYPE_INT || iType == XUI_TABLE_CELL_TYPE_FLOAT) ? XUI_TEXT_ALIGN_RIGHT : XUI_TEXT_ALIGN_LEFT;
	pApp->arrComplexEditorColumns[iColumn].iType = iType;
}

static int __uiDesignComplexEditorSetupTableRowColumns(ui_design_app_t* pApp, const ui_design_node_t* pNode)
{
	const char* sCursor;
	const char* sColumns;
	const char* sTitle;
	const char* sType;
	const char* sId;
	char sLine[1024];
	char sWork[1024];
	char* arrFields[UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS];
	int iFieldCount;
	int iCount;
	int i;
	int iType;
	int bGrid;
	float fWidth;

	if ( (pApp == NULL) || (pNode == NULL) ) return 0;
	bGrid = (pNode->iType == UI_DESIGN_NODE_TABLEGRID);
	iCount = 0;
	sColumns = uiDesignNodeGetProperty(pNode, "data.columns", "Name,Width,Height");
	sCursor = (sColumns != NULL) ? sColumns : "";
	int bEncoded = uiDesignRegistryBeginCollection(&sCursor);
	while ( iCount < UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS ) {
		if ( bEncoded ) {
			iFieldCount = uiDesignRegistryReadCollectionRow(&sCursor, sWork, arrFields, UI_DESIGN_COUNT_OF(arrFields));
			if ( iFieldCount == 0 ) break;
		} else {
			if ( !__uiDesignComplexNextLine(&sCursor, sLine, sizeof(sLine)) ) break;
			__uiDesignComplexCopy(sWork, sizeof(sWork), sLine);
			__uiDesignComplexTrim(sWork);
		}
		if ( !bEncoded && strchr(sWork, '|') == NULL && strchr(sWork, ',') != NULL ) {
			iFieldCount = __uiDesignComplexSplit(sWork, ',', arrFields, UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS, 1);
			for ( i = 0; i < iFieldCount && iCount < UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS; ++i ) {
				if ( arrFields[i][0] == '\0' ) continue;
				iType = __uiDesignComplexDefaultTableCellType(arrFields[i], iCount, bGrid);
				fWidth = (iCount == 0) ? 130.0f : 92.0f;
				__uiDesignComplexEditorInitColumn(pApp, iCount, arrFields[i], NULL, iType, fWidth);
				++iCount;
			}
			continue;
		}
		if ( !bEncoded ) iFieldCount = __uiDesignComplexSplit(sWork, '|', arrFields, UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS, 1);
		if ( iFieldCount <= 0 || arrFields[0][0] == '\0' ) continue;
		sTitle = arrFields[0];
		sType = (iFieldCount > 2) ? arrFields[2] : "";
		sId = (iFieldCount > 3) ? arrFields[3] : "";
		iType = __uiDesignComplexTableCellTypeFromText(sType, __uiDesignComplexDefaultTableCellType(sTitle, iCount, bGrid));
		fWidth = __uiDesignComplexFloatOrDefault((iFieldCount > 1) ? arrFields[1] : "", (iCount == 0) ? 130.0f : 92.0f);
		__uiDesignComplexEditorInitColumn(pApp, iCount, sTitle, sId, iType, fWidth);
		++iCount;
	}
	if ( iCount == 0 ) {
		static const char* arrDefaultTitles[] = {"Name", "Width", "Height"};
		for ( i = 0; i < (int)UI_DESIGN_COUNT_OF(arrDefaultTitles) && iCount < UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS; ++i ) {
			iType = __uiDesignComplexDefaultTableCellType(arrDefaultTitles[i], i, bGrid);
			__uiDesignComplexEditorInitColumn(pApp, iCount, arrDefaultTitles[i], NULL, iType, (i == 0) ? 130.0f : 92.0f);
			++iCount;
		}
	}
	pApp->iComplexEditorColumnCount = iCount;
	return iCount;
}

static void __uiDesignComplexEditorSetupColumns(ui_design_app_t* pApp, const ui_design_node_t* pNode, const char* sId, const ui_design_complex_schema_t* pSchema)
{
	char sBuffer[512];
	char* arrFields[UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS];
	ui_design_complex_column_config_t tConfig;
	int iCount;
	int i;
	float fWidth;

	if ( (pApp == NULL) || (pSchema == NULL) ) return;
	memset(pApp->arrComplexEditorColumns, 0, sizeof(pApp->arrComplexEditorColumns));
	memset(pApp->arrComplexEditorColumnId, 0, sizeof(pApp->arrComplexEditorColumnId));
	memset(pApp->arrComplexEditorColumnTitle, 0, sizeof(pApp->arrComplexEditorColumnTitle));
	memset(pApp->arrComplexEditorColumnType, 0, sizeof(pApp->arrComplexEditorColumnType));
	memset(pApp->arrComplexEditorColumnRequired, 0, sizeof(pApp->arrComplexEditorColumnRequired));
	memset(pApp->arrComplexEditorColumnRangeSet, 0, sizeof(pApp->arrComplexEditorColumnRangeSet));
	memset(pApp->arrComplexEditorColumnMin, 0, sizeof(pApp->arrComplexEditorColumnMin));
	memset(pApp->arrComplexEditorColumnMax, 0, sizeof(pApp->arrComplexEditorColumnMax));
	memset(pApp->arrComplexEditorColumnPrecision, 0, sizeof(pApp->arrComplexEditorColumnPrecision));
	memset(pApp->arrComplexEditorColumnEnumItems, 0, sizeof(pApp->arrComplexEditorColumnEnumItems));
	memset(pApp->arrComplexEditorColumnEnumCount, 0, sizeof(pApp->arrComplexEditorColumnEnumCount));
	memset(pApp->arrComplexEditorColumnEnumUseValue, 0, sizeof(pApp->arrComplexEditorColumnEnumUseValue));
	if ( __uiDesignComplexIsTableRowEditor(pNode, sId) && __uiDesignComplexEditorSetupTableRowColumns(pApp, pNode) > 0 ) return;
	__uiDesignComplexCopy(sBuffer, sizeof(sBuffer), pSchema->sColumns);
	iCount = __uiDesignComplexSplit(sBuffer, '|', arrFields, UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS, 1);
	if ( iCount <= 0 ) iCount = 1;
	pApp->iComplexEditorColumnCount = iCount;
	for ( i = 0; i < iCount; ++i ) {
		__uiDesignComplexCopy(pApp->arrComplexEditorColumnTitle[i], UI_DESIGN_COMPLEX_EDITOR_COLUMN_CAPACITY, arrFields[i]);
		snprintf(pApp->arrComplexEditorColumnId[i], UI_DESIGN_COMPLEX_EDITOR_COLUMN_CAPACITY, "c%d", i + 1);
		pApp->arrComplexEditorColumnId[i][UI_DESIGN_COMPLEX_EDITOR_COLUMN_CAPACITY - 1] = '\0';
		__uiDesignComplexColumnConfig(pNode, sId, i, pApp->arrComplexEditorColumnTitle[i], &tConfig);
		if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS && i >= 12 ) {
			tConfig.iType = i == 15 ? XUI_TABLE_CELL_TYPE_BOOL : i == 14 ? XUI_TABLE_CELL_TYPE_INT : XUI_TABLE_CELL_TYPE_FLOAT;
			if ( i == 14 ) __uiDesignComplexColumnSetRange(&tConfig, 0, 9, 0);
		}
		pApp->arrComplexEditorColumnType[i] = tConfig.iType;
		pApp->arrComplexEditorColumnRequired[i] = tConfig.bRequired;
		pApp->arrComplexEditorColumnRangeSet[i] = tConfig.bRangeSet;
		pApp->arrComplexEditorColumnMin[i] = tConfig.fMin;
		pApp->arrComplexEditorColumnMax[i] = tConfig.fMax;
		pApp->arrComplexEditorColumnPrecision[i] = tConfig.iPrecision;
		pApp->arrComplexEditorColumnEnumItems[i] = tConfig.pEnumItems;
		pApp->arrComplexEditorColumnEnumCount[i] = tConfig.iEnumCount;
		pApp->arrComplexEditorColumnEnumUseValue[i] = tConfig.bEnumUseValue;
		fWidth = (i == 0) ? 160.0f : 112.0f;
		if ( iCount >= 8 ) fWidth = (i == 0) ? 132.0f : 104.0f;
		if ( pApp->arrComplexEditorColumnType[i] == XUI_TABLE_CELL_TYPE_BOOL ) fWidth = 72.0f;
		if ( pApp->arrComplexEditorColumnType[i] == XUI_TABLE_CELL_TYPE_COLOR ) fWidth = 112.0f;
		if ( pApp->arrComplexEditorColumnType[i] == XUI_TABLE_CELL_TYPE_TEXTAREA ) fWidth = 180.0f;
		pApp->arrComplexEditorColumns[i].iId = i + 1;
		pApp->arrComplexEditorColumns[i].sId = pApp->arrComplexEditorColumnId[i];
		pApp->arrComplexEditorColumns[i].sTitle = pApp->arrComplexEditorColumnTitle[i];
		pApp->arrComplexEditorColumns[i].fWidth = fWidth;
		pApp->arrComplexEditorColumns[i].fMinWidth = 52.0f;
		pApp->arrComplexEditorColumns[i].bVisible = 1;
		pApp->arrComplexEditorColumns[i].bVisibleSet = 1;
		pApp->arrComplexEditorColumns[i].bResizable = 1;
		pApp->arrComplexEditorColumns[i].bResizableSet = 1;
		pApp->arrComplexEditorColumns[i].iAlign = XUI_TEXT_ALIGN_LEFT;
		pApp->arrComplexEditorColumns[i].iType = pApp->arrComplexEditorColumnType[i];
	}
}

static void __uiDesignComplexEditorAddParsedRow(ui_design_app_t* pApp, char** arrFields, int iFieldCount)
{
	int i;
	int iRow;

	if ( (pApp == NULL) || (arrFields == NULL) || (pApp->iComplexEditorRowCount >= UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS) ) return;
	iRow = pApp->iComplexEditorRowCount++;
	pApp->arrComplexEditorRows[iRow].fHeight = 24.0f;
	for ( i = 0; i < pApp->iComplexEditorColumnCount; ++i ) {
		__uiDesignComplexCopy(pApp->arrComplexEditorCellText[iRow][i], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, (i < iFieldCount) ? arrFields[i] : "");
	}
}

static void __uiDesignComplexEditorAddTreeRow(ui_design_app_t* pApp, int iId, int iParent, int iDepth, char** arrFields, int iFieldCount)
{
	char sId[32];
	char sParent[32];
	char sDepth[32];
	char* arrRow[9];

	if ( (pApp == NULL) || (arrFields == NULL) || (iFieldCount <= 0) ) return;
	snprintf(sId, sizeof(sId), "%d", iId);
	snprintf(sParent, sizeof(sParent), "%d", iParent);
	snprintf(sDepth, sizeof(sDepth), "%d", iDepth);
	arrRow[0] = sId;
	arrRow[1] = sParent;
	arrRow[2] = sDepth;
	arrRow[3] = arrFields[0];
	arrRow[4] = (iFieldCount > 1 && arrFields[1][0] != '\0') ? arrFields[1] : "true";
	arrRow[5] = (iFieldCount > 2 && arrFields[2][0] != '\0') ? arrFields[2] : "true";
	if ( iFieldCount > 5 ) {
		arrRow[6] = (arrFields[3][0] != '\0') ? arrFields[3] : "true";
		arrRow[7] = (arrFields[4][0] != '\0') ? arrFields[4] : "false";
		arrRow[8] = (arrFields[5][0] != '\0') ? arrFields[5] : "false";
	} else {
		arrRow[6] = "true";
		arrRow[7] = (iFieldCount > 3 && arrFields[3][0] != '\0') ? "true" : "false";
		arrRow[8] = (iFieldCount > 3 && arrFields[3][0] != '\0') ? arrFields[3] : "false";
	}
	__uiDesignComplexEditorAddParsedRow(pApp, arrRow, UI_DESIGN_COUNT_OF(arrRow));
}

static void __uiDesignComplexEditorLoadTreeRows(ui_design_app_t* pApp, const char* sValue)
{
	const char* sCursor;
	char sLine[1024];
	char sWork[1024];
	char* arrFields[UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS];
	int arrParentByDepth[32];
	int iFieldCount;
	int iDepth;
	int iSpaces;
	int iTabs;
	int i;
	int iId;
	int iParent;
	int iTemp;

	if ( pApp == NULL ) return;
	memset(arrParentByDepth, 0, sizeof(arrParentByDepth));
	sCursor = (sValue != NULL) ? sValue : "";
	while ( __uiDesignComplexNextLine(&sCursor, sLine, sizeof(sLine)) && pApp->iComplexEditorRowCount < UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS ) {
		iSpaces = 0;
		iTabs = 0;
		for ( i = 0; sLine[i] == ' ' || sLine[i] == '\t'; ++i ) {
			if ( sLine[i] == '\t' ) ++iTabs;
			else ++iSpaces;
		}
		iDepth = iTabs + (iSpaces / 2);
		if ( iDepth < 0 ) iDepth = 0;
		if ( iDepth >= (int)UI_DESIGN_COUNT_OF(arrParentByDepth) ) iDepth = (int)UI_DESIGN_COUNT_OF(arrParentByDepth) - 1;
		__uiDesignComplexCopy(sWork, sizeof(sWork), sLine);
		__uiDesignComplexTrim(sWork);
		if ( sWork[0] == '\0' ) continue;
		iFieldCount = __uiDesignComplexSplit(sWork, strchr(sWork, '|') != NULL ? '|' : 0, arrFields, UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS, strchr(sWork, '|') != NULL);
		if ( iFieldCount >= 4 &&
		     __uiDesignComplexParseIntStrict(arrFields[0], &iTemp) &&
		     __uiDesignComplexParseIntStrict(arrFields[1], &iParent) &&
		     __uiDesignComplexParseIntStrict(arrFields[2], &iDepth) ) {
			if ( iFieldCount >= 9 ) {
				__uiDesignComplexEditorAddParsedRow(pApp, arrFields, iFieldCount);
			} else {
				char* arrRow[9];
				arrRow[0] = arrFields[0];
				arrRow[1] = arrFields[1];
				arrRow[2] = arrFields[2];
				arrRow[3] = arrFields[3];
				arrRow[4] = (iFieldCount > 4 && arrFields[4][0] != '\0') ? arrFields[4] : "true";
				arrRow[5] = (iFieldCount > 5 && arrFields[5][0] != '\0') ? arrFields[5] : "true";
				arrRow[6] = "true";
				arrRow[7] = (iFieldCount > 6 && arrFields[6][0] != '\0') ? "true" : "false";
				arrRow[8] = (iFieldCount > 6 && arrFields[6][0] != '\0') ? arrFields[6] : "false";
				__uiDesignComplexEditorAddParsedRow(pApp, arrRow, UI_DESIGN_COUNT_OF(arrRow));
			}
			iId = iTemp;
			if ( iDepth >= 0 && iDepth < (int)UI_DESIGN_COUNT_OF(arrParentByDepth) ) arrParentByDepth[iDepth] = iId;
			continue;
		}
		iId = pApp->iComplexEditorRowCount + 1;
		if ( iFieldCount > 6 && __uiDesignComplexParseIntStrict(arrFields[6], &iTemp) ) iId = iTemp;
		else if ( iFieldCount > 4 && __uiDesignComplexParseIntStrict(arrFields[4], &iTemp) ) iId = iTemp;
		iParent = (iDepth > 0) ? arrParentByDepth[iDepth - 1] : -1;
		__uiDesignComplexEditorAddTreeRow(pApp, iId, iParent, iDepth, arrFields, iFieldCount);
		arrParentByDepth[iDepth] = iId;
	}
}

static int __uiDesignComplexCascaderFindRow(ui_design_app_t* pApp, int iParent, const char* sText)
{
	int iRow;
	int iValue;

	if ( (pApp == NULL) || (sText == NULL) ) return -1;
	for ( iRow = 0; iRow < pApp->iComplexEditorRowCount; ++iRow ) {
		if ( !__uiDesignComplexTextEqualsNoCase(pApp->arrComplexEditorCellText[iRow][0], sText) ) continue;
		if ( !__uiDesignComplexParseIntStrict(pApp->arrComplexEditorCellText[iRow][2], &iValue) ) iValue = -1;
		if ( iValue == iParent ) return iRow;
	}
	return -1;
}

static void __uiDesignComplexEditorAddCascaderRow(ui_design_app_t* pApp, const char* sText, int iParent, int bLeaf)
{
	char sValue[32];
	char sParent[32];
	char* arrRow[5];
	int iRow;

	if ( (pApp == NULL) || (sText == NULL) || (sText[0] == '\0') || (pApp->iComplexEditorRowCount >= UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS) ) return;
	iRow = pApp->iComplexEditorRowCount;
	snprintf(sValue, sizeof(sValue), "%d", iRow + 1);
	snprintf(sParent, sizeof(sParent), "%d", iParent);
	arrRow[0] = (char*)sText;
	arrRow[1] = sValue;
	arrRow[2] = sParent;
	arrRow[3] = bLeaf ? "true" : "false";
	arrRow[4] = "false";
	__uiDesignComplexEditorAddParsedRow(pApp, arrRow, UI_DESIGN_COUNT_OF(arrRow));
}

static void __uiDesignComplexEditorLoadCascaderPath(ui_design_app_t* pApp, const char* sPath)
{
	char sWork[1024];
	char* sCursor;
	char* sPart;
	int iParent;
	int iFound;
	int bLast;

	if ( (pApp == NULL) || (sPath == NULL) ) return;
	__uiDesignComplexCopy(sWork, sizeof(sWork), sPath);
	sCursor = sWork;
	iParent = -1;
	while ( sCursor[0] != '\0' ) {
		sPart = sCursor;
		while ( sCursor[0] != '\0' && sCursor[0] != '/' && sCursor[0] != '\\' ) ++sCursor;
		bLast = (sCursor[0] == '\0');
		if ( !bLast ) {
			sCursor[0] = '\0';
			++sCursor;
		}
		__uiDesignComplexTrim(sPart);
		if ( sPart[0] == '\0' ) continue;
		iFound = __uiDesignComplexCascaderFindRow(pApp, iParent, sPart);
		if ( iFound < 0 ) {
			iFound = pApp->iComplexEditorRowCount;
			__uiDesignComplexEditorAddCascaderRow(pApp, sPart, iParent, bLast);
		} else if ( !bLast ) {
			__uiDesignComplexCopy(pApp->arrComplexEditorCellText[iFound][3], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, "false");
		}
		iParent = iFound;
	}
}

static void __uiDesignComplexEditorLoadCascaderRows(ui_design_app_t* pApp, const char* sValue)
{
	const char* sCursor;
	char sLine[1024];
	char sWork[1024];
	char* arrFields[UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS];
	int iFieldCount;

	if ( pApp == NULL ) return;
	sCursor = (sValue != NULL) ? sValue : "";
	while ( __uiDesignComplexNextLine(&sCursor, sLine, sizeof(sLine)) && pApp->iComplexEditorRowCount < UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS ) {
		__uiDesignComplexCopy(sWork, sizeof(sWork), sLine);
		__uiDesignComplexTrim(sWork);
		if ( sWork[0] == '\0' ) continue;
		if ( strchr(sWork, '|') != NULL ) {
			iFieldCount = __uiDesignComplexSplit(sWork, '|', arrFields, UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS, 1);
			__uiDesignComplexEditorAddParsedRow(pApp, arrFields, iFieldCount);
		} else {
			__uiDesignComplexEditorLoadCascaderPath(pApp, sWork);
		}
	}
}

static void __uiDesignComplexEditorLoadStructured(ui_design_app_t* pApp, const ui_design_node_t* pNode, const char* sId, const ui_design_complex_schema_t* pSchema, const char* sValue)
{
	const char* sCursor;
	char sLine[1024];
	char sWork[1024];
	char* arrFields[UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS];
	int iFieldCount;
	int bSplit;
	int i;

	if ( (pApp == NULL) || (pSchema == NULL) ) return;
	memset(pApp->arrComplexEditorRows, 0, sizeof(pApp->arrComplexEditorRows));
	memset(pApp->arrComplexEditorCellText, 0, UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS * sizeof(*pApp->arrComplexEditorCellText));
	pApp->iComplexEditorRowCount = 0;
	pApp->cComplexEditorDelimiter = pSchema->cDelimiter;
	__uiDesignComplexEditorSetupColumns(pApp, pNode, sId, pSchema);
	if ( pSchema->bTreeIndentRows ) {
		__uiDesignComplexEditorLoadTreeRows(pApp, sValue);
		if ( pApp->iComplexEditorRowCount == 0 ) {
			pApp->iComplexEditorRowCount = 1;
			pApp->arrComplexEditorRows[0].fHeight = 24.0f;
		}
		__uiDesignComplexEditorRefreshGrid(pApp);
		return;
	}
	if ( pSchema->bCascaderPathRows ) {
		__uiDesignComplexEditorLoadCascaderRows(pApp, sValue);
		if ( pApp->iComplexEditorRowCount == 0 ) {
			pApp->iComplexEditorRowCount = 1;
			pApp->arrComplexEditorRows[0].fHeight = 24.0f;
		}
		__uiDesignComplexEditorRefreshGrid(pApp);
		return;
	}
	sCursor = (sValue != NULL) ? sValue : "";
	if ( __uiDesignMemberUsesCodec(pApp) && uiDesignRegistryBeginCollection(&sCursor) ) {
		while ( pApp->iComplexEditorRowCount < UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS &&
		        (iFieldCount = uiDesignRegistryReadCollectionRow(&sCursor, sLine, arrFields, UI_DESIGN_COUNT_OF(arrFields))) > 0 )
			__uiDesignComplexEditorAddParsedRow(pApp, arrFields, iFieldCount);
		__uiDesignComplexEditorRefreshGrid(pApp);
		return;
	}
	int bExplicitListSelection = 0;
	while ( __uiDesignComplexNextLine(&sCursor, sLine, sizeof(sLine)) && pApp->iComplexEditorRowCount < UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS ) {
		if ( sLine[0] == '\0' ) continue;
		if ( pSchema->bExplodeCommaRows && strchr(sLine, '|') == NULL && strchr(sLine, ',') != NULL ) {
			__uiDesignComplexCopy(sWork, sizeof(sWork), sLine);
			iFieldCount = __uiDesignComplexSplit(sWork, ',', arrFields, UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS, 1);
			for ( i = 0; i < iFieldCount && pApp->iComplexEditorRowCount < UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS; ++i ) {
				char* arrOne[1];
				arrOne[0] = arrFields[i];
				__uiDesignComplexEditorAddParsedRow(pApp, arrOne, 1);
			}
			continue;
		}
		__uiDesignComplexCopy(sWork, sizeof(sWork), sLine);
		bSplit = (pSchema->cDelimiter != 0 && strchr(sWork, pSchema->cDelimiter) != NULL);
		char cDelimiter = bSplit ? pSchema->cDelimiter : 0;
		if ( !bSplit && pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK && strchr(sWork, ':') ) cDelimiter = ':';
		if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_ROWS && strchr(sWork, ',') ) cDelimiter = ',';
		iFieldCount = __uiDesignComplexSplit(sWork, cDelimiter, arrFields, UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS, cDelimiter != 0);
		if ( __uiDesignMemberTextVisible(pApp) && !arrFields[0][0] ) continue;
		if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST && iFieldCount >= 3 ) bExplicitListSelection = 1;
		__uiDesignComplexEditorAddParsedRow(pApp, arrFields, iFieldCount);
	}
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST && !bExplicitListSelection ) {
		int iSelected = uiDesignNodeGetPropertyInt(pNode, "data.selected", 0);
		for ( i = 0; i < pApp->iComplexEditorRowCount; ++i ) {
			char (*pRow)[UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY] = pApp->arrComplexEditorCellText[i];
			__uiDesignComplexCopy(pRow[2], sizeof(pRow[2]), i == iSelected ? "true" : "false");
		}
	}
	if ( pApp->iComplexEditorRowCount == 0 ) {
		pApp->iComplexEditorRowCount = 1;
		pApp->arrComplexEditorRows[0].fHeight = 24.0f;
	}
	__uiDesignComplexEditorRefreshGrid(pApp);
}

static int __uiDesignComplexEditorSerializeStructured(ui_design_app_t* pApp, char* sBuffer, int iCapacity)
{
	int iLength;
	int iRow;
	int iColumn;
	int iLast;
	int bNeedNewline;

	if ( (sBuffer == NULL) || (iCapacity <= 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	sBuffer[0] = '\0';
	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iLength = 0;
	if ( __uiDesignMemberUsesCodec(pApp) ) {
		size_t iUsed = 0;
		for ( iRow = 0; iRow < pApp->iComplexEditorRowCount; ++iRow ) {
			const char* arrFields[UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS];
			iLast = pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_ROWS ? 0 : -1;
			for ( iColumn = 0; iColumn < pApp->iComplexEditorColumnCount; ++iColumn ) {
				arrFields[iColumn] = pApp->arrComplexEditorCellText[iRow][iColumn];
				if ( arrFields[iColumn][0] ) iLast = iColumn;
			}
			if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_ROWS && iLast == 0 && !arrFields[0][0] ) {
				arrFields[1] = "";
				iLast = 1;
			}
			if ( iLast >= 0 ) {
				int iRet = uiDesignRegistryWriteCollectionRow(sBuffer, iCapacity, &iUsed, arrFields, iLast + 1);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		return XUI_OK;
	}
	bNeedNewline = 0;
	for ( iRow = 0; iRow < pApp->iComplexEditorRowCount; ++iRow ) {
		iLast = -1;
		for ( iColumn = 0; iColumn < pApp->iComplexEditorColumnCount; ++iColumn ) {
			if ( pApp->arrComplexEditorCellText[iRow][iColumn][0] != '\0' ) iLast = iColumn;
		}
		if ( iLast < 0 ) continue;
		if ( bNeedNewline && !__uiDesignComplexAppend(sBuffer, iCapacity, &iLength, "\n") ) return XUI_ERROR_BUFFER_TOO_SMALL;
		for ( iColumn = 0; iColumn <= iLast; ++iColumn ) {
			if ( iColumn > 0 ) {
				char sDelim[2];
				sDelim[0] = (pApp->cComplexEditorDelimiter != 0) ? pApp->cComplexEditorDelimiter : '|';
				sDelim[1] = '\0';
				if ( !__uiDesignComplexAppend(sBuffer, iCapacity, &iLength, sDelim) ) return XUI_ERROR_BUFFER_TOO_SMALL;
			}
			if ( !__uiDesignComplexAppend(sBuffer, iCapacity, &iLength, pApp->arrComplexEditorCellText[iRow][iColumn]) ) return XUI_ERROR_BUFFER_TOO_SMALL;
		}
		bNeedNewline = 1;
	}
	return XUI_OK;
}

static int __uiDesignComplexValidateCapacity(ui_design_app_t* pApp, int iRow, int iColumn, const char* sValue)
{
	char sPrevious[UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY];
	char sSerialized[UI_DESIGN_PROPERTY_VALUE_CAPACITY];
	int iRet;
	if ( iRow < 0 || iRow >= pApp->iComplexEditorRowCount ) return 0;
	__uiDesignComplexCopy(sPrevious, sizeof(sPrevious), pApp->arrComplexEditorCellText[iRow][iColumn]);
	__uiDesignComplexCopy(pApp->arrComplexEditorCellText[iRow][iColumn], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, sValue);
	iRet = __uiDesignComplexEditorSerializeStructured(pApp, sSerialized, sizeof(sSerialized));
	__uiDesignComplexCopy(pApp->arrComplexEditorCellText[iRow][iColumn], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, sPrevious);
	if ( iRet != XUI_OK ) (void)xuiLabelSetText(pApp->pComplexEditorMessage, "Collection exceeds the document property size limit.");
	return iRet == XUI_OK;
}

static void __uiDesignComplexSummary(const ui_design_node_t* pNode, const char* sId,
	const char* sValue, int bChinese, char* sBuffer, size_t iCapacity)
{
	ui_design_complex_schema_t tSchema = __uiDesignComplexSchema(pNode, sId);
	const char* sCursor = sValue != NULL ? sValue : "";
	const char* sUnit = bChinese ? "\u4e2a\u9879\u76ee" : "items";
	char sLine[UI_DESIGN_PROPERTY_VALUE_CAPACITY];
	char* arrFields[UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS];
	int iCount = 0;
	if ( __uiDesignComplexEquals(sId, "data.columns") || __uiDesignComplexEquals(sId, "data.configFields") )
		sUnit = bChinese ? "\u4e2a\u5b57\u6bb5" : "fields";
	else if ( __uiDesignComplexEquals(sId, "data.rows") ) sUnit = bChinese ? "\u884c\u6570\u636e" : "rows";
	else if ( __uiDesignComplexEquals(sId, "data.nodes") ) sUnit = bChinese ? "\u4e2a\u8282\u70b9" : "nodes";
	else if ( __uiDesignComplexEquals(sId, "data.properties") ) sUnit = bChinese ? "\u4e2a\u5c5e\u6027" : "properties";
	if ( uiDesignRegistryBeginCollection(&sCursor) ) {
		while ( uiDesignRegistryReadCollectionRow(&sCursor, sLine, arrFields, UI_DESIGN_COUNT_OF(arrFields)) > 0 ) ++iCount;
		snprintf(sBuffer, iCapacity, "%d %s", iCount, sUnit);
		return;
	}
	while ( __uiDesignComplexNextLine(&sCursor, sLine, sizeof(sLine)) ) {
		__uiDesignComplexTrim(sLine);
		if ( !sLine[0] ) continue;
		if ( tSchema.bExplodeCommaRows && strchr(sLine, '|') == NULL ) {
			int i, n = __uiDesignComplexSplit(sLine, ',', arrFields, UI_DESIGN_COUNT_OF(arrFields), 1);
			for ( i = 0; i < n; ++i ) if ( arrFields[i][0] ) ++iCount;
		} else ++iCount;
	}
	snprintf(sBuffer, iCapacity, "%d %s", iCount, sUnit);
}

static void __uiDesignComplexEditorDestroyPreview(ui_design_app_t* pApp)
{
	ui_design_node_t* pNode = pApp->pComplexPreviewNode;
	if ( pNode == NULL ) return;
	if ( pNode->pWidget != NULL ) xuiWidgetDestroy(pNode->pWidget);
	uiDesignAppReleaseNodeRuntime(pApp, pNode);
	uiDesignNodeReleaseStorage(pNode);
	free(pNode);
	pApp->pComplexPreviewNode = NULL;
}

static void __uiDesignComplexPreviewLayer(xui_widget pWidget)
{
	xui_widget pChild;
	(void)xuiWidgetSetLayer(pWidget, XUI_LAYER_FLOATING, XUI_WINDOW_Z_TOPMOST);
	for ( pChild = xuiWidgetGetFirstChild(pWidget); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) )
		__uiDesignComplexPreviewLayer(pChild);
}

static void __uiDesignComplexEditorRefreshPreview(ui_design_app_t* pApp)
{
	ui_design_node_t* pSource;
	ui_design_node_t* pPreview;
	const ui_design_control_desc_t* pDesc;
	xui_rect_t tHost;
	int i, iRet;
	if ( pApp->iComplexEditorNodeId <= 0 || pApp->pComplexEditorPreview == NULL ) return;
	pSource = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iComplexEditorNodeId);
	if ( pSource == NULL ) return;
	pDesc = uiDesignRegistryFind(pSource->iType);
	/* Popups manage an overlay lifetime, so their preview remains on the artboard. */
	if ( pSource->iType == UI_DESIGN_NODE_POPUP ||
	     pSource->iType == UI_DESIGN_NODE_MENU ) return;
	if ( pDesc == NULL || pDesc->onCreate == NULL || pDesc->onApply == NULL ) return;
	if ( pApp->pComplexPreviewNode == NULL ) pApp->pComplexPreviewNode = calloc(1, sizeof(*pSource));
	pPreview = pApp->pComplexPreviewNode;
	if ( pPreview == NULL ) return;
	pPreview->iId = -1;
	pPreview->iType = pSource->iType;
	pPreview->bEnabled = pSource->bEnabled;
	pPreview->bVisible = 1;
	pPreview->bChecked = pSource->bChecked;
	__uiDesignComplexCopy(pPreview->sText, sizeof(pPreview->sText), pSource->sText);
	uiDesignNodeClearProperties(pPreview);
	for ( i = 0; i < pSource->iPropertyCount; ++i ) {
		if ( uiDesignNodeSetProperty(pPreview, pSource->arrProperties[i].sId, pSource->arrProperties[i].sValue) != XUI_OK ) return;
	}
	tHost = xuiWidgetGetRect(pApp->pComplexEditorPreview);
	pPreview->tRect = (xui_rect_t){8, 8, tHost.fW - 16, tHost.fH - 16};
	if ( uiDesignNodeEnsureRuntime(pPreview) != XUI_OK ) return;
	if ( pPreview->pWidget == NULL ) {
		iRet = pDesc->onCreate(pApp, pPreview, &pPreview->pWidget);
		if ( iRet != XUI_OK ) { __uiDesignComplexEditorDestroyPreview(pApp); return; }
		(void)xuiWidgetAddChild(pApp->pComplexEditorPreview, pPreview->pWidget);
	}
	(void)pDesc->onApply(pApp, pPreview);
	(void)xuiWidgetSetRect(pPreview->pWidget, pPreview->tRect);
	(void)xuiWidgetSetSizeMode(pPreview->pWidget, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	(void)xuiWidgetSetFlowMode(pPreview->pWidget, XUI_FLOW_ABSOLUTE);
	__uiDesignComplexPreviewLayer(pPreview->pWidget);
	(void)xuiWidgetSetHitTestVisible(pPreview->pWidget, 0);
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS && pApp->iComplexEditorSelected >= 0 ) {
		xui_widget pTable = uiDesignRegistryTableView(pPreview);
		(void)xuiTableViewSetSelectionMode(pTable, XUI_TABLE_VIEW_SELECTION_CELL);
		(void)xuiTableViewSetSelectedCell(pTable, 0, pApp->iComplexEditorSelected);
		(void)xuiTableViewEnsureCellVisible(pTable, 0, pApp->iComplexEditorSelected);
	}
}

static int __uiDesignComplexEditorApply(ui_design_app_t* pApp)
{
	char sValue[UI_DESIGN_PROPERTY_VALUE_CAPACITY];
	const char* sText;
	int iRet, iRow, iColumn;
	if ( pApp == NULL || pApp->iComplexEditorNodeId <= 0 || pApp->bSyncingComplexEditor || !pApp->bComplexEditorModified ) return XUI_OK;
	if ( pApp->bComplexEditorStructured ) {
		for ( iRow = 0; iRow < pApp->iComplexEditorRowCount; ++iRow ) {
			if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS ) {
				float fMin, fMax;
				if ( __uiDesignComplexParseFloatStrict(pApp->arrComplexEditorCellText[iRow][12], &fMin) &&
				     __uiDesignComplexParseFloatStrict(pApp->arrComplexEditorCellText[iRow][13], &fMax) && fMin > fMax ) {
					(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Minimum value must be at most the maximum value.");
					return XUI_ERROR_INVALID_ARGUMENT;
				}
			}
			for ( iColumn = 0; iColumn < pApp->iComplexEditorColumnCount; ++iColumn ) {
				if ( pApp->iMemberEditor != UI_DESIGN_MEMBER_EDITOR_ROWS &&
				     !__uiDesignComplexGridValidate(NULL, iRow, iColumn, pApp->arrComplexEditorCellText[iRow][iColumn], 0, pApp) ) {
					(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Correct the invalid member property before applying.");
					return XUI_ERROR_INVALID_ARGUMENT;
				}
			}
		}
		iRet = __uiDesignComplexEditorSerializeStructured(pApp, sValue, sizeof(sValue));
		if ( iRet != XUI_OK ) {
			(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Collection exceeds the document property size limit. No data was truncated.");
			return iRet;
		}
		sText = sValue;
	} else sText = xuiTextEditGetText(pApp->pComplexEditorText);
	if ( sText == NULL ) sText = "";
	if ( strcmp(sText, pApp->sComplexEditorApplied) == 0 ) return XUI_OK;
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK && pApp->iDockRemovedWindow >= 0 ) {
		ui_design_model_t* pModel = &pApp->pSession->tModel;
		ui_design_node_t* pNode = uiDesignModelGetNode(pModel, pApp->iComplexEditorNodeId);
		iRet = uiDesignRegistryRemoveDockWindowFromLayout(pNode, pApp->iDockRemovedWindow);
		if ( iRet == XUI_OK ) iRet = uiDesignModelSetProperty(pModel, pNode->iId, pApp->sComplexEditorPropertyId, sText);
		if ( iRet == XUI_OK ) iRet = uiDesignAppSyncNodeWidget(pApp, pNode);
		if ( iRet == XUI_OK ) (void)uiDesignInspectorRefresh(pApp);
		pApp->iDockRemovedWindow = -1;
	} else iRet = uiDesignAppSetNodeProperty(pApp, pApp->iComplexEditorNodeId, pApp->sComplexEditorPropertyId, sText);
	if ( iRet != XUI_OK ) return iRet;
	pApp->bComplexEditorChanged = 1;
	if ( __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.panes") ) {
		char sCount[16];
		snprintf(sCount, sizeof(sCount), "%d", pApp->iComplexEditorRowCount);
		iRet = uiDesignAppSetNodeProperty(pApp, pApp->iComplexEditorNodeId, "data.paneCount", sCount);
		if ( iRet != XUI_OK ) return iRet;
	}
	__uiDesignComplexCopy(pApp->sComplexEditorApplied, sizeof(pApp->sComplexEditorApplied), sText);
	(void)xuiLabelSetText(pApp->pComplexEditorMessage, "");
	__uiDesignComplexEditorRefreshPreview(pApp);
	return XUI_OK;
}

static void __uiDesignComplexEditorRefreshMembers(ui_design_app_t* pApp)
{
	int iRow, iColumn, iName = 0;
	char sSummary[96];
	if ( pApp == NULL || !pApp->bComplexEditorCollection || pApp->pComplexEditorMembers == NULL ) return;
	for ( iColumn = 0; iColumn < pApp->iComplexEditorColumnCount; ++iColumn ) {
		const char* sTitle = pApp->arrComplexEditorColumnTitle[iColumn];
		if ( __uiDesignComplexTextEqualsNoCase(sTitle, "Title") || __uiDesignComplexTextEqualsNoCase(sTitle, "Name") ||
		     __uiDesignComplexTextEqualsNoCase(sTitle, "Text") ) { iName = iColumn; break; }
	}
	for ( iRow = 0; iRow < pApp->iComplexEditorRowCount; ++iRow ) {
		const char* sName = pApp->arrComplexEditorCellText[iRow][iName];
		const char* sState = "";
		if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST ) {
			const char* sEnabled = pApp->arrComplexEditorCellText[iRow][1];
			const char* sSelected = pApp->arrComplexEditorCellText[iRow][2];
			if ( strcmp(sEnabled, "false") == 0 ) sState = "  · Disabled";
			else if ( strcmp(sSelected, "true") == 0 ) sState = "  · Selected";
		}
		if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK ) {
			ui_design_node_t* pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iComplexEditorNodeId);
			xui_dock_window_info_t tInfo = {0};
			if ( pNode && xuiDockPanelGetWindowInfo(pNode->pWidget, iRow, &tInfo) == XUI_OK ) {
				if ( tInfo.iState == XUI_DOCK_PANEL_WINDOW_HIDDEN ) sState = "  · Hidden";
				else if ( tInfo.iState == XUI_DOCK_PANEL_WINDOW_FLOATING ) sState = "  · Floating";
				else if ( tInfo.iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE ) sState = "  · Auto-hide";
				else sState = "  · Docked";
			}
		}
		int iTitleLength = (int)strcspn(sName, "\r\n");
		snprintf(pApp->arrComplexEditorMemberText[iRow], sizeof(pApp->arrComplexEditorMemberText[iRow]),
			"%.*s%s%s", iTitleLength, sName, sName[0] ? "" : "(untitled)", sState);
		if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_NONE )
			snprintf(pApp->arrComplexEditorMemberText[iRow], sizeof(pApp->arrComplexEditorMemberText[iRow]),
				"%d. %s", iRow + 1, sName[0] ? sName : "(new member)");
		if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_MERGES ) {
			snprintf(pApp->arrComplexEditorMemberText[iRow], sizeof(pApp->arrComplexEditorMemberText[iRow]),
				"R%d C%d  ·  %d × %d", atoi(pApp->arrComplexEditorCellText[iRow][0]) + 1,
				atoi(pApp->arrComplexEditorCellText[iRow][1]) + 1, atoi(pApp->arrComplexEditorCellText[iRow][2]),
				atoi(pApp->arrComplexEditorCellText[iRow][3]));
		}
		pApp->arrComplexEditorMembers[iRow] = pApp->arrComplexEditorMemberText[iRow];
	}
	pApp->bSyncingComplexEditor = 1;
	(void)xuiListViewSetItems(pApp->pComplexEditorMembers, pApp->arrComplexEditorMembers, pApp->iComplexEditorRowCount);
	if ( pApp->iComplexEditorSelected >= pApp->iComplexEditorRowCount ) pApp->iComplexEditorSelected = pApp->iComplexEditorRowCount - 1;
	(void)xuiListViewSetSelected(pApp->pComplexEditorMembers, pApp->iComplexEditorSelected);
	pApp->bSyncingComplexEditor = 0;
	const char* sGroup = pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST ? "Items" :
		pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK ? "Window library" :
		pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS ? "Columns" :
		pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_MERGES ? "Merged regions" : "Members";
	snprintf(sSummary, sizeof(sSummary), "%s (%d)", sGroup, pApp->iComplexEditorRowCount);
	(void)xuiLabelSetText(pApp->pComplexEditorMembersTitle, sSummary);
	if ( !pApp->bDockChoosingDestination ) (void)xuiButtonSetText(pApp->pComplexEditorDelete,
		pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_NONE ? "Del" : "Remove");
	(void)xuiWidgetSetEnabled(pApp->pComplexEditorDelete, pApp->iComplexEditorSelected >= 0 &&
		(!pApp->bDockChoosingDestination || xuiComboBoxGetSelected(pApp->pDockMoveDestination) >= 0));
	(void)xuiWidgetSetEnabled(pApp->pComplexEditorUp, pApp->iComplexEditorSelected > 0);
	(void)xuiWidgetSetEnabled(pApp->pComplexEditorDown, pApp->iComplexEditorSelected >= 0 && pApp->iComplexEditorSelected + 1 < pApp->iComplexEditorRowCount);
}

static const char* __uiDesignComplexMemberValue(ui_design_app_t* pApp, int iRow, int iColumn)
{
	const char* sValue = pApp->arrComplexEditorCellText[iRow][iColumn];
	ui_design_node_t* pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iComplexEditorNodeId);
	if ( sValue[0] || !__uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.columns") ) return sValue;
	switch ( iColumn ) {
	case 1: return iRow == 0 ? "130" : "92";
	case 2:
		{
			int iType = __uiDesignComplexDefaultTableCellType(pApp->arrComplexEditorCellText[iRow][0], iRow, pNode && pNode->iType == UI_DESIGN_NODE_TABLEGRID);
			if ( iType >= 0 && iType < UI_DESIGN_COUNT_OF(g_arrComplexPropertyTypeEnum) ) return g_arrComplexPropertyTypeEnum[iType].sText;
			return "text";
		}
	case 3: return pApp->arrComplexEditorCellText[iRow][0];
	case 4: case 5: return "true";
	case 6: return "left";
	case 7: return "24";
	case 8: return "0";
	default: return sValue;
	}
}

static int __uiDesignMemberFlag(ui_design_app_t* pApp, int iRow, int iFlag)
{
	int bDock = pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK;
	const char* sValue = pApp->arrComplexEditorCellText[iRow][(bDock ? 3 : 1) + iFlag];
	if ( !sValue[0] ) return bDock || iFlag == 0;
	return __uiDesignComplexTextEqualsNoCase(sValue, "true") || strcmp(sValue, "1") == 0 ||
		__uiDesignComplexTextEqualsNoCase(sValue, "yes") || __uiDesignComplexTextEqualsNoCase(sValue, "on") ||
		__uiDesignComplexTextEqualsNoCase(sValue, iFlag ? "selected" : "enabled");
}

static void __uiDesignComplexEditorRefreshDetails(ui_design_app_t* pApp)
{
	static const char* arrColumnNames[] = {"Field title", "Width", "Data type", "Identifier", "Visible", "Resizable",
		"Alignment", "Minimum width", "Maximum width", "Background color", "Text color", "Grid color",
		"Minimum value", "Maximum value", "Decimal places", "Allow empty value"};
	int iRow = pApp->iComplexEditorSelected;
	int iColumn, iProperty, iCategory, iType;
	int bFields = __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.columns");
	char sDescription[256];
	xui_property_desc_t tProperty;
	xui_table_grid_editor_config_t tConfig;
	pApp->bComplexEditorRefreshDetails = 0;
	if ( !pApp->bComplexEditorCollection || pApp->pComplexEditorDetails == NULL ) return;
	int bHasMember = iRow >= 0 && iRow < pApp->iComplexEditorRowCount;
	int bList = pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST;
	int bDock = pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK;
	int bTable = pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS;
	pApp->bSyncingComplexEditor = 1;
	(void)xuiLabelSetText(pApp->pComplexEditorDetailsTitle, bList ? "Item text" : bDock ? "Window title" :
		bTable ? "Column title" : pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_MERGES ? "Region" : "Properties");
	if ( __uiDesignMemberTextVisible(pApp) ) {
		const char* sText = bHasMember ? pApp->arrComplexEditorCellText[iRow][0] : "";
		int iLimit = __uiDesignMemberTextLimit(pApp);
		int iLength = (int)strlen(sText);
		(void)xuiTextEditSetMaxLength(pApp->pMemberText, iLimit > iLength ? iLimit : iLength);
		if ( strcmp(xuiTextEditGetText(pApp->pMemberText), sText) != 0 ) (void)xuiTextEditSetText(pApp->pMemberText, sText);
		(void)xuiWidgetSetEnabled(pApp->pMemberText, bHasMember);
	}
	if ( bList || bDock ) {
		(void)xuiCheckBoxSetText(pApp->arrMemberChecks[0], bDock ? "Allow closing" : "Enabled");
		(void)xuiCheckBoxSetText(pApp->arrMemberChecks[1], bDock ? "Allow docking" : "Initially selected");
		for ( int i = 0; i < 2; ++i )
			(void)xuiCheckBoxSetChecked(pApp->arrMemberChecks[i], bHasMember && __uiDesignMemberFlag(pApp, iRow, i) &&
				(bDock || i == 0 || __uiDesignMemberFlag(pApp, iRow, 0)));
		(void)xuiWidgetSetEnabled(pApp->arrMemberChecks[0], bHasMember);
		(void)xuiWidgetSetEnabled(pApp->arrMemberChecks[1], bHasMember && (bDock || __uiDesignMemberFlag(pApp, iRow, 0)));
	}
	(void)xuiPropertyGridClear(pApp->pComplexEditorDetails);
	if ( bHasMember && !bList && !bDock ) {
		iCategory = xuiPropertyGridAddCategory(pApp->pComplexEditorDetails, "member", bTable ? "Column settings" : "Member Properties", 1);
		int iSampleType = bTable ? __uiDesignComplexTableCellTypeFromText(__uiDesignComplexMemberValue(pApp, iRow, 2), XUI_TABLE_CELL_TYPE_TEXT) : 0;
		int bNumeric = iSampleType == XUI_TABLE_CELL_TYPE_FLOAT || iSampleType == XUI_TABLE_CELL_TYPE_INT;
		for ( iColumn = 0; iColumn < pApp->iComplexEditorColumnCount; ++iColumn ) {
			if ( bTable ) {
				if ( iColumn == 0 || iColumn == 3 ) continue;
				if ( !pApp->bMemberAdvanced && iColumn != 1 && iColumn != 2 && iColumn != 6 ) continue;
				if ( (!bNumeric && iColumn >= 12 && iColumn <= 14) ||
				     (iColumn == 14 && iSampleType != XUI_TABLE_CELL_TYPE_FLOAT) ) continue;
			}
			memset(&tProperty, 0, sizeof(tProperty));
			if ( iColumn == 6 && __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.panes") ) tProperty.iFlags = XUI_PROPERTY_FLAG_READONLY;
			if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_MERGES && iColumn < 4 ) tProperty.iFlags = XUI_PROPERTY_FLAG_READONLY;
			iType = __uiDesignComplexCellType(pApp, iRow, iColumn);
			tProperty.sId = pApp->arrComplexEditorColumnId[iColumn];
			tProperty.sName = bFields && iColumn < UI_DESIGN_COUNT_OF(arrColumnNames) ? arrColumnNames[iColumn] : pApp->arrComplexEditorColumnTitle[iColumn];
			snprintf(sDescription, sizeof(sDescription), "%s%s", tProperty.sName,
				pApp->arrComplexEditorColumnRequired[iColumn] ? " (required)." : " (optional; empty uses the control default).");
			if ( bFields && iColumn == 8 ) snprintf(sDescription, sizeof(sDescription), "Maximum field width. Zero means no upper limit.");
			tProperty.sDescription = sDescription;
			tProperty.iType = iType;
			tProperty.sValue = __uiDesignComplexMemberValue(pApp, iRow, iColumn);
			tProperty.sDefaultValue = tProperty.sValue;
			iProperty = xuiPropertyGridAddProperty(pApp->pComplexEditorDetails, iCategory, &tProperty);
			memset(&tConfig, 0, sizeof(tConfig));
			tConfig.fMin = -1000000000.0f;
			tConfig.fMax = 1000000000.0f;
			tConfig.iPrecision = iType == XUI_TABLE_CELL_TYPE_INT ? 0 : 2;
			tConfig.fStep = 1;
			tConfig.bNullable = !pApp->arrComplexEditorColumnRequired[iColumn];
			(void)__uiDesignComplexGridEditorConfig(NULL, iRow, iColumn, iType, &tConfig, pApp);
			if ( tConfig.arrEnumItemData != NULL && !tConfig.bEnumUseValue )
				tConfig.iEnumSelected = __uiDesignComplexEnumIndex(tConfig.arrEnumItemData, tConfig.iEnumItemCount, tProperty.sValue);
			(void)xuiPropertyGridSetEditorConfig(pApp->pComplexEditorDetails, iProperty, &tConfig);
		}
	}
	pApp->bSyncingComplexEditor = 0;
}

static int __uiDesignComplexDetailsValidate(xui_widget pWidget, int iProperty, const char* sId, const char* sValue, int iType, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	int i;
	(void)pWidget; (void)iProperty;
	if ( pApp->bSyncingComplexEditor ) return 1;
	for ( i = 0; i < pApp->iComplexEditorColumnCount; ++i ) {
		if ( strcmp(sId, pApp->arrComplexEditorColumnId[i]) == 0 )
			return __uiDesignComplexGridValidate(NULL, pApp->iComplexEditorSelected, i, sValue, iType, pApp) &&
				__uiDesignComplexValidateCapacity(pApp, pApp->iComplexEditorSelected, i, sValue);
	}
	return 0;
}

static int __uiDesignComplexDetailsRender(xui_widget pWidget, int iProperty, int iColumn,
	const xui_table_view_cell_t* pCell, xui_draw_context_t* pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	xui_text_item_t tText = {0};
	(void)pWidget; (void)iProperty; (void)iColumn; (void)iState;
	if ( pCell == NULL || (pCell->sText != NULL && pCell->sText[0]) ) return 0;
	tText.iSize = sizeof(tText);
	tText.pFont = pApp->pFont;
	tText.sText = "(default)";
	tText.iTextSize = -1;
	tText.iFlags = XUI_TEXT_SHAPE_DEFAULT;
	tRect.fX += 8;
	tRect.fW -= 16;
	(void)pApp->tProxy.drawText(&pApp->tProxy, pDraw, &tText, tRect, XUI_COLOR_RGBA(108, 120, 134, 255),
		XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
	return 1;
}

static void __uiDesignComplexDetailsChange(xui_widget pWidget, int iProperty, const char* sId, const char* sValue, int iType, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	int i;
	(void)pWidget; (void)iProperty;
	if ( pApp->bSyncingComplexEditor ) return;
	for ( i = 0; i < pApp->iComplexEditorColumnCount; ++i ) {
		if ( strcmp(sId, pApp->arrComplexEditorColumnId[i]) == 0 ) {
			__uiDesignComplexGridSet(NULL, pApp->iComplexEditorSelected, i, sValue, iType, pApp);
			break;
		}
	}
}

static int __uiDesignComplexEditorFinishEdit(ui_design_app_t* pApp)
{
	int iRet;
	if ( __uiDesignMemberTextVisible(pApp) && pApp->iComplexEditorSelected >= 0 ) {
		int iRow = pApp->iComplexEditorSelected;
		const char* sText = xuiTextEditGetText(pApp->pMemberText);
		if ( strcmp(sText, pApp->arrComplexEditorCellText[iRow][0]) != 0 ) {
			(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Enter a title or text before continuing.");
			return XUI_ERROR_INVALID_ARGUMENT;
		}
	}
	if ( pApp->bComplexEditorCollection ) {
		iRet = xuiPropertyGridEndEdit(pApp->pComplexEditorDetails, 1);
		if ( iRet <= 0 || xuiPropertyGridIsEditing(pApp->pComplexEditorDetails) ) return XUI_ERROR_INVALID_ARGUMENT;
	} else {
		iRet = xuiTableGridEndEdit(pApp->pComplexEditorGrid, 1);
		if ( iRet <= 0 || xuiTableGridIsEditing(pApp->pComplexEditorGrid) ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __uiDesignComplexEditorApply(pApp);
}

static void __uiDesignComplexMemberSelect(xui_widget pWidget, int iIndex, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	if ( pApp->bSyncingComplexEditor || iIndex == pApp->iComplexEditorSelected ) return;
	if ( __uiDesignComplexEditorFinishEdit(pApp) != XUI_OK ) {
		pApp->bSyncingComplexEditor = 1;
		(void)xuiListViewSetSelected(pWidget, pApp->iComplexEditorSelected);
		pApp->bSyncingComplexEditor = 0;
		return;
	}
	pApp->iComplexEditorSelected = iIndex;
	pApp->bDockChoosingDestination = 0;
	__uiDesignComplexEditorSetStructuredVisible(pApp);
	__uiDesignComplexEditorRefreshDetails(pApp);
	__uiDesignComplexEditorRefreshMembers(pApp);
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS && pApp->pComplexPreviewNode ) {
		xui_widget pTable = uiDesignRegistryTableView(pApp->pComplexPreviewNode);
		(void)xuiTableViewSetSelectedCell(pTable, 0, iIndex);
		(void)xuiTableViewEnsureCellVisible(pTable, 0, iIndex);
	}
}

static void __uiDesignComplexTextChange(xui_widget pWidget, const char* sText, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	(void)pWidget; (void)sText;
	if ( pApp->bSyncingComplexEditor ) return;
	pApp->bComplexEditorModified = 1;
	(void)__uiDesignComplexEditorApply(pApp);
}

static void __uiDesignMemberTextChange(xui_widget pWidget, const char* sText, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	int iRow = pApp->iComplexEditorSelected;
	(void)pWidget;
	if ( pApp->bSyncingComplexEditor || iRow < 0 ) return;
	if ( sText[strspn(sText, " \r\n\t")] == '\0' ) {
		(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Enter a title or text before continuing.");
		return;
	}
	if ( strlen(sText) > (size_t)__uiDesignMemberTextLimit(pApp) ) {
		(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Shorten the text to fit this control.");
		return;
	}
	char (*pRow)[UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY] = pApp->arrComplexEditorCellText[iRow];
	int bPreserveId = pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS && !pRow[3][0];
	if ( bPreserveId ) __uiDesignComplexCopy(pRow[3], sizeof(pRow[3]), pRow[0]);
	if ( !__uiDesignComplexValidateCapacity(pApp, iRow, 0, sText) ) {
		if ( bPreserveId ) pRow[3][0] = '\0';
		return;
	}
	__uiDesignComplexCopy(pApp->arrComplexEditorCellText[iRow][0], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, sText);
	pApp->bComplexEditorModified = 1;
	(void)__uiDesignComplexEditorApply(pApp);
	__uiDesignComplexEditorRefreshMembers(pApp);
}

static void __uiDesignMemberCheckChange(xui_widget pWidget, int iState, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	int iRow = pApp->iComplexEditorSelected;
	int iFlag = pWidget == pApp->arrMemberChecks[1];
	int bList = pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST;
	int bChecked = iState != 0;
	if ( pApp->bSyncingComplexEditor || iRow < 0 ) return;
	if ( bList && iFlag && bChecked ) {
		ui_design_node_t* pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iComplexEditorNodeId);
		if ( pNode && xuiListViewGetSelectionMode(pNode->pWidget) == XUI_SELECTION_SINGLE ) {
			for ( int i = 0; i < pApp->iComplexEditorRowCount; ++i )
				__uiDesignComplexCopy(pApp->arrComplexEditorCellText[i][2], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, "false");
		}
	}
	int iColumn = (bList ? 1 : 3) + iFlag;
	__uiDesignComplexCopy(pApp->arrComplexEditorCellText[iRow][iColumn], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, bChecked ? "true" : "false");
	if ( bList && !iFlag && !bChecked )
		__uiDesignComplexCopy(pApp->arrComplexEditorCellText[iRow][2], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, "false");
	pApp->bComplexEditorModified = 1;
	(void)__uiDesignComplexEditorApply(pApp);
	pApp->bSyncingComplexEditor = 1;
	if ( bList && !iFlag ) {
		if ( !bChecked ) (void)xuiCheckBoxSetChecked(pApp->arrMemberChecks[1], 0);
		(void)xuiWidgetSetEnabled(pApp->arrMemberChecks[1], bChecked);
	}
	pApp->bSyncingComplexEditor = 0;
	__uiDesignComplexEditorRefreshMembers(pApp);
}

static void __uiDesignMemberAdvancedClick(xui_widget pWidget, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	if ( __uiDesignComplexEditorFinishEdit(pApp) != XUI_OK ) return;
	pApp->bMemberAdvanced = !pApp->bMemberAdvanced;
	(void)xuiButtonSetText(pWidget, pApp->bMemberAdvanced ? "Hide advanced" : "Advanced");
	__uiDesignComplexEditorRefreshDetails(pApp);
}

static void __uiDesignTableEditorSelect(xui_widget pWidget, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	int iSection = 0;
	while ( iSection < UI_DESIGN_COUNT_OF(g_arrTableEditorProperties) && pWidget != pApp->arrTableEditorSections[iSection] ) ++iSection;
	if ( iSection == UI_DESIGN_COUNT_OF(g_arrTableEditorProperties) ) return;
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS + iSection ||
	     __uiDesignComplexEditorFinishEdit(pApp) != XUI_OK ) {
		(void)xuiButtonSetSelected(pWidget, pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS + iSection);
		return;
	}
	ui_design_node_t* pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iComplexEditorNodeId);
	if ( pNode == NULL ) return;
	const char* sId = g_arrTableEditorProperties[iSection];
	const ui_design_property_def_t* pDef = uiDesignRegistryFindProperty(uiDesignRegistryFind(pNode->iType), sId);
	if ( pDef == NULL ) return;
	__uiDesignComplexEditorLoadProperty(pApp, pNode, sId, uiDesignNodeGetProperty(pNode, sId, pDef->sDefaultValue));
	__uiDesignComplexEditorSetStructuredVisible(pApp);
	__uiDesignComplexEditorRefreshMembers(pApp);
	__uiDesignComplexEditorRefreshDetails(pApp);
	(void)xuiLayout(pApp->pContext);
	__uiDesignComplexEditorRefreshPreview(pApp);
}

static void __uiDesignComplexEditorSetStructuredVisible(ui_design_app_t* pApp)
{
	int bStructured;

	if ( pApp == NULL ) return;
	bStructured = pApp->bComplexEditorStructured;
	if ( pApp->pComplexEditorText != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorText, !bStructured);
	if ( pApp->pComplexEditorGrid != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorGrid, bStructured && !pApp->bComplexEditorCollection);
	if ( pApp->pComplexEditorMembers != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorMembers, pApp->bComplexEditorCollection);
	int bTiered = pApp->iMemberEditor >= UI_DESIGN_MEMBER_EDITOR_COLUMNS;
	int bChecks = pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST || pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK;
	if ( pApp->pComplexEditorDetails != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorDetails, pApp->bComplexEditorCollection && !bChecks);
	if ( pApp->pComplexEditorMembersTitle != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorMembersTitle, pApp->bComplexEditorCollection);
	if ( pApp->pComplexEditorDetailsTitle != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorDetailsTitle, pApp->bComplexEditorCollection);
	if ( pApp->pComplexEditorAdd != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorAdd, bStructured);
	if ( pApp->pComplexEditorDelete != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorDelete, bStructured);
	int bReorder = bStructured && pApp->iMemberEditor != UI_DESIGN_MEMBER_EDITOR_DOCK && pApp->iMemberEditor != UI_DESIGN_MEMBER_EDITOR_MERGES;
	if ( pApp->pComplexEditorUp != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorUp, bReorder);
	if ( pApp->pComplexEditorDown != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorDown, bReorder);
	if ( pApp->pMemberText == NULL ) return;
	(void)xuiWidgetSetVisible(pApp->pMemberText, __uiDesignMemberTextVisible(pApp));
	for ( int i = 0; i < 2; ++i ) (void)xuiWidgetSetVisible(pApp->arrMemberChecks[i], bChecks);
	(void)xuiWidgetSetVisible(pApp->pMemberAdvanced, pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS);
	(void)xuiWidgetSetVisible(pApp->pDockMoveDestination, pApp->bDockChoosingDestination);
	(void)xuiWidgetSetVisible(pApp->pTableMergeGuide, 0);
	(void)xuiWidgetSetHitTestVisible(pApp->pComplexEditorPreview, pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_MERGES);
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_MERGES ) (void)xuiWidgetSetVisible(pApp->pComplexEditorAdd, 0);
	for ( int i = 0; i < UI_DESIGN_COUNT_OF(g_arrTableEditorProperties); ++i ) {
		(void)xuiWidgetSetVisible(pApp->arrTableEditorSections[i], bTiered);
		(void)xuiButtonSetSelected(pApp->arrTableEditorSections[i], pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS + i);
	}
	(void)xuiLabelSetText(pApp->pComplexEditorPreviewTitle, bTiered ? "Table preview" : pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK ? "Dock layout" :
		pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST ? "List preview" : "Preview");
}

static const char* __uiDesignComplexDefaultBoolText(const char* sTitle)
{
	if ( __uiDesignComplexContainsNoCase(sTitle, "disabled") ||
	     __uiDesignComplexContainsNoCase(sTitle, "checked") ||
	     __uiDesignComplexContainsNoCase(sTitle, "selected") ||
	     __uiDesignComplexContainsNoCase(sTitle, "dirty") ||
	     __uiDesignComplexContainsNoCase(sTitle, "danger") ||
	     __uiDesignComplexContainsNoCase(sTitle, "floating") ||
	     __uiDesignComplexContainsNoCase(sTitle, "hidden") ||
	     __uiDesignComplexContainsNoCase(sTitle, "leaf") ) {
		return "false";
	}
	return "true";
}

static void __uiDesignComplexEditorDefaultCell(ui_design_app_t* pApp, int iRow, int iColumn, char* sDst, int iCapacity)
{
	const xui_combobox_item_t* pItems;
	ui_design_node_t* pNode;
	const char* sTitle;
	const char* sId;
	int iType;
	int iValue;

	if ( (sDst == NULL) || (iCapacity <= 0) ) return;
	sDst[0] = '\0';
	if ( (pApp == NULL) || (iColumn < 0) || (iColumn >= pApp->iComplexEditorColumnCount) ) return;
	sTitle = pApp->arrComplexEditorColumnTitle[iColumn];
	sId = pApp->sComplexEditorPropertyId;
	pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iComplexEditorNodeId);
	if ( __uiDesignComplexEquals(sId, "layout.tableRowsConfig") || __uiDesignComplexEquals(sId, "layout.tableColumnsConfig") ) {
		switch ( iColumn ) {
		case 0:
			snprintf(sDst, (size_t)iCapacity, "%d", iRow);
			break;
		case 1:
			snprintf(sDst, (size_t)iCapacity, "Fixed");
			break;
		case 2:
			snprintf(sDst, (size_t)iCapacity, "%d", __uiDesignComplexEquals(sId, "layout.tableRowsConfig") ? 36 : 120);
			break;
		case 3:
			snprintf(sDst, (size_t)iCapacity, "0");
			break;
		case 5:
			snprintf(sDst, (size_t)iCapacity, "1");
			break;
		default:
			break;
		}
		sDst[iCapacity - 1] = '\0';
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.nodes") && iColumn == 0 ) {
		snprintf(sDst, (size_t)iCapacity, "%d", iRow + 1);
		sDst[iCapacity - 1] = '\0';
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.nodes") && iColumn == 3 && pApp->iComplexEditorColumnCount >= 8 ) {
		snprintf(sDst, (size_t)iCapacity, "Node %d", iRow + 1);
		sDst[iCapacity - 1] = '\0';
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.items") && iColumn == 0 ) {
		snprintf(sDst, (size_t)iCapacity, "Item %d", iRow + 1);
		sDst[iCapacity - 1] = '\0';
		return;
	}
	if ( __uiDesignComplexEquals(sId, "data.rows") && !__uiDesignComplexIsTableRowEditor(pNode, sId) ) {
		snprintf(sDst, (size_t)iCapacity, "Cell %d.%d", iRow + 1, iColumn + 1);
		sDst[iCapacity - 1] = '\0';
		return;
	}
	pItems = pApp->arrComplexEditorColumnEnumItems[iColumn];
	if ( pItems != NULL && pApp->arrComplexEditorColumnEnumCount[iColumn] > 0 && pItems[0].sText != NULL ) {
		snprintf(sDst, (size_t)iCapacity, "%s", pItems[0].sText);
		sDst[iCapacity - 1] = '\0';
		return;
	}
	iType = pApp->arrComplexEditorColumnType[iColumn];
	if ( iType == XUI_TABLE_CELL_TYPE_BOOL ) {
		snprintf(sDst, (size_t)iCapacity, "%s", __uiDesignComplexDefaultBoolText(sTitle));
	} else if ( iType == XUI_TABLE_CELL_TYPE_INT ) {
		iValue = 0;
		if ( __uiDesignComplexContainsNoCase(sTitle, "id") ||
		     __uiDesignComplexContainsNoCase(sTitle, "index") ||
		     __uiDesignComplexContainsNoCase(sTitle, "row") ||
		     __uiDesignComplexContainsNoCase(sTitle, "column") ||
		     __uiDesignComplexContainsNoCase(sTitle, "layer") ||
		     __uiDesignComplexContainsNoCase(sTitle, "slot") ) {
			iValue = iRow;
		}
		if ( __uiDesignComplexTextEqualsNoCase(sTitle, "id") ) iValue = iRow + 1;
		snprintf(sDst, (size_t)iCapacity, "%d", iValue);
	} else if ( iType == XUI_TABLE_CELL_TYPE_FLOAT ) {
		if ( __uiDesignComplexTextEqualsNoCase(sTitle, "w") || __uiDesignComplexContainsNoCase(sTitle, "width") ) {
			snprintf(sDst, (size_t)iCapacity, "120");
		} else if ( __uiDesignComplexTextEqualsNoCase(sTitle, "h") || __uiDesignComplexContainsNoCase(sTitle, "height") ) {
			snprintf(sDst, (size_t)iCapacity, "32");
		} else if ( __uiDesignComplexContainsNoCase(sTitle, "ratio") || __uiDesignComplexContainsNoCase(sTitle, "progress") ) {
			snprintf(sDst, (size_t)iCapacity, "0.5");
		} else if ( __uiDesignComplexContainsNoCase(sTitle, "duration") ) {
			snprintf(sDst, (size_t)iCapacity, "3");
		} else if ( pApp->arrComplexEditorColumnRequired[iColumn] ) {
			snprintf(sDst, (size_t)iCapacity, "0");
		} else {
			snprintf(sDst, (size_t)iCapacity, "0");
		}
	} else if ( iType == XUI_TABLE_CELL_TYPE_COLOR ) {
		snprintf(sDst, (size_t)iCapacity, "#FFFFFFFF");
	} else if ( iColumn == 0 || __uiDesignComplexContainsNoCase(sTitle, "title") || __uiDesignComplexContainsNoCase(sTitle, "name") || __uiDesignComplexContainsNoCase(sTitle, "text") ) {
		snprintf(sDst, (size_t)iCapacity, "Item %d", iRow + 1);
	}
	sDst[iCapacity - 1] = '\0';
}

static void __uiDesignComplexEditorAddRow(xui_widget pWidget, void* pUser)
{
	ui_design_app_t* pApp;
	xui_widget pTable;
	int iRow;
	int i;

	(void)pWidget;
	pApp = (ui_design_app_t*)pUser;
	if ( (pApp == NULL) || !pApp->bComplexEditorStructured || pApp->iComplexEditorRowCount >= UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS ) return;
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST && pApp->iComplexEditorRowCount >= 64 ) {
		(void)xuiLabelSetText(pApp->pComplexEditorMessage, "The list supports up to 64 items.");
		return;
	}
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_ROWS && pApp->iComplexEditorRowCount >= UI_DESIGN_RUNTIME_TABLE_ROWS ) {
		(void)xuiLabelSetText(pApp->pComplexEditorMessage, "The preview supports up to 64 sample rows.");
		return;
	}
	if ( __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.columns") && pApp->iComplexEditorRowCount >= UI_DESIGN_RUNTIME_TABLE_COLUMNS ) {
		(void)xuiLabelSetText(pApp->pComplexEditorMessage, "The table supports at most 16 fields.");
		return;
	}
	if ( __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.panes") && pApp->iComplexEditorRowCount >= XUI_SPLIT_LAYOUT_MAX_PANES ) return;
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK && pApp->iComplexEditorRowCount >= XUI_DOCK_PANEL_WINDOW_CAPACITY ) return;
	if ( __uiDesignComplexEditorFinishEdit(pApp) != XUI_OK ) return;
	iRow = pApp->iComplexEditorRowCount++;
	pApp->arrComplexEditorRows[iRow].fHeight = 24.0f;
	for ( i = 0; i < pApp->iComplexEditorColumnCount; ++i ) {
		__uiDesignComplexEditorDefaultCell(pApp, iRow, i, pApp->arrComplexEditorCellText[iRow][i], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY);
	}
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK ) {
		char (*pRow)[UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY] = pApp->arrComplexEditorCellText[iRow];
		memset(pRow, 0, sizeof(pApp->arrComplexEditorCellText[iRow]));
		snprintf(pRow[0], sizeof(pRow[0]), "Window %d", iRow + 1);
		__uiDesignComplexCopy(pRow[1], sizeof(pRow[1]), "fill");
		__uiDesignComplexCopy(pRow[3], sizeof(pRow[3]), "true");
		__uiDesignComplexCopy(pRow[4], sizeof(pRow[4]), "true");
	}
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS ) {
		char (*pRow)[UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY] = pApp->arrComplexEditorCellText[iRow];
		snprintf(pRow[0], sizeof(pRow[0]), "Column %d", iRow + 1);
		for ( i = 9; i < pApp->iComplexEditorColumnCount; ++i ) pRow[i][0] = '\0';
	}
	if ( __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.panes") ) {
		int iPaneId = 1;
		for ( i = 0; i < iRow; ++i ) {
			if ( atoi(pApp->arrComplexEditorCellText[i][6]) == iPaneId ) {
				++iPaneId;
				i = -1;
			}
		}
		snprintf(pApp->arrComplexEditorCellText[iRow][0], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, "Pane %d", iRow + 1);
		snprintf(pApp->arrComplexEditorCellText[iRow][6], UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY, "%d", iPaneId);
	}
	pApp->iComplexEditorSelected = iRow;
	pApp->bComplexEditorModified = 1;
	if ( __uiDesignComplexEditorApply(pApp) != XUI_OK ) { --pApp->iComplexEditorRowCount; pApp->iComplexEditorSelected = iRow - 1; }
	__uiDesignComplexEditorRefreshGrid(pApp);
	__uiDesignComplexEditorRefreshMembers(pApp);
	__uiDesignComplexEditorRefreshDetails(pApp);
	pTable = xuiTableGridGetTableView(pApp->pComplexEditorGrid);
	if ( pTable != NULL ) {
		(void)xuiTableViewSetSelectedRow(pTable, iRow);
		(void)xuiTableViewEnsureCellVisible(pTable, iRow, 0);
	}
}

static int __uiDesignDockChildWindow(const ui_design_node_t* pChild, int iCount)
{
	int iWindow = uiDesignNodeGetPropertyInt(pChild, "layout.dockWindow", 0);
	if ( iWindow < 0 ) return 0;
	return iWindow < iCount ? iWindow : iCount - 1;
}

static void __uiDesignDockMoveSelect(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	(void)iValue;
	ui_design_app_t* pApp = pUser;
	if ( pApp->bSyncingComplexEditor || !pApp->bDockChoosingDestination || iIndex < 0 ) return;
	(void)xuiWidgetSetEnabled(pApp->pComplexEditorDelete, 1);
	(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Click Move & Remove to confirm.");
	(void)pWidget;
}

static int __uiDesignDockPrepareDelete(ui_design_app_t* pApp, int iRow)
{
	ui_design_model_t* pModel = &pApp->pSession->tModel;
	int iCount = pApp->iComplexEditorRowCount;
	int bOccupied = 0;
	for ( int i = 0; i < pModel->iNodeCount; ++i ) {
		const ui_design_node_t* pChild = &pModel->arrNodes[i];
		if ( pChild->iParentId == pApp->iComplexEditorNodeId && __uiDesignDockChildWindow(pChild, iCount) == iRow ) bOccupied = 1;
	}
	int iMoveTo = -1;
	if ( bOccupied ) {
		if ( iCount <= 1 ) {
			(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Add another window to receive these controls.");
			return 0;
		}
		if ( !pApp->bDockChoosingDestination ) {
			const char* arrTargets[XUI_DOCK_PANEL_WINDOW_CAPACITY];
			for ( int i = 0; i < iCount - 1; ++i ) arrTargets[i] = pApp->arrComplexEditorMembers[i + (i >= iRow)];
			pApp->bSyncingComplexEditor = 1;
			(void)xuiComboBoxSetItems(pApp->pDockMoveDestination, arrTargets, iCount - 1);
			(void)xuiComboBoxSetSelected(pApp->pDockMoveDestination, -1);
			pApp->bSyncingComplexEditor = 0;
			pApp->bDockChoosingDestination = 1;
			__uiDesignComplexEditorSetStructuredVisible(pApp);
			(void)xuiButtonSetText(pApp->pComplexEditorDelete, "Move & Remove");
			(void)xuiWidgetSetEnabled(pApp->pComplexEditorDelete, 0);
			(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Choose a destination for this window's controls.");
			(void)xuiSetFocusWidget(pApp->pContext, pApp->pDockMoveDestination);
			return 0;
		}
		iMoveTo = xuiComboBoxGetSelected(pApp->pDockMoveDestination);
		if ( iMoveTo < 0 || iMoveTo >= iCount - 1 ) return 0;
	}
	for ( int i = 0; i < pModel->iNodeCount; ++i ) {
		ui_design_node_t* pChild = &pModel->arrNodes[i];
		if ( pChild->iParentId != pApp->iComplexEditorNodeId ) continue;
		int iWindow = __uiDesignDockChildWindow(pChild, iCount);
		int iNext = iWindow == iRow ? iMoveTo : iWindow - (iWindow > iRow);
		if ( iNext != uiDesignNodeGetPropertyInt(pChild, "layout.dockWindow", 0) ) {
			char sSlot[24];
			snprintf(sSlot, sizeof(sSlot), "%d", iNext);
			if ( uiDesignModelSetProperty(pModel, pChild->iId, "layout.dockWindow", sSlot) != XUI_OK ) {
				pApp->bComplexEditorChanged = 1;
				uiDesignInspectorCloseComplexEditor(pApp);
				return 0;
			}
			pApp->bComplexEditorChanged = 1;
		}
	}
	pApp->bDockChoosingDestination = 0;
	pApp->iDockRemovedWindow = iRow;
	if ( xuiGetFocusWidget(pApp->pContext) == pApp->pDockMoveDestination )
		(void)xuiSetFocusWidget(pApp->pContext, pApp->pMemberText);
	__uiDesignComplexEditorSetStructuredVisible(pApp);
	return 1;
}

static int __uiDesignTableMapIndex(int iValue, int iSource, int iTarget)
{
	if ( iValue < 0 ) return iValue;
	if ( iTarget < 0 ) return iValue == iSource ? -1 : iValue - (iValue > iSource);
	return iValue == iSource ? iTarget : iValue == iTarget ? iSource : iValue;
}

static int __uiDesignTableRemapSampleRows(const ui_design_node_t* pNode, int iSource, int iTarget, char* sOut)
{
	const char* sCursor = uiDesignNodeGetProperty(pNode, "data.rows", "Button,118,32\nInput,180,30\nTable,320,180");
	int bEncoded = uiDesignRegistryBeginCollection(&sCursor);
	size_t iLength = 0;
	while ( *sCursor ) {
		char sLine[UI_DESIGN_PROPERTY_VALUE_CAPACITY];
		char* arrFields[UI_DESIGN_RUNTIME_TABLE_COLUMNS];
		const char* arrOrdered[UI_DESIGN_RUNTIME_TABLE_COLUMNS];
		int iCount;
		if ( bEncoded ) iCount = uiDesignRegistryReadCollectionRow(&sCursor, sLine, arrFields, UI_DESIGN_COUNT_OF(arrFields));
		else {
			if ( !__uiDesignComplexNextLine(&sCursor, sLine, sizeof(sLine)) ) break;
			if ( !sLine[0] ) continue;
			iCount = __uiDesignComplexSplit(sLine, strchr(sLine, ',') ? ',' : '|', arrFields, UI_DESIGN_COUNT_OF(arrFields), 1);
		}
		int iLast = 0;
		for ( int i = 0; i < UI_DESIGN_COUNT_OF(arrOrdered); ++i ) arrOrdered[i] = "";
		for ( int i = 0; i < iCount; ++i ) {
			int iMapped = __uiDesignTableMapIndex(i, iSource, iTarget);
			if ( iMapped < 0 ) continue;
			arrOrdered[iMapped] = arrFields[i];
			if ( arrFields[i][0] && iMapped > iLast ) iLast = iMapped;
		}
		int iRet = uiDesignRegistryWriteCollectionRow(sOut, UI_DESIGN_PROPERTY_VALUE_CAPACITY, &iLength, arrOrdered,
			(iLast == 0 && !arrOrdered[0][0]) ? 2 : iLast + 1);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __uiDesignTableRemapReferences(const char* sCursor, int iField, int iSpan, int iSource, int iTarget, char* sOut)
{
	int iLength = 0;
	char sLine[UI_DESIGN_PROPERTY_VALUE_CAPACITY];
	while ( __uiDesignComplexNextLine(&sCursor, sLine, sizeof(sLine)) ) {
		char* arrFields[UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS];
		char sIndex[24], sSpan[24];
		int iCount = __uiDesignComplexSplit(sLine, '|', arrFields, UI_DESIGN_COUNT_OF(arrFields), 0);
		int iIndex;
		if ( iCount > iField && __uiDesignComplexParseIntStrict(arrFields[iField], &iIndex) && iIndex >= 0 ) {
			int iSize = iCount > iSpan && iSpan >= 0 ? atoi(arrFields[iSpan]) : 1;
			if ( iSize > 1 ) {
				int bFrom = iSource >= iIndex && iSource - iIndex < iSize;
				int bTo = iTarget >= iIndex && iTarget - iIndex < iSize;
				if ( iTarget >= 0 && bFrom != bTo ) return XUI_ERROR_INVALID_STATE;
				if ( iTarget < 0 && bFrom ) {
					snprintf(sSpan, sizeof(sSpan), "%d", iSize - 1);
					arrFields[iSpan] = sSpan;
				}
				if ( iTarget < 0 ) iIndex -= iIndex > iSource;
			} else iIndex = __uiDesignTableMapIndex(iIndex, iSource, iTarget);
			if ( iIndex < 0 ) continue;
			snprintf(sIndex, sizeof(sIndex), "%d", iIndex);
			arrFields[iField] = sIndex;
		}
		if ( iCount == 0 || !*arrFields[0] ) continue;
		if ( iLength && !__uiDesignComplexAppend(sOut, UI_DESIGN_PROPERTY_VALUE_CAPACITY, &iLength, "\n") ) return XUI_ERROR_BUFFER_TOO_SMALL;
		for ( int i = 0; i < iCount; ++i ) {
			if ( (i && !__uiDesignComplexAppend(sOut, UI_DESIGN_PROPERTY_VALUE_CAPACITY, &iLength, "|")) ||
			     !__uiDesignComplexAppend(sOut, UI_DESIGN_PROPERTY_VALUE_CAPACITY, &iLength, arrFields[i]) ) return XUI_ERROR_BUFFER_TOO_SMALL;
		}
	}
	return XUI_OK;
}

static int __uiDesignTablePrepareMove(ui_design_app_t* pApp, int iSource, int iTarget)
{
	static const char* const arrProperties[] = {"data.rows", "data.rowStyles", "data.cellStyles", "data.merges", "data.editorConfigs"};
	char arrNew[UI_DESIGN_COUNT_OF(arrProperties)][UI_DESIGN_PROPERTY_VALUE_CAPACITY] = {{0}};
	int arrChanged[UI_DESIGN_COUNT_OF(arrProperties)] = {0};
	int bColumns = pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS;
	if ( !bColumns && pApp->iMemberEditor != UI_DESIGN_MEMBER_EDITOR_ROWS ) return 1;
	ui_design_model_t* pModel = &pApp->pSession->tModel;
	ui_design_node_t* pNode = uiDesignModelGetNode(pModel, pApp->iComplexEditorNodeId);
	if ( !pNode ) return 0;
	for ( int i = 0; i < UI_DESIGN_COUNT_OF(arrProperties); ++i ) {
		if ( (bColumns && i == 1) || (!bColumns && i == 0) ) continue;
		const char* sOld = uiDesignNodeGetProperty(pNode, arrProperties[i], "");
		int iRet;
		if ( i == 0 ) iRet = __uiDesignTableRemapSampleRows(pNode, iSource, iTarget, arrNew[i]);
		else {
			int iSpan = i == 2 ? 4 + bColumns : i == 3 ? 2 + bColumns : -1;
			iRet = __uiDesignTableRemapReferences(sOld, bColumns, iSpan, iSource, iTarget, arrNew[i]);
		}
		if ( iRet != XUI_OK ) {
			(void)xuiLabelSetText(pApp->pComplexEditorMessage, iRet == XUI_ERROR_INVALID_STATE ?
				"Remove the merged region before moving a row or column across it." : "The updated table exceeds the document property limit.");
			return 0;
		}
		arrChanged[i] = strcmp(sOld, arrNew[i]) != 0;
	}
	for ( int i = 0; i < UI_DESIGN_COUNT_OF(arrProperties); ++i ) {
		if ( !arrChanged[i] ) continue;
		if ( uiDesignModelSetProperty(pModel, pNode->iId, arrProperties[i], arrNew[i]) != XUI_OK ) {
			uiDesignInspectorCloseComplexEditor(pApp);
			return 0;
		}
		pApp->bComplexEditorChanged = 1;
	}
	return 1;
}

static void __uiDesignComplexEditorDeleteRow(xui_widget pWidget, void* pUser)
{
	ui_design_app_t* pApp;
	xui_widget pTable;
	int iRow;
	int i;

	(void)pWidget;
	pApp = (ui_design_app_t*)pUser;
	if ( (pApp == NULL) || !pApp->bComplexEditorStructured ) return;
	if ( __uiDesignComplexEditorFinishEdit(pApp) != XUI_OK ) return;
	iRow = __uiDesignComplexEditorSelectedRow(pApp);
	if ( iRow < 0 ) iRow = pApp->iComplexEditorRowCount - 1;
	if ( iRow < 0 ) return;
	if ( !__uiDesignTablePrepareMove(pApp, iRow, -1) ) return;
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK && !__uiDesignDockPrepareDelete(pApp, iRow) ) return;
	if ( __uiDesignComplexEquals(pApp->sComplexEditorPropertyId, "data.panes") ) {
		const ui_design_model_t* pModel = &pApp->pSession->tModel;
		const ui_design_node_t* pSplit = uiDesignModelGetNodeConst(pModel, pApp->iComplexEditorNodeId);
		ui_design_split_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
		int iPaneId = atoi(pApp->arrComplexEditorCellText[iRow][6]);
		if ( pSplit == NULL || pApp->iComplexEditorRowCount <= 1 ) return;
		(void)uiDesignSplitReadPanes(pSplit, arrPanes);
		for ( i = 0; i < pModel->iNodeCount; ++i ) {
			const ui_design_node_t* pChild = &pModel->arrNodes[i];
			if ( pChild->iParentId == pSplit->iId && arrPanes[uiDesignSplitChildPane(pSplit, pChild)].iId == iPaneId ) {
				(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Move this pane's controls before deleting the pane.");
				return;
			}
		}
	}
	for ( i = iRow; i < pApp->iComplexEditorRowCount - 1; ++i ) {
		pApp->arrComplexEditorRows[i] = pApp->arrComplexEditorRows[i + 1];
		memcpy(pApp->arrComplexEditorCellText[i], pApp->arrComplexEditorCellText[i + 1], sizeof(pApp->arrComplexEditorCellText[i]));
	}
	if ( pApp->iComplexEditorRowCount > 0 ) --pApp->iComplexEditorRowCount;
	pApp->iComplexEditorSelected = iRow < pApp->iComplexEditorRowCount ? iRow : pApp->iComplexEditorRowCount - 1;
	pApp->bComplexEditorModified = 1;
	if ( __uiDesignComplexEditorApply(pApp) != XUI_OK && pApp->iMemberEditor != UI_DESIGN_MEMBER_EDITOR_NONE ) {
		__uiDesignComplexEditorCancel(NULL, pApp);
		uiDesignAppSetStatus(pApp, "The collection change could not be saved");
		return;
	}
	__uiDesignComplexEditorRefreshGrid(pApp);
	__uiDesignComplexEditorRefreshMembers(pApp);
	__uiDesignComplexEditorRefreshDetails(pApp);
	pTable = xuiTableGridGetTableView(pApp->pComplexEditorGrid);
	if ( pTable != NULL ) {
		if ( iRow >= pApp->iComplexEditorRowCount ) iRow = pApp->iComplexEditorRowCount - 1;
		(void)xuiTableViewSetSelectedRow(pTable, iRow);
	}
}

static void __uiDesignComplexEditorMoveRow(ui_design_app_t* pApp, int iDelta)
{
	char arrCells[UI_DESIGN_COMPLEX_EDITOR_MAX_COLUMNS][UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY];
	xui_table_view_row_t tRow;
	xui_widget pTable;
	int iRow;
	int iTarget;

	if ( (pApp == NULL) || !pApp->bComplexEditorStructured ) return;
	if ( __uiDesignComplexEditorFinishEdit(pApp) != XUI_OK ) return;
	iRow = __uiDesignComplexEditorSelectedRow(pApp);
	iTarget = iRow + iDelta;
	if ( iRow < 0 || iTarget < 0 || iTarget >= pApp->iComplexEditorRowCount ) return;
	if ( !__uiDesignTablePrepareMove(pApp, iRow, iTarget) ) return;
	tRow = pApp->arrComplexEditorRows[iRow];
	memcpy(arrCells, pApp->arrComplexEditorCellText[iRow], sizeof(arrCells));
	pApp->arrComplexEditorRows[iRow] = pApp->arrComplexEditorRows[iTarget];
	memcpy(pApp->arrComplexEditorCellText[iRow], pApp->arrComplexEditorCellText[iTarget], sizeof(arrCells));
	pApp->arrComplexEditorRows[iTarget] = tRow;
	memcpy(pApp->arrComplexEditorCellText[iTarget], arrCells, sizeof(arrCells));
	pApp->iComplexEditorSelected = iTarget;
	pApp->bComplexEditorModified = 1;
	(void)__uiDesignComplexEditorApply(pApp);
	__uiDesignComplexEditorRefreshGrid(pApp);
	__uiDesignComplexEditorRefreshMembers(pApp);
	__uiDesignComplexEditorRefreshDetails(pApp);
	pTable = xuiTableGridGetTableView(pApp->pComplexEditorGrid);
	if ( pTable != NULL ) {
		(void)xuiTableViewSetSelectedRow(pTable, iTarget);
		(void)xuiTableViewEnsureCellVisible(pTable, iTarget, 0);
	}
}

static void __uiDesignComplexEditorMoveUp(xui_widget pWidget, void* pUser)
{
	(void)pWidget;
	__uiDesignComplexEditorMoveRow((ui_design_app_t*)pUser, -1);
}

static void __uiDesignComplexEditorMoveDown(xui_widget pWidget, void* pUser)
{
	(void)pWidget;
	__uiDesignComplexEditorMoveRow((ui_design_app_t*)pUser, 1);
}

static void __uiDesignComplexEditorClose(ui_design_app_t* pApp)
{
	if ( pApp == NULL ) return;
	if ( xuiGetPointerCapture(pApp->pContext) == pApp->pComplexEditorPreview )
		(void)xuiReleasePointerCapture(pApp->pContext, pApp->pComplexEditorPreview);
	__uiDesignComplexEditorDestroyPreview(pApp);
	if ( pApp->pComplexEditorWindow != NULL ) {
		(void)xuiWindowSetOpen(pApp->pComplexEditorWindow, 0);
	}
	pApp->iComplexEditorNodeId = 0;
	pApp->sComplexEditorPropertyId[0] = '\0';
	pApp->bComplexEditorStructured = 0;
	pApp->bComplexEditorCollection = 0;
	pApp->iMemberEditor = UI_DESIGN_MEMBER_EDITOR_NONE;
	pApp->bDockChoosingDestination = 0;
	pApp->iDockRemovedWindow = -1;
	pApp->bComplexEditorRefreshDetails = 0;
	if ( pApp->pComplexEditorBlocker != NULL ) (void)xuiWidgetSetVisible(pApp->pComplexEditorBlocker, 0);
	(void)xuiSetFocusWidget(pApp->pContext, pApp->pPropertyGrid);
	uiDesignAppUpdateCommandUI(pApp);
}

static void __uiDesignComplexEditorWindowClose(xui_widget pWidget, void* pUser)
{
	(void)pWidget;
	__uiDesignComplexEditorCancel(pWidget, pUser);
}

static int __uiDesignComplexEditorKey(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	if ( pEvent->iPhase != XUI_EVENT_PHASE_CAPTURE && pEvent->iKey == XUI_KEY_ESCAPE ) {
		__uiDesignComplexEditorCancel(pWidget, pUser);
		return XUI_EVENT_DISPATCH_STOP;
	}
	return XUI_OK;
}

static void __uiDesignComplexEditorCancel(xui_widget pWidget, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	int bModified;
	(void)pWidget;
	if ( pApp == NULL || pApp->iComplexEditorNodeId <= 0 ) return;
	bModified = pApp->bComplexEditorModified || pApp->bComplexEditorChanged;
	(void)xuiPropertyGridEndEdit(pApp->pComplexEditorDetails, 0);
	(void)xuiTableGridEndEdit(pApp->pComplexEditorGrid, 0);
	__uiDesignComplexEditorClose(pApp);
	if ( bModified ) (void)uiDesignAppRollbackHistoryTransaction(pApp);
	else uiDesignAppCancelHistoryTransaction(pApp);
}

static void __uiDesignComplexEditorOk(xui_widget pWidget, void* pUser)
{
	ui_design_app_t* pApp;

	(void)pWidget;
	pApp = (ui_design_app_t*)pUser;
	if ( (pApp == NULL) || (pApp->iComplexEditorNodeId <= 0) || (pApp->sComplexEditorPropertyId[0] == '\0') ) return;
	if ( __uiDesignComplexEditorFinishEdit(pApp) != XUI_OK ) return;
	if ( uiDesignAppCommitHistoryTransaction(pApp) != XUI_OK ) return;
	__uiDesignComplexEditorClose(pApp);
}

static int __uiDesignTableMergePointer(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	int iRow = -1, iColumn = -1;
	xui_rect_t tHit = {0};
	if ( pEvent->iPhase != XUI_EVENT_PHASE_TARGET || pApp->iMemberEditor != UI_DESIGN_MEMBER_EDITOR_MERGES ||
	     !pApp->pComplexPreviewNode ) return XUI_OK;
	int bCaptured = xuiGetPointerCapture(pApp->pContext) == pWidget;
	xui_widget pTable = uiDesignRegistryTableView(pApp->pComplexPreviewNode);
	if ( pEvent->iType == XUI_EVENT_POINTER_WHEEL && !bCaptured ) {
		float fX, fY;
		if ( xuiTableViewGetOffset(pTable, &fX, &fY) == XUI_OK ) {
			if ( pEvent->iModifiers & XUI_MOD_SHIFT ) fX -= pEvent->fWheelY * 36;
			else fY -= pEvent->fWheelY * 36;
			(void)xuiTableViewSetOffset(pTable, fX - pEvent->fWheelX * 36, fY);
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( !(pEvent->iType == XUI_EVENT_POINTER_DOWN && pEvent->iButton == XUI_POINTER_BUTTON_LEFT) &&
	     !(bCaptured && (pEvent->iType == XUI_EVENT_POINTER_MOVE || pEvent->iType == XUI_EVENT_POINTER_UP)) ) return XUI_OK;
	xui_rect_t tTable = xuiWidgetGetWorldRect(pTable);
	for ( int i = 0; i < xuiTableViewGetRowCount(pTable) && iRow < 0; ++i ) {
		for ( int j = 0; j < xuiTableViewGetColumnCount(pTable); ++j ) {
			xui_rect_t tCell;
			if ( xuiTableViewGetCellRect(pTable, i, j, &tCell) == XUI_OK &&
			     pEvent->fX - tTable.fX >= tCell.fX && pEvent->fY - tTable.fY >= tCell.fY &&
			     pEvent->fX - tTable.fX < tCell.fX + tCell.fW && pEvent->fY - tTable.fY < tCell.fY + tCell.fH ) {
				iRow = i;
				iColumn = j;
				tHit = tCell;
				break;
			}
		}
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_DOWN ) {
		if ( iRow < 0 || __uiDesignComplexEditorFinishEdit(pApp) != XUI_OK ) return XUI_EVENT_DISPATCH_STOP;
		if ( xuiSetPointerCapture(pApp->pContext, pWidget) != XUI_OK ) return XUI_EVENT_DISPATCH_STOP;
		pApp->iTableMergeStartRow = iRow;
		pApp->iTableMergeStartColumn = iColumn;
	}
	if ( iRow >= 0 && pEvent->iType != XUI_EVENT_POINTER_UP ) {
		xui_rect_t tStart;
		if ( xuiTableViewGetCellRect(pTable, pApp->iTableMergeStartRow, pApp->iTableMergeStartColumn, &tStart) == XUI_OK ) {
			xui_rect_t tHost = xuiWidgetGetWorldRect(pWidget);
			float fLeft = fminf(tStart.fX, tHit.fX), fTop = fminf(tStart.fY, tHit.fY);
			(void)xuiWidgetSetRect(pApp->pTableMergeGuide, (xui_rect_t){tTable.fX - tHost.fX + fLeft, tTable.fY - tHost.fY + fTop,
				fmaxf(tStart.fX + tStart.fW, tHit.fX + tHit.fW) - fLeft, fmaxf(tStart.fY + tStart.fH, tHit.fY + tHit.fH) - fTop});
			(void)xuiWidgetSetVisible(pApp->pTableMergeGuide, 1);
		}
	}
	if ( pEvent->iType != XUI_EVENT_POINTER_UP ) return XUI_EVENT_DISPATCH_STOP;
	(void)xuiReleasePointerCapture(pApp->pContext, pWidget);
	(void)xuiWidgetSetVisible(pApp->pTableMergeGuide, 0);
	if ( iRow < 0 || pApp->iComplexEditorRowCount >= UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS ) return XUI_EVENT_DISPATCH_STOP;
	int iFirstRow = iRow < pApp->iTableMergeStartRow ? iRow : pApp->iTableMergeStartRow;
	int iFirstColumn = iColumn < pApp->iTableMergeStartColumn ? iColumn : pApp->iTableMergeStartColumn;
	int iRows = abs(iRow - pApp->iTableMergeStartRow) + 1;
	int iColumns = abs(iColumn - pApp->iTableMergeStartColumn) + 1;
	for ( int i = 0; i < pApp->iComplexEditorRowCount; ++i ) {
		char (*pRow)[UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY] = pApp->arrComplexEditorCellText[i];
		int r = atoi(pRow[0]), c = atoi(pRow[1]);
		if ( iFirstRow < r + atoi(pRow[2]) && r < iFirstRow + iRows &&
		     iFirstColumn < c + atoi(pRow[3]) && c < iFirstColumn + iColumns ) {
			__uiDesignComplexMemberSelect(pApp->pComplexEditorMembers, i, pApp);
			(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Remove the existing region before merging overlapping cells.");
			return XUI_EVENT_DISPATCH_STOP;
		}
	}
	if ( iRows == 1 && iColumns == 1 ) return XUI_EVENT_DISPATCH_STOP;
	int iNew = pApp->iComplexEditorRowCount++;
	char (*pNew)[UI_DESIGN_COMPLEX_EDITOR_CELL_CAPACITY] = pApp->arrComplexEditorCellText[iNew];
	int arrValues[] = {iFirstRow, iFirstColumn, iRows, iColumns};
	for ( int i = 0; i < UI_DESIGN_COUNT_OF(arrValues); ++i ) snprintf(pNew[i], sizeof(pNew[i]), "%d", arrValues[i]);
	__uiDesignComplexCopy(pNew[4], sizeof(pNew[4]), "true");
	pApp->iComplexEditorSelected = iNew;
	pApp->bComplexEditorModified = 1;
	if ( __uiDesignComplexEditorApply(pApp) != XUI_OK ) pApp->iComplexEditorSelected = --pApp->iComplexEditorRowCount - 1;
	__uiDesignComplexEditorRefreshMembers(pApp);
	__uiDesignComplexEditorRefreshDetails(pApp);
	return XUI_EVENT_DISPATCH_STOP;
}

static int __uiDesignComplexEditorClientLayout(xui_widget pWidget, xui_rect_t tContent, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	float fW = tContent.fW - 24, fH = tContent.fH - 24;
	float fMembers = fW * 0.23f, fDetails = fW * 0.36f;
	float fPreviewX = fMembers + fDetails + 36;
	float fBodyH = fH - 88;
	int bTiered = pApp->iMemberEditor >= UI_DESIGN_MEMBER_EDITOR_COLUMNS;
	float fTop = bTiered ? 52 : 12;
	xui_widget arrButtons[] = {pApp->pComplexEditorAdd, pApp->pComplexEditorDelete, pApp->pComplexEditorUp, pApp->pComplexEditorDown};
	int i;
	#define ARRANGE(widget, x, y, w, h) (void)xuiLayoutArrangeChild(pWidget, widget, (xui_rect_t){tContent.fX + (x), tContent.fY + (y), (w), (h)})
	if ( bTiered ) {
		for ( i = 0; i < UI_DESIGN_COUNT_OF(g_arrTableEditorProperties); ++i )
			ARRANGE(pApp->arrTableEditorSections[i], 12 + i * 132, 10, 124, 34);
	}
	ARRANGE(pApp->pComplexEditorMembersTitle, 12, fTop, fMembers, 26);
	ARRANGE(pApp->pComplexEditorDetailsTitle, fMembers + 24, fTop, fDetails, 26);
	ARRANGE(pApp->pComplexEditorPreviewTitle, fPreviewX, fTop, fW - fPreviewX + 12, 26);
	for ( i = 0; i < 4; ++i ) {
		float fButtonW = (fMembers - 18) / 4;
		if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK || pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_MERGES ) {
			if ( i >= 2 ) break;
			fButtonW = i == 0 ? fMembers * 0.34f : fMembers * 0.66f - 6;
			ARRANGE(arrButtons[i], i == 0 ? 12 : 18 + fMembers * 0.34f, fTop + 32, fButtonW, 32);
		} else if ( pApp->iMemberEditor != UI_DESIGN_MEMBER_EDITOR_NONE ) {
			float fNarrow = (fMembers - 18) * 0.16f;
			float fWide = (fMembers - 18) * 0.34f;
			float fButtonX = i < 2 ? 12 + i * (fWide + 6) : 24 + fWide * 2 + (i - 2) * (fNarrow + 6);
			ARRANGE(arrButtons[i], fButtonX, fTop + 32, i < 2 ? fWide : fNarrow, 32);
		} else ARRANGE(arrButtons[i], 12 + i * (fButtonW + 6), fTop + 32, fButtonW, 32);
	}
	ARRANGE(pApp->pComplexEditorMembers, 12, fTop + 72, fMembers, fBodyH - fTop - 34);
	ARRANGE(pApp->pComplexEditorDetails, fMembers + 24, fTop + 32, fDetails, fBodyH - fTop + 6);
	ARRANGE(pApp->pComplexEditorPreview, fPreviewX, fTop + 32, fW - fPreviewX + 12, fBodyH - fTop + 6);
	if ( __uiDesignMemberTextVisible(pApp) ) {
		ARRANGE(pApp->pMemberText, fMembers + 24, fTop + 32, fDetails, 68);
		ARRANGE(pApp->arrMemberChecks[0], fMembers + 24, fTop + 108, fDetails, 30);
		ARRANGE(pApp->arrMemberChecks[1], fMembers + 24, fTop + 144, fDetails, 30);
		ARRANGE(pApp->pDockMoveDestination, fMembers + 24, fTop + 192, fDetails, 34);
	}
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS ) {
		ARRANGE(pApp->pMemberAdvanced, fMembers + 24, fTop + 106, 144, 30);
		ARRANGE(pApp->pComplexEditorDetails, fMembers + 24, fTop + 144, fDetails, fBodyH - fTop - 106);
	}
	if ( !pApp->bComplexEditorCollection ) {
		float fGridW = fW * 0.65f;
		ARRANGE(pApp->pComplexEditorGrid, 12, fTop + 72, fGridW, fBodyH - fTop - 34);
		ARRANGE(pApp->pComplexEditorText, 12, 44, fGridW, fBodyH - 6);
		ARRANGE(pApp->pComplexEditorPreviewTitle, fGridW + 24, fTop, fW - fGridW - 12, 26);
		ARRANGE(pApp->pComplexEditorPreview, fGridW + 24, fTop + 32, fW - fGridW - 12, fBodyH - fTop + 6);
	}
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_MERGES )
		ARRANGE(pApp->pComplexEditorDelete, 12, fTop + 32, fMembers, 32);
	ARRANGE(pApp->pComplexEditorMessage, 12, fH - 36, fW - 216, 38);
	ARRANGE(pApp->pComplexEditorOk, fW - 184, fH - 34, 84, 34);
	ARRANGE(pApp->pComplexEditorCancel, fW - 88, fH - 34, 100, 34);
	#undef ARRANGE
	if ( pApp->pComplexPreviewNode && pApp->pComplexPreviewNode->pWidget ) {
		xui_rect_t tPreview = xuiWidgetGetRect(pApp->pComplexEditorPreview);
		(void)xuiWidgetSetRect(pApp->pComplexPreviewNode->pWidget, (xui_rect_t){8, 8, tPreview.fW - 16, tPreview.fH - 16});
	}
	return XUI_OK;
}

static void __uiDesignComplexEditorLayout(ui_design_app_t* pApp)
{
	xui_rect_t tRoot;
	xui_rect_t tWindow;

	if ( (pApp == NULL) || (pApp->pComplexEditorWindow == NULL) ) return;
	tRoot = (pApp->pRoot != NULL) ? xuiWidgetGetRect(pApp->pRoot) : (xui_rect_t){0.0f, 0.0f, UI_DESIGN_TARGET_W, UI_DESIGN_TARGET_H};
	if ( tRoot.fW <= 0.0f ) tRoot.fW = UI_DESIGN_TARGET_W;
	if ( tRoot.fH <= 0.0f ) tRoot.fH = UI_DESIGN_TARGET_H;
	tWindow.fW = UI_DESIGN_COMPLEX_EDITOR_W;
	tWindow.fH = UI_DESIGN_COMPLEX_EDITOR_H;
	if ( tWindow.fW > tRoot.fW - 24 ) tWindow.fW = tRoot.fW - 24;
	if ( tWindow.fH > tRoot.fH - 24 ) tWindow.fH = tRoot.fH - 24;
	tWindow.fX = tRoot.fX + (tRoot.fW - tWindow.fW) * 0.5f;
	tWindow.fY = tRoot.fY + (tRoot.fH - tWindow.fH) * 0.5f;
	if ( tWindow.fX < tRoot.fX + 12.0f ) tWindow.fX = tRoot.fX + 12.0f;
	if ( tWindow.fY < tRoot.fY + 12.0f ) tWindow.fY = tRoot.fY + 12.0f;
	(void)xuiWidgetSetRect(pApp->pComplexEditorWindow, tWindow);
	__uiDesignComplexEditorSetStructuredVisible(pApp);
}

static int __uiDesignComplexEditorEnsure(ui_design_app_t* pApp)
{
	xui_window_desc_t tWindow;
	xui_text_edit_desc_t tText;
	xui_table_grid_desc_t tGrid;
	xui_button_desc_t tButton;
	xui_list_view_desc_t tList;
	xui_property_grid_desc_t tDetails;
	xui_label_desc_t tLabel;
	xui_checkbox_desc_t tCheck = {.iSize = sizeof(tCheck)};
	xui_combobox_desc_t tDestination = {.iSize = sizeof(tDestination)};
	xui_panel_desc_t tMergeGuide = {.iSize = sizeof(tMergeGuide)};
	xui_widget pClient;
	int iRet;

	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pApp->pComplexEditorWindow != NULL ) return XUI_OK;
	pApp->arrComplexEditorCellText = calloc(UI_DESIGN_COMPLEX_EDITOR_MAX_ROWS, sizeof(*pApp->arrComplexEditorCellText));
	if ( pApp->arrComplexEditorCellText == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	memset(&tWindow, 0, sizeof(tWindow));
	tWindow.iSize = sizeof(tWindow);
	tWindow.sTitle = "Edit Property";
	tWindow.pFont = pApp->pFont;
	tWindow.bClosed = 1;
	tWindow.bTopMost = 1;
	tWindow.bHideCollapse = 1;
	tWindow.bHideMaximize = 1;
	tWindow.fTitleBarHeight = 34.0f;
	tWindow.fBorderWidth = 1.0f;
	tWindow.fButtonSize = 24.0f;
	tWindow.fMinWidth = 800;
	tWindow.fMinHeight = 480;
	iRet = xuiWindowCreate(pApp->pContext, &pApp->pComplexEditorWindow, &tWindow);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiWindowSetClose(pApp->pComplexEditorWindow, __uiDesignComplexEditorWindowClose, pApp);
	(void)xuiWidgetSetEventHandler(pApp->pComplexEditorWindow, XUI_EVENT_KEY_DOWN, __uiDesignComplexEditorKey, pApp);
	pClient = xuiWindowGetClientWidget(pApp->pComplexEditorWindow);
	if ( pClient != NULL ) {
		(void)xuiWidgetSetLayoutType(pClient, XUI_LAYOUT_MANUAL);
		(void)xuiWidgetSetFlowMode(pClient, XUI_FLOW_ABSOLUTE);
		(void)xuiWidgetSetPadding(pClient, (xui_thickness_t){0.0f, 0.0f, 0.0f, 0.0f});
		(void)xuiWidgetSetGap(pClient, 0.0f);
		(void)xuiWidgetSetLayoutChildrenCallback(pClient, __uiDesignComplexEditorClientLayout, pApp);
	}
	(void)xuiWidgetSetFocusScope(pApp->pComplexEditorWindow, 1);
	memset(&tText, 0, sizeof(tText));
	tText.iSize = sizeof(tText);
	tText.pFont = pApp->pFont;
	tText.iMaxLength = UI_DESIGN_PROPERTY_VALUE_CAPACITY - 1;
	tText.bWordWrap = 0;
	tText.bLineNumbers = 1;
	tText.fLineNumberWidth = 38.0f;
	tText.fBorderWidth = 1.0f;
	tText.iBackgroundColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	tText.iTextColor = XUI_COLOR_RGBA(34, 47, 66, 255);
	tText.iBorderColor = XUI_COLOR_RGBA(166, 188, 214, 255);
	tText.iFocusBorderColor = XUI_COLOR_RGBA(49, 126, 214, 255);
	tText.iLineNumberColor = XUI_COLOR_RGBA(112, 126, 148, 255);
	tText.iLineNumberBackgroundColor = XUI_COLOR_RGBA(243, 247, 252, 255);
	tText.iLineNumberBorderColor = XUI_COLOR_RGBA(210, 222, 236, 255);
	iRet = xuiTextEditCreate(pApp->pContext, &pApp->pComplexEditorText, &tText);
	(void)xuiTextEditSetChange(pApp->pComplexEditorText, __uiDesignComplexTextChange, pApp);
	memset(&tGrid, 0, sizeof(tGrid));
	tGrid.iSize = sizeof(tGrid);
	tGrid.onCount = __uiDesignComplexGridCount;
	tGrid.onCell = __uiDesignComplexGridCell;
	tGrid.onSet = __uiDesignComplexGridSet;
	tGrid.pAdapterUser = pApp;
	tGrid.onValidate = __uiDesignComplexGridValidate;
	tGrid.pValidateUser = pApp;
	tGrid.onEditorConfig = __uiDesignComplexGridEditorConfig;
	tGrid.pEditorConfigUser = pApp;
	tGrid.pFont = pApp->pFont;
	tGrid.fDefaultColumnWidth = 112.0f;
	tGrid.fDefaultRowHeight = 24.0f;
	tGrid.fHeaderHeight = 26.0f;
	tGrid.iSelectionMode = XUI_TABLE_VIEW_SELECTION_ROW;
	tGrid.iEditMode = XUI_TABLE_GRID_EDIT_QUICK;
	tGrid.iScrollbarMode = XUI_SCROLLBAR_MODE_FULL;
	tGrid.tColors.iBackgroundColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	tGrid.tColors.iHeaderColor = XUI_COLOR_RGBA(237, 244, 252, 255);
	tGrid.tColors.iHeaderTextColor = XUI_COLOR_RGBA(43, 60, 80, 255);
	tGrid.tColors.iRowColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	tGrid.tColors.iAltRowColor = XUI_COLOR_RGBA(248, 251, 255, 255);
	tGrid.tColors.iHoverColor = XUI_COLOR_RGBA(226, 238, 252, 255);
	tGrid.tColors.iSelectedColor = XUI_COLOR_RGBA(204, 225, 249, 255);
	tGrid.tColors.iGridColor = XUI_COLOR_RGBA(210, 222, 236, 255);
	tGrid.tColors.iTextColor = XUI_COLOR_RGBA(34, 47, 66, 255);
	tGrid.tColors.iFocusRingColor = XUI_COLOR_RGBA(49, 126, 214, 255);
	if ( iRet == XUI_OK ) iRet = xuiTableGridCreate(pApp->pContext, &pApp->pComplexEditorGrid, &tGrid);
	memset(&tList, 0, sizeof(tList));
	tList.iSize = sizeof(tList);
	tList.pFont = pApp->pFont;
	tList.fItemHeight = 32;
	tList.fPadding = 8;
	tList.fBorderWidth = 1;
	tList.iSelected = -1;
	tList.iBackgroundColor = XUI_COLOR_WHITE;
	tList.iTextColor = XUI_COLOR_RGBA(34, 47, 66, 255);
	tList.iSelectedColor = XUI_COLOR_RGBA(204, 225, 249, 255);
	tList.iBorderColor = XUI_COLOR_RGBA(166, 188, 214, 255);
	if ( iRet == XUI_OK ) iRet = xuiListViewCreate(pApp->pContext, &pApp->pComplexEditorMembers, &tList);
	(void)xuiListViewSetSelect(pApp->pComplexEditorMembers, __uiDesignComplexMemberSelect, pApp);
	memset(&tDetails, 0, sizeof(tDetails));
	tDetails.iSize = sizeof(tDetails);
	tDetails.pFont = pApp->pFont;
	tDetails.fNameWidth = 164;
	tDetails.fRowHeight = 32;
	tDetails.fCategoryHeight = 30;
	tDetails.iDescriptionMode = XUI_PROPERTY_GRID_DESCRIPTION_PANEL;
	tDetails.fDescriptionPanelHeight = 76;
	tDetails.iEditMode = XUI_TABLE_GRID_EDIT_QUICK;
	tDetails.iScrollbarMode = XUI_SCROLLBAR_MODE_FULL;
	if ( iRet == XUI_OK ) iRet = xuiPropertyGridCreate(pApp->pContext, &pApp->pComplexEditorDetails, &tDetails);
	(void)xuiPropertyGridSetValidate(pApp->pComplexEditorDetails, __uiDesignComplexDetailsValidate, pApp);
	(void)xuiPropertyGridSetChange(pApp->pComplexEditorDetails, __uiDesignComplexDetailsChange, pApp);
	(void)xuiPropertyGridSetGlobalRenderer(pApp->pComplexEditorDetails, __uiDesignComplexDetailsRender, pApp);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(pApp->pContext, &pApp->pComplexEditorPreview);
	(void)xuiWidgetSetLayoutType(pApp->pComplexEditorPreview, XUI_LAYOUT_MANUAL);
	(void)xuiWidgetSetOverflow(pApp->pComplexEditorPreview, XUI_OVERFLOW_HIDDEN);
	(void)xuiWidgetSetHitTestVisible(pApp->pComplexEditorPreview, 0);
	(void)xuiWidgetSetEventCallback(pApp->pComplexEditorPreview, __uiDesignTableMergePointer, pApp);
	(void)xuiWidgetSetEventInterest(pApp->pComplexEditorPreview, XUI_EVENT_MASK_POINTER, 1);
	if ( iRet == XUI_OK ) iRet = xuiPanelCreate(pApp->pContext, &pApp->pTableMergeGuide, &tMergeGuide);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pApp->pComplexEditorPreview, pApp->pTableMergeGuide);
	(void)xuiPanelSetBackgroundColor(pApp->pTableMergeGuide, XUI_COLOR_RGBA(41, 114, 218, 42));
	(void)xuiPanelSetBorder(pApp->pTableMergeGuide, 2.0f, XUI_COLOR_RGBA(41, 114, 218, 255));
	(void)xuiWidgetSetFlowMode(pApp->pTableMergeGuide, XUI_FLOW_ABSOLUTE);
	(void)xuiWidgetSetLayer(pApp->pTableMergeGuide, XUI_LAYER_NORMAL, 1000);
	(void)xuiWidgetSetHitTestVisible(pApp->pTableMergeGuide, 0);
	memset(&tLabel, 0, sizeof(tLabel));
	tLabel.iSize = sizeof(tLabel);
	tLabel.pFont = pApp->pFont;
	tLabel.sText = "Members";
	if ( iRet == XUI_OK ) iRet = xuiLabelCreate(pApp->pContext, &pApp->pComplexEditorMembersTitle, &tLabel);
	tLabel.sText = "Properties";
	if ( iRet == XUI_OK ) iRet = xuiLabelCreate(pApp->pContext, &pApp->pComplexEditorDetailsTitle, &tLabel);
	tLabel.sText = "Preview";
	if ( iRet == XUI_OK ) iRet = xuiLabelCreate(pApp->pContext, &pApp->pComplexEditorPreviewTitle, &tLabel);
	tLabel.sText = "";
	tLabel.iTextColor = XUI_COLOR_RGBA(180, 40, 40, 255);
	if ( iRet == XUI_OK ) iRet = xuiLabelCreate(pApp->pContext, &pApp->pComplexEditorMessage, &tLabel);
	memset(&tButton, 0, sizeof(tButton));
	tButton.iSize = sizeof(tButton);
	tButton.pFont = pApp->pFont;
	tButton.sText = "Add";
	tButton.fBorderWidth = 1.0f;
	if ( iRet == XUI_OK ) iRet = xuiButtonCreate(pApp->pContext, &pApp->pComplexEditorAdd, &tButton);
	tButton.sText = "Del";
	if ( iRet == XUI_OK ) iRet = xuiButtonCreate(pApp->pContext, &pApp->pComplexEditorDelete, &tButton);
	tButton.sText = "\u2191";
	if ( iRet == XUI_OK ) iRet = xuiButtonCreate(pApp->pContext, &pApp->pComplexEditorUp, &tButton);
	tButton.sText = "\u2193";
	if ( iRet == XUI_OK ) iRet = xuiButtonCreate(pApp->pContext, &pApp->pComplexEditorDown, &tButton);
	tButton.sText = "OK";
	if ( iRet == XUI_OK ) iRet = xuiButtonCreate(pApp->pContext, &pApp->pComplexEditorOk, &tButton);
	tButton.sText = "Cancel";
	if ( iRet == XUI_OK ) iRet = xuiButtonCreate(pApp->pContext, &pApp->pComplexEditorCancel, &tButton);
	tButton.sText = "Advanced";
	if ( iRet == XUI_OK ) iRet = xuiButtonCreate(pApp->pContext, &pApp->pMemberAdvanced, &tButton);
	for ( int i = 0; i < UI_DESIGN_COUNT_OF(g_arrTableEditorNames) && iRet == XUI_OK; ++i ) {
		tButton.sText = g_arrTableEditorNames[i];
		iRet = xuiButtonCreate(pApp->pContext, &pApp->arrTableEditorSections[i], &tButton);
	}
	tText.bLineNumbers = 0;
	tText.bWordWrap = 1;
	tText.iMaxLength = UI_DESIGN_RUNTIME_TEXT_CAPACITY - 1;
	tText.sPlaceholder = "Enter text";
	if ( iRet == XUI_OK ) iRet = xuiTextEditCreate(pApp->pContext, &pApp->pMemberText, &tText);
	tCheck.pFont = pApp->pFont;
	for ( int i = 0; i < 2 && iRet == XUI_OK; ++i )
		iRet = xuiCheckBoxCreate(pApp->pContext, &pApp->arrMemberChecks[i], &tCheck);
	tDestination.pFont = pApp->pFont;
	tDestination.sPlaceholder = "Choose destination";
	tDestination.iSelected = -1;
	if ( iRet == XUI_OK ) iRet = xuiComboBoxCreate(pApp->pContext, &pApp->pDockMoveDestination, &tDestination);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiTextEditSetChange(pApp->pMemberText, __uiDesignMemberTextChange, pApp);
	(void)xuiButtonSetClick(pApp->pMemberAdvanced, __uiDesignMemberAdvancedClick, pApp);
	(void)xuiComboBoxSetSelect(pApp->pDockMoveDestination, __uiDesignDockMoveSelect, pApp);
	for ( int i = 0; i < 2; ++i ) (void)xuiCheckBoxSetChange(pApp->arrMemberChecks[i], __uiDesignMemberCheckChange, pApp);
	for ( int i = 0; i < UI_DESIGN_COUNT_OF(g_arrTableEditorNames); ++i ) {
		(void)xuiButtonSetSelectable(pApp->arrTableEditorSections[i], 1);
		(void)xuiButtonSetClick(pApp->arrTableEditorSections[i], __uiDesignTableEditorSelect, pApp);
	}
	(void)xuiButtonSetClick(pApp->pComplexEditorAdd, __uiDesignComplexEditorAddRow, pApp);
	(void)xuiButtonSetClick(pApp->pComplexEditorDelete, __uiDesignComplexEditorDeleteRow, pApp);
	(void)xuiButtonSetClick(pApp->pComplexEditorUp, __uiDesignComplexEditorMoveUp, pApp);
	(void)xuiButtonSetClick(pApp->pComplexEditorDown, __uiDesignComplexEditorMoveDown, pApp);
	(void)xuiWidgetSetTooltipText(pApp->pComplexEditorUp, "Move up");
	(void)xuiWidgetSetTooltipText(pApp->pComplexEditorDown, "Move down");
	(void)xuiButtonSetClick(pApp->pComplexEditorOk, __uiDesignComplexEditorOk, pApp);
	(void)xuiButtonSetClick(pApp->pComplexEditorCancel, __uiDesignComplexEditorCancel, pApp);
	iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorText);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorGrid);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorMembers);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorDetails);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorPreview);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorMembersTitle);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorDetailsTitle);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorPreviewTitle);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorMessage);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorAdd);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorDelete);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorUp);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorDown);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorOk);
	if ( iRet == XUI_OK ) iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, pApp->pComplexEditorCancel);
	xui_widget arrDedicated[] = {pApp->pMemberText, pApp->arrMemberChecks[0], pApp->arrMemberChecks[1],
		pApp->pMemberAdvanced, pApp->pDockMoveDestination, pApp->arrTableEditorSections[0], pApp->arrTableEditorSections[1], pApp->arrTableEditorSections[2]};
	for ( int i = 0; i < UI_DESIGN_COUNT_OF(arrDedicated) && iRet == XUI_OK; ++i )
		iRet = xuiWindowAddChild(pApp->pComplexEditorWindow, arrDedicated[i]);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pApp->pRoot, pApp->pComplexEditorWindow);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(pApp->pContext, &pApp->pComplexEditorBlocker);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pApp->pRoot, pApp->pComplexEditorBlocker);
	(void)xuiWidgetSetLayer(pApp->pComplexEditorBlocker, XUI_LAYER_FLOATING, XUI_WINDOW_Z_TOPMOST - 1);
	(void)xuiWidgetSetFlowMode(pApp->pComplexEditorBlocker, XUI_FLOW_ABSOLUTE);
	(void)xuiWidgetSetVisible(pApp->pComplexEditorBlocker, 0);
	if ( iRet != XUI_OK ) return iRet;
	__uiDesignComplexEditorLayout(pApp);
	return XUI_OK;
}

static void __uiDesignComplexEditorLoadProperty(ui_design_app_t* pApp, const ui_design_node_t* pNode, const char* sId, const char* sValue)
{
	ui_design_complex_schema_t tSchema = __uiDesignComplexSchema(pNode, sId);
	pApp->iMemberEditor = __uiDesignMemberEditor(pNode, sId);
	__uiDesignComplexCopy(pApp->sComplexEditorPropertyId, sizeof(pApp->sComplexEditorPropertyId), sId);
	pApp->bComplexEditorStructured = tSchema.bStructured;
	pApp->bComplexEditorCollection = tSchema.bStructured && !__uiDesignComplexEquals(sId, "data.rows");
	pApp->bComplexEditorModified = 0;
	pApp->bSyncingComplexEditor = 1;
	__uiDesignComplexCopy(pApp->sComplexEditorApplied, sizeof(pApp->sComplexEditorApplied), sValue);
	if ( pApp->bComplexEditorStructured ) __uiDesignComplexEditorLoadStructured(pApp, pNode, sId, &tSchema, sValue);
	else (void)xuiTextEditSetText(pApp->pComplexEditorText, sValue);
	if ( sValue == NULL || sValue[0] == '\0' ) pApp->iComplexEditorRowCount = 0;
	pApp->iComplexEditorSelected = pApp->iComplexEditorRowCount > 0 ? 0 : -1;
	pApp->bSyncingComplexEditor = 0;
	if ( pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_MERGES )
		(void)xuiLabelSetText(pApp->pComplexEditorMessage, "Drag across cells in the preview to merge them.");
	else (void)xuiLabelSetText(pApp->pComplexEditorMessage, "");
}

static int __uiDesignComplexEditorOpen(ui_design_app_t* pApp, const char* sId)
{
	ui_design_node_t* pNode;
	const ui_design_control_desc_t* pDesc;
	const ui_design_property_def_t* pDef;
	const char* sValue;
	char sPanes[UI_DESIGN_PROPERTY_VALUE_CAPACITY];
	char sTitle[128];
	int iRet;

	if ( (pApp == NULL) || (sId == NULL) || (sId[0] == '\0') ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pApp->iComplexEditorNodeId > 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode = uiDesignModelGetSelected(&pApp->pSession->tModel);
	if ( pNode == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pDesc = uiDesignRegistryFind(pNode->iType);
	pDef = uiDesignRegistryFindProperty(pDesc, sId);
	if ( (pDef != NULL) && (pDef->iEditorKind != UI_DESIGN_PROPERTY_COMPLEX) ) return XUI_OK;
	iRet = __uiDesignComplexEditorEnsure(pApp);
	if ( iRet != XUI_OK ) return iRet;
	iRet = uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Edit Collection");
	if ( iRet != XUI_OK ) return iRet;
	pApp->iComplexEditorNodeId = pNode->iId;
	pApp->bComplexEditorChanged = 0;
	pApp->bMemberAdvanced = 0;
	pApp->bDockChoosingDestination = 0;
	pApp->iDockRemovedWindow = -1;
	(void)xuiButtonSetText(pApp->pMemberAdvanced, "Advanced");
	int iEditor = __uiDesignMemberEditor(pNode, sId);
	if ( iEditor == UI_DESIGN_MEMBER_EDITOR_LIST ) snprintf(sTitle, sizeof(sTitle), "Edit list items");
	else if ( iEditor == UI_DESIGN_MEMBER_EDITOR_DOCK ) snprintf(sTitle, sizeof(sTitle), "DockPanel window library");
	else if ( iEditor >= UI_DESIGN_MEMBER_EDITOR_COLUMNS ) snprintf(sTitle, sizeof(sTitle), "Edit TableGrid");
	else snprintf(sTitle, sizeof(sTitle), "%s - %s #%d", (pDef != NULL && pDef->sName != NULL) ? pDef->sName : sId,
		pDesc != NULL ? pDesc->sTitle : "Control", pNode->iId);
	sTitle[sizeof(sTitle) - 1] = '\0';
	(void)xuiWindowSetTitle(pApp->pComplexEditorWindow, sTitle);
	sValue = uiDesignNodeGetProperty(pNode, sId, (pDef != NULL) ? pDef->sDefaultValue : "");
	if ( pNode->iType == UI_DESIGN_NODE_SPLIT_LAYOUT && __uiDesignComplexEquals(sId, "data.panes") ) {
		ui_design_split_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
		int iCount = uiDesignSplitReadPanes(pNode, arrPanes);
		iRet = uiDesignSplitFormatPanes(arrPanes, iCount, sPanes, sizeof(sPanes));
		if ( iRet != XUI_OK ) {
			uiDesignAppCancelHistoryTransaction(pApp);
			pApp->iComplexEditorNodeId = 0;
			return iRet;
		}
		sValue = sPanes;
	}
	__uiDesignComplexEditorLoadProperty(pApp, pNode, sId, sValue);
	if ( pApp->bComplexEditorCollection && pNode->iType != UI_DESIGN_NODE_SPLIT_LAYOUT && iEditor != UI_DESIGN_MEMBER_EDITOR_MERGES && pApp->iSelectedPartNodeId == pNode->iId &&
	     pApp->iSelectedPartId > 0 && pApp->iSelectedPartId <= pApp->iComplexEditorRowCount ) pApp->iComplexEditorSelected = pApp->iSelectedPartId - 1;
	__uiDesignComplexEditorLayout(pApp);
	__uiDesignComplexEditorRefreshMembers(pApp);
	__uiDesignComplexEditorRefreshDetails(pApp);
	(void)xuiWidgetSetRect(pApp->pComplexEditorBlocker, xuiWidgetGetRect(pApp->pRoot));
	(void)xuiWidgetSetVisible(pApp->pComplexEditorBlocker, 1);
	(void)xuiWindowSetOpen(pApp->pComplexEditorWindow, 1);
	(void)xuiWindowBringToFront(pApp->pComplexEditorWindow);
	(void)xuiLayout(pApp->pContext);
	__uiDesignComplexEditorRefreshPreview(pApp);
	(void)xuiLayout(pApp->pContext);
	(void)xuiSetFocusWidget(pApp->pContext, pApp->bComplexEditorCollection ? pApp->pComplexEditorMembers :
		pApp->bComplexEditorStructured ? pApp->pComplexEditorGrid : pApp->pComplexEditorText);
	uiDesignAppUpdateCommandUI(pApp);
	return XUI_OK;
}

int uiDesignInspectorOpenMemberEditor(ui_design_app_t* pApp, int iNodeId, int iMember)
{
	ui_design_node_t* pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iNodeId);
	if ( pNode == NULL ) return XUI_ERROR_NOT_FOUND;
	const char* sProperty;
	switch ( pNode->iType ) {
	case UI_DESIGN_NODE_TABLEGRID: sProperty = "data.columns"; break;
	case UI_DESIGN_NODE_DOCK_PANEL: sProperty = "data.windows"; break;
	case UI_DESIGN_NODE_LISTVIEW: sProperty = "data.items"; break;
	default: return XUI_ERROR_UNSUPPORTED;
	}
	int iRet = uiDesignAppSelectPart(pApp, iNodeId, pNode->iType == UI_DESIGN_NODE_LISTVIEW ? 0 : iMember + 1);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __uiDesignComplexEditorOpen(pApp, sProperty);
	if ( iRet == XUI_OK && iMember >= 0 && iMember < pApp->iComplexEditorRowCount ) {
		pApp->iComplexEditorSelected = iMember;
		__uiDesignComplexEditorRefreshMembers(pApp);
		__uiDesignComplexEditorRefreshDetails(pApp);
		(void)xuiSetFocusWidget(pApp->pContext, pApp->pMemberText);
	}
	return iRet;
}
void uiDesignInspectorUpdateComplexEditor(ui_design_app_t* pApp)
{
	if ( pApp == NULL || pApp->iComplexEditorNodeId <= 0 ) return;
	(void)xuiWidgetSetRect(pApp->pComplexEditorBlocker, xuiWidgetGetRect(pApp->pRoot));
	if ( pApp->bComplexEditorRefreshDetails && !xuiPropertyGridIsEditing(pApp->pComplexEditorDetails) )
		__uiDesignComplexEditorRefreshDetails(pApp);
}

void uiDesignInspectorCloseComplexEditor(ui_design_app_t* pApp)
{
	if ( pApp == NULL ) return;
	if ( pApp->iComplexEditorNodeId > 0 ) __uiDesignComplexEditorCancel(NULL, pApp);
	else __uiDesignComplexEditorDestroyPreview(pApp);
}

int uiDesignInspectorShowCollectionDemo(ui_design_app_t* pApp)
{
	int iId, iRet;
	iRet = uiDesignAppAddNodeAt(pApp, UI_DESIGN_NODE_TABLEGRID, 100, 100, &iId);
	if ( iRet == XUI_OK ) iRet = uiDesignAppSetNodeRect(pApp, iId, (xui_rect_t){100, 100, 480, 300});
	if ( iRet == XUI_OK ) iRet = uiDesignAppSetNodeProperty(pApp, iId, "data.columns",
		"Name|150|text|name|true|true|left|24|0\nWidth|96|float|width|true|true|right|24|300\nVisible|96|bool|visible|true|true|center|24|0");
	if ( iRet == XUI_OK ) iRet = uiDesignAppSetNodeProperty(pApp, iId, "data.rows", "Button,118,true\nLabel,180,true\nPanel,320,false");
	if ( iRet == XUI_OK ) iRet = uiDesignAppSelectNode(pApp, iId);
	if ( iRet == XUI_OK ) iRet = __uiDesignComplexEditorOpen(pApp, "data.columns");
	return iRet;
}

static int __uiDesignInspectorAction(xui_widget pWidget, int iProperty, const char* sId, xui_rect_t tWorldRect, void* pUser)
{
	(void)pWidget;
	(void)iProperty;
	(void)tWorldRect;
	return __uiDesignComplexEditorOpen((ui_design_app_t*)pUser, sId) == XUI_OK;
}

static int __uiDesignInspectorAddCollectionProperty(ui_design_app_t* pApp, const ui_design_node_t* pNode,
	int iCategory, const char* sId, const char* sName, const char* sDescription, const char* sValue, const char* sDefault)
{
	char sSummary[96], sDefaultSummary[96];
	int iProperty;
	int bChinese = xuiGetLanguage(pApp->pContext) == XUI_LANGUAGE_ZH;
	int iEditor = __uiDesignMemberEditor(pNode, sId);
	switch ( iEditor ) {
	case UI_DESIGN_MEMBER_EDITOR_LIST:
		sName = "Edit items";
		sDescription = "Add and reorder items, change their text and set initial selection.";
		break;
	case UI_DESIGN_MEMBER_EDITOR_DOCK:
		sName = "Window library";
		sDescription = "Find and edit docked, floating, hidden and auto-hide windows.";
		break;
	case UI_DESIGN_MEMBER_EDITOR_COLUMNS:
		sName = "Edit columns";
		sDescription = "Set column titles, types, widths and alignment.";
		break;
	case UI_DESIGN_MEMBER_EDITOR_ROWS:
		sName = "Edit sample data";
		sDescription = "Add rows and edit cells using the configured column types.";
		break;
	case UI_DESIGN_MEMBER_EDITOR_MERGES:
		sName = "Edit merged cells";
		sDescription = "Define and preview merged cell regions.";
		break;
	}
	__uiDesignComplexSummary(pNode, sId, sValue, bChinese, sSummary, sizeof(sSummary));
	__uiDesignComplexSummary(pNode, sId, sDefault, bChinese, sDefaultSummary, sizeof(sDefaultSummary));
	iProperty = __uiDesignInspectorAddMetadataProperty(pApp->pPropertyGrid, iCategory, sId, sName, sDescription,
		XUI_TABLE_CELL_TYPE_CUSTOM, sSummary, sDefaultSummary);
	(void)xuiPropertyGridSetAction(pApp->pPropertyGrid, iProperty, __uiDesignInspectorAction, pApp);
	return iProperty;
}

static int __uiDesignInspectorAddLayoutProperties(ui_design_app_t* pApp, const ui_design_node_t* pNode, int iCategory)
{
	const ui_design_layout_property_def_t* pDef;
	const char* sValue;
	int iProperty;
	int i;
	char sPaneIndex[16];

	if ( (pApp == NULL) || (pNode == NULL) || (pApp->pPropertyGrid == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0; i < UI_DESIGN_COUNT_OF(g_arrLayoutProperties); i++ ) {
		pDef = &g_arrLayoutProperties[i];
		sValue = uiDesignNodeGetProperty(pNode, pDef->sId, pDef->sDefaultValue);
		if ( strcmp(pDef->sId, "layout.splitPane") == 0 ) {
			const ui_design_node_t* pParent = uiDesignModelGetNodeConst(&pApp->pSession->tModel, pNode->iParentId);
			if ( pParent != NULL && pParent->iType == UI_DESIGN_NODE_SPLIT_LAYOUT ) {
				snprintf(sPaneIndex, sizeof(sPaneIndex), "%d", uiDesignSplitChildPane(pParent, pNode));
				sValue = sPaneIndex;
			}
		}
		if ( pDef->iType == XUI_TABLE_CELL_TYPE_CUSTOM ) {
			(void)__uiDesignInspectorAddCollectionProperty(pApp, pNode, iCategory, pDef->sId, pDef->sName, pDef->sDescription, sValue, pDef->sDefaultValue);
			continue;
		}
		iProperty = __uiDesignInspectorAddMetadataProperty(pApp->pPropertyGrid, iCategory, pDef->sId, pDef->sName, pDef->sDescription, pDef->iType, sValue, pDef->sDefaultValue);
		if ( pDef->iType == XUI_TABLE_CELL_TYPE_ENUM ) {
			__uiDesignInspectorSetEnumConfig(pApp->pPropertyGrid, iProperty, pDef->pEnumItems, pDef->iEnumCount, sValue);
		}
		if ( pDef->iType == XUI_TABLE_CELL_TYPE_CUSTOM ) {
			(void)xuiPropertyGridSetAction(pApp->pPropertyGrid, iProperty, __uiDesignInspectorAction, pApp);
		}
	}
	return XUI_OK;
}

static int __uiDesignInspectorAddCommonWidgetProperties(ui_design_app_t* pApp, const ui_design_node_t* pNode, int iCategory)
{
	const ui_design_layout_property_def_t* pDef;
	const char* sValue;
	int iProperty;
	int i;

	if ( (pApp == NULL) || (pNode == NULL) || (pApp->pPropertyGrid == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0; i < UI_DESIGN_COUNT_OF(g_arrCommonWidgetProperties); i++ ) {
		pDef = &g_arrCommonWidgetProperties[i];
		sValue = uiDesignNodeGetProperty(pNode, pDef->sId, pDef->sDefaultValue);
		if ( pDef->iType == XUI_TABLE_CELL_TYPE_CUSTOM ) {
			(void)__uiDesignInspectorAddCollectionProperty(pApp, pNode, iCategory, pDef->sId, pDef->sName, pDef->sDescription, sValue, pDef->sDefaultValue);
			continue;
		}
		iProperty = __uiDesignInspectorAddMetadataProperty(pApp->pPropertyGrid, iCategory, pDef->sId, pDef->sName, pDef->sDescription, pDef->iType, sValue, pDef->sDefaultValue);
		if ( pDef->iType == XUI_TABLE_CELL_TYPE_ENUM ) {
			__uiDesignInspectorSetEnumConfig(pApp->pPropertyGrid, iProperty, pDef->pEnumItems, pDef->iEnumCount, sValue);
		}
		if ( pDef->iType == XUI_TABLE_CELL_TYPE_CUSTOM ) {
			(void)xuiPropertyGridSetAction(pApp->pPropertyGrid, iProperty, __uiDesignInspectorAction, pApp);
		}
	}
	return XUI_OK;
}

static int __uiDesignInspectorNodeSupportsFont(ui_design_node_type_t iType)
{
	switch ( iType ) {
	case UI_DESIGN_NODE_LABEL:
	case UI_DESIGN_NODE_HYPERLINK:
	case UI_DESIGN_NODE_BUTTON:
	case UI_DESIGN_NODE_CHECKBOX:
	case UI_DESIGN_NODE_RADIO:
	case UI_DESIGN_NODE_RADIO_GROUP:
	case UI_DESIGN_NODE_TOGGLE:
	case UI_DESIGN_NODE_INPUT:
	case UI_DESIGN_NODE_TAG_INPUT:
	case UI_DESIGN_NODE_NUMERIC_INPUT:
	case UI_DESIGN_NODE_TEXT_EDIT:
	case UI_DESIGN_NODE_PANEL:
	case UI_DESIGN_NODE_PROGRESS:
	case UI_DESIGN_NODE_STEP_BAR:
	case UI_DESIGN_NODE_CHART:
	case UI_DESIGN_NODE_PAGE:
	case UI_DESIGN_NODE_CAROUSEL:
	case UI_DESIGN_NODE_COMBOBOX:
	case UI_DESIGN_NODE_LISTVIEW:
	case UI_DESIGN_NODE_TREEVIEW:
	case UI_DESIGN_NODE_TABLEVIEW:
	case UI_DESIGN_NODE_TABLEGRID:
	case UI_DESIGN_NODE_BREADCRUMB:
	case UI_DESIGN_NODE_INVENTORY_GRID:
	case UI_DESIGN_NODE_TERMINAL:
	case UI_DESIGN_NODE_TABS:
	case UI_DESIGN_NODE_ACCORDION:
	case UI_DESIGN_NODE_WINDOW:
	case UI_DESIGN_NODE_MESSAGE_LIST:
	case UI_DESIGN_NODE_TIMELINE_VIEW:
	case UI_DESIGN_NODE_PROPERTY_GRID:
	case UI_DESIGN_NODE_MENU_BAR:
	case UI_DESIGN_NODE_TOOLBAR:
	case UI_DESIGN_NODE_STATUS_BAR:
	case UI_DESIGN_NODE_DOCK_PANEL:
	case UI_DESIGN_NODE_MENU:
	case UI_DESIGN_NODE_MSG_BOX:
	case UI_DESIGN_NODE_FILE_DIALOG:
	case UI_DESIGN_NODE_MSG_TIP:
	case UI_DESIGN_NODE_TOAST:
	case UI_DESIGN_NODE_CASCADER:
	case UI_DESIGN_NODE_COLOR_PICKER:
	case UI_DESIGN_NODE_DATE_PICKER:
	case UI_DESIGN_NODE_CODE_EDIT:
		return 1;
	default:
		return 0;
	}
}

static int __uiDesignInspectorAddFontProperties(ui_design_app_t* pApp, const ui_design_node_t* pNode, int iCategory)
{
	const ui_design_layout_property_def_t* pDef;
	const char* sValue;
	int iProperty;
	int i;

	if ( (pApp == NULL) || (pNode == NULL) || (pApp->pPropertyGrid == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__uiDesignInspectorNodeSupportsFont(pNode->iType) ) return XUI_OK;
	for ( i = 0; i < UI_DESIGN_COUNT_OF(g_arrFontProperties); i++ ) {
		pDef = &g_arrFontProperties[i];
		sValue = uiDesignNodeGetProperty(pNode, pDef->sId, pDef->sDefaultValue);
		iProperty = __uiDesignInspectorAddMetadataProperty(pApp->pPropertyGrid, iCategory, pDef->sId, pDef->sName, pDef->sDescription, pDef->iType, sValue, pDef->sDefaultValue);
		if ( pDef->iType == XUI_TABLE_CELL_TYPE_ENUM ) {
			__uiDesignInspectorSetEnumConfig(pApp->pPropertyGrid, iProperty, pDef->pEnumItems, pDef->iEnumCount, sValue);
		}
	}
	return XUI_OK;
}

static int __uiDesignInspectorAddControlProperties(ui_design_app_t* pApp, const ui_design_node_t* pNode)
{
	const ui_design_control_desc_t* pDesc;
	const ui_design_property_def_t* pDef;
	const char* sValue;
	int iCategory;
	int iProperty;
	int i;

	if ( (pApp == NULL) || (pNode == NULL) || (pApp->pPropertyGrid == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pDesc = uiDesignRegistryFind(pNode->iType);
	if ( pDesc == NULL ) return XUI_OK;
	for ( i = 0; i < pDesc->iPropertyCount; i++ ) {
		pDef = &pDesc->pProperties[i];
		iCategory = __uiDesignInspectorEnsureCategory(pApp->pPropertyGrid, pDef->sCategory, pDef->sCategory);
		if ( iCategory < 0 ) return XUI_ERROR;
		sValue = uiDesignNodeGetProperty(pNode, pDef->sId, pDef->sDefaultValue);
		if ( pDef->iEditorKind == UI_DESIGN_PROPERTY_COMPLEX || pDef->iType == XUI_TABLE_CELL_TYPE_CUSTOM ) {
			(void)__uiDesignInspectorAddCollectionProperty(pApp, pNode, iCategory, pDef->sId, pDef->sName, pDef->sDescription, sValue, pDef->sDefaultValue);
			continue;
		}
		iProperty = __uiDesignInspectorAddMetadataProperty(pApp->pPropertyGrid, iCategory, pDef->sId, pDef->sName, pDef->sDescription, pDef->iType, sValue, pDef->sDefaultValue);
		if ( pDef->iType == XUI_TABLE_CELL_TYPE_ENUM ) {
			__uiDesignInspectorSetEnumConfig(pApp->pPropertyGrid, iProperty, pDef->pEnumItems, pDef->iEnumCount, sValue);
		}
		if ( pDef->iEditorKind == UI_DESIGN_PROPERTY_COMPLEX || pDef->iType == XUI_TABLE_CELL_TYPE_CUSTOM ||
		     __uiDesignComplexEquals(pDef->sId, "style.inlineProperties") || __uiDesignComplexEquals(pDef->sId, "cache.stateIds") ) {
			(void)xuiPropertyGridSetAction(pApp->pPropertyGrid, iProperty, __uiDesignInspectorAction, pApp);
		}
	}
	return XUI_OK;
}

static int __uiDesignInspectorPrecreateControlCategories(ui_design_app_t* pApp, const ui_design_node_t* pNode)
{
	const ui_design_control_desc_t* pDesc;
	const ui_design_property_def_t* pDef;
	int i;

	if ( (pApp == NULL) || (pNode == NULL) || (pApp->pPropertyGrid == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pDesc = uiDesignRegistryFind(pNode->iType);
	if ( pDesc == NULL ) return XUI_OK;
	for ( i = 0; i < pDesc->iPropertyCount; i++ ) {
		pDef = &pDesc->pProperties[i];
		if ( __uiDesignInspectorEnsureCategory(pApp->pPropertyGrid, pDef->sCategory, pDef->sCategory) < 0 ) return XUI_ERROR;
	}
	return XUI_OK;
}

static int __uiDesignInspectorCanEditGeometry(ui_design_app_t* pApp, const ui_design_node_t* pNode)
{
	if ( (pApp == NULL) || (pNode == NULL) ) return 0;
	return uiDesignModelCanFreeTransformNode(&pApp->pSession->tModel, pNode);
}

static int __uiDesignInspectorIsGeometryId(const char* sId)
{
	return (sId != NULL) &&
		(strcmp(sId, "x") == 0 ||
		 strcmp(sId, "y") == 0 ||
		 strcmp(sId, "width") == 0 ||
		 strcmp(sId, "height") == 0);
}

static const char* const g_arrSplitFieldIds[] = {"pane.title", "pane.mode", "pane.weight", "pane.fixed", "pane.min", "pane.max"};
static const char* const g_arrSplitFieldNames[] = {"Title", "Sizing Mode", "Weight", "Fixed Size", "Minimum", "Maximum"};
static const xui_combobox_item_t g_arrSplitFieldModes[] = {
	{"Grow", XUI_SPLIT_PANE_GROW, 1, 0, 0, NULL}, {"Fixed", XUI_SPLIT_PANE_FIXED, 1, 0, 0, NULL}
};

static int __uiDesignInspectorPaneProperties(ui_design_app_t* pApp, const ui_design_node_t* pNode)
{
	ui_design_split_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
	int iCount = uiDesignSplitReadPanes(pNode, arrPanes);
	int iPane = uiDesignSplitFindPane(arrPanes, iCount, pApp->iSelectedPartId);
	char sValue[64];
	if ( iPane < 0 ) return XUI_ERROR_NOT_FOUND;
	const ui_design_split_pane_t* pPane = &arrPanes[iPane];
	int iCategory = xuiPropertyGridAddCategory(pApp->pPropertyGrid, "pane", "Split Pane", 1);
	if ( iCategory < 0 ) return XUI_ERROR;
	float arrValues[] = {pPane->fWeight, pPane->fFixedSize, pPane->fMinSize, pPane->fMaxSize};
	for ( int i = 0; i < UI_DESIGN_COUNT_OF(g_arrSplitFieldIds); ++i ) {
		const char* sText = sValue;
		int iType = XUI_TABLE_CELL_TYPE_FLOAT;
		int iProperty;
		if ( i == 0 ) {
			sText = pPane->sTitle;
			iType = XUI_TABLE_CELL_TYPE_TEXT;
		} else if ( i == 1 ) {
			snprintf(sValue, sizeof(sValue), "%d", pPane->iMode);
			iType = XUI_TABLE_CELL_TYPE_ENUM;
		} else {
			snprintf(sValue, sizeof(sValue), "%.9g", (double)arrValues[i - 2]);
		}
		iProperty = __uiDesignInspectorAddProperty(pApp->pPropertyGrid, iCategory, g_arrSplitFieldIds[i],
			g_arrSplitFieldNames[i], i == 5 ? "Zero means no upper limit." : "", iType, sText, 0);
		if ( iProperty < 0 ) return iProperty;
		if ( i == 1 ) __uiDesignInspectorSetEnumConfig(pApp->pPropertyGrid, iProperty, g_arrSplitFieldModes, UI_DESIGN_COUNT_OF(g_arrSplitFieldModes), sValue);
	}
	return XUI_OK;
}

static const char* __uiDesignInspectorPartCollection(const ui_design_node_t* pNode)
{
	switch ( pNode->iType ) {
	case UI_DESIGN_NODE_DOCK_PANEL: return "data.windows";
	case UI_DESIGN_NODE_ACCORDION: return "data.sections";
	case UI_DESIGN_NODE_TABS: return "data.items";
	case UI_DESIGN_NODE_TABLEVIEW:
	case UI_DESIGN_NODE_TABLEGRID: return "data.columns";
	default: return NULL;
	}
}

static int __uiDesignInspectorPartProperties(ui_design_app_t* pApp, const ui_design_node_t* pNode)
{
	const char* sProperty = __uiDesignInspectorPartCollection(pNode);
	int iPart = pApp->iSelectedPartId - 1;
	if ( sProperty == NULL || iPart < 0 || iPart >= __uiDesignInspectorPartCount(pNode) ) return XUI_ERROR_NOT_FOUND;
	const ui_design_property_def_t* pDef = uiDesignRegistryFindProperty(uiDesignRegistryFind(pNode->iType), sProperty);
	const char* sTitle = __uiDesignInspectorPartTitle(pNode, iPart);
	int iCategory = xuiPropertyGridAddCategory(pApp->pPropertyGrid, "member", pDef != NULL ? pDef->sName : "Member", 1);
	if ( iCategory < 0 ) return iCategory;
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iCategory, "member.title", "Title", "", XUI_TABLE_CELL_TYPE_TEXT,
		sTitle != NULL ? sTitle : "", 0);
	xui_widget pTable = uiDesignRegistryTableView(pNode);
	if ( pTable != NULL ) {
		char sWidth[32];
		snprintf(sWidth, sizeof(sWidth), "%.9g", (double)xuiTableViewGetColumnWidth(pTable, iPart));
		(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iCategory, "member.width", "Width", "Column width.", XUI_TABLE_CELL_TYPE_FLOAT, sWidth, 0);
	}
	const char* sDefault = pDef != NULL ? pDef->sDefaultValue : "";
	(void)__uiDesignInspectorAddCollectionProperty(pApp, pNode, iCategory, sProperty, "Manage Items", "", uiDesignNodeGetProperty(pNode, sProperty, sDefault), sDefault);
	return XUI_OK;
}

static int __uiDesignInspectorRefreshProperties(ui_design_app_t* pApp)
{
	ui_design_node_t* pNode;
	char sType[64];
	char sId[32];
	char sX[32];
	char sY[32];
	char sW[32];
	char sH[32];
	int iIdentity;
	int iGeometry;
	int iCommon;
	int iFont;
	int iLayout;
	int iControl;
	int iGeometryFlags;
	int iRet;

	if ( (pApp == NULL) || (pApp->pPropertyGrid == NULL) ) return XUI_OK;
	pApp->bSyncingInspector = 1;
	iRet = xuiPropertyGridClear(pApp->pPropertyGrid);
	if ( iRet != XUI_OK ) {
		pApp->bSyncingInspector = 0;
		return iRet;
	}
	pNode = uiDesignModelGetSelected(&pApp->pSession->tModel);
	if ( pNode != NULL && pApp->iSelectedPartNodeId == pNode->iId ) {
		iRet = pNode->iType == UI_DESIGN_NODE_SPLIT_LAYOUT ? __uiDesignInspectorPaneProperties(pApp, pNode) : __uiDesignInspectorPartProperties(pApp, pNode);
		if ( iRet != XUI_ERROR_NOT_FOUND ) {
			pApp->bSyncingInspector = 0;
			return iRet;
		}
		pApp->iSelectedPartNodeId = pApp->iSelectedPartId = 0;
	}
	if ( pNode == NULL ) {
		iIdentity = xuiPropertyGridAddCategory(pApp->pPropertyGrid, "selection", "Selection", 1);
		if ( iIdentity >= 0 ) {
			(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iIdentity, "empty", "Selected", "No control is selected.", XUI_TABLE_CELL_TYPE_TEXT, "None", XUI_PROPERTY_FLAG_READONLY);
		}
		pApp->bSyncingInspector = 0;
		return XUI_OK;
	}
	iIdentity = xuiPropertyGridAddCategory(pApp->pPropertyGrid, "identity", "Identity", 1);
	iGeometry = xuiPropertyGridAddCategory(pApp->pPropertyGrid, "geometry", "Geometry", 1);
	if ( iIdentity < 0 || iGeometry < 0 ) {
		pApp->bSyncingInspector = 0;
		return XUI_ERROR;
	}
	iRet = __uiDesignInspectorPrecreateControlCategories(pApp, pNode);
	if ( iRet != XUI_OK ) {
		pApp->bSyncingInspector = 0;
		return iRet;
	}
	iCommon = xuiPropertyGridAddCategory(pApp->pPropertyGrid, "common", "Common", 1);
	iFont = __uiDesignInspectorNodeSupportsFont(pNode->iType) ? xuiPropertyGridAddCategory(pApp->pPropertyGrid, "font", "Font", 0) : -1;
	iLayout = xuiPropertyGridAddCategory(pApp->pPropertyGrid, "layout", "Layout", 0);
	iControl = xuiPropertyGridAddCategory(pApp->pPropertyGrid, "control", "Control", 1);
	if ( iCommon < 0 || (__uiDesignInspectorNodeSupportsFont(pNode->iType) && iFont < 0) || iLayout < 0 || iControl < 0 ) {
		pApp->bSyncingInspector = 0;
		return XUI_ERROR;
	}
	snprintf(sType, sizeof(sType), "%s", __uiDesignInspectorControlTitle(pNode->iType));
	snprintf(sId, sizeof(sId), "%d", pNode->iId);
	snprintf(sX, sizeof(sX), "%d", pNode->tRect.fX);
	snprintf(sY, sizeof(sY), "%d", pNode->tRect.fY);
	snprintf(sW, sizeof(sW), "%d", pNode->tRect.fW);
	snprintf(sH, sizeof(sH), "%d", pNode->tRect.fH);
	iGeometryFlags = __uiDesignInspectorCanEditGeometry(pApp, pNode) ? 0 : (XUI_PROPERTY_FLAG_READONLY | XUI_PROPERTY_FLAG_DISABLED);
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iIdentity, "type", "Type", "XUI control type.", XUI_TABLE_CELL_TYPE_TEXT, sType, XUI_PROPERTY_FLAG_READONLY);
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iIdentity, "id", "Id", "Designer node id.", XUI_TABLE_CELL_TYPE_TEXT, sId, XUI_PROPERTY_FLAG_READONLY);
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iIdentity, "exportSupport", "C Export",
		"Export support for this control type. Preview supports the full registry; C export currently supports a subset.",
		XUI_TABLE_CELL_TYPE_TEXT, uiDesignCodegenSupportsControl(pNode->iType) ? "Supported type" : "Preview only", XUI_PROPERTY_FLAG_READONLY);
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iGeometry, "x", "X", "Left position relative to the parent container. Disabled when parent layout manages placement.", XUI_TABLE_CELL_TYPE_FLOAT, sX, iGeometryFlags);
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iGeometry, "y", "Y", "Top position relative to the parent container. Disabled when parent layout manages placement.", XUI_TABLE_CELL_TYPE_FLOAT, sY, iGeometryFlags);
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iGeometry, "width", "Width", "Control width. Disabled when parent layout manages size.", XUI_TABLE_CELL_TYPE_FLOAT, sW, iGeometryFlags);
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iGeometry, "height", "Height", "Control height. Disabled when parent layout manages size.", XUI_TABLE_CELL_TYPE_FLOAT, sH, iGeometryFlags);
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iCommon, "text", "Text", "Displayed text.", XUI_TABLE_CELL_TYPE_TEXT, pNode->sText, 0);
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iCommon, "visible", "Visible", "Controls whether the widget is visible.", XUI_TABLE_CELL_TYPE_BOOL, pNode->bVisible ? "true" : "false", 0);
	(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iCommon, "enabled", "Enabled", "Controls whether the widget is enabled.", XUI_TABLE_CELL_TYPE_BOOL, pNode->bEnabled ? "true" : "false", 0);
	iRet = __uiDesignInspectorAddCommonWidgetProperties(pApp, pNode, iCommon);
	if ( iRet != XUI_OK ) {
		pApp->bSyncingInspector = 0;
		return iRet;
	}
	if ( (pNode->iType == UI_DESIGN_NODE_CHECKBOX) || (pNode->iType == UI_DESIGN_NODE_RADIO) ) {
		(void)__uiDesignInspectorAddProperty(pApp->pPropertyGrid, iControl, "checked", "Checked", "Checked state.", XUI_TABLE_CELL_TYPE_BOOL, pNode->bChecked ? "true" : "false", 0);
	}
	if ( iFont >= 0 ) {
		iRet = __uiDesignInspectorAddFontProperties(pApp, pNode, iFont);
		if ( iRet != XUI_OK ) {
			pApp->bSyncingInspector = 0;
			return iRet;
		}
	}
	iRet = __uiDesignInspectorAddLayoutProperties(pApp, pNode, iLayout);
	if ( iRet != XUI_OK ) {
		pApp->bSyncingInspector = 0;
		return iRet;
	}
	iRet = __uiDesignInspectorAddControlProperties(pApp, pNode);
	if ( iRet != XUI_OK ) {
		pApp->bSyncingInspector = 0;
		return iRet;
	}
	pApp->bSyncingInspector = 0;
	return XUI_OK;
}

static int __uiDesignInspectorParseFloat(const char* sValue, float* pValue)
{
	char* pEnd;
	double fValue;

	if ( (sValue == NULL) || (sValue[0] == '\0') || (pValue == NULL) ) return 0;
	fValue = strtod(sValue, &pEnd);
	if ( pEnd == sValue ) return 0;
	while ( (pEnd != NULL) && (*pEnd == ' ' || *pEnd == '\t') ) pEnd++;
	if ( (pEnd == NULL) || (*pEnd != '\0') ) return 0;
	*pValue = (float)fValue;
	return 1;
}

static int __uiDesignInspectorValidate(xui_widget pWidget, int iProperty, const char* sId, const char* sValue, int iType, void* pUser)
{
	ui_design_app_t* pApp;
	ui_design_node_t* pNode;
	float fValue;
	int iValue;

	(void)pWidget;
	(void)iProperty;
	if ( sId == NULL ) return 1;
	pApp = (ui_design_app_t*)pUser;
	pNode = (pApp != NULL) ? uiDesignModelGetSelected(&pApp->pSession->tModel) : NULL;
	if ( strcmp(sId, "member.title") == 0 ) return sValue != NULL && sValue[strspn(sValue, " \t")] != '\0' && strpbrk(sValue, "|\r\n") == NULL;
	if ( strcmp(sId, "member.width") == 0 && pNode != NULL ) {
		xui_widget pTable = uiDesignRegistryTableView(pNode);
		const xui_table_view_column_t* pColumn = xuiTableViewGetColumn(pTable, pApp->iSelectedPartId - 1);
		return pColumn != NULL && __uiDesignInspectorParseFloat(sValue, &fValue) && isfinite(fValue) &&
			fValue >= pColumn->fMinWidth && (pColumn->fMaxWidth <= 0 || fValue <= pColumn->fMaxWidth);
	}
	if ( strncmp(sId, "pane.", 5) == 0 ) {
		if ( sValue == NULL ) return 0;
		if ( strcmp(sId, "pane.title") == 0 ) return sValue[strspn(sValue, " \t")] != '\0' && strpbrk(sValue, "|\r\n") == NULL;
		if ( strcmp(sId, "pane.mode") == 0 ) return strcmp(sValue, "0") == 0 || strcmp(sValue, "1") == 0;
		if ( !__uiDesignInspectorParseFloat(sValue, &fValue) || !isfinite(fValue) || fValue < 0.0f ) return 0;
		if ( pNode != NULL && (strcmp(sId, "pane.min") == 0 || strcmp(sId, "pane.max") == 0) ) {
			ui_design_split_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
			int iCount = uiDesignSplitReadPanes(pNode, arrPanes);
			int iPane = uiDesignSplitFindPane(arrPanes, iCount, pApp->iSelectedPartId);
			if ( iPane < 0 ) return 0;
			if ( strcmp(sId, "pane.min") == 0 ) return arrPanes[iPane].fMaxSize == 0.0f || fValue <= arrPanes[iPane].fMaxSize;
			return fValue == 0.0f || fValue >= arrPanes[iPane].fMinSize;
		}
		return strcmp(sId, "pane.weight") != 0 || fValue > 0.0f;
	}
	if ( __uiDesignInspectorIsGeometryId(sId) && !__uiDesignInspectorCanEditGeometry(pApp, pNode) ) return 0;
	if ( strcmp(sId, "width") == 0 || strcmp(sId, "height") == 0 ) {
		return __uiDesignInspectorParseFloat(sValue, &fValue) && fValue >= 8.0f;
	}
	if ( strcmp(sId, "x") == 0 || strcmp(sId, "y") == 0 ) {
		return __uiDesignInspectorParseFloat(sValue, &fValue);
	}
	if ( iType == XUI_TABLE_CELL_TYPE_FLOAT ) {
		if ( !__uiDesignInspectorParseFloat(sValue, &fValue) ) return 0;
		if ( strcmp(sId, "metrics.lineNumberPadding") == 0 ) return fValue >= 0.0f && fValue <= 64.0f;
		if ( strcmp(sId, "value.documentZoom") == 0 ) return fValue >= 0.1f && fValue <= 10.0f;
		if ( strcmp(sId, "metrics.offsetX") == 0 ||
		     strcmp(sId, "metrics.offsetY") == 0 ) return 1;
		if ( strncmp(sId, "metrics.", 8) == 0 ||
		     strncmp(sId, "layout.", 7) == 0 ||
		     strcmp(sId, "source.w") == 0 ||
		     strcmp(sId, "source.h") == 0 ||
		     strcmp(sId, "custom.w") == 0 ||
		     strcmp(sId, "custom.h") == 0 ||
		     strcmp(sId, "icon.w") == 0 ||
		     strcmp(sId, "icon.h") == 0 ||
		     strcmp(sId, "unchecked.w") == 0 ||
		     strcmp(sId, "unchecked.h") == 0 ||
		     strcmp(sId, "checked.w") == 0 ||
		     strcmp(sId, "checked.h") == 0 ||
		     strcmp(sId, "base.w") == 0 ||
		     strcmp(sId, "base.h") == 0 ||
		     strcmp(sId, "baseActive.w") == 0 ||
		     strcmp(sId, "baseActive.h") == 0 ||
		     strcmp(sId, "knob.w") == 0 ||
		     strcmp(sId, "knob.h") == 0 ||
		     strcmp(sId, "knobActive.w") == 0 ||
		     strcmp(sId, "knobActive.h") == 0 ||
		     strcmp(sId, "ripple.w") == 0 ||
		     strcmp(sId, "ripple.h") == 0 ||
		     strcmp(sId, "appearance.borderWidth") == 0 ||
		     strcmp(sId, "appearance.hoverBorderWidth") == 0 ||
		     strcmp(sId, "appearance.activeBorderWidth") == 0 ||
		     strcmp(sId, "appearance.focusBorderWidth") == 0 ||
		     strcmp(sId, "appearance.disabledBorderWidth") == 0 ||
		     strcmp(sId, "appearance.checkedBorderWidth") == 0 ||
		     strcmp(sId, "text.lineGap") == 0 ||
		     strcmp(sId, "text.paragraphGap") == 0 ||
		     strcmp(sId, "common.tooltipDelay") == 0 ||
		     strcmp(sId, "common.tooltipAnchorW") == 0 ||
		     strcmp(sId, "common.tooltipAnchorH") == 0 ||
		     strcmp(sId, "behavior.animationDuration") == 0 ) {
			return fValue >= 0.0f;
		}
		return 1;
	}
	if ( iType == XUI_TABLE_CELL_TYPE_INT || iType == XUI_TABLE_CELL_TYPE_ENUM ) {
		if ( (sValue == NULL) || (sValue[0] == '\0') ) return 0;
		iValue = atoi(sValue);
		if ( strcmp(sId, "layout.splitPane") == 0 && pNode != NULL ) {
			const ui_design_node_t* pParent = uiDesignModelGetNodeConst(&pApp->pSession->tModel, pNode->iParentId);
			if ( pParent != NULL && pParent->iType == UI_DESIGN_NODE_SPLIT_LAYOUT ) {
				ui_design_split_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
				return iValue >= 0 && iValue < uiDesignSplitReadPanes(pParent, arrPanes);
			}
		}
		if ( strcmp(sId, "layout.tableRows") == 0 ||
		     strcmp(sId, "layout.tableColumns") == 0 ||
		     strcmp(sId, "layout.gridColumns") == 0 ||
		     strcmp(sId, "data.paneCount") == 0 ||
		     strcmp(sId, "layout.tableCellRowSpan") == 0 ||
		     strcmp(sId, "layout.tableCellColumnSpan") == 0 ) return iValue >= 1;
		if ( strcmp(sId, "layout.tableCellRow") == 0 ||
		     strcmp(sId, "layout.tableCellColumn") == 0 ||
		     strcmp(sId, "layout.tableTrackRow") == 0 ||
		     strcmp(sId, "layout.tableTrackColumn") == 0 ||
		     strcmp(sId, "layout.carouselPage") == 0 ||
		     strcmp(sId, "layout.splitPane") == 0 ||
		     strcmp(sId, "layout.tabPage") == 0 ||
		     strcmp(sId, "layout.accordionSection") == 0 ||
		     strcmp(sId, "layout.dockWindow") == 0 ||
		     strcmp(sId, "data.current") == 0 ||
		     strcmp(sId, "data.selected") == 0 ||
		     strcmp(sId, "behavior.maxTags") == 0 ||
		     strcmp(sId, "text.maxLength") == 0 ||
		     strcmp(sId, "common.tabIndex") == 0 ||
		     strcmp(sId, "cache.tileWidth") == 0 ||
		     strcmp(sId, "cache.tileHeight") == 0 ||
		     strcmp(sId, "cache.maxBytes") == 0 ||
		     strcmp(sId, "cache.stateCount") == 0 ) return iValue >= 0;
		return 1;
	}
	return 1;
}

static void __uiDesignInspectorChange(xui_widget pWidget, int iProperty, const char* sId, const char* sValue, int iType, void* pUser)
{
	ui_design_app_t* pApp;
	ui_design_node_t* pNode;
	xui_rect_t tRect;
	float fValue;
	int bBool;
	int bTreeChanged;
	const char* sNewValue;
	char sBool[8];

	pApp = (ui_design_app_t*)pUser;
	if ( (pApp == NULL) || (pWidget == NULL) || (sId == NULL) || pApp->bSyncingInspector ) return;
	pNode = uiDesignModelGetSelected(&pApp->pSession->tModel);
	if ( pNode == NULL ) return;
	if ( pNode->iId == pApp->iSelectedPartNodeId && strncmp(sId, "member.", 7) == 0 ) {
		const char* sProperty = __uiDesignInspectorPartCollection(pNode);
		char sCollection[UI_DESIGN_PROPERTY_VALUE_CAPACITY];
		int iField = strcmp(sId, "member.width") == 0;
		if ( sProperty == NULL || uiDesignRegistryFormatMember(pNode, sProperty, pApp->iSelectedPartId - 1, iField, sValue,
			sCollection, sizeof(sCollection)) != XUI_OK ) return;
		pApp->bSyncingInspector = 1;
		(void)uiDesignAppCommandSetNodeProperty(pApp, pNode->iId, sProperty, sCollection);
		pApp->bSyncingInspector = 0;
		(void)__uiDesignInspectorRefreshTree(pApp);
		return;
	}
	if ( pNode->iId == pApp->iSelectedPartNodeId && strncmp(sId, "pane.", 5) == 0 ) {
		ui_design_split_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
		int iCount = uiDesignSplitReadPanes(pNode, arrPanes);
		int iPane = uiDesignSplitFindPane(arrPanes, iCount, pApp->iSelectedPartId);
		int iRet;
		if ( iPane < 0 || uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Edit Split Pane") != XUI_OK ) return;
		ui_design_split_pane_t* pPane = &arrPanes[iPane];
		if ( strcmp(sId, "pane.title") == 0 ) snprintf(pPane->sTitle, sizeof(pPane->sTitle), "%s", sValue);
		else if ( strcmp(sId, "pane.mode") == 0 ) pPane->iMode = atoi(sValue);
		else if ( __uiDesignInspectorParseFloat(sValue, &fValue) ) {
			if ( strcmp(sId, "pane.weight") == 0 ) pPane->fWeight = fValue;
			else if ( strcmp(sId, "pane.fixed") == 0 ) pPane->fFixedSize = fValue;
			else if ( strcmp(sId, "pane.min") == 0 ) pPane->fMinSize = fValue;
			else if ( strcmp(sId, "pane.max") == 0 ) pPane->fMaxSize = fValue;
		}
		pApp->bSyncingInspector = 1;
		iRet = uiDesignAppSetSplitPanes(pApp, pNode->iId, arrPanes, iCount);
		if ( iRet == XUI_OK ) (void)uiDesignAppCommitHistoryTransaction(pApp);
		else (void)uiDesignAppRollbackHistoryTransaction(pApp);
		pApp->bSyncingInspector = 0;
		(void)__uiDesignInspectorRefreshTree(pApp);
		return;
	}
	if ( __uiDesignInspectorIsGeometryId(sId) && !__uiDesignInspectorCanEditGeometry(pApp, pNode) ) return;
	tRect = pNode->tRect;
	bTreeChanged = 0;
	pApp->bSyncingInspector = 1;
	if ( strcmp(sId, "text") == 0 ) {
		(void)uiDesignAppCommandSetNodeText(pApp, pNode->iId, sValue);
		bTreeChanged = 1;
	} else if ( strcmp(sId, "x") == 0 && __uiDesignInspectorParseFloat(sValue, &fValue) ) {
		tRect.fX = fValue;
		(void)uiDesignAppCommandSetNodeRect(pApp, pNode->iId, tRect, "Edit Geometry");
	} else if ( strcmp(sId, "y") == 0 && __uiDesignInspectorParseFloat(sValue, &fValue) ) {
		tRect.fY = fValue;
		(void)uiDesignAppCommandSetNodeRect(pApp, pNode->iId, tRect, "Edit Geometry");
	} else if ( strcmp(sId, "width") == 0 && __uiDesignInspectorParseFloat(sValue, &fValue) ) {
		tRect.fW = fValue;
		(void)uiDesignAppCommandSetNodeRect(pApp, pNode->iId, tRect, "Edit Geometry");
	} else if ( strcmp(sId, "height") == 0 && __uiDesignInspectorParseFloat(sValue, &fValue) ) {
		tRect.fH = fValue;
		(void)uiDesignAppCommandSetNodeRect(pApp, pNode->iId, tRect, "Edit Geometry");
	} else if ( strcmp(sId, "visible") == 0 ) {
		bBool = xuiPropertyGridGetBool(pWidget, iProperty, pNode->bVisible);
		(void)uiDesignAppCommandSetNodeVisible(pApp, pNode->iId, bBool);
	} else if ( strcmp(sId, "enabled") == 0 ) {
		bBool = xuiPropertyGridGetBool(pWidget, iProperty, pNode->bEnabled);
		(void)uiDesignAppCommandSetNodeEnabled(pApp, pNode->iId, bBool);
	} else if ( strcmp(sId, "checked") == 0 ) {
		bBool = xuiPropertyGridGetBool(pWidget, iProperty, pNode->bChecked);
		snprintf(sBool, sizeof(sBool), "%s", bBool ? "true" : "false");
		(void)uiDesignAppCommandSetNodeProperty(pApp, pNode->iId, sId, sBool);
	} else {
		sNewValue = sValue;
		if ( iType == XUI_TABLE_CELL_TYPE_BOOL ) {
			bBool = xuiPropertyGridGetBool(pWidget, iProperty, 0);
			snprintf(sBool, sizeof(sBool), "%s", bBool ? "true" : "false");
			sNewValue = sBool;
		} else {
			sNewValue = xuiPropertyGridGetValue(pWidget, iProperty);
			if ( sNewValue == NULL ) sNewValue = sValue;
		}
		(void)uiDesignAppCommandSetNodeProperty(pApp, pNode->iId, sId, sNewValue);
	}
	pApp->bSyncingInspector = 0;
	if ( bTreeChanged ) {
		(void)__uiDesignInspectorRefreshTree(pApp);
	}
	uiDesignAppInvalidate(pApp);
}

static void __uiDesignInspectorSelectTree(xui_widget pWidget, int iNodeId, void* pUser)
{
	ui_design_app_t* pApp;

	(void)pWidget;
	pApp = (ui_design_app_t*)pUser;
	if ( (pApp == NULL) || pApp->bSyncingTree ) return;
	const ui_design_tree_part_t* pPane = __uiDesignInspectorTreePart(pApp, iNodeId);
	if ( pPane != NULL ) {
		ui_design_node_t* pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pPane->iOwnerId);
		int iIndex = pPane->iPaneId - 1;
		if ( pNode != NULL && pNode->pWidget != NULL ) {
			if ( pNode->iType == UI_DESIGN_NODE_DOCK_PANEL ) {
				xui_dock_window_info_t tInfo = {.iSize = sizeof(tInfo)};
				if ( xuiDockPanelGetWindowInfo(pNode->pWidget, iIndex, &tInfo) == XUI_OK && tInfo.iPane >= 0 )
					(void)xuiDockPanelSetPaneActiveWindow(pNode->pWidget, tInfo.iPane, iIndex);
			} else if ( pNode->iType == UI_DESIGN_NODE_TABS ) (void)xuiTabsSetSelected(pNode->pWidget, iIndex);
			else if ( pNode->iType == UI_DESIGN_NODE_ACCORDION ) (void)xuiAccordionSetExpanded(pNode->pWidget, iIndex, 1);
		}
		(void)uiDesignAppSelectPart(pApp, pPane->iOwnerId, pPane->iPaneId);
	}
	else (void)uiDesignAppSelectNode(pApp, iNodeId);
}

static int __uiDesignInspectorTreeTargetCanContain(ui_design_app_t* pApp, int iNodeId)
{
	ui_design_node_t* pNode;

	if ( pApp == NULL ) return 0;
	if ( iNodeId == 0 ) return 1;
	pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iNodeId);
	return (pNode != NULL) && uiDesignNodeTypeIsContainer(pNode->iType);
}

static int __uiDesignInspectorTreeTargetCanPromote(ui_design_app_t* pApp, int iNodeId)
{
	ui_design_node_t* pNode;

	if ( (pApp == NULL) || (iNodeId <= 0) ) return 0;
	pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iNodeId);
	return (pNode != NULL) && (pNode->iParentId != 0);
}

static void __uiDesignInspectorTreeMenuSelect(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	ui_design_app_t* pApp;
	int iTarget;
	int iRet;

	(void)pWidget;
	(void)iIndex;
	pApp = (ui_design_app_t*)pUser;
	if ( pApp == NULL ) return;
	iTarget = pApp->iTreeContextMenuNodeId;
	if ( iTarget > 0 ) (void)uiDesignAppSelectNode(pApp, iTarget);
	switch ( iValue ) {
	case UI_DESIGN_TREE_MENU_COPY:
		if ( iTarget > 0 ) (void)uiDesignAppExecuteCommand(pApp, UI_DESIGN_COMMAND_EDIT_COPY);
		break;
	case UI_DESIGN_TREE_MENU_CUT:
		if ( iTarget > 0 ) (void)uiDesignAppExecuteCommand(pApp, UI_DESIGN_COMMAND_EDIT_CUT);
		break;
	case UI_DESIGN_TREE_MENU_PASTE_CHILD:
		if ( uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_EDIT_PASTE, "Paste Child") == XUI_OK ) {
			iRet = uiDesignAppPasteClipboardAsChild(pApp, iTarget, NULL);
			if ( iRet == XUI_OK ) {
				(void)uiDesignAppCommitHistoryTransaction(pApp);
				uiDesignAppSetStatus(pApp, "Pasted as child");
			} else {
				uiDesignAppCancelHistoryTransaction(pApp);
			}
		}
		break;
	case UI_DESIGN_TREE_MENU_DELETE:
		if ( iTarget > 0 ) (void)uiDesignAppExecuteCommand(pApp, UI_DESIGN_COMMAND_EDIT_DELETE);
		break;
	case UI_DESIGN_TREE_MENU_MOVE_UP:
		if ( iTarget > 0 ) (void)uiDesignAppExecuteCommand(pApp, UI_DESIGN_COMMAND_ARRANGE_SEND_BACKWARD);
		break;
	case UI_DESIGN_TREE_MENU_MOVE_DOWN:
		if ( iTarget > 0 ) (void)uiDesignAppExecuteCommand(pApp, UI_DESIGN_COMMAND_ARRANGE_BRING_FORWARD);
		break;
	case UI_DESIGN_TREE_MENU_PROMOTE:
		if ( uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Promote") == XUI_OK ) {
			iRet = uiDesignAppPromoteNode(pApp, iTarget);
			if ( iRet == XUI_OK ) {
				(void)uiDesignAppCommitHistoryTransaction(pApp);
				uiDesignAppSetStatus(pApp, "Promoted");
			} else {
				uiDesignAppCancelHistoryTransaction(pApp);
			}
		}
		break;
	default:
		break;
	}
}

static int __uiDesignInspectorOpenTreeMenu(ui_design_app_t* pApp, xui_widget pOwner, float fWorldX, float fWorldY, int iNodeId)
{
	xui_menu_item_t arrItems[9];
	uint32_t iNodeState;
	uint32_t iPasteState;
	uint32_t iPromoteState;
	int n;

	if ( (pApp == NULL) || (pOwner == NULL) || (pApp->pTreeContextMenu == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(arrItems, 0, sizeof(arrItems));
	iNodeState = (iNodeId > 0) ? XUI_MENU_ITEM_ENABLED : 0u;
	iPasteState = (pApp->iClipboardNodeCount > 0 && __uiDesignInspectorTreeTargetCanContain(pApp, iNodeId)) ? XUI_MENU_ITEM_ENABLED : 0u;
	iPromoteState = __uiDesignInspectorTreeTargetCanPromote(pApp, iNodeId) ? XUI_MENU_ITEM_ENABLED : 0u;
	n = 0;
	arrItems[n].sText = "Copy";
	arrItems[n].sShortcut = "Ctrl+C";
	arrItems[n].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[n].iState = iNodeState;
	arrItems[n].iValue = UI_DESIGN_TREE_MENU_COPY;
	n++;
	arrItems[n].sText = "Cut";
	arrItems[n].sShortcut = "Ctrl+X";
	arrItems[n].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[n].iState = iNodeState;
	arrItems[n].iValue = UI_DESIGN_TREE_MENU_CUT;
	n++;
	arrItems[n].sText = "Paste Child";
	arrItems[n].sShortcut = "Ctrl+V";
	arrItems[n].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[n].iState = iPasteState;
	arrItems[n].iValue = UI_DESIGN_TREE_MENU_PASTE_CHILD;
	n++;
	arrItems[n++].iType = XUI_MENU_ITEM_SEPARATOR;
	arrItems[n].sText = "Move Up";
	arrItems[n].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[n].iState = iNodeState;
	arrItems[n].iValue = UI_DESIGN_TREE_MENU_MOVE_UP;
	n++;
	arrItems[n].sText = "Move Down";
	arrItems[n].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[n].iState = iNodeState;
	arrItems[n].iValue = UI_DESIGN_TREE_MENU_MOVE_DOWN;
	n++;
	arrItems[n].sText = "Promote";
	arrItems[n].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[n].iState = iPromoteState;
	arrItems[n].iValue = UI_DESIGN_TREE_MENU_PROMOTE;
	n++;
	arrItems[n++].iType = XUI_MENU_ITEM_SEPARATOR;
	arrItems[n].sText = "Delete";
	arrItems[n].sShortcut = "Del";
	arrItems[n].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[n].iState = iNodeState | XUI_MENU_ITEM_DANGER;
	arrItems[n].iValue = UI_DESIGN_TREE_MENU_DELETE;
	n++;
	pApp->iTreeContextMenuNodeId = iNodeId;
	(void)xuiMenuSetItems(pApp->pTreeContextMenu, arrItems, n);
	return xuiMenuOpenAt(pApp->pTreeContextMenu, pOwner, fWorldX, fWorldY);
}

static int __uiDesignInspectorTreeContext(xui_widget pWidget, int iNodeId, int iVisible, float fX, float fY, void* pUser)
{
	ui_design_app_t* pApp = (ui_design_app_t*)pUser;
	if ( pApp == NULL ) return XUI_OK;
	if ( __uiDesignInspectorTreePart(pApp, iNodeId) == NULL ) {
		(void)__uiDesignInspectorOpenTreeMenu(pApp, pWidget, fX, fY, (iVisible >= 0) ? iNodeId : 0);
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __uiDesignInspectorExerciseOneComplex(ui_design_app_t* pApp, ui_design_node_t* pNode, const char* sPropertyId, int bRequireStructured)
{
	xui_table_grid_editor_config_t tEditorConfig;
	ui_design_complex_schema_t tSchema;
	const char* sValue;
	float fCheck;
	int iRet;

	if ( (pApp == NULL) || (pNode == NULL) || (sPropertyId == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	(void)uiDesignModelSetSelected(&pApp->pSession->tModel, pNode->iId);
	iRet = __uiDesignComplexEditorOpen(pApp, sPropertyId);
	if ( iRet != XUI_OK ) {
		printf("xui_uidesign exercise-complex-open-failed type=%s id=%d property=%s ret=%d\n",
			uiDesignNodeTypeName(pNode->iType), pNode->iId, sPropertyId, iRet);
		return iRet;
	}
	if ( pApp->bComplexEditorCollection && pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_NONE &&
	     (xuiListViewGetItemCount(pApp->pComplexEditorMembers) != pApp->iComplexEditorRowCount ||
	      xuiPropertyGridGetPropertyCount(pApp->pComplexEditorDetails) != pApp->iComplexEditorColumnCount) ) return XUI_ERROR;
	if ( __uiDesignComplexIsTableRowEditor(pNode, sPropertyId) ) {
		if ( pApp->iComplexEditorColumnCount < 3 ||
		     strcmp(pApp->arrComplexEditorColumnTitle[0], "Name") != 0 ||
		     pApp->arrComplexEditorColumnType[1] != XUI_TABLE_CELL_TYPE_FLOAT ) {
			printf("xui_uidesign exercise-complex-table-rows-columns-failed type=%s id=%d columns=%d first=%s types=%d/%d\n",
				uiDesignNodeTypeName(pNode->iType), pNode->iId, pApp->iComplexEditorColumnCount,
				(pApp->iComplexEditorColumnCount > 0) ? pApp->arrComplexEditorColumnTitle[0] : "",
				(pApp->iComplexEditorColumnCount > 1) ? pApp->arrComplexEditorColumnType[1] : -1,
				(pApp->iComplexEditorColumnCount > 2) ? pApp->arrComplexEditorColumnType[2] : -1);
			__uiDesignComplexEditorClose(pApp);
			return XUI_ERROR;
		}
		__uiDesignComplexEditorAddRow(NULL, pApp);
		if ( pApp->iComplexEditorRowCount <= 0 ||
		     pApp->arrComplexEditorCellText[pApp->iComplexEditorRowCount - 1][0][0] == '\0' ||
		     !__uiDesignComplexParseFloatStrict(pApp->arrComplexEditorCellText[pApp->iComplexEditorRowCount - 1][1], &fCheck) ) {
			printf("xui_uidesign exercise-complex-table-rows-default-failed type=%s id=%d rows=%d name=%s width=%s\n",
				uiDesignNodeTypeName(pNode->iType), pNode->iId, pApp->iComplexEditorRowCount,
				(pApp->iComplexEditorRowCount > 0) ? pApp->arrComplexEditorCellText[pApp->iComplexEditorRowCount - 1][0] : "",
				(pApp->iComplexEditorRowCount > 0) ? pApp->arrComplexEditorCellText[pApp->iComplexEditorRowCount - 1][1] : "");
			__uiDesignComplexEditorClose(pApp);
			return XUI_ERROR;
		}
		if ( pNode->iType == UI_DESIGN_NODE_TABLEGRID ) {
			memset(&tEditorConfig, 0, sizeof(tEditorConfig));
			if ( !__uiDesignComplexGridEditorConfig(NULL, 0, 1, XUI_TABLE_CELL_TYPE_FLOAT, &tEditorConfig, pApp) ||
			     tEditorConfig.fMax < 999.0f ||
			     tEditorConfig.fStep < 0.5f ) {
				printf("xui_uidesign exercise-complex-table-grid-editor-config-failed id=%d max=%.1f step=%.1f\n",
					pNode->iId, tEditorConfig.fMax, tEditorConfig.fStep);
				__uiDesignComplexEditorClose(pApp);
				return XUI_ERROR;
			}
		}
	}
	__uiDesignComplexEditorOk(NULL, pApp);
	if ( pApp->iComplexEditorNodeId > 0 ) {
		printf("xui_uidesign exercise-complex-commit-failed type=%s property=%s\n", uiDesignNodeTypeName(pNode->iType), sPropertyId);
		__uiDesignComplexEditorCancel(NULL, pApp);
		return XUI_ERROR;
	}
	sValue = uiDesignNodeGetProperty(pNode, sPropertyId, "");
	tSchema = __uiDesignComplexSchema(pNode, sPropertyId);
	if ( bRequireStructured && (sValue == NULL ||
	     (strchr(sValue, '|') == NULL && strchr(sValue, ',') == NULL &&
	      !(tSchema.bCascaderPathRows && sValue[0] != '\0'))) ) {
		printf("xui_uidesign exercise-complex-serialize-failed type=%s id=%d property=%s\n",
			uiDesignNodeTypeName(pNode->iType), pNode->iId, sPropertyId);
		return XUI_ERROR;
	}
	return XUI_OK;
}

static int __uiDesignExerciseMemberDoubleClick(ui_design_app_t* pApp, int iX, int iY)
{
	xui_context pContext = pApp->pContext;
	for ( int i = 0; i < 2; ++i ) {
		if ( xuiInputPointerDown(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) != XUI_OK ||
		     xuiDispatchPendingEvents(pContext) != XUI_OK ||
		     xuiInputPointerUp(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, 0) != XUI_OK ||
		     xuiDispatchPendingEvents(pContext) != XUI_OK ) return XUI_ERROR;
		uiDesignCanvasFinishNativeEdit(pApp);
	}
	return XUI_OK;
}

int uiDesignInspectorExerciseCollectionEditors(ui_design_app_t* pApp)
{
	ui_design_node_t* pNode = NULL;
	const xui_table_view_column_t* pColumn;
	xui_widget pFocus;
	char sBefore[UI_DESIGN_PROPERTY_VALUE_CAPACITY], sSummary[96];
	int i, iId, iUndo, iOldSelection = pApp->pSession->tModel.iSelectedId;
	#define COLLECTION_CHECK(condition) do { if ( !(condition) ) { \
		printf("xui_uidesign collection-test-failed line=%d: %s\n", __LINE__, #condition); \
		uiDesignInspectorCloseComplexEditor(pApp); return XUI_ERROR; } } while (0)
	for ( i = 0; i < pApp->pSession->tModel.iNodeCount; ++i ) {
		if ( pApp->pSession->tModel.arrNodes[i].iType == UI_DESIGN_NODE_TABLEGRID ) { pNode = &pApp->pSession->tModel.arrNodes[i]; break; }
	}
	if ( pNode == NULL ) {
		COLLECTION_CHECK(uiDesignInspectorShowCollectionDemo(pApp) == XUI_OK);
		iId = pApp->iComplexEditorNodeId;
		__uiDesignComplexEditorCancel(NULL, pApp);
		pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iId);
	}
	COLLECTION_CHECK(pNode != NULL);
	iId = pNode->iId;
	__uiDesignComplexCopy(sBefore, sizeof(sBefore), uiDesignNodeGetProperty(pNode, "data.columns", ""));
	COLLECTION_CHECK(uiDesignAppSelectNode(pApp, iId) == XUI_OK);
	iUndo = pApp->pSession->iUndoCount;
	i = xuiPropertyGridFindProperty(pApp->pPropertyGrid, "data.columns");
	COLLECTION_CHECK(i >= 0 && strstr(xuiPropertyGridGetValue(pApp->pPropertyGrid, i), "fields") != NULL);
	COLLECTION_CHECK(xuiPropertyGridBeginEdit(pApp->pPropertyGrid, i) > 0);
	COLLECTION_CHECK(pApp->bComplexEditorCollection && pApp->pComplexPreviewNode != NULL);
	COLLECTION_CHECK(xuiPropertyGridGetPropertyCount(pApp->pComplexEditorDetails) == 3);
	__uiDesignComplexSummary(pNode, "data.columns", "Name,Width,Height", 1, sSummary, sizeof(sSummary));
	COLLECTION_CHECK(strcmp(sSummary, "3 \u4e2a\u5b57\u6bb5") == 0);
	__uiDesignComplexEditorOk(NULL, pApp);
	COLLECTION_CHECK(pApp->iComplexEditorNodeId == 0 && pApp->pSession->iUndoCount == iUndo);
	COLLECTION_CHECK(strcmp(sBefore, uiDesignNodeGetProperty(pNode, "data.columns", "")) == 0);

	COLLECTION_CHECK(xuiLayout(pApp->pContext) == XUI_OK);
	xui_widget pCanvasTable = uiDesignRegistryTableView(pNode);
	xui_rect_t tCanvasTable = xuiWidgetGetWorldRect(pCanvasTable);
	xui_rect_t tViewport = xuiTableViewGetViewportRect(pCanvasTable);
	COLLECTION_CHECK(__uiDesignExerciseMemberDoubleClick(pApp, (int)(tCanvasTable.fX + tViewport.fX + 16),
		(int)(tCanvasTable.fY + tViewport.fY - 9)) == XUI_OK);
	COLLECTION_CHECK(pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_COLUMNS && pApp->iComplexEditorSelected == 0);
	pFocus = pApp->pMemberText;
	COLLECTION_CHECK(xuiSetFocusWidget(pApp->pContext, pFocus) == XUI_OK);
	COLLECTION_CHECK(xuiTextEditSetSelection(pFocus, 0, (int)strlen(xuiTextEditGetText(pFocus))) == XUI_OK);
	COLLECTION_CHECK(xuiInputText(pApp->pContext, '|') == XUI_OK);
	COLLECTION_CHECK(xuiDispatchPendingEvents(pApp->pContext) == XUI_OK);
	COLLECTION_CHECK(xuiInputKeyDown(pApp->pContext, XUI_KEY_ENTER, 0) == XUI_OK);
	COLLECTION_CHECK(xuiInputKeyUp(pApp->pContext, XUI_KEY_ENTER, 0) == XUI_OK);
	COLLECTION_CHECK(xuiInputText(pApp->pContext, 'X') == XUI_OK && xuiDispatchPendingEvents(pApp->pContext) == XUI_OK);
	pColumn = xuiTableViewGetColumn(xuiTableGridGetTableView(pApp->pComplexPreviewNode->pWidget), 0);
	COLLECTION_CHECK(pColumn != NULL && strcmp(pColumn->sTitle, "|\nX") == 0);
	__uiDesignMemberAdvancedClick(pApp->pMemberAdvanced, pApp);
	COLLECTION_CHECK(xuiPropertyGridFindProperty(pApp->pComplexEditorDetails, "c13") < 0);
	__uiDesignComplexMemberSelect(pApp->pComplexEditorMembers, 1, pApp);
	COLLECTION_CHECK(xuiPropertyGridFindProperty(pApp->pComplexEditorDetails, "c13") >= 0);
	__uiDesignComplexEditorCancel(NULL, pApp);
	pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iId);
	COLLECTION_CHECK(pNode != NULL && strcmp(sBefore, uiDesignNodeGetProperty(pNode, "data.columns", "")) == 0);
	COLLECTION_CHECK(pApp->pSession->iUndoCount == iUndo);

	COLLECTION_CHECK(__uiDesignComplexEditorOpen(pApp, "data.columns") == XUI_OK);
	i = pApp->iComplexEditorRowCount;
	__uiDesignComplexEditorAddRow(NULL, pApp);
	COLLECTION_CHECK(pApp->iComplexEditorRowCount == i + 1 && pApp->iComplexEditorSelected == i);
	__uiDesignComplexEditorMoveUp(NULL, pApp);
	COLLECTION_CHECK(pApp->iComplexEditorSelected == i - 1);
	__uiDesignComplexEditorDeleteRow(NULL, pApp);
	COLLECTION_CHECK(pApp->iComplexEditorRowCount == i);
	while ( pApp->iComplexEditorRowCount > 0 ) {
		int iPrevious = pApp->iComplexEditorRowCount;
		__uiDesignComplexEditorDeleteRow(NULL, pApp);
		COLLECTION_CHECK(pApp->iComplexEditorRowCount == iPrevious - 1);
	}
	COLLECTION_CHECK(xuiListViewGetItemCount(pApp->pComplexEditorMembers) == 0);
	COLLECTION_CHECK(xuiPropertyGridGetPropertyCount(pApp->pComplexEditorDetails) == 0);
	COLLECTION_CHECK(xuiTableViewGetColumnCount(xuiTableGridGetTableView(pApp->pComplexPreviewNode->pWidget)) == 0);
	__uiDesignComplexEditorCancel(NULL, pApp);
	pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iId);
	COLLECTION_CHECK(strcmp(sBefore, uiDesignNodeGetProperty(pNode, "data.columns", "")) == 0);

	COLLECTION_CHECK(__uiDesignComplexEditorOpen(pApp, "data.columns") == XUI_OK);
	COLLECTION_CHECK(xuiTextEditSetText(pApp->pMemberText, "Committed field") == XUI_OK);
	__uiDesignMemberTextChange(pApp->pMemberText, "Committed field", pApp);
	__uiDesignComplexGridSet(NULL, 0, 1, "177", XUI_TABLE_CELL_TYPE_FLOAT, pApp);
	__uiDesignTableEditorSelect(pApp->arrTableEditorSections[1], pApp);
	COLLECTION_CHECK(pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_ROWS && pApp->arrComplexEditorColumnType[1] == XUI_TABLE_CELL_TYPE_FLOAT);
	__uiDesignComplexGridSet(NULL, 0, 0, "Sample|line\n2", XUI_TABLE_CELL_TYPE_TEXT, pApp);
	__uiDesignTableEditorSelect(pApp->arrTableEditorSections[2], pApp);
	COLLECTION_CHECK(pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_MERGES);
	COLLECTION_CHECK(xuiLayout(pApp->pContext) == XUI_OK);
	xui_widget pTable = uiDesignRegistryTableView(pApp->pComplexPreviewNode);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pTable), tFirst, tLast;
	COLLECTION_CHECK(xuiTableViewGetCellRect(pTable, 0, 0, &tFirst) == XUI_OK);
	COLLECTION_CHECK(xuiTableViewGetCellRect(pTable, 0, 1, &tLast) == XUI_OK);
	int iX1 = (int)(tWorld.fX + tFirst.fX + tFirst.fW * 0.5f);
	int iX2 = (int)(tWorld.fX + tLast.fX + tLast.fW * 0.5f);
	int iY = (int)(tWorld.fY + tFirst.fY + tFirst.fH * 0.5f);
	COLLECTION_CHECK(xuiInputPointerDown(pApp->pContext, iX1, iY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	COLLECTION_CHECK(xuiDispatchPendingEvents(pApp->pContext) == XUI_OK && xuiGetPointerCapture(pApp->pContext) == pApp->pComplexEditorPreview);
	COLLECTION_CHECK(xuiInputPointerMove(pApp->pContext, iX2, iY, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	COLLECTION_CHECK(xuiInputPointerUp(pApp->pContext, iX2, iY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	COLLECTION_CHECK(xuiDispatchPendingEvents(pApp->pContext) == XUI_OK);
	COLLECTION_CHECK(strcmp(uiDesignNodeGetProperty(pNode, "data.merges", ""), "0|0|1|2|true") == 0);
	__uiDesignComplexEditorOk(NULL, pApp);
	COLLECTION_CHECK(pApp->iComplexEditorNodeId == 0);
	COLLECTION_CHECK(pApp->pSession->iUndoCount == iUndo + 1 || pApp->pSession->iUndoCount == UI_DESIGN_HISTORY_LIMIT);
	COLLECTION_CHECK(uiDesignAppExecuteCommand(pApp, UI_DESIGN_COMMAND_EDIT_UNDO) == XUI_OK);
	pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iId);
	COLLECTION_CHECK(strcmp(sBefore, uiDesignNodeGetProperty(pNode, "data.columns", "")) == 0);
	COLLECTION_CHECK(__uiDesignComplexDefaultTableCellType("Text", 1, 1) == XUI_TABLE_CELL_TYPE_TEXT);
	COLLECTION_CHECK(__uiDesignComplexDefaultTableCellType("Type", 2, 1) == XUI_TABLE_CELL_TYPE_TEXT);
	printf("xui_uidesign TableGrid editor passed: columns, advanced fields, typed rows, drag merge, text round-trip, cancel and undo\n");

	int iList;
	COLLECTION_CHECK(uiDesignAppAddNodeAt(pApp, UI_DESIGN_NODE_LISTVIEW, 60, 520, &iList) == XUI_OK);
	COLLECTION_CHECK(uiDesignAppSetNodeRect(pApp, iList, (xui_rect_t){60, 520, 260, 140}) == XUI_OK);
	COLLECTION_CHECK(uiDesignAppSetNodeProperty(pApp, iList, "data.items", "Alpha\nBeta\nGamma") == XUI_OK);
	COLLECTION_CHECK(uiDesignAppSetNodeProperty(pApp, iList, "data.selected", "1") == XUI_OK);
	COLLECTION_CHECK(xuiLayout(pApp->pContext) == XUI_OK);
	pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iList);
	tWorld = xuiWidgetGetWorldRect(pNode->pWidget);
	tFirst = xuiListViewGetItemRect(pNode->pWidget, 1);
	iX1 = (int)(tWorld.fX + tFirst.fX + 20);
	iY = (int)(tWorld.fY + tFirst.fY + tFirst.fH * 0.5f);
	COLLECTION_CHECK(__uiDesignExerciseMemberDoubleClick(pApp, iX1, iY) == XUI_OK);
	COLLECTION_CHECK(pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_LIST && pApp->iComplexEditorSelected == 1);
	COLLECTION_CHECK(xuiCheckBoxGetChecked(pApp->arrMemberChecks[1]));
	COLLECTION_CHECK(xuiTextEditSetText(pApp->pMemberText, "Beta|first\nsecond") == XUI_OK);
	__uiDesignMemberTextChange(pApp->pMemberText, xuiTextEditGetText(pApp->pMemberText), pApp);
	__uiDesignComplexEditorMoveUp(NULL, pApp);
	COLLECTION_CHECK(strcmp(xuiListViewGetItemText(pNode->pWidget, 0), "Beta|first\nsecond") == 0 && xuiListViewIsItemSelected(pNode->pWidget, 0));
	__uiDesignMemberCheckChange(pApp->arrMemberChecks[0], 0, pApp);
	COLLECTION_CHECK(!xuiListViewIsItemEnabled(pNode->pWidget, 0) && !xuiListViewIsItemSelected(pNode->pWidget, 0));
	__uiDesignComplexEditorOk(NULL, pApp);
	COLLECTION_CHECK(pApp->iComplexEditorNodeId == 0);
	char* sSnapshot = NULL;
	ui_design_model_t* pSaved = NULL;
	COLLECTION_CHECK(uiDesignDocumentSaveModel(&pApp->pSession->tModel, &sSnapshot) == XUI_OK);
	int iLoadResult = uiDesignDocumentLoadModel(sSnapshot, &pSaved);
	free(sSnapshot);
	COLLECTION_CHECK(iLoadResult == XUI_OK);
	int bSaved = strcmp(uiDesignNodeGetProperty(uiDesignModelGetNode(pSaved, iList), "data.items", ""),
		uiDesignNodeGetProperty(pNode, "data.items", "")) == 0;
	uiDesignModelDestroy(pSaved);
	free(pSaved);
	COLLECTION_CHECK(bSaved);
	printf("xui_uidesign ListView editor passed: canvas double-click, multiline text, reorder, selection and document round-trip\n");

	int iDock, iChild;
	COLLECTION_CHECK(uiDesignAppAddNodeAt(pApp, UI_DESIGN_NODE_DOCK_PANEL, 410, 340, &iDock) == XUI_OK);
	COLLECTION_CHECK(uiDesignAppSetNodeRect(pApp, iDock, (xui_rect_t){410, 340, 490, 270}) == XUI_OK);
	COLLECTION_CHECK(uiDesignAppSetNodeProperty(pApp, iDock, "data.windows", "Source:fill\nTarget|left|0.3\nFloater|right|0.3") == XUI_OK);
	pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iDock);
	xui_widget pDock = pNode->pWidget;
	COLLECTION_CHECK(xuiDockPanelFloatWindow(pDock, 2, (xui_rect_t){95, 45, 245, 152}) == XUI_OK);
	COLLECTION_CHECK(uiDesignRegistrySaveDockLayout(pNode) == XUI_OK && xuiLayout(pApp->pContext) == XUI_OK);
	COLLECTION_CHECK(uiDesignCanvasGetSlotRect(pApp, pNode, 0, &tFirst) == XUI_OK);
	COLLECTION_CHECK(uiDesignAppAddNodeAt(pApp, UI_DESIGN_NODE_LABEL, tFirst.fX + 14, tFirst.fY + 10, &iChild) == XUI_OK);
	COLLECTION_CHECK(uiDesignModelGetNode(&pApp->pSession->tModel, iChild)->iParentId == iDock);
	COLLECTION_CHECK(xuiLayout(pApp->pContext) == XUI_OK);
	xui_dock_window_info_t tSource = {.iSize = sizeof(tSource)};
	xui_dock_pane_info_t tSourcePane = {.iSize = sizeof(tSourcePane)};
	COLLECTION_CHECK(xuiDockPanelGetWindowInfo(pDock, 0, &tSource) == XUI_OK);
	COLLECTION_CHECK(xuiDockPanelGetPaneInfo(pDock, tSource.iPane, &tSourcePane) == XUI_OK);
	tWorld = xuiWidgetGetWorldRect(pDock);
	COLLECTION_CHECK(__uiDesignExerciseMemberDoubleClick(pApp, (int)(tWorld.fX + tSourcePane.tCaptionRect.fX + 14),
		(int)(tWorld.fY + tSourcePane.tCaptionRect.fY + tSourcePane.tCaptionRect.fH * 0.5f)) == XUI_OK);
	COLLECTION_CHECK(pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_DOCK && pApp->iComplexEditorSelected == 0);
	COLLECTION_CHECK(strstr(pApp->arrComplexEditorMembers[2], "Floating") != NULL);
	COLLECTION_CHECK(xuiTextEditSetText(pApp->pMemberText, "Source|\nUpdated") == XUI_OK);
	__uiDesignMemberTextChange(pApp->pMemberText, xuiTextEditGetText(pApp->pMemberText), pApp);
	COLLECTION_CHECK(strcmp(xuiDockPanelGetWindowTitle(pDock, 0), "Source|\nUpdated") == 0);
	__uiDesignComplexEditorDeleteRow(NULL, pApp);
	COLLECTION_CHECK(pApp->bDockChoosingDestination && pApp->iComplexEditorRowCount == 3);
	COLLECTION_CHECK(xuiComboBoxSetSelected(pApp->pDockMoveDestination, 0) == XUI_OK);
	__uiDesignDockMoveSelect(pApp->pDockMoveDestination, 0, 0, pApp);
	COLLECTION_CHECK(xuiLayout(pApp->pContext) == XUI_OK);
	xui_rect_t tRemove = xuiWidgetGetWorldRect(pApp->pComplexEditorDelete);
	int iRemoveX = (int)(tRemove.fX + tRemove.fW / 2);
	int iRemoveY = (int)(tRemove.fY + tRemove.fH / 2);
	COLLECTION_CHECK(xuiInputPointerDown(pApp->pContext, iRemoveX, iRemoveY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	COLLECTION_CHECK(xuiDispatchPendingEvents(pApp->pContext) == XUI_OK);
	COLLECTION_CHECK(xuiInputPointerUp(pApp->pContext, iRemoveX, iRemoveY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	COLLECTION_CHECK(xuiDispatchPendingEvents(pApp->pContext) == XUI_OK);
	COLLECTION_CHECK(pApp->iComplexEditorRowCount == 2 && xuiDockPanelGetWindowCount(pDock) == 2);
	xui_dock_window_info_t tFloating = {.iSize = sizeof(tFloating)};
	COLLECTION_CHECK(xuiDockPanelGetWindowInfo(pDock, 1, &tFloating) == XUI_OK && tFloating.iState == XUI_DOCK_PANEL_WINDOW_FLOATING);
	ui_design_node_t* pChild = uiDesignModelGetNode(&pApp->pSession->tModel, iChild);
	COLLECTION_CHECK(pChild->iParentId == iDock && xuiWidgetGetParent(pChild->pWidget) == xuiDockPanelGetWindowClient(pDock, 0));
	__uiDesignComplexEditorOk(NULL, pApp);
	COLLECTION_CHECK(pApp->iComplexEditorNodeId == 0);
	printf("xui_uidesign DockPanel editor passed: window library, multiline title, child migration and floating layout preservation\n");
	(void)uiDesignAppSelectNode(pApp, iOldSelection);
	#undef COLLECTION_CHECK
	return XUI_OK;
}

static int __uiDesignExerciseCatalogPreview(ui_design_app_t* pApp, int iId)
{
	ui_design_node_t* pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iId);
	float fWidth, fHeight;
	if ( pNode == NULL || pNode->pWidget == NULL ) return XUI_ERROR;
	switch ( pNode->iType ) {
	case UI_DESIGN_NODE_MENU: {
		xui_widget pMenu = xuiWidgetGetFirstChild(pNode->pWidget);
		const xui_menu_item_t* pMore = xuiMenuGetItem(pMenu, 5);
		if ( pMore == NULL || pMore->pSubmenu == NULL || xuiMenuGetPopupWidget(pMenu) != NULL ||
		     xuiMenuGetItemCount(pMore->pSubmenu) != 2 || xuiMenuGetPopupWidget(pMore->pSubmenu) == NULL )
			return XUI_ERROR;
		break;
	}
	case UI_DESIGN_NODE_COLOR_PICKER:
		if ( xuiColorPickerGetPopupSize(pNode->pWidget, &fWidth, &fHeight) != XUI_OK ||
		     fWidth != 408.0f || fHeight != 260.0f ||
		     uiDesignNodeGetPropertyFloat(pNode, "metrics.popupWidth", 260.0f) != 260.0f )
			return XUI_ERROR;
		break;
	case UI_DESIGN_NODE_DATE_PICKER:
		if ( xuiDatePickerGetPopupSize(pNode->pWidget, &fWidth, &fHeight) != XUI_OK ||
		     fWidth != 324.0f || fHeight != 300.0f ||
		     uiDesignNodeGetPropertyFloat(pNode, "metrics.popupWidth", 280.0f) != 280.0f )
			return XUI_ERROR;
		if ( uiDesignAppSetNodeProperty(pApp, iId, "behavior.mode", "5") != XUI_OK ||
		     xuiDatePickerGetMode(pNode->pWidget) != XUI_DATE_PICKER_MODE_DATETIME_RANGE ||
		     xuiDatePickerGetPopupSize(pNode->pWidget, &fWidth, &fHeight) != XUI_OK ||
		     fWidth != 380.0f || fHeight != 386.0f )
			return XUI_ERROR;
		break;
	default:
		break;
	}
	return XUI_OK;
}

int uiDesignInspectorExerciseCollectionCatalog(ui_design_app_t* pApp)
{
	int i, j, iId, iRet, iCount = 0;
	const ui_design_control_desc_t* pDesc;
	iRet = uiDesignInspectorShowCollectionDemo(pApp);
	if ( iRet != XUI_OK ) return iRet;
	__uiDesignComplexEditorCancel(NULL, pApp);
	iRet = uiDesignInspectorExerciseCollectionEditors(pApp);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < uiDesignRegistryGetCount(); ++i ) {
		pDesc = uiDesignRegistryGetAt(i);
		iId = 0;
		for ( j = 0; j < pDesc->iPropertyCount; ++j ) {
			const ui_design_property_def_t* pDef = &pDesc->pProperties[j];
			if ( pDef->iEditorKind != UI_DESIGN_PROPERTY_COMPLEX ) continue;
			if ( iId == 0 ) {
				iRet = uiDesignAppAddNodeAt(pApp, pDesc->iType, 32, 45, &iId);
				if ( iRet != XUI_OK ) {
					printf("xui_uidesign collection-catalog-create-failed type=%s ret=%d\n", pDesc->sTypeName, iRet);
					return iRet;
				}
				iRet = __uiDesignExerciseCatalogPreview(pApp, iId);
				if ( iRet != XUI_OK ) {
					printf("xui_uidesign collection-catalog-preview-failed type=%s ret=%d\n", pDesc->sTypeName, iRet);
					return iRet;
				}
			}
			iRet = __uiDesignComplexEditorOpen(pApp, pDef->sId);
			if ( iRet != XUI_OK || !pApp->bComplexEditorStructured ||
			     (pApp->bComplexEditorCollection && pApp->iMemberEditor == UI_DESIGN_MEMBER_EDITOR_NONE && pApp->iComplexEditorRowCount > 0 &&
			      xuiPropertyGridGetPropertyCount(pApp->pComplexEditorDetails) != pApp->iComplexEditorColumnCount) ) {
				printf("xui_uidesign collection-catalog-failed type=%s property=%s ret=%d\n", pDesc->sTypeName, pDef->sId, iRet);
				uiDesignInspectorCloseComplexEditor(pApp);
				return XUI_ERROR;
			}
			if ( strcmp(pDef->sId, "data.properties") == 0 && pApp->iComplexEditorColumnCount != 31 ) return XUI_ERROR;
			__uiDesignComplexEditorCancel(NULL, pApp);
			++iCount;
		}
		if ( iId != 0 ) {
			iRet = uiDesignAppDeleteNode(pApp, iId);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	printf("xui_uidesign collection-catalog passed editors=%d\n", iCount);
	return XUI_OK;
}

int uiDesignInspectorExerciseComplexEditors(ui_design_app_t* pApp)
{
	ui_design_node_t* pNode;
	int bButtonStatePatches;
	int bInlineStyles;
	int bCacheStateIds;
	int bLayoutTableRowsConfig;
	int bLayoutTableColumnsConfig;
	int bInputDecorations;
	int bInputMenuTitles;
	int bTextEditFindPreview;
	int bTree;
	int bComboBoxItems;
	int bListViewItems;
	int bCascader;
	int bBreadcrumb;
	int bTagInputTags;
	int bStepBarSteps;
	int bTimelineLayers;
	int bTimelineFrames;
	int bTimelineSpans;
	int bTimelineSelection;
	int bTimelineMenuTitles;
	int bDock;
	int bDockRegions;
	int bDockMenuTitles;
	int bDockTooltips;
	int bSplit;
	int bTabsItems;
	int bAccordionSections;
	int bCanvasCommands;
	int bPopupContent;
	int bTerminalPalette;
	int bTerminalSelection;
	int bTerminalMenuTitles;
	int bCodeEditMarkers;
	int bCodeEditIndicators;
	int bCodeEditDiagnostics;
	int bCodeEditMargins;
	int bCodeEditSelections;
	int bCodeEditFolds;
	int bCodeEditStyles;
	int bCodeEditTokenStyles;
	int bCodeEditMenuTitles;
	int bCodeEditFindPreview;
	int bFlowNodes;
	int bFlowPorts;
	int bFlowNodeConfigs;
	int bFlowEdges;
	int bFlowDiagnostics;
	int bWorkflowNodeTypes;
	int bWorkflowConfigFields;
	int bWorkflowTypePorts;
	int bWorkflowNodes;
	int bWorkflowNodeConfigs;
	int bWorkflowEdges;
	int bWorkflowVariables;
	int bWorkflowDiagnostics;
	int bVirtualJoystickChannels;
	int bInventorySlots;
	int bInventorySelectedSlots;
	int bInventoryCurrentFallback;
	int bRadioGroupOptions;
	int bMsgBoxButtonTitles;
	int bMsgBoxButtons;
	int bMsgTipOffset;
	int bFileFilter;
	int bFileRoots;
	int bFileEntries;
	int bFileButtonTitles;
	int bToastQueue;
	int bColorPickerPalette;
	int bColorPickerHex;
	int bMenuBarItems;
	int bMenuBarMenus;
	int bMenuBarSubmenus;
	int bToolbarItems;
	int bStatusBarItems;
	int bMenuItems;
	int bMenuSubmenus;
	int bChartSeriesList;
	int bChartSeries;
	int bTableViewColumns;
	int bTableViewRows;
	int bTableViewRowStyles;
	int bTableViewStyles;
	int bTableViewMerges;
	int bTableGridColumns;
	int bTableGridRows;
	int bTableGridRowStyles;
	int bTableGridStyles;
	int bTableGridMerges;
	int bTableGridEditorConfigs;
	int bMessageListMessages;
	int bMessageListImportText;
	int bPropertyGridProperties;
	int bSourceEditor;
	char sLayoutTable[16];
	int i;
	int iRet;

	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	snprintf(sLayoutTable, sizeof(sLayoutTable), "%d", XUI_LAYOUT_TABLE);
	sLayoutTable[sizeof(sLayoutTable) - 1] = '\0';
	bButtonStatePatches = 0;
	bInlineStyles = 0;
	bCacheStateIds = 0;
	bLayoutTableRowsConfig = 0;
	bLayoutTableColumnsConfig = 0;
	bInputDecorations = 0;
	bInputMenuTitles = 0;
	bTextEditFindPreview = 0;
	bTree = 0;
	bComboBoxItems = 0;
	bListViewItems = 0;
	bCascader = 0;
	bBreadcrumb = 0;
	bTagInputTags = 0;
	bStepBarSteps = 0;
	bTimelineLayers = 0;
	bTimelineFrames = 0;
	bTimelineSpans = 0;
	bTimelineSelection = 0;
	bTimelineMenuTitles = 0;
	bDock = 0;
	bDockRegions = 0;
	bDockMenuTitles = 0;
	bDockTooltips = 0;
	bSplit = 0;
	bTabsItems = 0;
	bAccordionSections = 0;
	bCanvasCommands = 0;
	bPopupContent = 0;
	bTerminalPalette = 0;
	bTerminalSelection = 0;
	bTerminalMenuTitles = 0;
	bCodeEditMarkers = 0;
	bCodeEditIndicators = 0;
	bCodeEditDiagnostics = 0;
	bCodeEditMargins = 0;
	bCodeEditSelections = 0;
	bCodeEditFolds = 0;
	bCodeEditStyles = 0;
	bCodeEditTokenStyles = 0;
	bCodeEditMenuTitles = 0;
	bCodeEditFindPreview = 0;
	bFlowNodes = 0;
	bFlowPorts = 0;
	bFlowNodeConfigs = 0;
	bFlowEdges = 0;
	bFlowDiagnostics = 0;
	bWorkflowNodeTypes = 0;
	bWorkflowConfigFields = 0;
	bWorkflowTypePorts = 0;
	bWorkflowNodes = 0;
	bWorkflowNodeConfigs = 0;
	bWorkflowEdges = 0;
	bWorkflowVariables = 0;
	bWorkflowDiagnostics = 0;
	bVirtualJoystickChannels = 0;
	bInventorySlots = 0;
	bInventorySelectedSlots = 0;
	bInventoryCurrentFallback = 0;
	bRadioGroupOptions = 0;
	bMsgBoxButtonTitles = 0;
	bMsgBoxButtons = 0;
	bMsgTipOffset = 0;
	bFileFilter = 0;
	bFileRoots = 0;
	bFileEntries = 0;
	bFileButtonTitles = 0;
	bToastQueue = 0;
	bColorPickerPalette = 0;
	bColorPickerHex = 0;
	bMenuBarItems = 0;
	bMenuBarMenus = 0;
	bMenuBarSubmenus = 0;
	bToolbarItems = 0;
	bStatusBarItems = 0;
	bMenuItems = 0;
	bMenuSubmenus = 0;
	bChartSeriesList = 0;
	bChartSeries = 0;
	bTableViewColumns = 0;
	bTableViewRows = 0;
	bTableViewRowStyles = 0;
	bTableViewStyles = 0;
	bTableViewMerges = 0;
	bTableGridColumns = 0;
	bTableGridRows = 0;
	bTableGridRowStyles = 0;
	bTableGridStyles = 0;
	bTableGridMerges = 0;
	bTableGridEditorConfigs = 0;
	bMessageListMessages = 0;
	bMessageListImportText = 0;
	bPropertyGridProperties = 0;
	bSourceEditor = 0;
	for ( i = 0; i < pApp->pSession->tModel.iNodeCount; ++i ) {
		pNode = &pApp->pSession->tModel.arrNodes[i];
		if ( (!bLayoutTableRowsConfig || !bLayoutTableColumnsConfig) && pNode->iType == UI_DESIGN_NODE_WIDGET ) {
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "layout.type", sLayoutTable);
			if ( iRet != XUI_OK ) return iRet;
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "layout.tableRows", "2");
			if ( iRet != XUI_OK ) return iRet;
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "layout.tableColumns", "2");
			if ( iRet != XUI_OK ) return iRet;
			if ( !bLayoutTableRowsConfig ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "layout.tableRowsConfig", "0|Fixed|36|0||1\n1|Fill|0|24||1");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "layout.tableRowsConfig", 1);
				if ( iRet != XUI_OK ) return iRet;
				bLayoutTableRowsConfig = 1;
			}
			if ( !bLayoutTableColumnsConfig ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "layout.tableColumnsConfig", "0|Content|0|80||1\n1|Fill|0|120||2");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "layout.tableColumnsConfig", 1);
				if ( iRet != XUI_OK ) return iRet;
				bLayoutTableColumnsConfig = 1;
			}
		} else if ( (!bButtonStatePatches || !bInlineStyles || !bCacheStateIds) && pNode->iType == UI_DESIGN_NODE_BUTTON ) {
			if ( !bButtonStatePatches ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.statePatches", 1);
				if ( iRet != XUI_OK ) return iRet;
				bButtonStatePatches = 1;
			}
			if ( !bInlineStyles ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "style.inlineProperties", "button.normal_color|color|#D9EAFE|render");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "style.inlineProperties", 1);
				if ( iRet != XUI_OK ) return iRet;
				bInlineStyles = 1;
			}
			if ( !bCacheStateIds ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "cache.policy", "1");
				if ( iRet != XUI_OK ) return iRet;
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "cache.clearOnUpdate", "true");
				if ( iRet != XUI_OK ) return iRet;
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "cache.stateIds", "0|0\n1|1");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "cache.stateIds", 1);
				if ( iRet != XUI_OK ) return iRet;
				bCacheStateIds = 1;
			}
		} else if ( (!bInputDecorations || !bInputMenuTitles) && pNode->iType == UI_DESIGN_NODE_INPUT ) {
			if ( !bInputDecorations ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.decorations",
					"leading|icon|always|22|0|search|||||||#4C596DD2|#2F80ED|#215EAA|#96A0AC\n"
					"trailing|clear|notEmpty|22|0|none|||||||#4C596DD2|#D64856|#A63843|#96A0AC");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.decorations", 1);
				if ( iRet != XUI_OK ) return iRet;
				bInputDecorations = 1;
			}
			if ( !bInputMenuTitles ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.menuTitles", "undo|Undo Text\nselectAll|Select All Text");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.menuTitles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bInputMenuTitles = 1;
			}
		} else if ( !bTextEditFindPreview && pNode->iType == UI_DESIGN_NODE_TEXT_EDIT ) {
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "find.pattern", "Line");
			if ( iRet != XUI_OK ) return iRet;
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "find.replacement", "Row");
			if ( iRet != XUI_OK ) return iRet;
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "find.previewMode", "1");
			if ( iRet != XUI_OK ) return iRet;
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "behavior.findWindow", "1");
			if ( iRet != XUI_OK ) return iRet;
			bTextEditFindPreview = 1;
		} else if ( !bTree && pNode->iType == UI_DESIGN_NODE_TREEVIEW ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.nodes", 1);
			if ( iRet != XUI_OK ) return iRet;
			bTree = 1;
		} else if ( !bComboBoxItems && pNode->iType == UI_DESIGN_NODE_COMBOBOX ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.items", 1);
			if ( iRet != XUI_OK ) return iRet;
			bComboBoxItems = 1;
		} else if ( !bListViewItems && pNode->iType == UI_DESIGN_NODE_LISTVIEW ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.items", 1);
			if ( iRet != XUI_OK ) return iRet;
			bListViewItems = 1;
		} else if ( !bCascader && pNode->iType == UI_DESIGN_NODE_CASCADER ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.items", 1);
			if ( iRet != XUI_OK ) return iRet;
			bCascader = 1;
		} else if ( !bBreadcrumb && pNode->iType == UI_DESIGN_NODE_BREADCRUMB ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.items", 1);
			if ( iRet != XUI_OK ) return iRet;
			bBreadcrumb = 1;
		} else if ( !bTagInputTags && pNode->iType == UI_DESIGN_NODE_TAG_INPUT ) {
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "text.inputText", "gamma");
			if ( iRet != XUI_OK ) return iRet;
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.tags", 0);
			if ( iRet != XUI_OK ) return iRet;
			bTagInputTags = 1;
		} else if ( !bStepBarSteps && pNode->iType == UI_DESIGN_NODE_STEP_BAR ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.steps", 0);
			if ( iRet != XUI_OK ) return iRet;
			bStepBarSteps = 1;
		} else if ( (!bTimelineLayers || !bTimelineFrames || !bTimelineSpans || !bTimelineSelection || !bTimelineMenuTitles) && pNode->iType == UI_DESIGN_NODE_TIMELINE_VIEW ) {
			if ( !bTimelineLayers ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.timelineLayers", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTimelineLayers = 1;
			}
			if ( !bTimelineFrames ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.timelineFrames", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTimelineFrames = 1;
			}
			if ( !bTimelineSpans ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.timelineSpans", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTimelineSpans = 1;
			}
			if ( !bTimelineSelection ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.selection", "Layer 1|24|Layer 1|24|true\nLayer 2|12|Layer 2|12|true");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.selection", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTimelineSelection = 1;
			}
			if ( !bTimelineMenuTitles ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.menuTitles",
					"rename|Rename Track\n"
					"insertKeyframe|Insert Key\n"
					"createSpanFromSelection|Create Span From Selection\n"
					"clearSpan|Clear Span");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.menuTitles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTimelineMenuTitles = 1;
			}
		} else if ( (!bDock || !bDockRegions || !bDockMenuTitles || !bDockTooltips) && pNode->iType == UI_DESIGN_NODE_DOCK_PANEL ) {
			if ( !bDock ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.windows",
					"Document|fill|0|true|true|Document|doc|true|false|document|false|false|80|70|260|180\n"
					"Toolbox|left|0.25|true|true|Toolbox|leftTools|true|false|document|false|false|80|70|260|180\n"
					"Detached Help|none|0|true|true|Detached Help||false|false|document|false|true|90|80|220|140\n"
					"Hidden Log|bottom|0.22|true|true|Hidden Log||false|false|document|true|false|80|70|260|180");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.windows", 1);
				if ( iRet != XUI_OK ) return iRet;
				bDock = 1;
			}
			if ( !bDockRegions ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.regions", "left|portion|0.26\nright|pixel|180\nbottom|portion|0.22");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.regions", 1);
				if ( iRet != XUI_OK ) return iRet;
				bDockRegions = 1;
			}
			if ( !bDockMenuTitles ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.menuTitles",
					"float|Float Window\n"
					"autoHide|Auto Hide Window\n"
					"closeOthers|Close Other Windows\n"
					"closeAll|Close All Windows");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.menuTitles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bDockMenuTitles = 1;
			}
			if ( !bDockTooltips ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.tooltips",
					"close|Close Dock Window\n"
					"autoHide|Auto Hide Dock Window\n"
					"options|Dock Window Options\n"
					"moreTabs|Show Hidden Tabs\n"
					"dock|Dock Window");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.tooltips", 1);
				if ( iRet != XUI_OK ) return iRet;
				bDockTooltips = 1;
			}
		} else if ( !bSplit && pNode->iType == UI_DESIGN_NODE_SPLIT_LAYOUT ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.panes", 1);
			if ( iRet != XUI_OK ) return iRet;
			bSplit = 1;
		} else if ( !bTabsItems && pNode->iType == UI_DESIGN_NODE_TABS ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.items", 1);
			if ( iRet != XUI_OK ) return iRet;
			bTabsItems = 1;
		} else if ( !bAccordionSections && pNode->iType == UI_DESIGN_NODE_ACCORDION ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.sections", 1);
			if ( iRet != XUI_OK ) return iRet;
			bAccordionSections = 1;
		} else if ( !bCanvasCommands && pNode->iType == UI_DESIGN_NODE_CANVAS ) {
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.commands",
				"line||20|20|||180|120||||||||2||#317ED6|\n"
				"triangleFill||70|110|||140|48|210|110|||||||||#CDE9D6|");
			if ( iRet != XUI_OK ) return iRet;
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.commands", 1);
			if ( iRet != XUI_OK ) return iRet;
			bCanvasCommands = 1;
		} else if ( !bPopupContent && pNode->iType == UI_DESIGN_NODE_POPUP ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.content", 1);
			if ( iRet != XUI_OK ) return iRet;
			bPopupContent = 1;
		} else if ( (!bTerminalPalette || !bTerminalSelection || !bTerminalMenuTitles) && pNode->iType == UI_DESIGN_NODE_TERMINAL ) {
			if ( !bTerminalPalette ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.palette", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTerminalPalette = 1;
			}
			if ( !bTerminalSelection ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.findText", "ready");
				if ( iRet != XUI_OK ) return iRet;
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.selection", "1|1|1|5");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.selection", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTerminalSelection = 1;
			}
			if ( !bTerminalMenuTitles ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.menuTitles",
					"copy|Copy Terminal Text\n"
					"clearScreen|Clear Terminal Screen\n"
					"find|Find Terminal Text");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.menuTitles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTerminalMenuTitles = 1;
			}
		} else if ( (!bCodeEditMarkers || !bCodeEditIndicators || !bCodeEditDiagnostics || !bCodeEditMargins || !bCodeEditSelections || !bCodeEditFolds || !bCodeEditStyles || !bCodeEditTokenStyles || !bCodeEditMenuTitles || !bCodeEditFindPreview) && pNode->iType == UI_DESIGN_NODE_CODE_EDIT ) {
			if ( !bCodeEditMarkers ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.markers", 1);
				if ( iRet != XUI_OK ) return iRet;
				bCodeEditMarkers = 1;
			}
			if ( !bCodeEditIndicators ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.indicators", 1);
				if ( iRet != XUI_OK ) return iRet;
				bCodeEditIndicators = 1;
			}
			if ( !bCodeEditDiagnostics ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.diagnostics", 1);
				if ( iRet != XUI_OK ) return iRet;
				bCodeEditDiagnostics = 1;
			}
			if ( !bCodeEditMargins ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.margins",
					"1|change|4|true|false|false\n"
					"2|marker|16|true|true|false\n"
					"3|fold|14|true|true|false\n"
					"4|lineNumber|44|true|false|false\n"
					"5|diagnostic|14|true|true|false");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.margins", 1);
				if ( iRet != XUI_OK ) return iRet;
				bCodeEditMargins = 1;
			}
			if ( !bCodeEditSelections ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.selections", "4|8|-1|\n15|21|-1|inactive");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.selections", 1);
				if ( iRet != XUI_OK ) return iRet;
				bCodeEditSelections = 1;
			}
			if ( !bCodeEditFolds ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.folds", "1|3|0|header");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.folds", 1);
				if ( iRet != XUI_OK ) return iRet;
				bCodeEditFolds = 1;
			}
			if ( !bCodeEditStyles ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.styles",
					"keyword|#1F5FA8|#00000000|true|false|false|false\n"
					"comment|#6B7F95|#00000000|false|true|false|false\n"
					"searchResult|#233246|#FFE08A|false|false|false|false\n"
					"diagnosticError|#D64856|#00000000|false|false|true|false");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.styles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bCodeEditStyles = 1;
			}
			if ( !bCodeEditTokenStyles ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.tokenStyles",
					"keyword|keyword\n"
					"type|type\n"
					"comment|comment\n"
					"error|diagnosticError");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.tokenStyles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bCodeEditTokenStyles = 1;
			}
			if ( !bCodeEditMenuTitles ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.menuTitles",
					"find|Find in Code\n"
					"replace|Replace in Code\n"
					"toggleFold|Toggle Fold Text");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.menuTitles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bCodeEditMenuTitles = 1;
			}
			if ( !bCodeEditFindPreview ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "find.pattern", "return");
				if ( iRet != XUI_OK ) return iRet;
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "find.replacement", "yield");
				if ( iRet != XUI_OK ) return iRet;
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "find.previewMode", "3");
				if ( iRet != XUI_OK ) return iRet;
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "behavior.findWindow", "1");
				if ( iRet != XUI_OK ) return iRet;
				bCodeEditFindPreview = 1;
			}
		} else if ( (!bFlowNodes || !bFlowPorts || !bFlowNodeConfigs || !bFlowEdges || !bFlowDiagnostics) && pNode->iType == UI_DESIGN_NODE_FLOW_GRAPH ) {
			if ( !bFlowNodes ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.nodes", 1);
				if ( iRet != XUI_OK ) return iRet;
				bFlowNodes = 1;
			}
			if ( !bFlowPorts ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.ports", 1);
				if ( iRet != XUI_OK ) return iRet;
				bFlowPorts = 1;
			}
			if ( !bFlowNodeConfigs ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.nodeConfigs", 1);
				if ( iRet != XUI_OK ) return iRet;
				bFlowNodeConfigs = 1;
			}
			if ( !bFlowEdges ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.edges", 1);
				if ( iRet != XUI_OK ) return iRet;
				bFlowEdges = 1;
			}
			if ( !bFlowDiagnostics ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.diagnostics", 1);
				if ( iRet != XUI_OK ) return iRet;
				bFlowDiagnostics = 1;
			}
		} else if ( (!bWorkflowNodeTypes || !bWorkflowConfigFields || !bWorkflowTypePorts || !bWorkflowNodes || !bWorkflowNodeConfigs || !bWorkflowEdges || !bWorkflowVariables || !bWorkflowDiagnostics) && pNode->iType == UI_DESIGN_NODE_WORKFLOW ) {
			if ( !bWorkflowNodeTypes ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.nodeTypes", 1);
				if ( iRet != XUI_OK ) return iRet;
				bWorkflowNodeTypes = 1;
			}
			if ( !bWorkflowConfigFields ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.configFields", 1);
				if ( iRet != XUI_OK ) return iRet;
				bWorkflowConfigFields = 1;
			}
			if ( !bWorkflowTypePorts ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.typePorts", 1);
				if ( iRet != XUI_OK ) return iRet;
				bWorkflowTypePorts = 1;
			}
			if ( !bWorkflowNodes ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.nodes", 1);
				if ( iRet != XUI_OK ) return iRet;
				bWorkflowNodes = 1;
			}
			if ( !bWorkflowNodeConfigs ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.nodeConfigs", 1);
				if ( iRet != XUI_OK ) return iRet;
				bWorkflowNodeConfigs = 1;
			}
			if ( !bWorkflowEdges ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.edges", 1);
				if ( iRet != XUI_OK ) return iRet;
				bWorkflowEdges = 1;
			}
			if ( !bWorkflowVariables ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.variables", "var_prompt|Prompt|string|workflow|user_prompt\nvar_retry|Retry Count|int|workflow|3\nvar_debug|Debug|bool|workflow|true");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.variables", 1);
				if ( iRet != XUI_OK ) return iRet;
				bWorkflowVariables = 1;
			}
			if ( !bWorkflowDiagnostics ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.diagnostics", 0);
				if ( iRet != XUI_OK ) return iRet;
				bWorkflowDiagnostics = 1;
			}
		} else if ( !bVirtualJoystickChannels && pNode->iType == UI_DESIGN_NODE_VIRTUAL_JOYSTICK ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.channels", 1);
			if ( iRet != XUI_OK ) return iRet;
			bVirtualJoystickChannels = 1;
		} else if ( (!bInventorySlots || !bInventorySelectedSlots || !bInventoryCurrentFallback) && pNode->iType == UI_DESIGN_NODE_INVENTORY_GRID ) {
			if ( !bInventorySlots ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.slots", 1);
				if ( iRet != XUI_OK ) return iRet;
				bInventorySlots = 1;
			}
			if ( !bInventorySelectedSlots ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.selectedSlots", 1);
				if ( iRet != XUI_OK ) return iRet;
				bInventorySelectedSlots = 1;
			}
			if ( !bInventoryCurrentFallback ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.current", "2");
				if ( iRet != XUI_OK ) return iRet;
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.selectedSlots", "");
				if ( iRet != XUI_OK ) return iRet;
				bInventoryCurrentFallback = 1;
			}
		} else if ( !bRadioGroupOptions && pNode->iType == UI_DESIGN_NODE_RADIO_GROUP ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.options", 1);
			if ( iRet != XUI_OK ) return iRet;
			bRadioGroupOptions = 1;
		} else if ( (!bMsgBoxButtonTitles || !bMsgBoxButtons) && pNode->iType == UI_DESIGN_NODE_MSG_BOX ) {
			if ( !bMsgBoxButtonTitles ) {
				(void)uiDesignNodeSetProperty(pNode, "behavior.buttons", "1");
				(void)uiDesignNodeSetProperty(pNode, "data.buttonTitles", "ok|Proceed\ncancel|Abort\nyes|Confirm\nno|Decline");
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.buttonTitles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bMsgBoxButtonTitles = 1;
			}
			if ( !bMsgBoxButtons ) {
				(void)uiDesignNodeSetProperty(pNode, "behavior.buttons", "4");
				(void)uiDesignNodeSetProperty(pNode, "metrics.minMessageHeight", "44");
				(void)uiDesignNodeSetProperty(pNode, "metrics.maxWidthRatio", "0.5");
				(void)uiDesignNodeSetProperty(pNode, "data.customButtons", "Deploy|0|primary\nDelete|2|danger\nCancel|1|default");
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.customButtons", 1);
				if ( iRet != XUI_OK ) return iRet;
				bMsgBoxButtons = 1;
			}
		} else if ( !bMsgTipOffset && pNode->iType == UI_DESIGN_NODE_MSG_TIP ) {
			if ( !__uiDesignInspectorValidate(NULL, 0, "metrics.offsetY", "-72", XUI_TABLE_CELL_TYPE_FLOAT, pApp) ) return XUI_ERROR;
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "metrics.offsetY", "-72");
			if ( iRet != XUI_OK ) return iRet;
			bMsgTipOffset = 1;
		} else if ( (!bFileFilter || !bFileRoots || !bFileEntries || !bFileButtonTitles) && pNode->iType == UI_DESIGN_NODE_FILE_DIALOG ) {
			if ( !bFileFilter ) {
				(void)uiDesignNodeSetProperty(pNode, "data.filter", "All Files (*.*)|*.*\nUI Files (*.ui)|*.ui\nScripts (*.c;*.h)|*.c;*.h");
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.filter", 1);
				if ( iRet != XUI_OK ) return iRet;
				bFileFilter = 1;
			}
			if ( !bFileRoots ) {
				(void)uiDesignNodeSetProperty(pNode, "data.roots",
					"Project|D:\\GIT\\xge|true|true\n"
					"Desktop|%USERPROFILE%\\Desktop|false|true\n"
					"Archive|D:\\Archive|false|false");
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.roots", 1);
				if ( iRet != XUI_OK ) return iRet;
				bFileRoots = 1;
			}
			if ( !bFileEntries ) {
				(void)uiDesignNodeSetProperty(pNode, "data.entries",
					"main.c|script|18 KB|Today|true|true\n"
					"assets|folder|Folder|Yesterday|false|true\n"
					"preview.png|image|240 KB|Monday|false|true\n"
					"legacy.tmp|file|1 KB|Old|false|false");
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.entries", 1);
				if ( iRet != XUI_OK ) return iRet;
				bFileEntries = 1;
			}
			if ( !bFileButtonTitles ) {
				(void)uiDesignNodeSetProperty(pNode, "data.buttonTitles",
					"ok|Choose\n"
					"cancel|Dismiss\n"
					"up|Parent\n"
					"refresh|Reload\n"
					"path|Location\n"
					"file|File name\n"
					"type|File type");
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.buttonTitles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bFileButtonTitles = 1;
			}
		} else if ( !bToastQueue && pNode->iType == UI_DESIGN_NODE_TOAST ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.toasts", 1);
			if ( iRet != XUI_OK ) return iRet;
			bToastQueue = 1;
		} else if ( (!bColorPickerPalette || !bColorPickerHex) && pNode->iType == UI_DESIGN_NODE_COLOR_PICKER ) {
			if ( !bColorPickerPalette ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.palette", 0);
				if ( iRet != XUI_OK ) return iRet;
				bColorPickerPalette = 1;
			}
			if ( !bColorPickerHex ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "value.useHex", "true");
				if ( iRet != XUI_OK ) return iRet;
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "value.hex", "#22A8CCB8");
				if ( iRet != XUI_OK ) return iRet;
				bColorPickerHex = 1;
			}
		} else if ( (!bMenuBarItems || !bMenuBarMenus || !bMenuBarSubmenus) && pNode->iType == UI_DESIGN_NODE_MENU_BAR ) {
			if ( !bMenuBarItems ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.items", 1);
				if ( iRet != XUI_OK ) return iRet;
				bMenuBarItems = 1;
			}
			if ( !bMenuBarMenus ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.menus",
					"File|Recent|submenu|true|false|false|false||103|0\n"
					"File|Exit|normal|true|false|false|false||199|0");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.menus", 1);
				if ( iRet != XUI_OK ) return iRet;
				bMenuBarMenus = 1;
			}
			if ( !bMenuBarSubmenus ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.submenus",
					"File|Recent|Project Alpha|normal|true|false|false|false|Ctrl+1|1101|0\n"
					"File|Recent|Project Beta|normal|true|false|false|false|Ctrl+2|1102|0");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.submenus", 1);
				if ( iRet != XUI_OK ) return iRet;
				bMenuBarSubmenus = 1;
			}
		} else if ( !bToolbarItems && pNode->iType == UI_DESIGN_NODE_TOOLBAR ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.items", 1);
			if ( iRet != XUI_OK ) return iRet;
			bToolbarItems = 1;
		} else if ( !bStatusBarItems && pNode->iType == UI_DESIGN_NODE_STATUS_BAR ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.items", 1);
			if ( iRet != XUI_OK ) return iRet;
			bStatusBarItems = 1;
		} else if ( (!bMenuItems || !bMenuSubmenus) && pNode->iType == UI_DESIGN_NODE_MENU ) {
			if ( !bMenuItems ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.items",
					"New|normal|true|false|false|false|Ctrl+N|1|0\n"
					"More|submenu|true|false|false|false||5|0");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.items", 1);
				if ( iRet != XUI_OK ) return iRet;
				bMenuItems = 1;
			}
			if ( !bMenuSubmenus ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.submenus",
					"More|Recent Project|normal|true|false|false|false|Ctrl+R|51|0\n"
					"More|Settings|normal|true|false|false|false||52|0");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.submenus", 1);
				if ( iRet != XUI_OK ) return iRet;
				bMenuSubmenus = 1;
			}
		} else if ( (!bChartSeriesList || !bChartSeries) && pNode->iType == UI_DESIGN_NODE_CHART ) {
			if ( !bChartSeriesList ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.seriesList", 1);
				if ( iRet != XUI_OK ) return iRet;
				bChartSeriesList = 1;
			}
			if ( !bChartSeries ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.series", 1);
				if ( iRet != XUI_OK ) return iRet;
				bChartSeries = 1;
			}
		} else if ( (!bTableViewColumns || !bTableViewRows || !bTableViewRowStyles || !bTableViewStyles || !bTableViewMerges) && pNode->iType == UI_DESIGN_NODE_TABLEVIEW ) {
			if ( !bTableViewColumns ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.columns", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableViewColumns = 1;
			}
			if ( !bTableViewRows ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.rows", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableViewRows = 1;
			}
			if ( !bTableViewRowStyles ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.rowStyles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableViewRowStyles = 1;
			}
			if ( !bTableViewStyles ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.cellStyles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableViewStyles = 1;
			}
			if ( !bTableViewMerges ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.merges", "0|0|1|2|true");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.merges", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableViewMerges = 1;
			}
		} else if ( (!bTableGridColumns || !bTableGridRows || !bTableGridRowStyles || !bTableGridStyles || !bTableGridMerges || !bTableGridEditorConfigs) && pNode->iType == UI_DESIGN_NODE_TABLEGRID ) {
			if ( !bTableGridColumns ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.columns", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableGridColumns = 1;
			}
			if ( !bTableGridRows ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.editorConfigs",
					"-1|1|float||0|1000|1|0\n"
					"-1|0|enum|Small,Medium,Large|||||||||||||||||10,20,30|true,true,false|1|true|20");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.rows", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableGridRows = 1;
			}
			if ( !bTableGridRowStyles ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.rowStyles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableGridRowStyles = 1;
			}
			if ( !bTableGridStyles ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.cellStyles", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableGridStyles = 1;
			}
			if ( !bTableGridMerges ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.merges", "0|0|1|2|true");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.merges", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableGridMerges = 1;
			}
			if ( !bTableGridEditorConfigs ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.editorConfigs",
					"-1|1|float||0|1000|1|0\n"
					"-1|0|enum|Small,Medium,Large|||||||||||||||||10,20,30|true,true,false|1|true|20");
				if ( iRet != XUI_OK ) return iRet;
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.editorConfigs", 1);
				if ( iRet != XUI_OK ) return iRet;
				bTableGridEditorConfigs = 1;
			}
		} else if ( (!bMessageListMessages || !bMessageListImportText) && pNode->iType == UI_DESIGN_NODE_MESSAGE_LIST ) {
			if ( !bMessageListMessages ) {
				iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.messages", 1);
				if ( iRet != XUI_OK ) return iRet;
				bMessageListMessages = 1;
			}
			if ( !bMessageListImportText ) {
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.importText",
					"MESSAGELIST1\nN\t1\t0\tm1\tYou\t09:21\tImported message\nN\t2\t0\tm2\tSystem\t09:22\tImported notice\n");
				if ( iRet != XUI_OK ) return iRet;
				iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.sourceMode", "1");
				if ( iRet != XUI_OK ) return iRet;
				bMessageListImportText = 1;
			}
		} else if ( !bPropertyGridProperties && pNode->iType == UI_DESIGN_NODE_PROPERTY_GRID ) {
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.properties",
				"General|Theme|20|enum|Theme selection|10||general.theme|true|Light,Dark,Blue|||||||||||||||||10,20,30|true,true,false|1|true|20");
			if ( iRet != XUI_OK ) return iRet;
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.properties", 1);
			if ( iRet != XUI_OK ) return iRet;
			bPropertyGridProperties = 1;
		} else if ( !bSourceEditor && pNode->iType == UI_DESIGN_NODE_IMAGE ) {
			iRet = __uiDesignInspectorExerciseOneComplex(pApp, pNode, "data.source", 0);
			if ( iRet != XUI_OK ) return iRet;
			bSourceEditor = 1;
		}
	}
	return (bButtonStatePatches && bInlineStyles && bCacheStateIds && bLayoutTableRowsConfig && bLayoutTableColumnsConfig && bInputDecorations && bInputMenuTitles && bTextEditFindPreview &&
		bTree && bComboBoxItems && bListViewItems && bCascader && bBreadcrumb &&
		bTagInputTags && bStepBarSteps && bTimelineLayers && bTimelineFrames && bTimelineSpans && bTimelineSelection && bTimelineMenuTitles && bDock && bDockRegions && bDockMenuTitles && bDockTooltips && bSplit &&
		bTabsItems && bAccordionSections && bCanvasCommands && bPopupContent && bTerminalPalette && bTerminalSelection && bTerminalMenuTitles &&
		bCodeEditMarkers && bCodeEditIndicators && bCodeEditDiagnostics && bCodeEditMargins && bCodeEditSelections && bCodeEditFolds && bCodeEditStyles && bCodeEditTokenStyles && bCodeEditMenuTitles && bCodeEditFindPreview &&
		bFlowNodes && bFlowPorts && bFlowNodeConfigs && bFlowEdges && bFlowDiagnostics &&
		bWorkflowNodeTypes && bWorkflowConfigFields && bWorkflowTypePorts && bWorkflowNodes && bWorkflowNodeConfigs && bWorkflowEdges &&
		bWorkflowVariables && bWorkflowDiagnostics && bVirtualJoystickChannels &&
		bInventorySlots && bInventorySelectedSlots && bInventoryCurrentFallback && bRadioGroupOptions &&
		bMsgBoxButtonTitles && bMsgBoxButtons && bMsgTipOffset && bFileFilter && bFileRoots && bFileEntries && bFileButtonTitles && bToastQueue && bColorPickerPalette && bColorPickerHex &&
		bMenuBarItems && bMenuBarMenus && bMenuBarSubmenus && bToolbarItems && bStatusBarItems && bMenuItems && bMenuSubmenus &&
		bChartSeriesList && bChartSeries && bTableViewColumns && bTableViewRows && bTableViewRowStyles && bTableViewStyles && bTableViewMerges &&
		bTableGridColumns && bTableGridRows && bTableGridRowStyles && bTableGridStyles && bTableGridMerges && bTableGridEditorConfigs &&
		bMessageListMessages && bMessageListImportText && bPropertyGridProperties && bSourceEditor) ? XUI_OK : XUI_ERROR;
}

static int __uiDesignInspectorExpectedPropertyCount(const ui_design_node_t* pNode)
{
	const ui_design_control_desc_t* pDesc;
	int iCount;

	if ( pNode == NULL ) return 0;
	pDesc = uiDesignRegistryFind(pNode->iType);
	iCount = 2 + 4 + 3;
	iCount += UI_DESIGN_COUNT_OF(g_arrCommonWidgetProperties);
	iCount += UI_DESIGN_COUNT_OF(g_arrLayoutProperties);
	if ( __uiDesignInspectorNodeSupportsFont(pNode->iType) ) {
		iCount += UI_DESIGN_COUNT_OF(g_arrFontProperties);
	}
	if ( (pNode->iType == UI_DESIGN_NODE_CHECKBOX) || (pNode->iType == UI_DESIGN_NODE_RADIO) ) {
		iCount += 1;
	}
	if ( pDesc != NULL ) {
		iCount += pDesc->iPropertyCount;
	}
	return iCount;
}

int uiDesignInspectorExercisePropertyCoverage(ui_design_app_t* pApp)
{
	ui_design_node_t* pNode;
	int iOldSelected;
	int iExpected;
	int iActual;
	int iRet;
	int i;

	if ( (pApp == NULL) || (pApp->pPropertyGrid == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	iOldSelected = pApp->pSession->tModel.iSelectedId;
	for ( i = 0; i < pApp->pSession->tModel.iNodeCount; ++i ) {
		pNode = &pApp->pSession->tModel.arrNodes[i];
		if ( uiDesignRegistryFind(pNode->iType) == NULL ) continue;
		(void)uiDesignModelSetSelected(&pApp->pSession->tModel, pNode->iId);
		iRet = uiDesignInspectorRefresh(pApp);
		if ( iRet != XUI_OK ) return iRet;
		iExpected = __uiDesignInspectorExpectedPropertyCount(pNode);
		iActual = xuiPropertyGridGetPropertyCount(pApp->pPropertyGrid);
		if ( iActual < iExpected ) {
			printf("xui_uidesign exercise-property-coverage-failed type=%s id=%d actual=%d expected=%d capacity=%d\n",
				uiDesignNodeTypeName(pNode->iType), pNode->iId, iActual, iExpected, XUI_PROPERTY_GRID_PROPERTY_CAPACITY);
			(void)uiDesignModelSetSelected(&pApp->pSession->tModel, iOldSelected);
			(void)uiDesignInspectorRefresh(pApp);
			return XUI_ERROR;
		}
	}
	(void)uiDesignModelSetSelected(&pApp->pSession->tModel, iOldSelected);
	return uiDesignInspectorRefresh(pApp);
}

int uiDesignInspectorRefresh(ui_design_app_t* pApp)
{
	int iRet;

	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __uiDesignInspectorRefreshTree(pApp);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __uiDesignInspectorRefreshProperties(pApp);
	if ( iRet != XUI_OK ) return iRet;
	if ( pApp->pInspector != NULL ) {
		(void)xuiWidgetInvalidate(pApp->pInspector, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return XUI_OK;
}

int uiDesignInspectorCreate(ui_design_app_t* pApp)
{
	xui_tree_view_desc_t tTreeDesc;
	xui_property_grid_desc_t tPropDesc;
	xui_menu_desc_t tMenuDesc;
	int iRet;

	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiWidgetCreate(pApp->pContext, &pApp->pInspector);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiWidgetSetLayoutType(pApp->pInspector, XUI_LAYOUT_OVERLAY);
	(void)xuiWidgetSetContentMeasureCallback(pApp->pInspector, __uiDesignInspectorMeasure, pApp);
	(void)xuiWidgetSetLayoutChildrenCallback(pApp->pInspector, __uiDesignInspectorLayoutChildren, pApp);
	memset(&tTreeDesc, 0, sizeof(tTreeDesc));
	tTreeDesc.iSize = sizeof(tTreeDesc);
	tTreeDesc.pFont = pApp->pFont;
	tTreeDesc.fItemHeight = pApp->fFontSize + 12.0f;
	tTreeDesc.fIndent = 18.0f;
	tTreeDesc.fPadding = 8.0f;
	tTreeDesc.fBorderWidth = 1.0f;
	tTreeDesc.iSelectedId = 0;
	tTreeDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_FULL;
	tTreeDesc.iBackgroundColor = XUI_COLOR_RGBA(248, 251, 255, 255);
	tTreeDesc.iBorderColor = XUI_COLOR_RGBA(172, 192, 214, 255);
	tTreeDesc.iSelectedColor = XUI_COLOR_RGBA(49, 126, 214, 255);
	tTreeDesc.iTextColor = XUI_COLOR_RGBA(35, 50, 70, 255);
	iRet = xuiTreeViewCreate(pApp->pContext, &pApp->pTree, &tTreeDesc);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiTreeViewSetSelect(pApp->pTree, __uiDesignInspectorSelectTree, pApp);
	(void)xuiTreeViewSetContextMenu(pApp->pTree, __uiDesignInspectorTreeContext, pApp);
	memset(&tMenuDesc, 0, sizeof(tMenuDesc));
	tMenuDesc.iSize = sizeof(tMenuDesc);
	tMenuDesc.pOwner = pApp->pTree;
	tMenuDesc.pFont = pApp->pFont;
	iRet = xuiMenuCreate(pApp->pContext, &pApp->pTreeContextMenu, &tMenuDesc);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiMenuSetSelect(pApp->pTreeContextMenu, __uiDesignInspectorTreeMenuSelect, pApp);
	memset(&tPropDesc, 0, sizeof(tPropDesc));
	tPropDesc.iSize = sizeof(tPropDesc);
	tPropDesc.pFont = pApp->pFont;
	tPropDesc.fNameWidth = 138.0f;
	tPropDesc.fRowHeight = pApp->fFontSize + 12.0f;
	tPropDesc.fCategoryHeight = pApp->fFontSize + 12.0f;
	tPropDesc.iDescriptionMode = XUI_PROPERTY_GRID_DESCRIPTION_BOTH;
	tPropDesc.fDescriptionPanelHeight = 112.0f;
	tPropDesc.iEditMode = XUI_TABLE_GRID_EDIT_QUICK;
	tPropDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_FULL;
	iRet = xuiPropertyGridCreate(pApp->pContext, &pApp->pPropertyGrid, &tPropDesc);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiPropertyGridSetValidate(pApp->pPropertyGrid, __uiDesignInspectorValidate, pApp);
	(void)xuiPropertyGridSetChange(pApp->pPropertyGrid, __uiDesignInspectorChange, pApp);
	iRet = xuiWidgetAddChild(pApp->pInspector, pApp->pTree);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pApp->pInspector, pApp->pPropertyGrid);
	if ( iRet != XUI_OK ) return iRet;
	return uiDesignInspectorRefresh(pApp);
}
