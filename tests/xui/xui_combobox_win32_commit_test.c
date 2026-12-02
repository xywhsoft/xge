#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

enum { WIDTH = 320, HEIGHT = 200 };
enum { KEEP_AVAILABLE, DISABLE_COMBO, HIDE_ANCESTOR };

typedef struct fixture_t {
	HWND pWindow;
	xui_context pContext;
	xui_widget pParent, pCombo, pInput, pMenu;
	int iAction, bArmed, iRestores, iSelections, iTextChanges;
} fixture_t;

static int iChecks, iFailures, bRan;
static const char* sCase = "setup";

#define CHECK(expr) (++iChecks, (expr) ? 1 : fail(__LINE__, #expr))

static int fail(int iLine, const char* sExpr)
{
	++iFailures;
	fprintf(stderr, "ComboBox Win32 commit (%s) line %d: %s\n", sCase, iLine, sExpr);
	return 0;
}

static xui_rect_t on_restore(xui_widget pInput, void* pUser)
{
	fixture_t* p = pUser;
	/* This public geometry callback runs synchronously during focus restore,
	 * even without an active IME composition. */
	if ( p->bArmed && !xuiComboBoxIsOpen(p->pCombo) ) {
		p->bArmed = 0;
		++p->iRestores;
		CHECK(xuiGetFocusWidget(p->pContext) == pInput);
		if ( p->iAction == DISABLE_COMBO )
			CHECK(xuiWidgetSetEnabled(p->pCombo, 0) == XUI_OK);
		else if ( p->iAction == HIDE_ANCESTOR )
			CHECK(xuiWidgetSetVisible(p->pParent, 0) == XUI_OK);
	}
	return xuiWidgetGetWorldRect(pInput);
}

static void on_select(xui_widget pCombo, int iIndex, int iValue, void* pUser)
{
	fixture_t* p = pUser;
	++p->iSelections;
	if ( p->iAction == KEEP_AVAILABLE ) {
		CHECK(p->iRestores == 1 && xuiGetFocusWidget(p->pContext) == p->pInput);
		CHECK(!xuiComboBoxIsOpen(pCombo) && xuiComboBoxGetSelected(pCombo) == 1);
		CHECK(iIndex == 1 && iValue == 42 && strcmp(xuiComboBoxGetText(pCombo), "Second") == 0);
	}
}

static void on_text(xui_widget pCombo, const char* sText, void* pUser)
{
	fixture_t* p = pUser;
	(void)pCombo;
	(void)sText;
	++p->iTextChanges;
}

static int pump(fixture_t* p)
{
	return CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK) &&
	       CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
}

static void key(fixture_t* p, UINT iKey, unsigned iScan)
{
	SendMessageW(p->pWindow, WM_KEYDOWN, iKey, (LPARAM)((iScan << 16) | 1u));
	pump(p);
	SendMessageW(p->pWindow, WM_KEYUP, iKey, (LPARAM)((iScan << 16) | 0xc0000001u));
	pump(p);
}

static void check_commit(fixture_t* p, const char* sName, int iAction)
{
	const char* sDraft = "uncommitted draft";
	int iBefore, iMenuBefore, iStart = -1, iEnd = -1;
	sCase = sName;
	p->iAction = iAction;
	if ( !CHECK(xuiWidgetSetEnabled(p->pCombo, 1) == XUI_OK) ||
	     !CHECK(xuiWidgetSetVisible(p->pParent, 1) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetText(p->pCombo, sDraft) == XUI_OK) ||
	     !CHECK(xuiSetFocusWidget(p->pContext, p->pInput) == XUI_OK) ||
	     !CHECK(xuiInputSetSelection(p->pInput, 2, 6) == XUI_OK) ||
	     !CHECK(xuiLayout(p->pContext) == XUI_OK) || !pump(p) ) return;

	p->iRestores = p->iSelections = p->iTextChanges = 0;
	iBefore = xuiComboBoxGetChangeCount(p->pCombo);
	iMenuBefore = xuiMenuGetSelectCount(p->pMenu);
	key(p, VK_F4, 0x3eu);
	if ( !CHECK(xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pMenu) ) return;
	CHECK(xuiMenuGetHoverIndex(p->pMenu) == 0);
	key(p, VK_DOWN, 0x150u);
	if ( !CHECK(xuiMenuGetHoverIndex(p->pMenu) == 1) ) return;
	CHECK(xuiComboBoxGetSelected(p->pCombo) == -1 && strcmp(xuiComboBoxGetText(p->pCombo), sDraft) == 0);

	p->bArmed = 1;
	key(p, VK_RETURN, 0x1cu);
	p->bArmed = 0;
	CHECK(p->iRestores == 1 && xuiMenuGetSelectCount(p->pMenu) == iMenuBefore + 1);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && !(xuiComboBoxGetState(p->pCombo) & XUI_COMBOBOX_STATE_OPEN));
	CHECK(xuiGetPointerCapture(p->pContext) == NULL && p->iTextChanges == 0);
	if ( iAction == KEEP_AVAILABLE ) {
		CHECK(p->iSelections == 1 && xuiGetFocusWidget(p->pContext) == p->pInput);
		CHECK(xuiComboBoxGetChangeCount(p->pCombo) == iBefore + 1);
		CHECK(xuiComboBoxGetSelectedValue(p->pCombo) == 42);
	} else {
		CHECK(iAction == DISABLE_COMBO ? !xuiWidgetGetEffectiveEnabled(p->pCombo) :
		      !xuiWidgetGetEffectiveVisible(p->pCombo));
		CHECK(xuiGetFocusWidget(p->pContext) != p->pMenu && xuiGetFocusWidget(p->pContext) != p->pInput);
		CHECK(p->iSelections == 0 && xuiComboBoxGetChangeCount(p->pCombo) == iBefore);
		CHECK(xuiComboBoxGetSelected(p->pCombo) == -1 && strcmp(xuiComboBoxGetText(p->pCombo), sDraft) == 0);
		CHECK(xuiInputGetSelection(p->pInput, &iStart, &iEnd) == XUI_OK && iStart == 2 && iEnd == 6);
	}
}

