#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

enum { WIDTH = 320, HEIGHT = 250, ROWS = 19, LAST_ENABLED = 17 };

typedef struct fixture_t {
	HWND pWindow;
	xui_context pContext;
	xui_widget pRoot;
	int iSelects, iIndex, iValue, iTextChanges;
} fixture_t;

static int iChecks, iFailures, bRan;
static const char* sCase = "setup";
static xui_context pMetricContext;
static xui_font_get_metrics_proc onFontMetrics;
static xui_text_measure_proc onTextMeasure;
static xui_draw_rect_fill_proc onRectFill;
static int iOwnerPaints;
static uint32_t iOwnerLastColor;

#define OWNER_BG XUI_COLOR_RGBA(31, 53, 71, 255)
#define OWNER_HOVER XUI_COLOR_RGBA(43, 71, 89, 255)
#define OWNER_OPEN XUI_COLOR_RGBA(59, 83, 107, 255)

static int check(int bPassed, int iLine, const char* sExpr)
{
	++iChecks;
	if ( !bPassed ) {
		++iFailures;
		fprintf(stderr, "ComboBox Win32 page keys (%s) line %d: %s\n", sCase, iLine, sExpr);
	}
	return bPassed;
}

#define CHECK(expr) check((expr) != 0, __LINE__, #expr)

static void selected(xui_widget pCombo, int iIndex, int iValue, void* pUser)
{
	fixture_t* p = pUser;
	(void)pCombo;
	++p->iSelects;
	p->iIndex = iIndex;
	p->iValue = iValue;
}

static void text_changed(xui_widget pCombo, const char* sText, void* pUser)
{
	fixture_t* p = pUser;
	(void)pCombo;
	(void)sText;
	++p->iTextChanges;
}

static void pump(fixture_t* p)
{
	CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
}

static void key(fixture_t* p, UINT iKey, unsigned iScan, unsigned iFlags)
{
	SendMessageW(p->pWindow, (iFlags & 0x80000000u) ? WM_KEYUP : WM_KEYDOWN, iKey,
		(LPARAM)((iScan << 16) | iFlags | 1u));
	pump(p);
}

static void tap(fixture_t* p, UINT iKey, unsigned iScan)
{
	key(p, iKey, iScan, 0u);
	key(p, iKey, iScan, 0xc0000000u);
}

static void hover(fixture_t* p, xui_widget pMenu, xui_widget pPopup, int iExpected)
{
	xui_scroll_model_t tModel;
	xui_rect_t tRow;
	CHECK(xuiGetFocusWidget(p->pContext) == pMenu);
	CHECK(xuiMenuGetHoverIndex(pMenu) == iExpected);
	if ( !CHECK(xuiLayout(p->pContext) == XUI_OK) ||
	     !CHECK(xuiPopupGetScrollSnapshot(pPopup, &tModel) == XUI_OK) ) return;
	tRow = xuiMenuGetItemRect(pMenu, iExpected);
	if ( !CHECK(tRow.fH > 0 && tRow.fY >= tModel.fScrollY &&
		tRow.fY + tRow.fH <= tModel.fScrollY + tModel.tViewportRect.fH) ) {
		fprintf(stderr, "  row %d [%g, %g), visible [%g, %g)\n", iExpected,
			(double)tRow.fY, (double)(tRow.fY + tRow.fH), (double)tModel.fScrollY,
			(double)tModel.fScrollY + tModel.tViewportRect.fH);
	}
}

