#include "xui_config.h"
#if XUI_ENABLE_PROPERTY_GRID
#include "xui_internal.h"
#include "xui_numeric_input_internal.h"
#include "xui_table_view_paint.h"
#if defined(_WIN32)
#include "xui_native_accessibility_internal.h"
#endif

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XUI_PROPERTY_GRID_VISIBLE_CATEGORY 1
#define XUI_PROPERTY_GRID_VISIBLE_PROPERTY 2

typedef struct xui_property_grid_editor_owned_t {
	char* arrEnumText[XUI_PROPERTY_GRID_OPTION_CAPACITY];
	uint32_t arrPalette[XUI_COLOR_PICKER_PALETTE_CAPACITY];
	char* sDateFormat;
	char* sActionText;
	char* sFileFilter;
	char* sRangeSeparator;
} xui_property_grid_editor_owned_t;

typedef struct xui_property_grid_data_t {
	xui_widget pWidget;
	xui_widget pTableGrid;
	xui_widget pTableView;
	xui_widget_event_proc onTableKey;
	void* pTableKeyUser;
	xui_accessible_count_proc onTableAccessibleCount;
	xui_accessible_get_proc onTableAccessibleGet;
	xui_accessible_action_proc onTableAccessibleAction;
	xui_internal_accessible_focus_proc onTableAccessibleFocus;
	void* pTableAccessibleUser;
	xui_font pFont;
	xui_table_view_column_t arrColumns[2];
	xui_table_view_row_t arrRows[XUI_PROPERTY_GRID_VISIBLE_CAPACITY];
	xui_property_grid_category_t arrCategories[XUI_PROPERTY_GRID_CATEGORY_CAPACITY];
	xui_property_grid_property_t arrProperties[XUI_PROPERTY_GRID_PROPERTY_CAPACITY];
	xui_property_grid_editor_owned_t arrEditorOwned[XUI_PROPERTY_GRID_PROPERTY_CAPACITY];
	int arrVisibleKind[XUI_PROPERTY_GRID_VISIBLE_CAPACITY];
	int arrVisibleIndex[XUI_PROPERTY_GRID_VISIBLE_CAPACITY];
	int arrAccessibleRows[XUI_PROPERTY_GRID_VISIBLE_CAPACITY]; /* Model slot to visible row + 1. */
	int iCategoryCount;
	int iPropertyCount;
	int iVisibleCount;
	int iSelectedProperty;
	uint64_t iPropertyGeneration;
	int iDescriptionMode;
	float fDescriptionPanelHeight;
	float fNameWidth;
	float fRowHeight;
	float fCategoryHeight;
	xui_rect_t tDescriptionRect;
	xui_property_grid_style_t tStyle;
	xui_property_grid_style_t tPaintStyle;
	uint32_t iPaintStyleHash;
	uint32_t iTableStyleHash;
	int bPaintStyleValid;
	int bPaintDependenciesDirty;
	uint32_t iPreparedOwnerHash;
	int bPaintDependenciesPrepared;
	xui_property_grid_select_proc onSelect;
	void* pSelectUser;
	xui_property_grid_validate_proc onValidate;
	void* pValidateUser;
	xui_property_grid_change_proc onChange;
	void* pChangeUser;
	xui_property_grid_action_proc onAction;
	void* pActionUser;
	xui_property_grid_render_proc onRender;
	void* pRenderUser;
	xui_property_grid_context_proc onContext;
	void* pContextUser;
	int iSelectCount;
	int iToggleCount;
	bool bOwnsPress;
	int iPressedProperty;
	uint64_t iPressedPointerId;
	uint64_t iPressedPropertyGeneration;
	int bColumnSyncPending;
	bool bClearing;
} xui_property_grid_data_t;

/* Typed native snapshot, retained through the callback's physical return.
 * Scalar arguments and caller-owned hit snapshots precede reentrant Hold. */
static int __xuiOwnedInvoke_xuiPropertyGridSetContextMenu(xui_widget widget,xui_property_grid_data_t* data,xui_property_grid_context_proc selected,void* user,int iPart,int iCategory,int iProperty,float fX,float fY)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings)return selected(widget,iPart,iCategory,iProperty,fX,fY,user);
    xui_callback_snapshot_t snapshot={0};
    int status=xuiInternalCallbackSnapshotBeginReported(widget,&data->onContext,&user,&snapshot);
    if(status!=XUI_OK)return status;
    int value=selected(widget,iPart,iCategory,iProperty,fX,fY,user);
    status=value<0 ? value:XUI_OK;
    xerror* first=status!=XUI_OK ? xrtTakeError():NULL;
    int ended=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);
    return ended!=XUI_OK ? ended:value;
}


static xui_property_grid_data_t* __xuiPropertyGridGetData(xui_widget pWidget);
static int __xuiPropertyGridCellBackground(xui_widget, int, int, const xui_table_view_cell_t*, xui_draw_context_t*, xui_rect_t, int, void*);
static int __xuiPropertyGridCellDecorations(xui_widget, int, int, const xui_table_view_cell_t*, xui_draw_context_t*, xui_rect_t, int, void*);
static int __xuiPropertyGridDescriptionModeValid(int iMode);
static int __xuiPropertyGridEditModeValid(int iMode);
static int __xuiPropertyGridScrollbarModeValid(int iMode);
static int __xuiPropertyGridAccessibleEdit(xui_property_grid_data_t*, int, int, const void*);

static int __xuiPropertyGridWidgetAlive(xui_widget pWidget, xui_property_grid_data_t* pData)
{
	return pWidget != NULL && pData != NULL && xuiInternalWidgetIsValid(pWidget) &&
	       xuiWidgetGetTypeData(pWidget) == pData;
}

static int __xuiPropertyGridCanInteract(xui_widget pWidget)
{
	return pWidget != NULL && xuiWidgetGetEffectiveEnabled(pWidget) &&
	       xuiWidgetGetEffectiveVisible(pWidget);
}

static int __xuiPropertyGridFinishCallback(xui_context context, xui_callback_snapshot_t* snapshot,
    int status, int result)
{
    if ( status == XUI_OK && snapshot->pContext != NULL && result < 0 ) status = result;
    status = xuiInternalCallbackSnapshotEnd(snapshot, status);
    if ( status != XUI_OK ) xuiInternalContextRecordFailure(context, status);
    return status;
}

static int __xuiPropertyGridDescriptionHasPanel(int iMode)
{
	return iMode == XUI_PROPERTY_GRID_DESCRIPTION_PANEL ||
	       iMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH;
}

static int __xuiPropertyGridDescriptionHasTooltip(int iMode)
{
	return iMode == XUI_PROPERTY_GRID_DESCRIPTION_TOOLTIP ||
	       iMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH;
}

