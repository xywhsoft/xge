#include "xui.h"
#include "xui_test_proxy.h"

#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_message_list_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static void __xuiMessageListEvent(xui_widget pWidget, const xui_message_list_event_t* pEvent, void* pUser)
{
	int* pCounts;
	(void)pWidget;
	pCounts = (int*)pUser;
	if ( pEvent == NULL || pCounts == NULL ) return;
	if ( pEvent->iEvent == XUI_MESSAGE_EVENT_SELECT ) pCounts[0]++;
	if ( pEvent->iEvent == XUI_MESSAGE_EVENT_CLICK ) pCounts[1]++;
	if ( pEvent->iEvent == XUI_MESSAGE_EVENT_SCROLL ) pCounts[2]++;
}

static int __xuiMessageListSameNode(const xui_message_node_t* pNode,
	const xui_message_node_t* pExpected)
{
	return pNode != NULL && pNode->iType == pExpected->iType &&
		strcmp(pNode->sId, pExpected->sId) == 0 &&
		strcmp(pNode->sSender, pExpected->sSender) == 0 &&
		strcmp(pNode->sTime, pExpected->sTime) == 0 &&
		strcmp(pNode->sText, pExpected->sText) == 0 &&
		strcmp(pNode->sParentId, pExpected->sParentId ? pExpected->sParentId : "") == 0 &&
		strcmp(pNode->sTitle, pExpected->sTitle ? pExpected->sTitle : "") == 0;
}

typedef struct xui_message_list_copy_state_t {
	const xui_message_node_t* pExpected;
	int iCount;
	int iPassed;
} xui_message_list_copy_state_t;

static void __xuiMessageListNestedCopy(xui_widget pWidget,
	const xui_message_list_event_t* pEvent, void* pUser)
{
	xui_message_list_copy_state_t* pState = (xui_message_list_copy_state_t*)pUser;
	if ( pEvent->iEvent != XUI_MESSAGE_EVENT_COPY ||
	     !__xuiMessageListSameNode(pEvent->pNode, pState->pExpected) ) return;
	int iCount = ++pState->iCount;
	if ( iCount == 1 ) {
		if ( xuiMessageListCopySelection(pWidget) != XUI_OK ) return;
	} else if ( xuiMessageListAppendNodeText(pWidget, pEvent->pNode->sId, " appended") != XUI_OK ||
	            xuiMessageListUpdateNodeText(pWidget, pEvent->pNode->sId, "new text") != XUI_OK ||
	            xuiMessageListSetNodeTitle(pWidget, pEvent->pNode->sId, "new title") != XUI_OK ) {
		return;
	}
	pState->iPassed += __xuiMessageListSameNode(pEvent->pNode, pState->pExpected);
}

typedef struct xui_message_list_destroy_state_t {
	xui_widget* ppWidget;
	const xui_message_node_t* pExpected;
	int iCount;
	int iPassed;
} xui_message_list_destroy_state_t;

static void __xuiMessageListDestroyOnSelect(xui_widget pWidget,
	const xui_message_list_event_t* pEvent, void* pUser)
{
	xui_message_list_destroy_state_t* pState = (xui_message_list_destroy_state_t*)pUser;
	if ( pEvent == NULL || pState == NULL || pEvent->iEvent != XUI_MESSAGE_EVENT_SELECT ) return;
	pState->iCount++;
	if ( xuiMessageListClear(pWidget) != XUI_OK ) return;
	(void)xuiWidgetDestroy(pWidget);
	pState->iPassed = __xuiMessageListSameNode(pEvent->pNode, pState->pExpected);
	if ( pState->ppWidget != NULL ) *pState->ppWidget = NULL;
}

static int __xuiMessageListRender(xui_context pContext, xui_surface pTarget)
{
	xui_rect_i_t tFullRect;
	tFullRect = (xui_rect_i_t){0, 0, 460, 360};
	return xuiRender(pContext, pTarget, &tFullRect, 1);
}

static int __xuiMessageListClick(xui_context pContext, float fX, float fY)
{
	int iRet;
	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	return iRet;
}

