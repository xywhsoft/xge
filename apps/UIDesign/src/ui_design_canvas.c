#include "ui_design_canvas.h"
#include "ui_design_inspector.h"
#include "ui_design_registry.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UI_DESIGN_CANVAS_MODE_NONE 0
#define UI_DESIGN_CANVAS_MODE_MOVE 1
#define UI_DESIGN_CANVAS_MODE_RESIZE 2
#define UI_DESIGN_CANVAS_MODE_CREATE 3
#define UI_DESIGN_CANVAS_MODE_MARQUEE 4
#define UI_DESIGN_CANVAS_MODE_PAN 5
#define UI_DESIGN_CANVAS_MODE_SPLIT_DIVIDER 6
#define UI_DESIGN_CANVAS_MODE_SLOT_CHILD 7
#define UI_DESIGN_CANVAS_MODE_COLUMN_WIDTH 8
#define UI_DESIGN_CANVAS_MODE_ROW_ORDER 9
#define UI_DESIGN_CANVAS_MODE_NATIVE_DOCK 10
#define UI_DESIGN_CANVAS_MODE_LAYOUT_CHILD 11
#define UI_DESIGN_CANVAS_MODE_LAYOUT_METRIC 12

#define UI_DESIGN_PLACE_CLICK_THRESHOLD 4.0f
#define UI_DESIGN_PLACE_MIN_SIZE 12.0f

#define UI_DESIGN_CANVAS_MENU_COPY 1
#define UI_DESIGN_CANVAS_MENU_CUT 2
#define UI_DESIGN_CANVAS_MENU_PASTE 3
#define UI_DESIGN_CANVAS_MENU_DELETE 4

#define UI_DESIGN_HANDLE_NW 0
#define UI_DESIGN_HANDLE_N 1
#define UI_DESIGN_HANDLE_NE 2
#define UI_DESIGN_HANDLE_E 3
#define UI_DESIGN_HANDLE_SE 4
#define UI_DESIGN_HANDLE_S 5
#define UI_DESIGN_HANDLE_SW 6
#define UI_DESIGN_HANDLE_W 7

static float __uiDesignMinF(float a, float b)
{
	return a < b ? a : b;
}

static float __uiDesignMaxF(float a, float b)
{
	return a > b ? a : b;
}

static float __uiDesignAbsF(float a)
{
	return a < 0.0f ? -a : a;
}

static xui_rect_t __uiDesignNormalizeRect(float fX0, float fY0, float fX1, float fY1)
{
	xui_rect_t tRect;

	tRect.fX = __uiDesignMinF(fX0, fX1);
	tRect.fY = __uiDesignMinF(fY0, fY1);
	tRect.fW = __uiDesignAbsF(fX1 - fX0);
	tRect.fH = __uiDesignAbsF(fY1 - fY0);
	return tRect;
}

static int __uiDesignRectContains(xui_rect_t tRect, float fX, float fY)
{
	return (fX >= tRect.fX) && (fY >= tRect.fY) && (fX <= tRect.fX + tRect.fW) && (fY <= tRect.fY + tRect.fH);
}

static int __uiDesignRectContainsRect(xui_rect_t tOuter, xui_rect_t tInner)
{
	return (tInner.fX >= tOuter.fX) &&
	       (tInner.fY >= tOuter.fY) &&
	       (tInner.fX + tInner.fW <= tOuter.fX + tOuter.fW) &&
	       (tInner.fY + tInner.fH <= tOuter.fY + tOuter.fH);
}

static int __uiDesignRectIntersects(xui_rect_t a, xui_rect_t b)
{
	return (a.fX <= b.fX + b.fW) &&
	       (a.fX + a.fW >= b.fX) &&
	       (a.fY <= b.fY + b.fH) &&
	       (a.fY + a.fH >= b.fY);
}

static float __uiDesignSnapValue(float fValue)
{
	const float fGrid = 20.0f;

	if ( fValue >= 0.0f ) return (float)((int)((fValue + fGrid * 0.5f) / fGrid)) * fGrid;
	return (float)((int)((fValue - fGrid * 0.5f) / fGrid)) * fGrid;
}

static xui_rect_t __uiDesignSnapRect(ui_design_app_t* pApp, xui_rect_t tRect, int bSize)
{
	if ( (pApp == NULL) || !pApp->pSession->bSnapEnabled ) return tRect;
	tRect.fX = __uiDesignSnapValue(tRect.fX);
	tRect.fY = __uiDesignSnapValue(tRect.fY);
	if ( bSize ) {
		tRect.fW = __uiDesignMaxF(UI_DESIGN_PLACE_MIN_SIZE, __uiDesignSnapValue(tRect.fW));
		tRect.fH = __uiDesignMaxF(UI_DESIGN_PLACE_MIN_SIZE, __uiDesignSnapValue(tRect.fH));
	}
	return tRect;
}

static xui_rect_t __uiDesignCanvasScaleRect(const ui_design_app_t* pApp, xui_rect_t tRect)
{
	float fZoom;

	fZoom = (pApp != NULL && pApp->pSession->fZoom > 0.0f) ? pApp->pSession->fZoom : 1.0f;
	tRect.fX *= fZoom;
	tRect.fY *= fZoom;
	tRect.fW *= fZoom;
	tRect.fH *= fZoom;
	return tRect;
}

static xui_rect_t __uiDesignCanvasFromWorld(ui_design_app_t* pApp, xui_rect_t tRect)
{
	xui_rect_t tArtboard = xuiWidgetGetWorldRect(pApp->pArtboard);
	float fScale = pApp->bPreviewRunner ? 1.0f : pApp->pSession->fZoom;
	return (xui_rect_t){(tRect.fX - tArtboard.fX) / fScale, (tRect.fY - tArtboard.fY) / fScale,
		tRect.fW / fScale, tRect.fH / fScale};
}

int uiDesignCanvasGetSplitPaneRect(ui_design_app_t* pApp, const ui_design_node_t* pNode, int iPane, xui_rect_t* pRect)
{
	xui_rect_t tWorld;
	if ( pNode == NULL || pNode->pWidget == NULL || pApp->pArtboard == NULL ||
	     iPane < 0 || iPane >= xuiSplitLayoutGetPaneCount(pNode->pWidget) ) return XUI_ERROR_INVALID_ARGUMENT;
	tWorld = xuiWidgetGetWorldRect(pNode->pWidget);
	*pRect = xuiSplitLayoutGetPaneRect(pNode->pWidget, iPane);
	pRect->fX += tWorld.fX;
	pRect->fY += tWorld.fY;
	*pRect = __uiDesignCanvasFromWorld(pApp, *pRect);
	return XUI_OK;
}

static int __uiDesignCanvasSlotCount(const ui_design_node_t* pNode)
{
	if ( pNode->pWidget == NULL ) return 0;
	switch ( pNode->iType ) {
	case UI_DESIGN_NODE_SPLIT_LAYOUT: return xuiSplitLayoutGetPaneCount(pNode->pWidget);
	case UI_DESIGN_NODE_DOCK_PANEL: return xuiDockPanelGetWindowCount(pNode->pWidget);
	case UI_DESIGN_NODE_TABS: return xuiTabsGetItemCount(pNode->pWidget);
	case UI_DESIGN_NODE_ACCORDION: return xuiAccordionGetSectionCount(pNode->pWidget);
	case UI_DESIGN_NODE_CAROUSEL: return xuiCarouselGetPageCount(pNode->pWidget);
	default: return 0;
	}
}

int uiDesignCanvasGetSlotRect(ui_design_app_t* pApp, const ui_design_node_t* pNode, int iSlot, xui_rect_t* pRect)
{
	xui_widget pHost = NULL;
	if ( pNode == NULL || pApp->pArtboard == NULL || iSlot < 0 || iSlot >= __uiDesignCanvasSlotCount(pNode) ) return XUI_ERROR_INVALID_ARGUMENT;
	switch ( pNode->iType ) {
	case UI_DESIGN_NODE_SPLIT_LAYOUT: return uiDesignCanvasGetSplitPaneRect(pApp, pNode, iSlot, pRect);
	case UI_DESIGN_NODE_DOCK_PANEL: pHost = xuiDockPanelGetWindowClient(pNode->pWidget, iSlot); break;
	case UI_DESIGN_NODE_TABS: pHost = xuiTabsGetPageWidget(pNode->pWidget, iSlot); break;
	case UI_DESIGN_NODE_ACCORDION: pHost = xuiAccordionGetSectionWidget(pNode->pWidget, iSlot); break;
	case UI_DESIGN_NODE_CAROUSEL: pHost = xuiCarouselGetPageWidget(pNode->pWidget, iSlot); break;
	default: return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pHost == NULL || !xuiWidgetGetEffectiveVisible(pHost) ) return XUI_ERROR_NOT_FOUND;
	*pRect = __uiDesignCanvasFromWorld(pApp, xuiWidgetGetWorldRect(pHost));
	return XUI_OK;
}

static int __uiDesignCanvasInSlot(const ui_design_model_t* pModel, const ui_design_node_t* pNode)
{
	for ( ; pNode != NULL; pNode = uiDesignModelGetNodeConst(pModel, pNode->iParentId) ) {
		if ( __uiDesignCanvasSlotCount(pNode) > 0 ) return 1;
		if ( pNode->pWidget != NULL && pNode->iParentId != 0 ) {
			xui_widget pHost = xuiWidgetGetParent(pNode->pWidget);
			int iLayout = xuiWidgetGetLayoutType(pHost);
			if ( iLayout == XUI_LAYOUT_ROW || iLayout == XUI_LAYOUT_COLUMN || iLayout == XUI_LAYOUT_GRID || iLayout == XUI_LAYOUT_TABLE ) return 1;
		}
	}
	return 0;
}

static int __uiDesignCanvasNodeRect(ui_design_app_t* pApp, const ui_design_node_t* pNode, xui_rect_t* pRect)
{
	const ui_design_model_t* pModel = &pApp->pSession->tModel;
	if ( pNode->pWidget != NULL && pApp->pArtboard != NULL && __uiDesignCanvasInSlot(pModel, pNode) ) {
		*pRect = __uiDesignCanvasFromWorld(pApp, xuiWidgetGetWorldRect(pNode->pWidget));
		return XUI_OK;
	}
	return uiDesignModelGetAbsoluteRect(pModel, pNode->iId, pRect);
}

static int __uiDesignCanvasHitNode(ui_design_app_t* pApp, float fX, float fY)
{
	const ui_design_model_t* pModel = &pApp->pSession->tModel;
	int iHit = 0;
	for ( int i = pModel->iNodeCount - 1; i >= 0; --i ) {
		const ui_design_node_t* pNode = &pModel->arrNodes[i];
		xui_rect_t tRect;
		if ( pNode->pWidget != NULL && !xuiWidgetGetEffectiveVisible(pNode->pWidget) ) continue;
		if ( __uiDesignCanvasNodeRect(pApp, pNode, &tRect) != XUI_OK || !__uiDesignRectContains(tRect, fX, fY) ) continue;
		int iParent = pNode->iParentId;
		while ( iParent != 0 && iParent != iHit ) {
			const ui_design_node_t* pParent = uiDesignModelGetNodeConst(pModel, iParent);
			iParent = pParent != NULL ? pParent->iParentId : 0;
		}
		if ( iParent == iHit ) iHit = pNode->iId;
	}
	return iHit;
}

int uiDesignCanvasFindDropTarget(ui_design_app_t* pApp, float fX, float fY, int iExclude, int* pPane, xui_rect_t* pHost)
{
	const ui_design_model_t* pModel = &pApp->pSession->tModel;
	const ui_design_node_t* pSource = uiDesignModelGetNodeConst(pModel, iExclude);
	const ui_design_node_t* pSourceParent = pSource != NULL ? uiDesignModelGetNodeConst(pModel, pSource->iParentId) : NULL;
	int bMovingBetweenSlots = pSourceParent != NULL && __uiDesignCanvasSlotCount(pSourceParent) > 0;
	*pPane = -1;
	for ( int i = pModel->iNodeCount - 1; i >= 0; --i ) {
		const ui_design_node_t* pNode = &pModel->arrNodes[i];
		const ui_design_node_t* pAncestor;
		if ( !uiDesignNodeTypeIsContainer(pNode->iType) ) continue;
		int iSlots = __uiDesignCanvasSlotCount(pNode);
		if ( bMovingBetweenSlots && iSlots <= 0 ) continue;
		if ( pNode->pWidget != NULL && !xuiWidgetGetEffectiveVisible(pNode->pWidget) ) continue;
		for ( pAncestor = pNode; pAncestor != NULL && pAncestor->iId != iExclude;
		      pAncestor = uiDesignModelGetNodeConst(pModel, pAncestor->iParentId) ) {}
		if ( pAncestor != NULL ) continue;
		if ( iSlots > 0 ) {
			for ( int j = 0; j < iSlots; ++j ) {
				if ( uiDesignCanvasGetSlotRect(pApp, pNode, j, pHost) == XUI_OK && pHost->fW > 0 && pHost->fH > 0 &&
				     __uiDesignRectContains(*pHost, fX, fY) ) {
					*pPane = j;
					return pNode->iId;
				}
			}
			continue;
		}
		if ( uiDesignModelGetChildHostRect(pModel, pNode->iId, pHost) == XUI_OK && __uiDesignRectContains(*pHost, fX, fY) ) return pNode->iId;
	}
	return 0;
}

static xui_rect_t __uiDesignHandleRect(xui_rect_t tRect, int iHandle, float fSize)
{
	float x;
	float y;
	float s;

	s = fSize > 1.0f ? fSize : 1.0f;

	switch ( iHandle ) {
	case UI_DESIGN_HANDLE_NW: x = tRect.fX; y = tRect.fY; break;
	case UI_DESIGN_HANDLE_N: x = tRect.fX + tRect.fW * 0.5f; y = tRect.fY; break;
	case UI_DESIGN_HANDLE_NE: x = tRect.fX + tRect.fW; y = tRect.fY; break;
	case UI_DESIGN_HANDLE_E: x = tRect.fX + tRect.fW; y = tRect.fY + tRect.fH * 0.5f; break;
	case UI_DESIGN_HANDLE_SE: x = tRect.fX + tRect.fW; y = tRect.fY + tRect.fH; break;
	case UI_DESIGN_HANDLE_S: x = tRect.fX + tRect.fW * 0.5f; y = tRect.fY + tRect.fH; break;
	case UI_DESIGN_HANDLE_SW: x = tRect.fX; y = tRect.fY + tRect.fH; break;
	case UI_DESIGN_HANDLE_W: x = tRect.fX; y = tRect.fY + tRect.fH * 0.5f; break;
	default: x = tRect.fX; y = tRect.fY; break;
	}
	return (xui_rect_t){x - s * 0.5f, y - s * 0.5f, s, s};
}

static int __uiDesignHitHandle(xui_rect_t tRect, float fX, float fY, float fSize)
{
	int i;

	for ( i = 0; i < 8; i++ ) {
		if ( __uiDesignRectContains(__uiDesignHandleRect(tRect, i, fSize), fX, fY) ) return i;
	}
	return -1;
}

static int __uiDesignCanvasCanFreeTransform(ui_design_app_t* pApp, const ui_design_node_t* pNode)
{
	if ( (pApp == NULL) || (pNode == NULL) ) return 0;
	return uiDesignModelCanFreeTransformNode(&pApp->pSession->tModel, pNode);
}

