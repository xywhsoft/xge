#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

enum { WIDTH = 320, HEIGHT = 200 };

typedef struct fixture_t {
	HWND pWindow;
	xui_context pContext;
	xui_widget pInput;
	xui_input_decoration pAction, pOther;
	int iActions, iClears, iChanges;
} fixture_t;

static int iChecks, iFailures, iRegressions, bRan, bSetup;

#define CHECK_COUNT(expr, count) do { ++iChecks; if ( !(expr) ) { ++(count); \
	fprintf(stderr, "Input Win32 decoration line %d: %s\n", __LINE__, #expr); } } while (0)
#define CHECK(expr) CHECK_COUNT(expr, iFailures)
#define REGRESSION(expr) CHECK_COUNT(expr, iRegressions)

static void action(xui_widget pWidget, xui_input_decoration pDecoration, void* pUser)
{
	fixture_t* p = pUser;
	CHECK(pWidget == p->pInput && pDecoration == p->pAction);
	++p->iActions;
}

static void clear(xui_widget pWidget, xui_input_decoration pDecoration, void* pUser)
{
	fixture_t* p = pUser;
	CHECK(pWidget == p->pInput && pDecoration == p->pAction);
	++p->iClears;
}

static void change(xui_widget pWidget, const char* sText, void* pUser)
{
	fixture_t* p = pUser;
	(void)sText;
	CHECK(pWidget == p->pInput);
	++p->iChanges;
}

static void pump(fixture_t* p)
{
	CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
}

static void mouse(fixture_t* p, UINT iMessage, POINT tAt)
{
	SendMessageW(p->pWindow, iMessage, iMessage == WM_LBUTTONDOWN ? MK_LBUTTON : 0,
		MAKELPARAM(tAt.x, tAt.y));
	pump(p);
	CHECK(xuiGetPointerCapture(p->pContext) == (iMessage == WM_LBUTTONDOWN ? p->pInput : NULL));
}

static void check_decoration(fixture_t* p, const xui_input_decoration_desc_t* pActionDesc,
	const xui_input_decoration_desc_t* pOtherDesc)
{
	xui_rect_t tWorld = xuiWidgetGetWorldRect(p->pInput);
	xui_rect_t tAction = xuiInputDecorationGetRect(p->pInput, p->pAction);
	xui_input_decoration_desc_t tClear = *pActionDesc;
	xui_input_decoration_desc_t tOther = *pOtherDesc;
	int iStart = -1, iEnd = -1;
	CHECK(tAction.fW > 0 && tAction.fH > 0);
	POINT tAt = {(LONG)(tWorld.fX + tAction.fX + tAction.fW / 2),
		(LONG)(tWorld.fY + tAction.fY + tAction.fH / 2)};
	tClear.iKind = XUI_INPUT_DECORATION_CLEAR;
	tClear.sText = NULL;
	tClear.onClick = clear;
	tOther.sText = "New";

	/* An unrelated update or a rejected request must not disarm the press. */
	mouse(p, WM_LBUTTONDOWN, tAt);
	CHECK(xuiInputDecorationSet(p->pInput, p->pOther, &tOther) == XUI_OK);
	CHECK(xuiInputDecorationSet(p->pInput, p->pAction, NULL) == XUI_ERROR_INVALID_ARGUMENT);
	mouse(p, WM_LBUTTONUP, tAt);
	CHECK(p->iActions == 1 && p->iClears == 0 && p->iChanges == 0);

	CHECK(xuiInputSetSelection(p->pInput, 1, 3) == XUI_OK);
	mouse(p, WM_LBUTTONDOWN, tAt);
	CHECK(xuiGetFocusWidget(p->pContext) == p->pInput);
	CHECK(xuiInputDecorationSet(p->pInput, p->pAction, &tClear) == XUI_OK);
	CHECK(xuiGetPointerCapture(p->pContext) == p->pInput);
	mouse(p, WM_LBUTTONUP, tAt);
	CHECK(xuiInputGetSelection(p->pInput, &iStart, &iEnd) == XUI_OK);
	printf("replacement release: text='%s', selection=%d:%d, action=%d, clear=%d, change=%d\n",
		xuiInputGetText(p->pInput), iStart, iEnd, p->iActions, p->iClears, p->iChanges);
	REGRESSION(strcmp(xuiInputGetText(p->pInput), "seed") == 0 && iStart == 1 && iEnd == 3);
	REGRESSION(p->iActions == 1 && p->iClears == 0 && p->iChanges == 0);
	REGRESSION(!xuiInputCanUndo(p->pInput));
	CHECK(xuiGetFocusWidget(p->pContext) == p->pInput);

	/* The replacement itself works on a new native press. */
	CHECK(xuiInputSetText(p->pInput, "seed") == XUI_OK);
	int iClears = p->iClears, iChanges = p->iChanges;
	mouse(p, WM_LBUTTONDOWN, tAt);
	mouse(p, WM_LBUTTONUP, tAt);
	CHECK(strcmp(xuiInputGetText(p->pInput), "") == 0 &&
		p->iActions == 1 && p->iClears == iClears + 1 && p->iChanges == iChanges + 1);
	CHECK(xuiInputUndo(p->pInput) == XUI_OK && strcmp(xuiInputGetText(p->pInput), "seed") == 0);
}

static int frame(void* pUser)
{
	fixture_t tFixture = {0};
	xui_widget pRoot = NULL;
	xui_test_proxy_state_t tProxy;
	xui_input_desc_t tInput = {.iSize = sizeof(tInput), .sText = "seed"};
	xui_input_decoration_desc_t tAction = {.iSize = sizeof(tAction), .iKind = XUI_INPUT_DECORATION_TEXT,
		.iVisibleMode = XUI_INPUT_DECORATION_VISIBLE_ALWAYS, .sText = "Go", .fWidth = 30,
		.onClick = action, .pUser = &tFixture};
	xui_input_decoration_desc_t tOther = tAction;
	(void)pUser;
	bRan = 1;
	tOther.sText = "Other";
	tOther.onClick = NULL;
	tFixture.pWindow = (HWND)xgePlatformNativeHandle();
	CHECK(tFixture.pWindow != NULL && IsWindow(tFixture.pWindow));
	xuiTestProxyInit(&tProxy);
	int iRet = xuiCreate(&tFixture.pContext);
	if ( iRet == XUI_OK ) iRet = xuiSetProxy(tFixture.pContext, &tProxy.tProxy);
	if ( iRet == XUI_OK ) iRet = xuiSetViewportSize(tFixture.pContext, WIDTH, HEIGHT);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(tFixture.pContext, &pRoot);
	if ( iRet == XUI_OK ) iRet = xuiSetRootWidget(tFixture.pContext, pRoot);
	if ( iRet == XUI_OK ) iRet = xuiInputCreate(tFixture.pContext, &tFixture.pInput, &tInput);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(tFixture.pInput, (xui_rect_t){24, 20, 176, 30});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, tFixture.pInput);
	if ( iRet == XUI_OK ) iRet = xuiInputDecorationAdd(tFixture.pInput, XUI_INPUT_DECORATION_SIDE_TRAILING,
		&tFixture.pAction, &tAction);
	if ( iRet == XUI_OK ) iRet = xuiInputDecorationAdd(tFixture.pInput, XUI_INPUT_DECORATION_SIDE_LEADING,
		&tFixture.pOther, &tOther);
	if ( iRet == XUI_OK ) iRet = xuiInputSetChange(tFixture.pInput, change, &tFixture);
	if ( iRet == XUI_OK ) iRet = xuiLayout(tFixture.pContext);
	CHECK(iRet == XUI_OK);
	if ( !iFailures ) {
		bSetup = 1;
		pump(&tFixture);
		check_decoration(&tFixture, &tAction, &tOther);
	}
	if ( tFixture.pContext != NULL ) xuiDestroy(tFixture.pContext);
	xgeQuit();
	return XGE_OK;
}