static int __xuiMessageListKey(xui_context pContext, int iKey)
{
	int iRet = xuiInputKeyDown(pContext, iKey, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyUp(pContext, iKey, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	return iRet;
}

static int __xuiMessageListStreamingBody(void)
{
	enum { APPENDS = 4096 };
	xui_context pContext = NULL;
	xui_widget pList = NULL;
	xallocationbudget* pBudget = NULL;
	xallocationscope tScope = {0};
	xui_message_node_t tNode = {.iSize = sizeof(tNode), .iType = XUI_MESSAGE_NODE_AUXILIARY,
		.iFlags = XUI_MESSAGE_NODE_FLAG_COLLAPSIBLE | XUI_MESSAGE_NODE_FLAG_COLLAPSED,
		.sId = "stream", .sText = "seed", .sTitle = "Collapsed stream"};
	const char* sBody;
	char sLarge[256];
	int iReplacements = 0;
	int iChanges;
	int bBudgetActive = 0;
	int iFailed = 0;
	int iRet;

	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK &&
		xuiMessageListCreate(pContext, &pList, NULL) == XUI_OK &&
		xuiMessageListSetAutoScroll(pList, 0) == XUI_OK &&
		xuiMessageListSetNodes(pList, &tNode, 1) == XUI_OK, "streaming body setup");
	for ( int i = 0; i < APPENDS; ++i ) {
		uintptr_t iBefore = (uintptr_t)xuiMessageListGetNode(pList, 0)->sText;
		XUI_TEST_CHECK(xuiMessageListAppendNodeText(pList, tNode.sId, "xy") == XUI_OK,
			"append collapsed message chunk");
		iReplacements += iBefore != (uintptr_t)xuiMessageListGetNode(pList, 0)->sText;
	}
	sBody = xuiMessageListGetNode(pList, 0)->sText;
	XUI_TEST_CHECK(strlen(sBody) == 4 + APPENDS * 2 && memcmp(sBody, "seed", 4) == 0,
		"all streamed chunks are present");
	for ( int i = 0; i < APPENDS; ++i ) {
		XUI_TEST_CHECK(sBody[4 + i * 2] == 'x' && sBody[5 + i * 2] == 'y',
			"streamed chunks retain their order");
	}
	printf("MessageList stream: %d appends, %d body buffer replacements\n", APPENDS, iReplacements);
	XUI_TEST_CHECK(xuiMessageListUpdateNodeText(pList, tNode.sId, "seed") == XUI_OK &&
		xuiMessageListAppendNodeText(pList, tNode.sId, ":") == XUI_OK &&
		xrtAllocationBudgetCreate(1, &pBudget), "prime shorter streaming body and allocator probe");
	sBody = xuiMessageListGetNode(pList, 0)->sText;
	bBudgetActive = xrtAllocationBudgetEnter(pBudget, &tScope);
	XUI_TEST_CHECK(bBudgetActive, "enter streaming allocation budget");
	iRet = xuiMessageListAppendNodeText(pList, tNode.sId, sBody + 1);
	bBudgetActive = !xrtAllocationBudgetLeave(&tScope);
	xrtClearError();
	printf("MessageList append borrowed suffix with no allocation available: %d\n", iRet);
	XUI_TEST_CHECK(!bBudgetActive && iRet == XUI_OK &&
		strcmp(xuiMessageListGetNode(pList, 0)->sText, "seed:eed:") == 0,
		"append from inside the same buffer only uses spare storage");
	memset(sLarge, 'z', sizeof(sLarge) - 1);
	sLarge[sizeof(sLarge) - 1] = '\0';
	iChanges = xuiMessageListGetChangeCount(pList);
	bBudgetActive = xrtAllocationBudgetEnter(pBudget, &tScope);
	XUI_TEST_CHECK(bBudgetActive, "enter streaming growth failure budget");
	iRet = xuiMessageListAppendNodeText(pList, tNode.sId, sLarge);
	bBudgetActive = !xrtAllocationBudgetLeave(&tScope);
	xrtClearError();
	XUI_TEST_CHECK(!bBudgetActive && iRet == XUI_ERROR_OUT_OF_MEMORY &&
		xuiMessageListGetChangeCount(pList) == iChanges &&
		strcmp(xuiMessageListGetNode(pList, 0)->sText, "seed:eed:") == 0,
		"failed body growth keeps content and change count");
	XUI_TEST_CHECK(xuiMessageListAppendNodeText(pList, tNode.sId, sLarge) == XUI_OK &&
		strlen(xuiMessageListGetNode(pList, 0)->sText) == 9 + sizeof(sLarge) - 1,
		"streaming resumes after allocation failure");
	XUI_TEST_CHECK(iReplacements <= 16, "streaming body storage grows geometrically");

cleanup:
	if ( bBudgetActive ) (void)xrtAllocationBudgetLeave(&tScope);
	xrtAllocationBudgetFree(pBudget);
	if ( pList != NULL ) (void)xuiWidgetDestroy(pList);
	if ( pContext != NULL ) xuiDestroy(pContext);
	return !iFailed;
}

static int __xuiMessageCheckHiddenScroll(void)
{
	static const xui_message_node_t arrRows[] = {
		{.iSize=sizeof(xui_message_node_t), .iType=XUI_MESSAGE_NODE_OTHER,
		 .sId="one", .sSender="Dev", .sText="This bubble wraps when the conversation becomes narrow."},
		{.iSize=sizeof(xui_message_node_t), .iType=XUI_MESSAGE_NODE_SELF,
		 .sId="two", .sSender="Dev", .sText="A second bubble with a long line for the narrow viewport."},
		{.iSize=sizeof(xui_message_node_t), .iType=XUI_MESSAGE_NODE_OTHER,
		 .sId="three", .sSender="Dev", .sText="Third message"},
		{.iSize=sizeof(xui_message_node_t), .iType=XUI_MESSAGE_NODE_SELF,
		 .sId="four", .sSender="Dev", .sText="Fourth message"},
		{.iSize=sizeof(xui_message_node_t), .iType=XUI_MESSAGE_NODE_OTHER,
		 .sId="five", .sSender="Dev", .sText="Fifth message"}
	};
	xui_test_proxy_state_t tState;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pHost = NULL, pMessages = NULL;
	xui_font pFont = NULL;
	int iFailed = 0;
	const xui_message_list_desc_t tDesc = {.iSize=sizeof(tDesc)};
	xuiTestProxyInit(&tState);
	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK && xuiSetProxy(pContext, &tState.tProxy) == XUI_OK &&
		tState.tProxy.fontLoadFile(&tState.tProxy, &pFont, "messages.ttf", 14.0f, 0) == XUI_OK &&
		xuiSetDefaultFont(pContext, pFont) == XUI_OK && xuiInputViewport(pContext, 920, 700) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetCreate(pContext, &pHost) == XUI_OK && xuiWidgetAddChild(pRoot, pHost) == XUI_OK &&
		xuiWidgetSetRect(pHost, (xui_rect_t){0, 0, 910, 690}) == XUI_OK &&
		xuiMessageListCreate(pContext, &pMessages, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pHost, pMessages) == XUI_OK &&
		xuiWidgetSetSizeMode(pMessages, XUI_SIZE_FIXED, XUI_SIZE_FIXED) == XUI_OK &&
		xuiWidgetSetRect(pMessages, (xui_rect_t){0, 0, 850, 600}) == XUI_OK &&
		xuiWidgetSetPreferredSize(pMessages, (xui_vec2_t){850, 600}) == XUI_OK &&
		xuiMessageListSetNodes(pMessages, arrRows, (int)(sizeof(arrRows)/sizeof(arrRows[0]))) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "hidden message list fixture");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pHost, 0) == XUI_OK &&
		xuiMessageListSetAutoScroll(pMessages, 1) == XUI_OK &&
		xuiMessageListSetScroll(pMessages, 74.0f) == XUI_OK &&
		xuiMessageListSetScroll(pMessages, NAN) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiWidgetSetPreferredSize(pMessages, (xui_vec2_t){230, 104}) == XUI_OK &&
		xuiWidgetSetRect(pMessages, (xui_rect_t){0, 0, 230, 104}) == XUI_OK &&
		xuiWidgetSetVisible(pHost, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiMessageListGetNodeRect(pMessages, 0).fH > 0, "resize and reflow hidden messages");
	printf("MessageList first reveal: %dx%d offset %.0f, auto-scroll %d\n",
		xuiWidgetGetRect(pMessages).fW, xuiWidgetGetRect(pMessages).fH,
		xuiMessageListGetScroll(pMessages), xuiMessageListGetAutoScroll(pMessages));
	XUI_TEST_CHECK(xuiWidgetGetRect(pMessages).fW == 230 && xuiWidgetGetRect(pMessages).fH == 104 &&
		xuiMessageListGetScroll(pMessages) == 74.0f && xuiMessageListGetAutoScroll(pMessages) == 1,
		"revealing a message list restores the requested offset before auto-follow");
	XUI_TEST_CHECK(xuiMessageListScrollToEnd(pMessages) == XUI_OK &&
		xuiMessageListGetScroll(pMessages) > 74.0f, "scroll to end remains available");
	XUI_TEST_CHECK(xuiWidgetSetPreferredSize(pMessages, (xui_vec2_t){850, 600}) == XUI_OK &&
		xuiWidgetSetRect(pMessages, (xui_rect_t){0, 0, 850, 600}) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiWidgetSetVisible(pHost, 0) == XUI_OK &&
		xuiMessageListSetScroll(pMessages, 62.0f) == XUI_OK &&
		xuiMessageListSetScroll(pMessages, 0.0f) == XUI_OK &&
		xuiWidgetSetPreferredSize(pMessages, (xui_vec2_t){230, 104}) == XUI_OK &&
		xuiWidgetSetRect(pMessages, (xui_rect_t){0, 0, 230, 104}) == XUI_OK &&
		xuiWidgetSetVisible(pHost, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiMessageListGetNodeRect(pMessages, 0).fH > 0 &&
		xuiMessageListGetScroll(pMessages) == 0.0f, "explicit zero overrides auto-follow at first reveal");
cleanup:
	if ( pContext ) xuiDestroy(pContext);
	if ( pFont ) tState.tProxy.fontDestroy(&tState.tProxy, pFont);
	return iFailed;
}