static int __xuiPropertyGridInvalidateCells(xui_property_grid_data_t* pData)
{
	xui_widget pViewport;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pTableView == NULL ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pData->pTableView,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	pViewport = xuiTableViewGetViewportWidget(pData->pTableView);
	if ( iRet == XUI_OK && pViewport != NULL ) {
		iRet = xuiWidgetInvalidate(pViewport,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return iRet;
}

static void __xuiPropertyGridCancelPress(xui_property_grid_data_t* pData)
{
	if ( pData == NULL ) return;
	pData->bOwnsPress = false;
	pData->iPressedProperty = -1;
	pData->iPressedPointerId = (uint64_t)-1;
}

static int __xuiPropertyGridAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static const struct {
	const char* sName;
	size_t iOffset;
	const char* sTableName;
} __xuiPropertyGridColorProperties[] = {
	{"propertygrid.background.color", offsetof(xui_property_grid_style_t, iBackgroundColor), "tableview.background.color"},
	{"propertygrid.grid.color", offsetof(xui_property_grid_style_t, iGridColor), "tableview.grid.color"},
	{"propertygrid.category.background_color", offsetof(xui_property_grid_style_t, iCategoryBackgroundColor), "tableview.header.color"},
	{"propertygrid.category.hover_color", offsetof(xui_property_grid_style_t, iCategoryHoverColor), "tableview.row.hover_color"},
	{"propertygrid.category.text_color", offsetof(xui_property_grid_style_t, iCategoryTextColor), "tableview.header.text_color"},
	{"propertygrid.category.icon_color", offsetof(xui_property_grid_style_t, iCategoryIconColor), "tableview.header.text_color"},
	{"propertygrid.name.background_color", offsetof(xui_property_grid_style_t, iNameBackgroundColor), "tableview.row.color"},
	{"propertygrid.name.text_color", offsetof(xui_property_grid_style_t, iNameTextColor), "tableview.text.color"},
	{"propertygrid.name.hover_color", offsetof(xui_property_grid_style_t, iNameHoverColor), "tableview.row.hover_color"},
	{"propertygrid.value.background_color", offsetof(xui_property_grid_style_t, iValueBackgroundColor), "tableview.row.color"},
	{"propertygrid.value.text_color", offsetof(xui_property_grid_style_t, iValueTextColor), "tableview.text.color"},
	{"propertygrid.selected.color", offsetof(xui_property_grid_style_t, iSelectedColor), "tableview.row.selected_color"},
	{"propertygrid.readonly.text_color", offsetof(xui_property_grid_style_t, iReadonlyTextColor), "tableview.text.disabled_color"},
	{"propertygrid.invalid.color", offsetof(xui_property_grid_style_t, iInvalidColor), "tableview.cell.invalid_color"},
	{"propertygrid.dirty.color", offsetof(xui_property_grid_style_t, iDirtyColor), "tableview.cell.dirty_color"}
};

static const xui_property_grid_style_t* __xuiPropertyGridColors(xui_property_grid_data_t* pData)
{
	xui_style_property_t tProperty;
	uint32_t iHash = xuiWidgetGetStyleHash(pData->pWidget);
	uint32_t iTableHash = xuiWidgetGetStyleHash(pData->pTableView);
	size_t i;
	if ( pData->bPaintStyleValid && pData->iPaintStyleHash == iHash && pData->iTableStyleHash == iTableHash ) return &pData->tPaintStyle;
	pData->tPaintStyle = pData->tStyle;
	for ( i = 0; i < sizeof(__xuiPropertyGridColorProperties) / sizeof(__xuiPropertyGridColorProperties[0]); ++i ) {
		uint32_t* pColor = (uint32_t*)((char*)&pData->tPaintStyle + __xuiPropertyGridColorProperties[i].iOffset);
		if ( xuiWidgetGetResolvedStyleProperty(pData->pTableView, __xuiPropertyGridColorProperties[i].sTableName, &tProperty) == XUI_OK &&
		     tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) *pColor = tProperty.tValue.iColor;
		if ( xuiWidgetGetResolvedStyleProperty(pData->pWidget, __xuiPropertyGridColorProperties[i].sName, &tProperty) == XUI_OK &&
		     tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) {
			*pColor = tProperty.tValue.iColor;
		}
		/* Local child overrides remain explicit; role colors beat shared table themes. */
		if ( xuiWidgetGetInlineStyleProperty(pData->pTableView, __xuiPropertyGridColorProperties[i].sTableName, &tProperty) == XUI_OK &&
		     xuiWidgetGetResolvedStyleProperty(pData->pTableView, __xuiPropertyGridColorProperties[i].sTableName, &tProperty) == XUI_OK &&
		     tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) *pColor = tProperty.tValue.iColor;
	}
	pData->iPaintStyleHash = iHash;
	pData->iTableStyleHash = iTableHash;
	pData->bPaintStyleValid = 1;
	pData->bPaintDependenciesDirty = 1;
	return &pData->tPaintStyle;
}

static int __xuiPropertyGridPreparePaint(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	xui_table_view_paint_adapter_t tAdapter = {0};
	uint32_t iHash = xuiWidgetGetStyleHash(pWidget);
	int iRet;
	if ( pData == NULL || pData->pTableGrid == NULL || pData->pTableView == NULL ) return XUI_OK;
	if ( !pData->bPaintDependenciesPrepared || pData->iPreparedOwnerHash != iHash ) {
		iRet = xuiWidgetResolveStyle(pData->pTableGrid);
		if ( iRet == XUI_OK ) iRet = xuiWidgetResolveStyle(pData->pTableView);
		if ( iRet != XUI_OK ) return iRet;
		pData->iPreparedOwnerHash = iHash;
		pData->bPaintDependenciesPrepared = 1;
	}
	(void)__xuiPropertyGridColors(pData);
	if ( !pData->bPaintDependenciesDirty ) return XUI_OK;
	tAdapter.bHasBackground = 1;
	tAdapter.iBackgroundColor = pData->tPaintStyle.iBackgroundColor;
	tAdapter.bHasGrid = 1;
	tAdapter.iGridColor = pData->tPaintStyle.iGridColor;
	tAdapter.bCellColorsPresent = 1;
	tAdapter.onCellBackground = __xuiPropertyGridCellBackground;
	tAdapter.onCellDecorations = __xuiPropertyGridCellDecorations;
	tAdapter.pUser = pData;
	iRet = xuiInternalTableViewSetPaintAdapter(pData->pTableView, &tAdapter);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	(void)xuiWidgetInvalidate(pData->pTableView, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	(void)xuiWidgetInvalidate(xuiTableViewGetViewportWidget(pData->pTableView), XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	pData->bPaintDependenciesDirty = 0;
	return XUI_OK;
}

static void __xuiPropertyGridRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	xui_style_property_info_t tInfo;
	size_t i;
	for ( i = 0; i < sizeof(__xuiPropertyGridColorProperties) / sizeof(__xuiPropertyGridColorProperties[0]); ++i ) {
		if ( xuiStyleFindProperty(pContext, __xuiPropertyGridColorProperties[i].sName) != 0 ) continue;
		memset(&tInfo, 0, sizeof(tInfo));
		tInfo.iSize = sizeof(tInfo);
		tInfo.sName = __xuiPropertyGridColorProperties[i].sName;
		tInfo.pWidgetType = pType;
		tInfo.iValueType = XUI_STYLE_VALUE_COLOR;
		tInfo.iDirtyFlags = XUI_STYLE_DIRTY_DEFAULT;
		tInfo.iFlags = XUI_STYLE_PROPERTY_INHERITED;
		(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
	}
}

static float __xuiPropertyGridMax(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static float __xuiPropertyGridMin(float fA, float fB)
{
	return (fA < fB) ? fA : fB;
}

static int __xuiPropertyGridMetricValid(float fValue)
{
	return isfinite(fValue) && fValue >= 0.0f && fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiPropertyGridGeometryValid(float fRowHeight, float fCategoryHeight,
	float fDescriptionPanelHeight)
{
	double fContentHeight;

	if ( !__xuiPropertyGridMetricValid(fRowHeight) ||
	     !__xuiPropertyGridMetricValid(fCategoryHeight) ||
	     !__xuiPropertyGridMetricValid(fDescriptionPanelHeight) ) return 0;
	fContentHeight = (double)fRowHeight * (double)XUI_PROPERTY_GRID_PROPERTY_CAPACITY +
		(double)fCategoryHeight * (double)XUI_PROPERTY_GRID_CATEGORY_CAPACITY +
		(double)fDescriptionPanelHeight;
	return fContentHeight <= (double)XUI_LAYOUT_UNBOUNDED;
}

static int __xuiPropertyGridFloatSame(float fA, float fB)
{
	float fDelta = fA - fB;
	if ( fDelta < 0.0f ) fDelta = -fDelta;
	return fDelta < 0.01f;
}

static int __xuiPropertyGridCopyOwnedText(char** ppText, const char* sText)
{
	char* sCopy;

	if ( ppText == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppText = NULL;
	if ( sText == NULL ) return XUI_OK;
	sCopy = xrtStrDup(sText);
	if ( sCopy == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	*ppText = sCopy;
	return XUI_OK;
}

static void __xuiPropertyGridFreeOwnedEditor(xui_property_grid_editor_owned_t* pOwned)
{
	int i;

	if ( pOwned == NULL ) return;
	for ( i = 0; i < XUI_PROPERTY_GRID_OPTION_CAPACITY; i++ ) {
		xrtFree(pOwned->arrEnumText[i]);
	}
	xrtFree(pOwned->sDateFormat);
	xrtFree(pOwned->sActionText);
	xrtFree(pOwned->sFileFilter);
	xrtFree(pOwned->sRangeSeparator);
	memset(pOwned, 0, sizeof(*pOwned));
}

static int __xuiPropertyGridCopyOwnedEditor(xui_property_grid_editor_owned_t* pOwned,
	const xui_table_grid_editor_config_t* pConfig, int iEnumCount)
{
	const char* sText;
	int i;
	int iRet;

	if ( pOwned == NULL || pConfig == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pOwned, 0, sizeof(*pOwned));
	for ( i = 0; i < iEnumCount; i++ ) {
		sText = NULL;
		if ( pConfig->arrEnumItemData != NULL ) sText = pConfig->arrEnumItemData[i].sText;
		if ( sText == NULL && pConfig->arrEnumItems != NULL ) sText = pConfig->arrEnumItems[i];
		iRet = __xuiPropertyGridCopyOwnedText(&pOwned->arrEnumText[i], sText);
		if ( iRet != XUI_OK ) goto fail;
	}
	if ( pConfig->iPaletteCount > 0 ) {
		memcpy(pOwned->arrPalette, pConfig->arrPalette,
			sizeof(*pOwned->arrPalette) * (size_t)pConfig->iPaletteCount);
	}
	iRet = __xuiPropertyGridCopyOwnedText(&pOwned->sDateFormat, pConfig->sDateFormat);
	if ( iRet == XUI_OK ) iRet = __xuiPropertyGridCopyOwnedText(&pOwned->sActionText, pConfig->sActionText);
	if ( iRet == XUI_OK ) iRet = __xuiPropertyGridCopyOwnedText(&pOwned->sFileFilter, pConfig->sFileFilter);
	if ( iRet == XUI_OK ) iRet = __xuiPropertyGridCopyOwnedText(&pOwned->sRangeSeparator, pConfig->sRangeSeparator);
	if ( iRet == XUI_OK ) return XUI_OK;

fail:
	__xuiPropertyGridFreeOwnedEditor(pOwned);
	return iRet;
}

static void __xuiPropertyGridFreeOwnedEditors(xui_property_grid_data_t* pData, int iCount)
{
	for ( int i = 0; i < iCount; i++ ) {
		__xuiPropertyGridFreeOwnedEditor(&pData->arrEditorOwned[i]);
	}
}

static void __xuiPropertyGridCopy(char* sDst, int iDstSize, const char* sSrc)
{
	if ( (sDst == NULL) || (iDstSize <= 0) ) return;
	(void)xuiInternalUtf8CopyGraphemes(sDst, (size_t)iDstSize, sSrc);
}

static int __xuiPropertyGridTextSpanEqualNoCase(const char* sText, size_t iLength,
	const char* sExpected)
{
	size_t i;

	if ( sText == NULL || sExpected == NULL || strlen(sExpected) != iLength ) return 0;
	for ( i = 0; i < iLength; i++ ) {
		unsigned char a = (unsigned char)sText[i];
		unsigned char b = (unsigned char)sExpected[i];
		if ( a >= 'A' && a <= 'Z' ) a = (unsigned char)(a - 'A' + 'a');
		if ( b >= 'A' && b <= 'Z' ) b = (unsigned char)(b - 'A' + 'a');
		if ( a != b ) return 0;
	}
	return 1;
}

static int __xuiPropertyGridParseBool(const char* sText, int* pValue)
{
	const char* sEnd;
	size_t iLength;

	if ( sText == NULL || pValue == NULL ) return 0;
	while ( *sText == ' ' || *sText == '\t' || *sText == '\r' || *sText == '\n' ) sText++;
	sEnd = sText + strlen(sText);
	while ( sEnd > sText &&
	       (sEnd[-1] == ' ' || sEnd[-1] == '\t' || sEnd[-1] == '\r' || sEnd[-1] == '\n') ) sEnd--;
	iLength = (size_t)(sEnd - sText);
	if ( (iLength == 1u && sText[0] == '1') ||
	     __xuiPropertyGridTextSpanEqualNoCase(sText, iLength, "true") ||
	     __xuiPropertyGridTextSpanEqualNoCase(sText, iLength, "yes") ||
	     __xuiPropertyGridTextSpanEqualNoCase(sText, iLength, "on") ||
	     __xuiPropertyGridTextSpanEqualNoCase(sText, iLength, "enabled") ||
	     __xuiPropertyGridTextSpanEqualNoCase(sText, iLength, "checked") ) {
		*pValue = 1;
		return 1;
	}
	if ( (iLength == 1u && sText[0] == '0') ||
	     __xuiPropertyGridTextSpanEqualNoCase(sText, iLength, "false") ||
	     __xuiPropertyGridTextSpanEqualNoCase(sText, iLength, "no") ||
	     __xuiPropertyGridTextSpanEqualNoCase(sText, iLength, "off") ||
	     __xuiPropertyGridTextSpanEqualNoCase(sText, iLength, "disabled") ||
	     __xuiPropertyGridTextSpanEqualNoCase(sText, iLength, "unchecked") ) {
		*pValue = 0;
		return 1;
	}
	return 0;
}

static int __xuiPropertyGridParseInt(const char* sText, int* pValue)
{
	char* sEnd;
	long iValue;

	if ( sText == NULL || pValue == NULL ) return 0;
	errno = 0;
	sEnd = NULL;
	iValue = strtol(sText, &sEnd, 10);
	if ( sEnd == sText || errno == ERANGE || iValue < INT_MIN || iValue > INT_MAX ) return 0;
	while ( *sEnd == ' ' || *sEnd == '\t' || *sEnd == '\r' || *sEnd == '\n' ) sEnd++;
	if ( *sEnd != '\0' ) return 0;
	*pValue = (int)iValue;
	return 1;
}

static int __xuiPropertyGridParseFloat(const char* sText, float* pValue)
{
	char* sEnd;
	float fValue;

	if ( sText == NULL || pValue == NULL ) return 0;
	errno = 0;
	sEnd = NULL;
	fValue = strtof(sText, &sEnd);
	if ( sEnd == sText || errno == ERANGE || !isfinite(fValue) ) return 0;
	while ( *sEnd == ' ' || *sEnd == '\t' || *sEnd == '\r' || *sEnd == '\n' ) sEnd++;
	if ( *sEnd != '\0' ) return 0;
	*pValue = fValue;
	return 1;
}

static int __xuiPropertyGridHexValue(int c)
{
	if ( c >= '0' && c <= '9' ) return c - '0';
	if ( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
	if ( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
	return -1;
}

static int __xuiPropertyGridParseColor(const char* sText, uint32_t* pColor)
{
	int iLen;
	int i;
	int v;
	uint32_t iValue;
	unsigned char r;
	unsigned char g;
	unsigned char b;
	unsigned char a;

	if ( (sText == NULL) || (pColor == NULL) ) {
		return 0;
	}
	while ( (*sText == ' ') || (*sText == '\t') ) {
		sText++;
	}
	if ( *sText == '#' ) {
		sText++;
	}
	iLen = 0;
	while ( sText[iLen] != '\0' && sText[iLen] != ' ' && sText[iLen] != '\t' ) {
		iLen++;
	}
	if ( (iLen != 6) && (iLen != 8) ) {
		return 0;
	}
	iValue = 0;
	for ( i = 0; i < iLen; i++ ) {
		v = __xuiPropertyGridHexValue((unsigned char)sText[i]);
		if ( v < 0 ) return 0;
		iValue = (iValue << 4) | (uint32_t)v;
	}
	sText += iLen;
	while ( (*sText == ' ') || (*sText == '\t') ) sText++;
	if ( *sText != '\0' ) return 0;
	if ( iLen == 6 ) {
		r = (unsigned char)((iValue >> 16) & 0xffu);
		g = (unsigned char)((iValue >> 8) & 0xffu);
		b = (unsigned char)(iValue & 0xffu);
		a = 255;
	} else {
		r = (unsigned char)((iValue >> 24) & 0xffu);
		g = (unsigned char)((iValue >> 16) & 0xffu);
		b = (unsigned char)((iValue >> 8) & 0xffu);
		a = (unsigned char)(iValue & 0xffu);
	}
	*pColor = XUI_COLOR_RGBA(r, g, b, a);
	return 1;
}

static void __xuiPropertyGridFormatColor(uint32_t iColor, char* sValue, int iCapacity)
{
	unsigned int r;
	unsigned int g;
	unsigned int b;
	unsigned int a;

	if ( (sValue == NULL) || (iCapacity <= 0) ) {
		return;
	}
	r = (iColor >> 24) & 0xffu;
	g = (iColor >> 16) & 0xffu;
	b = (iColor >> 8) & 0xffu;
	a = iColor & 0xffu;
	if ( a == 255 ) {
		snprintf(sValue, (size_t)iCapacity, "#%02X%02X%02X", r, g, b);
	} else {
		snprintf(sValue, (size_t)iCapacity, "#%02X%02X%02X%02X", r, g, b, a);
	}
	sValue[iCapacity - 1] = '\0';
}

static int __xuiPropertyGridDescValid(const xui_property_grid_desc_t* pDesc)
{
	float fRowHeight;
	float fCategoryHeight;
	float fDescriptionPanelHeight;

	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( !__xuiPropertyGridMetricValid(pDesc->fNameWidth) ||
	     !__xuiPropertyGridMetricValid(pDesc->fRowHeight) ||
	     !__xuiPropertyGridMetricValid(pDesc->fCategoryHeight) ||
	     !__xuiPropertyGridMetricValid(pDesc->fDescriptionPanelHeight) ||
	     (pDesc->fNameWidth > 0.0f && pDesc->fNameWidth <= 20.0f) ||
	     (pDesc->fRowHeight > 0.0f && pDesc->fRowHeight <= 8.0f) ||
	     (pDesc->fCategoryHeight > 0.0f && pDesc->fCategoryHeight <= 8.0f) ||
	     !__xuiPropertyGridDescriptionModeValid(pDesc->iDescriptionMode) ||
	     !__xuiPropertyGridEditModeValid(pDesc->iEditMode) ||
	     !__xuiPropertyGridScrollbarModeValid(pDesc->iScrollbarMode) ) {
		return 0;
	}
	fRowHeight = pDesc->fRowHeight > 0.0f ? pDesc->fRowHeight : 24.0f;
	fCategoryHeight = pDesc->fCategoryHeight > 0.0f ? pDesc->fCategoryHeight : 26.0f;
	fDescriptionPanelHeight =
		(pDesc->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_PANEL ||
		 pDesc->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH) ?
		pDesc->fDescriptionPanelHeight : 0.0f;
	if ( !__xuiPropertyGridGeometryValid(fRowHeight, fCategoryHeight,
	     fDescriptionPanelHeight) ) return 0;
	return 1;
}

static int __xuiPropertyGridDescriptionModeValid(int iMode)
{
	return (iMode == XUI_PROPERTY_GRID_DESCRIPTION_NONE) ||
	       (iMode == XUI_PROPERTY_GRID_DESCRIPTION_TOOLTIP) ||
	       (iMode == XUI_PROPERTY_GRID_DESCRIPTION_PANEL) ||
	       (iMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH);
}

static int __xuiPropertyGridEditModeValid(int iMode)
{
	return (iMode == XUI_TABLE_GRID_EDIT_DISPLAY) ||
	       (iMode == XUI_TABLE_GRID_EDIT_QUICK) ||
	       (iMode == XUI_TABLE_GRID_EDIT_IMMEDIATE);
}

static int __xuiPropertyGridScrollbarModeValid(int iMode)
{
	return (iMode == XUI_SCROLLBAR_MODE_FULL) || (iMode == XUI_SCROLLBAR_MODE_COMPACT);
}

static int __xuiPropertyGridEditorConfigValid(const xui_table_grid_editor_config_t* pConfig)
{
	if ( pConfig == NULL ) return 1;
	if ( pConfig->iEnumItemCount < 0 || pConfig->iPaletteCount < 0 ||
	     pConfig->iEnumItemCount > XUI_PROPERTY_GRID_OPTION_CAPACITY ||
	     pConfig->iPaletteCount > XUI_COLOR_PICKER_PALETTE_CAPACITY ||
	     !isfinite(pConfig->fMin) || !isfinite(pConfig->fMax) ||
	     !isfinite(pConfig->fStep) || pConfig->fStep < 0.0f ||
	     pConfig->iPrecision < -1 || pConfig->iPrecision > 9 ) return 0;
	if ( pConfig->iEnumItemCount > 0 && pConfig->arrEnumItems == NULL &&
	     pConfig->arrEnumItemData == NULL ) return 0;
	if ( pConfig->bEnumUseValue && pConfig->iEnumItemCount > 0 &&
	     pConfig->arrEnumItemData == NULL ) return 0;
	if ( !pConfig->bEnumUseValue && pConfig->iEnumItemCount > 0 &&
	     (pConfig->iEnumSelected < -1 || pConfig->iEnumSelected >= pConfig->iEnumItemCount) ) return 0;
	if ( pConfig->iPaletteCount > 0 && pConfig->arrPalette == NULL ) return 0;
	if ( pConfig->fMin != pConfig->fMax && pConfig->fMin > pConfig->fMax ) return 0;
	if ( pConfig->tDefaultRangeSpan < 0 ) return 0;
	if ( pConfig->bDateHasMin && pConfig->bDateHasMax &&
	     pConfig->tDateMin > pConfig->tDateMax ) return 0;
	if ( pConfig->bDateModeSet &&
	     (pConfig->iDateMode < XUI_DATE_PICKER_MODE_DATE ||
	      pConfig->iDateMode > XUI_DATE_PICKER_MODE_DATETIME_RANGE) ) return 0;
	return 1;
}

static int __xuiPropertyGridEnumMissingValue(const xui_table_grid_editor_config_t* pConfig)
{
	int iCandidate;
	int i;
	int bFound;

	if ( pConfig == NULL || pConfig->arrEnumItemData == NULL ) return INT_MIN;
	iCandidate = INT_MIN;
	do {
		bFound = 0;
		for ( i = 0; i < pConfig->iEnumItemCount; i++ ) {
			if ( pConfig->arrEnumItemData[i].iValue == iCandidate ) {
				bFound = 1;
				if ( iCandidate < INT_MAX ) iCandidate++;
				break;
			}
		}
	} while ( bFound && iCandidate < INT_MAX );
	return iCandidate;
}

static int __xuiPropertyGridValidCategory(const xui_property_grid_data_t* pData, int iCategory)
{
	return (pData != NULL) && (iCategory >= 0) && (iCategory < pData->iCategoryCount);
}

static int __xuiPropertyGridValidProperty(const xui_property_grid_data_t* pData, int iProperty)
{
	return (pData != NULL) && (iProperty >= 0) && (iProperty < pData->iPropertyCount);
}

static int __xuiPropertyGridVisiblePropertyRow(const xui_property_grid_data_t* pData, int iProperty)
{
	int i;

	if ( pData == NULL ) {
		return -1;
	}
	for ( i = 0; i < pData->iVisibleCount; i++ ) {
		if ( (pData->arrVisibleKind[i] == XUI_PROPERTY_GRID_VISIBLE_PROPERTY) &&
		     (pData->arrVisibleIndex[i] == iProperty) ) {
			return i;
		}
	}
	return -1;
}

static int __xuiPropertyGridVisibleRowProperty(const xui_property_grid_data_t* pData, int iRow)
{
	if ( (pData == NULL) || (iRow < 0) || (iRow >= pData->iVisibleCount) ) {
		return -1;
	}
	return (pData->arrVisibleKind[iRow] == XUI_PROPERTY_GRID_VISIBLE_PROPERTY) ? pData->arrVisibleIndex[iRow] : -1;
}

static int __xuiPropertyGridVisibleRowCategory(const xui_property_grid_data_t* pData, int iRow)
{
	if ( (pData == NULL) || (iRow < 0) || (iRow >= pData->iVisibleCount) ) {
		return -1;
	}
	return (pData->arrVisibleKind[iRow] == XUI_PROPERTY_GRID_VISIBLE_CATEGORY) ? pData->arrVisibleIndex[iRow] : -1;
}

static int __xuiPropertyGridPropertyDirty(const xui_property_grid_property_t* pProp)
{
	if ( pProp == NULL ) {
		return 0;
	}
	if ( (pProp->iFlags & XUI_PROPERTY_FLAG_DIRTY) != 0 ) {
		return 1;
	}
	return (pProp->bAutoDirty != 0) &&
	       (pProp->sDefaultValue[0] != '\0') &&
	       (strcmp(pProp->sValue, pProp->sDefaultValue) != 0);
}

static void __xuiPropertyGridDefaultStyle(xui_property_grid_style_t* pStyle)
{
	if ( pStyle == NULL ) {
		return;
	}
	memset(pStyle, 0, sizeof(*pStyle));
	pStyle->iBackgroundColor = XUI_COLOR_RGBA(248, 250, 253, 255);
	pStyle->iGridColor = XUI_COLOR_RGBA(184, 211, 232, 255);
	pStyle->iCategoryBackgroundColor = XUI_COLOR_RGBA(218, 235, 249, 255);
	pStyle->iCategoryHoverColor = XUI_COLOR_RGBA(203, 226, 245, 255);
	pStyle->iCategoryTextColor = XUI_COLOR_RGBA(40, 84, 126, 255);
	pStyle->iCategoryIconColor = XUI_COLOR_RGBA(48, 122, 190, 255);
	pStyle->iNameBackgroundColor = XUI_COLOR_RGBA(235, 242, 249, 255);
	pStyle->iNameTextColor = XUI_COLOR_RGBA(58, 77, 96, 255);
	pStyle->iNameHoverColor = XUI_COLOR_RGBA(225, 236, 246, 255);
	pStyle->iValueBackgroundColor = XUI_COLOR_RGBA(248, 250, 253, 255);
	pStyle->iValueTextColor = XUI_COLOR_RGBA(42, 52, 66, 255);
	pStyle->iSelectedColor = XUI_COLOR_RGBA(190, 219, 242, 255);
	pStyle->iReadonlyTextColor = XUI_COLOR_RGBA(116, 128, 142, 255);
	pStyle->iInvalidColor = XUI_COLOR_RGBA(220, 64, 64, 230);
	pStyle->iDirtyColor = XUI_COLOR_RGBA(240, 166, 52, 230);
}

static void __xuiPropertyGridApplyDesc(xui_property_grid_data_t* pData, const xui_property_grid_desc_t* pDesc)
{
	xui_property_grid_style_t tDefaultStyle;

	__xuiPropertyGridDefaultStyle(&tDefaultStyle);
	pData->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
	pData->fNameWidth = 150.0f;
	pData->fRowHeight = 24.0f;
	pData->fCategoryHeight = 26.0f;
	pData->iDescriptionMode = XUI_PROPERTY_GRID_DESCRIPTION_TOOLTIP;
	pData->fDescriptionPanelHeight = 0.0f;
	pData->tStyle = tDefaultStyle;
	if ( pDesc == NULL ) {
		return;
	}
	if ( pDesc->fNameWidth > 20.0f ) pData->fNameWidth = pDesc->fNameWidth;
	if ( pDesc->fRowHeight > 8.0f ) pData->fRowHeight = pDesc->fRowHeight;
	if ( pDesc->fCategoryHeight > 8.0f ) pData->fCategoryHeight = pDesc->fCategoryHeight;
	if ( __xuiPropertyGridDescriptionModeValid(pDesc->iDescriptionMode) ) pData->iDescriptionMode = pDesc->iDescriptionMode;
	if ( pDesc->fDescriptionPanelHeight > 0.0f ) pData->fDescriptionPanelHeight = pDesc->fDescriptionPanelHeight;
	if ( pDesc->iSize >= sizeof(*pDesc) ) {
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iBackgroundColor) != 0 ) pData->tStyle.iBackgroundColor = pDesc->tStyle.iBackgroundColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iGridColor) != 0 ) pData->tStyle.iGridColor = pDesc->tStyle.iGridColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iCategoryBackgroundColor) != 0 ) pData->tStyle.iCategoryBackgroundColor = pDesc->tStyle.iCategoryBackgroundColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iCategoryHoverColor) != 0 ) pData->tStyle.iCategoryHoverColor = pDesc->tStyle.iCategoryHoverColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iCategoryTextColor) != 0 ) pData->tStyle.iCategoryTextColor = pDesc->tStyle.iCategoryTextColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iCategoryIconColor) != 0 ) pData->tStyle.iCategoryIconColor = pDesc->tStyle.iCategoryIconColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iNameBackgroundColor) != 0 ) pData->tStyle.iNameBackgroundColor = pDesc->tStyle.iNameBackgroundColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iNameTextColor) != 0 ) pData->tStyle.iNameTextColor = pDesc->tStyle.iNameTextColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iNameHoverColor) != 0 ) pData->tStyle.iNameHoverColor = pDesc->tStyle.iNameHoverColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iValueBackgroundColor) != 0 ) pData->tStyle.iValueBackgroundColor = pDesc->tStyle.iValueBackgroundColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iValueTextColor) != 0 ) pData->tStyle.iValueTextColor = pDesc->tStyle.iValueTextColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iSelectedColor) != 0 ) pData->tStyle.iSelectedColor = pDesc->tStyle.iSelectedColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iReadonlyTextColor) != 0 ) pData->tStyle.iReadonlyTextColor = pDesc->tStyle.iReadonlyTextColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iInvalidColor) != 0 ) pData->tStyle.iInvalidColor = pDesc->tStyle.iInvalidColor;
		if ( __xuiPropertyGridAlpha(pDesc->tStyle.iDirtyColor) != 0 ) pData->tStyle.iDirtyColor = pDesc->tStyle.iDirtyColor;
	}
}

static int __xuiPropertyGridColumnSame(const xui_table_view_column_t* pA, const xui_table_view_column_t* pB)
{
	if ( (pA == NULL) || (pB == NULL) ) {
		return 0;
	}
	return (pA->iId == pB->iId) &&
	       (pA->sId == pB->sId || ((pA->sId != NULL) && (pB->sId != NULL) && (strcmp(pA->sId, pB->sId) == 0))) &&
	       (pA->sTitle == pB->sTitle || ((pA->sTitle != NULL) && (pB->sTitle != NULL) && (strcmp(pA->sTitle, pB->sTitle) == 0))) &&
	       __xuiPropertyGridFloatSame(pA->fWidth, pB->fWidth) &&
	       __xuiPropertyGridFloatSame(pA->fMinWidth, pB->fMinWidth) &&
	       __xuiPropertyGridFloatSame(pA->fMaxWidth, pB->fMaxWidth) &&
	       (pA->bVisible == pB->bVisible) &&
	       (pA->bVisibleSet == pB->bVisibleSet) &&
	       (pA->bResizable == pB->bResizable) &&
	       (pA->bResizableSet == pB->bResizableSet) &&
	       (pA->iAlign == pB->iAlign) &&
	       (pA->iType == pB->iType) &&
	       (pA->bHasStyle == pB->bHasStyle) &&
	       (pA->iBackgroundColor == pB->iBackgroundColor) &&
	       (pA->iTextColor == pB->iTextColor) &&
	       (pA->iGridColor == pB->iGridColor) &&
	       (pA->onFormat == pB->onFormat) &&
	       (pA->pFormatUser == pB->pFormatUser) &&
	       (pA->onRender == pB->onRender) &&
	       (pA->pRenderUser == pB->pRenderUser);
}