static void check_paging(fixture_t* p, int bEdit, int bSparse)
{
	const char* sDraft = "unfinished draft";
	xui_combobox_item_t arrItems[ROWS] = {0};
	const xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .arrItemData = arrItems, .iItemCount = ROWS,
		.iMode = bEdit ? XUI_COMBOBOX_MODE_EDIT : XUI_COMBOBOX_MODE_SELECT, .iSelected = bEdit ? -1 : 0,
		.fItemHeight = 24, .fPopupMaxHeight = 94};
	xui_widget pCombo = NULL, pInput, pFocus, pMenu, pPopup;
	int iStart = -1, iEnd = -1, iChanges, iMenuSelects;
	int iTarget = bSparse ? LAST_ENABLED : 4;

	for ( int i = 0; i < ROWS; ++i ) {
		arrItems[i].sText = i == 0 ? "Start" : (i == iTarget ? "Target" : "Choice");
		arrItems[i].iValue = 101 + 7 * i;
		arrItems[i].bSeparator = i == 2;
		arrItems[i].bEnabled = bSparse ? i == 0 || i == LAST_ENABLED : i != 3 && i <= LAST_ENABLED;
	}
	if ( !CHECK(xuiComboBoxCreate(p->pContext, &pCombo, &tDesc) == XUI_OK) ||
	     !CHECK(xuiWidgetSetRect(pCombo, (xui_rect_t){24, 30, 180, 30}) == XUI_OK) ||
	     !CHECK(xuiWidgetAddChild(p->pRoot, pCombo) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetSelect(pCombo, selected, p) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetTextChange(pCombo, text_changed, p) == XUI_OK) ) goto done;
	pInput = xuiComboBoxGetInputWidget(pCombo);
	pFocus = bEdit ? pInput : pCombo;
	pMenu = xuiComboBoxGetMenuWidget(pCombo);
	pPopup = xuiComboBoxGetPopupWidget(pCombo);
	if ( !CHECK(pFocus && pMenu && pPopup) ) goto done;
	if ( bEdit ) {
		CHECK(xuiComboBoxSetText(pCombo, sDraft) == XUI_OK);
		CHECK(xuiInputSetSelection(pInput, 2, 6) == XUI_OK);
	}
	CHECK(xuiSetFocusWidget(p->pContext, pFocus) == XUI_OK);
	CHECK(xuiLayout(p->pContext) == XUI_OK);
	pump(p);
	p->iSelects = p->iTextChanges = 0;
	iChanges = xuiComboBoxGetChangeCount(pCombo);
	iMenuSelects = xuiMenuGetSelectCount(pMenu);

	tap(p, VK_NEXT, 0x151u);
	CHECK(!xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pFocus);
	tap(p, VK_F4, 0x3eu);
	if ( !CHECK(xuiComboBoxIsOpen(pCombo)) ) goto done;
	hover(p, pMenu, pPopup, 0);
	key(p, VK_NEXT, 0x151u, 0u);
	hover(p, pMenu, pPopup, iTarget);
	key(p, VK_NEXT, 0x151u, 0x40000000u);
	hover(p, pMenu, pPopup, bSparse ? LAST_ENABLED : 7);
	key(p, VK_NEXT, 0x151u, 0xc0000000u);
	tap(p, VK_PRIOR, 0x149u);
	hover(p, pMenu, pPopup, bSparse ? 0 : iTarget);
	tap(p, VK_PRIOR, 0x149u);
	hover(p, pMenu, pPopup, 0);
	tap(p, VK_PRIOR, 0x149u);
	hover(p, pMenu, pPopup, 0);
	if ( !bSparse ) {
		tap(p, VK_END, 0x14fu);
		hover(p, pMenu, pPopup, LAST_ENABLED);
		tap(p, VK_NEXT, 0x151u);
		hover(p, pMenu, pPopup, LAST_ENABLED);
	}
	CHECK(xuiComboBoxIsOpen(pCombo) && xuiComboBoxGetSelected(pCombo) == tDesc.iSelected);
	CHECK(p->iSelects == 0 && p->iTextChanges == 0 && xuiMenuGetSelectCount(pMenu) == iMenuSelects);
	CHECK(xuiComboBoxGetChangeCount(pCombo) == iChanges);
	CHECK(strcmp(xuiComboBoxGetText(pCombo), bEdit ? sDraft : "Start") == 0);
	tap(p, VK_ESCAPE, 0x01u);
	CHECK(!xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pFocus);
	CHECK(xuiComboBoxGetSelected(pCombo) == tDesc.iSelected && xuiComboBoxGetChangeCount(pCombo) == iChanges);
	CHECK(p->iSelects == 0 && p->iTextChanges == 0);
	if ( bEdit ) {
		CHECK(strcmp(xuiComboBoxGetText(pCombo), sDraft) == 0);
		CHECK(xuiInputGetSelection(pInput, &iStart, &iEnd) == XUI_OK && iStart == 2 && iEnd == 6);
	}

	tap(p, VK_F4, 0x3eu);
	CHECK(xuiComboBoxIsOpen(pCombo));
	tap(p, VK_NEXT, 0x151u);
	tap(p, VK_RETURN, 0x1cu);
	CHECK(!xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pFocus);
	CHECK(p->iSelects == 1 && p->iIndex == iTarget && p->iValue == arrItems[iTarget].iValue);
	CHECK(xuiComboBoxGetSelected(pCombo) == iTarget && xuiComboBoxGetSelectedValue(pCombo) == arrItems[iTarget].iValue);
	CHECK(strcmp(xuiComboBoxGetText(pCombo), "Target") == 0);
	CHECK(xuiComboBoxGetChangeCount(pCombo) == iChanges + 1 && p->iTextChanges == 0);
done:
	if ( pCombo != NULL ) xuiWidgetDestroy(pCombo);
}

