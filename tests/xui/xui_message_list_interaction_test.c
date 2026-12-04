#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { WIDTH = 400, HEIGHT = 240, ROWS = 8192 };

typedef struct message_audit_t {
	xui_test_proxy_state_t tProxy;
	xui_context pContext;
	xui_widget pHost, pList;
	xui_surface pTarget;
	xui_font pFont;
	xui_rect_t tContent, tRenderClip;
	int iHotkeys, iWheelEvents, iWheelBubbles, bWheelReenter, iWheelStatus;
	int iRendered, iFirstRendered, bSawClip, bTryScroll, arrScrollStatus[4], bRenderError;
} message_audit_t;

#define CHECK(expr) do { \
	if ( !(expr) ) { printf("FAIL line %d: %s\n", __LINE__, #expr); iFailures++; } \
} while (0)
#define REQUIRE(expr) do { \
	if ( !(expr) ) { printf("FAIL fixture line %d: %s\n", __LINE__, #expr); iFailures++; goto cleanup; } \
} while (0)

static int hotkey(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	message_audit_t* pAudit = pUser;
	(void)pWidget;
	if ( pEvent->iType == XUI_EVENT_HOTKEY ) pAudit->iHotkeys++;
	return XUI_EVENT_DISPATCH_STOP;
}

static int parentWheel(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	message_audit_t* pAudit = pUser;
	(void)pWidget;
	if ( pEvent->iPhase == XUI_EVENT_PHASE_BUBBLE ) pAudit->iWheelBubbles++;
	return XUI_OK;
}

static void messageEvent(xui_widget pWidget, const xui_message_list_event_t* pEvent, void* pUser)
{
	message_audit_t* pAudit = pUser;
	if ( pEvent->iEvent != XUI_MESSAGE_EVENT_SCROLL ) return;
	pAudit->iWheelEvents++;
	if ( pAudit->bWheelReenter ) pAudit->iWheelStatus = xuiMessageListSetScroll(pWidget, 0);
}

static int renderRow(xui_widget pWidget, int iIndex, const xui_message_node_t* pNode,
	xui_draw_context pDraw, xui_rect_t tRect, int iState, void* pUser)
{
	message_audit_t* pAudit = pUser;
	(void)pNode;
	(void)tRect;
	(void)iState;
	if ( pAudit->iRendered++ == 0 ) {
		pAudit->iFirstRendered = iIndex;
		pAudit->tProxy.tProxy.drawClipGet(&pAudit->tProxy.tProxy, pDraw,
			&pAudit->tRenderClip, &pAudit->bSawClip);
		if ( pAudit->bTryScroll ) {
			pAudit->arrScrollStatus[0] = xuiMessageListSetScroll(pWidget, 20);
			pAudit->arrScrollStatus[1] = xuiMessageListScrollBy(pWidget, 40);
			pAudit->arrScrollStatus[2] = xuiMessageListEnsureVisible(pWidget, 0);
			pAudit->arrScrollStatus[3] = xuiMessageListScrollToEnd(pWidget);
		}
	}
	return pAudit->bRenderError ? XUI_ERROR_CALLBACK_FAILED : 1;
}

static int sameRect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static int render(message_audit_t* pAudit)
{
	xui_rect_i_t tDirty = {0, 0, WIDTH, HEIGHT};
	pAudit->iRendered = 0;
	return xuiRender(pAudit->pContext, pAudit->pTarget, &tDirty, 1);
}

static int wheel(message_audit_t* pAudit, float fDelta)
{
	int iStatus = xuiInputPointerWheel(pAudit->pContext, 40, 55, 0, fDelta, 0);
	return iStatus == XUI_OK ? xuiDispatchPendingEvents(pAudit->pContext) : iStatus;
}

int main(void)
{
	static const struct { int iClipped, iKey, iStart, iExpected; } arrPageCases[] = {
		{1, XUI_KEY_PAGE_DOWN, 0, 1}, {1, XUI_KEY_PAGE_UP, 2, 1},
		{0, XUI_KEY_PAGE_DOWN, 0, 2}, {0, XUI_KEY_PAGE_UP, 2, 0},
	};
	static message_audit_t tAudit;
	xui_widget pRoot;
	xui_message_list_desc_t tDesc = {.iSize = sizeof(tDesc)};
	xui_message_node_t* arrNodes = calloc(ROWS, sizeof(*arrNodes));
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	xui_rect_t tWorld, tRow, tIncomingClip, tRestoredClip;
	xui_draw_context pDraw = NULL;
	xui_widget_cache_render_proc onCacheRender = NULL;
	void* pCacheUser = NULL;
	uint32_t iResult;
	float fRowY, fMiddle;
	clock_t iStart;
	int iFailures = 0, i, iVisible = 0, iEnumerated = 0, bRestored;

	xuiTestProxyInit(&tAudit.tProxy);
	REQUIRE(arrNodes != NULL);
	for ( i = 0; i < ROWS; ++i ) {
		arrNodes[i].iSize = sizeof(arrNodes[i]);
		arrNodes[i].iType = XUI_MESSAGE_NODE_OTHER;
		arrNodes[i].sText = "message body";
	}
	REQUIRE(xuiCreate(&tAudit.pContext) == XUI_OK &&
		xuiSetProxy(tAudit.pContext, &tAudit.tProxy.tProxy) == XUI_OK &&
		tAudit.tProxy.tProxy.fontLoadMemory(&tAudit.tProxy.tProxy, &tAudit.pFont, NULL, 0, 16, 0) == XUI_OK &&
		xuiSetDefaultFont(tAudit.pContext, tAudit.pFont) == XUI_OK &&
		xuiInputViewport(tAudit.pContext, WIDTH, HEIGHT) == XUI_OK &&
		xuiWidgetCreate(tAudit.pContext, &pRoot) == XUI_OK && xuiSetRootWidget(tAudit.pContext, pRoot) == XUI_OK &&
		xuiWidgetCreate(tAudit.pContext, &tAudit.pHost) == XUI_OK &&
		xuiWidgetAddChild(pRoot, tAudit.pHost) == XUI_OK &&
		xuiWidgetSetRect(tAudit.pHost, (xui_rect_t){10, 10, 210, 95}) == XUI_OK &&
		xuiWidgetSetOverflow(tAudit.pHost, XUI_OVERFLOW_CLIP) == XUI_OK &&
		xuiMessageListCreate(tAudit.pContext, &tAudit.pList, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(tAudit.pHost, tAudit.pList) == XUI_OK &&
		xuiWidgetSetRect(tAudit.pList, (xui_rect_t){10, 10, 330, 175}) == XUI_OK &&
		xuiWidgetSetPadding(tAudit.pList, (xui_thickness_t){9, 13, 11, 15}) == XUI_OK &&
		xuiMessageListSetNodes(tAudit.pList, arrNodes, ROWS) == XUI_OK &&
		xuiLayout(tAudit.pContext) == XUI_OK);
	tAudit.tContent = xuiWidgetGetContentRect(tAudit.pList);
	tWorld = xuiWidgetGetWorldRect(tAudit.pList);
	tRow = xuiMessageListGetNodeRect(tAudit.pList, 0);
	fRowY = tWorld.fY + tAudit.tContent.fY + tRow.fY + 2;
	REQUIRE(tAudit.tContent.fX > 0 && fRowY < 105 && tRow.fW > 220);
	CHECK(xuiMessageListGetNodeAt(tAudit.pList, 219, fRowY) == 0);
	CHECK(xuiMessageListGetNodeAt(tAudit.pList, 220, fRowY) == -1);
	CHECK(xuiMessageListGetNodeAt(tAudit.pList, tWorld.fX + 1, fRowY) == -1);
	CHECK(xuiWidgetGetAccessibleNode(tAudit.pList, 1, &tNode) == XUI_OK &&
		!(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && tNode.tBounds.fX + tNode.tBounds.fW == 220);
	tRow = xuiMessageListGetNodeRect(tAudit.pList, 1);
	REQUIRE(tRow.fY < tAudit.tContent.fH &&
		xuiWidgetSetRect(tAudit.pHost, (xui_rect_t){10, 10, 210, tWorld.fY + tAudit.tContent.fY + tRow.fY - 11}) == XUI_OK &&
		xuiLayout(tAudit.pContext) == XUI_OK);
	CHECK(xuiWidgetGetAccessibleNode(tAudit.pList, 2, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && tNode.tBounds.fH == 0);
	REQUIRE(xuiWidgetSetRect(tAudit.pHost, (xui_rect_t){10, 10, 210, 95}) == XUI_OK &&
		xuiLayout(tAudit.pContext) == XUI_OK);

	REQUIRE(xuiHotKeyRegister(tAudit.pContext, pRoot, 'C', XUI_MOD_CTRL, hotkey, &tAudit) == XUI_OK &&
		xuiHotKeyRegister(tAudit.pContext, pRoot, 'C', XUI_MOD_CTRL | XUI_MOD_ALT, hotkey, &tAudit) == XUI_OK &&
		xuiHotKeyRegister(tAudit.pContext, pRoot, XUI_KEY_END, XUI_MOD_SUPER, hotkey, &tAudit) == XUI_OK &&
		xuiSetFocusWidget(tAudit.pContext, tAudit.pList) == XUI_OK);
	CHECK(xuiInputKeyDownEx(tAudit.pContext, 'C', XUI_MOD_CTRL, &iResult) == XUI_OK &&
		tAudit.iHotkeys == 1 && (iResult & XUI_INPUT_RESULT_HOTKEY));
	REQUIRE(xuiWidgetGetAccessibleNode(tAudit.pList, 1, &tNode) == XUI_OK &&
		xuiWidgetPerformAccessibleSelection(tAudit.pList, tNode.iId, 0, 7) == XUI_OK);
	tAudit.iHotkeys = 0;
	CHECK(xuiInputKeyDownEx(tAudit.pContext, 'C', XUI_MOD_CTRL, &iResult) == XUI_OK &&
		(iResult & XUI_INPUT_RESULT_CONSUMED) && tAudit.iHotkeys == 0 &&
		strcmp(xuiTestProxyGetClipboardText(&tAudit.tProxy), "message") == 0);
	CHECK(xuiInputKeyDownEx(tAudit.pContext, 'C', XUI_MOD_CTRL | XUI_MOD_ALT, &iResult) == XUI_OK &&
		tAudit.iHotkeys == 1 && (iResult & XUI_INPUT_RESULT_HOTKEY));
	CHECK(xuiInputKeyDownEx(tAudit.pContext, XUI_KEY_END, XUI_MOD_SUPER, &iResult) == XUI_OK &&
		tAudit.iHotkeys == 2 && (iResult & XUI_INPUT_RESULT_HOTKEY) && xuiMessageListGetSelected(tAudit.pList) == 0);
	CHECK(xuiInputKeyDownEx(tAudit.pContext, XUI_KEY_END, 0, &iResult) == XUI_OK &&
		(iResult & XUI_INPUT_RESULT_CONSUMED) && xuiMessageListGetSelected(tAudit.pList) == ROWS - 1);

	for ( size_t j = 0; j < sizeof(arrPageCases) / sizeof(arrPageCases[0]); ++j ) {
		int iKey = arrPageCases[j].iKey;
		int iStartRow = arrPageCases[j].iStart;
		int iSelected;
		xui_rect_t tStart = xuiMessageListGetNodeRect(tAudit.pList, iStartRow);
		REQUIRE(xuiWidgetSetOverflow(tAudit.pHost,
			arrPageCases[j].iClipped ? XUI_OVERFLOW_CLIP : XUI_OVERFLOW_VISIBLE) == XUI_OK &&
			xuiLayout(tAudit.pContext) == XUI_OK &&
			xuiMessageListSetSelected(tAudit.pList, iStartRow) == XUI_OK &&
			xuiMessageListSetScroll(tAudit.pList, tStart.fY) == XUI_OK);
		CHECK(xuiInputKeyDownEx(tAudit.pContext, iKey, 0, &iResult) == XUI_OK &&
			(iResult & XUI_INPUT_RESULT_CONSUMED));
		iSelected = xuiMessageListGetSelected(tAudit.pList);
		printf("MessageList Page %s (%s): row %d -> %d (expected %d)\n",
			iKey == XUI_KEY_PAGE_UP ? "Up" : "Down",
			arrPageCases[j].iClipped ? "clipped" : "unclipped",
			iStartRow, iSelected, arrPageCases[j].iExpected);
		CHECK(iSelected == arrPageCases[j].iExpected);
		CHECK(xuiWidgetGetAccessibleNode(tAudit.pList, arrPageCases[j].iExpected + 1, &tNode) == XUI_OK &&
			(tNode.iState & XUI_ACCESSIBLE_STATE_SELECTED) &&
			!(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN));
		REQUIRE(xuiInputKeyUp(tAudit.pContext, iKey, 0) == XUI_OK);
	}
	REQUIRE(xuiWidgetSetOverflow(tAudit.pHost, XUI_OVERFLOW_CLIP) == XUI_OK &&
		xuiLayout(tAudit.pContext) == XUI_OK);

	REQUIRE(xuiWidgetSetEventHandler(tAudit.pHost, XUI_EVENT_POINTER_WHEEL, parentWheel, &tAudit) == XUI_OK &&
		xuiMessageListSetEvent(tAudit.pList, messageEvent, &tAudit) == XUI_OK &&
		xuiMessageListSetScroll(tAudit.pList, 0) == XUI_OK);
	CHECK(wheel(&tAudit, 1) == XUI_OK && tAudit.iWheelEvents == 0 && tAudit.iWheelBubbles == 1);
	tAudit.iWheelBubbles = 0;
	CHECK(wheel(&tAudit, -1) == XUI_OK && tAudit.iWheelEvents == 1 && tAudit.iWheelBubbles == 0 &&
		xuiMessageListGetScroll(tAudit.pList) > 0);
	tAudit.bWheelReenter = 1;
	CHECK(wheel(&tAudit, -1) == XUI_OK && tAudit.iWheelEvents == 2 && tAudit.iWheelBubbles == 0 &&
		tAudit.iWheelStatus == XUI_OK && xuiMessageListGetScroll(tAudit.pList) == 0);
	tAudit.bWheelReenter = 0;

	REQUIRE(xuiTestSurfaceCreate(&tAudit.tProxy, &tAudit.pTarget, WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET) == XUI_OK &&
		xuiMessageListSetNodeRenderer(tAudit.pList, renderRow, &tAudit) == XUI_OK);
	tRow = xuiMessageListGetNodeRect(tAudit.pList, ROWS / 2);
	fMiddle = tRow.fY + 2;
	REQUIRE(fMiddle > 0 && xuiMessageListSetScroll(tAudit.pList, fMiddle) == XUI_OK);
	tAudit.bTryScroll = 1;
	CHECK(render(&tAudit) == XUI_OK && tAudit.iRendered > 0);
	CHECK(tAudit.bSawClip && sameRect(tAudit.tRenderClip, tAudit.tContent));
	for ( i = 0; i < 4; ++i ) CHECK(tAudit.arrScrollStatus[i] == XUI_ERROR_BUSY);
	CHECK(xuiMessageListGetScroll(tAudit.pList) == fMiddle);
	tAudit.bTryScroll = 0;
	REQUIRE(xuiMessageListSetScroll(tAudit.pList, fMiddle + 1) == XUI_OK && render(&tAudit) == XUI_OK);
	iVisible = tAudit.iRendered;
	CHECK(tAudit.iFirstRendered == ROWS / 2 && iVisible >= 2 && iVisible <= 8);
	CHECK(xuiMessageListGetNodeAt(tAudit.pList, 40, tWorld.fY + tAudit.tContent.fY + 1) == ROWS / 2);
	iStart = clock();
	CHECK(xuiWidgetGetAccessibleNodeCount(tAudit.pList) == ROWS + 1);
	for ( i = 1; i <= ROWS; ++i ) {
		if ( xuiWidgetGetAccessibleNode(tAudit.pList, i, &tNode) != XUI_OK || tNode.iId != (uint64_t)i + 1 ) break;
	}
	iEnumerated = i - 1;
	CHECK(iEnumerated == ROWS);
	printf("MessageList: %d rows, %d warm render callbacks, %d accessible rows in %.1f ms\n",
		ROWS, iVisible, iEnumerated, 1000.0 * (clock() - iStart) / CLOCKS_PER_SEC);

	REQUIRE(xuiWidgetGetCacheRenderCallback(tAudit.pList, &onCacheRender, &pCacheUser) == XUI_OK && onCacheRender &&
		tAudit.tProxy.tProxy.drawBegin(&tAudit.tProxy.tProxy, &pDraw, tAudit.pTarget) == XUI_OK);
	tIncomingClip = (xui_rect_t){0, 0, tAudit.tContent.fX + 70, tAudit.tContent.fY + 40};
	REQUIRE(tAudit.tProxy.tProxy.drawClipSet(&tAudit.tProxy.tProxy, pDraw, tIncomingClip) == XUI_OK);
	tAudit.iRendered = 0;
	tAudit.bRenderError = 1;
	CHECK(onCacheRender(tAudit.pList, pDraw, 0, pCacheUser) == XUI_ERROR_CALLBACK_FAILED);
	CHECK(tAudit.iRendered == 1 && tAudit.bSawClip && sameRect(tAudit.tRenderClip,
		(xui_rect_t){tAudit.tContent.fX, tAudit.tContent.fY, 70, 40}));
	CHECK(tAudit.tProxy.tProxy.drawClipGet(&tAudit.tProxy.tProxy, pDraw, &tRestoredClip, &bRestored) == XUI_OK &&
		bRestored && sameRect(tRestoredClip, tIncomingClip));
cleanup:
	if (pDraw) tAudit.tProxy.tProxy.drawEnd(&tAudit.tProxy.tProxy, pDraw);
	if (tAudit.pTarget) tAudit.tProxy.tProxy.surfaceDestroy(&tAudit.tProxy.tProxy, tAudit.pTarget);
	if (tAudit.pContext) xuiDestroy(tAudit.pContext);
	if (tAudit.pFont) tAudit.tProxy.tProxy.fontDestroy(&tAudit.tProxy.tProxy, tAudit.pFont);
	free(arrNodes);
	printf("MessageList interaction: %d failure(s)\n", iFailures);
	return iFailures != 0;
}