static int __xuiPropertyGridSyncColumns(xui_property_grid_data_t* pData)
{
	xui_table_view_column_t arrColumns[2];
	xui_rect_t tViewport;
	xui_rect_t tContent;
	float fAvailableWidth;
	float fNameWidth;
	float fValueWidth;
	int iRet;

	if ( (pData == NULL) || (pData->pTableGrid == NULL) || (pData->pTableView == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( xuiTableGridIsEditing(pData->pTableGrid) ) {
		pData->bColumnSyncPending = 1;
		return XUI_OK;
	}
	tViewport = xuiTableViewGetViewportRect(pData->pTableView);
	tContent = xuiWidgetGetContentRect(pData->pWidget);
	fAvailableWidth = (tViewport.fW > 1.0f) ? tViewport.fW :
		((tContent.fW > 1.0f) ? tContent.fW : 360.0f);
	if ( fAvailableWidth > 1.0f ) {
		fAvailableWidth -= 1.0f;
	}
	if ( fAvailableWidth < 2.0f ) fAvailableWidth = 2.0f;
	fNameWidth = pData->fNameWidth;
	if ( fNameWidth > fAvailableWidth - 1.0f ) {
		fNameWidth = fAvailableWidth - 1.0f;
	}
	if ( fNameWidth < 1.0f ) {
		fNameWidth = fAvailableWidth * 0.5f;
	}
	fValueWidth = fAvailableWidth - fNameWidth;
	if ( fValueWidth < 1.0f ) {
		fValueWidth = 1.0f;
	}
	memset(arrColumns, 0, sizeof(arrColumns));
	arrColumns[0].iId = 0;
	arrColumns[0].sId = "name";
	arrColumns[0].sTitle = "";
	arrColumns[0].fWidth = fNameWidth;
	arrColumns[0].fMinWidth = __xuiPropertyGridMin(60.0f, fNameWidth);
	arrColumns[0].bVisible = 1;
	arrColumns[0].bVisibleSet = 1;
	arrColumns[0].bResizable = 0;
	arrColumns[0].bResizableSet = 1;
	arrColumns[0].iAlign = XUI_TEXT_ALIGN_LEFT;
	arrColumns[0].iType = XUI_TABLE_CELL_TYPE_TEXT;
	arrColumns[1] = arrColumns[0];
	arrColumns[1].iId = 1;
	arrColumns[1].sId = "value";
	arrColumns[1].fWidth = fValueWidth;
	arrColumns[1].fMinWidth = 1.0f;
	if ( __xuiPropertyGridColumnSame(&pData->arrColumns[0], &arrColumns[0]) &&
	     __xuiPropertyGridColumnSame(&pData->arrColumns[1], &arrColumns[1]) ) {
		pData->bColumnSyncPending = 0;
		return XUI_OK;
	}
	iRet = xuiTableGridSetColumns(pData->pTableGrid, arrColumns, 2);
	if ( iRet != XUI_OK ) return iRet;
	pData->arrColumns[0] = arrColumns[0];
	pData->arrColumns[1] = arrColumns[1];
	pData->bColumnSyncPending = 0;
	return XUI_OK;
}

static int __xuiPropertyGridApplyStyle(xui_property_grid_data_t* pData)
{
	int iRet;

	if ( (pData == NULL) || (pData->pTableGrid == NULL) || (pData->pTableView == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiTableGridSetColors(pData->pTableGrid,
		pData->tStyle.iBackgroundColor,
		pData->tStyle.iCategoryBackgroundColor,
		pData->tStyle.iValueBackgroundColor,
		pData->tStyle.iSelectedColor,
		pData->tStyle.iGridColor,
		pData->tStyle.iValueTextColor);
	if ( iRet == XUI_OK ) iRet = xuiTableViewSetDisabledTextColor(pData->pTableView, pData->tStyle.iReadonlyTextColor);
	if ( iRet == XUI_OK ) iRet = xuiWidgetInvalidate(pData->pTableView, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	return iRet;
}

static xui_font __xuiPropertyGridPaintFont(const xui_property_grid_data_t* pData)
{
	return pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pData->pWidget));
}

static uint64_t __xuiPropertyGridAccessibleBase(const xui_property_grid_data_t* pData)
{
	return 2u + pData->iPropertyGeneration * (2u * XUI_PROPERTY_GRID_VISIBLE_CAPACITY);
}

static int __xuiPropertyGridAccessibleSlot(int iKind, int iIndex)
{
	return iKind == XUI_PROPERTY_GRID_VISIBLE_CATEGORY ? iIndex : XUI_PROPERTY_GRID_CATEGORY_CAPACITY + iIndex;
}

/* Keep TableView geometry, grid coordinates and roles, but key its nodes by the
 * PropertyGrid model. Its private TableView has exactly two columns and uses
 * dense row-major indices (root index 0, root ID 1). */
static uint64_t __xuiPropertyGridAccessibleCellId(const xui_property_grid_data_t* pData, int iRow, int iColumn)
{
	int iSlot = __xuiPropertyGridAccessibleSlot(pData->arrVisibleKind[iRow], pData->arrVisibleIndex[iRow]);
	return __xuiPropertyGridAccessibleBase(pData) + 2u * (uint64_t)iSlot + (uint64_t)iColumn;
}

static int __xuiPropertyGridAccessibleCount(xui_widget pView, void* pUser)
{
	xui_property_grid_data_t* pData = pUser;
	return pData->onTableAccessibleCount(pView, pData->pTableAccessibleUser);
}

static bool __xuiPropertyGridHasAccessibleValue(const xui_property_grid_property_t* pProp)
{
	switch ( pProp->iType ) {
	case XUI_TABLE_CELL_TYPE_TEXT:
	case XUI_TABLE_CELL_TYPE_INT:
	case XUI_TABLE_CELL_TYPE_FLOAT:
	case XUI_TABLE_CELL_TYPE_ENUM:
		return true;
	case XUI_TABLE_CELL_TYPE_BOOL:
		return (pProp->iFlags & XUI_PROPERTY_FLAG_READONLY) != 0;
	default:
		return false;
	}
}

static bool __xuiPropertyGridAccessibleEnumChoice(const xui_property_grid_property_t* pProp, int i)
{
	return pProp->arrEnumEnabled[i] &&
		(pProp->tEditorConfig.bEnumUseValue || pProp->arrEnumItems[i] != NULL);
}

static bool __xuiPropertyGridAccessibleReadonly(const xui_property_grid_property_t* pProp)
{
	if ( pProp->iFlags & XUI_PROPERTY_FLAG_READONLY ) return true;
	if ( pProp->iType != XUI_TABLE_CELL_TYPE_ENUM ) return false;
	if ( pProp->bHasEditorConfig ) {
		for ( int i = 0; i < pProp->tEditorConfig.iEnumItemCount; i++ ) {
			if ( __xuiPropertyGridAccessibleEnumChoice(pProp, i) ) return false;
		}
	}
	return true;
}

static bool __xuiPropertyGridBoolValue(const char* sValue)
{
	int bValue = 0;
	(void)__xuiPropertyGridParseBool(sValue, &bValue);
	return bValue != 0;
}

static int __xuiPropertyGridAccessibleGet(xui_widget pView, int iIndex, xui_accessible_node_t* pNode, void* pUser)
{
	xui_property_grid_data_t* pData = pUser;
	if ( iIndex < 0 || iIndex > 2 * pData->iVisibleCount ) return XUI_ERROR_INVALID_ARGUMENT;
	int iRet = pData->onTableAccessibleGet(pView, iIndex, pNode, pData->pTableAccessibleUser);
	if ( iRet == XUI_OK && iIndex > 0 ) {
		int iRow = (iIndex - 1) / 2;
		int iColumn = (iIndex - 1) % 2;
		pNode->iId = __xuiPropertyGridAccessibleCellId(pData, iRow, iColumn);
		int iCategory = __xuiPropertyGridVisibleRowCategory(pData, iRow);
		if ( iColumn == 0 && iCategory >= 0 ) {
			pNode->iState |= pData->arrCategories[iCategory].bExpanded ?
				XUI_ACCESSIBLE_STATE_EXPANDED : XUI_ACCESSIBLE_STATE_COLLAPSED;
			if ( !(pNode->iState & XUI_ACCESSIBLE_STATE_DISABLED) && pNode->iActions != 0 ) {
				pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_EXPAND) |
					XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_COLLAPSE);
			}
		} else if ( iColumn == 1 ) {
			int iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
			const xui_table_view_column_t* pColumn = xuiTableViewGetColumn(pView, 1);
			if ( iProperty < 0 || !pColumn || !pColumn->bVisible ) return iRet;
			const xui_property_grid_property_t* pProp = &pData->arrProperties[iProperty];
			bool bReadonly = __xuiPropertyGridAccessibleReadonly(pProp);
			if ( pProp->iType == XUI_TABLE_CELL_TYPE_BOOL ) {
				pNode->iState &= ~XUI_ACCESSIBLE_STATE_CHECKED;
				if ( __xuiPropertyGridBoolValue(pProp->sValue) )
					pNode->iState |= XUI_ACCESSIBLE_STATE_CHECKED;
				if ( !bReadonly ) pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE);
			}
			if ( __xuiPropertyGridHasAccessibleValue(pProp) ) {
				pNode->sValue = pProp->iType == XUI_TABLE_CELL_TYPE_BOOL ?
					(__xuiPropertyGridBoolValue(pProp->sValue) ? "true" : "false") : pProp->sValue;
				if ( !bReadonly ) pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE);
			}
			if ( bReadonly ) pNode->iState |= XUI_ACCESSIBLE_STATE_READONLY;
		}
	}
	return iRet;
}

static int __xuiPropertyGridAccessibleFocus(xui_widget pView, uint64_t* pNodeId, void* pUser)
{
	xui_property_grid_data_t* pData = pUser;
	int iRet = pData->onTableAccessibleFocus(pView, pNodeId, pData->pTableAccessibleUser);
	if ( iRet == XUI_OK && *pNodeId >= 2 ) {
		int iIndex = xuiInternalTableViewAccessibleIndexFromId(pView, *pNodeId);
		*pNodeId = iIndex > 0 && iIndex <= 2 * pData->iVisibleCount ?
			__xuiPropertyGridAccessibleCellId(pData, (iIndex - 1) / 2, (iIndex - 1) % 2) : 1;
	}
	return iRet;
}

static int __xuiPropertyGridAccessibleAction(xui_widget pView, uint64_t iNodeId, int iAction, const void* pPayload, void* pUser)
{
	xui_property_grid_data_t* pData = pUser;
	if ( iNodeId > 1 ) {
		uint64_t iBase = __xuiPropertyGridAccessibleBase(pData);
		if ( iNodeId < iBase || iNodeId - iBase >= 2u * XUI_PROPERTY_GRID_VISIBLE_CAPACITY ) return XUI_ERROR_NOT_FOUND;
		uint64_t iCell = iNodeId - iBase;
		int iRow = pData->arrAccessibleRows[iCell / 2u] - 1;
		if ( iRow < 0 ) return XUI_ERROR_NOT_FOUND;
		if ( iAction == XUI_ACCESSIBLE_ACTION_SET_VALUE || iAction == XUI_ACCESSIBLE_ACTION_TOGGLE ) {
			int iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
			if ( iCell % 2u == 0 || iProperty < 0 ) return XUI_ERROR_UNSUPPORTED;
			return __xuiPropertyGridAccessibleEdit(pData, iProperty, iAction, pPayload);
		}
		if ( iAction == XUI_ACCESSIBLE_ACTION_EXPAND || iAction == XUI_ACCESSIBLE_ACTION_COLLAPSE ) {
			int iCategory = __xuiPropertyGridVisibleRowCategory(pData, iRow);
			if ( iCell % 2u != 0 || iCategory < 0 ) return XUI_ERROR_UNSUPPORTED;
			if ( !__xuiPropertyGridCanInteract(pView) ) return XUI_ERROR_INVALID_STATE;
			return xuiPropertyGridSetCategoryExpanded(pData->pWidget, iCategory,
				iAction == XUI_ACCESSIBLE_ACTION_EXPAND);
		}
		iNodeId = xuiInternalTableViewAccessibleCellId(pView, iRow, (int)(iCell % 2u));
		if ( !iNodeId ) return XUI_ERROR_NOT_FOUND;
	}
	return pData->onTableAccessibleAction(pView, iNodeId, iAction, pPayload, pData->pTableAccessibleUser);
}

static int __xuiPropertyGridInitAccessibility(xui_property_grid_data_t* pData)
{
	xui_widget pView = pData->pTableView;
	pData->onTableAccessibleCount = pView->onAccessibleCount;
	pData->onTableAccessibleGet = pView->onAccessibleGet;
	pData->onTableAccessibleAction = pView->onAccessibleAction;
	pData->onTableAccessibleFocus = pView->onAccessibleFocus;
	pData->pTableAccessibleUser = pView->pAccessibleUser;
	if ( !pData->onTableAccessibleCount || !pData->onTableAccessibleGet ||
	     !pData->onTableAccessibleAction || !pData->onTableAccessibleFocus ) return XUI_ERROR_INVALID_STATE;
	int iRet = xuiWidgetSetAccessibilityProvider(pView, __xuiPropertyGridAccessibleCount,
		__xuiPropertyGridAccessibleGet, __xuiPropertyGridAccessibleAction, pData);
	if ( iRet == XUI_OK ) iRet = xuiInternalAccessibilitySetFocusResolver(pView, __xuiPropertyGridAccessibleFocus);
	return iRet;
}