static void check_live_update(fixture_t* p, int bEdit, int bEnableOnly)
{
	enum { FIRST_NEW = 5 };
	const char* sDraft = "unfinished draft";
	xui_combobox_item_t arrOld[ROWS] = {0}, arrNew[ROWS] = {0};
	int arrEnabled[ROWS];
	const xui_combobox_item_t* pExpected = (bEnableOnly ? arrOld : arrNew) + FIRST_NEW;
	const xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .arrItemData = arrOld, .iItemCount = ROWS,
		.iMode = bEdit ? XUI_COMBOBOX_MODE_EDIT : XUI_COMBOBOX_MODE_SELECT, .iSelected = -1,
		.fItemHeight = 24, .fPopupMaxHeight = 94};
	xui_widget pCombo = NULL, pInput, pFocus, pMenu, pPopup;
	int iStart = -1, iEnd = -1, iChanges, iMenuSelects;

	for ( int i = 0; i < ROWS; ++i ) {
		arrOld[i].sText = "Original";
		arrOld[i].iValue = 100 + i;
		arrOld[i].bEnabled = 1;
		arrOld[i].bSeparator = bEnableOnly && i == 2;
		arrNew[i].sText = i == FIRST_NEW ? "First replacement" : "Replacement";
		arrNew[i].iValue = 200 + i;
		arrNew[i].bEnabled = arrEnabled[i] = i >= FIRST_NEW;
		arrNew[i].bSeparator = i == 2;
	}
	if ( !CHECK(xuiComboBoxCreate(p->pContext, &pCombo, &tDesc) == XUI_OK) ||
	     !CHECK(xuiWidgetSetRect(pCombo, (xui_rect_t){24, 30, 180, 30}) == XUI_OK) ||
	     !CHECK(xuiWidgetAddChild(p->pRoot, pCombo) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetSelect(pCombo, selected, p) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetTextChange(pCombo, text_changed, p) == XUI_OK) ) goto done;
	pInput = xuiComboBoxGetInputWidget(pCombo);
	pFocus = bEdit ? pInput : pCombo;
	pMenu = xuiComboBoxGetMenuWidget(pCombo);
	pPopup = xuiComboBoxGetPopupWidget(pCombo);
	if ( !CHECK(pFocus && pMenu && pPopup) ) goto done;
	if ( bEdit ) {
		CHECK(xuiComboBoxSetText(pCombo, sDraft) == XUI_OK);
		CHECK(xuiInputSetSelection(pInput, 2, 6) == XUI_OK);
	}
	CHECK(xuiSetFocusWidget(p->pContext, pFocus) == XUI_OK);
	CHECK(xuiLayout(p->pContext) == XUI_OK);
	pump(p);
	p->iSelects = p->iTextChanges = 0;
	iChanges = xuiComboBoxGetChangeCount(pCombo);
	iMenuSelects = xuiMenuGetSelectCount(pMenu);

	for ( int i = 0; i < 2; ++i ) {
		CHECK((bEnableOnly ? xuiComboBoxSetEnabledItems(pCombo, NULL, ROWS) :
			xuiComboBoxSetItemData(pCombo, arrOld, ROWS)) == XUI_OK);
		tap(p, VK_F4, 0x3eu);
		if ( !CHECK(xuiComboBoxIsOpen(pCombo)) ) goto done;
		tap(p, VK_END, 0x14fu);
		hover(p, pMenu, pPopup, ROWS - 1);
		CHECK((bEnableOnly ? xuiComboBoxSetEnabledItems(pCombo, NULL, ROWS) :
			xuiComboBoxSetItemData(pCombo, arrOld, ROWS)) == XUI_OK);
		hover(p, pMenu, pPopup, ROWS - 1);

		CHECK((bEnableOnly ? xuiComboBoxSetEnabledItems(pCombo, arrEnabled, ROWS) :
			xuiComboBoxSetItemData(pCombo, arrNew, ROWS)) == XUI_OK);
		CHECK(xuiComboBoxIsOpen(pCombo));
		hover(p, pMenu, pPopup, FIRST_NEW);
		tap(p, VK_HOME, 0x147u);
		hover(p, pMenu, pPopup, FIRST_NEW);
		CHECK(xuiComboBoxGetSelected(pCombo) == -1 && xuiComboBoxGetChangeCount(pCombo) == iChanges);
		CHECK(p->iSelects == 0 && p->iTextChanges == 0 && xuiMenuGetSelectCount(pMenu) == iMenuSelects);
		if ( bEdit ) CHECK(strcmp(xuiComboBoxGetText(pCombo), sDraft) == 0);
		tap(p, i == 0 ? VK_ESCAPE : VK_RETURN, i == 0 ? 0x01u : 0x1cu);
		CHECK(!xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pFocus);
		if ( i == 0 ) {
			CHECK(p->iSelects == 0 && p->iTextChanges == 0);
			CHECK(xuiComboBoxGetSelected(pCombo) == -1 && xuiComboBoxGetChangeCount(pCombo) == iChanges);
			if ( bEdit ) {
				CHECK(strcmp(xuiComboBoxGetText(pCombo), sDraft) == 0);
				CHECK(xuiInputGetSelection(pInput, &iStart, &iEnd) == XUI_OK && iStart == 2 && iEnd == 6);
			}
		}
	}
	CHECK(p->iSelects == 1 && p->iTextChanges == 0 && xuiMenuGetSelectCount(pMenu) == iMenuSelects + 1);
	CHECK(p->iIndex == FIRST_NEW && p->iValue == pExpected->iValue);
	CHECK(xuiComboBoxGetSelected(pCombo) == FIRST_NEW && xuiComboBoxGetChangeCount(pCombo) == iChanges + 1);
	CHECK(strcmp(xuiComboBoxGetText(pCombo), pExpected->sText) == 0);
done:
	if ( pCombo != NULL ) xuiWidgetDestroy(pCombo);
}

