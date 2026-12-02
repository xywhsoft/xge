#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

enum { WIDTH = 320, HEIGHT = 250, ROWS = 22, FIRST_ENABLED = 8, LAST_ENABLED = ROWS - 1 };

typedef struct fixture_t {
	HWND pWindow;
	xui_context pContext;
	xui_widget pRoot;
	int iSelects, iIndex, iValue;
} fixture_t;

static int iChecks, iFailures, bRan;
static const char* sCase = "setup";

static int check(int bPassed, int iLine, const char* sExpr)
{
	++iChecks;
	if ( !bPassed ) {
		++iFailures;
		fprintf(stderr, "ComboBox Win32 popup scroll (%s) line %d: %s\n", sCase, iLine, sExpr);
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

static void pump(fixture_t* p)
{
	CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
}

static void key(fixture_t* p, UINT iKey, unsigned iScan)
{
	SendMessageW(p->pWindow, WM_KEYDOWN, iKey, (LPARAM)((iScan << 16) | 1u));
	pump(p);
	SendMessageW(p->pWindow, WM_KEYUP, iKey, (LPARAM)((iScan << 16) | 0xc0000001u));
	pump(p);
}

static int check_reveal(fixture_t* p, xui_widget pMenu, xui_widget pPopup, int iExpected)
{
	xui_rect_t tRow;
	xui_scroll_model_t tModel;
	if ( !CHECK(xuiLayout(p->pContext) == XUI_OK) ||
	     !CHECK(xuiPopupGetScrollSnapshot(pPopup, &tModel) == XUI_OK) ) return 0;
	tRow = xuiMenuGetItemRect(pMenu, iExpected);
	CHECK(xuiMenuGetHoverIndex(pMenu) == iExpected);
	CHECK(tModel.tViewportRect.fH >= tRow.fH && tRow.fH > 0);
	CHECK(tRow.fY >= tModel.tViewportRect.fH);
	return CHECK(tRow.fY >= tModel.fScrollY &&
		tRow.fY + tRow.fH <= tModel.fScrollY + tModel.tViewportRect.fH);
}

static void check_popup(fixture_t* p, int bEdit, int iInitial, int bAccessible)
{
	const char* sDraft = "unfinished draft";
	xui_combobox_item_t arrItems[ROWS] = {0};
	const xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .arrItemData = arrItems, .iItemCount = ROWS,
		.iMode = bEdit ? XUI_COMBOBOX_MODE_EDIT : XUI_COMBOBOX_MODE_SELECT, .iSelected = iInitial,
		.fItemHeight = 24, .fPopupMaxHeight = 82};
	xui_widget pCombo = NULL, pInput, pFocus, pMenu, pPopup;
	int iStart = -1, iEnd = -1, iChanges, iMenuSelects;
	int iExpected = iInitial < 0 ? FIRST_ENABLED : iInitial;
	float fBefore = -1, fAfter = -1;

	for ( int i = 0; i < ROWS; ++i ) {
		arrItems[i].sText = i < FIRST_ENABLED ? "Unavailable" : "Choice";
		arrItems[i].iValue = 101 + 7 * i;
		arrItems[i].bEnabled = i >= FIRST_ENABLED && i != FIRST_ENABLED + 1;
	}
	if ( !CHECK(xuiComboBoxCreate(p->pContext, &pCombo, &tDesc) == XUI_OK) ||
	     !CHECK(xuiWidgetSetRect(pCombo, (xui_rect_t){24, 30, 180, 30}) == XUI_OK) ||
	     !CHECK(xuiWidgetAddChild(p->pRoot, pCombo) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetSelect(pCombo, selected, p) == XUI_OK) ) goto done;
	pInput = xuiComboBoxGetInputWidget(pCombo);
	pFocus = bEdit ? pInput : pCombo;
	pMenu = xuiComboBoxGetMenuWidget(pCombo);
	pPopup = xuiComboBoxGetPopupWidget(pCombo);
	if ( !CHECK(pFocus && pMenu && pPopup) ) goto done;
	if ( bEdit && iInitial < 0 ) {
		CHECK(xuiComboBoxSetText(pCombo, sDraft) == XUI_OK);
		CHECK(xuiInputSetSelection(pInput, 2, 6) == XUI_OK);
	}
	CHECK(xuiSetFocusWidget(p->pContext, pFocus) == XUI_OK);
	CHECK(xuiLayout(p->pContext) == XUI_OK);
	pump(p);
	p->iSelects = 0;
	iChanges = xuiComboBoxGetChangeCount(pCombo);
	iMenuSelects = xuiMenuGetSelectCount(pMenu);

	if ( bAccessible )
		CHECK(xuiWidgetPerformAccessibleAction(pCombo, 1, XUI_ACCESSIBLE_ACTION_EXPAND, NULL) == XUI_OK);
	else key(p, VK_F4, 0x3eu);
	if ( !CHECK(xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pMenu) ) goto done;
	check_reveal(p, pMenu, pPopup, iExpected);
	if ( iExpected != LAST_ENABLED ) {
		key(p, VK_DOWN, 0x150u);
		check_reveal(p, pMenu, pPopup, FIRST_ENABLED + 2);
	}
	CHECK(xuiPopupGetScroll(pPopup, NULL, &fBefore) == XUI_OK);
	CHECK(xuiComboBoxOpen(pCombo) == XUI_OK);
	CHECK(xuiPopupGetScroll(pPopup, NULL, &fAfter) == XUI_OK && fAfter == fBefore);
	CHECK(xuiMenuGetHoverIndex(pMenu) == (iExpected == LAST_ENABLED ? iExpected : FIRST_ENABLED + 2));
	key(p, VK_ESCAPE, 0x01u);
	CHECK(!xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pFocus);
	CHECK(xuiComboBoxGetSelected(pCombo) == iInitial);
	CHECK(p->iSelects == 0 && xuiMenuGetSelectCount(pMenu) == iMenuSelects);
	CHECK(xuiComboBoxGetChangeCount(pCombo) == iChanges);
	if ( iInitial >= 0 ) CHECK(xuiComboBoxGetSelectedValue(pCombo) == arrItems[iInitial].iValue);
	if ( bEdit && iInitial < 0 ) {
		CHECK(strcmp(xuiComboBoxGetText(pCombo), sDraft) == 0);
		CHECK(xuiInputGetSelection(pInput, &iStart, &iEnd) == XUI_OK && iStart == 2 && iEnd == 6);
	}

	key(p, VK_F4, 0x3eu);
	CHECK(xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pMenu);
	check_reveal(p, pMenu, pPopup, iExpected);
	if ( iInitial < 0 ) {
		key(p, VK_RETURN, 0x1cu);
		CHECK(!xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pFocus);
		CHECK(p->iSelects == 1 && p->iIndex == iExpected && p->iValue == arrItems[iExpected].iValue);
		CHECK(xuiComboBoxGetSelectedValue(pCombo) == arrItems[iExpected].iValue);
	}
done:
	if ( pCombo != NULL ) xuiWidgetDestroy(pCombo);
}

static int frame(void* pUser)
{
	xui_test_proxy_state_t tProxy;
	fixture_t t = {0};
	(void)pUser;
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
		sCase = "no selected option";
		check_popup(&t, 0, -1, 0);
		sCase = "editable draft; accessible expand";
		check_popup(&t, 1, -1, 1);
		sCase = "first enabled option already selected";
		check_popup(&t, 0, FIRST_ENABLED, 0);
		sCase = "later enabled option already selected";
		check_popup(&t, 0, LAST_ENABLED, 0);
	}
	if ( t.pContext != NULL ) xuiDestroy(t.pContext);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	const xge_desc_t tDesc = {.sTitle = "ComboBox Win32 popup scroll", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	wchar_t sName[64];
	HDESK pOriginal = GetThreadDesktop(GetCurrentThreadId()), pDesktop;
	int iRet;

	swprintf(sName, sizeof(sName) / sizeof(sName[0]), L"XUI-ComboBox-Scroll-%lu", GetCurrentProcessId());
	pDesktop = CreateDesktopW(sName, NULL, NULL, 0, GENERIC_ALL, NULL);
	if ( pDesktop == NULL || !SetThreadDesktop(pDesktop) ) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if ( pDesktop != NULL ) CloseDesktop(pDesktop);
		return 2;
	}
	iRet = xgeInit(&tDesc);
	if ( iRet == XGE_OK ) {
		iRet = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(pOriginal);
	CloseDesktop(pDesktop);
	printf("ComboBox Win32 popup scroll: %d checks, %d failures; frame=%d status=%d\n",
		iChecks, iFailures, bRan, iRet);
	return iRet != XGE_OK || !bRan ? 2 : iFailures != 0;
}