static int __xuiPropertyGridRebuildVisible(xui_property_grid_data_t* pData)
{
	xui_table_view_row_t arrRows[XUI_PROPERTY_GRID_VISIBLE_CAPACITY];
	int arrVisibleKind[XUI_PROPERTY_GRID_VISIBLE_CAPACITY];
	int arrVisibleIndex[XUI_PROPERTY_GRID_VISIBLE_CAPACITY];
	int iVisibleCount;
	int iSelectedRow = -1;
	int iSelectedColumn = -1;
	int iSelectedCategory = -1;
	int i;
	int iCategory;
	int iRet;

	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->pTableView != NULL ) {
		int iOldRow = -1;
		(void)xuiTableViewGetSelectedCell(pData->pTableView, &iOldRow, NULL);
		iSelectedCategory = __xuiPropertyGridVisibleRowCategory(pData, iOldRow);
	}
	iVisibleCount = 0;
	memset(arrRows, 0, sizeof(arrRows));
	memset(arrVisibleKind, 0, sizeof(arrVisibleKind));
	memset(arrVisibleIndex, 0, sizeof(arrVisibleIndex));
	for ( iCategory = 0; (iCategory < pData->iCategoryCount) && (iVisibleCount < XUI_PROPERTY_GRID_VISIBLE_CAPACITY); iCategory++ ) {
		arrVisibleKind[iVisibleCount] = XUI_PROPERTY_GRID_VISIBLE_CATEGORY;
		arrVisibleIndex[iVisibleCount] = iCategory;
		arrRows[iVisibleCount].fHeight = pData->fCategoryHeight;
		arrRows[iVisibleCount].bSelected = 0;
		arrRows[iVisibleCount].bDisabled = 0;
		/* Category colors are resolved by the cell adapter, not cached in row data. */
		arrRows[iVisibleCount].bHasStyle = 0;
		if ( iCategory == iSelectedCategory ) {
			iSelectedRow = iVisibleCount;
			iSelectedColumn = 0;
		}
		iVisibleCount++;
		if ( pData->arrCategories[iCategory].bExpanded == 0 ) {
			continue;
		}
		for ( i = 0; (i < pData->iPropertyCount) && (iVisibleCount < XUI_PROPERTY_GRID_VISIBLE_CAPACITY); i++ ) {
			if ( pData->arrProperties[i].iCategory != iCategory ) {
				continue;
			}
			if ( (pData->arrProperties[i].iFlags & XUI_PROPERTY_FLAG_HIDDEN) != 0 ) {
				continue;
			}
			arrVisibleKind[iVisibleCount] = XUI_PROPERTY_GRID_VISIBLE_PROPERTY;
			arrVisibleIndex[iVisibleCount] = i;
			arrRows[iVisibleCount].fHeight = pData->fRowHeight;
			arrRows[iVisibleCount].bSelected = (i == pData->iSelectedProperty);
			if ( iSelectedCategory < 0 && i == pData->iSelectedProperty &&
			     (pData->arrProperties[i].iFlags & XUI_PROPERTY_FLAG_DISABLED) == 0 ) {
				iSelectedRow = iVisibleCount;
				iSelectedColumn = 1;
			}
			iVisibleCount++;
		}
	}
	if ( pData->pTableGrid != NULL ) {
		/* Keep the adapter count committed until row storage has been prepared. */
		iRet = xuiTableGridSetRows(pData->pTableGrid, arrRows, iVisibleCount);
		if ( iRet != XUI_OK ) return iRet;
	}
	memcpy(pData->arrRows, arrRows, sizeof(arrRows));
	memcpy(pData->arrVisibleKind, arrVisibleKind, sizeof(arrVisibleKind));
	memcpy(pData->arrVisibleIndex, arrVisibleIndex, sizeof(arrVisibleIndex));
	memset(pData->arrAccessibleRows, 0, sizeof(pData->arrAccessibleRows));
	for ( i = 0; i < iVisibleCount; ++i ) {
		pData->arrAccessibleRows[__xuiPropertyGridAccessibleSlot(arrVisibleKind[i], arrVisibleIndex[i])] = i + 1;
	}
	pData->iVisibleCount = iVisibleCount;
	if ( pData->pTableView != NULL ) {
		(void)xuiTableViewRefresh(pData->pTableView);
		/* The selected cell is a row coordinate; resolve its model identity after publishing the new rows. */
		(void)xuiTableViewSetSelectedCell(pData->pTableView, iSelectedRow, iSelectedColumn);
	}
	if ( pData->pWidget != NULL ) {
		(void)xuiWidgetInvalidate(pData->pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return XUI_OK;
}

static int __xuiPropertyGridFinishEditForMutation(xui_widget pWidget,
	xui_property_grid_data_t* pData, int bCommit)
{
	if ( !__xuiPropertyGridWidgetAlive(pWidget, pData) ) return XUI_ERROR_INVALID_STATE;
	if ( pData->pTableGrid == NULL || !xuiTableGridIsEditing(pData->pTableGrid) ) return XUI_OK;
	if ( xuiTableGridEndEdit(pData->pTableGrid, bCommit) == 0 ) return XUI_ERROR_INVALID_STATE;
	return __xuiPropertyGridWidgetAlive(pWidget, pData) ? XUI_OK : XUI_ERROR_INVALID_STATE;
}

static int __xuiPropertyGridCountProc(xui_widget pWidget, void* pUser)
{
	xui_property_grid_data_t* pData = (xui_property_grid_data_t*)pUser;
	(void)pWidget;
	return (pData != NULL) ? pData->iVisibleCount : 0;
}

static void __xuiPropertyGridDrawCategoryArrow(xui_property_grid_data_t* pData, xui_draw_context pDraw, xui_rect_t tRect, int bExpanded)
{
	xui_proxy_t tProxy;
	xui_vec2_t tA;
	xui_vec2_t tB;
	xui_vec2_t tC;
	float fCX;
	float fCY;
	float fS;

	if ( (pData == NULL) || (pDraw == NULL) || (xuiGetProxy(xuiWidgetGetContext(pData->pWidget), &tProxy) != XUI_OK) ||
	     (tProxy.drawTriangleFill == NULL) ) {
		return;
	}
	fCX = tRect.fX + 12.0f;
	fCY = tRect.fY + tRect.fH * 0.5f;
	fS = 4.0f;
	if ( bExpanded ) {
		tA = (xui_vec2_t){fCX - fS, fCY - 2.0f};
		tB = (xui_vec2_t){fCX + fS, fCY - 2.0f};
		tC = (xui_vec2_t){fCX, fCY + 4.0f};
	} else {
		tA = (xui_vec2_t){fCX - 2.0f, fCY - fS};
		tB = (xui_vec2_t){fCX - 2.0f, fCY + fS};
		tC = (xui_vec2_t){fCX + 4.0f, fCY};
	}
	(void)tProxy.drawTriangleFill(&tProxy, pDraw, tA, tB, tC, __xuiPropertyGridColors(pData)->iCategoryIconColor);
}

static int __xuiPropertyGridCellBackground(xui_widget pWidget, int iRow, int iColumn, const xui_table_view_cell_t* pCell, xui_draw_context_t* pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	xui_property_grid_data_t* pData = (xui_property_grid_data_t*)pUser;
	const xui_property_grid_style_t* pColors = __xuiPropertyGridColors(pData);
	xui_proxy_t tProxy;
	uint32_t iColor;
	int iRet;
	(void)pWidget;
	if ( __xuiPropertyGridValidCategory(pData, __xuiPropertyGridVisibleRowCategory(pData, iRow)) ) {
		iColor = (iState & XUI_TABLE_CELL_HOVER) ? pColors->iCategoryHoverColor : pColors->iCategoryBackgroundColor;
	} else if ( __xuiPropertyGridValidProperty(pData, __xuiPropertyGridVisibleRowProperty(pData, iRow)) ) {
		if ( iColumn == 0 ) iColor = (iState & XUI_TABLE_CELL_HOVER) ? pColors->iNameHoverColor : pColors->iNameBackgroundColor;
		else if ( iState & XUI_TABLE_CELL_SELECTED ) iColor = pColors->iSelectedColor;
		else if ( iState & XUI_TABLE_CELL_HOVER ) iColor = pColors->iNameHoverColor;
		else iColor = (pCell != NULL && pCell->bHasStyle) ? pCell->iBackgroundColor : pColors->iValueBackgroundColor;
	} else return 0;
	if ( xuiGetProxy(xuiWidgetGetContext(pData->pWidget), &tProxy) != XUI_OK ) return 0;
	if ( tProxy.drawRectFill != NULL ) {
		iRet = tProxy.drawRectFill(&tProxy, pDraw, xuiInternalSnapRect(tRect), iColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return 1;
}

static int __xuiPropertyGridCellDecorations(xui_widget pWidget, int iRow, int iColumn, const xui_table_view_cell_t* pCell, xui_draw_context_t* pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	xui_property_grid_data_t* pData = (xui_property_grid_data_t*)pUser;
	const xui_property_grid_style_t* pColors = __xuiPropertyGridColors(pData);
	xui_proxy_t tProxy;
	int iRet;
	(void)pWidget;
	(void)iRow;
	(void)iColumn;
	(void)pCell;
	if ( xuiGetProxy(xuiWidgetGetContext(pData->pWidget), &tProxy) != XUI_OK ) return 0;
	if ( (iState & XUI_TABLE_CELL_INVALID) && tProxy.drawRectFill != NULL ) {
		iRet = tProxy.drawRectFill(&tProxy, pDraw, xuiInternalSnapRect((xui_rect_t){tRect.fX, tRect.fY, 3.0f, tRect.fH}), pColors->iInvalidColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( (iState & XUI_TABLE_CELL_DIRTY) && tProxy.drawTriangleFill != NULL ) {
		iRet = tProxy.drawTriangleFill(&tProxy, pDraw,
			(xui_vec2_t){tRect.fX + tRect.fW - 8.0f, tRect.fY},
			(xui_vec2_t){tRect.fX + tRect.fW, tRect.fY},
			(xui_vec2_t){tRect.fX + tRect.fW, tRect.fY + 8.0f}, pColors->iDirtyColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return 1;
}

static int __xuiPropertyGridCategoryRenderer(xui_widget pWidget, int iRow, int iColumn, const xui_table_view_cell_t* pCell, xui_draw_context_t* pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	xui_property_grid_data_t* pData;
	xui_property_grid_category_t* pCategory;
	xui_proxy_t tProxy;
	xui_rect_t tText;
	int iCategory;
	int iRet;

	(void)pWidget;
	(void)iColumn;
	(void)pCell;
	(void)iState;
	pData = (xui_property_grid_data_t*)pUser;
	iCategory = __xuiPropertyGridVisibleRowCategory(pData, iRow);
	if ( !__xuiPropertyGridValidCategory(pData, iCategory) ) {
		return 0;
	}
	if ( xuiGetProxy(xuiWidgetGetContext(pData->pWidget), &tProxy) != XUI_OK ) {
		return 0;
	}
	pCategory = &pData->arrCategories[iCategory];
	__xuiPropertyGridDrawCategoryArrow(pData, pDraw, tRect, pCategory->bExpanded);
	tText = tRect;
	tText.fX += 24.0f;
	tText.fW = __xuiPropertyGridMax(1.0f, tText.fW - 28.0f);
	xui_font pFont = __xuiPropertyGridPaintFont(pData);
	if ( (tProxy.drawText != NULL) && (pFont != NULL) ) {
		iRet = tProxy.drawText(&tProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=pCategory->sName, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, xuiInternalSnapRect(tText), __xuiPropertyGridColors(pData)->iCategoryTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( tProxy.drawLine != NULL ) {
		iRet = tProxy.drawLine(&tProxy, pDraw, tRect.fX, tRect.fY + tRect.fH - 0.5f, tRect.fX + tRect.fW, tRect.fY + tRect.fH - 0.5f, 1.0f, __xuiPropertyGridColors(pData)->iGridColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return 1;
}

static int __xuiPropertyGridNameRenderer(xui_widget pWidget, int iRow, int iColumn, const xui_table_view_cell_t* pCell, xui_draw_context_t* pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	xui_property_grid_data_t* pData;
	xui_property_grid_property_t* pProp;
	xui_proxy_t tProxy;
	xui_rect_t tText;
	uint32_t iText;
	int iProperty;
	int iRet;

	(void)pWidget;
	(void)iColumn;
	(void)pCell;
	(void)iState;
	pData = (xui_property_grid_data_t*)pUser;
	iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ) {
		return 0;
	}
	if ( xuiGetProxy(xuiWidgetGetContext(pData->pWidget), &tProxy) != XUI_OK ) {
		return 0;
	}
	pProp = &pData->arrProperties[iProperty];
	iText = ((pProp->iFlags & XUI_PROPERTY_FLAG_DISABLED) != 0) ? __xuiPropertyGridColors(pData)->iReadonlyTextColor : __xuiPropertyGridColors(pData)->iNameTextColor;
	tText = tRect;
	tText.fX += 8.0f;
	tText.fW = __xuiPropertyGridMax(1.0f, tText.fW - 12.0f);
	xui_font pFont = __xuiPropertyGridPaintFont(pData);
	if ( (tProxy.drawText != NULL) && (pFont != NULL) ) {
		iRet = tProxy.drawText(&tProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=pProp->sName, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, xuiInternalSnapRect(tText), iText, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( tProxy.drawLine != NULL ) {
		iRet = tProxy.drawLine(&tProxy, pDraw, tRect.fX, tRect.fY + tRect.fH - 0.5f, tRect.fX + tRect.fW, tRect.fY + tRect.fH - 0.5f, 1.0f, __xuiPropertyGridColors(pData)->iGridColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = tProxy.drawLine(&tProxy, pDraw, tRect.fX + tRect.fW - 0.5f, tRect.fY, tRect.fX + tRect.fW - 0.5f, tRect.fY + tRect.fH, 1.0f, __xuiPropertyGridColors(pData)->iGridColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return 1;
}

static int __xuiPropertyGridValueRenderer(xui_widget pWidget, int iRow, int iColumn, const xui_table_view_cell_t* pCell, xui_draw_context_t* pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	xui_property_grid_data_t* pData;
	xui_property_grid_property_t* pProp;
	xui_property_grid_render_proc onRender;
	void* pRenderUser;
	xui_widget pOwner;
	xui_proxy_t tProxy;
	xui_rect_t tText;
	const char* sText;
	uint32_t iText;
	int iProperty;
	int iValue;
	int iRet;
	int i;

	(void)pWidget;
	pData = (xui_property_grid_data_t*)pUser;
	iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ) {
		return 0;
	}
	pProp = &pData->arrProperties[iProperty];
	pOwner = pData->pWidget;
	onRender = (pProp->onRender != NULL) ? pProp->onRender : pData->onRender;
	pRenderUser = (pProp->onRender != NULL) ? pProp->pRenderUser : pData->pRenderUser;
	if ( onRender != NULL ) {
		const void* slot = pProp->onRender != NULL ? &pProp->onRender : &pData->onRender;
		xui_context context = xuiWidgetGetContext(pOwner);
		uint64_t generation = pData->iPropertyGeneration;
		xui_callback_snapshot_t snapshot = {0};
		int status = xuiInternalCallbackSnapshotBeginReturned(pOwner, slot, &pRenderUser, &snapshot);
		iRet = 1;
		if ( status == XUI_OK && pData->iPropertyGeneration == generation )
			iRet = onRender(pOwner, iProperty, iColumn, pCell, pDraw, tRect, iState, pRenderUser);
		status = __xuiPropertyGridFinishCallback(context, &snapshot, status, iRet);
		if ( status != XUI_OK ) return status;
		if ( !__xuiPropertyGridWidgetAlive(pOwner, pData) ) return iRet != 0 ? iRet : 1;
		if ( iRet != 0 ) return iRet;
		if ( pData->iPropertyGeneration != generation || !__xuiPropertyGridValidProperty(pData, iProperty) ) return 1;
		pProp = &pData->arrProperties[iProperty];
	}
	if ( pProp->iType != XUI_TABLE_CELL_TYPE_ENUM || pProp->bHasEditorConfig == 0 ) {
		return 0;
	}
	if ( xuiGetProxy(xuiWidgetGetContext(pData->pWidget), &tProxy) != XUI_OK ) {
		return 0;
	}
	sText = pProp->sValue;
	if ( pProp->tEditorConfig.iEnumItemCount > 0 ) {
		if ( pProp->tEditorConfig.bEnumUseValue ) {
			if ( __xuiPropertyGridParseInt(pProp->sValue, &iValue) &&
			     pProp->tEditorConfig.arrEnumItemData != NULL ) {
				for ( i = 0; i < pProp->tEditorConfig.iEnumItemCount; i++ ) {
					if ( pProp->tEditorConfig.arrEnumItemData[i].iValue == iValue &&
					     pProp->tEditorConfig.arrEnumItemData[i].sText != NULL ) {
						sText = pProp->tEditorConfig.arrEnumItemData[i].sText;
						break;
					}
				}
			} else if ( __xuiPropertyGridParseInt(pProp->sValue, &iValue) &&
			            pProp->tEditorConfig.arrEnumItems != NULL &&
			            iValue >= 0 && iValue < pProp->tEditorConfig.iEnumItemCount &&
			            pProp->tEditorConfig.arrEnumItems[iValue] != NULL ) {
				sText = pProp->tEditorConfig.arrEnumItems[iValue];
			}
		} else {
			if ( pProp->tEditorConfig.arrEnumItemData != NULL ) {
				for ( i = 0; i < pProp->tEditorConfig.iEnumItemCount; i++ ) {
					if ( pProp->tEditorConfig.arrEnumItemData[i].sText != NULL &&
					     strcmp(pProp->tEditorConfig.arrEnumItemData[i].sText, pProp->sValue) == 0 ) {
						sText = pProp->tEditorConfig.arrEnumItemData[i].sText;
						break;
					}
				}
			} else if ( pProp->tEditorConfig.arrEnumItems != NULL ) {
				for ( i = 0; i < pProp->tEditorConfig.iEnumItemCount; i++ ) {
					if ( pProp->tEditorConfig.arrEnumItems[i] != NULL &&
					     strcmp(pProp->tEditorConfig.arrEnumItems[i], pProp->sValue) == 0 ) {
						sText = pProp->tEditorConfig.arrEnumItems[i];
						break;
					}
				}
			}
		}
	}
	iText = (pCell != NULL && pCell->bHasStyle) ? pCell->iTextColor : __xuiPropertyGridColors(pData)->iValueTextColor;
	tText = (xui_rect_t){tRect.fX + 8.0f, tRect.fY + 1.0f, __xuiPropertyGridMax(1.0f, tRect.fW - 16.0f), __xuiPropertyGridMax(1.0f, tRect.fH - 2.0f)};
	xui_font pFont = __xuiPropertyGridPaintFont(pData);
	if ( (tProxy.drawText != NULL) && (pFont != NULL) && (__xuiPropertyGridAlpha(iText) != 0) ) {
		iRet = tProxy.drawText(&tProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, xuiInternalSnapRect(tText), iText, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( tProxy.drawLine != NULL ) {
		iRet = tProxy.drawLine(&tProxy, pDraw, tRect.fX, tRect.fY + tRect.fH - 0.5f, tRect.fX + tRect.fW, tRect.fY + tRect.fH - 0.5f, 1.0f, (pCell != NULL) ? pCell->iGridColor : __xuiPropertyGridColors(pData)->iGridColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = tProxy.drawLine(&tProxy, pDraw, tRect.fX + tRect.fW - 0.5f, tRect.fY, tRect.fX + tRect.fW - 0.5f, tRect.fY + tRect.fH, 1.0f, (pCell != NULL) ? pCell->iGridColor : __xuiPropertyGridColors(pData)->iGridColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return __xuiPropertyGridCellDecorations(pWidget, iRow, iColumn, pCell, pDraw, tRect, iState, pUser);
}

static int __xuiPropertyGridCellProc(xui_widget pWidget, int iRow, int iColumn, xui_table_view_cell_t* pCell, void* pUser)
{
	xui_property_grid_data_t* pData;
	xui_property_grid_property_t* pProp;
	xui_property_grid_category_t* pCategory;
	int iIndex;

	(void)pWidget;
	pData = (xui_property_grid_data_t*)pUser;
	if ( (pData == NULL) || (pCell == NULL) || (iRow < 0) || (iRow >= pData->iVisibleCount) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->arrVisibleKind[iRow] == XUI_PROPERTY_GRID_VISIBLE_CATEGORY ) {
		iIndex = pData->arrVisibleIndex[iRow];
		if ( !__xuiPropertyGridValidCategory(pData, iIndex) ) return XUI_ERROR_INVALID_ARGUMENT;
		pCategory = &pData->arrCategories[iIndex];
		pCell->sText = pCategory->sName;
		pCell->iType = XUI_TABLE_CELL_TYPE_TEXT;
		pCell->iColSpan = 2;
		pCell->bReadOnly = 1;
		pCell->onRender = __xuiPropertyGridCategoryRenderer;
		pCell->pRenderUser = pData;
		pCell->bHasStyle = 1;
		pCell->iBackgroundColor = __xuiPropertyGridColors(pData)->iCategoryBackgroundColor;
		pCell->iTextColor = __xuiPropertyGridColors(pData)->iCategoryTextColor;
		pCell->iGridColor = __xuiPropertyGridColors(pData)->iGridColor;
		if ( iColumn > 0 ) {
			pCell->sText = "";
		}
		return XUI_OK;
	}
	iIndex = pData->arrVisibleIndex[iRow];
	if ( !__xuiPropertyGridValidProperty(pData, iIndex) ) return XUI_ERROR_INVALID_ARGUMENT;
	pProp = &pData->arrProperties[iIndex];
	pCell->sText = (iColumn == 0) ? pProp->sName : pProp->sValue;
	pCell->sTooltip = ((pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_TOOLTIP || pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH) && pProp->sDescription[0] != '\0') ? pProp->sDescription : NULL;
	pCell->iType = (iColumn == 0) ? XUI_TABLE_CELL_TYPE_TEXT : pProp->iType;
	pCell->bInvalid = (iColumn == 1) && ((pProp->iFlags & XUI_PROPERTY_FLAG_INVALID) != 0);
	pCell->bDirty = (iColumn == 1) && __xuiPropertyGridPropertyDirty(pProp);
	pCell->bDisabled = (iColumn == 0) ||
	                   ((pProp->iFlags & XUI_PROPERTY_FLAG_DISABLED) != 0);
	pCell->bReadOnly = (iColumn == 1) &&
	                  ((pProp->iFlags & XUI_PROPERTY_FLAG_READONLY) != 0);
	pCell->bHasStyle = 1;
	pCell->iBackgroundColor = (iColumn == 0) ? __xuiPropertyGridColors(pData)->iNameBackgroundColor : __xuiPropertyGridColors(pData)->iValueBackgroundColor;
	pCell->iTextColor = (iColumn == 0) ? __xuiPropertyGridColors(pData)->iNameTextColor : __xuiPropertyGridColors(pData)->iValueTextColor;
	if ( (pProp->iFlags & (XUI_PROPERTY_FLAG_READONLY | XUI_PROPERTY_FLAG_DISABLED)) != 0 ) {
		pCell->iTextColor = __xuiPropertyGridColors(pData)->iReadonlyTextColor;
	}
	pCell->iGridColor = __xuiPropertyGridColors(pData)->iGridColor;
	if ( iColumn == 0 ) {
		pCell->onRender = __xuiPropertyGridNameRenderer;
		pCell->pRenderUser = pData;
	} else if ( (pProp->onRender != NULL) || (pData->onRender != NULL) || (pProp->iType == XUI_TABLE_CELL_TYPE_ENUM && pProp->bHasEditorConfig != 0) ) {
		pCell->onRender = __xuiPropertyGridValueRenderer;
		pCell->pRenderUser = pData;
	}
	return XUI_OK;
}

static int __xuiPropertyGridMergeProc(xui_widget pWidget, int iRow, int iColumn, int* pRowSpan, int* pColSpan, void* pUser)
{
	xui_property_grid_data_t* pData;

	(void)pWidget;
	pData = (xui_property_grid_data_t*)pUser;
	if ( (pData == NULL) || (iRow < 0) || (iRow >= pData->iVisibleCount) ) {
		return 0;
	}
	if ( (pData->arrVisibleKind[iRow] == XUI_PROPERTY_GRID_VISIBLE_CATEGORY) && (iColumn == 0) ) {
		if ( pRowSpan != NULL ) *pRowSpan = 1;
		if ( pColSpan != NULL ) *pColSpan = 2;
		return 1;
	}
	return 0;
}

static void __xuiPropertyGridSetProc(xui_widget pWidget, int iRow, int iColumn, const char* sValue, int iType, void* pUser)
{
	xui_property_grid_data_t* pData;
	int iProperty;

	(void)pWidget;
	(void)iType;
	pData = (xui_property_grid_data_t*)pUser;
	iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
	if ( (iColumn != 1) || !__xuiPropertyGridValidProperty(pData, iProperty) ) {
		return;
	}
	(void)xuiPropertyGridSetValue(pData->pWidget, iProperty, sValue);
}

static int __xuiPropertyGridValidateValue(xui_property_grid_data_t* pData, int iProperty, const char* sValue, int iType)
{
	xui_property_grid_property_t* pProp;
	xui_property_grid_validate_proc onValidate;
	void* pValidateUser;
	xui_widget pOwner;
	char sId[XUI_PROPERTY_GRID_ID_CAPACITY];
	pProp = &pData->arrProperties[iProperty];
	pOwner = pData->pWidget;
	onValidate = pData->onValidate;
	pValidateUser = pData->pValidateUser;
	if ( onValidate == NULL ) {
		return 1;
	}
	xui_context context = xuiWidgetGetContext(pOwner);
	uint64_t generation = pData->iPropertyGeneration;
	__xuiPropertyGridCopy(sId, (int)sizeof(sId), pProp->sId);
	xui_callback_snapshot_t snapshot = {0};
	int status = xuiInternalCallbackSnapshotBeginReturned(pOwner, &pData->onValidate, &pValidateUser, &snapshot);
	int accepted = 0;
	if ( status == XUI_OK && __xuiPropertyGridWidgetAlive(pOwner, pData) &&
	     !xuiInternalContextDestroyPending(context) && pData->iPropertyGeneration == generation )
		accepted = onValidate(pOwner, iProperty, sId, sValue, iType, pValidateUser);
	status = __xuiPropertyGridFinishCallback(context, &snapshot, status, accepted);
	return status == XUI_OK && __xuiPropertyGridWidgetAlive(pOwner, pData) &&
		pData->iPropertyGeneration == generation ? accepted : 0;
}

static int __xuiPropertyGridValidateProc(xui_widget pWidget, int iRow, int iColumn, const char* sValue, int iType, void* pUser)
{
	xui_property_grid_data_t* pData = pUser;
	int iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
	(void)pWidget;
	if ( iColumn != 1 || !__xuiPropertyGridValidProperty(pData, iProperty) ||
	     !__xuiPropertyGridValidateValue(pData, iProperty, sValue, iType) ) return 0;
	/* Keep the complete draft editable if it cannot be stored in the property. */
	size_t iLength = strlen(sValue);
	return iLength < XUI_PROPERTY_GRID_VALUE_CAPACITY && xrtUtf8Valid(xuiXrtText(sValue, iLength), NULL);
}

static void __xuiPropertyGridNotifyChange(xui_property_grid_data_t* pData, int iProperty, const char* sValue, int iType)
{
	xui_property_grid_property_t* pProp;
	xui_property_grid_change_proc onChange;
	xui_widget pOwner;
	char sId[XUI_PROPERTY_GRID_ID_CAPACITY];
	pProp = &pData->arrProperties[iProperty];
	pOwner = pData->pWidget;
	onChange = pData->onChange;
	__xuiPropertyGridCopy(sId, (int)sizeof(sId), pProp->sId);
	if ( onChange != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pOwner, pData->onChange, xui_property_grid_change_proc, pData->pChangeUser, pOwner, iProperty, sId, sValue, iType);
		if ( !__xuiPropertyGridWidgetAlive(pOwner, pData) ) return;
	}
	if ( (pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_PANEL) ||
	     (pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH) ) {
		(void)xuiWidgetInvalidate(pData->pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
}

static void __xuiPropertyGridChangeProc(xui_widget pWidget, int iRow, int iColumn, const char* sValue, int iType, void* pUser)
{
	xui_property_grid_data_t* pData = pUser;
	int iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
	(void)pWidget;
	if ( iColumn == 1 && __xuiPropertyGridValidProperty(pData, iProperty) )
		__xuiPropertyGridNotifyChange(pData, iProperty, sValue, iType);
}

static int __xuiPropertyGridNormalizeAccessibleValue(const xui_property_grid_property_t* pProp,
	const char* sText, char sValue[XUI_PROPERTY_GRID_VALUE_CAPACITY])
{
	const xui_table_grid_editor_config_t* pConfig = &pProp->tEditorConfig;
	size_t iLength = strlen(sText);
	double fMin, fMax;
	int iValue;
	float fValue;

	if ( iLength >= XUI_PROPERTY_GRID_VALUE_CAPACITY || !xrtUtf8Valid(xuiXrtText(sText, iLength), NULL) )
		return XUI_ERROR_INVALID_ARGUMENT;
	xuiInternalGridNumericRange(pProp->bHasEditorConfig ? pConfig : NULL, pProp->iType, &fMin, &fMax);
	switch ( pProp->iType ) {
	case XUI_TABLE_CELL_TYPE_TEXT:
		if ( strpbrk(sText, "\r\n") != NULL ) return XUI_ERROR_INVALID_ARGUMENT;
		break;
	case XUI_TABLE_CELL_TYPE_INT:
		if ( !__xuiPropertyGridParseInt(sText, &iValue) ||
		     (double)iValue < fMin || (double)iValue > fMax ) return XUI_ERROR_INVALID_ARGUMENT;
		snprintf(sValue, XUI_PROPERTY_GRID_VALUE_CAPACITY, "%d", iValue);
		return XUI_OK;
	case XUI_TABLE_CELL_TYPE_FLOAT: {
		if ( strpbrk(sText, "xX") || !__xuiPropertyGridParseFloat(sText, &fValue) || fValue < fMin || fValue > fMax )
			return XUI_ERROR_INVALID_ARGUMENT;
		int iPrecision = pProp->bHasEditorConfig ? pConfig->iPrecision : -1;
		if ( iPrecision < 0 ) {
			const char* sDot = strchr(pProp->sValue, '.');
			iPrecision = sDot ? 0 : 3;
			if ( sDot )
				while ( iPrecision < 6 && sDot[iPrecision + 1] >= '0' && sDot[iPrecision + 1] <= '9' )
					iPrecision++;
		}
		char sFormat[] = {'.', (char)('0' + iPrecision), 'f', '\0'};
		size_t iOutputSize = 0;
		if ( !xrtNumFormatTo(fValue, xuiXrtText(sFormat, 3), sValue, XUI_PROPERTY_GRID_VALUE_CAPACITY, &iOutputSize) ||
		     !__xuiPropertyGridParseFloat(sValue, &fValue) || fValue < fMin || fValue > fMax )
			return XUI_ERROR_INVALID_ARGUMENT;
		return XUI_OK;
	}
	case XUI_TABLE_CELL_TYPE_ENUM:
		if ( pConfig->bEnumUseValue && !__xuiPropertyGridParseInt(sText, &iValue) ) return XUI_ERROR_INVALID_ARGUMENT;
		for ( int i = 0; i < pConfig->iEnumItemCount; i++ ) {
			if ( !__xuiPropertyGridAccessibleEnumChoice(pProp, i) ) continue;
			const xui_combobox_item_t* pItem = pConfig->arrEnumItemData ? &pConfig->arrEnumItemData[i] : NULL;
			const char* sLabel = pItem ? pItem->sText : pConfig->arrEnumItems[i];
			if ( pConfig->bEnumUseValue ? (!pItem || pItem->iValue != iValue) : (!sLabel || strcmp(sLabel, sText) != 0) )
				continue;
			if ( pConfig->bEnumUseValue ) {
				snprintf(sValue, XUI_PROPERTY_GRID_VALUE_CAPACITY, "%d", iValue);
				return XUI_OK;
			}
			memcpy(sValue, sText, iLength + 1);
			return XUI_OK;
		}
		return XUI_ERROR_INVALID_ARGUMENT;
	default:
		return XUI_ERROR_UNSUPPORTED;
	}
	memcpy(sValue, sText, iLength + 1);
	return XUI_OK;
}

static int __xuiPropertyGridCheckAccessibleEdit(xui_property_grid_data_t* pData, int iProperty, int iAction)
{
	const xui_property_grid_property_t* pProp = &pData->arrProperties[iProperty];
	const xui_table_view_column_t* pColumn = xuiTableViewGetColumn(pData->pTableView, 1);
	if ( !pData->arrAccessibleRows[XUI_PROPERTY_GRID_CATEGORY_CAPACITY + iProperty] || !pColumn || !pColumn->bVisible )
		return XUI_ERROR_NOT_FOUND;
	if ( !__xuiPropertyGridCanInteract(pData->pTableView) || (pProp->iFlags & XUI_PROPERTY_FLAG_DISABLED) )
		return XUI_ERROR_INVALID_STATE;
	if ( __xuiPropertyGridAccessibleReadonly(pProp) ||
	     (iAction == XUI_ACCESSIBLE_ACTION_TOGGLE ? pProp->iType != XUI_TABLE_CELL_TYPE_BOOL :
	       pProp->iType == XUI_TABLE_CELL_TYPE_BOOL || !__xuiPropertyGridHasAccessibleValue(pProp)) )
		return XUI_ERROR_UNSUPPORTED;
	/* Do not let a direct write overwrite, commit or dismiss an editor's draft. */
	if ( pData->bClearing || xuiTableGridIsEditing(pData->pTableGrid) ) return XUI_ERROR_BUSY;
	return XUI_OK;
}

static int __xuiPropertyGridAccessibleEdit(xui_property_grid_data_t* pData, int iProperty, int iAction, const void* pPayload)
{
	int iRet = __xuiPropertyGridCheckAccessibleEdit(pData, iProperty, iAction);
	if ( iRet != XUI_OK ) return iRet;
	xui_widget pOwner = pData->pWidget;
	xui_context pContext = xuiWidgetGetContext(pOwner);
	uint64_t iGeneration = pData->iPropertyGeneration;
	const xui_property_grid_property_t* pProp = &pData->arrProperties[iProperty];
	int iType = pProp->iType;
	char sOld[XUI_PROPERTY_GRID_VALUE_CAPACITY], sValue[XUI_PROPERTY_GRID_VALUE_CAPACITY];
	const xui_accessible_value_t* pValue = pPayload;
	if ( iAction == XUI_ACCESSIBLE_ACTION_TOGGLE ) {
		strcpy(sValue, __xuiPropertyGridBoolValue(pProp->sValue) ? "false" : "true");
	} else {
		if ( !pValue || pValue->iSize < sizeof(*pValue) || pValue->iType != XUI_ACCESSIBLE_VALUE_TEXT || !pValue->sText )
			return XUI_ERROR_INVALID_ARGUMENT;
		iRet = __xuiPropertyGridNormalizeAccessibleValue(pProp, pValue->sText, sValue);
		if ( iRet != XUI_OK ) return iRet;
	}
	strcpy(sOld, pProp->sValue);
	int bAccepted = __xuiPropertyGridValidateValue(pData, iProperty, sValue, iType);
	if ( xuiInternalContextDestroyPending(pContext) || !__xuiPropertyGridWidgetAlive(pOwner, pData) ||
	     pData->iPropertyGeneration != iGeneration ) return XUI_ERROR_NOT_FOUND;
	iRet = __xuiPropertyGridCheckAccessibleEdit(pData, iProperty, iAction);
	if ( iRet != XUI_OK ) return iRet;
	if ( !bAccepted || strcmp(sOld, pProp->sValue) != 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	/* An application validator can alter the current editor rules. */
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_VALUE ) {
		char sChecked[XUI_PROPERTY_GRID_VALUE_CAPACITY];
		iRet = __xuiPropertyGridNormalizeAccessibleValue(pProp, sValue, sChecked);
		if ( iRet != XUI_OK || strcmp(sChecked, sValue) != 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( strcmp(sOld, sValue) == 0 ) return XUI_OK;
	iRet = xuiPropertyGridSetValue(pOwner, iProperty, sValue);
	if ( iRet == XUI_OK && !xuiInternalContextDestroyPending(pContext) &&
	     __xuiPropertyGridWidgetAlive(pOwner, pData) && pData->iPropertyGeneration == iGeneration &&
	     strcmp(pProp->sValue, sValue) == 0 )
		__xuiPropertyGridNotifyChange(pData, iProperty, sValue, iType);
	return iRet;
}

static int __xuiPropertyGridEditorProc(xui_widget pWidget, int iRow, int iColumn, const xui_table_view_cell_t* pCell, xui_rect_t tWorldRect, void* pUser)
{
	xui_property_grid_data_t* pData;
	xui_property_grid_property_t* pProp;
	xui_property_grid_action_proc onAction;
	void* pActionUser;
	xui_widget pOwner;
	char sId[XUI_PROPERTY_GRID_ID_CAPACITY];
	int iProperty;

	(void)pWidget;
	(void)pCell;
	pData = (xui_property_grid_data_t*)pUser;
	iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
	if ( (iColumn != 1) || !__xuiPropertyGridValidProperty(pData, iProperty) ) {
		return 0;
	}
	pProp = &pData->arrProperties[iProperty];
	pOwner = pData->pWidget;
	onAction = (pProp->onAction != NULL) ? pProp->onAction : pData->onAction;
	pActionUser = (pProp->onAction != NULL) ? pProp->pActionUser : pData->pActionUser;
	if ( onAction == NULL ) {
		return 0;
	}
	const void* slot = pProp->onAction != NULL ? &pProp->onAction : &pData->onAction;
	xui_context context = xuiWidgetGetContext(pOwner);
	uint64_t generation = pData->iPropertyGeneration;
	__xuiPropertyGridCopy(sId, (int)sizeof(sId), pProp->sId);
	xui_callback_snapshot_t snapshot = {0};
	int status = xuiInternalCallbackSnapshotBeginReturned(pOwner, slot, &pActionUser, &snapshot);
	int handled = 0;
	if ( status == XUI_OK && pData->iPropertyGeneration == generation )
		handled = onAction(pOwner, iProperty, sId, tWorldRect, pActionUser);
	status = __xuiPropertyGridFinishCallback(context, &snapshot, status, handled);
	return status == XUI_OK ? handled : 0;
}

static int __xuiPropertyGridEditorConfigProc(xui_widget pWidget, int iRow, int iColumn, int iType, xui_table_grid_editor_config_t* pConfig, void* pUser)
{
	xui_property_grid_data_t* pData;
	xui_property_grid_property_t* pProp;
	int iProperty;
	int i;

	(void)pWidget;
	(void)iType;
	pData = (xui_property_grid_data_t*)pUser;
	iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
	if ( (iColumn != 1) || !__xuiPropertyGridValidProperty(pData, iProperty) || (pConfig == NULL) ) {
		return 0;
	}
	pProp = &pData->arrProperties[iProperty];
	if ( pProp->bHasEditorConfig == 0 ) {
		return 0;
	}
	*pConfig = pProp->tEditorConfig;
	if ( pProp->iType == XUI_TABLE_CELL_TYPE_ENUM ) {
		if ( pConfig->bEnumUseValue ) {
			if ( !__xuiPropertyGridParseInt(pProp->sValue, &pConfig->iEnumSelectedValue) ) {
				pConfig->iEnumSelectedValue = __xuiPropertyGridEnumMissingValue(pConfig);
			}
		} else if ( pConfig->arrEnumItems != NULL ) {
			/* Both option formats store labels here. The configured index is a
			 * fallback, or a preference between enabled matches. */
			int iMatch = -1;
			for ( i = 0; i < pConfig->iEnumItemCount; i++ ) {
				if ( pConfig->arrEnumEnabled != NULL && !pConfig->arrEnumEnabled[i] ) continue;
				if ( pConfig->arrEnumItems[i] != NULL && strcmp(pConfig->arrEnumItems[i], pProp->sValue) == 0 ) {
					if ( i == pConfig->iEnumSelected ) return 1;
					if ( iMatch < 0 ) iMatch = i;
				}
			}
			if ( iMatch >= 0 ) pConfig->iEnumSelected = iMatch;
		}
	}
	return 1;
}

static void __xuiPropertyGridNotifySelect(xui_property_grid_data_t* pData, int iProperty)
{
	xui_property_grid_property_t* pProp;
	xui_property_grid_select_proc onSelect;
	xui_widget pWidget;
	char sId[XUI_PROPERTY_GRID_ID_CAPACITY];

	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ) {
		return;
	}
	pData->iSelectedProperty = iProperty;
	if ( pData->iSelectCount < INT_MAX ) pData->iSelectCount++;
	pProp = &pData->arrProperties[iProperty];
	pWidget = pData->pWidget;
	onSelect = pData->onSelect;
	__xuiPropertyGridCopy(sId, (int)sizeof(sId), pProp->sId);
	if ( onSelect != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onSelect, xui_property_grid_select_proc, pData->pSelectUser, pWidget, iProperty, sId);
		if ( !__xuiPropertyGridWidgetAlive(pWidget, pData) ) return;
	}
	if ( (pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_PANEL) ||
	     (pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH) ) {
		(void)xuiWidgetInvalidate(pData->pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
}

static void __xuiPropertyGridSelectProc(xui_widget pWidget, int iRow, int iColumn, int iSelectionMode, void* pUser)
{
	xui_property_grid_data_t* pData;
	int iProperty;

	(void)pWidget;
	(void)iColumn;
	(void)iSelectionMode;
	pData = (xui_property_grid_data_t*)pUser;
	iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
	__xuiPropertyGridNotifySelect(pData, iProperty);
}

static int __xuiPropertyGridHitCell(xui_property_grid_data_t* pData, const xui_event_t* pEvent, int* pRow, int* pColumn)
{
	xui_rect_t tTableWorld;
	float fLocalX;
	float fLocalY;

	if ( (pData == NULL) || (pData->pTableView == NULL) || (pEvent == NULL) ) {
		return 0;
	}
	tTableWorld = xuiWidgetGetWorldRect(pData->pTableView);
	fLocalX = pEvent->fX - tTableWorld.fX;
	fLocalY = pEvent->fY - tTableWorld.fY;
	return xuiTableViewGetItemAt(pData->pTableView, fLocalX, fLocalY, pRow, pColumn) == XUI_OK;
}

static int __xuiPropertyGridTableKey(xui_widget pTable, const xui_event_t* pEvent, void* pUser)
{
	xui_property_grid_data_t* pData = (xui_property_grid_data_t*)pUser;
	int iRow = -1;
	int iColumn = -1;
	int iCategory;
	int iProperty;
	int bExpanded;
	int iStep;
	int iRet;

	if ( pData == NULL || pEvent == NULL ||
	     !__xuiPropertyGridWidgetAlive(pData->pWidget, pData) ) return XUI_OK;
	if ( pEvent->iPhase == XUI_EVENT_PHASE_TARGET && __xuiPropertyGridCanInteract(pData->pWidget) &&
	     !xuiTableGridIsEditing(pData->pTableGrid) ) {
		const bool bActivation = pEvent->iKey == XUI_KEY_ENTER || pEvent->iKey == XUI_KEY_SPACE;
		/* Our wrapper handles activation before TableGrid can ignore a held key. */
		if ( bActivation && (pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) ) return XUI_EVENT_DISPATCH_STOP;
		(void)xuiTableViewGetSelectedCell(pTable, &iRow, &iColumn);
		if ( iRow < 0 ) (void)xuiTableViewGetActiveCell(pTable, &iRow, &iColumn);
		iCategory = __xuiPropertyGridVisibleRowCategory(pData, iRow);
		if ( __xuiPropertyGridValidCategory(pData, iCategory) &&
		     (pEvent->iKey == XUI_KEY_UP || pEvent->iKey == XUI_KEY_DOWN) ) {
			/* Category cells span both columns; property names are not editable.
			   Cross this boundary through the value column, not the name column. */
			iStep = pEvent->iKey == XUI_KEY_DOWN ? 1 : -1;
			for ( iRow += iStep; iRow >= 0 && iRow < pData->iVisibleCount; iRow += iStep ) {
				iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
				if ( __xuiPropertyGridValidProperty(pData, iProperty) ) {
					if ( (pData->arrProperties[iProperty].iFlags & XUI_PROPERTY_FLAG_DISABLED) != 0 ) continue;
					(void)xuiPropertyGridSetSelected(pData->pWidget, iProperty);
					__xuiPropertyGridNotifySelect(pData, iProperty);
					if ( !__xuiPropertyGridWidgetAlive(pData->pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
				} else {
					(void)xuiTableViewSetSelectedCell(pTable, iRow, 0);
				}
				(void)xuiTableViewEnsureCellVisible(pTable, iRow, iProperty >= 0 ? 1 : 0);
				return XUI_EVENT_DISPATCH_STOP;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( __xuiPropertyGridValidCategory(pData, iCategory) &&
		     (bActivation || pEvent->iKey == XUI_KEY_LEFT || pEvent->iKey == XUI_KEY_RIGHT) ) {
			bExpanded = pEvent->iKey == XUI_KEY_RIGHT ? 1 : pEvent->iKey == XUI_KEY_LEFT ? 0 : !pData->arrCategories[iCategory].bExpanded;
			iRet = xuiPropertyGridSetCategoryExpanded(pData->pWidget, iCategory, bExpanded);
			if ( iRet != XUI_OK || !__xuiPropertyGridWidgetAlive(pData->pWidget, pData) ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
			/* Rebuilding rows must not move keyboard selection off the category. */
			(void)xuiTableViewSetSelectedCell(pTable, iRow, 0);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( bActivation ) {
			iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
			if ( __xuiPropertyGridValidProperty(pData, iProperty) ) {
				(void)xuiPropertyGridBeginEdit(pData->pWidget, iProperty);
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
	}
	return pData->onTableKey != NULL ? pData->onTableKey(pTable, pEvent, pData->pTableKeyUser) : XUI_OK;
}

static int __xuiPropertyGridEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_property_grid_data_t* pData;
	int iRow;
	int iColumn;
	int iCategory;
	int iProperty;
	int iPressedProperty;

	(void)pUser;
	pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_CAPTURE_LOST ||
	     pEvent->iType == XUI_EVENT_ENABLED_CHANGED ||
	     pEvent->iType == XUI_EVENT_VISIBLE_CHANGED ) {
		/* Hiding the previous value editor must not cancel the name press. */
		if ( pEvent->iType == XUI_EVENT_POINTER_CAPTURE_LOST || pEvent->pTarget == pWidget )
			__xuiPropertyGridCancelPress(pData);
		return XUI_OK;
	}
	if ( pEvent->iPhase != XUI_EVENT_PHASE_CAPTURE ) {
		return XUI_OK;
	}
	if ( !__xuiPropertyGridCanInteract(pWidget) ) {
		__xuiPropertyGridCancelPress(pData);
		return XUI_OK;
	}
	if ( (pEvent->iType == XUI_EVENT_POINTER_DOWN) && (pEvent->iButton == XUI_POINTER_BUTTON_LEFT) ) {
		__xuiPropertyGridCancelPress(pData);
		iRow = -1;
		iColumn = -1;
		if ( __xuiPropertyGridHitCell(pData, pEvent, &iRow, &iColumn) ) {
			iCategory = __xuiPropertyGridVisibleRowCategory(pData, iRow);
			if ( __xuiPropertyGridValidCategory(pData, iCategory) ) {
				/* TableGrid quick-edits on release even if the press was consumed here. */
				pData->bOwnsPress = true;
				pData->iPressedPointerId = pEvent->iPointerId;
				(void)xuiPropertyGridSetCategoryExpanded(pWidget, iCategory, !pData->arrCategories[iCategory].bExpanded);
				return XUI_EVENT_DISPATCH_STOP;
			}
			if ( iColumn == 0 ) {
				iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
				if ( __xuiPropertyGridValidProperty(pData, iProperty) ) {
					int iEditingRow = -1;
					pData->bOwnsPress = true;
					pData->iPressedPointerId = pEvent->iPointerId;
					(void)xuiTableGridGetEditingCell(pData->pTableGrid, &iEditingRow, NULL);
					if ( iEditingRow >= 0 && iEditingRow != iRow ) {
						xui_context pContext = xuiWidgetGetContext(pWidget);
						uint64_t iGeneration = pData->iPropertyGeneration;
						/* This capture handler bypasses TableGrid's outside-editor commit. */
						if ( __xuiPropertyGridFinishEditForMutation(pWidget, pData, 1) != XUI_OK ||
						     xuiInternalContextDestroyPending(pContext) || !__xuiPropertyGridCanInteract(pWidget) ||
						     !pData->bOwnsPress || pData->iPressedPointerId != pEvent->iPointerId ||
						     pData->iPropertyGeneration != iGeneration ||
						     !__xuiPropertyGridHitCell(pData, pEvent, &iRow, &iColumn) || iColumn != 0 ||
						     __xuiPropertyGridVisibleRowProperty(pData, iRow) != iProperty ) {
							return XUI_EVENT_DISPATCH_STOP;
						}
					}
					if ( xuiPropertyGridSetSelected(pWidget, iProperty) != XUI_OK ||
					     !__xuiPropertyGridWidgetAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
					pData->iPressedProperty = iProperty;
					pData->iPressedPropertyGeneration = pData->iPropertyGeneration;
					__xuiPropertyGridNotifySelect(pData, iProperty);
					return XUI_EVENT_DISPATCH_STOP;
				}
			}
		}
	}
	if ( (pEvent->iType == XUI_EVENT_POINTER_UP) && (pEvent->iButton == XUI_POINTER_BUTTON_LEFT) ) {
		iRow = -1;
		iColumn = -1;
		int bHitCell = __xuiPropertyGridHitCell(pData, pEvent, &iRow, &iColumn);
		if ( !pData->bOwnsPress || pData->iPressedPointerId != pEvent->iPointerId ) {
			return bHitCell && __xuiPropertyGridVisibleRowCategory(pData, iRow) >= 0 ?
				XUI_EVENT_DISPATCH_STOP : XUI_OK;
		}
		iPressedProperty = pData->iPressedProperty;
		/* Selection already ran on press. Its callback may have changed rows or opened an editor. */
		int bQuickEdit = bHitCell && iColumn == 0 && iPressedProperty >= 0 &&
			pData->iPressedPropertyGeneration == pData->iPropertyGeneration &&
			pData->iSelectedProperty == iPressedProperty &&
			__xuiPropertyGridVisibleRowProperty(pData, iRow) == iPressedProperty &&
			!xuiTableGridIsEditing(pData->pTableGrid) &&
			xuiTableGridGetEditMode(pData->pTableGrid) == XUI_TABLE_GRID_EDIT_QUICK;
		__xuiPropertyGridCancelPress(pData);
		if ( bQuickEdit ) (void)xuiPropertyGridBeginEdit(pWidget, iPressedProperty);
		/* A rejected or superseded press also owns its release. */
		return XUI_EVENT_DISPATCH_STOP;
	}
	return XUI_OK;
}

static int __xuiPropertyGridRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_property_grid_data_t* pData;
	xui_property_grid_property_t* pProp;
	xui_proxy_t tProxy;
	xui_rect_t tRect;
	xui_rect_t tText;
	const char* sText;
	int iRet;

	(void)iStateId;
	(void)pUser;
	pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || (pDraw == NULL) || (xuiGetProxy(xuiWidgetGetContext(pWidget), &tProxy) != XUI_OK) ) {
		return XUI_OK;
	}
	tRect = xuiWidgetGetContentRect(pWidget);
	if ( tProxy.drawRectFill != NULL ) {
		iRet = tProxy.drawRectFill(&tProxy, pDraw, xuiInternalSnapRect(tRect), __xuiPropertyGridColors(pData)->iBackgroundColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( ((pData->iDescriptionMode != XUI_PROPERTY_GRID_DESCRIPTION_PANEL) && (pData->iDescriptionMode != XUI_PROPERTY_GRID_DESCRIPTION_BOTH)) ||
	     (pData->fDescriptionPanelHeight <= 0.0f) ||
	     (pData->tDescriptionRect.fW <= 0.0f) ||
	     (pData->tDescriptionRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	tRect = pData->tDescriptionRect;
	if ( tProxy.drawRectFill != NULL ) {
		iRet = tProxy.drawRectFill(&tProxy, pDraw, xuiInternalSnapRect(tRect), __xuiPropertyGridColors(pData)->iNameBackgroundColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( tProxy.drawLine != NULL ) {
		iRet = tProxy.drawLine(&tProxy, pDraw, tRect.fX, tRect.fY + 0.5f, tRect.fX + tRect.fW, tRect.fY + 0.5f, 1.0f, __xuiPropertyGridColors(pData)->iGridColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( !__xuiPropertyGridValidProperty(pData, pData->iSelectedProperty) || (tProxy.drawText == NULL) ) {
		return XUI_OK;
	}
	xui_font pFont = __xuiPropertyGridPaintFont(pData);
	if ( pFont == NULL ) return XUI_OK;
	pProp = &pData->arrProperties[pData->iSelectedProperty];
	sText = (pProp->sDescription[0] != '\0') ? pProp->sDescription : pProp->sName;
	tText = (xui_rect_t){tRect.fX + 8.0f, tRect.fY + 4.0f, __xuiPropertyGridMax(1.0f, tRect.fW - 16.0f), __xuiPropertyGridMax(1.0f, tRect.fH - 8.0f)};
	return tProxy.drawText(&tProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, xuiInternalSnapRect(tText), __xuiPropertyGridColors(pData)->iNameTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP | XUI_TEXT_CLIP);
}

static int __xuiPropertyGridPrepare(xui_widget pWidget, void* pUser)
{
	xui_property_grid_data_t* pData;
	xui_table_track_t tTrack;
	int bPanel;

	pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || (pData->pTableGrid == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	bPanel = ((pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_PANEL) ||
	          (pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH)) &&
	         (pData->fDescriptionPanelHeight > 0.0f);
	memset(&tTrack, 0, sizeof(tTrack));
	tTrack.iSizeMode = XUI_SIZE_FIXED;
	tTrack.fValue = bPanel ? pData->fDescriptionPanelHeight : 0.0f;
	tTrack.fMax = bPanel ? pData->fDescriptionPanelHeight : 0.0f;
	tTrack.fShrink = 1.0f;
	return xuiWidgetSetTableRow(pWidget, 1, &tTrack);
}

static int __xuiPropertyGridContextProc(xui_widget pWidget, int iPart, int iRow, int iColumn,
	float fX, float fY, void* pUser)
{
	xui_property_grid_data_t* pData = (xui_property_grid_data_t*)pUser;
	int iCategory = -1;
	int iProperty = -1;
	int iTargetPart = iPart;
	(void)pWidget;
	if ( pData == NULL || pData->onContext == NULL ||
	     !__xuiPropertyGridCanInteract(pData->pWidget) ) return XUI_OK;
	if ( iPart == XUI_CONTEXT_TARGET_ITEM ) {
		iCategory = __xuiPropertyGridVisibleRowCategory(pData, iRow);
		iProperty = __xuiPropertyGridVisibleRowProperty(pData, iRow);
		if ( iCategory >= 0 ) {
			iTargetPart = XUI_CONTEXT_TARGET_HEADER;
		} else if ( iProperty >= 0 ) {
			iTargetPart = (iColumn == 1) ? XUI_CONTEXT_TARGET_VALUE : XUI_CONTEXT_TARGET_ITEM;
		}
	}
	return __xuiOwnedInvoke_xuiPropertyGridSetContextMenu(pData->pWidget,pData,pData->onContext,pData->pContextUser ,iTargetPart,iCategory,iProperty,fX,fY);
}

static int __xuiPropertyGridLayoutComplete(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	xui_property_grid_data_t* pData;
	xui_rect_t tTable;
	float fDescriptionY;
	float fDescriptionHeight;

	(void)pUser;
	pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || (pData->pTableGrid == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tTable = xuiWidgetGetRect(pData->pTableGrid);
	fDescriptionY = tTable.fY + tTable.fH;
	fDescriptionHeight = __xuiPropertyGridMax(0.0f,
		tContentRect.fY + tContentRect.fH - fDescriptionY);
	if ( fDescriptionHeight > 0.0f &&
	     ((pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_PANEL) ||
	      (pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH)) ) {
		pData->tDescriptionRect = xuiInternalSnapRect((xui_rect_t){
			tContentRect.fX, fDescriptionY, tContentRect.fW, fDescriptionHeight});
	} else {
		pData->tDescriptionRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	return __xuiPropertyGridSyncColumns(pData);
}

static int __xuiPropertyGridUpdate(xui_widget pWidget, float fDelta, void* pUser)
{
	xui_property_grid_data_t* pData;

	(void)fDelta;
	(void)pUser;
	pData = __xuiPropertyGridGetData(pWidget);
	if ( pData != NULL && pData->bColumnSyncPending ) {
		return __xuiPropertyGridSyncColumns(pData);
	}
	return XUI_OK;
}

static void __xuiPropertyGridDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_TABLE;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
}

static int __xuiPropertyGridContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	(void)pWidget;
	(void)pUser;
	if ( pSize == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pSize->fX = 360.0f;
	pSize->fY = 240.0f;
	if ( tConstraint.fX >= 0.0f && tConstraint.fX < XUI_LAYOUT_UNBOUNDED &&
	     pSize->fX > tConstraint.fX ) pSize->fX = tConstraint.fX;
	if ( tConstraint.fY >= 0.0f && tConstraint.fY < XUI_LAYOUT_UNBOUNDED &&
	     pSize->fY > tConstraint.fY ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static int __xuiPropertyGridInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiPropertyGridEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiPropertyGridEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiPropertyGridEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiPropertyGridEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiPropertyGridEvent, NULL);
	return iRet;
}

static void __xuiPropertyGridCleanupInit(xui_widget pWidget,xui_property_grid_data_t* pData)
{
	if ( pData == NULL || pData->pTableGrid == NULL ) return;
	if ( xuiWidgetGetParent(pData->pTableGrid) != NULL ) {
		(void)xuiInternalWidgetDetachPart(pWidget,pData->pTableGrid);
	}
	(void)xuiInternalWidgetDestroyPart(pWidget,pData->pTableGrid);
	pData->pTableGrid = NULL;
	pData->pTableView = NULL;
	pData->onTableKey = NULL;
	pData->pTableKeyUser = NULL;
}

static int __xuiPropertyGridInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_property_grid_data_t* pData;
	const xui_property_grid_desc_t* pDesc;
	xui_table_grid_desc_t tGridDesc;
	xui_widget pFrame;
	xui_table_track_t tTrack;
	int iRet;

	(void)pUser;
	pData = (xui_property_grid_data_t*)pTypeData;
	pDesc = (const xui_property_grid_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiPropertyGridDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pData, 0, sizeof(*pData));
	pData->pWidget = pWidget;
	pData->iSelectedProperty = -1;
	pData->iPressedProperty = -1;
	pData->iPressedPointerId = (uint64_t)-1;
	__xuiPropertyGridApplyDesc(pData, pDesc);
	iRet = xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_TABLE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTableSize(pWidget, 2, 1);
	memset(&tTrack, 0, sizeof(tTrack));
	tTrack.iSizeMode = XUI_SIZE_FILL;
	tTrack.fMin = 20.0f;
	tTrack.fMax = XUI_LAYOUT_UNBOUNDED;
	tTrack.fWeight = 1.0f;
	tTrack.fShrink = 1.0f;
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTableRow(pWidget, 0, &tTrack);
	tTrack.fMin = 0.0f;
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTableColumn(pWidget, 0, &tTrack);
	if ( iRet != XUI_OK ) return iRet;
	memset(&tGridDesc, 0, sizeof(tGridDesc));
	tGridDesc.iSize = sizeof(tGridDesc);
	tGridDesc.arrColumns = pData->arrColumns;
	tGridDesc.iColumnCount = 2;
	tGridDesc.arrRows = pData->arrRows;
	tGridDesc.iRowCount = 0;
	tGridDesc.onCount = __xuiPropertyGridCountProc;
	tGridDesc.onCell = __xuiPropertyGridCellProc;
	tGridDesc.onSet = __xuiPropertyGridSetProc;
	tGridDesc.pAdapterUser = pData;
	tGridDesc.onValidate = __xuiPropertyGridValidateProc;
	tGridDesc.pValidateUser = pData;
	tGridDesc.onChange = __xuiPropertyGridChangeProc;
	tGridDesc.pChangeUser = pData;
	tGridDesc.onEditor = __xuiPropertyGridEditorProc;
	tGridDesc.pEditorUser = pData;
	tGridDesc.onEditorConfig = __xuiPropertyGridEditorConfigProc;
	tGridDesc.pEditorConfigUser = pData;
	tGridDesc.pFont = pData->pFont;
	tGridDesc.fDefaultColumnWidth = 120.0f;
	tGridDesc.fDefaultRowHeight = pData->fRowHeight;
	tGridDesc.fHeaderHeight = 0.0f;
	tGridDesc.iSelectionMode = XUI_TABLE_VIEW_SELECTION_CELL;
	tGridDesc.iEditMode = (pDesc != NULL && __xuiPropertyGridEditModeValid(pDesc->iEditMode)) ? pDesc->iEditMode : XUI_TABLE_GRID_EDIT_QUICK;
	tGridDesc.iScrollbarMode = (pDesc != NULL && __xuiPropertyGridScrollbarModeValid(pDesc->iScrollbarMode)) ?
		pDesc->iScrollbarMode : XUI_SCROLLBAR_MODE_COMPACT;
	iRet = xuiInternalTableGridCreatePart(pWidget,&pData->pTableGrid,&tGridDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetRect(pData->pTableGrid, (xui_rect_t){0.0f, 0.0f, 360.0f, 240.0f});
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pData->pTableGrid,NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pData->pTableGrid, XUI_FLOW_BLOCK);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pData->pTableGrid, XUI_SIZE_FILL, XUI_SIZE_FILL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pData->pTableGrid, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTableCell(pData->pTableGrid, 0, 0, 1, 1);
	if ( iRet != XUI_OK ) goto cleanup;
	pData->pTableView = xuiTableGridGetTableView(pData->pTableGrid);
	if ( pData->pTableView == NULL ) {
		iRet = XUI_ERROR_NOT_INITIALIZED;
		goto cleanup;
	}
	iRet = xuiTableGridSetContextMenu(pData->pTableGrid, __xuiPropertyGridContextProc, pData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetGetEventHandler(pData->pTableView, XUI_EVENT_KEY_DOWN, &pData->onTableKey, &pData->pTableKeyUser);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pData->pTableView, XUI_EVENT_KEY_DOWN, __xuiPropertyGridTableKey, pData);
	if ( iRet == XUI_OK ) iRet = xuiTableViewSetSelect(pData->pTableView, __xuiPropertyGridSelectProc, pData);
	if ( iRet == XUI_OK ) iRet = xuiTableViewSetMergeProvider(pData->pTableView, __xuiPropertyGridMergeProc, pData);
	if ( iRet != XUI_OK ) goto cleanup;
	pFrame = xuiTableViewGetFrameWidget(pData->pTableView);
	if ( pFrame != NULL ) {
		iRet = xuiScrollFrameSetScrollbarPolicy(pFrame, XUI_SCROLLBAR_POLICY_HIDDEN, XUI_SCROLLBAR_POLICY_AUTO);
	}
	if ( iRet == XUI_OK ) iRet = xuiTableGridSetSelectionMode(pData->pTableGrid, XUI_TABLE_VIEW_SELECTION_CELL);
	if ( iRet == XUI_OK ) iRet = xuiTableGridSetDefaultMetrics(pData->pTableGrid, 120.0f, pData->fRowHeight, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pWidget, XUI_FLOW_ABSOLUTE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_VISIBLE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPadding(pWidget, (xui_thickness_t){0.0f, 0.0f, 0.0f, 0.0f});
	if ( iRet != XUI_OK ) goto cleanup;
	iRet = __xuiPropertyGridApplyStyle(pData);
	if ( iRet == XUI_OK ) iRet = __xuiPropertyGridSyncColumns(pData);
	if ( iRet != XUI_OK ) goto cleanup;
	iRet = __xuiPropertyGridInitEvents(pWidget);
	if ( iRet == XUI_OK ) iRet = __xuiPropertyGridInitAccessibility(pData);
	if ( iRet == XUI_OK ) return XUI_OK;

cleanup:
	__xuiPropertyGridCleanupInit(pWidget,pData);
	return iRet;
}

static void __xuiPropertyGridDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_property_grid_data_t* pData;

	(void)pWidget;
	(void)pUser;
	pData = (xui_property_grid_data_t*)pTypeData;
	if ( pData != NULL ) {
		__xuiPropertyGridFreeOwnedEditors(pData, pData->iPropertyCount);
		memset(pData, 0, sizeof(*pData));
	}
}

static xui_property_grid_data_t* __xuiPropertyGridGetData(xui_widget pWidget)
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
	pType = xuiWidgetFindType(pContext, "propertygrid");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_property_grid_data_t*)xuiWidgetGetTypeData(pWidget);
}

XUI_API xui_widget_type xuiPropertyGridGetType(xui_context pContext)
{
	xui_widget_type pType;
	xui_widget_type_desc_t tDesc;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "propertygrid");
	if ( pType != NULL ) {
		pType->onPreparePaint = __xuiPropertyGridPreparePaint;
		__xuiPropertyGridRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "propertygrid";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iTypeDataSize = sizeof(xui_property_grid_data_t);
	tDesc.onInit = __xuiPropertyGridInit;
	tDesc.onDestroy = __xuiPropertyGridDestroy;
	tDesc.onContentMeasure = __xuiPropertyGridContentMeasure;
	tDesc.onLayoutPrepare = __xuiPropertyGridPrepare;
	tDesc.onLayoutComplete = __xuiPropertyGridLayoutComplete;
	tDesc.onCacheRender = __xuiPropertyGridRender;
	tDesc.onUpdate = __xuiPropertyGridUpdate;
	__xuiPropertyGridDefaultLayout(&tDesc.tLayout);
	if ( xuiWidgetRegisterType(pContext, &pType, &tDesc) != XUI_OK ) {
		return NULL;
	}
	__xuiPropertyGridRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiPropertyGridPreparePaint;
	static const size_t fontOffsets[] = {offsetof(xui_property_grid_data_t, pFont)};
	pType->pFontOffsets = fontOffsets;
	pType->iFontSlotCount = sizeof(fontOffsets) / sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;
	return pType;
}

XUI_API int xuiPropertyGridCreate(xui_context pContext, xui_widget* ppWidget, const xui_property_grid_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiPropertyGridDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiPropertyGridGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API xui_widget xuiPropertyGridGetTableGrid(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL) ? pData->pTableGrid : NULL;
}

XUI_API xui_widget xuiPropertyGridGetTableView(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL) ? pData->pTableView : NULL;
}

/* The callback directory keys these slots by their stable addresses inside
 * the fixed property array. Keep widget-wide registrations in the directory. */
static xui_callback_binding_t* __xuiPropertyGridDetachCallbacks(xui_widget widget, xui_property_grid_data_t* data, int count)
{
	xui_callback_binding_t* retired = NULL;
	xui_callback_binding_t** tail = &retired;
	uintptr_t base = (uintptr_t)data->arrProperties;
	uintptr_t end = (uintptr_t)(data->arrProperties + count);
	xui_callback_binding_t** current = &widget->pEventOwners->pBindings;
	while ( *current ) {
		xui_callback_binding_t* binding = *current;
		uintptr_t address = (uintptr_t)binding->pSlot;
		size_t offset = (address - base) % sizeof(*data->arrProperties);
		if ( address >= base && address < end &&
		     (offset == offsetof(xui_property_grid_property_t, onAction) ||
		      offset == offsetof(xui_property_grid_property_t, onRender)) ) {
			*current = binding->pNext;
			*tail = binding;
			tail = &binding->pNext;
		} else {
			current = &binding->pNext;
		}
	}
	*tail = NULL;
	return retired;
}

XUI_API int xuiPropertyGridClear(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bClearing ) return XUI_ERROR_BUSY;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_call_scope_t scope = {0};
	int iRet = xuiCallScopeBegin(pContext, &scope);
	if ( iRet != XUI_OK ) return iRet;
	pData->bClearing = true;
	iRet = __xuiPropertyGridFinishEditForMutation(pWidget, pData, 0);
	if ( iRet != XUI_OK ) goto done;
	int iOldCategoryCount = pData->iCategoryCount;
	int iOldPropertyCount = pData->iPropertyCount;
	int iOldSelectedProperty = pData->iSelectedProperty;
	pData->iCategoryCount = 0;
	pData->iPropertyCount = 0;
	pData->iSelectedProperty = -1;
	iRet = __xuiPropertyGridRebuildVisible(pData);
	if ( iRet != XUI_OK ) {
		pData->iCategoryCount = iOldCategoryCount;
		pData->iPropertyCount = iOldPropertyCount;
		pData->iSelectedProperty = iOldSelectedProperty;
		goto done;
	}
	xui_callback_binding_t* retired = NULL;
	if ( iOldPropertyCount && pWidget->pEventOwners && pWidget->pEventOwners->pBindings ) {
		/* Row preparation can call the backend. Only the allocation-free
		 * directory publication runs inside the ownership mutation. */
		xrtownershipscope mutation = {0};
		if ( !xrtOwnershipMutationBegin(&mutation) ) abort();
		retired = __xuiPropertyGridDetachCallbacks(pWidget, pData, iOldPropertyCount);
		if ( !xrtOwnershipScopeEnd(&mutation) ) abort();
	}
	__xuiPropertyGridFreeOwnedEditors(pData, iOldPropertyCount);
	memset(pData->arrCategories, 0, sizeof(pData->arrCategories));
	memset(pData->arrProperties, 0, sizeof(pData->arrProperties));
#if defined(_WIN32)
	uint64_t iOldAccessibleBase = __xuiPropertyGridAccessibleBase(pData);
#endif
	++pData->iPropertyGeneration;
#if defined(_WIN32)
	xuiInternalNativeAccessibilityRetireVirtualNodes(pData->pTableView, iOldAccessibleBase,
		__xuiPropertyGridAccessibleBase(pData) - 1u);
#endif
	pData->bClearing = false;
	/* Drop may reenter and reuse the just-cleared property indices. Every old
	 * slot has already been detached, so a new registration is independent. */
	xerror* first = xrtTakeError();
	if ( first ) iRet = XUI_ERROR_CALLBACK_FAILED;
	xuiInternalContextRecordOutcome(pContext, iRet, first);
	while ( retired ) {
		xui_callback_binding_t* binding = retired;
		retired = binding->pNext;
		xui_callback_owner_t owner = binding->tOwner;
		xrtFree(binding);
		xuiInternalContextCleanupOutcome(pContext, xuiInternalCallbackOwnerDropOutcome(pContext, &owner, iRet, first), &iRet, &first);
	}
	return xuiInternalCallScopeEndRestored(&scope, iRet, first);

done:
	pData->bClearing = false;
	return xuiInternalCallScopeEndRestored(&scope, iRet, xrtTakeError());
}

XUI_API int xuiPropertyGridAddCategory(xui_widget pWidget, const char* sId, const char* sName, int bExpanded)
{
	xui_property_grid_data_t* pData;
	xui_property_grid_category_t* pCategory;
	xui_context pContext;
	const char* sEffectiveId;
	int iIndex;
	int iRet;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return -1;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || pData->bClearing || (pData->iCategoryCount >= XUI_PROPERTY_GRID_CATEGORY_CAPACITY) ) {
		xuiInternalOperationLeave(pContext);
		return -1;
	}
	sEffectiveId = ((sId != NULL) && (sId[0] != '\0')) ? sId : sName;
	if ( sEffectiveId == NULL || sEffectiveId[0] == '\0' ||
	     strlen(sEffectiveId) >= XUI_PROPERTY_GRID_ID_CAPACITY ) {
		xuiInternalOperationLeave(pContext);
		return -1;
	}
	if ( sEffectiveId != NULL && sEffectiveId[0] != '\0' &&
	     xuiPropertyGridFindCategory(pWidget, sEffectiveId) >= 0 ) {
		xuiInternalOperationLeave(pContext);
		return -1;
	}
	iRet = __xuiPropertyGridFinishEditForMutation(pWidget, pData, 1);
	if ( iRet != XUI_OK ) {
		xuiInternalOperationLeave(pContext);
		return -1;
	}
	iIndex = pData->iCategoryCount++;
	pCategory = &pData->arrCategories[iIndex];
	memset(pCategory, 0, sizeof(*pCategory));
	__xuiPropertyGridCopy(pCategory->sId, sizeof(pCategory->sId), ((sId != NULL) && (sId[0] != '\0')) ? sId : sName);
	__xuiPropertyGridCopy(pCategory->sName, sizeof(pCategory->sName), ((sName != NULL) && (sName[0] != '\0')) ? sName : pCategory->sId);
	pCategory->bExpanded = bExpanded != 0;
	iRet = __xuiPropertyGridRebuildVisible(pData);
	if ( iRet != XUI_OK ) {
		pData->iCategoryCount--;
		memset(pCategory, 0, sizeof(*pCategory));
		xuiInternalOperationLeave(pContext);
		return -1;
	}
	xuiInternalOperationLeave(pContext);
	return iIndex;
}

XUI_API int xuiPropertyGridAddProperty(xui_widget pWidget, int iCategory, const xui_property_desc_t* pDesc)
{
	xui_property_grid_data_t* pData;
	xui_property_grid_property_t* pProp;
	xui_context pContext;
	int iIndex;
	int iRet;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return -1;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || pData->bClearing || (pDesc == NULL) || !__xuiPropertyGridValidCategory(pData, iCategory) ||
	     (pData->iPropertyCount >= XUI_PROPERTY_GRID_PROPERTY_CAPACITY) ) {
		xuiInternalOperationLeave(pContext);
		return -1;
	}
	if ( (pDesc->sId == NULL) || (pDesc->sId[0] == '\0') || (xuiPropertyGridFindProperty(pWidget, pDesc->sId) >= 0) ) {
		xuiInternalOperationLeave(pContext);
		return -1;
	}
	if ( strlen(pDesc->sId) >= XUI_PROPERTY_GRID_ID_CAPACITY ) {
		xuiInternalOperationLeave(pContext);
		return -1;
	}
	iRet = __xuiPropertyGridFinishEditForMutation(pWidget, pData, 1);
	if ( iRet != XUI_OK ) {
		xuiInternalOperationLeave(pContext);
		return -1;
	}
	iIndex = pData->iPropertyCount++;
	pProp = &pData->arrProperties[iIndex];
	memset(pProp, 0, sizeof(*pProp));
	__xuiPropertyGridCopy(pProp->sId, sizeof(pProp->sId), pDesc->sId);
	__xuiPropertyGridCopy(pProp->sName, sizeof(pProp->sName), ((pDesc->sName != NULL) && (pDesc->sName[0] != '\0')) ? pDesc->sName : pDesc->sId);
	__xuiPropertyGridCopy(pProp->sDescription, sizeof(pProp->sDescription), pDesc->sDescription);
	__xuiPropertyGridCopy(pProp->sValue, sizeof(pProp->sValue), pDesc->sValue);
	__xuiPropertyGridCopy(pProp->sDefaultValue, sizeof(pProp->sDefaultValue), pDesc->sDefaultValue);
	pProp->iCategory = iCategory;
	pProp->iType = pDesc->iType;
	if ( (pProp->iType < XUI_TABLE_CELL_TYPE_TEXT) || (pProp->iType > XUI_TABLE_CELL_TYPE_IMAGE) ) {
		pProp->iType = XUI_TABLE_CELL_TYPE_TEXT;
	}
	pProp->iFlags = pDesc->iFlags;
	pProp->bAutoDirty = (pProp->sDefaultValue[0] != '\0');
	pData->arrCategories[iCategory].iPropertyCount++;
	iRet = __xuiPropertyGridRebuildVisible(pData);
	if ( iRet != XUI_OK ) {
		pData->arrCategories[iCategory].iPropertyCount--;
		pData->iPropertyCount--;
		memset(pProp, 0, sizeof(*pProp));
		memset(&pData->arrEditorOwned[iIndex], 0, sizeof(pData->arrEditorOwned[iIndex]));
		xuiInternalOperationLeave(pContext);
		return -1;
	}
	xuiInternalOperationLeave(pContext);
	return iIndex;
}

XUI_API int xuiPropertyGridFindCategory(xui_widget pWidget, const char* sId)
{
	xui_property_grid_data_t* pData;
	int i;

	pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || (sId == NULL) || (sId[0] == '\0') ) {
		return -1;
	}
	for ( i = 0; i < pData->iCategoryCount; i++ ) {
		if ( strcmp(pData->arrCategories[i].sId, sId) == 0 ) {
			return i;
		}
	}
	return -1;
}

XUI_API int xuiPropertyGridFindProperty(xui_widget pWidget, const char* sId)
{
	xui_property_grid_data_t* pData;
	int i;

	pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || (sId == NULL) || (sId[0] == '\0') ) {
		return -1;
	}
	for ( i = 0; i < pData->iPropertyCount; i++ ) {
		if ( strcmp(pData->arrProperties[i].sId, sId) == 0 ) {
			return i;
		}
	}
	return -1;
}

XUI_API int xuiPropertyGridSetCategoryExpanded(xui_widget pWidget, int iCategory, int bExpanded)
{
	xui_context pContext;
	xui_property_grid_data_t* pData;
	uint64_t iGeneration;
	int bOldExpanded;
	int iRet;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	pData = __xuiPropertyGridGetData(pWidget);
	iRet = XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiPropertyGridValidCategory(pData, iCategory) ) {
		goto done;
	}
	bExpanded = bExpanded != 0;
	iRet = XUI_OK;
	if ( pData->arrCategories[iCategory].bExpanded == bExpanded ) {
		goto done;
	}
	iGeneration = pData->iPropertyGeneration;
	iRet = __xuiPropertyGridFinishEditForMutation(pWidget, pData, 1);
	if ( iRet != XUI_OK ) goto done;
	if ( pData->iPropertyGeneration != iGeneration ) {
		iRet = XUI_ERROR_NOT_FOUND;
		goto done;
	}
	bOldExpanded = pData->arrCategories[iCategory].bExpanded;
	if ( bOldExpanded == bExpanded ) goto done;
	pData->arrCategories[iCategory].bExpanded = bExpanded;
	iRet = __xuiPropertyGridRebuildVisible(pData);
	/* Content-size changes can synchronously cancel an active drag. Never
	 * roll back or notify against a category replaced during that callback. */
	if ( !__xuiPropertyGridWidgetAlive(pWidget, pData) ) {
		iRet = XUI_ERROR_INVALID_STATE;
		goto done;
	}
	if ( pData->iPropertyGeneration != iGeneration ) {
		iRet = XUI_ERROR_NOT_FOUND;
		goto done;
	}
	if ( pData->arrCategories[iCategory].bExpanded != bExpanded ) {
		if ( iRet == XUI_OK ) iRet = XUI_ERROR_INVALID_STATE;
		goto done;
	}
	if ( iRet != XUI_OK ) {
		pData->arrCategories[iCategory].bExpanded = bOldExpanded;
		goto done;
	}
	if ( pData->iToggleCount < INT_MAX ) pData->iToggleCount++;
#if defined(_WIN32)
	xuiInternalNativeAccessibilityNotifyVirtualExpandCollapseState(pData->pTableView,
		__xuiPropertyGridAccessibleBase(pData) + 2u * (uint64_t)iCategory, bOldExpanded, bExpanded);
#endif
done:
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPropertyGridGetCategoryExpanded(xui_widget pWidget, int iCategory)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return __xuiPropertyGridValidCategory(pData, iCategory) ? pData->arrCategories[iCategory].bExpanded : 0;
}

static int __xuiPropertyGridStoreSelection(xui_property_grid_data_t* pData, int iProperty)
{
	int iOldProperty = pData->iSelectedProperty;
	pData->iSelectedProperty = iProperty;
	for ( int iRow = 0; iRow < pData->iVisibleCount; iRow++ ) {
		pData->arrRows[iRow].bSelected = (__xuiPropertyGridVisibleRowProperty(pData, iRow) == iProperty);
	}
	if ( iOldProperty != iProperty && __xuiPropertyGridDescriptionHasPanel(pData->iDescriptionMode) ) {
		return xuiWidgetInvalidate(pData->pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return XUI_OK;
}

XUI_API int xuiPropertyGridSetSelected(xui_widget pWidget, int iProperty)
{
	xui_property_grid_data_t* pData;
	int iRow;
	int iRet;

	pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ) {
		iProperty = -1;
	}
	iRow = __xuiPropertyGridVisiblePropertyRow(pData, iProperty);
	if ( (iRow >= 0) && (pData->pTableView != NULL) ) {
		iRet = xuiTableViewSetSelectedCell(pData->pTableView, iRow, 1);
	} else if ( pData->pTableView != NULL ) {
		iRet = xuiTableViewSetSelectedCell(pData->pTableView, -1, -1);
	} else {
		iRet = XUI_OK;
	}
	if ( iRet != XUI_OK ) return iRet;
	return __xuiPropertyGridStoreSelection(pData, iProperty);
}

XUI_API int xuiPropertyGridGetSelected(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL) ? pData->iSelectedProperty : -1;
}

XUI_API int xuiPropertyGridGetCategoryCount(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL) ? pData->iCategoryCount : 0;
}

XUI_API int xuiPropertyGridGetPropertyCount(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL) ? pData->iPropertyCount : 0;
}

XUI_API int xuiPropertyGridGetVisibleCount(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL) ? pData->iVisibleCount : 0;
}

XUI_API int xuiPropertyGridGetVisibleProperty(xui_widget pWidget, int iVisible)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return __xuiPropertyGridVisibleRowProperty(pData, iVisible);
}

XUI_API int xuiPropertyGridSetValue(xui_widget pWidget, int iProperty, const char* sValue)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	char sNormalized[XUI_PROPERTY_GRID_VALUE_CAPACITY];
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_property_grid_property_t* pProp = &pData->arrProperties[iProperty];
	__xuiPropertyGridCopy(sNormalized, (int)sizeof(sNormalized), sValue);
	if ( strcmp(pProp->sValue, sNormalized) == 0 ) return XUI_OK;
	int iRet = __xuiPropertyGridInvalidateCells(pData);
	if ( iRet != XUI_OK ) return iRet;
#if defined(_WIN32)
	xui_context pContext = xuiWidgetGetContext(pWidget);
	bool bValue = __xuiPropertyGridHasAccessibleValue(pProp);
	bool bBool = pProp->iType == XUI_TABLE_CELL_TYPE_BOOL;
	uint64_t iNode = 0;
	if ( (bValue || bBool) && xuiInternalNativeAccessibilityListening(pContext) ) {
		int iRow = pData->arrAccessibleRows[XUI_PROPERTY_GRID_CATEGORY_CAPACITY + iProperty] - 1;
		const xui_table_view_column_t* pColumn = xuiTableViewGetColumn(pData->pTableView, 1);
		if ( iRow >= 0 && pColumn && pColumn->bVisible )
			iNode = __xuiPropertyGridAccessibleCellId(pData, iRow, 1);
	}
	bool bBefore = bBool && iNode && __xuiPropertyGridBoolValue(pProp->sValue);
	char sPrevious[XUI_PROPERTY_GRID_VALUE_CAPACITY];
	if ( iNode && !bBool ) strcpy(sPrevious, pProp->sValue);
#endif
	memcpy(pProp->sValue, sNormalized, strlen(sNormalized) + 1u);
	if ( pData->pTableView != NULL ) xuiInternalAccessibilityQueue(pData->pTableView, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
#if defined(_WIN32)
	if ( iNode ) {
		xui_widget pView = pData->pTableView;
		xuiInternalOperationEnter(pContext);
		if ( bBool ) {
			bool bAfter = __xuiPropertyGridBoolValue(sNormalized);
			if ( bBefore != bAfter ) {
				if ( bValue ) xuiInternalNativeAccessibilityNotifyVirtualValue(pContext, pView, iNode,
					bBefore ? "true" : "false", bAfter ? "true" : "false");
				else xuiInternalNativeAccessibilityNotifyVirtualToggleState(pView, iNode, bBefore, bAfter);
			}
		} else {
			xuiInternalNativeAccessibilityNotifyVirtualValue(pContext, pView, iNode, sPrevious, sNormalized);
		}
		xuiInternalOperationLeave(pContext);
	}
#endif
	return XUI_OK;
}

XUI_API const char* xuiPropertyGridGetValue(xui_widget pWidget, int iProperty)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return __xuiPropertyGridValidProperty(pData, iProperty) ? pData->arrProperties[iProperty].sValue : NULL;
}

XUI_API int xuiPropertyGridGetBool(xui_widget pWidget, int iProperty, int bDefault)
{
	const char* sValue = xuiPropertyGridGetValue(pWidget, iProperty);
	int bValue;
	return __xuiPropertyGridParseBool(sValue, &bValue) ? bValue : (bDefault != 0);
}

XUI_API int xuiPropertyGridSetBool(xui_widget pWidget, int iProperty, int bValue)
{
	return xuiPropertyGridSetValue(pWidget, iProperty, bValue ? "true" : "false");
}

XUI_API int xuiPropertyGridGetInt(xui_widget pWidget, int iProperty, int iDefault)
{
	const char* sValue = xuiPropertyGridGetValue(pWidget, iProperty);
	int iValue;
	return __xuiPropertyGridParseInt(sValue, &iValue) ? iValue : iDefault;
}

XUI_API int xuiPropertyGridSetInt(xui_widget pWidget, int iProperty, int iValue)
{
	char sValue[32];
	snprintf(sValue, sizeof(sValue), "%d", iValue);
	return xuiPropertyGridSetValue(pWidget, iProperty, sValue);
}

XUI_API float xuiPropertyGridGetFloat(xui_widget pWidget, int iProperty, float fDefault)
{
	const char* sValue = xuiPropertyGridGetValue(pWidget, iProperty);
	float fValue;
	return __xuiPropertyGridParseFloat(sValue, &fValue) ? fValue : fDefault;
}

XUI_API int xuiPropertyGridSetFloat(xui_widget pWidget, int iProperty, float fValue)
{
	char sValue[48];
	if ( !isfinite(fValue) ) return XUI_ERROR_INVALID_ARGUMENT;
	snprintf(sValue, sizeof(sValue), "%.6g", fValue);
	return xuiPropertyGridSetValue(pWidget, iProperty, sValue);
}

XUI_API uint32_t xuiPropertyGridGetColor(xui_widget pWidget, int iProperty, uint32_t iDefault)
{
	const char* sValue;
	uint32_t iColor;

	sValue = xuiPropertyGridGetValue(pWidget, iProperty);
	if ( (sValue != NULL) && __xuiPropertyGridParseColor(sValue, &iColor) ) {
		return iColor;
	}
	return iDefault;
}

XUI_API int xuiPropertyGridSetColor(xui_widget pWidget, int iProperty, uint32_t iColor)
{
	char sValue[16];
	__xuiPropertyGridFormatColor(iColor, sValue, (int)sizeof(sValue));
	return xuiPropertyGridSetValue(pWidget, iProperty, sValue);
}

XUI_API int xuiPropertyGridSetPropertyFlags(xui_widget pWidget, int iProperty, int iFlags)
{
	xui_context pContext;
	xui_property_grid_data_t* pData;
	int iOldFlags;
	int iOldSelectedProperty;
	int iChanged;
	int iRet;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	pData = __xuiPropertyGridGetData(pWidget);
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ) {
		xuiInternalOperationLeave(pContext);
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iChanged = pData->arrProperties[iProperty].iFlags ^ iFlags;
	if ( iChanged == 0 ) {
		xuiInternalOperationLeave(pContext);
		return XUI_OK;
	}
	if ( (iChanged & (XUI_PROPERTY_FLAG_HIDDEN | XUI_PROPERTY_FLAG_DISABLED | XUI_PROPERTY_FLAG_READONLY)) != 0 ) {
		iRet = __xuiPropertyGridFinishEditForMutation(pWidget, pData, 1);
		if ( iRet != XUI_OK ) {
			xuiInternalOperationLeave(pContext);
			return iRet;
		}
	}
	if ( (iChanged & XUI_PROPERTY_FLAG_HIDDEN) != 0 ) {
		iOldFlags = pData->arrProperties[iProperty].iFlags;
		iOldSelectedProperty = pData->iSelectedProperty;
		pData->arrProperties[iProperty].iFlags = iFlags;
		if ( (iFlags & XUI_PROPERTY_FLAG_HIDDEN) != 0 && pData->iSelectedProperty == iProperty ) {
			pData->iSelectedProperty = -1;
		}
		iRet = __xuiPropertyGridRebuildVisible(pData);
		if ( iRet != XUI_OK ) {
			pData->arrProperties[iProperty].iFlags = iOldFlags;
			pData->iSelectedProperty = iOldSelectedProperty;
			xuiInternalOperationLeave(pContext);
			return iRet;
		}
	} else {
		iRet = __xuiPropertyGridInvalidateCells(pData);
		if ( iRet != XUI_OK ) {
			xuiInternalOperationLeave(pContext);
			return iRet;
		}
		pData->arrProperties[iProperty].iFlags = iFlags;
	}
	xuiInternalOperationLeave(pContext);
	return XUI_OK;
}

XUI_API int xuiPropertyGridGetPropertyFlags(xui_widget pWidget, int iProperty)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return __xuiPropertyGridValidProperty(pData, iProperty) ? pData->arrProperties[iProperty].iFlags : 0;
}

XUI_API int xuiPropertyGridSetEditorConfig(xui_widget pWidget, int iProperty, const xui_table_grid_editor_config_t* pConfig)
{
	xui_context pContext;
	xui_property_grid_data_t* pData;
	xui_property_grid_property_t* pProp;
	xui_property_grid_editor_owned_t tOwned;
	xui_property_grid_editor_owned_t* pOwned;
	char sPropertyId[XUI_PROPERTY_GRID_ID_CAPACITY];
	int i;
	int iCount = 0;
	int iRet;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	pData = __xuiPropertyGridGetData(pWidget);
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) || !__xuiPropertyGridEditorConfigValid(pConfig) ) {
		xuiInternalOperationLeave(pContext);
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pProp = &pData->arrProperties[iProperty];
	if ( pConfig == NULL && pProp->bHasEditorConfig == 0 ) {
		xuiInternalOperationLeave(pContext);
		return XUI_OK;
	}
	__xuiPropertyGridCopy(sPropertyId, (int)sizeof(sPropertyId), pProp->sId);
	if ( pConfig != NULL ) {
		iCount = pConfig->iEnumItemCount;
		iRet = __xuiPropertyGridCopyOwnedEditor(&tOwned, pConfig, iCount);
		if ( iRet != XUI_OK ) {
			xuiInternalOperationLeave(pContext);
			return iRet;
		}
	}
	iRet = __xuiPropertyGridFinishEditForMutation(pWidget, pData, 1);
	if ( iRet != XUI_OK ) {
		if ( pConfig != NULL ) __xuiPropertyGridFreeOwnedEditor(&tOwned);
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ||
	     strcmp(pData->arrProperties[iProperty].sId, sPropertyId) != 0 ) {
		if ( pConfig != NULL ) __xuiPropertyGridFreeOwnedEditor(&tOwned);
		xuiInternalOperationLeave(pContext);
		return XUI_ERROR_INVALID_STATE;
	}
	pProp = &pData->arrProperties[iProperty];
	iRet = __xuiPropertyGridInvalidateCells(pData);
	if ( iRet != XUI_OK ) {
		if ( pConfig != NULL ) __xuiPropertyGridFreeOwnedEditor(&tOwned);
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	if ( pConfig == NULL ) {
		__xuiPropertyGridFreeOwnedEditor(&pData->arrEditorOwned[iProperty]);
		memset(&pProp->tEditorConfig, 0, sizeof(pProp->tEditorConfig));
		memset(pProp->arrEnumItems, 0, sizeof(pProp->arrEnumItems));
		memset(pProp->arrEnumItemData, 0, sizeof(pProp->arrEnumItemData));
		memset(pProp->arrEnumEnabled, 0, sizeof(pProp->arrEnumEnabled));
		pProp->bHasEditorConfig = 0;
		if ( pData->pTableView != NULL ) {
			xuiInternalAccessibilityQueue(pData->pTableView, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
		}
		xuiInternalOperationLeave(pContext);
		return XUI_OK;
	}
	__xuiPropertyGridFreeOwnedEditor(&pData->arrEditorOwned[iProperty]);
	pData->arrEditorOwned[iProperty] = tOwned;
	pOwned = &pData->arrEditorOwned[iProperty];
	memset(pProp->arrEnumItems, 0, sizeof(pProp->arrEnumItems));
	memset(pProp->arrEnumItemData, 0, sizeof(pProp->arrEnumItemData));
	memset(pProp->arrEnumEnabled, 0, sizeof(pProp->arrEnumEnabled));
	pProp->tEditorConfig = *pConfig;
	if ( (pConfig->arrEnumItemData != NULL) && (pConfig->iEnumItemCount > 0) ) {
		for ( i = 0; i < iCount; i++ ) {
			pProp->arrEnumItemData[i] = pConfig->arrEnumItemData[i];
			pProp->arrEnumItemData[i].sText = pOwned->arrEnumText[i];
			if ( pConfig->arrEnumEnabled != NULL ) {
				pProp->arrEnumItemData[i].bEnabled = pConfig->arrEnumEnabled[i];
			}
			pProp->arrEnumItems[i] = pProp->arrEnumItemData[i].sText;
			pProp->arrEnumEnabled[i] = pProp->arrEnumItemData[i].bEnabled;
		}
		pProp->tEditorConfig.arrEnumItemData = pProp->arrEnumItemData;
		pProp->tEditorConfig.arrEnumItems = pProp->arrEnumItems;
		pProp->tEditorConfig.arrEnumEnabled = pProp->arrEnumEnabled;
		pProp->tEditorConfig.iEnumItemCount = iCount;
	} else if ( (pConfig->arrEnumItems != NULL) && (pConfig->iEnumItemCount > 0) ) {
		for ( i = 0; i < iCount; i++ ) {
			pProp->arrEnumItems[i] = pOwned->arrEnumText[i];
			pProp->arrEnumEnabled[i] = (pConfig->arrEnumEnabled != NULL) ? pConfig->arrEnumEnabled[i] : 1;
		}
		pProp->tEditorConfig.arrEnumItems = pProp->arrEnumItems;
		pProp->tEditorConfig.arrEnumEnabled = (pConfig->arrEnumEnabled != NULL) ? pProp->arrEnumEnabled : NULL;
		pProp->tEditorConfig.iEnumItemCount = iCount;
	}
	if ( (pConfig->arrEnumEnabled != NULL) && (pProp->tEditorConfig.iEnumItemCount > 0) ) {
		iCount = pProp->tEditorConfig.iEnumItemCount;
		for ( i = 0; i < iCount; i++ ) {
			pProp->arrEnumEnabled[i] = pConfig->arrEnumEnabled[i];
			if ( pProp->tEditorConfig.arrEnumItemData == pProp->arrEnumItemData ) pProp->arrEnumItemData[i].bEnabled = pConfig->arrEnumEnabled[i];
		}
		pProp->tEditorConfig.arrEnumEnabled = pProp->arrEnumEnabled;
	}
	pProp->tEditorConfig.arrPalette = (pConfig->iPaletteCount > 0) ? pOwned->arrPalette : NULL;
	pProp->tEditorConfig.sDateFormat = pOwned->sDateFormat;
	pProp->tEditorConfig.sActionText = pOwned->sActionText;
	pProp->tEditorConfig.sFileFilter = pOwned->sFileFilter;
	pProp->tEditorConfig.sRangeSeparator = pOwned->sRangeSeparator;
	pProp->bHasEditorConfig = 1;
	if ( pData->pTableView != NULL ) {
		xuiInternalAccessibilityQueue(pData->pTableView, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	}
	xuiInternalOperationLeave(pContext);
	return XUI_OK;
}

typedef struct xui_property_grid_callback_target_t {
	xui_property_grid_data_t* data;
	uint64_t generation;
	int property;
} xui_property_grid_callback_target_t;

static int __xuiPropertyGridValidateCallbackTarget(xui_widget widget, void* user)
{
	const xui_property_grid_callback_target_t* target = user;
	if ( !__xuiPropertyGridWidgetAlive(widget, target->data) ||
	     target->data->iPropertyGeneration != target->generation ||
	     !__xuiPropertyGridValidProperty(target->data, target->property) ) return XUI_ERROR_INVALID_STATE;
	return target->data->bClearing ? XUI_ERROR_BUSY : XUI_OK;
}

static int __xuiPropertyGridPreparePropertyRenderer(xui_widget widget, void* user)
{
	const xui_property_grid_callback_target_t* target = user;
	int status = __xuiPropertyGridValidateCallbackTarget(widget, user);
	return status == XUI_OK ? __xuiPropertyGridInvalidateCells(target->data) : status;
}

XUI_API int xuiPropertyGridSetRendererOwned(xui_widget pWidget, int iProperty, xui_property_grid_render_proc onRender,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bClearing ) return XUI_ERROR_BUSY;
	xui_property_grid_property_t* property = &pData->arrProperties[iProperty];
	xui_property_grid_callback_target_t target = {pData, pData->iPropertyGeneration, iProperty};
	xui_callback_update_t update = {0};
	int status = xuiInternalCallbackUpdateBeginPrepared(pWidget, &property->onRender, onRender != NULL,
		pUser, pOwner, __xuiPropertyGridPreparePropertyRenderer, &target, &update);
	if ( status != XUI_OK ) return status;
	property->onRender = onRender;
	property->pRenderUser = pUser;
	xuiInternalCallbackUpdatePublish(&update);
	return xuiInternalCallbackUpdateEnd(&update, XUI_OK);
}

XUI_API int xuiPropertyGridSetRenderer(xui_widget pWidget, int iProperty, xui_property_grid_render_proc onRender, void* pUser)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	int iRet;
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bClearing ) return XUI_ERROR_BUSY;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->arrProperties[iProperty].onRender) )
		return xuiPropertyGridSetRendererOwned(pWidget, iProperty, onRender, pUser, NULL);
	if ( pData->arrProperties[iProperty].onRender == onRender &&
	     pData->arrProperties[iProperty].pRenderUser == pUser ) return XUI_OK;
	iRet = __xuiPropertyGridInvalidateCells(pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->arrProperties[iProperty].onRender = onRender;
	pData->arrProperties[iProperty].pRenderUser = pUser;
	return XUI_OK;
}

XUI_API int xuiPropertyGridSetActionOwned(xui_widget pWidget, int iProperty, xui_property_grid_action_proc onAction,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bClearing ) return XUI_ERROR_BUSY;
	xui_property_grid_property_t* property = &pData->arrProperties[iProperty];
	xui_property_grid_callback_target_t target = {pData, pData->iPropertyGeneration, iProperty};
	xui_callback_update_t update = {0};
	int status = xuiInternalCallbackUpdateBeginValidated(pWidget, &property->onAction, onAction != NULL,
		pUser, pOwner, __xuiPropertyGridValidateCallbackTarget, &target, &update);
	if ( status != XUI_OK ) return status;
	property->onAction = onAction;
	property->pActionUser = pUser;
	xuiInternalCallbackUpdatePublish(&update);
	return xuiInternalCallbackUpdateEnd(&update, XUI_OK);
}

XUI_API int xuiPropertyGridSetAction(xui_widget pWidget, int iProperty, xui_property_grid_action_proc onAction, void* pUser)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bClearing ) return XUI_ERROR_BUSY;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->arrProperties[iProperty].onAction) )
		return xuiPropertyGridSetActionOwned(pWidget, iProperty, onAction, pUser, NULL);
	pData->arrProperties[iProperty].onAction = onAction;
	pData->arrProperties[iProperty].pActionUser = pUser;
	return XUI_OK;
}

XUI_API int xuiPropertyGridIsEditing(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL && pData->pTableGrid != NULL) ? xuiTableGridIsEditing(pData->pTableGrid) : 0;
}

XUI_API int xuiPropertyGridBeginEdit(xui_widget pWidget, int iProperty)
{
	xui_property_grid_data_t* pData;
	xui_context pContext;
	uint64_t iGeneration;
	int iRow;
	int iAccepted;

	pData = __xuiPropertyGridGetData(pWidget);
	if ( !__xuiPropertyGridValidProperty(pData, iProperty) ||
	     !__xuiPropertyGridCanInteract(pWidget) ) {
		return 0;
	}
	iRow = __xuiPropertyGridVisiblePropertyRow(pData, iProperty);
	if ( iRow < 0 || pData->pTableGrid == NULL ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iGeneration = pData->iPropertyGeneration;
	iAccepted = xuiTableGridBeginEdit(pData->pTableGrid, iRow, 1);
	if ( iAccepted && !xuiInternalContextDestroyPending(pContext) &&
	     __xuiPropertyGridWidgetAlive(pWidget, pData) && pData->iPropertyGeneration == iGeneration ) {
		int iSelectedRow, iSelectedColumn;
		/* TableGrid also selects immediate edits that leave no editor open. */
		if ( xuiTableViewGetSelectedCell(pData->pTableView, &iSelectedRow, &iSelectedColumn) == XUI_OK &&
		     iSelectedColumn == 1 && __xuiPropertyGridVisibleRowProperty(pData, iSelectedRow) == iProperty ) {
			(void)__xuiPropertyGridStoreSelection(pData, iProperty);
		}
	}
	xuiInternalOperationLeave(pContext);
	return iAccepted;
}

XUI_API int xuiPropertyGridEndEdit(xui_widget pWidget, int bCommit)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL && pData->pTableGrid != NULL) ? xuiTableGridEndEdit(pData->pTableGrid, bCommit) : 1;
}

XUI_API int xuiPropertyGridBeginEditChecked(xui_widget widget, int property)
{
	xui_call_scope_t scope = {0};
	int status = xuiCallScopeBegin(xuiWidgetGetContext(widget), &scope);
	if ( status != XUI_OK ) return status;
	int accepted = xuiPropertyGridBeginEdit(widget, property);
	status = xuiCallScopeEnd(&scope);
	return status == XUI_OK ? accepted : status;
}

XUI_API int xuiPropertyGridEndEditChecked(xui_widget widget, int commit)
{
	xui_call_scope_t scope = {0};
	int status = xuiCallScopeBegin(xuiWidgetGetContext(widget), &scope);
	if ( status != XUI_OK ) return status;
	int accepted = xuiPropertyGridEndEdit(widget, commit);
	status = xuiCallScopeEnd(&scope);
	return status == XUI_OK ? accepted : status;
}

XUI_API int xuiPropertyGridSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	xui_font pOldFont;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	pOldFont = pData->pFont;
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	iRet = (pData->pTableGrid != NULL) ? xuiTableGridSetFont(pData->pTableGrid, pFont) : XUI_OK;
	if ( iRet != XUI_OK ) {
		if(xuiInternalFontSlotRestore(&fontUpdate)!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
		if ( pData->pTableGrid != NULL ) (void)xuiTableGridSetFont(pData->pTableGrid, pOldFont);
		return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	}
	return xuiInternalFontSlotEnd(&fontUpdate,true,(pData->pWidget != NULL) ?
		xuiWidgetInvalidate(pData->pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : XUI_OK);
}

XUI_API xui_font xuiPropertyGridGetFont(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL) ? pData->pFont : NULL;
}

XUI_API int xuiPropertyGridSetMetrics(xui_widget pWidget, float fNameWidth, float fRowHeight, float fCategoryHeight)
{
	xui_context pContext;
	xui_property_grid_data_t* pData;
	float fNewNameWidth;
	float fNewRowHeight;
	float fNewCategoryHeight;
	float fPanelHeight;
	float fOldNameWidth;
	float fOldRowHeight;
	float fOldCategoryHeight;
	int iRet;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL || !__xuiPropertyGridMetricValid(fNameWidth) ||
	     !__xuiPropertyGridMetricValid(fRowHeight) ||
	     !__xuiPropertyGridMetricValid(fCategoryHeight) ||
	     (fNameWidth > 0.0f && fNameWidth <= 20.0f) ||
	     (fRowHeight > 0.0f && fRowHeight <= 8.0f) ||
	     (fCategoryHeight > 0.0f && fCategoryHeight <= 8.0f) ) {
		xuiInternalOperationLeave(pContext);
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fNewNameWidth = fNameWidth > 0.0f ? fNameWidth : pData->fNameWidth;
	fNewRowHeight = fRowHeight > 0.0f ? fRowHeight : pData->fRowHeight;
	fNewCategoryHeight = fCategoryHeight > 0.0f ? fCategoryHeight : pData->fCategoryHeight;
	fPanelHeight = (pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_PANEL ||
	                pData->iDescriptionMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH) ?
		pData->fDescriptionPanelHeight : 0.0f;
	if ( !__xuiPropertyGridGeometryValid(fNewRowHeight, fNewCategoryHeight, fPanelHeight) ) {
		xuiInternalOperationLeave(pContext);
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( __xuiPropertyGridFloatSame(pData->fNameWidth, fNewNameWidth) &&
	     __xuiPropertyGridFloatSame(pData->fRowHeight, fNewRowHeight) &&
	     __xuiPropertyGridFloatSame(pData->fCategoryHeight, fNewCategoryHeight) ) {
		xuiInternalOperationLeave(pContext);
		return XUI_OK;
	}
	iRet = __xuiPropertyGridFinishEditForMutation(pWidget, pData, 1);
	if ( iRet != XUI_OK ) {
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	fOldNameWidth = pData->fNameWidth;
	fOldRowHeight = pData->fRowHeight;
	fOldCategoryHeight = pData->fCategoryHeight;
	pData->fNameWidth = fNewNameWidth;
	pData->fRowHeight = fNewRowHeight;
	pData->fCategoryHeight = fNewCategoryHeight;
	iRet = (pData->pTableGrid != NULL) ?
		xuiTableGridSetDefaultMetrics(pData->pTableGrid, 120.0f, pData->fRowHeight, 0.0f) : XUI_OK;
	if ( iRet != XUI_OK ) {
		pData->fNameWidth = fOldNameWidth;
		pData->fRowHeight = fOldRowHeight;
		pData->fCategoryHeight = fOldCategoryHeight;
		if ( pData->pTableGrid != NULL ) {
			(void)xuiTableGridSetDefaultMetrics(pData->pTableGrid, 120.0f, fOldRowHeight, 0.0f);
		}
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	iRet = __xuiPropertyGridSyncColumns(pData);
	if ( iRet != XUI_OK ) {
		pData->fNameWidth = fOldNameWidth;
		pData->fRowHeight = fOldRowHeight;
		pData->fCategoryHeight = fOldCategoryHeight;
		if ( pData->pTableGrid != NULL ) {
			(void)xuiTableGridSetDefaultMetrics(pData->pTableGrid, 120.0f, fOldRowHeight, 0.0f);
		}
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	iRet = __xuiPropertyGridRebuildVisible(pData);
	if ( iRet != XUI_OK ) {
		pData->fNameWidth = fOldNameWidth;
		pData->fRowHeight = fOldRowHeight;
		pData->fCategoryHeight = fOldCategoryHeight;
		if ( pData->pTableGrid != NULL ) {
			(void)xuiTableGridSetDefaultMetrics(pData->pTableGrid, 120.0f, fOldRowHeight, 0.0f);
			(void)__xuiPropertyGridSyncColumns(pData);
		}
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	xuiInternalOperationLeave(pContext);
	return XUI_OK;
}

XUI_API int xuiPropertyGridGetMetrics(xui_widget pWidget, float* pNameWidth, float* pRowHeight, float* pCategoryHeight)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pNameWidth != NULL ) *pNameWidth = pData->fNameWidth;
	if ( pRowHeight != NULL ) *pRowHeight = pData->fRowHeight;
	if ( pCategoryHeight != NULL ) *pCategoryHeight = pData->fCategoryHeight;
	return XUI_OK;
}

XUI_API int xuiPropertyGridSetDescriptionMode(xui_widget pWidget, int iMode, float fPanelHeight)
{
	xui_context pContext;
	xui_property_grid_data_t* pData;
	float fNewPanelHeight;
	float fActivePanelHeight;
	float fOldActivePanelHeight;
	int bLayoutChanged;
	int bTooltipChanged;
	int iRet;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL || !__xuiPropertyGridDescriptionModeValid(iMode) ||
	     !__xuiPropertyGridMetricValid(fPanelHeight) ) {
		xuiInternalOperationLeave(pContext);
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fNewPanelHeight = fPanelHeight > 0.0f ? fPanelHeight : 0.0f;
	fActivePanelHeight = (iMode == XUI_PROPERTY_GRID_DESCRIPTION_PANEL ||
	                      iMode == XUI_PROPERTY_GRID_DESCRIPTION_BOTH) ?
		fNewPanelHeight : 0.0f;
	if ( !__xuiPropertyGridGeometryValid(pData->fRowHeight, pData->fCategoryHeight,
	     fActivePanelHeight) ) {
		xuiInternalOperationLeave(pContext);
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iDescriptionMode == iMode &&
	     __xuiPropertyGridFloatSame(pData->fDescriptionPanelHeight, fNewPanelHeight) ) {
		xuiInternalOperationLeave(pContext);
		return XUI_OK;
	}
	fOldActivePanelHeight = __xuiPropertyGridDescriptionHasPanel(pData->iDescriptionMode) ?
		pData->fDescriptionPanelHeight : 0.0f;
	bLayoutChanged = fOldActivePanelHeight != fActivePanelHeight;
	bTooltipChanged = __xuiPropertyGridDescriptionHasTooltip(pData->iDescriptionMode) !=
		__xuiPropertyGridDescriptionHasTooltip(iMode);
	if ( bLayoutChanged ) {
		iRet = __xuiPropertyGridFinishEditForMutation(pWidget, pData, 1);
		if ( iRet != XUI_OK ) {
			xuiInternalOperationLeave(pContext);
			return iRet;
		}
	}
	iRet = XUI_OK;
	if ( bTooltipChanged ) iRet = __xuiPropertyGridInvalidateCells(pData);
	if ( iRet == XUI_OK && bLayoutChanged && pData->pWidget != NULL ) {
		iRet = xuiWidgetInvalidate(pData->pWidget,
			XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( iRet == XUI_OK ) {
		pData->iDescriptionMode = iMode;
		pData->fDescriptionPanelHeight = fNewPanelHeight;
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiPropertyGridGetDescriptionMode(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL) ? pData->iDescriptionMode : XUI_PROPERTY_GRID_DESCRIPTION_NONE;
}

XUI_API int xuiPropertyGridSetEditMode(xui_widget pWidget, int iMode)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || (pData->pTableGrid == NULL) || !__xuiPropertyGridEditModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiTableGridSetEditMode(pData->pTableGrid, iMode);
}

XUI_API int xuiPropertyGridGetEditMode(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL && pData->pTableGrid != NULL) ? xuiTableGridGetEditMode(pData->pTableGrid) : XUI_TABLE_GRID_EDIT_DISPLAY;
}

XUI_API int xuiPropertyGridSetScroll(xui_widget pWidget, float fScrollY)
{
	xui_property_grid_data_t* pData;
	float fX;

	pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || (pData->pTableView == NULL) || !isfinite(fScrollY) ) return XUI_ERROR_INVALID_ARGUMENT;
	fX = 0.0f;
	(void)xuiTableViewGetOffset(pData->pTableView, &fX, NULL);
	return xuiTableViewSetOffset(pData->pTableView, fX, fScrollY);
}

XUI_API float xuiPropertyGridGetScroll(xui_widget pWidget)
{
	xui_property_grid_data_t* pData;
	float fY;

	pData = __xuiPropertyGridGetData(pWidget);
	fY = 0.0f;
	if ( (pData != NULL) && (pData->pTableView != NULL) ) {
		(void)xuiTableViewGetOffset(pData->pTableView, NULL, &fY);
	}
	return fY;
}

XUI_API int xuiPropertyGridSetScrollbarMode(xui_widget pWidget, int iMode)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || (pData->pTableGrid == NULL) || !__xuiPropertyGridScrollbarModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiTableGridSetScrollbarMode(pData->pTableGrid, iMode);
}

XUI_API int xuiPropertyGridGetScrollbarMode(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL && pData->pTableView != NULL) ? xuiTableViewGetScrollbarMode(pData->pTableView) : XUI_SCROLLBAR_MODE_COMPACT;
}

XUI_API int xuiPropertyGridSetSelectOwned(xui_widget pWidget, xui_property_grid_select_proc onSelect, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onSelect, onSelect != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiPropertyGridSetSelect(xui_widget pWidget, xui_property_grid_select_proc onSelect, void* pUser)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onSelect) )
		return xuiPropertyGridSetSelectOwned(pWidget, onSelect, pUser, NULL);
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	return XUI_OK;
}

XUI_API int xuiPropertyGridSetValidateOwned(xui_widget pWidget, xui_property_grid_validate_proc onValidate,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t update = {0};
	int status = xuiInternalCallbackUpdateBegin(pWidget, &pData->onValidate, onValidate != NULL, pUser, pOwner, &update);
	if ( status != XUI_OK ) return status;
	pData->onValidate = onValidate;
	pData->pValidateUser = pUser;
	xuiInternalCallbackUpdatePublish(&update);
	return xuiInternalCallbackUpdateEnd(&update, XUI_OK);
}

XUI_API int xuiPropertyGridSetValidate(xui_widget pWidget, xui_property_grid_validate_proc onValidate, void* pUser)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onValidate) )
		return xuiPropertyGridSetValidateOwned(pWidget, onValidate, pUser, NULL);
	pData->onValidate = onValidate;
	pData->pValidateUser = pUser;
	return XUI_OK;
}

XUI_API int xuiPropertyGridSetChangeOwned(xui_widget pWidget, xui_property_grid_change_proc onChange, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onChange, onChange != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiPropertyGridSetChange(xui_widget pWidget, xui_property_grid_change_proc onChange, void* pUser)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onChange) )
		return xuiPropertyGridSetChangeOwned(pWidget, onChange, pUser, NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiPropertyGridSetGlobalActionOwned(xui_widget pWidget, xui_property_grid_action_proc onAction,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t update = {0};
	int status = xuiInternalCallbackUpdateBegin(pWidget, &pData->onAction, onAction != NULL, pUser, pOwner, &update);
	if ( status != XUI_OK ) return status;
	pData->onAction = onAction;
	pData->pActionUser = pUser;
	xuiInternalCallbackUpdatePublish(&update);
	return xuiInternalCallbackUpdateEnd(&update, XUI_OK);
}

XUI_API int xuiPropertyGridSetGlobalAction(xui_widget pWidget, xui_property_grid_action_proc onAction, void* pUser)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onAction) )
		return xuiPropertyGridSetGlobalActionOwned(pWidget, onAction, pUser, NULL);
	pData->onAction = onAction;
	pData->pActionUser = pUser;
	return XUI_OK;
}

static int __xuiPropertyGridPrepareRenderer(xui_widget widget, void* data)
{
	(void)widget;
	return __xuiPropertyGridInvalidateCells(data);
}

XUI_API int xuiPropertyGridSetGlobalRendererOwned(xui_widget pWidget, xui_property_grid_render_proc onRender,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t update = {0};
	int status = xuiInternalCallbackUpdateBeginPrepared(pWidget, &pData->onRender, onRender != NULL,
		pUser, pOwner, __xuiPropertyGridPrepareRenderer, pData, &update);
	if ( status != XUI_OK ) return status;
	pData->onRender = onRender;
	pData->pRenderUser = pUser;
	xuiInternalCallbackUpdatePublish(&update);
	return xuiInternalCallbackUpdateEnd(&update, XUI_OK);
}

XUI_API int xuiPropertyGridSetGlobalRenderer(xui_widget pWidget, xui_property_grid_render_proc onRender, void* pUser)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onRender) )
		return xuiPropertyGridSetGlobalRendererOwned(pWidget, onRender, pUser, NULL);
	if ( pData->onRender == onRender && pData->pRenderUser == pUser ) return XUI_OK;
	iRet = __xuiPropertyGridInvalidateCells(pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->onRender = onRender;
	pData->pRenderUser = pUser;
	return XUI_OK;
}

XUI_API int xuiPropertyGridSetContextMenuOwned(xui_widget pWidget, xui_property_grid_context_proc onContext, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t ownedUpdate={0};
    int ownedStatus=xuiInternalCallbackUpdateBegin(pWidget,&pData->onContext,onContext!=NULL,pUser,pOwner,&ownedUpdate);
    if(ownedStatus!=XUI_OK)return ownedStatus;
    pData->onContext = onContext;
	pData->pContextUser = pUser;
    xuiInternalCallbackUpdatePublish(&ownedUpdate);
	return xuiInternalCallbackUpdateEnd(&ownedUpdate,XUI_OK);
}

XUI_API int xuiPropertyGridSetContextMenu(xui_widget pWidget, xui_property_grid_context_proc onContext, void* pUser)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if(xuiInternalCallbackSlotOwned(pWidget,&pData->onContext))return xuiPropertyGridSetContextMenuOwned(pWidget,onContext,pUser,NULL);
    pData->onContext = onContext;
	pData->pContextUser = pUser;
	return XUI_OK;
}

XUI_API int xuiPropertyGridSetStyle(xui_widget pWidget, const xui_property_grid_style_t* pStyle)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	xui_property_grid_style_t tOldStyle;
	int iRet;

	if ( (pData == NULL) || (pStyle == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( memcmp(&pData->tStyle, pStyle, sizeof(*pStyle)) == 0 ) return XUI_OK;
	tOldStyle = pData->tStyle;
	pData->tStyle = *pStyle;
	iRet = __xuiPropertyGridApplyStyle(pData);
	if ( iRet != XUI_OK ) {
		pData->tStyle = tOldStyle;
		(void)__xuiPropertyGridApplyStyle(pData);
		return iRet;
	}
	pData->bPaintStyleValid = 0;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiPropertyGridGetStyle(xui_widget pWidget, xui_property_grid_style_t* pStyle)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	if ( (pData == NULL) || (pStyle == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pStyle = pData->tStyle;
	return XUI_OK;
}

XUI_API int xuiPropertyGridSetColors(xui_widget pWidget, uint32_t iBackground, uint32_t iCategory, uint32_t iRow, uint32_t iSelected, uint32_t iGrid, uint32_t iText)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	xui_property_grid_style_t tNewStyle;
	xui_property_grid_style_t tOldStyle;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	tNewStyle = pData->tStyle;
	tNewStyle.iBackgroundColor = iBackground;
	tNewStyle.iCategoryBackgroundColor = iCategory;
	tNewStyle.iNameBackgroundColor = iRow;
	tNewStyle.iValueBackgroundColor = iRow;
	tNewStyle.iSelectedColor = iSelected;
	tNewStyle.iGridColor = iGrid;
	tNewStyle.iCategoryTextColor = iText;
	tNewStyle.iCategoryIconColor = iText;
	tNewStyle.iNameTextColor = iText;
	tNewStyle.iValueTextColor = iText;
	if ( memcmp(&pData->tStyle, &tNewStyle, sizeof(tNewStyle)) == 0 ) return XUI_OK;
	tOldStyle = pData->tStyle;
	pData->tStyle = tNewStyle;
	iRet = __xuiPropertyGridApplyStyle(pData);
	if ( iRet != XUI_OK ) {
		pData->tStyle = tOldStyle;
		(void)__xuiPropertyGridApplyStyle(pData);
		return iRet;
	}
	pData->bPaintStyleValid = 0;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiPropertyGridGetSelectCount(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL) ? pData->iSelectCount : 0;
}

XUI_API int xuiPropertyGridGetToggleCount(xui_widget pWidget)
{
	xui_property_grid_data_t* pData = __xuiPropertyGridGetData(pWidget);
	return (pData != NULL) ? pData->iToggleCount : 0;
}

#endif