static void check_live_geometry(fixture_t* p, int bEdit, int iMutation)
{
	const char* sDraft = "unfinished draft";
	xui_combobox_item_t arrItems[ROWS] = {0};
	const xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .arrItemData = arrItems, .iItemCount = ROWS,
		.iMode = bEdit ? XUI_COMBOBOX_MODE_EDIT : XUI_COMBOBOX_MODE_SELECT, .iSelected = -1,
		.fItemHeight = 24, .fPopupMaxHeight = 140};
	xui_widget pCombo = NULL, pInput, pFocus, pMenu, pPopup;
	int iStart, iEnd, iChanges;

	for ( int i = 0; i < ROWS; ++i ) {
		arrItems[i].sText = i == ROWS - 1 ? "Last" : "Option";
		arrItems[i].iValue = 100 + i;
		arrItems[i].bEnabled = 1;
	}
	if ( !CHECK(xuiComboBoxCreate(p->pContext, &pCombo, &tDesc) == XUI_OK) ||
	     !CHECK(xuiWidgetSetRect(pCombo, (xui_rect_t){24, 30, 180, 30}) == XUI_OK) ||
	     !CHECK(xuiWidgetAddChild(p->pRoot, pCombo) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetSelect(pCombo, selected, p) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetTextChange(pCombo, text_changed, p) == XUI_OK) ) goto done;
	pInput = xuiComboBoxGetInputWidget(pCombo);
	pFocus = bEdit ? pInput : pCombo;
	pMenu = xuiComboBoxGetMenuWidget(pCombo);
	pPopup = xuiComboBoxGetPopupWidget(pCombo);
	if ( !CHECK(pFocus && pMenu && pPopup) ) goto done;
	if ( bEdit ) {
		CHECK(xuiComboBoxSetText(pCombo, sDraft) == XUI_OK);
		CHECK(xuiInputSetSelection(pInput, 2, 6) == XUI_OK);
	}
	CHECK(xuiSetFocusWidget(p->pContext, pFocus) == XUI_OK);
	CHECK(xuiLayout(p->pContext) == XUI_OK);
	pump(p);
	p->iSelects = p->iTextChanges = 0;
	iChanges = xuiComboBoxGetChangeCount(pCombo);

	tap(p, VK_F4, 0x3eu);
	if ( !CHECK(xuiComboBoxIsOpen(pCombo)) ) goto done;
	tap(p, VK_END, 0x14fu);
	hover(p, pMenu, pPopup, ROWS - 1);
	if ( iMutation == 0 ) CHECK(xuiComboBoxSetPopupHeight(pCombo, 66) == XUI_OK);
	else if ( iMutation == 1 ) CHECK(xuiComboBoxSetPopupMaxHeight(pCombo, 66) == XUI_OK);
	else CHECK(xuiComboBoxSetMetrics(pCombo, 36, 1) == XUI_OK);
	CHECK(xuiComboBoxGetMenuWidget(pCombo) == pMenu && xuiComboBoxGetPopupWidget(pCombo) == pPopup);
	CHECK(xuiComboBoxIsOpen(pCombo) && xuiComboBoxGetSelected(pCombo) == -1);
	hover(p, pMenu, pPopup, ROWS - 1);
	CHECK(xuiComboBoxGetChangeCount(pCombo) == iChanges && p->iSelects == 0 && p->iTextChanges == 0);

	if ( iMutation == 0 ) {
		float fScrollY = -1;
		/* Explicitly scrolling away is not a request to reveal the highlight. */
		CHECK(xuiPopupSetScroll(pPopup, 0, 0) == XUI_OK);
		CHECK(xuiComboBoxSetPopupHeight(pCombo, 54) == XUI_OK);
		CHECK(xuiLayout(p->pContext) == XUI_OK);
		CHECK(xuiPopupGetScroll(pPopup, NULL, &fScrollY) == XUI_OK && fScrollY == 0);
		CHECK(xuiMenuGetHoverIndex(pMenu) == ROWS - 1);
		tap(p, VK_HOME, 0x147u);
		tap(p, VK_END, 0x14fu);
		hover(p, pMenu, pPopup, ROWS - 1);
	}

	if ( bEdit ) {
		tap(p, VK_ESCAPE, 0x01u);
		CHECK(strcmp(xuiComboBoxGetText(pCombo), sDraft) == 0);
		CHECK(xuiInputGetSelection(pInput, &iStart, &iEnd) == XUI_OK && iStart == 2 && iEnd == 6);
		CHECK(p->iSelects == 0 && xuiComboBoxGetSelected(pCombo) == -1);
	} else {
		tap(p, VK_RETURN, 0x1cu);
		CHECK(xuiComboBoxGetSelected(pCombo) == ROWS - 1 && p->iSelects == 1);
		CHECK(p->iIndex == ROWS - 1 && p->iValue == arrItems[ROWS - 1].iValue);
	}
	CHECK(!xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pFocus);
done:
	if ( pCombo != NULL ) xuiWidgetDestroy(pCombo);
}

static int scaled_metrics(xui_proxy pProxy, xui_font pFont, xui_font_metrics_t* pMetrics)
{
	int iRet = onFontMetrics(pProxy, pFont, pMetrics);
	if ( iRet == XUI_OK ) pMetrics->fLineHeight *= xuiGetVirtualDpi(pMetricContext);
	return iRet;
}

