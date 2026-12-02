#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

enum { WIDTH = 320, HEIGHT = 200 };
enum { SELECT = XUI_COMBOBOX_MODE_SELECT, EDIT = XUI_COMBOBOX_MODE_EDIT };

typedef struct fixture_t {
	HWND pWindow;
	xui_context pContext;
	xui_widget pRoot, pBefore, pAfter;
	int iSelections;
} fixture_t;

static int iChecks, iFailures, bRan;
static const char* sCase = "setup";

#define CHECK(expr) do { ++iChecks; if ( !(expr) ) { ++iFailures; \
	fprintf(stderr, "ComboBox Win32 Tab (%s) line %d: %s\n", sCase, __LINE__, #expr); } } while (0)

static void selected(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	fixture_t* p = pUser;
	(void)pWidget;
	(void)iIndex;
	(void)iValue;
	++p->iSelections;
}

static void pump(fixture_t* p)
{
	CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
}

static void key(fixture_t* p, UINT iKey, unsigned iScan, int bUp)
{
	unsigned iBits = (iScan << 16) | (bUp ? 0xc0000001u : 1u);
	SendMessageW(p->pWindow, bUp ? WM_KEYUP : WM_KEYDOWN, iKey, (LPARAM)iBits);
	pump(p);
}

static int set_tab_modifiers(BYTE* pSaved, int bShift, int bCtrl)
{
	BYTE arrKeys[256];
	if ( !GetKeyboardState(pSaved) ) return 0;
	memcpy(arrKeys, pSaved, sizeof(arrKeys));
	/* SendMessage does not update the thread's keyboard state. */
	arrKeys[VK_SHIFT] = arrKeys[VK_LSHIFT] = bShift ? 0x80 : 0;
	arrKeys[VK_CONTROL] = arrKeys[VK_LCONTROL] = bCtrl ? 0x80 : 0;
	return SetKeyboardState(arrKeys) != 0;
}

static int add(fixture_t* p, xui_widget pWidget, float fY, int iTabIndex)
{
	int iRet = xuiWidgetSetRect(pWidget, (xui_rect_t){24, fY, 176, 30});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(p->pRoot, pWidget);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabIndex(pWidget, iTabIndex);
	return iRet;
}

static void check_expanded(xui_widget pCombo, int bExpanded)
{
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	uint32_t iExpected = bExpanded ? XUI_ACCESSIBLE_STATE_EXPANDED : XUI_ACCESSIBLE_STATE_COLLAPSED;
	CHECK(xuiWidgetGetAccessibleNode(pCombo, 0, &tNode) == XUI_OK);
	CHECK(tNode.iRole == XUI_ACCESSIBLE_ROLE_COMBOBOX);
	CHECK((tNode.iState & (XUI_ACCESSIBLE_STATE_EXPANDED | XUI_ACCESSIBLE_STATE_COLLAPSED)) == iExpected);
}

static void check_tab(fixture_t* p, int iStartMode, int iEndMode, int bReverse)
{
	const char* arrItems[] = {"First", "Second", "Third"};
	const xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .iMode = iStartMode,
		.iItemCount = 3, .arrItems = arrItems};
	xui_widget pCombo = NULL, pInput, pMenu;
	xui_widget pNext = bReverse ? p->pBefore : p->pAfter;
	BYTE arrSaved[256];
	int iRet, iChanges, iMenuSelections, iStart = -1, iEnd = -1;
	int bDraft = iStartMode == EDIT && iEndMode == EDIT;

	iRet = xuiComboBoxCreate(p->pContext, &pCombo, &tDesc);
	if ( iRet == XUI_OK ) iRet = add(p, pCombo, 58, 2);
	if ( iRet == XUI_OK ) iRet = xuiComboBoxSetSelect(pCombo, selected, p);
	if ( iRet == XUI_OK ) iRet = xuiComboBoxSetSelected(pCombo, 0);
	if ( iRet == XUI_OK ) iRet = xuiLayout(p->pContext);
	CHECK(iRet == XUI_OK);
	if ( iRet != XUI_OK ) goto done;
	pInput = xuiComboBoxGetInputWidget(pCombo);
	pMenu = xuiComboBoxGetMenuWidget(pCombo);
	CHECK(pInput != NULL && pMenu != NULL);
	if ( pInput == NULL || pMenu == NULL ) goto done;
	CHECK(xuiWidgetSetTabIndex(pInput, 2) == XUI_OK);
	if ( bDraft ) {
		CHECK(xuiComboBoxSetText(pCombo, "uncommitted draft") == XUI_OK);
		CHECK(xuiInputSetSelection(pInput, 2, 6) == XUI_OK);
	}
	CHECK(xuiSetFocusWidget(p->pContext, iStartMode == EDIT ? pInput : pCombo) == XUI_OK);
	p->iSelections = 0;
	key(p, VK_F4, 0x3eu, 0);
	key(p, VK_F4, 0x3eu, 1);
	CHECK(xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pMenu);
	if ( iStartMode != iEndMode ) CHECK(xuiComboBoxSetMode(pCombo, iEndMode) == XUI_OK);
	key(p, VK_END, 0x14fu, 0);
	key(p, VK_END, 0x14fu, 1);
	CHECK(xuiMenuGetHoverIndex(pMenu) == 2 && xuiGetFocusWidget(p->pContext) == pMenu);
	check_expanded(pCombo, 1);
	iChanges = xuiComboBoxGetChangeCount(pCombo);
	iMenuSelections = xuiMenuGetSelectCount(pMenu);

	if ( !bReverse && iStartMode == iEndMode ) {
		iRet = set_tab_modifiers(arrSaved, 0, 1);
		CHECK(iRet);
		if ( !iRet ) goto done;
		key(p, VK_TAB, 0x0fu, 0);
		key(p, VK_TAB, 0x0fu, 1);
		CHECK(SetKeyboardState(arrSaved));
		CHECK(xuiComboBoxIsOpen(pCombo) && xuiGetFocusWidget(p->pContext) == pMenu);
	}
	iRet = set_tab_modifiers(arrSaved, bReverse, 0);
	CHECK(iRet);
	if ( !iRet ) goto done;
	key(p, VK_TAB, 0x0fu, 0);
	CHECK(!xuiComboBoxIsOpen(pCombo));
	CHECK(xuiGetFocusWidget(p->pContext) == pNext);
	key(p, VK_TAB, 0x0fu, 1);
	CHECK(SetKeyboardState(arrSaved));
	CHECK(xuiGetFocusWidget(p->pContext) == pNext);
	check_expanded(pCombo, 0);
	CHECK(xuiComboBoxGetSelected(pCombo) == (bDraft ? -1 : 0));
	CHECK(strcmp(xuiComboBoxGetText(pCombo), bDraft ? "uncommitted draft" : "First") == 0);
	CHECK(p->iSelections == 0 && xuiComboBoxGetChangeCount(pCombo) == iChanges);
	CHECK(xuiMenuGetSelectCount(pMenu) == iMenuSelections);
	if ( bDraft ) {
		CHECK(xuiInputGetSelection(pInput, &iStart, &iEnd) == XUI_OK);
		CHECK(iStart == 2 && iEnd == 6);
	}
done:
	if ( pCombo != NULL ) xuiWidgetDestroy(pCombo);
}