static void __uiDesignCanvasContextMenuSelect(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	ui_design_app_t* pApp;
	int iTarget;

	(void)pWidget;
	(void)iIndex;
	pApp = (ui_design_app_t*)pUser;
	if ( pApp == NULL ) return;
	iTarget = pApp->iContextMenuNodeId;
	switch ( iValue ) {
	case UI_DESIGN_CANVAS_MENU_COPY:
		if ( iTarget > 0 ) (void)uiDesignAppExecuteCommand(pApp, UI_DESIGN_COMMAND_EDIT_COPY);
		break;
	case UI_DESIGN_CANVAS_MENU_CUT:
		if ( iTarget > 0 ) (void)uiDesignAppExecuteCommand(pApp, UI_DESIGN_COMMAND_EDIT_CUT);
		break;
	case UI_DESIGN_CANVAS_MENU_PASTE:
		if ( pApp->bContextMenuHasDesignPoint ) {
			if ( uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_EDIT_PASTE, "Paste") == XUI_OK ) {
				if ( uiDesignAppPasteClipboard(pApp, pApp->fContextMenuDesignX, pApp->fContextMenuDesignY, NULL) == XUI_OK ) {
					(void)uiDesignAppCommitHistoryTransaction(pApp);
				} else {
					uiDesignAppCancelHistoryTransaction(pApp);
				}
			}
		}
		break;
	case UI_DESIGN_CANVAS_MENU_DELETE:
		if ( iTarget > 0 ) (void)uiDesignAppExecuteCommand(pApp, UI_DESIGN_COMMAND_EDIT_DELETE);
		break;
	default:
		break;
	}
}