static int scaled_measure(xui_proxy pProxy, const xui_text_item_t* pItem, xui_vec2_t* pSize)
{
	int iRet = onTextMeasure(pProxy, pItem, pSize);
	if ( iRet == XUI_OK ) {
		float fScale = xuiGetVirtualDpi(pMetricContext);
		pSize->fX *= fScale;
		pSize->fY *= fScale;
	}
	return iRet;
}

static void check_popup_clip(fixture_t* p, xui_widget pPopup, xui_widget pMenu)
{
	xui_rect_t tPopup = xuiPopupGetPopupRect(pPopup);
	xui_rect_t tScroll = xuiWidgetGetWorldRect(xuiPopupGetScrollViewWidget(pPopup));
	xui_rect_t tView = xuiPopupGetViewportRect(pPopup);
	xui_rect_t tMenu = xuiWidgetGetWorldRect(pMenu);
	xui_rect_t tRow = xuiMenuGetItemRect(pMenu, ROWS - 1);
	int iX = tScroll.fX + tView.fX + tView.fW / 2;
	int iY = tMenu.fY + tRow.fY + tRow.fH / 2;
	CHECK(tPopup.fW > 0 && tPopup.fH > 0 && tPopup.fX >= 0 && tPopup.fY >= 0 &&
		tPopup.fX + tPopup.fW <= WIDTH && tPopup.fY + tPopup.fH <= HEIGHT);
	CHECK(tView.fW > 0 && tView.fH > 0 && tScroll.fX + tView.fX >= tPopup.fX &&
		tScroll.fY + tView.fY >= tPopup.fY && tScroll.fX + tView.fX + tView.fW <= tPopup.fX + tPopup.fW &&
		tScroll.fY + tView.fY + tView.fH <= tPopup.fY + tPopup.fH);
	CHECK(xuiHitTest(p->pContext, iX, iY, 0) == pMenu);
	CHECK(xuiHitTest(p->pContext, tScroll.fX + tView.fX + tView.fW, iY, 0) != pMenu);
	CHECK(xuiHitTest(p->pContext, iX, tPopup.fY + tPopup.fH, 0) != pMenu);
}

