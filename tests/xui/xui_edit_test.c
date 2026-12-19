#include "xui_internal.h"

#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_edit_test failed: %s\n", (msg)); \
			return 1; \
		} \
	} while ( 0 )

typedef struct xui_edit_test_event_t {
	int iCount;
	xui_edit_event_t tEvent;
} xui_edit_test_event_t;

static int xuiTestEditEvent(xui_widget pWidget,
	const xui_edit_event_t* pEvent, void* pUser)
{
	xui_edit_test_event_t* pState = (xui_edit_test_event_t*)pUser;

	(void)pWidget;
	if ( pState == NULL || pEvent == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pState->iCount++;
	pState->tEvent = *pEvent;
	return XUI_OK;
}

static void xuiTestEditTargetInit(xui_widget_t* pWidget,
	const xui_internal_edit_adapter_t* pAdapter, int iTabBehavior)
{
	pWidget->pEditAdapter = pAdapter;
	pWidget->tEditBehavior.iSize = sizeof(pWidget->tEditBehavior);
	pWidget->tEditBehavior.iTabBehavior = iTabBehavior;
}

int main(void)
{
	xui_internal_edit_adapter_t tAdapter;
	xui_context context;
	xui_widget hostA, hostB, targetA, targetB, targetC;
	xui_edit_test_event_t tEvent;
	int iRet;

	memset(&tAdapter, 0, sizeof(tAdapter));
	tAdapter.iCapabilities = XUI_EDIT_CAP_TEXT;
	XUI_TEST_CHECK(xuiCreateXge(&context) == XUI_OK, "create UI");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &hostA) == XUI_OK &&
		xuiWidgetCreate(context, &hostB) == XUI_OK &&
		xuiWidgetCreate(context, &targetA) == XUI_OK &&
		xuiWidgetCreate(context, &targetB) == XUI_OK &&
		xuiWidgetCreate(context, &targetC) == XUI_OK, "create delegates");
	xuiTestEditTargetInit(targetA, &tAdapter, XUI_EDIT_TAB_INSERT);
	xuiTestEditTargetInit(targetB, &tAdapter, XUI_EDIT_TAB_FOCUS);
	xuiTestEditTargetInit(targetC, &tAdapter, XUI_EDIT_TAB_INDENT);

	iRet = xuiInternalEditDelegate(hostA, targetA);
	XUI_TEST_CHECK(iRet == XUI_OK && hostA->pEditDelegate == targetA &&
		targetA->pEditOwner == hostA,
		"first delegate establishes both links");
	iRet = xuiInternalEditDelegate(hostB, targetB);
	XUI_TEST_CHECK(iRet == XUI_OK && hostB->pEditDelegate == targetB &&
		targetB->pEditOwner == hostB,
		"second delegate establishes both links");

	iRet = xuiInternalEditDelegate(hostA, targetB);
	XUI_TEST_CHECK(iRet == XUI_ERROR_ALREADY_INITIALIZED,
		"occupied delegate rejected");
	XUI_TEST_CHECK(hostA->pEditDelegate == targetA &&
		targetA->pEditOwner == hostA &&
		hostB->pEditDelegate == targetB && targetB->pEditOwner == hostB,
		"failed rebind preserves both existing relationships");
	XUI_TEST_CHECK(xuiEditGetCapabilities(hostA) == XUI_EDIT_CAP_TEXT &&
		xuiInternalEditHost(targetA) == hostA,
		"preserved delegate remains operational");

	memset(&tEvent, 0, sizeof(tEvent));
	XUI_TEST_CHECK(xuiEditSetEvent(hostA, xuiTestEditEvent, &tEvent) == XUI_OK, "set delegate event");
	iRet = xuiInternalEditEmitSized(targetA, XUI_EDIT_EVENT_TEXT_CHANGED,
		NULL, 7, 0, 0, 0, 0, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvent.iCount == 1 &&
		tEvent.tEvent.sText == NULL && tEvent.tEvent.iTextSize == 0,
		"null edit text cannot expose a positive byte count");
	iRet = xuiInternalEditEmitSized(targetA, XUI_EDIT_EVENT_TEXT_CHANGED,
		"abc", 2, 0, 0, 0, 0, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvent.iCount == 2 &&
		tEvent.tEvent.iTextSize == 2,
		"sized edit text preserves its explicit byte count");

	iRet = xuiInternalEditDelegate(hostA, targetC);
	XUI_TEST_CHECK(iRet == XUI_OK && targetA->pEditOwner == NULL &&
		hostA->pEditDelegate == targetC && targetC->pEditOwner == hostA &&
		hostA->tEditBehavior.iTabBehavior == XUI_EDIT_TAB_INDENT,
		"successful rebind updates links and behavior");
	xuiInternalEditUndelegate(hostA);
	XUI_TEST_CHECK(hostA->pEditDelegate == NULL && targetC->pEditOwner == NULL,
		"undelegate clears both links");

	XUI_TEST_CHECK(xuiDestroyChecked(context) == XUI_OK, "destroy UI");
	printf("xui_edit_test passed\n");
	return 0;
}
