#include "xge.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 320, HEIGHT = 200 };

typedef struct accordion_fixture_t {
	HWND pWindow;
	HWND pOther;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pAccordion;
	int iSelectCount;
	int iLastIndex;
	int iLastId;
} accordion_fixture_t;

static int iChecks, iFailures, bRan;

#define CHECK(expr) do { ++iChecks; if ( !(expr) ) { ++iFailures; \
	fprintf(stderr, "Accordion Win32 keyboard line %d: %s\n", __LINE__, #expr); } } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)

static void selected(xui_widget pWidget, int iIndex, int iId, void* pUser)
{
	accordion_fixture_t* pFixture = (accordion_fixture_t*)pUser;
	CHECK(pWidget == pFixture->pAccordion);
	++pFixture->iSelectCount;
	pFixture->iLastIndex = iIndex;
	pFixture->iLastId = iId;
}

static void pump(accordion_fixture_t* pFixture)
{
	OK(xuiProxyXgePumpInput(pFixture->pContext));
	OK(xuiDispatchPendingEvents(pFixture->pContext));
}

static void key(accordion_fixture_t* pFixture, UINT iMessage, UINT iKey, unsigned iScan, unsigned iFlags)
{
	HWND pFocused = GetFocus();
	CHECK(pFocused == pFixture->pWindow);
	if ( pFocused == pFixture->pWindow )
		SendMessageW(pFocused, iMessage, iKey, (LPARAM)((iScan << 16) | iFlags));
	pump(pFixture);
}

static void tap(accordion_fixture_t* pFixture, UINT iKey, unsigned iScan)
{
	key(pFixture, WM_KEYDOWN, iKey, iScan, 1u);
	key(pFixture, WM_KEYUP, iKey, iScan, 0xc0000001u);
}

static void mouse(accordion_fixture_t* pFixture, UINT iMessage, POINT tAt)
{
	SendMessageW(pFixture->pWindow, iMessage, iMessage == WM_LBUTTONDOWN ? MK_LBUTTON : 0,
		MAKELPARAM(tAt.x, tAt.y));
	pump(pFixture);
}

static POINT center(xui_widget pWidget)
{
	xui_rect_t tRect = xuiWidgetGetWorldRect(pWidget);
	CHECK(tRect.fW > 0.0f && tRect.fH > 0.0f);
	return (POINT){(LONG)(tRect.fX + tRect.fW * 0.5f), (LONG)(tRect.fY + tRect.fH * 0.5f)};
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

static void capture_and_remove(accordion_fixture_t* pFixture)
{
	xui_context pContext = pFixture->pContext;
	xui_widget pAccordion = pFixture->pAccordion;
	xui_widget pHeader = xuiAccordionGetHeaderWidget(pAccordion, 2);
	POINT tAt = center(pHeader);
	int iCallbacks = pFixture->iSelectCount;

	for ( int iCase = 0; iCase < 3; ++iCase ) {
		mouse(pFixture, WM_LBUTTONDOWN, tAt);
		CHECK(GetCapture() == pFixture->pWindow && xuiGetPointerCapture(pContext) == pHeader);
		CHECK(xuiGetFocusWidget(pContext) == pAccordion && xuiAccordionGetActiveIndex(pAccordion) == 2);
		if ( iCase == 0 ) {
			SetFocus(pFixture->pOther);
			CHECK(GetFocus() == pFixture->pOther);
		} else if ( iCase == 1 ) {
			SetCapture(pFixture->pOther);
			CHECK(GetCapture() == pFixture->pOther && GetFocus() == pFixture->pWindow);
		} else {
			OK(xuiAccordionRemoveSection(pAccordion, 0));
			OK(xuiLayout(pContext));
			CHECK(xuiAccordionGetHeaderWidget(pAccordion, 1) == pHeader);
		}
		pump(pFixture);
		CHECK(xuiGetPointerCapture(pContext) == NULL && xuiAccordionGetActiveIndex(pAccordion) == -1);
		CHECK(xuiGetFocusWidget(pContext) == pAccordion && xuiAccordionGetSelected(pAccordion) == (iCase == 2 ? 1 : 2));
		if ( iCase == 0 ) {
			SetFocus(pFixture->pWindow);
			CHECK(GetFocus() == pFixture->pWindow);
			pump(pFixture);
		} else if ( iCase == 1 ) {
			CHECK(ReleaseCapture());
		}
		/* Even if released over the surviving header after it moves, the old press is gone. */
		tAt = center(pHeader);
		mouse(pFixture, WM_LBUTTONUP, tAt);
		CHECK(GetCapture() == NULL && pFixture->iSelectCount == iCallbacks);
		CHECK(!xuiAccordionIsExpanded(pAccordion, iCase == 2 ? 1 : 2));
	}
	tap(pFixture, VK_SPACE, 0x39u);
	CHECK(xuiAccordionIsExpanded(pAccordion, 1) && pFixture->iSelectCount == iCallbacks + 1);
	CHECK(pFixture->iLastIndex == 1 && pFixture->iLastId == 33);
}

typedef struct clear_fixture_t {
	xui_widget pAccordion;
	xui_widget pRedirect;
	int iBlurCount;
} clear_fixture_t;

static int repopulate_on_blur(xui_widget pChild, const xui_event_t* pEvent, void* pUser)
{
	clear_fixture_t* pClear = (clear_fixture_t*)pUser;
	if ( pEvent->pTarget != pChild ) return XUI_OK;
	++pClear->iBlurCount;
	OK(xuiAccordionAddSection(pClear->pAccordion, "Replacement", 44, 0, NULL));
	if ( pClear->pRedirect != NULL )
		OK(xuiSetFocusWidget(xuiWidgetGetContext(pChild), pClear->pRedirect));
	return XUI_OK;
}

static void focus_after_clear(accordion_fixture_t* pFixture, clear_fixture_t* pClear)
{
	xui_context pContext = pFixture->pContext;
	xui_widget pAccordion = pFixture->pAccordion;
	xui_widget pRedirect = pClear->pRedirect;
	xui_widget pChild = NULL;
	pClear->pAccordion = pAccordion;
	int iRet = xuiAccordionSetExpanded(pAccordion, 1, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(pContext, &pChild);
	if ( iRet == XUI_OK ) iRet = xuiAccordionAddSectionChild(pAccordion, 1, pChild);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pChild, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPreferredSize(pChild, (xui_vec2_t){0, 20});
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pChild, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pChild, 1);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	CHECK(iRet == XUI_OK);
	if ( iRet != XUI_OK ) return;

	POINT tAt = center(pChild);
	mouse(pFixture, WM_LBUTTONDOWN, tAt);
	mouse(pFixture, WM_LBUTTONUP, tAt);
	CHECK(GetFocus() == pFixture->pWindow && xuiGetFocusWidget(pContext) == pChild);
	OK(xuiWidgetSetEventHandler(pChild, XUI_EVENT_BLUR, repopulate_on_blur, pClear));
	int iCallbacks = pFixture->iSelectCount;
	OK(xuiAccordionClear(pAccordion));
	CHECK(pClear->iBlurCount == 1 && xuiAccordionGetSectionCount(pAccordion) == 1);
	CHECK(xuiAccordionGetSectionId(pAccordion, 0) == 44 && xuiAccordionGetActiveIndex(pAccordion) == -1);
	CHECK(GetFocus() == pFixture->pWindow && xuiGetFocusWidget(pContext) == (pRedirect != NULL ? pRedirect : pAccordion));
	CHECK(pFixture->iSelectCount == iCallbacks);
	/* The focused header is selected when the queued XUI focus event is dispatched. */
	OK(xuiDispatchPendingEvents(pContext));
	if ( pRedirect == NULL ) CHECK(xuiAccordionGetSelected(pAccordion) == 0);
	tap(pFixture, VK_RETURN, 0x1cu);
	CHECK(xuiAccordionIsExpanded(pAccordion, 0) == (pRedirect == NULL));
	CHECK(pFixture->iSelectCount == iCallbacks + (pRedirect == NULL));
	if ( pRedirect == NULL ) CHECK(pFixture->iLastIndex == 0 && pFixture->iLastId == 44);
	OK(xuiAccordionAddSection(pAccordion, "Next", 55, 0, NULL));
}

static void viewport_edges(accordion_fixture_t* pFixture)
{
	xui_context pContext = pFixture->pContext;
	xui_widget pAccordion = pFixture->pAccordion;
	xui_widget pView = NULL;
	int iCallbacks = pFixture->iSelectCount;
	int iRet = xuiAccordionClear(pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiScrollViewCreate(pContext, &pView, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pFixture->pRoot, pView);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pView, (xui_rect_t){25, 25, 146, 79});
	if ( iRet == XUI_OK ) iRet = xuiScrollViewSetScrollbarPolicy(pView, XUI_SCROLLBAR_POLICY_HIDDEN, XUI_SCROLLBAR_POLICY_HIDDEN);
	if ( iRet == XUI_OK ) iRet = xuiScrollViewSetContentSize(pView, 220, 250);
	if ( iRet == XUI_OK ) iRet = xuiWidgetRemoveFromParent(pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(xuiScrollViewGetContentWidget(pView), pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pAccordion, (xui_rect_t){-12, 0, 210, 180});
	for (int i = 0; i < 4 && iRet == XUI_OK; ++i)
		iRet = xuiAccordionAddSection(pAccordion, "Clipped header", 60 + i, 0, NULL);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	CHECK(iRet == XUI_OK);
	if ( iRet != XUI_OK ) return;

	/* Derive the probes from the actual clip; both pixels must be inside raw header bounds. */
	xui_widget pHeader = xuiAccordionGetHeaderWidget(pAccordion, 2);
	xui_rect_t tHeader = xuiWidgetGetWorldRect(pHeader);
	xui_rect_t tView = xuiWidgetGetWorldRect(xuiScrollViewGetViewportWidget(pView));
	POINT tInside = {(LONG)(tView.fX + tView.fW - 1), (LONG)(tView.fY + tView.fH - 1)};
	POINT tOutside[] = {{tInside.x + 1, tInside.y}, {tInside.x, tInside.y + 1}};
	CHECK(tHeader.fX <= tInside.x && tHeader.fX + tHeader.fW > tInside.x + 1 &&
		tHeader.fY <= tInside.y && tHeader.fY + tHeader.fH > tInside.y + 1);
	for ( int iAxis = 0; iAxis < 2; ++iAxis ) {
		mouse(pFixture, WM_LBUTTONDOWN, tOutside[iAxis]);
		CHECK(xuiAccordionGetActiveIndex(pAccordion) == -1 && xuiGetPointerCapture(pContext) != pHeader);
		mouse(pFixture, WM_LBUTTONUP, tOutside[iAxis]);
		mouse(pFixture, WM_LBUTTONDOWN, tInside);
		CHECK(GetCapture() == pFixture->pWindow && xuiGetPointerCapture(pContext) == pHeader);
		mouse(pFixture, WM_LBUTTONUP, tOutside[iAxis]);
		CHECK(!xuiAccordionIsExpanded(pAccordion, 2) && pFixture->iSelectCount == iCallbacks);
		CHECK(xuiGetPointerCapture(pContext) == NULL && xuiAccordionGetActiveIndex(pAccordion) == -1);
	}
	mouse(pFixture, WM_LBUTTONDOWN, tInside);
	mouse(pFixture, WM_LBUTTONUP, tInside);
	CHECK(xuiAccordionIsExpanded(pAccordion, 2) && pFixture->iSelectCount == iCallbacks + 1);
	CHECK(pFixture->iLastIndex == 2 && pFixture->iLastId == 62);
	tap(pFixture, VK_END, 0x14fu);
	OK(xuiUpdate(pContext, 0.0f));
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	OK(xuiWidgetGetAccessibleNode(pAccordion, 4, &tNode));
	CHECK(xuiAccordionGetSelected(pAccordion) == 3 && (tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	CHECK(tNode.tBounds.fX >= tView.fX && tNode.tBounds.fX + tNode.tBounds.fW <= tView.fX + tView.fW &&
		tNode.tBounds.fY >= tView.fY && tNode.tBounds.fY + tNode.tBounds.fH <= tView.fY + tView.fH &&
		tNode.tBounds.fW > 0 && tNode.tBounds.fH == xuiAccordionGetHeaderRect(pAccordion, 3).fH);
}

static int frame(void* pUser)
{
	static const xui_accordion_section_desc_t arrSections[] = {
		{.sTitle = "First", .iId = 11}, {.sTitle = "Second", .iId = 22}, {.sTitle = "Third", .iId = 33}
	};
	xui_accordion_desc_t tDesc = {.iSize = sizeof(tDesc), .arrSections = arrSections, .iSectionCount = 3};
	xui_test_proxy_state_t tProxy;
	xui_widget pRedirect = NULL;
	accordion_fixture_t tFixture = {0};
	clear_fixture_t arrClear[2] = {0};
	int iRet;
	(void)pUser;
	bRan = 1;
	tFixture.pWindow = (HWND)xgePlatformNativeHandle();
	CHECK(tFixture.pWindow != NULL && IsWindow(tFixture.pWindow));
	if ( iFailures != 0 ) goto done;
	tFixture.pOther = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
		WIDTH - 20, HEIGHT - 20, 20, 20, tFixture.pWindow, NULL, NULL, NULL);
	CHECK(tFixture.pOther != NULL);
	if ( iFailures != 0 ) goto done;
	SetFocus(tFixture.pOther);
	CHECK(GetFocus() == tFixture.pOther);
	SetFocus(tFixture.pWindow);
	CHECK(GetFocus() == tFixture.pWindow);
	if ( iFailures != 0 ) goto done;
	xuiTestProxyInit(&tProxy);
	iRet = xuiCreate(&tFixture.pContext);
	if ( iRet == XUI_OK ) iRet = xuiSetProxy(tFixture.pContext, &tProxy.tProxy);
	if ( iRet == XUI_OK ) iRet = xuiSetViewportSize(tFixture.pContext, WIDTH, HEIGHT);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(tFixture.pContext, &tFixture.pRoot);
	if ( iRet == XUI_OK ) iRet = xuiSetRootWidget(tFixture.pContext, tFixture.pRoot);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayoutType(tFixture.pRoot, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiAccordionCreate(tFixture.pContext, &tFixture.pAccordion, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(tFixture.pAccordion, (xui_rect_t){0, 0, WIDTH, HEIGHT});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(tFixture.pRoot, tFixture.pAccordion);
	if ( iRet == XUI_OK ) iRet = xuiLayout(tFixture.pContext);
	if ( iRet == XUI_OK ) iRet = xuiProxyXgePumpInput(tFixture.pContext);
	if ( iRet == XUI_OK ) iRet = xuiAccordionSetSelect(tFixture.pAccordion, selected, &tFixture);
	CHECK(iRet == XUI_OK);
	CHECK(xuiGetFocusWidget(tFixture.pContext) == NULL);
	if ( iFailures != 0 ) goto done;
	tap(&tFixture, VK_TAB, 0x0fu);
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
	capture_and_remove(&tFixture);
	iRet = xuiWidgetCreate(tFixture.pContext, &pRedirect);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(tFixture.pRoot, pRedirect);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pRedirect, (xui_rect_t){250, 120, 30, 20});
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pRedirect, 1);
	OK(iRet);
	if ( iRet == XUI_OK ) {
		arrClear[1].pRedirect = pRedirect;
		focus_after_clear(&tFixture, &arrClear[0]);
		focus_after_clear(&tFixture, &arrClear[1]);
		viewport_edges(&tFixture);
	}

done:
	if ( tFixture.pContext != NULL ) xuiDestroy(tFixture.pContext);
	if ( tFixture.pOther != NULL ) DestroyWindow(tFixture.pOther);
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