static int frame(void* pUser)
{
	const xui_combobox_item_t arrItems[] = {{.sText = "First", .iValue = 11, .bEnabled = 1},
		{.sText = "Second", .iValue = 42, .bEnabled = 1}};
	const xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .iMode = XUI_COMBOBOX_MODE_EDIT,
		.iItemCount = 2, .arrItemData = arrItems};
	xui_test_proxy_state_t tProxy;
	fixture_t tFixture = {0};
	fixture_t* p = &tFixture;
	xui_widget pRoot = NULL;

	(void)pUser;
	bRan = 1;
	p->pWindow = (HWND)xgePlatformNativeHandle();
	xuiTestProxyInit(&tProxy);
	if ( !CHECK(IsWindow(p->pWindow)) ||
	     !CHECK(xuiCreate(&p->pContext) == XUI_OK) ||
	     !CHECK(xuiSetProxy(p->pContext, &tProxy.tProxy) == XUI_OK) ||
	     !CHECK(xuiSetViewportSize(p->pContext, WIDTH, HEIGHT) == XUI_OK) ||
	     !CHECK(xuiWidgetCreate(p->pContext, &pRoot) == XUI_OK) ||
	     !CHECK(xuiSetRootWidget(p->pContext, pRoot) == XUI_OK) ||
	     !CHECK(xuiWidgetCreate(p->pContext, &p->pParent) == XUI_OK) ||
	     !CHECK(xuiWidgetSetRect(p->pParent, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK) ||
	     !CHECK(xuiWidgetAddChild(pRoot, p->pParent) == XUI_OK) ||
	     !CHECK(xuiComboBoxCreate(p->pContext, &p->pCombo, &tDesc) == XUI_OK) ||
	     !CHECK(xuiWidgetSetRect(p->pCombo, (xui_rect_t){24, 20, 176, 30}) == XUI_OK) ||
	     !CHECK(xuiWidgetAddChild(p->pParent, p->pCombo) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetSelect(p->pCombo, on_select, p) == XUI_OK) ||
	     !CHECK(xuiComboBoxSetTextChange(p->pCombo, on_text, p) == XUI_OK) ) goto done;
	p->pInput = xuiComboBoxGetInputWidget(p->pCombo);
	p->pMenu = xuiComboBoxGetMenuWidget(p->pCombo);
	if ( !CHECK(p->pInput != NULL && p->pMenu != NULL) ||
	     !CHECK(xuiWidgetSetImeCandidateRect(p->pInput, on_restore, p) == XUI_OK) || !pump(p) ) goto done;

	check_commit(p, "normal commit", KEEP_AVAILABLE);
	check_commit(p, "disable combo on focus return", DISABLE_COMBO);
	check_commit(p, "commit after re-enable", KEEP_AVAILABLE);
	check_commit(p, "hide ancestor on focus return", HIDE_ANCESTOR);
	check_commit(p, "commit after showing ancestor", KEEP_AVAILABLE);
done:
	if ( p->pContext != NULL ) xuiDestroy(p->pContext);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	const xge_desc_t tDesc = {.sTitle = "ComboBox Win32 commit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	wchar_t sName[64];
	HDESK pOriginal = GetThreadDesktop(GetCurrentThreadId());
	HDESK pDesktop;
	int iRet;

	swprintf(sName, sizeof(sName) / sizeof(sName[0]), L"XUI-ComboBox-Commit-%lu", GetCurrentProcessId());
	/* Bind the test thread without switching the user's input desktop. */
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
	printf("ComboBox Win32 commit: %d checks, %d failures; frame=%d status=%d\n", iChecks, iFailures, bRan, iRet);
	return iRet != XGE_OK || !bRan ? 2 : iFailures != 0;
}
