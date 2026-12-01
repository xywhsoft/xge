#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

typedef struct header_events_t {
	int iToggles;
	int iMenus;
	int iMenuRow;
} header_events_t;

static void onMessage(xui_widget pWidget, const xui_message_list_event_t* pEvent, void* pUser)
{
	header_events_t* pEvents = pUser;
	(void)pWidget;
	if ( pEvent->iEvent == XUI_MESSAGE_EVENT_TOGGLE ) pEvents->iToggles++;
	if ( pEvent->iEvent == XUI_MESSAGE_EVENT_CONTEXT_MENU ) {
		pEvents->iMenus++;
		pEvents->iMenuRow = pEvent->iIndex;
	}
}

int main(void)
{
	static const struct {
		const char* sName;
		int iButton, bBefore, bAfter;
	} arrCases[] = {
		{"middle on collapsed", XUI_POINTER_BUTTON_MIDDLE, 1, 1},
		{"middle on expanded", XUI_POINTER_BUTTON_MIDDLE, 0, 0},
		{"right on collapsed", XUI_POINTER_BUTTON_RIGHT, 1, 1},
		{"right on expanded", XUI_POINTER_BUTTON_RIGHT, 0, 0},
		{"left on collapsed", XUI_POINTER_BUTTON_LEFT, 1, 0},
		{"left on expanded", XUI_POINTER_BUTTON_LEFT, 0, 1},
	};
	static xui_test_proxy_state_t tProxy;
	xui_context pContext = NULL;
	xui_widget pList = NULL;
	xui_font pFont = NULL;
	xui_message_node_t tNode = {.iSize = sizeof(tNode), .iType = XUI_MESSAGE_NODE_AUXILIARY,
		.iFlags = XUI_MESSAGE_NODE_FLAG_COLLAPSIBLE, .sId = "details", .sTitle = "Details",
		.sText = "Transcript details\nwith a second line"};
	xui_message_list_desc_t tDesc = {.iSize = sizeof(tDesc), .arrNodes = &tNode, .iNodeCount = 1};
	header_events_t tEvents = {0};
	size_t i;
	int iFailures = 0, iRun = 0;

#define REQUIRE(expr) do { \
	if ( !(expr) ) { printf("FAIL fixture line %d: %s\n", __LINE__, #expr); iFailures++; goto cleanup; } \
} while (0)
	xuiTestProxyInit(&tProxy);
	REQUIRE(xuiCreate(&pContext) == XUI_OK &&
		xuiSetProxy(pContext, &tProxy.tProxy) == XUI_OK &&
		tProxy.tProxy.fontLoadMemory(&tProxy.tProxy, &pFont, NULL, 0, 16, 0) == XUI_OK &&
		xuiSetDefaultFont(pContext, pFont) == XUI_OK && xuiInputViewport(pContext, 400, 220) == XUI_OK &&
		xuiMessageListCreate(pContext, &pList, &tDesc) == XUI_OK &&
		xuiSetRootWidget(pContext, pList) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiMessageListSetEvent(pList, onMessage, &tEvents) == XUI_OK);
	for ( i = 0; i < sizeof(arrCases) / sizeof(arrCases[0]); ++i ) {
		xui_rect_t tWorld = xuiWidgetGetWorldRect(pList);
		xui_rect_t tContent = xuiWidgetGetContentRect(pList);
		xui_rect_t tBubble;
		int iX, iY, bOnPress, bOnRelease;
		int iButton = arrCases[i].iButton;
		int bMenu = iButton == XUI_POINTER_BUTTON_RIGHT;
		int bFold = iButton == XUI_POINTER_BUTTON_LEFT;

		REQUIRE(xuiMessageListSetNodeCollapsed(pList, tNode.sId, arrCases[i].bBefore) == XUI_OK);
		tBubble = xuiMessageListGetBubbleRect(pList, 0);
		iX = (int)(tWorld.fX + tContent.fX + tBubble.fX + 12.0f);
		iY = (int)(tWorld.fY + tContent.fY + tBubble.fY + 12.0f - xuiMessageListGetScroll(pList));
		REQUIRE(xuiMessageListGetNodeAt(pList, iX, iY) == 0 && xuiQueryCursor(pContext, iX, iY) == XUI_CURSOR_HAND);
		tEvents = (header_events_t){.iMenuRow = -1};
		REQUIRE(xuiInputPointerDown(pContext, iX, iY, iButton, iButton) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK);
		bOnPress = xuiMessageListGetNodeCollapsed(pList, tNode.sId);
		REQUIRE(xuiInputPointerUp(pContext, iX, iY, iButton, 0) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK);
		bOnRelease = xuiMessageListGetNodeCollapsed(pList, tNode.sId);
		iRun++;
		if ( (!bFold && bOnPress != arrCases[i].bBefore) || bOnRelease != arrCases[i].bAfter ||
		     tEvents.iToggles != bFold || tEvents.iMenus != bMenu || (bMenu && tEvents.iMenuRow != 0) ) {
			printf("FAIL %s: expected collapsed %d, got press=%d release=%d, toggle=%d, menu=%d (row=%d)\n",
				arrCases[i].sName, arrCases[i].bAfter, bOnPress, bOnRelease, tEvents.iToggles,
				tEvents.iMenus, tEvents.iMenuRow);
			iFailures++;
		}
		if ( bMenu ) {
			REQUIRE(xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0) == XUI_OK &&
				xuiDispatchPendingEvents(pContext) == XUI_OK &&
				xuiInputKeyUp(pContext, XUI_KEY_ESCAPE, 0) == XUI_OK &&
				xuiDispatchPendingEvents(pContext) == XUI_OK);
		}
	}
cleanup:
	if ( pContext ) xuiDestroy(pContext);
	if ( pFont ) tProxy.tProxy.fontDestroy(&tProxy.tProxy, pFont);
	printf("MessageList header buttons: %d case(s), %d failure(s)\n", iRun, iFailures);
	return iFailures != 0;
}