static void check_live_font_dpi(fixture_t* p, int bEdit, int bDpi, xui_font pSmall, xui_font pLarge)
{
	const char* sDraft = "unfinished draft";
	const xui_style_property_t tStyle = {.iSize = sizeof(tStyle), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "popup-large"}};
	xui_combobox_item_t arrItems[ROWS] = {0};
	const xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .arrItemData = arrItems, .iItemCount = ROWS,
		.iMode = bEdit ? XUI_COMBOBOX_MODE_EDIT : XUI_COMBOBOX_MODE_SELECT, .iSelected = bEdit ? -1 : 0,
		.fItemHeight = 24, .fPopupMaxHeight = 88};
	xui_widget pCombo = NULL, pInput, pFocus, pMenu, pPopup;
	xui_rect_t tOwner, tBefore, tPlaced;
	xui_layout_stats_t tStats = {.iSize = sizeof(tStats)};
	int iBeforeWidth, iStart, iEnd, iChanges, iMenuSelects;

	for ( int i = 0; i < ROWS; ++i ) {
		arrItems[i].sText = i == ROWS - 1 ? "Last option with a wide label" : "Option";
		arrItems[i].iValue = 100 + i;
		arrItems[i].bEnabled = 1;
	}
	if ( bDpi && (!CHECK(xuiWidgetSetLayoutType(p->pRoot, XUI_LAYOUT_COLUMN) == XUI_OK) ||
	     !CHECK(xuiWidgetSetPadding(p->pRoot, (xui_thickness_t){130, 122, 0, 0}) == XUI_OK)) ) goto done;
	if ( !CHECK(xuiComboBoxCreate(p->pContext, &pCombo, &tDesc) == XUI_OK) ||
	     !CHECK(xuiWidgetSetRect(pCombo, (xui_rect_t){185, 122, 180, 32}) == XUI_OK) ||
	     !CHECK(xuiWidgetSetSizeMode(pCombo, XUI_SIZE_FIXED, bDpi ? XUI_SIZE_CONTENT : XUI_SIZE_FIXED) == XUI_OK) ||
	     !CHECK(xuiWidgetSetFlowMode(pCombo, XUI_FLOW_BLOCK) == XUI_OK) ||
	     !CHECK(xuiWidgetAddChild(p->pRoot, pCombo) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetSelect(pCombo, selected, p) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetTextChange(pCombo, text_changed, p) == XUI_OK) ) goto done;
	pInput = xuiComboBoxGetInputWidget(pCombo);
	pFocus = bEdit ? pInput : pCombo;
	pMenu = xuiComboBoxGetMenuWidget(pCombo);
	pPopup = xuiComboBoxGetPopupWidget(pCombo);
	if ( !CHECK(pFocus && pMenu && pPopup) || !CHECK(xuiSetFocusWidget(p->pContext, pFocus) == XUI_OK) ||
	     !CHECK(xuiLayout(p->pContext) == XUI_OK) ) goto done;
	pump(p);
	if ( bEdit ) {
		for ( const char* s = sDraft; *s != '\0'; ++s ) SendMessageW(p->pWindow, WM_CHAR, (WPARAM)*s, 1);
		pump(p);
		CHECK(strcmp(xuiComboBoxGetText(pCombo), sDraft) == 0);
		CHECK(xuiInputSetSelection(pInput, 2, 6) == XUI_OK);
	}
	p->iSelects = p->iTextChanges = 0;
	iChanges = xuiComboBoxGetChangeCount(pCombo);
	iMenuSelects = xuiMenuGetSelectCount(pMenu);
	tap(p, VK_F4, 0x3eu);
	if ( !CHECK(xuiComboBoxIsOpen(pCombo)) ) goto done;
	tap(p, VK_END, 0x14fu);
	hover(p, pMenu, pPopup, ROWS - 1);
	check_popup_clip(p, pPopup, pMenu);
	CHECK(xuiMenuGetFont(pMenu) == pSmall);
	tBefore = xuiWidgetGetWorldRect(pCombo);
	tPlaced = xuiPopupGetPopupRect(pPopup);
	CHECK(tPlaced.fY >= tBefore.fY + tBefore.fH);
	iBeforeWidth = xuiMenuGetItemRect(pMenu, ROWS - 1).fW;

	if ( bDpi ) CHECK(xuiSetVirtualDpi(p->pContext, 1.5f) == XUI_OK);
	else {
		xui_style_property_t tResolved = {.iSize = sizeof(tResolved)};
		CHECK(xuiWidgetSetInlineStyle(p->pRoot, &tStyle, 1) == XUI_OK);
		CHECK(xuiStyleRefresh(p->pContext) == XUI_OK);
		CHECK(xuiWidgetGetResolvedStyleProperty(pCombo, "font.name", &tResolved) == XUI_OK &&
			strcmp(tResolved.tValue.sText, "popup-large") == 0);
	}
	CHECK(xuiLayout(p->pContext) == XUI_OK);
	CHECK(xuiGetLayoutStats(p->pContext, &tStats) == XUI_OK && tStats.bStabilized);
	CHECK(xuiComboBoxIsOpen(pCombo) && xuiComboBoxGetMenuWidget(pCombo) == pMenu &&
		xuiComboBoxGetPopupWidget(pCombo) == pPopup);
	CHECK(xuiMenuGetFont(pMenu) == (bDpi ? pSmall : pLarge));
	if ( bEdit ) CHECK(xuiInputGetFont(pInput) == (bDpi ? pSmall : pLarge));
	CHECK(xuiMenuGetItemRect(pMenu, ROWS - 1).fW > iBeforeWidth);
	tOwner = xuiWidgetGetWorldRect(pCombo);
	tPlaced = xuiPopupGetPopupRect(pPopup);
	if ( bDpi ) {
		CHECK(xuiGetVirtualDpi(p->pContext) == 1.5f && tOwner.fH > tBefore.fH);
		CHECK(tPlaced.fY + tPlaced.fH <= tOwner.fY);
	} else {
		CHECK(tOwner.fX == tBefore.fX && tOwner.fY == tBefore.fY &&
			tOwner.fW == tBefore.fW && tOwner.fH == tBefore.fH);
	}
	hover(p, pMenu, pPopup, ROWS - 1);
	check_popup_clip(p, pPopup, pMenu);
	if ( !bDpi ) {
		CHECK(xuiWidgetSetInlineStyle(p->pRoot, NULL, 0) == XUI_OK);
		CHECK(xuiStyleRefresh(p->pContext) == XUI_OK && xuiLayout(p->pContext) == XUI_OK);
		CHECK(xuiMenuGetFont(pMenu) == pSmall && xuiMenuGetItemRect(pMenu, ROWS - 1).fW == iBeforeWidth);
		if ( bEdit ) CHECK(xuiInputGetFont(pInput) == pSmall);
		hover(p, pMenu, pPopup, ROWS - 1);
		check_popup_clip(p, pPopup, pMenu);
	}
	tap(p, VK_ESCAPE, 0x01u);
	CHECK(!xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pFocus);
	CHECK(xuiComboBoxGetSelected(pCombo) == tDesc.iSelected && xuiComboBoxGetChangeCount(pCombo) == iChanges);
	CHECK(p->iSelects == 0 && p->iTextChanges == 0 && xuiMenuGetSelectCount(pMenu) == iMenuSelects);
	CHECK(strcmp(xuiComboBoxGetText(pCombo), bEdit ? sDraft : "Option") == 0);
	if ( bEdit ) CHECK(xuiInputGetSelection(pInput, &iStart, &iEnd) == XUI_OK && iStart == 2 && iEnd == 6);
