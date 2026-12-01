#include "xge.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 320, HEIGHT = 200 };

typedef struct accordion_fixture_t {
	HWND pWindow;
	xui_context pContext;
	xui_widget pAccordion;
	int iSelectCount;
	int iLastIndex;
	int iLastId;
} accordion_fixture_t;

static int iChecks, iFailures, bRan;

#define CHECK(expr) do { ++iChecks; if ( !(expr) ) { ++iFailures; \
	fprintf(stderr, "Accordion Win32 keyboard line %d: %s\n", __LINE__, #expr); } } while (0)

static void selected(xui_widget pWidget, int iIndex, int iId, void* pUser)
{
	accordion_fixture_t* pFixture = (accordion_fixture_t*)pUser;
	CHECK(pWidget == pFixture->pAccordion);
	++pFixture->iSelectCount;
	pFixture->iLastIndex = iIndex;
	pFixture->iLastId = iId;
}

static void key(accordion_fixture_t* pFixture, UINT iMessage, UINT iKey, unsigned iScan, unsigned iFlags)
{
	SendMessageW(pFixture->pWindow, iMessage, iKey, (LPARAM)((iScan << 16) | iFlags));
	CHECK(xuiProxyXgePumpInput(pFixture->pContext) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pFixture->pContext) == XUI_OK);
}

static void activation(accordion_fixture_t* pFixture, UINT iKey, unsigned iScan)
{
	int iCallbacks = pFixture->iSelectCount;
	int iChanges = xuiAccordionGetChangeCount(pFixture->pAccordion);
	CHECK(!xuiAccordionIsExpanded(pFixture->pAccordion, 0));
	key(pFixture, WM_KEYDOWN, iKey, iScan, 1u);
	CHECK(xuiAccordionIsExpanded(pFixture->pAccordion, 0));
	CHECK(pFixture->iSelectCount == iCallbacks + 1 && pFixture->iLastIndex == 0 && pFixture->iLastId == 11);
	key(pFixture, WM_KEYDOWN, iKey, iScan, 0x40000001u);
	CHECK(xuiAccordionIsExpanded(pFixture->pAccordion, 0));
	key(pFixture, WM_KEYDOWN, iKey, iScan, 0x40000003u);
	key(pFixture, WM_KEYUP, iKey, iScan, 0xc0000001u);
	CHECK(xuiAccordionIsExpanded(pFixture->pAccordion, 0) && pFixture->iSelectCount == iCallbacks + 1);
	CHECK(xuiAccordionGetChangeCount(pFixture->pAccordion) == iChanges + 1);
	key(pFixture, WM_KEYDOWN, iKey, iScan, 1u);
	key(pFixture, WM_KEYUP, iKey, iScan, 0xc0000001u);
	CHECK(!xuiAccordionIsExpanded(pFixture->pAccordion, 0) && pFixture->iSelectCount == iCallbacks + 2);
	CHECK(xuiAccordionGetChangeCount(pFixture->pAccordion) == iChanges + 2);
}

static int frame(void* pUser)
{
	static const xui_accordion_section_desc_t arrSections[] = {
		{.sTitle = "First", .iId = 11}, {.sTitle = "Second", .iId = 22}, {.sTitle = "Third", .iId = 33}
	};
	xui_accordion_desc_t tDesc = {.iSize = sizeof(tDesc), .arrSections = arrSections, .iSectionCount = 3};
	xui_test_proxy_state_t tProxy;
	xui_widget pRoot = NULL;
	accordion_fixture_t tFixture = {0};
	int iRet;
	(void)pUser;
	bRan = 1;
	tFixture.pWindow = (HWND)xgePlatformNativeHandle();
	CHECK(tFixture.pWindow != NULL && IsWindow(tFixture.pWindow));
	if ( iFailures != 0 ) goto done;
	xuiTestProxyInit(&tProxy);
	iRet = xuiCreate(&tFixture.pContext);
	if ( iRet == XUI_OK ) iRet = xuiSetProxy(tFixture.pContext, &tProxy.tProxy);
	if ( iRet == XUI_OK ) iRet = xuiSetViewportSize(tFixture.pContext, WIDTH, HEIGHT);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(tFixture.pContext, &pRoot);
	if ( iRet == XUI_OK ) iRet = xuiSetRootWidget(tFixture.pContext, pRoot);
	if ( iRet == XUI_OK ) iRet = xuiAccordionCreate(tFixture.pContext, &tFixture.pAccordion, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(tFixture.pAccordion, (xui_rect_t){0, 0, WIDTH, HEIGHT});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, tFixture.pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiLayout(tFixture.pContext);
	if ( iRet == XUI_OK ) iRet = xuiProxyXgePumpInput(tFixture.pContext);
	if ( iRet == XUI_OK ) iRet = xuiSetFocusWidget(tFixture.pContext, tFixture.pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(tFixture.pContext);
	if ( iRet == XUI_OK ) iRet = xuiAccordionSetSelect(tFixture.pAccordion, selected, &tFixture);
	CHECK(iRet == XUI_OK);
	CHECK(xuiGetFocusWidget(tFixture.pContext) == tFixture.pAccordion);
	CHECK(xuiAccordionGetSelected(tFixture.pAccordion) == 0);
	if ( iFailures != 0 ) goto done;

	activation(&tFixture, VK_SPACE, 0x39u);
	activation(&tFixture, VK_RETURN, 0x1cu);

	/* Held navigation still moves on each message; it must not activate a header. */
	int iCallbacks = tFixture.iSelectCount;
	key(&tFixture, WM_KEYDOWN, VK_DOWN, 0x150u, 1u);
	CHECK(xuiAccordionGetSelected(tFixture.pAccordion) == 1);
	key(&tFixture, WM_KEYDOWN, VK_DOWN, 0x150u, 0x40000001u);
	CHECK(xuiAccordionGetSelected(tFixture.pAccordion) == 2 && tFixture.iSelectCount == iCallbacks);
	key(&tFixture, WM_KEYUP, VK_DOWN, 0x150u, 0xc0000001u);

done:
	if ( tFixture.pContext != NULL ) xuiDestroy(tFixture.pContext);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	wchar_t sName[64];
	HDESK pOriginal = GetThreadDesktop(GetCurrentThreadId());
	swprintf(sName, sizeof(sName) / sizeof(sName[0]), L"XUI-Accordion-Audit-%lu", GetCurrentProcessId());
	HDESK pDesktop = CreateDesktopW(sName, NULL, NULL, 0, GENERIC_ALL, NULL);
	if ( pDesktop == NULL || !SetThreadDesktop(pDesktop) ) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if ( pDesktop != NULL ) CloseDesktop(pDesktop);
		return 2;
	}
	xge_desc_t tDesc = {.sTitle = "Accordion Win32 keyboard", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int iRet = xgeInit(&tDesc);
	if ( iRet == XGE_OK ) {
		iRet = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(pOriginal);
	CloseDesktop(pDesktop);
	printf("Accordion Win32 keyboard: %d checks, %d failures; frame=%d status=%d\n", iChecks, iFailures, bRan, iRet);
	return iRet != XGE_OK || !bRan ? 2 : iFailures != 0;
}