static DWORD WINAPI run_private(void* pUser)
{
	if ( !SetThreadDesktop((HDESK)pUser) ) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		return 2;
	}
	xge_desc_t tDesc = {.sTitle = "Input Win32 decoration", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int iRet = xgeInit(&tDesc);
	if ( iRet == XGE_OK ) {
		iRet = xgeRun(frame, NULL);
		xgeUnit();
	}
	printf("Input Win32 decoration: %d checks, %d regressions, %d other failures; frame=%d setup=%d status=%d\n",
		iChecks, iRegressions, iFailures, bRan, bSetup, iRet);
	return iRet != XGE_OK || !bSetup || iFailures ? 2 : iRegressions != 0;
}

int main(void)
{
	wchar_t sName[64];
	swprintf(sName, sizeof(sName) / sizeof(sName[0]), L"XUI-Input-Decoration-%lu", GetCurrentProcessId());
	/* Never switch the interactive desktop or inject input into its foreground window. */
	HDESK pDesktop = CreateDesktopW(sName, NULL, NULL, 0, GENERIC_ALL, NULL);
	if ( pDesktop == NULL ) {
		fprintf(stderr, "CreateDesktopW failed (%lu)\n", GetLastError());
		return 2;
	}
	HANDLE pThread = CreateThread(NULL, 0, run_private, pDesktop, 0, NULL);
	DWORD iResult = 2;
	if ( pThread == NULL || WaitForSingleObject(pThread, 30000) != WAIT_OBJECT_0 ||
	     !GetExitCodeThread(pThread, &iResult) ) {
		fprintf(stderr, "Private Win32 probe did not complete\n");
		return 2;
	}
	CloseHandle(pThread);
	/* Windows may keep an offscreen backend thread on this desktop until process exit. */
	(void)CloseDesktop(pDesktop);
	return (int)iResult;
}
