#include "xui_test_proxy.h"
#include "xrt.h"

#include <stdio.h>

typedef struct caption_t {
	const char* sName;
	int iPart;
	int (*setShow)(xui_widget, int);
	int (*getShow)(xui_widget);
	xui_widget (*getButton)(xui_widget);
} caption_t;

static void on_close(xui_widget pWidget, void* pUser)
{
	(void)pWidget;
	++*(int*)pUser;
}

static int pointer(xui_context pContext, float fX, float fY, int bDown)
{
	int iRet = bDown ? xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
		xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	return iRet == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK;
}

static int state_matches(xui_widget pWindow, const caption_t* pCaption, int iCloses, int bActivated)
{
	int bClosed = bActivated && pCaption->iPart == XUI_WINDOW_PART_CLOSE;
	return xuiWindowIsOpen(pWindow) == !bClosed && iCloses == bClosed &&
		xuiWindowIsCollapsed(pWindow) == (bActivated && pCaption->iPart == XUI_WINDOW_PART_COLLAPSE) &&
		xuiWindowIsMaximized(pWindow) == (bActivated && pCaption->iPart == XUI_WINDOW_PART_MAXIMIZE);
}

static int test_caption(const caption_t* pCaption, int bReject)
{
	xui_context pContext = NULL;
	xui_test_proxy_state_t tProxy;
	xui_widget pRoot, pWindow, pButton;
	xallocationbudget* pBudget = NULL;
	xallocationbudgetinfo tInfo = {.Size = sizeof(tInfo)};
	xallocationscope tScope = {0};
	int iCloses = 0, iRet, iResult = 0;
	const char* sMode = bReject ? "reject hide" : "accept hide";

#define REQUIRE(b, message) do { if ( !(b) ) { \
	printf("%s %s fixture failure: %s\n", pCaption->sName, sMode, message); iResult = 1; goto cleanup; \
} } while (0)
#define CHECK(b, message) do { if ( !(b) ) { \
	printf("%s %s mismatch: %s\n", pCaption->sName, sMode, message); iResult = 2; \
} } while (0)
	xuiTestProxyInit(&tProxy);
	REQUIRE(xuiCreate(&pContext) == XUI_OK && xuiSetProxy(pContext, &tProxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(pContext, 640, 480) == XUI_OK && xuiWidgetCreate(pContext, &pRoot) == XUI_OK &&
		xuiSetRootWidget(pContext, pRoot) == XUI_OK && xuiWindowCreate(pContext, &pWindow, NULL) == XUI_OK &&
		xuiWidgetSetRect(pWindow, (xui_rect_t){60, 60, 300, 200}) == XUI_OK &&
		xuiWindowSetClose(pWindow, on_close, &iCloses) == XUI_OK && pCaption->setShow(pWindow, 1) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && state_matches(pWindow, pCaption, iCloses, 0), "open Window");
	pButton = pCaption->getButton(pWindow);
	REQUIRE(pButton != NULL && xuiWidgetGetEffectiveVisible(pButton), "visible caption button");
	xui_rect_t tButton = xuiWidgetGetWorldRect(pButton);
	float fX = tButton.fX + tButton.fW / 2, fY = tButton.fY + tButton.fH / 2;
	REQUIRE(tButton.fW > 0 && tButton.fH > 0 && pointer(pContext, fX, fY, 1) &&
		xuiGetPointerCapture(pContext) == pButton && xuiWindowGetActivePart(pWindow) == pCaption->iPart,
		"caption press acquires capture");
	CHECK(pCaption->setShow(pWindow, 1) == XUI_OK && xuiGetPointerCapture(pContext) == pButton &&
		xuiWindowGetActivePart(pWindow) == pCaption->iPart, "no-op preserves press");

	if ( bReject ) {
		/* Exhaust inline damage slots with rectangles outside the Window. */
		xuiClearDamage(pContext);
		for ( int i = 0; i < 8; ++i ) {
			REQUIRE(xuiInvalidateRect(pContext, (xui_rect_i_t){600, 400 + 4 * i, 1, 1}) == XUI_OK,
				"fill damage list");
		}
		REQUIRE(xuiGetDamageRects(pContext, NULL, 0) == 8 && xrtAllocationBudgetCreate(1, &pBudget) &&
			xrtAllocationBudgetEnter(pBudget, &tScope), "enter damage allocation quota");
	}
	iRet = pCaption->setShow(pWindow, 0);
	REQUIRE(!bReject || xrtAllocationBudgetLeave(&tScope), "leave damage allocation quota");
	REQUIRE(!bReject || xrtAllocationBudgetInfo(pBudget, &tInfo), "read damage allocation quota");
	printf("%s %s: status=%d rejects=%llu show=%d capture=%d active=%d\n", pCaption->sName, sMode,
		iRet, (unsigned long long)tInfo.Rejections, pCaption->getShow(pWindow),
		xuiGetPointerCapture(pContext) == pButton, xuiWindowGetActivePart(pWindow));
	REQUIRE(!bReject || (iRet == XUI_ERROR_OUT_OF_MEMORY && tInfo.Rejections > 0 &&
		xuiGetDamageRects(pContext, NULL, 0) == 8), "actual damage allocation failed");
	CHECK(iRet == (bReject ? XUI_ERROR_OUT_OF_MEMORY : XUI_OK) && pCaption->getShow(pWindow) == bReject &&
		xuiGetPointerCapture(pContext) == (bReject ? pButton : NULL) &&
		xuiWindowGetActivePart(pWindow) == (bReject ? pCaption->iPart : XUI_WINDOW_PART_NONE) &&
		state_matches(pWindow, pCaption, iCloses, 0), "hide and capture state agree with return status");
	REQUIRE(xuiLayout(pContext) == XUI_OK, "lay out after hide request");
	CHECK(xuiWidgetGetEffectiveVisible(pButton) == bReject, "caption visibility agrees with return status");
	REQUIRE(pointer(pContext, fX, fY, 0), "release original press");
	printf("%s %s release: open=%d collapsed=%d maximized=%d closes=%d captureCleared=%d active=%d\n",
		pCaption->sName, sMode, xuiWindowIsOpen(pWindow), xuiWindowIsCollapsed(pWindow),
		xuiWindowIsMaximized(pWindow), iCloses, xuiGetPointerCapture(pContext) == NULL, xuiWindowGetActivePart(pWindow));
	CHECK(state_matches(pWindow, pCaption, iCloses, bReject) && xuiGetPointerCapture(pContext) == NULL &&
		xuiWindowGetActivePart(pWindow) == XUI_WINDOW_PART_NONE, "only a rejected hide lets the held release activate");

	if ( !bReject ) {
		REQUIRE(pCaption->setShow(pWindow, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
			xuiWidgetGetEffectiveVisible(pButton), "show caption button again");
		tButton = xuiWidgetGetWorldRect(pButton);
		fX = tButton.fX + tButton.fW / 2;
		fY = tButton.fY + tButton.fH / 2;
		REQUIRE(pointer(pContext, fX, fY, 1) && xuiGetPointerCapture(pContext) == pButton &&
			pointer(pContext, fX, fY, 0), "fresh caption click");
		CHECK(state_matches(pWindow, pCaption, iCloses, 1) && xuiGetPointerCapture(pContext) == NULL &&
			xuiWindowGetActivePart(pWindow) == XUI_WINDOW_PART_NONE, "reshown button activates normally");
		if ( pCaption->iPart == XUI_WINDOW_PART_CLOSE ) {
			CHECK(xuiWindowSetOpen(pWindow, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
				xuiWindowIsOpen(pWindow) && xuiWidgetGetEffectiveVisible(pButton) && iCloses == 1 &&
				xuiGetPointerCapture(pContext) == NULL, "Window reopens without stale capture or another close callback");
		}
	}

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pBudget != NULL ) xrtAllocationBudgetFree(pBudget);
	return iResult;
#undef CHECK
#undef REQUIRE
}

int main(void)
{
	const caption_t atButtons[] = {
		{"Collapse", XUI_WINDOW_PART_COLLAPSE, xuiWindowSetShowCollapse, xuiWindowGetShowCollapse, xuiWindowGetCollapseButtonWidget},
		{"Maximize", XUI_WINDOW_PART_MAXIMIZE, xuiWindowSetShowMaximize, xuiWindowGetShowMaximize, xuiWindowGetMaximizeButtonWidget},
		{"Close", XUI_WINDOW_PART_CLOSE, xuiWindowSetShowClose, xuiWindowGetShowClose, xuiWindowGetCloseButtonWidget},
	};
	int iResult = 0;
	for ( size_t i = 0; i < sizeof(atButtons) / sizeof(atButtons[0]); ++i ) {
		for ( int bReject = 0; bReject <= 1; ++bReject ) {
			int iCase = test_caption(&atButtons[i], bReject);
			if ( iCase == 1 ) return iCase;
			if ( iCase != 0 ) iResult = iCase;
		}
	}
	return iResult;
}
