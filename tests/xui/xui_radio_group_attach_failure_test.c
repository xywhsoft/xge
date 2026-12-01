#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

enum { OPTION_COUNT = 17 };
enum attach_kind { WIDGET_APPEND, WIDGET_INSERT, ADD_RADIO, ADD_CARD, SET_CARD_GROUP };

typedef struct observer_t {
	xallocationbudget* pBudget;
	xallocationscope tScope;
	int iSourceCalls;
	int iDestinationCalls;
	int iOptionCalls;
	int bRemovalObserved;
	int bBudgetActive;
} observer_t;

static int g_failures;

#define CHECK(expr) do { \
	if ( !(expr) ) { ++g_failures; printf("FAIL [%s]: %s\n", sCase, #expr); } \
} while (0)
#define REQUIRE(expr) do { \
	int bOK = !!(expr); \
	if ( !bOK ) { ++g_failures; printf("FAIL [%s] setup: %s\n", sCase, #expr); goto done; } \
} while (0)

static int make_option(xui_context pContext, xui_widget* ppOption, int bCard, int bChecked)
{
	xui_check_card_desc_t tCard = {.iSize = sizeof(tCard), .bChecked = bChecked};
	xui_radio_desc_t tRadio = {.iSize = sizeof(tRadio), .bChecked = bChecked};
	return bCard ? xuiCheckCardCreate(pContext, ppOption, &tCard) :
		xuiRadioCreate(pContext, ppOption, &tRadio);
}

static int checked(xui_widget pOption, int bCard)
{
	return bCard ? xuiCheckCardGetChecked(pOption) : xuiRadioGetChecked(pOption);
}

static void source_changed(xui_widget pGroup, xui_widget pSelected, int iIndex, void* pUser)
{
	observer_t* p = pUser;
	++p->iSourceCalls;
	p->bRemovalObserved = pSelected == NULL && iIndex == -1 && xuiWidgetGetChildCount(pGroup) == 0;
	/* Start pressure after the old group has published removal. */
	if ( !p->bBudgetActive ) p->bBudgetActive = xrtAllocationBudgetEnter(p->pBudget, &p->tScope);
}

static void destination_changed(xui_widget pGroup, xui_widget pSelected, int iIndex, void* pUser)
{
	(void)pGroup;
	(void)pSelected;
	(void)iIndex;
	++((observer_t*)pUser)->iDestinationCalls;
}

static void option_changed(xui_widget pOption, int bChecked, void* pUser)
{
	(void)pOption;
	(void)bChecked;
	++((observer_t*)pUser)->iOptionCalls;
}

static int watch_option(xui_widget pOption, int bCard, observer_t* p)
{
	return bCard ? xuiCheckCardSetChange(pOption, option_changed, p) :
		xuiRadioSetChange(pOption, option_changed, p);
}

static void run_case(const char* sCase, enum attach_kind iKind, int bPending)
{
	xui_test_proxy_state_t tProxy;
	observer_t tObserver = {0};
	xallocationbudgetinfo tBudgetInfo = {.Size = sizeof(tBudgetInfo)};
	xui_context pContext = NULL;
	xui_widget pRoot, pGroup, pSource = NULL, pIncoming = NULL, pSelected;
	xui_widget arrOptions[OPTION_COUNT];
	xui_radio_group_desc_t tGroup = {.iSize = sizeof(tGroup),
		.iSelectedIndex = bPending ? OPTION_COUNT : -1};
	const int bTransfer = !bPending && iKind >= ADD_RADIO;
	const int bCard = iKind == WIDGET_INSERT || iKind == ADD_CARD || iKind == SET_CARD_GROUP;
	int iStatus, bSuccess, iExpectedIndex;

	xuiTestProxyInit(&tProxy);
	REQUIRE(xuiCreate(&pContext) == XUI_OK && xuiSetProxy(pContext, &tProxy.tProxy) == XUI_OK &&
		xuiInputViewport(pContext, 640, 1024) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiRadioGroupCreate(pContext, &pGroup, &tGroup) == XUI_OK && xuiWidgetAddChild(pRoot, pGroup) == XUI_OK);
	for ( int i = 0; i < OPTION_COUNT; ++i ) {
		REQUIRE(make_option(pContext, &arrOptions[i], i % 2, i == 0 && !bPending) == XUI_OK &&
			xuiWidgetAddChild(pGroup, arrOptions[i]) == XUI_OK && watch_option(arrOptions[i], i % 2, &tObserver) == XUI_OK);
	}
	REQUIRE(make_option(pContext, &pIncoming, bCard, !bPending) == XUI_OK &&
		watch_option(pIncoming, bCard, &tObserver) == XUI_OK &&
		xrtAllocationBudgetCreate(1, &tObserver.pBudget));
	if ( bTransfer ) {
		REQUIRE(xuiRadioGroupCreate(pContext, &pSource, NULL) == XUI_OK &&
			xuiWidgetAddChild(pRoot, pSource) == XUI_OK && xuiWidgetAddChild(pSource, pIncoming) == XUI_OK &&
			xuiRadioGroupGetSelectedWidget(pSource) == pIncoming &&
			xuiRadioGroupSetChange(pSource, source_changed, &tObserver) == XUI_OK);
	}
	REQUIRE(xuiRadioGroupSetChange(pGroup, destination_changed, &tObserver) == XUI_OK &&
		xuiRadioGroupGetSelectedWidget(pGroup) == (bPending ? NULL : arrOptions[0]) &&
		xuiLayout(pContext) == XUI_OK && xuiSetFocusWidget(pContext, arrOptions[0]) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK);
	if ( !bTransfer ) {
		tObserver.bBudgetActive = xrtAllocationBudgetEnter(tObserver.pBudget, &tObserver.tScope);
		REQUIRE(tObserver.bBudgetActive);
	}
	switch ( iKind ) {
	case WIDGET_APPEND: iStatus = xuiWidgetAddChild(pGroup, pIncoming); break;
	case WIDGET_INSERT: iStatus = xuiWidgetInsertBefore(pGroup, pIncoming, arrOptions[0]); break;
	case ADD_RADIO: iStatus = xuiRadioGroupAddRadio(pGroup, pIncoming); break;
	case ADD_CARD: iStatus = xuiRadioGroupAddCheckCard(pGroup, pIncoming); break;
	default: iStatus = xuiCheckCardSetRadioGroup(pIncoming, pGroup); break;
	}
	if ( bTransfer && tObserver.iSourceCalls != 0 ) CHECK(tObserver.bBudgetActive);
	if ( tObserver.bBudgetActive ) {
		REQUIRE(xrtAllocationBudgetLeave(&tObserver.tScope));
		tObserver.bBudgetActive = 0;
	}
	REQUIRE(xrtAllocationBudgetInfo(tObserver.pBudget, &tBudgetInfo));
	xrtClearError();
	bSuccess = iStatus == XUI_OK;
	pSelected = bSuccess ? pIncoming : (bPending ? NULL : arrOptions[0]);
	iExpectedIndex = bSuccess ? (iKind == WIDGET_INSERT ? 0 : OPTION_COUNT) : (bPending ? -1 : 0);
	printf("[%s] result=%d rejected=%llu attached=%d checked(incumbent/incoming)=%d/%d index=%d "
		"tab(incumbent/incoming)=%d/%d focus_kept=%d callbacks(source/destination/options)=%d/%d/%d\n",
		sCase, iStatus, (unsigned long long)tBudgetInfo.Rejections, xuiWidgetGetParent(pIncoming) == pGroup,
		checked(arrOptions[0], 0), checked(pIncoming, bCard), xuiRadioGroupGetSelectedIndex(pGroup),
		xuiWidgetGetTabStop(arrOptions[0]), xuiWidgetGetTabStop(pIncoming),
		xuiGetFocusWidget(pContext) == arrOptions[0], tObserver.iSourceCalls,
		tObserver.iDestinationCalls, tObserver.iOptionCalls);
	CHECK(bSuccess && tBudgetInfo.Rejections == 0);
	CHECK(xuiWidgetGetParent(pIncoming) == (bSuccess ? pGroup : pSource));
	CHECK(xuiWidgetGetChildCount(pGroup) == OPTION_COUNT + bSuccess);
	CHECK(!bCard || xuiCheckCardGetRadioGroup(pIncoming) == (bSuccess ? pGroup : pSource));
	CHECK(xuiRadioGroupGetSelectedWidget(pGroup) == pSelected);
	CHECK(xuiRadioGroupGetSelectedIndex(pGroup) == iExpectedIndex);
	CHECK(checked(pIncoming, bCard) == (bSuccess || !bPending));
	CHECK(xuiWidgetGetTabStop(pIncoming));
	for ( int i = 0; i < OPTION_COUNT; ++i ) {
		CHECK(checked(arrOptions[i], i % 2) == (!bSuccess && !bPending && i == 0));
		CHECK(xuiWidgetGetTabStop(arrOptions[i]) == (!bSuccess && i == 0));
	}
	CHECK(xuiGetFocusWidget(pContext) == arrOptions[0]);
	CHECK(tObserver.iDestinationCalls == 0 && tObserver.iOptionCalls == 0);
	if ( bTransfer ) {
		CHECK(tObserver.iSourceCalls == bSuccess && (!bSuccess || tObserver.bRemovalObserved));
		CHECK(xuiRadioGroupGetSelectedWidget(pSource) == (bSuccess ? NULL : pIncoming));
	}

done:
	if ( tObserver.bBudgetActive ) (void)xrtAllocationBudgetLeave(&tObserver.tScope);
	if ( tObserver.pBudget ) xrtAllocationBudgetFree(tObserver.pBudget);
	if ( pContext ) xuiDestroy(pContext);
}

int main(void)
{
	run_case("append checked Radio", WIDGET_APPEND, 0);
	run_case("insert checked CheckCard", WIDGET_INSERT, 0);
	run_case("transfer checked Radio", ADD_RADIO, 0);
	run_case("transfer checked CheckCard", ADD_CARD, 0);
	run_case("assign checked CheckCard", SET_CARD_GROUP, 0);
	run_case("add pending Radio", ADD_RADIO, 1);
	run_case("add pending CheckCard", ADD_CARD, 1);
	printf("RadioGroup attachment under allocation pressure: %d failures\n", g_failures);
	return g_failures != 0;
}