int main(int argc, char** argv)
{
	if ( argc == 2 && !strcmp(argv[1], "--hidden-scroll") ) return __xuiMessageCheckHiddenScroll();
	if ( argc != 1 ) return 2;
	if ( __xuiMessageCheckHiddenScroll() ) return 1;
	xui_message_node_t arrNodes[5];
	xui_test_proxy_state_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pDialog;
	xui_widget pLayoutHost;
	xui_widget pMessageView;
	xui_widget pHeader;
	xui_widget pFooter;
	xui_widget pProbe;
	xui_surface pTarget;
	xui_font pFont;
	xui_rect_t tContent;
	xui_rect_t tRect;
	xui_rect_t tOtherBubble;
	xui_rect_t tSelfBubble;
	xui_rect_t tWorld;
	xui_rect_t tMessageBefore;
	xui_rect_t tFooterBefore;
	xui_vec2_t tDesiredBefore;
	xui_vec2_t tDesiredAfter;
	xui_message_list_metrics_t tMetrics;
	xui_message_list_desc_t tInvalidDesc;
	xui_message_list_destroy_state_t tDestroy;
	const xui_message_node_t* pNode;
	const xui_message_node_t* pDialogNode;
	char sBuffer[2048];
	const char* sRoundTripPath;
	int arrEvents[3];
	int iNeed;
	int iSelectionNeedBefore;
	int iClicksBefore;
	int iFailed;
	int iRet;

	if ( !__xuiMessageListStreamingBody() ) return 1;
	pContext = NULL;
	pRoot = NULL;
	pDialog = NULL;
	pLayoutHost = NULL;
	pMessageView = NULL;
	pHeader = NULL;
	pFooter = NULL;
	pProbe = NULL;
	pTarget = NULL;
	pFont = NULL;
	iFailed = 0;
	sRoundTripPath = "build/xui_message_list_roundtrip.tmp";
	memset(arrEvents, 0, sizeof(arrEvents));
	memset(arrNodes, 0, sizeof(arrNodes));
	memset(&tDestroy, 0, sizeof(tDestroy));
	xuiTestProxyInit(&tState);

	arrNodes[0].iSize = sizeof(arrNodes[0]);
	arrNodes[0].iType = XUI_MESSAGE_NODE_OTHER;
	arrNodes[0].sId = "m1";
	arrNodes[0].sSender = "Anubis";
	arrNodes[0].sTime = "10:53";
	arrNodes[0].sText = "need to adapt avatar size and screen width limits";
	arrNodes[1].iSize = sizeof(arrNodes[1]);
	arrNodes[1].iType = XUI_MESSAGE_NODE_SYSTEM;
	arrNodes[1].sId = "s1";
	arrNodes[1].sTime = "yesterday 10:56";
	arrNodes[1].sText = "yesterday 10:56";
	arrNodes[2].iSize = sizeof(arrNodes[2]);
	arrNodes[2].iType = XUI_MESSAGE_NODE_SELF;
	arrNodes[2].sId = "m2";
	arrNodes[2].sSender = "Leaf";
	arrNodes[2].sTime = "10:57";
	arrNodes[2].sText = "mobile layout must support finger-first hit targets";

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiSetProxy(pContext, &tState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	XUI_TEST_CHECK(strcmp(xuiTranslate(pContext, XUI_TR_MESSAGE_COPY), "Copy") == 0 &&
		strcmp(xuiTranslate(pContext, XUI_TR_MESSAGE_TOOL), "Tool") == 0 &&
		strcmp(xuiTranslate(pContext, XUI_TR_MESSAGE_THINKING), "Thinking") == 0, "English message translations");
	iRet = xuiSetLanguage(pContext, XUI_LANGUAGE_ZH);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTranslate(pContext, XUI_TR_MESSAGE_COPY), "\xE5\xA4\x8D\xE5\x88\xB6") == 0 &&
		strcmp(xuiTranslate(pContext, XUI_TR_MESSAGE_TOOL), "\xE5\xB7\xA5\xE5\x85\xB7") == 0 &&
		strcmp(xuiTranslate(pContext, XUI_TR_MESSAGE_THINKING), "\xE6\x80\x9D\xE8\x80\x83") == 0,
		"Chinese message translations");
	XUI_TEST_CHECK(xuiSetLanguage(pContext, XUI_LANGUAGE_EN) == XUI_OK, "restore English language");
	iRet = tState.tProxy.fontLoadMemory(&tState.tProxy, &pFont, NULL, 0, 16.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "test font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "set default font");
	memset(&tInvalidDesc, 0, sizeof(tInvalidDesc));
	tInvalidDesc.iSize = sizeof(tInvalidDesc);
	tInvalidDesc.bHasMetrics = 1;
	tInvalidDesc.tMetrics.iSize = sizeof(tInvalidDesc.tMetrics);
	tInvalidDesc.tMetrics.fPaddingX = NAN;
	pProbe = (xui_widget)(uintptr_t)1;
	iRet = xuiMessageListCreate(pContext, &pProbe, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pProbe == NULL,
		"invalid descriptor clears create output");
	iRet = xuiInputViewport(pContext, 460.0f, 360.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");
	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 460.0f, 360.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root");
	iRet = xuiMessageListCreate(pContext, &pDialog, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && pDialog != NULL, "dialog create");
	iRet = xuiWidgetAddChild(pRoot, pDialog);
	XUI_TEST_CHECK(iRet == XUI_OK, "add dialog");
	xuiWidgetSetRect(pDialog, (xui_rect_t){20.0f, 18.0f, 420.0f, 300.0f});
	iRet = xuiMessageListSetEvent(pDialog, __xuiMessageListEvent, arrEvents);
	XUI_TEST_CHECK(iRet == XUI_OK, "event callback");
	iRet = xuiMessageListSetNodes(pDialog, arrNodes, 3);
	XUI_TEST_CHECK(iRet == XUI_OK, "set nodes");
	{
		xui_message_node_t tInvalidNode = arrNodes[0];
		tInvalidNode.iSize = sizeof(tInvalidNode.iSize);
		XUI_TEST_CHECK(xuiMessageListSetNodes(pDialog, &tInvalidNode, 1) == XUI_ERROR_INVALID_ARGUMENT &&
			xuiMessageListGetNodeCount(pDialog) == 3,
			"undersized node descriptor preserves current messages");
	}
	XUI_TEST_CHECK(xuiMessageListGetNodeCount(pDialog) == 3, "node count");
	XUI_TEST_CHECK(xuiMessageListGetNode(pDialog, 0)->iType == XUI_MESSAGE_NODE_OTHER, "other node");
	XUI_TEST_CHECK(xuiMessageListGetNode(pDialog, 1)->iType == XUI_MESSAGE_NODE_SYSTEM, "system node");
	XUI_TEST_CHECK(xuiMessageListGetNode(pDialog, 2)->iType == XUI_MESSAGE_NODE_SELF, "self node");
	pDialogNode = xuiMessageListGetNode(pDialog, 0);
	XUI_TEST_CHECK(pDialogNode != NULL && strcmp(pDialogNode->sId, "m1") == 0,
		"message node snapshot");
	{
		xui_message_node_t tNode = {0};
		iRet = xuiMessageListGetNodeDescriptor(pDialog, 1, &tNode);
		XUI_TEST_CHECK(iRet == XUI_OK && tNode.iSize == sizeof(tNode) && tNode.iType == XUI_MESSAGE_NODE_SYSTEM &&
			strcmp(tNode.sText, arrNodes[1].sText) == 0 && strcmp(pDialogNode->sId, "m1") == 0,
			"descriptor query does not overwrite the legacy result");
		XUI_TEST_CHECK(xuiMessageListGetNodeDescriptor(pDialog, -1, &tNode) == XUI_ERROR_INVALID_ARGUMENT &&
			tNode.iType == XUI_MESSAGE_NODE_SYSTEM && xuiMessageListGetNodeDescriptor(pDialog, 0, NULL) == XUI_ERROR_INVALID_ARGUMENT,
			"invalid descriptor request preserves output");
	}

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 460, 360, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "update");
	iRet = __xuiMessageListRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "render");

	tWorld = xuiWidgetGetWorldRect(pDialog);
	tContent = xuiWidgetGetContentRect(pDialog);
	memset(&tMetrics, 0, sizeof(tMetrics));
	tMetrics.iSize = sizeof(tMetrics);
	XUI_TEST_CHECK(xuiMessageListGetMetrics(pDialog, &tMetrics) == XUI_OK, "get message metrics");
	tRect = xuiMessageListGetNodeRect(pDialog, 0);
	XUI_TEST_CHECK(tRect.fH > 52.0f, "wrapped node rect");
	tOtherBubble = xuiMessageListGetBubbleRect(pDialog, 0);
	tSelfBubble = xuiMessageListGetBubbleRect(pDialog, 2);
	XUI_TEST_CHECK(xuiQueryCursor(pContext,
		(int)(tWorld.fX + tContent.fX + tOtherBubble.fX + tMetrics.fBubblePaddingX + 2.0f),
		(int)(tWorld.fY + tContent.fY + tOtherBubble.fY + tMetrics.fBubblePaddingY + 2.0f)) == XUI_CURSOR_IBEAM,
		"message text uses I-beam cursor");
	XUI_TEST_CHECK(xuiQueryCursor(pContext,
		(int)(tWorld.fX + tContent.fX + tMetrics.fPaddingX + tMetrics.fAvatarSize * 0.5f),
		(int)(tWorld.fY + tContent.fY + tOtherBubble.fY + 2.0f)) == XUI_CURSOR_ARROW,
		"message avatar lane uses arrow cursor");
	XUI_TEST_CHECK(tOtherBubble.fX == tMetrics.fPaddingX + tMetrics.fAvatarSize + tMetrics.fAvatarGap,
		"other message starts after the left avatar lane");
	XUI_TEST_CHECK(tSelfBubble.fX + tSelfBubble.fW == tContent.fW - tMetrics.fPaddingX - tMetrics.fAvatarSize - tMetrics.fAvatarGap,
		"self message ends before the right avatar lane");
	XUI_TEST_CHECK(tOtherBubble.fX + tOtherBubble.fW <= tSelfBubble.fX + tSelfBubble.fW &&
		tSelfBubble.fX >= tOtherBubble.fX,
		"conversation bubbles stay inside the shared center lane");
	XUI_TEST_CHECK(tOtherBubble.fW < tContent.fW - (tMetrics.fPaddingX + tMetrics.fAvatarSize + tMetrics.fAvatarGap) * 2.0f &&
		tSelfBubble.fW < tContent.fW - (tMetrics.fPaddingX + tMetrics.fAvatarSize + tMetrics.fAvatarGap) * 2.0f,
		"conversation bubbles shrink to their wrapped content");
	tRect = xuiMessageListGetBubbleRect(pDialog, 1);
	XUI_TEST_CHECK(tRect.fX >= tOtherBubble.fX &&
		tRect.fX + tRect.fW <= tContent.fW - tMetrics.fPaddingX - tMetrics.fAvatarSize - tMetrics.fAvatarGap,
		"system message stays inside the center lane");
	iRet = xuiWidgetSetRect(pDialog, (xui_rect_t){20.0f, 18.0f, 360.0f, 300.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "resize message list");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout resized message list");
	tContent = xuiWidgetGetContentRect(pDialog);
	tOtherBubble = xuiMessageListGetBubbleRect(pDialog, 0);
	tSelfBubble = xuiMessageListGetBubbleRect(pDialog, 2);
	XUI_TEST_CHECK(tOtherBubble.fX == tMetrics.fPaddingX + tMetrics.fAvatarSize + tMetrics.fAvatarGap,
		"resized other message keeps the left avatar lane clear");
	XUI_TEST_CHECK(tSelfBubble.fX + tSelfBubble.fW == tContent.fW - tMetrics.fPaddingX - tMetrics.fAvatarSize - tMetrics.fAvatarGap,
		"resized self message keeps the right avatar lane clear");
	XUI_TEST_CHECK(tOtherBubble.fW <= tContent.fW - (tMetrics.fPaddingX + tMetrics.fAvatarSize + tMetrics.fAvatarGap) * 2.0f &&
		tSelfBubble.fW <= tContent.fW - (tMetrics.fPaddingX + tMetrics.fAvatarSize + tMetrics.fAvatarGap) * 2.0f,
		"resized bubbles remain inside the center lane");
	{
		float fOldScroll = xuiMessageListGetScroll(pDialog);
		XUI_TEST_CHECK(xuiMessageListSetScroll(pDialog, NAN) == XUI_ERROR_INVALID_ARGUMENT &&
			xuiMessageListSetScroll(pDialog, FLT_MAX) == XUI_ERROR_INVALID_ARGUMENT &&
			xuiMessageListScrollBy(pDialog, NAN) == XUI_ERROR_INVALID_ARGUMENT &&
			xuiMessageListGetScroll(pDialog) == fOldScroll,
			"invalid scroll values preserve state");
	}
	tRect = xuiMessageListGetBubbleRect(pDialog, 0);
	iRet = xuiInputPointerDown(pContext, tWorld.fX + tRect.fX + 13.0f, tWorld.fY + tRect.fY + 10.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection down");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection down dispatch");
	XUI_TEST_CHECK(xuiGetPointerCapture(pContext) == pDialog, "selection captures pointer");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pDialog, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) != pDialog,
		"disabling message list releases pointer capture");
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, tWorld.fX + tRect.fX + 13.0f,
		tWorld.fY + tRect.fY + 10.0f, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "reset pointer after disabling message list");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pDialog, 1) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "restore message list enabled state");
	iRet = xuiInputPointerDown(pContext, tWorld.fX + tRect.fX + 13.0f,
		tWorld.fY + tRect.fY + 10.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"selection down after re-enable");
	iRet = xuiInputPointerMove(pContext, tWorld.fX + tRect.fX + 110.0f, tWorld.fY + tRect.fY + 10.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection move");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection move dispatch");
	iRet = xuiInputPointerUp(pContext, tWorld.fX + tRect.fX + 110.0f, tWorld.fY + tRect.fY + 10.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection up");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection up dispatch");
	XUI_TEST_CHECK(xuiMessageListGetSelectedText(pDialog, NULL, 0) > 1, "selected text");
	iRet = xuiMessageListCopySelection(pDialog);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestProxyGetClipboardText(&tState)[0] != 0, "copy selected text");
	{
		xui_message_node_t tExpected = arrNodes[0];
		xui_message_list_copy_state_t tCopy = {&tExpected, 0, 0};
		char sExpected[256];
		snprintf(sExpected, sizeof(sExpected), "%s!", arrNodes[0].sText);
		tExpected.sText = sExpected;
		XUI_TEST_CHECK(xuiMessageListAppendNodeText(pDialog, arrNodes[0].sId, "!") == XUI_OK,
			"warm body storage before nested callbacks");
		XUI_TEST_CHECK(xuiMessageListSetEvent(pDialog, __xuiMessageListNestedCopy, &tCopy) == XUI_OK &&
			xuiMessageListCopySelection(pDialog) == XUI_OK &&
			tCopy.iCount == 2 && tCopy.iPassed == 2,
			"nested copy callbacks retain original body through append with spare capacity and replacement");
		XUI_TEST_CHECK(xuiMessageListSetEvent(pDialog, __xuiMessageListEvent, arrEvents) == XUI_OK &&
			xuiMessageListUpdateNodeText(pDialog, arrNodes[0].sId, arrNodes[0].sText) == XUI_OK &&
			xuiMessageListSetNodeTitle(pDialog, arrNodes[0].sId, arrNodes[0].sTitle) == XUI_OK,
			"restore list state after nested copy");
	}
	XUI_TEST_CHECK(xuiMessageListClearTextSelection(pDialog) == XUI_OK,
		"clear selection before multi-touch drag");
	tWorld = xuiWidgetGetWorldRect(pDialog);
	tContent = xuiWidgetGetContentRect(pDialog);
	tRect = xuiMessageListGetBubbleRect(pDialog, 0);
	iRet = xuiInputPointerDownEx(pContext, 1501u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tContent.fX + tRect.fX + 13.0f),
		(int)(tWorld.fY + tContent.fY + tRect.fY + 10.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	iSelectionNeedBefore = xuiMessageListGetSelectedText(pDialog, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 1501u, XUI_POINTER_TYPE_TOUCH) == pDialog,
		"message selection captures exact owner touch");
	iRet = xuiInputPointerDownEx(pContext, 1502u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tContent.fX + tRect.fX + 32.0f),
		(int)(tWorld.fY + tContent.fY + tRect.fY + 10.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 1502u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tContent.fX + tRect.fX + 110.0f),
		(int)(tWorld.fY + tContent.fY + tRect.fY + 10.0f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 1502u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tContent.fX + tRect.fX + 110.0f),
		(int)(tWorld.fY + tContent.fY + tRect.fY + 10.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiMessageListGetSelectedText(pDialog, NULL, 0) == iSelectionNeedBefore &&
		xuiGetPointerCaptureEx(pContext, 1501u, XUI_POINTER_TYPE_TOUCH) == pDialog &&
		xuiGetPointerCaptureEx(pContext, 1502u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"unrelated touch cannot change message selection or release owner");
	iRet = xuiInputPointerMoveEx(pContext, 1501u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tContent.fX + tRect.fX + 110.0f),
		(int)(tWorld.fY + tContent.fY + tRect.fY + 10.0f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMessageListGetSelectedText(pDialog, NULL, 0) > 1,
		"message owner touch extends text selection");
	iRet = xuiInputPointerUpEx(pContext, 1501u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tContent.fX + tRect.fX + 110.0f),
		(int)(tWorld.fY + tContent.fY + tRect.fY + 10.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 1501u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"message owner touch releases text selection capture");
	XUI_TEST_CHECK(xuiMessageListClearTextSelection(pDialog) == XUI_OK,
		"clear multi-touch selection before cross-node drag");
	tContent = xuiWidgetGetContentRect(pDialog);
	tRect = xuiMessageListGetBubbleRect(pDialog, 0);
	iRet = xuiInputPointerDown(pContext,
		tWorld.fX + tContent.fX + tRect.fX + 13.0f,
		tWorld.fY + tContent.fY + tRect.fY + 10.0f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "cross-node selection down");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "cross-node selection down dispatch");
	tRect = xuiMessageListGetNodeRect(pDialog, 2);
	iRet = xuiInputPointerMove(pContext,
		tWorld.fX + tContent.fX + 4.0f,
		tWorld.fY + tContent.fY + tRect.fY + tRect.fH * 0.5f,
		XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "cross-node selection move through blank space");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "cross-node selection move dispatch");
	iRet = xuiInputPointerUp(pContext,
		tWorld.fX + tContent.fX + 4.0f,
		tWorld.fY + tContent.fY + tRect.fY + tRect.fH * 0.5f,
		XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "cross-node selection up");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "cross-node selection up dispatch");
	iNeed = xuiMessageListGetSelectedText(pDialog, sBuffer, sizeof(sBuffer));
	XUI_TEST_CHECK(iNeed > 1 && strstr(sBuffer, arrNodes[0].sText) != NULL && strstr(sBuffer, arrNodes[2].sText) != NULL, "cross-node selection includes complete messages");
	tRect = xuiMessageListGetNodeRect(pDialog, 0);
	iRet = __xuiMessageListClick(pContext, tWorld.fX + tRect.fX + 12.0f, tWorld.fY + tRect.fY + 12.0f - xuiMessageListGetScroll(pDialog));
	XUI_TEST_CHECK(iRet == XUI_OK, "click node");
	XUI_TEST_CHECK(xuiMessageListGetSelected(pDialog) == 0 && arrEvents[0] > 0, "select event");
	XUI_TEST_CHECK(xuiMessageListSetSelected(pDialog, -1) == XUI_OK &&
		xuiSetFocusWidget(pContext, pDialog) == XUI_OK,
		"prepare keyboard navigation");
	XUI_TEST_CHECK(__xuiMessageListKey(pContext, XUI_KEY_DOWN) == XUI_OK &&
		xuiMessageListGetSelected(pDialog) == 0,
		"keyboard Down selects first message");
	XUI_TEST_CHECK(__xuiMessageListKey(pContext, XUI_KEY_END) == XUI_OK &&
		xuiMessageListGetSelected(pDialog) == 2,
		"keyboard End selects last message");
	XUI_TEST_CHECK(__xuiMessageListKey(pContext, XUI_KEY_UP) == XUI_OK &&
		xuiMessageListGetSelected(pDialog) == 1,
		"keyboard Up moves message selection");
	iClicksBefore = arrEvents[1];
	XUI_TEST_CHECK(__xuiMessageListKey(pContext, XUI_KEY_ENTER) == XUI_OK &&
		arrEvents[1] == iClicksBefore + 1,
		"keyboard Enter activates selected message");

	iNeed = xuiMessageListExportText(pDialog, sBuffer, sizeof(sBuffer));
	XUI_TEST_CHECK(iNeed > 0 && strstr(sBuffer, "MESSAGELIST2") != NULL && strstr(sBuffer, "mobile layout") != NULL, "export");
	iRet = xuiMessageListClear(pDialog);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMessageListGetNodeCount(pDialog) == 0, "clear");
	iRet = xuiMessageListImportText(pDialog, sBuffer);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMessageListGetNodeCount(pDialog) == 3, "import");
	pNode = xuiMessageListGetNode(pDialog, 2);
	XUI_TEST_CHECK(pNode != NULL && strcmp(pNode->sId, "m2") == 0 && pNode->iType == XUI_MESSAGE_NODE_SELF, "imported self");
	iRet = xuiMessageListImportText(pDialog, "MESSAGELIST2\nN\tbroken\n");
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiMessageListGetNodeCount(pDialog) == 3 &&
		strcmp(xuiMessageListGetNode(pDialog, 2)->sId, "m2") == 0, "malformed import preserves current list");
	iRet = xuiMessageListSaveFile(pDialog, sRoundTripPath);
	XUI_TEST_CHECK(iRet == XUI_OK, "save message list");
	iRet = xuiMessageListClear(pDialog);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMessageListGetNodeCount(pDialog) == 0, "clear before file load");
	iRet = xuiMessageListLoadFile(pDialog, sRoundTripPath);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMessageListGetNodeCount(pDialog) == 3 &&
		strcmp(xuiMessageListGetNode(pDialog, 2)->sText, arrNodes[2].sText) == 0, "message list file round trip");
	remove(sRoundTripPath);

	arrNodes[3].iSize = sizeof(arrNodes[3]);
	arrNodes[3].iType = XUI_MESSAGE_NODE_AUXILIARY;
	arrNodes[3].iFlags = XUI_MESSAGE_NODE_FLAG_COLLAPSIBLE | XUI_MESSAGE_NODE_FLAG_COLLAPSED;
	arrNodes[3].iAuxiliaryKind = XUI_MESSAGE_AUXILIARY_THINKING;
	arrNodes[3].sId = "thinking-1";
	arrNodes[3].sParentId = "m2";
	arrNodes[3].sTitle = "Thinking";
	arrNodes[3].sText = "first line\nsecond line which must wrap inside the auxiliary message";
	iRet = xuiMessageListAddNode(pDialog, &arrNodes[3]);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMessageListGetNodeCount(pDialog) == 4, "add node");
	tContent = xuiWidgetGetContentRect(pDialog);
	tWorld = xuiWidgetGetWorldRect(pDialog);
	tRect = xuiMessageListGetBubbleRect(pDialog, 3);
	XUI_TEST_CHECK(xuiQueryCursor(pContext,
		(int)(tWorld.fX + tContent.fX + tRect.fX + 12.0f),
		(int)(tWorld.fY + tContent.fY + tRect.fY + 12.0f - xuiMessageListGetScroll(pDialog))) == XUI_CURSOR_HAND,
		"collapsible auxiliary header uses hand cursor");
	XUI_TEST_CHECK(tRect.fX == tMetrics.fPaddingX + tMetrics.fAvatarSize + tMetrics.fAvatarGap + 12.0f &&
		tRect.fX + tRect.fW <= tContent.fW - tMetrics.fPaddingX - tMetrics.fAvatarSize - tMetrics.fAvatarGap,
		"auxiliary message stays inside the center lane");
	iRet = __xuiMessageListClick(pContext,
		tWorld.fX + tContent.fX + tRect.fX + 12.0f,
		tWorld.fY + tContent.fY + tRect.fY + 12.0f - xuiMessageListGetScroll(pDialog));
	XUI_TEST_CHECK(iRet == XUI_OK, "click collapsed auxiliary header");
	XUI_TEST_CHECK(xuiMessageListGetNodeCollapsed(pDialog, "thinking-1") == 0, "expand auxiliary by click");
	tRect = xuiMessageListGetBubbleRect(pDialog, 3);
	iRet = __xuiMessageListClick(pContext,
		tWorld.fX + tContent.fX + tRect.fX + 12.0f,
		tWorld.fY + tContent.fY + tRect.fY + 12.0f - xuiMessageListGetScroll(pDialog));
	XUI_TEST_CHECK(iRet == XUI_OK, "click expanded auxiliary header");
	XUI_TEST_CHECK(xuiMessageListGetNodeCollapsed(pDialog, "thinking-1") == 1, "collapse auxiliary by click");
	tRect = xuiMessageListGetNodeRect(pDialog, 3);
	iRet = xuiMessageListSetNodeCollapsed(pDialog, "thinking-1", 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMessageListGetNodeCollapsed(pDialog, "thinking-1") == 0, "expand auxiliary");
	XUI_TEST_CHECK(xuiMessageListGetNodeRect(pDialog, 3).fH > tRect.fH, "expanded auxiliary height");
	iRet = xuiMessageListAppendNodeText(pDialog, "thinking-1", "\nthird streamed line");
	XUI_TEST_CHECK(iRet == XUI_OK && strstr(xuiMessageListGetNode(pDialog, 3)->sText, "third streamed") != NULL, "append node text");
	iRet = xuiMessageListEnsureVisible(pDialog, 3);
	XUI_TEST_CHECK(iRet == XUI_OK, "ensure visible");

	iRet = xuiWidgetCreate(pContext, &pLayoutHost);
	XUI_TEST_CHECK(iRet == XUI_OK && pLayoutHost != NULL, "layout host create");
	iRet = xuiWidgetSetRect(pLayoutHost, (xui_rect_t){0.0f, 0.0f, 460.0f, 220.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "layout host rect");
	iRet = xuiWidgetSetLayoutType(pLayoutHost, XUI_LAYOUT_COLUMN);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout host column");
	iRet = xuiWidgetAddChild(pRoot, pLayoutHost);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout host add");
	iRet = xuiWidgetCreate(pContext, &pHeader);
	XUI_TEST_CHECK(iRet == XUI_OK && pHeader != NULL, "layout header create");
	iRet = xuiMessageListCreate(pContext, &pMessageView, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && pMessageView != NULL, "layout message list create");
	iRet = xuiWidgetCreate(pContext, &pFooter);
	XUI_TEST_CHECK(iRet == XUI_OK && pFooter != NULL, "layout footer create");
	XUI_TEST_CHECK(xuiWidgetAddChild(pLayoutHost, pHeader) == XUI_OK &&
		xuiWidgetAddChild(pLayoutHost, pMessageView) == XUI_OK &&
		xuiWidgetAddChild(pLayoutHost, pFooter) == XUI_OK, "layout children add");
	XUI_TEST_CHECK(xuiWidgetSetSizeMode(pHeader, XUI_SIZE_FILL, XUI_SIZE_FIXED) == XUI_OK &&
		xuiWidgetSetPreferredSize(pHeader, (xui_vec2_t){0.0f, 32.0f}) == XUI_OK,
		"layout header sizing");
	XUI_TEST_CHECK(xuiWidgetSetSizeMode(pFooter, XUI_SIZE_FILL, XUI_SIZE_FIXED) == XUI_OK &&
		xuiWidgetSetPreferredSize(pFooter, (xui_vec2_t){0.0f, 40.0f}) == XUI_OK,
		"layout footer sizing");
	arrNodes[4].iSize = sizeof(arrNodes[4]);
	arrNodes[4].iType = XUI_MESSAGE_NODE_OTHER;
	arrNodes[4].sId = "layout-message";
	arrNodes[4].sSender = "Layout";
	arrNodes[4].sText = "A message list is a viewport. Its document extent must never become its requested layout size.";
	pDialogNode = xuiMessageListGetNode(pDialog, 0);
	XUI_TEST_CHECK(pDialogNode != NULL && strcmp(pDialogNode->sId, "m1") == 0,
		"message node snapshot before cross-control query");
	XUI_TEST_CHECK(xuiMessageListSetNodes(pMessageView, &arrNodes[4], 1) == XUI_OK,
		"layout message seed");
	XUI_TEST_CHECK(xuiMessageListGetNode(pMessageView, 0) != NULL,
		"second message list node query");
	XUI_TEST_CHECK(strcmp(pDialogNode->sId, "m1") == 0,
		"message node snapshots are isolated per control");
	XUI_TEST_CHECK(xuiWidgetMeasureContent(pMessageView,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tDesiredBefore) == XUI_OK,
		"message desired size before append");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "message column baseline layout");
	tMessageBefore = xuiWidgetGetRect(pMessageView);
	tFooterBefore = xuiWidgetGetRect(pFooter);
	XUI_TEST_CHECK(__xuiMessageListRender(pContext, pTarget) == XUI_OK, "message column baseline render");
	XUI_TEST_CHECK(xuiMessageListAppendNodeText(pMessageView, "layout-message",
		"\nThis deliberately adds much more virtual content. This deliberately adds much more virtual content."
		"\nThis deliberately adds much more virtual content. This deliberately adds much more virtual content."
		"\nThis deliberately adds much more virtual content. This deliberately adds much more virtual content."
		"\nThis deliberately adds much more virtual content. This deliberately adds much more virtual content.") == XUI_OK,
		"append virtual message content");
	XUI_TEST_CHECK(xuiWidgetMeasureContent(pMessageView,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tDesiredAfter) == XUI_OK,
		"message desired size after append");
	XUI_TEST_CHECK(tDesiredAfter.fX == tDesiredBefore.fX && tDesiredAfter.fY == tDesiredBefore.fY,
		"message virtual content changed requested size");
	XUI_TEST_CHECK(xuiMessageListScrollToEnd(pMessageView) == XUI_OK && xuiMessageListGetScroll(pMessageView) > 0.0f,
		"message virtual content did not remain scrollable");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "message column layout after append");
	XUI_TEST_CHECK(xuiWidgetGetRect(pMessageView).fX == tMessageBefore.fX &&
		xuiWidgetGetRect(pMessageView).fY == tMessageBefore.fY &&
		xuiWidgetGetRect(pMessageView).fW == tMessageBefore.fW &&
		xuiWidgetGetRect(pMessageView).fH == tMessageBefore.fH,
		"message content changed its arranged viewport");
	XUI_TEST_CHECK(xuiWidgetGetRect(pFooter).fX == tFooterBefore.fX &&
		xuiWidgetGetRect(pFooter).fY == tFooterBefore.fY &&
		xuiWidgetGetRect(pFooter).fW == tFooterBefore.fW &&
		xuiWidgetGetRect(pFooter).fH == tFooterBefore.fH,
		"message content displaced the footer");
	{
		xui_accessible_node_t tItem = {0};
		float fTop, fBottom, fMiddle, arrOffsets[4];
		int iScrollFailures = 0;
		tItem.iSize = sizeof(tItem);
		XUI_TEST_CHECK(xuiMessageListSetAutoScroll(pMessageView, 0) == XUI_OK &&
			xuiMessageListAppendNodeText(pMessageView, "layout-message",
				"\nLine 1\nLine 2\nLine 3\nLine 4\nLine 5\nLine 6\nLine 7\nLine 8"
				"\nLine 9\nLine 10\nLine 11\nLine 12\nLine 13\nLine 14\nLine 15\nLine 16") == XUI_OK &&
			xuiMessageListSetScroll(pMessageView, 0.0f) == XUI_OK,
			"prepare oversized message");
		tRect = xuiMessageListGetNodeRect(pMessageView, 0);
		tContent = xuiWidgetGetContentRect(pMessageView);
		fTop = tRect.fY;
		fBottom = tRect.fY + tRect.fH - tContent.fH;
		fMiddle = (fTop + fBottom) * 0.5f;
		XUI_TEST_CHECK(fTop > 0.0f && fBottom > fTop &&
			xuiWidgetGetAccessibleNode(pMessageView, 1, &tItem) == XUI_OK &&
			(tItem.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW)),
			"oversized message exposes scroll-into-view action");
		for ( int i = 0; i < 2; ++i ) {
			XUI_TEST_CHECK(xuiMessageListEnsureVisible(pMessageView, 0) == XUI_OK,
				"ensure oversized message visible");
			arrOffsets[i] = xuiMessageListGetScroll(pMessageView);
			iScrollFailures += fabsf(arrOffsets[i] - fTop) >= 0.1f;
		}
		XUI_TEST_CHECK(xuiMessageListSetScroll(pMessageView, fMiddle) == XUI_OK &&
			xuiWidgetPerformAccessibleAction(pMessageView, tItem.iId,
				XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL) == XUI_OK,
			"invoke the accessibility scroll action within an oversized message");
		arrOffsets[2] = xuiMessageListGetScroll(pMessageView);
		iScrollFailures += fabsf(arrOffsets[2] - fMiddle) >= 0.1f;
		XUI_TEST_CHECK(xuiMessageListScrollToEnd(pMessageView) == XUI_OK &&
			xuiMessageListGetScroll(pMessageView) > fBottom &&
			xuiMessageListEnsureVisible(pMessageView, 0) == XUI_OK,
			"ensure an oversized message visible from below");
		arrOffsets[3] = xuiMessageListGetScroll(pMessageView);
		iScrollFailures += fabsf(arrOffsets[3] - fBottom) >= 0.1f;
		if ( iScrollFailures != 0 )
			printf("oversized message: %d/4 failed; expected %.1f, %.1f, %.1f, %.1f; got %.1f, %.1f, %.1f, %.1f\n",
				iScrollFailures, fTop, fTop, fMiddle, fBottom,
				arrOffsets[0], arrOffsets[1], arrOffsets[2], arrOffsets[3]);
		XUI_TEST_CHECK(iScrollFailures == 0, "ensure-visible keeps the nearest reading offset (4 cases)");
	}

	XUI_TEST_CHECK(xuiMessageListCreate(pContext, &pProbe, NULL) == XUI_OK && pProbe != NULL,
		"destroy callback probe create");
	XUI_TEST_CHECK(xuiWidgetAddChild(pRoot, pProbe) == XUI_OK &&
		xuiWidgetSetRect(pProbe, (xui_rect_t){10.0f, 230.0f, 300.0f, 100.0f}) == XUI_OK &&
		xuiMessageListSetNodes(pProbe, &arrNodes[0], 1) == XUI_OK,
		"destroy callback probe setup");
	tDestroy.ppWidget = &pProbe;
	tDestroy.pExpected = &arrNodes[0];
	XUI_TEST_CHECK(xuiMessageListSetEvent(pProbe, __xuiMessageListDestroyOnSelect, &tDestroy) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "destroy callback registration");
	tWorld = xuiWidgetGetWorldRect(pProbe);
	tContent = xuiWidgetGetContentRect(pProbe);
	tRect = xuiMessageListGetNodeRect(pProbe, 0);
	XUI_TEST_CHECK(xuiInputPointerDown(pContext,
		tWorld.fX + tContent.fX + tRect.fX + 4.0f,
		tWorld.fY + tContent.fY + tRect.fY + 4.0f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && pProbe == NULL && tDestroy.iCount == 1 && tDestroy.iPassed,
		"event callback retains the complete node through clear and destruction");
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, 10.0f, 10.0f,
		XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"input remains usable after message list destruction");

cleanup:
	remove(sRoundTripPath);
	if ( pFont != NULL && tState.tProxy.fontDestroy != NULL ) {
		tState.tProxy.fontDestroy(&tState.tProxy, pFont);
		pFont = NULL;
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pTarget != NULL && tState.tProxy.surfaceDestroy != NULL ) {
		tState.tProxy.surfaceDestroy(&tState.tProxy, pTarget);
		pTarget = NULL;
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_message_list_test passed\n");
	return 0;
}