static int frame(void* pUser)
{
	fixture_t t = {0};
	xui_test_proxy_state_t tProxy;
	const xui_input_desc_t tInput = {.iSize = sizeof(tInput)};
	int iRet;
	(void)pUser;
	bRan = 1;
	t.pWindow = (HWND)xgePlatformNativeHandle();
	CHECK(t.pWindow != NULL && IsWindow(t.pWindow));
	xuiTestProxyInit(&tProxy);
	iRet = xuiCreate(&t.pContext);
	if ( iRet == XUI_OK ) iRet = xuiSetProxy(t.pContext, &tProxy.tProxy);
	if ( iRet == XUI_OK ) iRet = xuiSetViewportSize(t.pContext, WIDTH, HEIGHT);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(t.pContext, &t.pRoot);
	if ( iRet == XUI_OK ) iRet = xuiSetRootWidget(t.pContext, t.pRoot);
	if ( iRet == XUI_OK ) iRet = xuiInputCreate(t.pContext, &t.pBefore, &tInput);
	if ( iRet == XUI_OK ) iRet = add(&t, t.pBefore, 12, 1);
	if ( iRet == XUI_OK ) iRet = xuiInputCreate(t.pContext, &t.pAfter, &tInput);
	if ( iRet == XUI_OK ) iRet = add(&t, t.pAfter, 132, 3);
	CHECK(iRet == XUI_OK);
	if ( iFailures == 0 ) {
		pump(&t);
		sCase = "select Tab";
		check_tab(&t, SELECT, SELECT, 0);
		sCase = "select Shift+Tab";
		check_tab(&t, SELECT, SELECT, 1);
		sCase = "edit Tab";
		check_tab(&t, EDIT, EDIT, 0);
		sCase = "edit Shift+Tab";
		check_tab(&t, EDIT, EDIT, 1);
		sCase = "select to edit Tab";
		check_tab(&t, SELECT, EDIT, 0);
		sCase = "edit to select Shift+Tab";
		check_tab(&t, EDIT, SELECT, 1);
	}
	if ( t.pContext != NULL ) xuiDestroy(t.pContext);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	const xge_desc_t tDesc = {.sTitle = "ComboBox Win32 Tab", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	wchar_t sName[64];
	HDESK pOriginal = GetThreadDesktop(GetCurrentThreadId());
	HDESK pDesktop;
	int iRet;

	swprintf(sName, sizeof(sName) / sizeof(sName[0]), L"XUI-ComboBox-Tab-%lu", GetCurrentProcessId());
	/* Bind only this thread; never switch the user's input desktop. */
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
	printf("ComboBox Win32 Tab: %d checks, %d failures; frame=%d status=%d\n", iChecks, iFailures, bRan, iRet);
	return iRet != XGE_OK || !bRan ? 2 : iFailures != 0;
}