done:
	if ( pCombo != NULL ) xuiWidgetDestroy(pCombo);
	if ( bDpi ) {
		CHECK(xuiWidgetSetLayoutType(p->pRoot, XUI_LAYOUT_MANUAL) == XUI_OK);
		CHECK(xuiWidgetSetPadding(p->pRoot, (xui_thickness_t){0}) == XUI_OK);
		CHECK(xuiSetVirtualDpi(p->pContext, 1.0f) == XUI_OK);
	} else CHECK(xuiWidgetSetInlineStyle(p->pRoot, NULL, 0) == XUI_OK);
}

static void check_open_popup_reflow(fixture_t* p, xui_proxy pProxy)
{
	xui_font pSmall = NULL, pLarge = NULL;
	if ( CHECK(pProxy->fontLoadFile(pProxy, &pSmall, "small.ttf", 22, 0) == XUI_OK) &&
	     CHECK(pProxy->fontLoadFile(pProxy, &pLarge, "large.ttf", 36, 0) == XUI_OK) &&
	     CHECK(xuiSetDefaultFont(p->pContext, pSmall) == XUI_OK) &&
	     CHECK(xuiRegisterFont(p->pContext, "popup-large", pLarge) == XUI_OK) ) {
		sCase = "editable open inherited font";
		check_live_font_dpi(p, 1, 0, pSmall, pLarge);
		sCase = "select-only open inherited font";
		check_live_font_dpi(p, 0, 0, pSmall, pLarge);
		sCase = "editable open virtual DPI";
		check_live_font_dpi(p, 1, 1, pSmall, pLarge);
		sCase = "select-only open virtual DPI";
		check_live_font_dpi(p, 0, 1, pSmall, pLarge);
	}
}

static int count_owner_paint(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( iColor == OWNER_BG || iColor == OWNER_HOVER || iColor == OWNER_OPEN ) {
		++iOwnerPaints;
		iOwnerLastColor = iColor;
	}
	return onRectFill(pProxy, pDraw, tRect, iColor);
}

static void mouse_move(fixture_t* p, int iX, int iY)
{
	SendMessageW(p->pWindow, WM_MOUSEMOVE, 0, MAKELPARAM(iX, iY));
	pump(p);
	CHECK(xuiRenderPrepare(p->pContext) == XUI_OK);
}

static void check_mouse_paint(fixture_t* p, int bEdit)
{
	const char* arrItems[] = {"North", "South"};
	const xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .arrItems = arrItems, .iItemCount = 2,
		.iMode = bEdit ? XUI_COMBOBOX_MODE_EDIT : XUI_COMBOBOX_MODE_SELECT, .iSelected = 0};
	xui_widget pCombo = NULL, pInput, pFocus;
	int iBefore, iStart, iEnd;

	if ( !CHECK(xuiComboBoxCreate(p->pContext, &pCombo, &tDesc) == XUI_OK) ||
	     !CHECK(xuiWidgetSetRect(pCombo, (xui_rect_t){24, 30, 180, 30}) == XUI_OK) ||
	     !CHECK(xuiWidgetAddChild(p->pRoot, pCombo) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetColors(pCombo, 0xff000000u, 0xff000000u, OWNER_BG,
		OWNER_HOVER, OWNER_OPEN, OWNER_BG) == XUI_OK) ) goto done;
	pInput = xuiComboBoxGetInputWidget(pCombo);
	pFocus = bEdit ? pInput : pCombo;
	if ( !CHECK(pFocus != NULL) || !CHECK(xuiLayout(p->pContext) == XUI_OK) ) goto done;

	mouse_move(p, 220, 45);
	CHECK(iOwnerLastColor == OWNER_BG);
	/* A real native enter must still paint the hover state before measuring moves. */
	iBefore = iOwnerPaints;
	mouse_move(p, 191, 45);
	CHECK(iOwnerPaints > iBefore && iOwnerLastColor == OWNER_HOVER);
	CHECK((xuiWidgetGetStateId(pCombo) & XUI_WIDGET_STATE_HOVER) != 0);
	iBefore = iOwnerPaints;
	for ( int i = 0; i < 16; ++i ) mouse_move(p, 190 + (i & 1), 45);
	printf("ComboBox %s warm native pointer moves: %d owner background paints / 16 moves\n",
		bEdit ? "editable" : "select-only", iOwnerPaints - iBefore);
	CHECK(iOwnerPaints == iBefore);

	iBefore = iOwnerPaints;
	mouse_move(p, 220, 45);
	CHECK(iOwnerPaints > iBefore && iOwnerLastColor == OWNER_BG);
	CHECK((xuiWidgetGetStateId(pCombo) & XUI_WIDGET_STATE_HOVER) == 0);
	CHECK(xuiSetFocusWidget(p->pContext, pFocus) == XUI_OK);
	if ( bEdit ) CHECK(xuiInputSetSelection(pInput, 1, 4) == XUI_OK);
	tap(p, VK_F4, 0x3eu);
	CHECK(xuiComboBoxIsOpen(pCombo) && xuiRenderPrepare(p->pContext) == XUI_OK && iOwnerLastColor == OWNER_OPEN);
	iBefore = iOwnerPaints;
	CHECK(xuiWidgetSetRect(pCombo, (xui_rect_t){24, 30, 196, 30}) == XUI_OK);
	CHECK(xuiRenderPrepare(p->pContext) == XUI_OK && iOwnerPaints > iBefore && iOwnerLastColor == OWNER_OPEN);
	tap(p, VK_ESCAPE, 0x01u);
	CHECK(!xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pFocus);
	CHECK(xuiRenderPrepare(p->pContext) == XUI_OK && iOwnerLastColor == OWNER_BG);
	CHECK(xuiComboBoxGetSelected(pCombo) == 0 && strcmp(xuiComboBoxGetText(pCombo), "North") == 0);
	if ( bEdit ) CHECK(xuiInputGetSelection(pInput, &iStart, &iEnd) == XUI_OK && iStart == 1 && iEnd == 4);