static int __uiDesignCanvasOpenContextMenu(ui_design_app_t* pApp, xui_widget pOwner, float fWorldX, float fWorldY, float fDesignX, float fDesignY, int iHit)
{
	xui_menu_item_t arrItems[5];
	uint32_t iNodeState;
	uint32_t iPasteState;

	if ( (pApp == NULL) || (pOwner == NULL) || (pApp->pCanvasContextMenu == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(arrItems, 0, sizeof(arrItems));
	iNodeState = (iHit > 0) ? XUI_MENU_ITEM_ENABLED : 0u;
	iPasteState = (pApp->iClipboardNodeCount > 0) ? XUI_MENU_ITEM_ENABLED : 0u;
	arrItems[0].sText = "Copy";
	arrItems[0].sShortcut = "Ctrl+C";
	arrItems[0].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[0].iState = iNodeState;
	arrItems[0].iValue = UI_DESIGN_CANVAS_MENU_COPY;
	arrItems[1].sText = "Cut";
	arrItems[1].sShortcut = "Ctrl+X";
	arrItems[1].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[1].iState = iNodeState;
	arrItems[1].iValue = UI_DESIGN_CANVAS_MENU_CUT;
	arrItems[2].sText = "Paste";
	arrItems[2].sShortcut = "Ctrl+V";
	arrItems[2].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[2].iState = iPasteState;
	arrItems[2].iValue = UI_DESIGN_CANVAS_MENU_PASTE;
	arrItems[3].iType = XUI_MENU_ITEM_SEPARATOR;
	arrItems[4].sText = "Delete";
	arrItems[4].sShortcut = "Del";
	arrItems[4].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[4].iState = iNodeState | XUI_MENU_ITEM_DANGER;
	arrItems[4].iValue = UI_DESIGN_CANVAS_MENU_DELETE;
	pApp->iContextMenuNodeId = iHit;
	pApp->fContextMenuDesignX = fDesignX;
	pApp->fContextMenuDesignY = fDesignY;
	pApp->bContextMenuHasDesignPoint = 1;
	(void)xuiMenuSetItems(pApp->pCanvasContextMenu, arrItems, 5);
	return xuiMenuOpenAt(pApp->pCanvasContextMenu, pOwner, fWorldX, fWorldY);
}

static uint32_t __uiDesignSelectionColor(ui_design_app_t* pApp, const ui_design_node_t* pNode)
{
	return __uiDesignCanvasCanFreeTransform(pApp, pNode) ?
		XUI_COLOR_RGBA(37, 124, 214, 255) :
		XUI_COLOR_RGBA(118, 136, 158, 255);
}

static const char* __uiDesignCanvasLayoutName(int iLayout)
{
	switch ( iLayout ) {
	case XUI_LAYOUT_MANUAL: return "manual";
	case XUI_LAYOUT_OVERLAY: return "overlay";
	case XUI_LAYOUT_ROW: return "row";
	case XUI_LAYOUT_COLUMN: return "column";
	case XUI_LAYOUT_FLOW: return "flow";
	case XUI_LAYOUT_TABLE: return "table";
	case XUI_LAYOUT_DOCK: return "dock";
	case XUI_LAYOUT_GRID: return "grid";
	default: return "layout";
	}
}

static int __uiDesignCanvasDrawGuideLabelAt(ui_design_app_t* pApp, xui_draw_context pDraw, xui_rect_t tLabel, const char* sText, uint32_t iColor)
{
	int iRet;

	if ( (pApp == NULL) || (pDraw == NULL) || (sText == NULL) || (sText[0] == '\0') || tLabel.fW <= 12.0f ) return XUI_OK;
	iRet = pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, tLabel, XUI_COLOR_RGBA(255, 255, 255, 235));
	if ( iRet != XUI_OK ) return iRet;
	iRet = pApp->tProxy.drawRectStroke(&pApp->tProxy, pDraw, tLabel, 1.0f, iColor);
	if ( iRet != XUI_OK ) return iRet;
	return pApp->tProxy.drawText(&pApp->tProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pApp->pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, (xui_rect_t){tLabel.fX + 6.0f, tLabel.fY, tLabel.fW - 12.0f, tLabel.fH}, iColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
}

static int __uiDesignCanvasDrawGuideLabel(ui_design_app_t* pApp, xui_draw_context pDraw, xui_rect_t tRect, const char* sText, uint32_t iColor)
{
	float fY = tRect.fY - 20.0f;
	if ( fY < 2.0f ) fY = tRect.fY + 2.0f;
	return __uiDesignCanvasDrawGuideLabelAt(pApp, pDraw, (xui_rect_t){tRect.fX, fY, 132.0f, 18.0f}, sText, iColor);
}

static xui_rect_t __uiDesignCanvasSplitLabelRect(xui_rect_t tPane)
{
	if ( tPane.fW <= 16.0f || tPane.fH < 22.0f ) return (xui_rect_t){0};
	return (xui_rect_t){tPane.fX + 2.0f, tPane.fY + 3.0f, __uiDesignMinF(tPane.fW - 4.0f, 132.0f), 18.0f};
}

static int __uiDesignCanvasDrawLayoutGrid(ui_design_app_t* pApp, xui_draw_context pDraw, xui_rect_t tHost, int iRows, int iColumns, uint32_t iColor)
{
	float fX;
	float fY;
	int i;
	int iRet;

	if ( iRows < 1 ) iRows = 1;
	if ( iColumns < 1 ) iColumns = 1;
	if ( iRows > 64 ) iRows = 64;
	if ( iColumns > 64 ) iColumns = 64;
	for ( i = 1; i < iColumns; ++i ) {
		fX = tHost.fX + tHost.fW * (float)i / (float)iColumns;
		iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, fX, tHost.fY, fX, tHost.fY + tHost.fH, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( i = 1; i < iRows; ++i ) {
		fY = tHost.fY + tHost.fH * (float)i / (float)iRows;
		iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, tHost.fX, fY, tHost.fX + tHost.fW, fY, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __uiDesignCanvasDrawLayoutFlow(ui_design_app_t* pApp, xui_draw_context pDraw, xui_rect_t tHost, int iLayout, uint32_t iColor)
{
	float fMidX;
	float fMidY;
	float fThirdW;
	float fThirdH;
	int iRet;

	fMidX = tHost.fX + tHost.fW * 0.5f;
	fMidY = tHost.fY + tHost.fH * 0.5f;
	switch ( iLayout ) {
	case XUI_LAYOUT_ROW:
	case XUI_LAYOUT_FLOW:
		iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, tHost.fX + 8.0f, fMidY, tHost.fX + tHost.fW - 8.0f, fMidY, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		break;
	case XUI_LAYOUT_COLUMN:
		iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, fMidX, tHost.fY + 8.0f, fMidX, tHost.fY + tHost.fH - 8.0f, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		break;
	case XUI_LAYOUT_DOCK:
		fThirdW = tHost.fW / 3.0f;
		fThirdH = tHost.fH / 3.0f;
		iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, tHost.fX + fThirdW, tHost.fY, tHost.fX + fThirdW, tHost.fY + tHost.fH, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, tHost.fX + tHost.fW - fThirdW, tHost.fY, tHost.fX + tHost.fW - fThirdW, tHost.fY + tHost.fH, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, tHost.fX, tHost.fY + fThirdH, tHost.fX + tHost.fW, tHost.fY + fThirdH, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, tHost.fX, tHost.fY + tHost.fH - fThirdH, tHost.fX + tHost.fW, tHost.fY + tHost.fH - fThirdH, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		break;
	case XUI_LAYOUT_OVERLAY:
		iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, tHost.fX, tHost.fY, tHost.fX + tHost.fW, tHost.fY + tHost.fH, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, tHost.fX + tHost.fW, tHost.fY, tHost.fX, tHost.fY + tHost.fH, 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __uiDesignCanvasDrawLayoutGuides(ui_design_app_t* pApp, xui_draw_context pDraw)
{
	ui_design_node_t* pNode;
	ui_design_node_t* pParent;
	xui_rect_t tHost;
	char sLabel[64];
	int iLayout;
	int iRows;
	int iColumns;
	int iRet;
	uint32_t iHostColor;
	uint32_t iParentColor;

	if ( (pApp == NULL) || (pDraw == NULL) ) return XUI_OK;
	pNode = uiDesignModelGetSelected(&pApp->pSession->tModel);
	if ( pNode == NULL ) return XUI_OK;
	iHostColor = XUI_COLOR_RGBA(23, 142, 118, 220);
	iParentColor = XUI_COLOR_RGBA(142, 116, 38, 180);
	if ( pNode->iParentId != 0 ) {
		pParent = uiDesignModelGetNode(&pApp->pSession->tModel, pNode->iParentId);
		if ( pParent != NULL && (pParent->iType == UI_DESIGN_NODE_SPLIT_LAYOUT ?
		     uiDesignCanvasGetSplitPaneRect(pApp, pParent, uiDesignSplitChildPane(pParent, pNode), &tHost) :
		     uiDesignModelGetChildHostRect(&pApp->pSession->tModel, pParent->iId, &tHost)) == XUI_OK ) {
			iLayout = uiDesignNodeGetPropertyInt(pParent, "layout.type", XUI_LAYOUT_MANUAL);
			tHost = __uiDesignCanvasScaleRect(pApp, tHost);
			iRet = pApp->tProxy.drawRectStroke(&pApp->tProxy, pDraw, tHost, 1.0f, iParentColor);
			if ( iRet != XUI_OK ) return iRet;
			snprintf(sLabel, sizeof(sLabel), "parent %s", __uiDesignCanvasLayoutName(iLayout));
			iRet = __uiDesignCanvasDrawGuideLabel(pApp, pDraw, tHost, sLabel, iParentColor);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	if ( !uiDesignNodeTypeIsContainer(pNode->iType) || pNode->iType == UI_DESIGN_NODE_SPLIT_LAYOUT ) return XUI_OK;
	if ( uiDesignModelGetChildHostRect(&pApp->pSession->tModel, pNode->iId, &tHost) != XUI_OK ) return XUI_OK;
	iLayout = uiDesignNodeGetPropertyInt(pNode, "layout.type", XUI_LAYOUT_MANUAL);
	tHost = __uiDesignCanvasScaleRect(pApp, tHost);
	iRet = pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, tHost, XUI_COLOR_RGBA(23, 142, 118, 18));
	if ( iRet != XUI_OK ) return iRet;
	iRet = pApp->tProxy.drawRectStroke(&pApp->tProxy, pDraw, tHost, 1.0f, iHostColor);
	if ( iRet != XUI_OK ) return iRet;
	snprintf(sLabel, sizeof(sLabel), "%s layout", __uiDesignCanvasLayoutName(iLayout));
	iRet = __uiDesignCanvasDrawGuideLabel(pApp, pDraw, tHost, sLabel, iHostColor);
	if ( iRet != XUI_OK ) return iRet;
	if ( iLayout == XUI_LAYOUT_TABLE ) {
		iRows = uiDesignNodeGetPropertyInt(pNode, "layout.tableRows", 1);
		iColumns = uiDesignNodeGetPropertyInt(pNode, "layout.tableColumns", 1);
		return __uiDesignCanvasDrawLayoutGrid(pApp, pDraw, tHost, iRows, iColumns, XUI_COLOR_RGBA(23, 142, 118, 140));
	}
	if ( iLayout == XUI_LAYOUT_GRID ) {
		iColumns = uiDesignNodeGetPropertyInt(pNode, "layout.gridColumns", 1);
		iRows = (iColumns > 0 && tHost.fH > 1.0f) ? (int)(tHost.fH / (__uiDesignMaxF(24.0f, uiDesignNodeGetPropertyFloat(pNode, "layout.gridItemHeight", 48.0f)) * pApp->pSession->fZoom)) : 1;
		return __uiDesignCanvasDrawLayoutGrid(pApp, pDraw, tHost, iRows, iColumns, XUI_COLOR_RGBA(23, 142, 118, 120));
	}
	return __uiDesignCanvasDrawLayoutFlow(pApp, pDraw, tHost, iLayout, XUI_COLOR_RGBA(23, 142, 118, 140));
}

static int __uiDesignCanvasDrawContainerGuides(ui_design_app_t* pApp, xui_draw_context pDraw)
{
	const ui_design_model_t* pModel = &pApp->pSession->tModel;
	const ui_design_node_t* pNode = uiDesignModelGetSelected(&pApp->pSession->tModel);
	const ui_design_node_t* pDrop = uiDesignModelGetNodeConst(pModel, pApp->iCanvasDropNodeId);
	xui_rect_t tRect;
	uint32_t iAccent = XUI_COLOR_RGBA(37, 124, 214, 255);
	int iDropPane = pApp->iCanvasDropPane;
	int iRet;
	if ( pApp->bDraggingTool ) {
		float fX;
		float fY;
		if ( uiDesignCanvasWorldToDesign(pApp, pApp->fDragX, pApp->fDragY, &fX, &fY) == XUI_OK ) {
			int iTarget = uiDesignCanvasFindDropTarget(pApp, fX, fY, 0, &iDropPane, &tRect);
			pDrop = uiDesignModelGetNodeConst(pModel, iTarget);
		}
	}
	if ( pDrop != NULL && uiDesignCanvasGetSlotRect(pApp, pDrop, iDropPane, &tRect) == XUI_OK ) {
		tRect = __uiDesignCanvasScaleRect(pApp, tRect);
		iRet = pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, tRect, XUI_COLOR_RGBA(37, 124, 214, 48));
		if ( iRet != XUI_OK ) return iRet;
		iRet = pApp->tProxy.drawRectStroke(&pApp->tProxy, pDraw, tRect, 2, iAccent);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pNode == NULL || pNode->iType != UI_DESIGN_NODE_SPLIT_LAYOUT || pNode->pWidget == NULL ) return XUI_OK;
	ui_design_split_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
	int iCount = uiDesignSplitReadPanes(pNode, arrPanes);
	for ( int i = 0; i < iCount; ++i ) {
		if ( uiDesignCanvasGetSplitPaneRect(pApp, pNode, i, &tRect) != XUI_OK || tRect.fW <= 0 || tRect.fH <= 0 ) continue;
		tRect = __uiDesignCanvasScaleRect(pApp, tRect);
		iRet = pApp->tProxy.drawRectStroke(&pApp->tProxy, pDraw, tRect,
			(pApp->iSelectedPartNodeId == pNode->iId && pApp->iSelectedPartId == arrPanes[i].iId) ? 2 : 1, iAccent);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __uiDesignCanvasDrawGuideLabelAt(pApp, pDraw, __uiDesignCanvasSplitLabelRect(tRect), arrPanes[i].sTitle, iAccent);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_SPLIT_DIVIDER ) {
		xui_rect_t tWorld = xuiWidgetGetWorldRect(pNode->pWidget);
		xui_rect_t tArtboard = xuiWidgetGetWorldRect(pApp->pArtboard);
		tRect = xuiSplitLayoutGetDividerLayoutRect(pNode->pWidget, pApp->iCanvasDragHandle);
		if ( xuiSplitLayoutGetOrientation(pNode->pWidget) == XUI_ORIENTATION_VERTICAL ) {
			tRect.fX = (int)pApp->fCanvasDividerPosition;
			tRect.fW = 3;
		} else {
			tRect.fY = (int)pApp->fCanvasDividerPosition;
			tRect.fH = 3;
		}
		tRect.fX += tWorld.fX - tArtboard.fX;
		tRect.fY += tWorld.fY - tArtboard.fY;
		return pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, tRect, iAccent);
	}
	return XUI_OK;
}

static xui_rect_t __uiDesignCanvasWorldGuide(ui_design_app_t* pApp, xui_rect_t tRect)
{
	xui_rect_t tArtboard = xuiWidgetGetWorldRect(pApp->pArtboard);
	tRect.fX -= tArtboard.fX;
	tRect.fY -= tArtboard.fY;
	return tRect;
}

static int __uiDesignCanvasMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	(void)pWidget;
	(void)pUser;
	if ( pSize == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pSize = tConstraint;
	if ( pSize->fX <= 0.0f || pSize->fX >= XUI_LAYOUT_UNBOUNDED ) pSize->fX = 640.0f;
	if ( pSize->fY <= 0.0f || pSize->fY >= XUI_LAYOUT_UNBOUNDED ) pSize->fY = 420.0f;
	return XUI_OK;
}

static int __uiDesignCanvasLayoutChildren(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	ui_design_app_t* pApp;
	xui_rect_t tArtboard;
	float fW;
	float fH;
	int iRet;

	(void)pWidget;
	pApp = (ui_design_app_t*)pUser;
	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	fW = UI_DESIGN_ARTBOARD_WIDTH * pApp->pSession->fZoom;
	fH = UI_DESIGN_ARTBOARD_HEIGHT * pApp->pSession->fZoom;
	tArtboard = (xui_rect_t){
		tContentRect.fX + (tContentRect.fW - fW) * 0.5f + pApp->pSession->fCanvasPanX,
		tContentRect.fY + (tContentRect.fH - fH) * 0.5f + pApp->pSession->fCanvasPanY,
		fW,
		fH
	};
	if ( pApp->pArtboard != NULL ) {
		iRet = xuiLayoutArrangeChild(pWidget, pApp->pArtboard, tArtboard);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pApp->pOverlay != NULL ) {
		iRet = xuiLayoutArrangeChild(pWidget, pApp->pOverlay, tArtboard);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __uiDesignCanvasRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	ui_design_app_t* pApp;
	xui_rect_t tRect;

	(void)iStateId;
	pApp = (ui_design_app_t*)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) || (pApp == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	tRect = xuiWidgetGetContentRect(pWidget);
	return pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, tRect, XUI_COLOR_RGBA(236, 241, 247, 255));
}

static int __uiDesignArtboardRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	ui_design_app_t* pApp;
	xui_rect_t tRect;
	float x;
	float y;
	float fStep;
	int iRet;

	(void)iStateId;
	pApp = (ui_design_app_t*)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) || (pApp == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	tRect = xuiWidgetGetContentRect(pWidget);
	iRet = pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, tRect, XUI_COLOR_RGBA(255, 255, 255, 255));
	if ( iRet != XUI_OK ) return iRet;
	if ( pApp->pSession->bGridVisible ) {
		fStep = 20.0f * pApp->pSession->fZoom;
		if ( fStep < 1.0f ) fStep = 1.0f;
		for ( x = fStep; x < tRect.fW; x += fStep ) {
			iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, x, 0.0f, x, tRect.fH, 1.0f, XUI_COLOR_RGBA(232, 237, 244, 255));
			if ( iRet != XUI_OK ) return iRet;
		}
		for ( y = fStep; y < tRect.fH; y += fStep ) {
			iRet = pApp->tProxy.drawLine(&pApp->tProxy, pDraw, 0.0f, y, tRect.fW, y, 1.0f, XUI_COLOR_RGBA(232, 237, 244, 255));
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	iRet = pApp->tProxy.drawRectStroke(&pApp->tProxy, pDraw, tRect, 1.0f, XUI_COLOR_RGBA(132, 151, 174, 255));
	if ( iRet != XUI_OK ) return iRet;
	if ( pApp->pSession->tModel.iNodeCount == 0 ) {
		return pApp->tProxy.drawText(&pApp->tProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pApp->pFont, .sText="Empty artboard", .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, (xui_rect_t){0.0f, tRect.fH * 0.5f - 18.0f, tRect.fW, 36.0f}, XUI_COLOR_RGBA(118, 136, 158, 255), XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
	}
	return XUI_OK;
}

static int __uiDesignOverlayRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	ui_design_app_t* pApp;
	ui_design_node_t* pNode;
	xui_rect_t tRect;
	xui_rect_t tHandle;
	uint32_t iColor;
	int iSelectedId;
	int i;
	int iRet;

	(void)pWidget;
	(void)iStateId;
	pApp = (ui_design_app_t*)pUser;
	if ( (pApp == NULL) || (pDraw == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( ((pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_CREATE && pApp->iActiveTool != UI_DESIGN_NODE_NONE) ||
	      pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_MARQUEE) &&
	     pApp->tCanvasDragStartRect.fW > 0.5f &&
	     pApp->tCanvasDragStartRect.fH > 0.5f ) {
		tRect = __uiDesignCanvasScaleRect(pApp, pApp->tCanvasDragStartRect);
		iRet = pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, tRect, XUI_COLOR_RGBA(53, 131, 205, 36));
		if ( iRet != XUI_OK ) return iRet;
		iRet = pApp->tProxy.drawRectStroke(&pApp->tProxy, pDraw, tRect, 1.0f, XUI_COLOR_RGBA(37, 124, 214, 210));
		if ( iRet != XUI_OK ) return iRet;
	}
	iRet = __uiDesignCanvasDrawLayoutGuides(pApp, pDraw);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __uiDesignCanvasDrawContainerGuides(pApp, pDraw);
	if ( iRet != XUI_OK ) return iRet;
	if ( (pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_COLUMN_WIDTH || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_ROW_ORDER ||
	      pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_LAYOUT_CHILD || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_LAYOUT_METRIC) &&
	     pApp->tCanvasEditGuide.fW > 0.0f && pApp->tCanvasEditGuide.fH > 0.0f ) {
		uint32_t iColor = pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_LAYOUT_CHILD && pApp->iCanvasLayoutKind == XUI_LAYOUT_TABLE ?
			XUI_COLOR_RGBA(37, 124, 214, 65) : XUI_COLOR_RGBA(37, 124, 214, 255);
		iRet = pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, __uiDesignCanvasWorldGuide(pApp, pApp->tCanvasEditGuide),
			iColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_NONE && pApp->tCanvasHoverRow.fW > 0 && pApp->tCanvasHoverRow.fH > 10 ) {
		xui_rect_t tGrip = __uiDesignCanvasWorldGuide(pApp, pApp->tCanvasHoverRow);
		tGrip.fX += tGrip.fW - 14;
		tGrip.fY += (tGrip.fH - 10) / 2;
		tGrip.fW = 8;
		tGrip.fH = 2;
		for ( int j = 0; j < 3; ++j, tGrip.fY += 4 ) {
			iRet = pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, tGrip, XUI_COLOR_RGBA(37, 124, 214, 255));
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	for ( i = 0; i < uiDesignModelGetSelectionCount(&pApp->pSession->tModel); ++i ) {
		iSelectedId = uiDesignModelGetSelectionId(&pApp->pSession->tModel, i);
		pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iSelectedId);
		if ( pNode == NULL ) continue;
		if ( __uiDesignCanvasNodeRect(pApp, pNode, &tRect) != XUI_OK ) continue;
		tRect = __uiDesignCanvasScaleRect(pApp, tRect);
		iColor = __uiDesignSelectionColor(pApp, pNode);
		iRet = pApp->tProxy.drawRectStroke(&pApp->tProxy, pDraw, tRect, (pNode->iId == pApp->pSession->tModel.iSelectedId) ? 2.0f : 1.0f, iColor);
		if ( iRet != XUI_OK ) return iRet;
		if ( pNode->iId == pApp->pSession->tModel.iSelectedId && !__uiDesignCanvasCanFreeTransform(pApp, pNode) && pNode->pWidget != NULL &&
		     xuiWidgetGetLayoutType(xuiWidgetGetParent(pNode->pWidget)) == XUI_LAYOUT_TABLE ) {
			iRet = pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, __uiDesignHandleRect(tRect, UI_DESIGN_HANDLE_SE, 7.0f), iColor);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( pNode->iId == pApp->pSession->tModel.iSelectedId && __uiDesignCanvasCanFreeTransform(pApp, pNode) ) {
			int j;
			for ( j = 0; j < 8; j++ ) {
				tHandle = __uiDesignHandleRect(tRect, j, 7.0f);
				iRet = pApp->tProxy.drawRectFill(&pApp->tProxy, pDraw, tHandle, XUI_COLOR_RGBA(255, 255, 255, 255));
				if ( iRet != XUI_OK ) return iRet;
				iRet = pApp->tProxy.drawRectStroke(&pApp->tProxy, pDraw, tHandle, 1.0f, iColor);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
	}
	return XUI_OK;
}

int uiDesignCanvasWorldToDesign(ui_design_app_t* pApp, float fWorldX, float fWorldY, float* pDesignX, float* pDesignY)
{
	xui_rect_t tWorld;
	float fX;
	float fY;
	float fZoom;

	if ( (pApp == NULL) || (pApp->pArtboard == NULL) || (pDesignX == NULL) || (pDesignY == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	tWorld = xuiWidgetGetWorldRect(pApp->pArtboard);
	fX = fWorldX - tWorld.fX;
	fY = fWorldY - tWorld.fY;
	if ( fX < 0.0f || fY < 0.0f || fX > tWorld.fW || fY > tWorld.fH ) return XUI_ERROR;
	fZoom = pApp->pSession->fZoom > 0.0f ? pApp->pSession->fZoom : 1.0f;
	*pDesignX = fX / fZoom;
	*pDesignY = fY / fZoom;
	return XUI_OK;
}

static int __uiDesignCanvasWorldToDesignClamped(ui_design_app_t* pApp, float fWorldX, float fWorldY, float* pDesignX, float* pDesignY)
{
	xui_rect_t tWorld;
	float fX;
	float fY;
	float fZoom;

	if ( (pApp == NULL) || (pApp->pArtboard == NULL) || (pDesignX == NULL) || (pDesignY == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	tWorld = xuiWidgetGetWorldRect(pApp->pArtboard);
	fX = fWorldX - tWorld.fX;
	fY = fWorldY - tWorld.fY;
	if ( fX < 0.0f ) fX = 0.0f;
	if ( fY < 0.0f ) fY = 0.0f;
	if ( fX > tWorld.fW ) fX = tWorld.fW;
	if ( fY > tWorld.fH ) fY = tWorld.fH;
	fZoom = pApp->pSession->fZoom > 0.0f ? pApp->pSession->fZoom : 1.0f;
	*pDesignX = fX / fZoom;
	*pDesignY = fY / fZoom;
	return XUI_OK;
}

int uiDesignCanvasSetZoom(ui_design_app_t* pApp, float fZoom, float fAnchorWorldX, float fAnchorWorldY, int bKeepAnchor)
{
	xui_rect_t tWorld;
	float fOldZoom;
	float fDesignX;
	float fDesignY;
	float fCanvasCenterX;
	float fCanvasCenterY;
	int iRet;
	int iResult;
	int i;

	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( fZoom < UI_DESIGN_ZOOM_MIN ) fZoom = UI_DESIGN_ZOOM_MIN;
	if ( fZoom > UI_DESIGN_ZOOM_MAX ) fZoom = UI_DESIGN_ZOOM_MAX;
	fOldZoom = pApp->pSession->fZoom > 0.0f ? pApp->pSession->fZoom : 1.0f;
	if ( bKeepAnchor && pApp->pArtboard != NULL ) {
		tWorld = xuiWidgetGetWorldRect(pApp->pArtboard);
		fDesignX = (fAnchorWorldX - tWorld.fX) / fOldZoom;
		fDesignY = (fAnchorWorldY - tWorld.fY) / fOldZoom;
		fCanvasCenterX = tWorld.fX + tWorld.fW * 0.5f - pApp->pSession->fCanvasPanX;
		fCanvasCenterY = tWorld.fY + tWorld.fH * 0.5f - pApp->pSession->fCanvasPanY;
		pApp->pSession->fCanvasPanX = fAnchorWorldX - fDesignX * fZoom - (fCanvasCenterX - UI_DESIGN_ARTBOARD_WIDTH * fZoom * 0.5f);
		pApp->pSession->fCanvasPanY = fAnchorWorldY - fDesignY * fZoom - (fCanvasCenterY - UI_DESIGN_ARTBOARD_HEIGHT * fZoom * 0.5f);
	}
	pApp->pSession->fZoom = fZoom;
	iResult = XUI_OK;
	for ( i = 0; i < pApp->pSession->tModel.iNodeCount; ++i ) {
		if ( pApp->pSession->tModel.arrNodes[i].pWidget == NULL ) continue;
		iRet = uiDesignAppSyncNodeWidget(pApp, &pApp->pSession->tModel.arrNodes[i]);
		if ( iResult == XUI_OK && iRet != XUI_OK ) iResult = iRet;
	}
	uiDesignAppUpdateCommandUI(pApp);
	uiDesignAppInvalidate(pApp);
	return iResult;
}

int uiDesignCanvasZoomFit(ui_design_app_t* pApp)
{
	xui_rect_t tContent;
	float fZoomX;
	float fZoomY;
	float fZoom;

	if ( (pApp == NULL) || (pApp->pCanvas == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	tContent = xuiWidgetGetContentRect(pApp->pCanvas);
	if ( tContent.fW <= 56.0f || tContent.fH <= 56.0f ) return XUI_ERROR;
	fZoomX = (tContent.fW - 56.0f) / UI_DESIGN_ARTBOARD_WIDTH;
	fZoomY = (tContent.fH - 56.0f) / UI_DESIGN_ARTBOARD_HEIGHT;
	fZoom = __uiDesignMinF(fZoomX, fZoomY);
	pApp->pSession->fCanvasPanX = 0.0f;
	pApp->pSession->fCanvasPanY = 0.0f;
	return uiDesignCanvasSetZoom(pApp, fZoom, 0.0f, 0.0f, 0);
}

int uiDesignCanvasDropTool(ui_design_app_t* pApp, ui_design_node_type_t iType, float fWorldX, float fWorldY)
{
	float fDesignX;
	float fDesignY;

	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( uiDesignCanvasWorldToDesign(pApp, fWorldX, fWorldY, &fDesignX, &fDesignY) != XUI_OK ) {
		(void)uiDesignAppRollbackHistoryTransaction(pApp);
		return XUI_ERROR;
	}
	int iRet = pApp->pSession->sHistoryTransactionBefore != NULL ? XUI_OK : uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Create");
	if ( iRet != XUI_OK ) return iRet;
	iRet = uiDesignAppAddNodeAt(pApp, iType, fDesignX, fDesignY, NULL);
	if ( iRet != XUI_OK ) {
		(void)uiDesignAppRollbackHistoryTransaction(pApp);
		return iRet;
	}
	return uiDesignAppCommitHistoryTransaction(pApp);
}

int uiDesignCanvasPlaceToolRect(ui_design_app_t* pApp, ui_design_node_type_t iType, xui_rect_t tDesignRect, int* pId)
{
	ui_design_node_t* pNode;
	xui_rect_t tParentHost;
	xui_rect_t tLocal;
	int iId;
	int iRet;

	if ( (pApp == NULL) || (iType == UI_DESIGN_NODE_NONE) ) return XUI_ERROR_INVALID_ARGUMENT;
	tDesignRect = __uiDesignNormalizeRect(tDesignRect.fX, tDesignRect.fY, tDesignRect.fX + tDesignRect.fW, tDesignRect.fY + tDesignRect.fH);
	if ( tDesignRect.fW < UI_DESIGN_PLACE_MIN_SIZE ) tDesignRect.fW = UI_DESIGN_PLACE_MIN_SIZE;
	if ( tDesignRect.fH < UI_DESIGN_PLACE_MIN_SIZE ) tDesignRect.fH = UI_DESIGN_PLACE_MIN_SIZE;
	iId = 0;
	iRet = uiDesignAppAddNodeAt(pApp, iType, tDesignRect.fX + tDesignRect.fW * 0.5f, tDesignRect.fY + tDesignRect.fH * 0.5f, &iId);
	if ( iRet != XUI_OK ) return iRet;
	pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iId);
	if ( pNode == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( uiDesignModelCanFreeTransformNode(&pApp->pSession->tModel, pNode) ) {
		tLocal = tDesignRect;
		if ( pNode->iParentId != 0 && uiDesignModelGetChildHostRect(&pApp->pSession->tModel, pNode->iParentId, &tParentHost) == XUI_OK ) {
			tLocal.fX -= tParentHost.fX;
			tLocal.fY -= tParentHost.fY;
			if ( tLocal.fX < 0.0f ) {
				tLocal.fW += tLocal.fX;
				tLocal.fX = 0.0f;
			}
			if ( tLocal.fY < 0.0f ) {
				tLocal.fH += tLocal.fY;
				tLocal.fY = 0.0f;
			}
			tLocal.fW = __uiDesignMaxF(UI_DESIGN_PLACE_MIN_SIZE, tLocal.fW);
			tLocal.fH = __uiDesignMaxF(UI_DESIGN_PLACE_MIN_SIZE, tLocal.fH);
		}
		iRet = uiDesignAppSetNodeRect(pApp, iId, tLocal);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pId != NULL ) *pId = iId;
	return XUI_OK;
}

int uiDesignCanvasSelectRect(ui_design_app_t* pApp, xui_rect_t tDesignRect)
{
	ui_design_node_t* pNode;
	xui_rect_t tNodeRect;
	char sStatus[64];
	int i;
	int iRet;
	int iCount;
	int bHit;

	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	tDesignRect = __uiDesignNormalizeRect(tDesignRect.fX, tDesignRect.fY, tDesignRect.fX + tDesignRect.fW, tDesignRect.fY + tDesignRect.fH);
	pApp->iEditingProperty = UI_DESIGN_PROPERTY_NONE;
	pApp->iEditLength = 0;
	pApp->sEditBuffer[0] = '\0';
	iRet = uiDesignModelClearSelection(&pApp->pSession->tModel);
	if ( iRet != XUI_OK ) return iRet;
	iCount = 0;
	for ( i = 0; i < pApp->pSession->tModel.iNodeCount; ++i ) {
		pNode = &pApp->pSession->tModel.arrNodes[i];
		if ( !pNode->bVisible ) continue;
		if ( __uiDesignCanvasNodeRect(pApp, pNode, &tNodeRect) != XUI_OK ) continue;
		bHit = pApp->pSession->bMarqueeSelectContain ?
			__uiDesignRectContainsRect(tDesignRect, tNodeRect) :
			__uiDesignRectIntersects(tDesignRect, tNodeRect);
		if ( !bHit ) continue;
		iRet = uiDesignModelAddSelection(&pApp->pSession->tModel, pNode->iId);
		if ( iRet != XUI_OK ) return iRet;
		iCount++;
	}
	(void)uiDesignInspectorRefresh(pApp);
	snprintf(sStatus, sizeof(sStatus), "%d selected", iCount);
	uiDesignAppSetStatus(pApp, (iCount > 0) ? sStatus : "Ready");
	uiDesignAppUpdateCommandUI(pApp);
	uiDesignAppInvalidate(pApp);
	return XUI_OK;
}

static xui_rect_t __uiDesignResizeRect(xui_rect_t tStart, int iHandle, float fDX, float fDY)
{
	xui_rect_t tRect;
	float fRight;
	float fBottom;
	const float fMinW = 12.0f;
	const float fMinH = 12.0f;

	tRect = tStart;
	fRight = tStart.fX + tStart.fW;
	fBottom = tStart.fY + tStart.fH;
	switch ( iHandle ) {
	case UI_DESIGN_HANDLE_NW:
		tRect.fX = tStart.fX + fDX;
		tRect.fY = tStart.fY + fDY;
		tRect.fW = fRight - tRect.fX;
		tRect.fH = fBottom - tRect.fY;
		break;
	case UI_DESIGN_HANDLE_N:
		tRect.fY = tStart.fY + fDY;
		tRect.fH = fBottom - tRect.fY;
		break;
	case UI_DESIGN_HANDLE_NE:
		tRect.fY = tStart.fY + fDY;
		tRect.fW = tStart.fW + fDX;
		tRect.fH = fBottom - tRect.fY;
		break;
	case UI_DESIGN_HANDLE_E:
		tRect.fW = tStart.fW + fDX;
		break;
	case UI_DESIGN_HANDLE_SE:
		tRect.fW = tStart.fW + fDX;
		tRect.fH = tStart.fH + fDY;
		break;
	case UI_DESIGN_HANDLE_S:
		tRect.fH = tStart.fH + fDY;
		break;
	case UI_DESIGN_HANDLE_SW:
		tRect.fX = tStart.fX + fDX;
		tRect.fW = fRight - tRect.fX;
		tRect.fH = tStart.fH + fDY;
		break;
	case UI_DESIGN_HANDLE_W:
		tRect.fX = tStart.fX + fDX;
		tRect.fW = fRight - tRect.fX;
		break;
	default:
		break;
	}
	if ( tRect.fW < fMinW ) {
		if ( iHandle == UI_DESIGN_HANDLE_W || iHandle == UI_DESIGN_HANDLE_NW || iHandle == UI_DESIGN_HANDLE_SW ) tRect.fX = fRight - fMinW;
		tRect.fW = fMinW;
	}
	if ( tRect.fH < fMinH ) {
		if ( iHandle == UI_DESIGN_HANDLE_N || iHandle == UI_DESIGN_HANDLE_NW || iHandle == UI_DESIGN_HANDLE_NE ) tRect.fY = fBottom - fMinH;
		tRect.fH = fMinH;
	}
	if ( tRect.fX < 0.0f ) tRect.fX = 0.0f;
	if ( tRect.fY < 0.0f ) tRect.fY = 0.0f;
	return tRect;
}

static void __uiDesignCanvasCaptureMoveNodes(ui_design_app_t* pApp, int iHit)
{
	ui_design_node_t* pNode;
	int i;
	int iId;

	if ( pApp == NULL ) return;
	pApp->iCanvasDragNodeCount = 0;
	if ( iHit > 0 && uiDesignModelIsSelected(&pApp->pSession->tModel, iHit) ) {
		for ( i = 0; i < uiDesignModelGetSelectionCount(&pApp->pSession->tModel); ++i ) {
			iId = uiDesignModelGetSelectionId(&pApp->pSession->tModel, i);
			pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iId);
			if ( pNode == NULL || !__uiDesignCanvasCanFreeTransform(pApp, pNode) ) continue;
			if ( pApp->iCanvasDragNodeCount >= UI_DESIGN_MAX_NODES ) break;
			pApp->arrCanvasDragNodeIds[pApp->iCanvasDragNodeCount] = iId;
			pApp->arrCanvasDragStartRects[pApp->iCanvasDragNodeCount] = pNode->tRect;
			pApp->iCanvasDragNodeCount++;
		}
	} else if ( iHit > 0 ) {
		pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iHit);
		if ( pNode != NULL && __uiDesignCanvasCanFreeTransform(pApp, pNode) ) {
			pApp->arrCanvasDragNodeIds[0] = iHit;
			pApp->arrCanvasDragStartRects[0] = pNode->tRect;
			pApp->iCanvasDragNodeCount = 1;
		}
	}
}

static int __uiDesignCanvasListRow(const ui_design_node_t* pNode, float fX, float fY, xui_rect_t* pRow)
{
	xui_widget pList = pNode->pWidget;
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pList);
	int bTree = pNode->iType == UI_DESIGN_NODE_TREEVIEW;
	xui_rect_t tViewport = bTree ? xuiTreeViewGetViewportRect(pList) : xuiListViewGetViewportRect(pList);
	fX -= tWorld.fX;
	fY -= tWorld.fY;
	if ( !__uiDesignRectContains(tViewport, fX, fY) ) return -1;
	int iRow = bTree ? xuiTreeViewGetItemAt(pList, fX, fY) : xuiListViewGetItemAt(pList, fX, fY);
	if ( iRow < 0 ) return -1;
	*pRow = bTree ? xuiTreeViewGetItemRect(pList, iRow) : xuiListViewGetItemRect(pList, iRow);
	float fEnd = __uiDesignMinF(pRow->fY + pRow->fH, tViewport.fY + tViewport.fH);
	pRow->fX = tWorld.fX + tViewport.fX;
	pRow->fY = __uiDesignMaxF(pRow->fY, tViewport.fY);
	pRow->fW = tViewport.fW;
	pRow->fH = fEnd - pRow->fY;
	pRow->fY += tWorld.fY;
	return bTree ? xuiTreeViewGetVisibleNodeId(pList, iRow) : iRow;
}

static int __uiDesignCanvasTableHeader(xui_widget pTable, float fX, float fY, int bEdge, xui_rect_t* pGuide)
{
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pTable);
	xui_rect_t tViewport = xuiTableViewGetViewportRect(pTable);
	xui_widget pFrame = xuiTableViewGetFrameWidget(pTable);
	if ( pFrame == NULL ) return -1;
	xui_rect_t tFrame = xuiWidgetGetRect(pFrame);
	float fHeight = tFrame.fY - tFrame.fX;
	float fOffset = 0.0f;
	(void)xuiTableViewGetOffset(pTable, &fOffset, NULL);
	float fLeft = tWorld.fX + tViewport.fX;
	float fTop = tWorld.fY + tFrame.fX;
	if ( fX < fLeft || fX >= fLeft + tViewport.fW || fY < fTop || fY >= fTop + fHeight ) return -1;
	float fEdge = fLeft - fOffset;
	for ( int i = 0; i < xuiTableViewGetColumnCount(pTable); ++i ) {
		const xui_table_view_column_t* pColumn = xuiTableViewGetColumn(pTable, i);
		if ( pColumn == NULL || !pColumn->bVisible ) continue;
		float fStart = fEdge;
		fEdge += xuiTableViewGetColumnWidth(pTable, i);
		if ( !bEdge && fX >= fStart && fX < fEdge ) return i;
		if ( pColumn->bResizable && fEdge >= fLeft && fEdge <= fLeft + tViewport.fW && __uiDesignAbsF(fX - fEdge) <= 5.0f ) {
			*pGuide = (xui_rect_t){fEdge, fTop, 2.0f, fHeight + tViewport.fH};
			return i;
		}
	}
	return -1;
}

static int __uiDesignCanvasQueryCursor(xui_widget pWidget, int iX, int iY, void* pUser)
{
	ui_design_app_t* pApp = pUser;
	const ui_design_node_t* pNode = uiDesignModelGetSelected(&pApp->pSession->tModel);
	xui_rect_t tRect;
	(void)pWidget;
	if ( pNode == NULL || pNode->pWidget == NULL || pApp->iActiveTool != UI_DESIGN_NODE_NONE ) return XUI_CURSOR_INHERIT;
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pNode->pWidget);
	float fX = iX - tWorld.fX, fY = iY - tWorld.fY;
	if ( pNode->iType == UI_DESIGN_NODE_SPLIT_LAYOUT ) {
		for ( int i = 0; i + 1 < xuiSplitLayoutGetPaneCount(pNode->pWidget); ++i ) {
			tRect = xuiSplitLayoutGetDividerHitRect(pNode->pWidget, i);
			if ( tRect.fW > 0 && tRect.fH > 0 && __uiDesignRectContains(tRect, fX, fY) )
				return xuiSplitLayoutGetOrientation(pNode->pWidget) == XUI_ORIENTATION_VERTICAL ? XUI_CURSOR_RESIZE_EW : XUI_CURSOR_RESIZE_NS;
		}
	} else if ( pNode->iType == UI_DESIGN_NODE_DOCK_PANEL ) {
		xui_dock_hit_t tHit = {.iSize = sizeof(tHit)};
		(void)xuiDockPanelHitTest(pNode->pWidget, fX, fY, &tHit);
		if ( tHit.iType == XUI_DOCK_PANEL_HIT_SPLITTER ) return tHit.tRect.fW <= tHit.tRect.fH ? XUI_CURSOR_RESIZE_EW : XUI_CURSOR_RESIZE_NS;
		if ( tHit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB || tHit.iType == XUI_DOCK_PANEL_HIT_PANE_CAPTION ) return XUI_CURSOR_MOVE;
	} else if ( pNode->iType == UI_DESIGN_NODE_LISTVIEW || pNode->iType == UI_DESIGN_NODE_TREEVIEW ) {
		if ( __uiDesignCanvasListRow(pNode, iX, iY, &tRect) >= 0 ) return XUI_CURSOR_MOVE;
	} else {
		xui_widget pTable = uiDesignRegistryTableView(pNode);
		if ( pTable != NULL && __uiDesignCanvasTableHeader(pTable, iX, iY, 1, &tRect) >= 0 ) return XUI_CURSOR_RESIZE_EW;
	}
	return XUI_CURSOR_INHERIT;
}

static int __uiDesignCanvasDispatchDock(ui_design_app_t* pApp, xui_widget pDock, const xui_event_t* pEvent)
{
	xui_event_t tEvent = *pEvent;
	tEvent.pTarget = pDock;
	return xuiDispatchEvent(pApp->pContext, &tEvent);
}

void uiDesignCanvasFinishNativeEdit(ui_design_app_t* pApp)
{
	if ( pApp->iCanvasDragMode != UI_DESIGN_CANVAS_MODE_NATIVE_DOCK ) return;
	ui_design_model_t* pModel = &pApp->pSession->tModel;
	int iWindow = pApp->iCanvasEditTarget;
	ui_design_node_t* pNode = uiDesignModelGetNode(pModel, pApp->iCanvasDragNodeId);
	if ( pNode != NULL && xuiGetPointerCapture(pApp->pContext) == pNode->pWidget ) return;
	pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
	pApp->iCanvasDragNodeId = 0;
	if ( pNode == NULL || xuiDockPanelGetChangeCount(pNode->pWidget) == pApp->iCanvasNativeChange ) {
		uiDesignAppCancelHistoryTransaction(pApp);
	} else if ( uiDesignRegistrySaveDockLayout(pNode) == XUI_OK ) {
		++pModel->iRevision;
		(void)uiDesignAppCommitHistoryTransaction(pApp);
	} else {
		(void)uiDesignAppRollbackHistoryTransaction(pApp);
		uiDesignAppSetStatus(pApp, "Dock layout could not be saved");
		return;
	}
	if ( pNode != NULL && iWindow >= 0 ) (void)uiDesignAppSelectPart(pApp, pNode->iId, iWindow + 1);
	if ( pNode != NULL && pApp->iCanvasMemberEditorNodeId == pNode->iId ) {
		pApp->iCanvasMemberEditorNodeId = 0;
		(void)uiDesignInspectorOpenMemberEditor(pApp, pNode->iId, pApp->iCanvasMemberEditorIndex);
	}
	uiDesignAppInvalidate(pApp);
}

static int __uiDesignCanvasSelectSection(ui_design_app_t* pApp, ui_design_node_t* pNode, float fX, float fY, int bHover)
{
	xui_widget pWidget = pNode->pWidget;
	int bTabs = pNode->iType == UI_DESIGN_NODE_TABS;
	int iCount = bTabs ? xuiTabsGetItemCount(pWidget) : xuiAccordionGetSectionCount(pWidget);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	int iSection;
	for ( iSection = 0; iSection < iCount; ++iSection ) {
		xui_rect_t tHeader = bTabs ? xuiTabsGetTabRect(pWidget, iSection) : xuiAccordionGetHeaderRect(pWidget, iSection);
		if ( tHeader.fW > 0 && tHeader.fH > 0 && __uiDesignRectContains(tHeader, fX - tWorld.fX, fY - tWorld.fY) ) break;
	}
	if ( iSection == iCount ) return 0;
	if ( bHover && (bTabs ? xuiTabsGetSelected(pWidget) == iSection : xuiAccordionIsExpanded(pWidget, iSection)) ) return 1;
	if ( bHover && pApp->pSession->sHistoryTransactionBefore == NULL &&
	     uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Create") != XUI_OK ) return 1;
	if ( !bHover && uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, bTabs ? "Select Tab" : "Toggle Section") != XUI_OK ) return 1;
	char sValue[UI_DESIGN_PROPERTY_VALUE_CAPACITY];
	int iRet;
	if ( bTabs ) {
		iRet = xuiTabsSetSelected(pWidget, iSection);
		if ( iRet == XUI_OK && xuiTabsGetSelected(pWidget) == iSection &&
		     uiDesignNodeGetPropertyInt(pNode, "data.selected", 0) != iSection ) {
			snprintf(sValue, sizeof(sValue), "%d", iSection);
			iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.selected", sValue);
		}
	} else if ( xuiAccordionIsSectionEnabled(pWidget, iSection) ) {
		iRet = xuiAccordionSetExpanded(pWidget, iSection, !xuiAccordionIsExpanded(pWidget, iSection));
		size_t iLength = 0;
		for ( int i = 0; iRet == XUI_OK && i < iCount; ++i ) {
			int iWritten = snprintf(sValue + iLength, sizeof(sValue) - iLength, "%s%s|%d|%d|%d", i == 0 ? "" : "\n",
				xuiAccordionGetSectionTitle(pWidget, i), xuiAccordionIsExpanded(pWidget, i),
				!xuiAccordionIsSectionEnabled(pWidget, i), xuiAccordionGetSectionId(pWidget, i));
			if ( iWritten < 0 || (size_t)iWritten >= sizeof(sValue) - iLength ) iRet = XUI_ERROR_BUFFER_TOO_SMALL;
			else iLength += (size_t)iWritten;
		}
		if ( iRet == XUI_OK ) iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.sections", sValue);
	} else iRet = XUI_OK;
	if ( !bHover ) {
		if ( iRet == XUI_OK ) {
			(void)uiDesignAppCommitHistoryTransaction(pApp);
			(void)uiDesignAppSelectPart(pApp, pNode->iId, iSection + 1);
		} else (void)uiDesignAppRollbackHistoryTransaction(pApp);
	} else if ( iRet == XUI_OK ) (void)xuiLayout(pApp->pContext);
	uiDesignAppInvalidate(pApp);
	return 1;
}

void uiDesignCanvasRevealDropSlot(ui_design_app_t* pApp, float fWorldX, float fWorldY, int iExclude)
{
	float fX, fY;
	if ( uiDesignCanvasWorldToDesign(pApp, fWorldX, fWorldY, &fX, &fY) != XUI_OK ) return;
	ui_design_model_t* pModel = &pApp->pSession->tModel;
	ui_design_node_t* pOver = uiDesignModelGetNode(pModel, __uiDesignCanvasHitNode(pApp, fX, fY));
	if ( pOver == NULL || pOver->pWidget == NULL || (pOver->iType != UI_DESIGN_NODE_TABS && pOver->iType != UI_DESIGN_NODE_ACCORDION) ) return;
	for ( const ui_design_node_t* pAncestor = pOver; pAncestor != NULL; pAncestor = uiDesignModelGetNodeConst(pModel, pAncestor->iParentId) ) {
		if ( pAncestor->iId == iExclude ) return;
	}
	(void)__uiDesignCanvasSelectSection(pApp, pOver, fWorldX, fWorldY, 1);
}

static int __uiDesignCanvasBeginControlEdit(ui_design_app_t* pApp, ui_design_node_t* pNode, const xui_event_t* pEvent)
{
	if ( pNode == NULL || pNode->pWidget == NULL || (pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_SHIFT)) != 0u ) return 0;
	if ( pNode->iType == UI_DESIGN_NODE_TABS || pNode->iType == UI_DESIGN_NODE_ACCORDION ) {
		return __uiDesignCanvasSelectSection(pApp, pNode, pEvent->fX, pEvent->fY, 0);
	}
	if ( pNode->iType == UI_DESIGN_NODE_DOCK_PANEL ) {
		xui_rect_t tWorld = xuiWidgetGetWorldRect(pNode->pWidget);
		xui_dock_hit_t tHit = {.iSize = sizeof(tHit)};
		(void)xuiDockPanelHitTest(pNode->pWidget, pEvent->fX - tWorld.fX, pEvent->fY - tWorld.fY, &tHit);
		if ( tHit.iType != XUI_DOCK_PANEL_HIT_PANE_TAB && tHit.iType != XUI_DOCK_PANEL_HIT_PANE_CAPTION &&
		     tHit.iType != XUI_DOCK_PANEL_HIT_SPLITTER ) return 0;
		if ( uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Edit Dock Layout") != XUI_OK ) return 1;
		pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NATIVE_DOCK;
		pApp->iCanvasDragNodeId = pNode->iId;
		pApp->iCanvasNativeChange = xuiDockPanelGetChangeCount(pNode->pWidget);
		pApp->iCanvasEditTarget = tHit.iWindow;
		if ( __uiDesignCanvasDispatchDock(pApp, pNode->pWidget, pEvent) != XUI_OK ) {
			pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
			(void)uiDesignAppRollbackHistoryTransaction(pApp);
		} else (void)xuiLayout(pApp->pContext);
		return 1;
	}
	xui_widget pTable = uiDesignRegistryTableView(pNode);
	xui_rect_t tGuide = {0};
	int iMode;
	int iIndex;
	if ( pTable != NULL ) {
		iMode = UI_DESIGN_CANVAS_MODE_COLUMN_WIDTH;
		iIndex = __uiDesignCanvasTableHeader(pTable, pEvent->fX, pEvent->fY, 1, &tGuide);
		if ( iIndex < 0 ) {
			int iColumn = __uiDesignCanvasTableHeader(pTable, pEvent->fX, pEvent->fY, 0, &tGuide);
			if ( iColumn >= 0 ) (void)uiDesignAppSelectPart(pApp, pNode->iId, iColumn + 1);
			return iColumn >= 0;
		}
	} else if ( pNode->iType == UI_DESIGN_NODE_LISTVIEW || pNode->iType == UI_DESIGN_NODE_TREEVIEW ) {
		iMode = UI_DESIGN_CANVAS_MODE_ROW_ORDER;
		iIndex = __uiDesignCanvasListRow(pNode, pEvent->fX, pEvent->fY, &tGuide);
		tGuide = (xui_rect_t){0};
	} else return 0;
	if ( iIndex < 0 ) return 0;
	if ( uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, pTable != NULL ? "Resize Table Column" : "Reorder Rows") != XUI_OK ) return 1;
	if ( xuiSetPointerCapture(pApp->pContext, pApp->pOverlay) != XUI_OK ) {
		uiDesignAppCancelHistoryTransaction(pApp);
		return 1;
	}
	pApp->iCanvasDragMode = iMode;
	pApp->iCanvasDragNodeId = pNode->iId;
	pApp->iCanvasDragHandle = iIndex;
	pApp->iCanvasEditTarget = -1;
	pApp->fCanvasDragStartX = pEvent->fX;
	pApp->fCanvasDragStartY = pEvent->fY;
	pApp->tCanvasDragStartRect = pApp->tCanvasEditGuide = tGuide;
	uiDesignAppInvalidate(pApp);
	return 1;
}

static void __uiDesignCanvasUpdateControlEdit(ui_design_app_t* pApp, ui_design_node_t* pNode, const xui_event_t* pEvent)
{
	if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_COLUMN_WIDTH ) {
		xui_widget pTable = uiDesignRegistryTableView(pNode);
		int iColumn = pApp->iCanvasDragHandle;
		const xui_table_view_column_t* pColumn = xuiTableViewGetColumn(pTable, iColumn);
		if ( pColumn == NULL ) return;
		float fOldWidth = xuiTableViewGetColumnWidth(pTable, iColumn);
		float fWidth = __uiDesignMaxF(pColumn->fMinWidth, fOldWidth + pEvent->fX - pApp->fCanvasDragStartX);
		if ( pColumn->fMaxWidth > 0.0f ) fWidth = __uiDesignMinF(fWidth, pColumn->fMaxWidth);
		pApp->fCanvasEditValue = fWidth;
		pApp->tCanvasEditGuide = pApp->tCanvasDragStartRect;
		pApp->tCanvasEditGuide.fX += fWidth - fOldWidth;
	} else {
		xui_rect_t tRect;
		int iTarget = __uiDesignCanvasListRow(pNode, pEvent->fX, pEvent->fY, &tRect);
		int iSource = pApp->iCanvasDragHandle;
		if ( iTarget >= 0 && pNode->iType == UI_DESIGN_NODE_TREEVIEW ) {
			const xui_tree_view_node_t* pFrom = xuiTreeViewGetNodeById(pNode->pWidget, iSource);
			const xui_tree_view_node_t* pTo = xuiTreeViewGetNodeById(pNode->pWidget, iTarget);
			if ( pFrom == NULL || pTo == NULL || pFrom->iParent != pTo->iParent ) iTarget = -1;
		}
		pApp->iCanvasEditTarget = iTarget;
		pApp->tCanvasEditGuide = (xui_rect_t){0};
		if ( iTarget >= 0 && iTarget != iSource ) {
			pApp->bCanvasEditAfter = pEvent->fY >= tRect.fY + tRect.fH * 0.5f;
			if ( pApp->bCanvasEditAfter ) tRect.fY += tRect.fH;
			tRect.fH = 2.0f;
			pApp->tCanvasEditGuide = tRect;
		}
	}
	uiDesignAppInvalidate(pApp);
}

static int __uiDesignCanvasCommitControlEdit(ui_design_app_t* pApp, ui_design_node_t* pNode)
{
	char sText[UI_DESIGN_PROPERTY_VALUE_CAPACITY];
	int iSource = pApp->iCanvasDragHandle;
	if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_COLUMN_WIDTH ) {
		xui_widget pTable = uiDesignRegistryTableView(pNode);
		if ( xuiTableViewGetColumnWidth(pTable, iSource) == pApp->fCanvasEditValue ) return XUI_OK;
		int iRet = uiDesignRegistryFormatTableWidth(pNode, iSource, pApp->fCanvasEditValue, sText, sizeof(sText));
		return iRet == XUI_OK ? uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.columns", sText) : iRet;
	}
	if ( pApp->iCanvasEditTarget < 0 || pApp->iCanvasEditTarget == iSource ) return XUI_OK;
	int iRet = uiDesignRegistryFormatRowOrder(pNode, iSource, pApp->iCanvasEditTarget, pApp->bCanvasEditAfter, sText, sizeof(sText));
	if ( iRet == XUI_ERROR_NOT_FOUND ) return XUI_OK;
	if ( iRet != XUI_OK ) return iRet;
	if ( pNode->iType == UI_DESIGN_NODE_TREEVIEW ) return uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.nodes", sText);
	int iTarget = pApp->iCanvasEditTarget - (iSource < pApp->iCanvasEditTarget) + pApp->bCanvasEditAfter;
	int iSelected = uiDesignNodeGetPropertyInt(pNode, "data.selected", 0);
	int iNewSelected = iSelected;
	if ( iSelected == iSource ) iNewSelected = iTarget;
	else if ( iSource < iSelected && iSelected <= iTarget ) --iNewSelected;
	else if ( iTarget <= iSelected && iSelected < iSource ) ++iNewSelected;
	if ( iNewSelected != iSelected ) {
		char sSelected[16];
		snprintf(sSelected, sizeof(sSelected), "%d", iNewSelected);
		iRet = uiDesignModelSetProperty(&pApp->pSession->tModel, pNode->iId, "data.selected", sSelected);
		if ( iRet != XUI_OK ) return iRet;
	}
	return uiDesignAppSetNodeProperty(pApp, pNode->iId, "data.items", sText);
}

void uiDesignCanvasClearLayoutTracks(ui_design_app_t* pApp)
{
	free(pApp->pCanvasTableTracks);
	pApp->pCanvasTableTracks = NULL;
	pApp->iCanvasTableRows = pApp->iCanvasTableColumns = 0;
}

static int __uiDesignCanvasReadLayoutTracks(ui_design_app_t* pApp, xui_widget pHost)
{
	int iRows, iColumns;
	int iRet = xuiWidgetGetTableSize(pHost, &iRows, &iColumns);
	if ( iRet != XUI_OK || iRows < 1 || iColumns < 1 ) return XUI_ERROR_INVALID_ARGUMENT;
	int iCount = iRows + iColumns;
	xui_widget* ppProbes = calloc((size_t)iCount, sizeof(*ppProbes));
	xui_rect_t* pTracks = calloc((size_t)iCount, sizeof(*pTracks));
	if ( ppProbes == NULL || pTracks == NULL ) iRet = XUI_ERROR_OUT_OF_MEMORY;
	/* Empty stretch children expose XUI's solved track bounds without adding intrinsic size. */
	for ( int i = 0; iRet == XUI_OK && i < iCount; ++i ) {
		iRet = xuiWidgetCreate(pApp->pContext, &ppProbes[i]);
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetHitTestVisible(ppProbes[i], 0);
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(ppProbes[i], XUI_SIZE_FILL, XUI_SIZE_FILL);
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetTableCell(ppProbes[i], i < iRows ? i : 0,
			i < iRows ? 0 : i - iRows, i < iRows ? 1 : iRows, i < iRows ? iColumns : 1);
		if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pHost, ppProbes[i]);
	}
	if ( iRet == XUI_OK ) iRet = xuiLayout(pApp->pContext);
	if ( iRet == XUI_OK ) {
		for ( int i = 0; i < iCount; ++i ) pTracks[i] = xuiWidgetGetWorldRect(ppProbes[i]);
	}
	if ( ppProbes != NULL ) {
		for ( int i = 0; i < iCount && ppProbes[i] != NULL; ++i ) xuiWidgetDestroy(ppProbes[i]);
		free(ppProbes);
	}
	if ( iRet != XUI_OK ) { free(pTracks); return iRet; }
	pApp->pCanvasTableTracks = pTracks;
	pApp->iCanvasTableRows = iRows;
	pApp->iCanvasTableColumns = iColumns;
	return XUI_OK;
}

static int __uiDesignCanvasBeginLayoutChild(ui_design_app_t* pApp, ui_design_node_t* pNode, int bSpan, float fX, float fY)
{
	if ( pNode == NULL || pNode->iParentId == 0 || pNode->pWidget == NULL ) return 0;
	xui_widget pHost = xuiWidgetGetParent(pNode->pWidget);
	int iLayout = xuiWidgetGetLayoutType(pHost);
	if ( iLayout != XUI_LAYOUT_TABLE && (bSpan || (iLayout != XUI_LAYOUT_GRID && iLayout != XUI_LAYOUT_ROW && iLayout != XUI_LAYOUT_COLUMN)) ) return 0;
	if ( uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, bSpan ? "Resize Cell Span" : "Arrange Child") != XUI_OK ) return 0;
	if ( (iLayout == XUI_LAYOUT_TABLE && __uiDesignCanvasReadLayoutTracks(pApp, pHost) != XUI_OK) ||
	     xuiSetPointerCapture(pApp->pContext, pApp->pOverlay) != XUI_OK ) {
		uiDesignCanvasClearLayoutTracks(pApp);
		uiDesignAppCancelHistoryTransaction(pApp);
		return 0;
	}
	pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_LAYOUT_CHILD;
	pApp->iCanvasDragNodeId = pNode->iId;
	pApp->iCanvasLayoutKind = iLayout;
	pApp->bCanvasTableSpan = bSpan;
	pApp->fCanvasDragStartX = fX;
	pApp->fCanvasDragStartY = fY;
	pApp->iCanvasTableRow = pApp->iCanvasTableColumn = pApp->iCanvasEditTarget = -1;
	pApp->tCanvasEditGuide = (xui_rect_t){0};
	return 1;
}

static int __uiDesignCanvasNearestTrack(const xui_rect_t* pTracks, int iCount, float fAxis, int bColumns)
{
	int iBest = -1;
	float fBest = XUI_LAYOUT_UNBOUNDED;
	for ( int i = 0; i < iCount; ++i ) {
		float fStart = bColumns ? pTracks[i].fX : pTracks[i].fY;
		float fSize = bColumns ? pTracks[i].fW : pTracks[i].fH;
		if ( fSize <= 0 ) continue;
		float fDistance = fAxis < fStart ? fStart - fAxis : __uiDesignMaxF(0, fAxis - fStart - fSize);
		if ( fDistance < fBest ) { fBest = fDistance; iBest = i; }
	}
	return iBest;
}

static void __uiDesignCanvasUpdateLayoutChild(ui_design_app_t* pApp, ui_design_node_t* pNode, float fX, float fY)
{
	pApp->tCanvasEditGuide = (xui_rect_t){0};
	pApp->iCanvasEditTarget = pApp->iCanvasTableRow = pApp->iCanvasTableColumn = -1;
	if ( pNode == NULL || pNode->pWidget == NULL ) return;
	if ( __uiDesignAbsF(fX - pApp->fCanvasDragStartX) < 4 && __uiDesignAbsF(fY - pApp->fCanvasDragStartY) < 4 ) return;
	xui_widget pHost = xuiWidgetGetParent(pNode->pWidget);
	if ( pHost == NULL || !__uiDesignRectContains(xuiWidgetGetWorldRect(pHost), fX, fY) ) return;
	if ( pApp->iCanvasLayoutKind == XUI_LAYOUT_TABLE ) {
		const xui_rect_t* pRows = pApp->pCanvasTableTracks;
		const xui_rect_t* pColumns = pRows + pApp->iCanvasTableRows;
		int iRow = __uiDesignCanvasNearestTrack(pRows, pApp->iCanvasTableRows, fY, 0);
		int iColumn = __uiDesignCanvasNearestTrack(pColumns, pApp->iCanvasTableColumns, fX, 1);
		if ( iRow < 0 || iColumn < 0 ) return;
		int iOldRow, iOldColumn, iRowSpan, iColumnSpan;
		(void)xuiWidgetGetTableCell(pNode->pWidget, &iOldRow, &iOldColumn, &iRowSpan, &iColumnSpan);
		iOldRow = (int)__uiDesignMinF(iOldRow, pApp->iCanvasTableRows - 1);
		iOldColumn = (int)__uiDesignMinF(iOldColumn, pApp->iCanvasTableColumns - 1);
		pApp->iCanvasTableRow = iRow;
		pApp->iCanvasTableColumn = iColumn;
		int iStartRow = pApp->bCanvasTableSpan ? iOldRow : iRow;
		int iStartColumn = pApp->bCanvasTableSpan ? iOldColumn : iColumn;
		int iEndRow = pApp->bCanvasTableSpan ? (int)__uiDesignMaxF(iRow, iOldRow) :
			(int)__uiDesignMinF(iRow + iRowSpan - 1, pApp->iCanvasTableRows - 1);
		int iEndColumn = pApp->bCanvasTableSpan ? (int)__uiDesignMaxF(iColumn, iOldColumn) :
			(int)__uiDesignMinF(iColumn + iColumnSpan - 1, pApp->iCanvasTableColumns - 1);
		pApp->tCanvasEditGuide = (xui_rect_t){pColumns[iStartColumn].fX, pRows[iStartRow].fY,
			pColumns[iEndColumn].fX + pColumns[iEndColumn].fW - pColumns[iStartColumn].fX,
			pRows[iEndRow].fY + pRows[iEndRow].fH - pRows[iStartRow].fY};
		return;
	}
	const ui_design_model_t* pModel = &pApp->pSession->tModel;
	int bRow = pApp->iCanvasLayoutKind == XUI_LAYOUT_ROW;
	int bGrid = pApp->iCanvasLayoutKind == XUI_LAYOUT_GRID;
	float fBest = XUI_LAYOUT_UNBOUNDED;
	for ( int i = 0; i < pModel->iNodeCount; ++i ) {
		const ui_design_node_t* pSibling = &pModel->arrNodes[i];
		if ( pSibling->iId == pNode->iId || pSibling->pWidget == NULL ||
		     pSibling->iParentId != pNode->iParentId || xuiWidgetGetParent(pSibling->pWidget) != pHost ||
		     !xuiWidgetGetEffectiveVisible(pSibling->pWidget) ) continue;
		xui_rect_t tRect = xuiWidgetGetWorldRect(pSibling->pWidget);
		float fDX = fX - (tRect.fX + tRect.fW / 2), fDY = fY - (tRect.fY + tRect.fH / 2);
		float fDistance = bGrid ? fDX * fDX + fDY * fDY : __uiDesignAbsF(bRow ? fDX : fDY);
		if ( fDistance >= fBest ) continue;
		fBest = fDistance;
		pApp->iCanvasEditTarget = pSibling->iId;
		pApp->bCanvasEditAfter = (bRow || bGrid ? fDX : fDY) >= 0;
		if ( bRow || bGrid ) {
			if ( pApp->bCanvasEditAfter ) tRect.fX += tRect.fW;
			tRect.fW = 2;
		} else {
			if ( pApp->bCanvasEditAfter ) tRect.fY += tRect.fH;
			tRect.fH = 2;
		}
		pApp->tCanvasEditGuide = tRect;
	}
}

static int __uiDesignCanvasCommitLayoutChild(ui_design_app_t* pApp, ui_design_node_t* pNode)
{
	if ( pNode == NULL ) return XUI_OK;
	if ( pApp->iCanvasLayoutKind != XUI_LAYOUT_TABLE ) return pApp->iCanvasEditTarget > 0 ?
		uiDesignAppReorderChild(pApp, pNode->iId, pApp->iCanvasEditTarget, pApp->bCanvasEditAfter) : XUI_OK;
	int iRow = pApp->iCanvasTableRow, iColumn = pApp->iCanvasTableColumn;
	if ( iRow < 0 || iColumn < 0 ) return XUI_OK;
	int iOldRow, iOldColumn, iRowSpan, iColumnSpan;
	int iRet = xuiWidgetGetTableCell(pNode->pWidget, &iOldRow, &iOldColumn, &iRowSpan, &iColumnSpan);
	if ( iRet != XUI_OK ) return iRet;
	if ( pApp->bCanvasTableSpan ) {
		iRowSpan = (int)__uiDesignMaxF(1, iRow - iOldRow + 1);
		iColumnSpan = (int)__uiDesignMaxF(1, iColumn - iOldColumn + 1);
		iRow = iOldRow;
		iColumn = iOldColumn;
	} else {
		iRowSpan = (int)__uiDesignMinF(iRowSpan, pApp->iCanvasTableRows - iRow);
		iColumnSpan = (int)__uiDesignMinF(iColumnSpan, pApp->iCanvasTableColumns - iColumn);
	}
	return uiDesignAppSetTablePlacement(pApp, pNode->iId, iRow, iColumn, iRowSpan, iColumnSpan);
}

static const char* const g_arrLayoutMetricProperty[] = {
	"layout.paddingLeft", "layout.paddingTop", "layout.paddingRight", "layout.paddingBottom", "layout.gap"
};

static int __uiDesignCanvasBeginLayoutMetric(ui_design_app_t* pApp, ui_design_node_t* pNode, float fX, float fY)
{
	if ( pNode == NULL || pNode->pWidget == NULL || !uiDesignNodeTypeIsContainer(pNode->iType) || __uiDesignCanvasSlotCount(pNode) > 0 ) return 0;
	xui_widget pHost = pNode->pWidget;
	switch ( pNode->iType ) {
	case UI_DESIGN_NODE_PANEL: pHost = xuiPanelGetClientWidget(pHost); break;
	case UI_DESIGN_NODE_WINDOW: pHost = xuiWindowGetClientWidget(pHost); break;
	case UI_DESIGN_NODE_SCROLL_VIEW: pHost = xuiScrollViewGetContentWidget(pHost); break;
	case UI_DESIGN_NODE_SCROLL_FRAME: pHost = xuiScrollFrameGetViewportWidget(pHost); break;
	default: break;
	}
	if ( pHost == NULL ) return 0;
	xui_rect_t tHost = xuiWidgetGetWorldRect(pHost);
	if ( !__uiDesignRectContains(tHost, fX, fY) ) return 0;
	xui_layout_t tLayout = xuiWidgetGetLayout(pHost);
	float arrValues[] = {tLayout.tPadding.fLeft, tLayout.tPadding.fTop, tLayout.tPadding.fRight, tLayout.tPadding.fBottom, tLayout.fGap};
	xui_rect_t arrGuides[] = {
		{tHost.fX + arrValues[0], tHost.fY, 2, tHost.fH},
		{tHost.fX, tHost.fY + arrValues[1], tHost.fW, 2},
		{tHost.fX + tHost.fW - arrValues[2], tHost.fY, 2, tHost.fH},
		{tHost.fX, tHost.fY + tHost.fH - arrValues[3], tHost.fW, 2},
		{0}
	};
	if ( tLayout.iLayoutType == XUI_LAYOUT_ROW || tLayout.iLayoutType == XUI_LAYOUT_COLUMN ) {
		xui_widget pFirst = xuiWidgetGetFirstChild(pHost);
		while ( pFirst != NULL && !xuiWidgetGetEffectiveVisible(pFirst) ) pFirst = xuiWidgetGetNextSibling(pFirst);
		xui_widget pSecond = pFirst != NULL ? xuiWidgetGetNextSibling(pFirst) : NULL;
		while ( pSecond != NULL && !xuiWidgetGetEffectiveVisible(pSecond) ) pSecond = xuiWidgetGetNextSibling(pSecond);
		if ( pSecond != NULL ) {
			xui_rect_t tFirst = xuiWidgetGetWorldRect(pFirst), tSecond = xuiWidgetGetWorldRect(pSecond);
			arrGuides[4] = tLayout.iLayoutType == XUI_LAYOUT_ROW ?
				(xui_rect_t){(tFirst.fX + tFirst.fW + tSecond.fX) / 2, tHost.fY, 2, tHost.fH} :
				(xui_rect_t){tHost.fX, (tFirst.fY + tFirst.fH + tSecond.fY) / 2, tHost.fW, 2};
		}
	}
	int iMetric = -1;
	float fClosest = 7;
	for ( int i = 0; i < 5; ++i ) {
		if ( arrGuides[i].fW <= 0 || arrGuides[i].fH <= 0 ) continue;
		float fDistance = __uiDesignAbsF(arrGuides[i].fW == 2 ? fX - arrGuides[i].fX : fY - arrGuides[i].fY);
		if ( fDistance < fClosest ) { fClosest = fDistance; iMetric = i; }
	}
	if ( iMetric < 0 || uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Edit Layout Spacing") != XUI_OK ) return 0;
	if ( xuiSetPointerCapture(pApp->pContext, pApp->pOverlay) != XUI_OK ) { uiDesignAppCancelHistoryTransaction(pApp); return 0; }
	pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_LAYOUT_METRIC;
	pApp->iCanvasDragNodeId = pNode->iId;
	pApp->iCanvasDragHandle = iMetric;
	pApp->fCanvasDragStartX = fX;
	pApp->fCanvasDragStartY = fY;
	pApp->fCanvasDividerStart = pApp->fCanvasEditValue = arrValues[iMetric];
	pApp->tCanvasEditGuide = pApp->tCanvasDragStartRect = arrGuides[iMetric];
	uiDesignAppInvalidate(pApp);
	return 1;
}

static void __uiDesignCanvasUpdateLayoutMetric(ui_design_app_t* pApp, float fX, float fY)
{
	xui_rect_t tGuide = pApp->tCanvasDragStartRect;
	int bVertical = tGuide.fW == 2;
	int iSign = (pApp->iCanvasDragHandle == 2 || pApp->iCanvasDragHandle == 3) ? -1 : 1;
	float fDelta = (bVertical ? fX - pApp->fCanvasDragStartX : fY - pApp->fCanvasDragStartY) * iSign;
	pApp->fCanvasEditValue = __uiDesignMaxF(0, pApp->fCanvasDividerStart + fDelta);
	float fMove = (pApp->fCanvasEditValue - pApp->fCanvasDividerStart) * iSign;
	if ( bVertical ) tGuide.fX += fMove;
	else tGuide.fY += fMove;
	pApp->tCanvasEditGuide = tGuide;
}

static int __uiDesignOverlayEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	ui_design_app_t* pApp;
	ui_design_node_t* pNode;
	xui_rect_t tAbs;
	xui_rect_t tRect;
	float fX;
	float fY;
	float fDX;
	float fDY;
	int iHit;
	int iHandle;

	pApp = (ui_design_app_t*)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) || (pApp == NULL) ) return XUI_OK;
	if ( pEvent->iPhase != XUI_EVENT_PHASE_TARGET ) return XUI_OK;
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_DOUBLE_CLICK: {
		if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT || pApp->iActiveTool != UI_DESIGN_NODE_NONE ||
		     (pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_SHIFT | XUI_MOD_ALT)) != 0 ||
		     uiDesignCanvasWorldToDesign(pApp, pEvent->fX, pEvent->fY, &fX, &fY) != XUI_OK ) return XUI_OK;
		pNode = uiDesignModelGetNode(&pApp->pSession->tModel, __uiDesignCanvasHitNode(pApp, fX, fY));
		if ( pNode == NULL || pNode->pWidget == NULL ) return XUI_OK;
		int iMember = -1;
		if ( pNode->iType == UI_DESIGN_NODE_TABLEGRID ) {
			iMember = __uiDesignCanvasTableHeader(uiDesignRegistryTableView(pNode), pEvent->fX, pEvent->fY, 0, &tRect);
		} else if ( pNode->iType == UI_DESIGN_NODE_LISTVIEW ) {
			iMember = __uiDesignCanvasListRow(pNode, pEvent->fX, pEvent->fY, &tRect);
		} else if ( pNode->iType == UI_DESIGN_NODE_DOCK_PANEL ) {
			tAbs = xuiWidgetGetWorldRect(pNode->pWidget);
			xui_dock_hit_t tHit = {.iSize = sizeof(tHit)};
			(void)xuiDockPanelHitTest(pNode->pWidget, pEvent->fX - tAbs.fX, pEvent->fY - tAbs.fY, &tHit);
			if ( tHit.iType == XUI_DOCK_PANEL_HIT_PANE_CAPTION || tHit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB ) iMember = tHit.iWindow;
		}
		if ( iMember < 0 ) return XUI_OK;
		pApp->iCanvasMemberEditorNodeId = pNode->iId;
		pApp->iCanvasMemberEditorIndex = iMember;
		return XUI_EVENT_DISPATCH_STOP;
	}
	case XUI_EVENT_POINTER_DOWN:
		pApp->iCanvasMemberEditorNodeId = 0;
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_SPLIT_DIVIDER || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_SLOT_CHILD ||
		     pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_NATIVE_DOCK || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_COLUMN_WIDTH ||
		     pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_ROW_ORDER ) return XUI_EVENT_DISPATCH_STOP;
		if ( pEvent->iButton == XUI_POINTER_BUTTON_MIDDLE ) {
			(void)xuiSetFocusWidget(pApp->pContext, pWidget);
			pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_PAN;
			pApp->fCanvasPanPointerStartX = (float)pEvent->fX;
			pApp->fCanvasPanPointerStartY = (float)pEvent->fY;
			pApp->fCanvasPanStartX = pApp->pSession->fCanvasPanX;
			pApp->fCanvasPanStartY = pApp->pSession->fCanvasPanY;
			(void)xuiSetPointerCapture(pApp->pContext, pWidget);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iButton == XUI_POINTER_BUTTON_RIGHT ) {
			(void)xuiSetFocusWidget(pApp->pContext, pWidget);
			if ( uiDesignCanvasWorldToDesign(pApp, pEvent->fX, pEvent->fY, &fX, &fY) != XUI_OK ) return XUI_OK;
			iHit = __uiDesignCanvasHitNode(pApp, fX, fY);
			if ( iHit <= 0 || !uiDesignModelIsSelected(&pApp->pSession->tModel, iHit) ) (void)uiDesignAppSelectNode(pApp, iHit);
			(void)__uiDesignCanvasOpenContextMenu(pApp, pWidget, pEvent->fX, pEvent->fY, fX, fY, iHit);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) return XUI_OK;
		(void)xuiSetFocusWidget(pApp->pContext, pWidget);
		if ( uiDesignCanvasWorldToDesign(pApp, pEvent->fX, pEvent->fY, &fX, &fY) != XUI_OK ) return XUI_OK;
		if ( pApp->iActiveTool != UI_DESIGN_NODE_NONE ) {
			pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_CREATE;
			pApp->iCanvasDragHandle = -1;
			pApp->iCanvasDragNodeId = 0;
			pApp->fCanvasDragStartX = fX;
			pApp->fCanvasDragStartY = fY;
			pApp->tCanvasDragStartRect = (xui_rect_t){fX, fY, 0.0f, 0.0f};
			(void)xuiSetPointerCapture(pApp->pContext, pWidget);
			uiDesignAppInvalidate(pApp);
			return XUI_EVENT_DISPATCH_STOP;
		}
		pNode = uiDesignModelGetSelected(&pApp->pSession->tModel);
		if ( (pEvent->iModifiers & XUI_MOD_ALT) != 0 && __uiDesignCanvasBeginLayoutMetric(pApp, pNode, pEvent->fX, pEvent->fY) ) return XUI_EVENT_DISPATCH_STOP;
		if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_SPLIT_LAYOUT && pNode->pWidget != NULL ) {
			xui_rect_t tWorld = xuiWidgetGetWorldRect(pNode->pWidget);
			for ( int i = 0; i + 1 < xuiSplitLayoutGetPaneCount(pNode->pWidget); ++i ) {
				tRect = xuiSplitLayoutGetDividerHitRect(pNode->pWidget, i);
				if ( tRect.fW <= 0 || tRect.fH <= 0 || !__uiDesignRectContains(tRect, pEvent->fX - tWorld.fX, pEvent->fY - tWorld.fY) ) continue;
				if ( uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Resize Split Pane") != XUI_OK ) return XUI_EVENT_DISPATCH_STOP;
				if ( xuiSetPointerCapture(pApp->pContext, pWidget) != XUI_OK ) {
					uiDesignAppCancelHistoryTransaction(pApp);
					return XUI_EVENT_DISPATCH_STOP;
				}
				tRect = xuiSplitLayoutGetDividerLayoutRect(pNode->pWidget, i);
				pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_SPLIT_DIVIDER;
				pApp->iCanvasDragHandle = i;
				pApp->iCanvasDragNodeId = pNode->iId;
				pApp->fCanvasDragStartX = pEvent->fX;
				pApp->fCanvasDragStartY = pEvent->fY;
				pApp->fCanvasDividerStart = xuiSplitLayoutGetOrientation(pNode->pWidget) == XUI_ORIENTATION_VERTICAL ? tRect.fX : tRect.fY;
				pApp->fCanvasDividerPosition = pApp->fCanvasDividerStart;
				uiDesignAppInvalidate(pApp);
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		if ( pNode != NULL && __uiDesignCanvasNodeRect(pApp, pNode, &tAbs) == XUI_OK ) {
			iHandle = __uiDesignHitHandle(tAbs, fX, fY, 7.0f / (pApp->pSession->fZoom > 0.0f ? pApp->pSession->fZoom : 1.0f));
			if ( iHandle == UI_DESIGN_HANDLE_SE && __uiDesignCanvasBeginLayoutChild(pApp, pNode, 1, pEvent->fX, pEvent->fY) ) return XUI_EVENT_DISPATCH_STOP;
			if ( iHandle >= 0 && __uiDesignCanvasCanFreeTransform(pApp, pNode) ) {
				pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_RESIZE;
				pApp->iCanvasDragHandle = iHandle;
				pApp->iCanvasDragNodeId = pNode->iId;
				pApp->fCanvasDragStartX = fX;
				pApp->fCanvasDragStartY = fY;
				pApp->tCanvasDragStartRect = pNode->tRect;
				(void)uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Resize");
				(void)xuiSetPointerCapture(pApp->pContext, pWidget);
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		if ( pNode != NULL && pNode->iType == UI_DESIGN_NODE_SPLIT_LAYOUT && pNode->pWidget != NULL &&
		     (pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_SHIFT)) == 0 ) {
			ui_design_split_pane_t arrPanes[XUI_SPLIT_LAYOUT_MAX_PANES];
			int iCount = uiDesignSplitReadPanes(pNode, arrPanes);
			for ( int i = 0; i < iCount; ++i ) {
				if ( uiDesignCanvasGetSplitPaneRect(pApp, pNode, i, &tRect) != XUI_OK ) continue;
				tRect = __uiDesignCanvasSplitLabelRect(__uiDesignCanvasScaleRect(pApp, tRect));
				if ( tRect.fW > 0 && __uiDesignRectContains(tRect, fX * pApp->pSession->fZoom, fY * pApp->pSession->fZoom) ) {
					(void)uiDesignAppSelectPart(pApp, pNode->iId, arrPanes[i].iId);
					return XUI_EVENT_DISPATCH_STOP;
				}
			}
		}
		if ( __uiDesignCanvasBeginControlEdit(pApp, pNode, pEvent) ) return XUI_EVENT_DISPATCH_STOP;
		iHit = __uiDesignCanvasHitNode(pApp, fX, fY);
		if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0u && iHit > 0 ) {
			(void)uiDesignAppToggleNodeSelection(pApp, iHit);
		} else if ( (pEvent->iModifiers & XUI_MOD_SHIFT) != 0u && iHit > 0 ) {
			(void)uiDesignAppAddNodeSelection(pApp, iHit);
		} else if ( iHit > 0 && !uiDesignModelIsSelected(&pApp->pSession->tModel, iHit) ) {
			(void)uiDesignAppSelectNode(pApp, iHit);
		}
		if ( iHit <= 0 ) {
			pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_MARQUEE;
			pApp->iCanvasDragHandle = -1;
			pApp->iCanvasDragNodeId = 0;
			pApp->fCanvasDragStartX = fX;
			pApp->fCanvasDragStartY = fY;
			pApp->tCanvasDragStartRect = (xui_rect_t){fX, fY, 0.0f, 0.0f};
			(void)xuiSetPointerCapture(pApp->pContext, pWidget);
			uiDesignAppInvalidate(pApp);
		} else {
			pNode = uiDesignModelGetNode(&pApp->pSession->tModel, iHit);
			const ui_design_node_t* pParent = pNode != NULL ? uiDesignModelGetNodeConst(&pApp->pSession->tModel, pNode->iParentId) : NULL;
			if ( pParent != NULL && __uiDesignCanvasSlotCount(pParent) > 0 && !__uiDesignCanvasCanFreeTransform(pApp, pNode) &&
			     uiDesignModelGetSelectionCount(&pApp->pSession->tModel) == 1 && uiDesignModelIsSelected(&pApp->pSession->tModel, iHit) ) {
				if ( uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Move Between Container Slots") == XUI_OK ) {
					if ( xuiSetPointerCapture(pApp->pContext, pWidget) == XUI_OK ) {
						pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_SLOT_CHILD;
						pApp->iCanvasDragNodeId = iHit;
						pApp->fCanvasDragStartX = fX;
						pApp->fCanvasDragStartY = fY;
						(void)__uiDesignCanvasNodeRect(pApp, pNode, &pApp->tCanvasDragStartRect);
					} else uiDesignAppCancelHistoryTransaction(pApp);
				}
			} else if ( pNode != NULL && uiDesignModelGetSelectionCount(&pApp->pSession->tModel) == 1 &&
			           !__uiDesignCanvasCanFreeTransform(pApp, pNode) && __uiDesignCanvasBeginLayoutChild(pApp, pNode, 0, pEvent->fX, pEvent->fY) ) {
				return XUI_EVENT_DISPATCH_STOP;
			} else if ( pNode != NULL && __uiDesignCanvasCanFreeTransform(pApp, pNode) && uiDesignModelIsSelected(&pApp->pSession->tModel, iHit) ) {
				pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_MOVE;
				pApp->iCanvasDragHandle = -1;
				pApp->iCanvasDragNodeId = iHit;
				pApp->fCanvasDragStartX = fX;
				pApp->fCanvasDragStartY = fY;
				pApp->tCanvasDragStartRect = pNode->tRect;
				__uiDesignCanvasCaptureMoveNodes(pApp, iHit);
				(void)uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Move");
				(void)xuiSetPointerCapture(pApp->pContext, pWidget);
			}
		}
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_MOVE:
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_NONE ) {
			pNode = uiDesignModelGetSelected(&pApp->pSession->tModel);
			xui_rect_t tRow = {0};
			if ( pNode != NULL && pNode->pWidget != NULL && pApp->iActiveTool == UI_DESIGN_NODE_NONE &&
			     (pNode->iType == UI_DESIGN_NODE_LISTVIEW || pNode->iType == UI_DESIGN_NODE_TREEVIEW) ) {
				(void)__uiDesignCanvasListRow(pNode, pEvent->fX, pEvent->fY, &tRow);
			}
			if ( memcmp(&tRow, &pApp->tCanvasHoverRow, sizeof(tRow)) != 0 ) {
				pApp->tCanvasHoverRow = tRow;
				(void)xuiWidgetInvalidate(pApp->pOverlay, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			}
			return XUI_OK;
		}
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_NATIVE_DOCK ) {
			pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iCanvasDragNodeId);
			if ( pNode != NULL ) (void)__uiDesignCanvasDispatchDock(pApp, pNode->pWidget, pEvent);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_LAYOUT_CHILD || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_LAYOUT_METRIC ) {
			if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_LAYOUT_CHILD ) {
				pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iCanvasDragNodeId);
				__uiDesignCanvasUpdateLayoutChild(pApp, pNode, pEvent->fX, pEvent->fY);
			} else __uiDesignCanvasUpdateLayoutMetric(pApp, pEvent->fX, pEvent->fY);
			uiDesignAppInvalidate(pApp);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_COLUMN_WIDTH || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_ROW_ORDER ) {
			pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iCanvasDragNodeId);
			if ( pNode != NULL ) __uiDesignCanvasUpdateControlEdit(pApp, pNode, pEvent);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_PAN ) {
			pApp->pSession->fCanvasPanX = pApp->fCanvasPanStartX + (float)pEvent->fX - pApp->fCanvasPanPointerStartX;
			pApp->pSession->fCanvasPanY = pApp->fCanvasPanStartY + (float)pEvent->fY - pApp->fCanvasPanPointerStartY;
			uiDesignAppInvalidate(pApp);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_SPLIT_DIVIDER ) {
			pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iCanvasDragNodeId);
			float fMin;
			float fMax;
			if ( pNode != NULL && xuiSplitLayoutGetDividerLimits(pNode->pWidget, pApp->iCanvasDragHandle, &fMin, &fMax) == XUI_OK ) {
				float fDelta = xuiSplitLayoutGetOrientation(pNode->pWidget) == XUI_ORIENTATION_VERTICAL ?
					pEvent->fX - pApp->fCanvasDragStartX : pEvent->fY - pApp->fCanvasDragStartY;
				pApp->fCanvasDividerPosition = __uiDesignMaxF(fMin, __uiDesignMinF(fMax, pApp->fCanvasDividerStart + fDelta));
				uiDesignAppInvalidate(pApp);
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_CREATE || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_MARQUEE ) {
			if ( __uiDesignCanvasWorldToDesignClamped(pApp, pEvent->fX, pEvent->fY, &fX, &fY) != XUI_OK ) return XUI_EVENT_DISPATCH_STOP;
			pApp->tCanvasDragStartRect = __uiDesignNormalizeRect(pApp->fCanvasDragStartX, pApp->fCanvasDragStartY, fX, fY);
			if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_CREATE ) {
				tRect = pApp->tCanvasDragStartRect;
				pApp->iCanvasDropNodeId = uiDesignCanvasFindDropTarget(pApp, tRect.fX + tRect.fW * 0.5f,
					tRect.fY + tRect.fH * 0.5f, 0, &pApp->iCanvasDropPane, &tAbs);
			}
			uiDesignAppInvalidate(pApp);
			return XUI_EVENT_DISPATCH_STOP;
		}
		pApp->iCanvasDropNodeId = 0;
		if ( uiDesignCanvasWorldToDesign(pApp, pEvent->fX, pEvent->fY, &fX, &fY) != XUI_OK ) {
			uiDesignAppInvalidate(pApp);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_SLOT_CHILD ||
		     (pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_MOVE && pApp->iCanvasDragNodeCount == 1) ) {
			uiDesignCanvasRevealDropSlot(pApp, pEvent->fX, pEvent->fY, pApp->iCanvasDragNodeId);
			pApp->iCanvasDropNodeId = uiDesignCanvasFindDropTarget(pApp, fX, fY, pApp->iCanvasDragNodeId, &pApp->iCanvasDropPane, &tAbs);
			if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_SLOT_CHILD || pApp->iCanvasDropPane >= 0 ) {
				uiDesignAppInvalidate(pApp);
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		fDX = fX - pApp->fCanvasDragStartX;
		fDY = fY - pApp->fCanvasDragStartY;
		tRect = pApp->tCanvasDragStartRect;
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_MOVE ) {
			int iDrag;
			for ( iDrag = 0; iDrag < pApp->iCanvasDragNodeCount; ++iDrag ) {
				tRect = pApp->arrCanvasDragStartRects[iDrag];
				tRect.fX += fDX;
				tRect.fY += fDY;
				if ( tRect.fX < 0.0f ) tRect.fX = 0.0f;
				if ( tRect.fY < 0.0f ) tRect.fY = 0.0f;
				tRect = __uiDesignSnapRect(pApp, tRect, 0);
				(void)uiDesignAppSetNodeRect(pApp, pApp->arrCanvasDragNodeIds[iDrag], tRect);
			}
			return XUI_EVENT_DISPATCH_STOP;
		} else if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_RESIZE ) {
			tRect = __uiDesignResizeRect(tRect, pApp->iCanvasDragHandle, fDX, fDY);
			tRect = __uiDesignSnapRect(pApp, tRect, 1);
		}
		(void)uiDesignAppSetNodeRect(pApp, pApp->iCanvasDragNodeId, tRect);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_UP:
		if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT && pApp->iCanvasMemberEditorNodeId > 0 ) {
			int iNodeId = pApp->iCanvasMemberEditorNodeId;
			int iIndex = pApp->iCanvasMemberEditorIndex;
			pApp->iCanvasMemberEditorNodeId = 0;
			if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_NATIVE_DOCK ) {
				pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iCanvasDragNodeId);
				if ( pNode ) (void)__uiDesignCanvasDispatchDock(pApp, pNode->pWidget, pEvent);
				uiDesignCanvasFinishNativeEdit(pApp);
			} else if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_ROW_ORDER || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_COLUMN_WIDTH ) {
				pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
				pApp->iCanvasDragNodeId = 0;
				(void)xuiReleasePointerCapture(pApp->pContext, pWidget);
				uiDesignAppCancelHistoryTransaction(pApp);
			}
			if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_NONE )
				(void)uiDesignInspectorOpenMemberEditor(pApp, iNodeId, iIndex);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iButton == XUI_POINTER_BUTTON_MIDDLE && pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_PAN ) {
			pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
			(void)xuiReleasePointerCapture(pApp->pContext, pWidget);
			uiDesignAppSetStatus(pApp, "Canvas panned");
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT && pApp->iCanvasDragMode != UI_DESIGN_CANVAS_MODE_NONE ) {
			int iMode = pApp->iCanvasDragMode;
			pApp->iCanvasDropNodeId = 0;
			if ( iMode == UI_DESIGN_CANVAS_MODE_LAYOUT_CHILD || iMode == UI_DESIGN_CANVAS_MODE_LAYOUT_METRIC ) {
				int iRet = XUI_OK;
				pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iCanvasDragNodeId);
				if ( iMode == UI_DESIGN_CANVAS_MODE_LAYOUT_CHILD ) {
					__uiDesignCanvasUpdateLayoutChild(pApp, pNode, pEvent->fX, pEvent->fY);
					iRet = __uiDesignCanvasCommitLayoutChild(pApp, pNode);
				} else if ( pNode != NULL ) {
					__uiDesignCanvasUpdateLayoutMetric(pApp, pEvent->fX, pEvent->fY);
					if ( pApp->fCanvasEditValue != pApp->fCanvasDividerStart ) {
						char sValue[32];
						snprintf(sValue, sizeof(sValue), "%.9g", (double)pApp->fCanvasEditValue);
						iRet = uiDesignAppSetNodeProperty(pApp, pNode->iId, g_arrLayoutMetricProperty[pApp->iCanvasDragHandle], sValue);
					}
				}
				pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
				uiDesignCanvasClearLayoutTracks(pApp);
				(void)xuiReleasePointerCapture(pApp->pContext, pWidget);
				if ( iRet == XUI_OK ) (void)uiDesignAppCommitHistoryTransaction(pApp);
				else (void)uiDesignAppRollbackHistoryTransaction(pApp);
				uiDesignAppInvalidate(pApp);
				return XUI_EVENT_DISPATCH_STOP;
			}
			if ( iMode == UI_DESIGN_CANVAS_MODE_NATIVE_DOCK ) {
				pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iCanvasDragNodeId);
				if ( pNode != NULL ) (void)__uiDesignCanvasDispatchDock(pApp, pNode->pWidget, pEvent);
				uiDesignCanvasFinishNativeEdit(pApp);
				return XUI_EVENT_DISPATCH_STOP;
			}
			if ( iMode == UI_DESIGN_CANVAS_MODE_COLUMN_WIDTH || iMode == UI_DESIGN_CANVAS_MODE_ROW_ORDER ) {
				int iRet = XUI_OK;
				pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iCanvasDragNodeId);
				if ( pNode != NULL ) {
					__uiDesignCanvasUpdateControlEdit(pApp, pNode, pEvent);
					iRet = __uiDesignCanvasCommitControlEdit(pApp, pNode);
				}
				pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
				pApp->iCanvasDragNodeId = 0;
				(void)xuiReleasePointerCapture(pApp->pContext, pWidget);
				if ( iRet == XUI_OK ) (void)uiDesignAppCommitHistoryTransaction(pApp);
				else {
					(void)uiDesignAppRollbackHistoryTransaction(pApp);
					uiDesignAppSetStatus(pApp, "Control edit could not be saved");
				}
				uiDesignAppInvalidate(pApp);
				return XUI_EVENT_DISPATCH_STOP;
			}
			if ( iMode == UI_DESIGN_CANVAS_MODE_SPLIT_DIVIDER ) {
				pNode = uiDesignModelGetNode(&pApp->pSession->tModel, pApp->iCanvasDragNodeId);
				int iRet = XUI_OK;
				if ( pNode != NULL ) {
					float fDelta = xuiSplitLayoutGetOrientation(pNode->pWidget) == XUI_ORIENTATION_VERTICAL ?
						pEvent->fX - pApp->fCanvasDragStartX : pEvent->fY - pApp->fCanvasDragStartY;
					if ( fDelta != 0 ) iRet = uiDesignAppCommitSplitDivider(pApp, pNode->iId, pApp->iCanvasDragHandle, pApp->fCanvasDividerStart + fDelta);
				}
				pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
				(void)xuiReleasePointerCapture(pApp->pContext, pWidget);
				if ( iRet == XUI_OK ) (void)uiDesignAppCommitHistoryTransaction(pApp);
				else (void)uiDesignAppRollbackHistoryTransaction(pApp);
				uiDesignAppInvalidate(pApp);
				return XUI_EVENT_DISPATCH_STOP;
			}
			if ( iMode == UI_DESIGN_CANVAS_MODE_SLOT_CHILD || (iMode == UI_DESIGN_CANVAS_MODE_MOVE && pApp->iCanvasDragNodeCount == 1) ) {
				if ( uiDesignCanvasWorldToDesign(pApp, pEvent->fX, pEvent->fY, &fX, &fY) == XUI_OK &&
				     (__uiDesignAbsF(fX - pApp->fCanvasDragStartX) > UI_DESIGN_PLACE_CLICK_THRESHOLD ||
				      __uiDesignAbsF(fY - pApp->fCanvasDragStartY) > UI_DESIGN_PLACE_CLICK_THRESHOLD) ) {
					int iPane;
					int iTarget = uiDesignCanvasFindDropTarget(pApp, fX, fY, pApp->iCanvasDragNodeId, &iPane, &tAbs);
					if ( iMode == UI_DESIGN_CANVAS_MODE_SLOT_CHILD ) {
						fX += pApp->tCanvasDragStartRect.fX - pApp->fCanvasDragStartX;
						fY += pApp->tCanvasDragStartRect.fY - pApp->fCanvasDragStartY;
					}
					if ( iTarget > 0 && iPane >= 0 &&
					     uiDesignAppMoveNodeToSlot(pApp, pApp->iCanvasDragNodeId, iTarget, iPane, fX, fY) != XUI_OK ) {
						(void)uiDesignAppRollbackHistoryTransaction(pApp);
					}
				}
				uiDesignAppInvalidate(pApp);
			}
			if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_MARQUEE ) {
				if ( __uiDesignCanvasWorldToDesignClamped(pApp, pEvent->fX, pEvent->fY, &fX, &fY) != XUI_OK ) {
					fX = pApp->fCanvasDragStartX;
					fY = pApp->fCanvasDragStartY;
				}
				tRect = __uiDesignNormalizeRect(pApp->fCanvasDragStartX, pApp->fCanvasDragStartY, fX, fY);
				pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
				pApp->iCanvasDragHandle = -1;
				pApp->iCanvasDragNodeId = 0;
				pApp->iCanvasDragNodeCount = 0;
				pApp->tCanvasDragStartRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
				(void)xuiReleasePointerCapture(pApp->pContext, pWidget);
				if ( tRect.fW > UI_DESIGN_PLACE_CLICK_THRESHOLD || tRect.fH > UI_DESIGN_PLACE_CLICK_THRESHOLD ) {
					(void)uiDesignCanvasSelectRect(pApp, tRect);
				} else {
					(void)uiDesignAppSelectNode(pApp, 0);
				}
				uiDesignAppInvalidate(pApp);
				return XUI_EVENT_DISPATCH_STOP;
			}
			if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_CREATE ) {
				if ( __uiDesignCanvasWorldToDesignClamped(pApp, pEvent->fX, pEvent->fY, &fX, &fY) != XUI_OK ) {
					fX = pApp->fCanvasDragStartX;
					fY = pApp->fCanvasDragStartY;
				}
				tRect = __uiDesignNormalizeRect(pApp->fCanvasDragStartX, pApp->fCanvasDragStartY, fX, fY);
				pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
				pApp->iCanvasDragHandle = -1;
				pApp->iCanvasDragNodeId = 0;
				pApp->iCanvasDragNodeCount = 0;
				pApp->tCanvasDragStartRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
				(void)xuiReleasePointerCapture(pApp->pContext, pWidget);
				(void)uiDesignAppBeginHistoryTransaction(pApp, UI_DESIGN_COMMAND_NONE, "Create");
				if ( pApp->iActiveTool != UI_DESIGN_NODE_NONE &&
				     (tRect.fW > UI_DESIGN_PLACE_CLICK_THRESHOLD || tRect.fH > UI_DESIGN_PLACE_CLICK_THRESHOLD) ) {
					tRect = __uiDesignSnapRect(pApp, tRect, 1);
					if ( uiDesignCanvasPlaceToolRect(pApp, pApp->iActiveTool, tRect, NULL) == XUI_OK ) {
						(void)uiDesignAppCommitHistoryTransaction(pApp);
					} else {
						uiDesignAppCancelHistoryTransaction(pApp);
					}
				} else if ( pApp->iActiveTool != UI_DESIGN_NODE_NONE ) {
					if ( uiDesignAppAddNodeAt(pApp, pApp->iActiveTool, pApp->fCanvasDragStartX, pApp->fCanvasDragStartY, NULL) == XUI_OK ) {
						(void)uiDesignAppCommitHistoryTransaction(pApp);
					} else {
						uiDesignAppCancelHistoryTransaction(pApp);
					}
				} else {
					uiDesignAppCancelHistoryTransaction(pApp);
				}
				uiDesignAppInvalidate(pApp);
				return XUI_EVENT_DISPATCH_STOP;
			}
			pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
			pApp->iCanvasDragHandle = -1;
			pApp->iCanvasDragNodeId = 0;
			pApp->iCanvasDragNodeCount = 0;
			pApp->tCanvasDragStartRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
			(void)xuiReleasePointerCapture(pApp->pContext, pWidget);
			(void)uiDesignAppCommitHistoryTransaction(pApp);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_WHEEL:
		if ( pApp->iCanvasDragMode != UI_DESIGN_CANVAS_MODE_NONE ) return XUI_EVENT_DISPATCH_STOP;
		if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0u ) {
			if ( pEvent->fWheelY != 0.0f ) {
				float fFactor = pEvent->fWheelY > 0.0f ? 1.10f : (1.0f / 1.10f);
				(void)uiDesignCanvasSetZoom(pApp, pApp->pSession->fZoom * fFactor, (float)pEvent->fX, (float)pEvent->fY, 1);
				uiDesignAppSetStatus(pApp, "Canvas zoomed");
			}
		} else {
			pApp->pSession->fCanvasPanX += pEvent->fWheelX * 40.0f;
			pApp->pSession->fCanvasPanY += pEvent->fWheelY * 40.0f;
			uiDesignAppInvalidate(pApp);
			uiDesignAppSetStatus(pApp, "Canvas panned");
		}
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_NATIVE_DOCK ) break;
		if ( xuiGetPointerCapture(pApp->pContext) == pWidget || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_NONE ) break;
		uiDesignCanvasClearLayoutTracks(pApp);
		if ( pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_SLOT_CHILD || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_SPLIT_DIVIDER ||
		     pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_COLUMN_WIDTH || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_ROW_ORDER ||
		     pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_LAYOUT_CHILD || pApp->iCanvasDragMode == UI_DESIGN_CANVAS_MODE_LAYOUT_METRIC ) {
			uiDesignAppCancelHistoryTransaction(pApp);
		} else if ( pApp->iCanvasDragMode != UI_DESIGN_CANVAS_MODE_PAN ) (void)uiDesignAppCommitHistoryTransaction(pApp);
		pApp->iCanvasDragMode = UI_DESIGN_CANVAS_MODE_NONE;
		pApp->iCanvasDragHandle = -1;
		pApp->iCanvasDragNodeId = 0;
		pApp->iCanvasDragNodeCount = 0;
		pApp->iCanvasDropNodeId = 0;
		uiDesignAppInvalidate(pApp);
		pApp->tCanvasDragStartRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_POINTER_LEAVE:
		pApp->tCanvasHoverRow = (xui_rect_t){0};
		(void)xuiWidgetInvalidate(pApp->pOverlay, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __uiDesignCanvasCreateChild(ui_design_app_t* pApp, xui_widget* ppWidget, xui_widget_cache_render_proc onRender)
{
	xui_cache_policy_t tPolicy;
	int iRet;

	iRet = xuiWidgetCreate(pApp->pContext, ppWidget);
	if ( iRet != XUI_OK ) return iRet;
	memset(&tPolicy, 0, sizeof(tPolicy));
	tPolicy.iSize = sizeof(tPolicy);
	tPolicy.iPolicy = XUI_CACHE_POLICY_SELF;
	tPolicy.iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	tPolicy.iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	(void)xuiWidgetSetLayoutType(*ppWidget, XUI_LAYOUT_MANUAL);
	(void)xuiWidgetSetCachePolicy(*ppWidget, &tPolicy);
	(void)xuiWidgetSetCacheRenderCallback(*ppWidget, onRender, pApp);
	return XUI_OK;
}

int uiDesignCanvasCreate(ui_design_app_t* pApp)
{
	xui_cache_policy_t tPolicy;
	xui_menu_desc_t tMenuDesc;
	int iRet;

	if ( pApp == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiWidgetCreate(pApp->pContext, &pApp->pCanvas);
	if ( iRet != XUI_OK ) return iRet;
	memset(&tPolicy, 0, sizeof(tPolicy));
	tPolicy.iSize = sizeof(tPolicy);
	tPolicy.iPolicy = XUI_CACHE_POLICY_SELF;
	tPolicy.iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	tPolicy.iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	(void)xuiWidgetSetLayoutType(pApp->pCanvas, XUI_LAYOUT_OVERLAY);
	(void)xuiWidgetSetContentMeasureCallback(pApp->pCanvas, __uiDesignCanvasMeasure, pApp);
	(void)xuiWidgetSetLayoutChildrenCallback(pApp->pCanvas, __uiDesignCanvasLayoutChildren, pApp);
	(void)xuiWidgetSetCachePolicy(pApp->pCanvas, &tPolicy);
	(void)xuiWidgetSetCacheRenderCallback(pApp->pCanvas, __uiDesignCanvasRender, pApp);
	iRet = __uiDesignCanvasCreateChild(pApp, &pApp->pArtboard, __uiDesignArtboardRender);
	if ( iRet == XUI_OK ) iRet = __uiDesignCanvasCreateChild(pApp, &pApp->pOverlay, __uiDesignOverlayRender);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiWidgetSetHitTestVisible(pApp->pArtboard, 0);
	(void)xuiWidgetSetFocusable(pApp->pOverlay, 1);
	(void)xuiWidgetSetTabStop(pApp->pOverlay, 1);
	(void)xuiWidgetSetEventCallback(pApp->pOverlay, __uiDesignOverlayEvent, pApp);
	(void)xuiWidgetSetCursorQueryCallback(pApp->pOverlay, __uiDesignCanvasQueryCursor, pApp);
	(void)xuiWidgetSetEventInterest(pApp->pOverlay, XUI_EVENT_MASK_POINTER | XUI_EVENT_MASK_CAPTURE | XUI_EVENT_MASK_FOCUS, 1);
	iRet = xuiWidgetAddChild(pApp->pCanvas, pApp->pArtboard);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pApp->pCanvas, pApp->pOverlay);
	if ( iRet != XUI_OK ) return iRet;
	memset(&tMenuDesc, 0, sizeof(tMenuDesc));
	tMenuDesc.iSize = sizeof(tMenuDesc);
	tMenuDesc.pOwner = pApp->pOverlay;
	tMenuDesc.pFont = pApp->pFont;
	iRet = xuiMenuCreate(pApp->pContext, &pApp->pCanvasContextMenu, &tMenuDesc);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiMenuSetSelect(pApp->pCanvasContextMenu, __uiDesignCanvasContextMenuSelect, pApp);
	return iRet;
}
