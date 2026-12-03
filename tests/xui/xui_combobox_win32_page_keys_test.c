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

static int frame(void* pUser)
{
	xui_test_proxy_state_t tProxy;
	fixture_t t = {0};
	const int bGeometryOnly = *(const int*)pUser;
	bRan = 1;
	t.pWindow = (HWND)xgePlatformNativeHandle();
	xuiTestProxyInit(&tProxy);
	if ( CHECK(t.pWindow != NULL && IsWindow(t.pWindow)) &&
	     CHECK(xuiCreate(&t.pContext) == XUI_OK) &&
	     CHECK(xuiSetProxy(t.pContext, &tProxy.tProxy) == XUI_OK) &&
	     CHECK(xuiSetViewportSize(t.pContext, WIDTH, HEIGHT) == XUI_OK) &&
	     CHECK(xuiWidgetCreate(t.pContext, &t.pRoot) == XUI_OK) &&
	     CHECK(xuiSetRootWidget(t.pContext, t.pRoot) == XUI_OK) ) {
		pump(&t);
		if ( !bGeometryOnly ) {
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
		sCase = "select mode live explicit height";
		check_live_geometry(&t, 0, 0);
		sCase = "editable draft live maximum height";
		check_live_geometry(&t, 1, 1);
		sCase = "select mode live row growth";
		check_live_geometry(&t, 0, 2);
	}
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
	int bGeometryOnly = argc == 2 && strcmp(argv[1], "--live-geometry") == 0;

	if ( argc != 1 && !bGeometryOnly ) return 2;

	swprintf(sName, sizeof(sName) / sizeof(sName[0]), L"XUI-ComboBox-PageKeys-%lu", GetCurrentProcessId());
	pDesktop = CreateDesktopW(sName, NULL, NULL, 0, GENERIC_ALL, NULL);
	if ( pDesktop == NULL || !SetThreadDesktop(pDesktop) ) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if ( pDesktop != NULL ) CloseDesktop(pDesktop);
		return 2;
	}
	iRet = xgeInit(&tDesc);
	if ( iRet == XGE_OK ) {
		iRet = xgeRun(frame, &bGeometryOnly);
		xgeUnit();
	}
	SetThreadDesktop(pOriginal);
	CloseDesktop(pDesktop);
	printf("ComboBox Win32 page keys: %d checks, %d failures; frame=%d status=%d\n",
		iChecks, iFailures, bRan, iRet);
	return iRet != XGE_OK || !bRan ? 2 : iFailures != 0;
}