done:
	if ( pCombo != NULL ) xuiWidgetDestroy(pCombo);
}

static int frame(void* pUser)
{
	xui_test_proxy_state_t tProxy;
	fixture_t t = {0};
	const int iMode = *(const int*)pUser;
	bRan = 1;
	t.pWindow = (HWND)xgePlatformNativeHandle();
	xuiTestProxyInit(&tProxy);
	if ( !CHECK(t.pWindow != NULL && IsWindow(t.pWindow)) || !CHECK(xuiCreate(&t.pContext) == XUI_OK) ) goto done;
	pMetricContext = t.pContext;
	onFontMetrics = tProxy.tProxy.fontGetMetrics;
	onTextMeasure = tProxy.tProxy.textMeasure;
	tProxy.tProxy.fontGetMetrics = scaled_metrics;
	tProxy.tProxy.textMeasure = scaled_measure;
	onRectFill = tProxy.tProxy.drawRectFill;
	tProxy.tProxy.drawRectFill = count_owner_paint;
	if ( CHECK(xuiSetProxy(t.pContext, &tProxy.tProxy) == XUI_OK) &&
	     CHECK(xuiSetViewportSize(t.pContext, WIDTH, HEIGHT) == XUI_OK) &&
	     CHECK(xuiWidgetCreate(t.pContext, &t.pRoot) == XUI_OK) &&
	     CHECK(xuiSetRootWidget(t.pContext, t.pRoot) == XUI_OK) ) {
		pump(&t);
		if ( iMode == 0 ) {
			sCase = "select mode";
			check_paging(&t, 0, 0);
			sCase = "editable draft";
			check_paging(&t, 1, 0);
			sCase = "gap larger than one page";
			check_paging(&t, 0, 1);
			sCase = "select mode live replacement";
			check_live_update(&t, 0, 0);
			sCase = "editable draft live replacement";
			check_live_update(&t, 1, 0);
			sCase = "select mode live enable change";
			check_live_update(&t, 0, 1);
			sCase = "editable draft live enable change";
			check_live_update(&t, 1, 1);
		}
		if ( iMode == 0 || iMode == 1 ) {
			sCase = "select mode live explicit height";
			check_live_geometry(&t, 0, 0);
			sCase = "editable draft live maximum height";
			check_live_geometry(&t, 1, 1);
			sCase = "select mode live row growth";
			check_live_geometry(&t, 0, 2);
		}
		if ( iMode == 0 || iMode == 2 ) check_open_popup_reflow(&t, &tProxy.tProxy);
		if ( iMode == 0 || iMode == 3 ) {
			sCase = "select-only native mouse paint";
			check_mouse_paint(&t, 0);
			sCase = "editable native mouse paint";
			check_mouse_paint(&t, 1);
		}
	}
done:
	if ( t.pContext != NULL ) xuiDestroy(t.pContext);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	const xge_desc_t tDesc = {.sTitle = "ComboBox Win32 page keys", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	wchar_t sName[64];
	HDESK pOriginal = GetThreadDesktop(GetCurrentThreadId()), pDesktop;
	int iRet;
	int iMode = 0;

	if ( argc == 2 && strcmp(argv[1], "--live-geometry") == 0 ) iMode = 1;
	else if ( argc == 2 && strcmp(argv[1], "--font-dpi") == 0 ) iMode = 2;
	else if ( argc == 2 && strcmp(argv[1], "--mouse-paint") == 0 ) iMode = 3;
	else if ( argc != 1 ) return 2;

	swprintf(sName, sizeof(sName) / sizeof(sName[0]), L"XUI-ComboBox-PageKeys-%lu", GetCurrentProcessId());
	pDesktop = CreateDesktopW(sName, NULL, NULL, 0, GENERIC_ALL, NULL);
	if ( pDesktop == NULL || !SetThreadDesktop(pDesktop) ) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if ( pDesktop != NULL ) CloseDesktop(pDesktop);
		return 2;
	}
	iRet = xgeInit(&tDesc);
	if ( iRet == XGE_OK ) {
		iRet = xgeRun(frame, &iMode);
		xgeUnit();
	}
	SetThreadDesktop(pOriginal);
	CloseDesktop(pDesktop);
	printf("ComboBox Win32 page keys: %d checks, %d failures; frame=%d status=%d\n",
		iChecks, iFailures, bRan, iRet);
	return iRet != XGE_OK || !bRan ? 2 : iFailures != 0;
}
