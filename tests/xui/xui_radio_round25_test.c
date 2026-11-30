#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

static int g_checks;
static int g_failures;

#define CHECK(expr, label) do { \
	++g_checks; \
	if ( !(expr) ) { ++g_failures; printf("FAIL [%s]: %s\n", sCase, label); } \
} while (0)
#define REQUIRE(expr) do { \
	int bOK = !!(expr); CHECK(bOK, #expr); if ( !bOK ) goto done; \
} while (0)

enum { DISABLE = 1, HIDE, RESELECT, FOCUS_ELSEWHERE, DESTROY_DEST, MOVE_ELSEWHERE };

typedef struct fixture_t {
	xui_context pContext;
	xui_widget pRoot, pGroup, pDest, pElsewhere, pOption[3];
	xui_test_proxy_state_t tProxy;
	int bCard[3];
	int iOptionCalls[3];
	int iMutation, iMutationResult, iCalls, iIndex, iInvalidations;
	int iCancels, bArmedAtCancel;
	xui_widget pReported;
} fixture_t;

static int create_option(fixture_t* p, int i, int bCard)
{
	p->bCard[i] = bCard;
	if ( bCard ) {
		int iRet = xuiCheckCardCreate(p->pContext, &p->pOption[i], NULL);
		return iRet == XUI_OK ? xuiRadioGroupAddCheckCard(p->pGroup, p->pOption[i]) : iRet;
	}
	return xuiRadioGroupAddOption(p->pGroup, &p->pOption[i], NULL);
}

static int init(fixture_t* p, int bCardFirst)
{
	xuiTestProxyInit(&p->tProxy);
	return xuiCreate(&p->pContext) == XUI_OK &&
		xuiSetProxy(p->pContext, &p->tProxy.tProxy) == XUI_OK &&
		xuiInputViewport(p->pContext, 320, 240) == XUI_OK &&
		xuiWidgetCreate(p->pContext, &p->pRoot) == XUI_OK &&
		xuiSetRootWidget(p->pContext, p->pRoot) == XUI_OK &&
		xuiRadioGroupCreate(p->pContext, &p->pGroup, NULL) == XUI_OK &&
		xuiWidgetAddChild(p->pRoot, p->pGroup) == XUI_OK &&
		create_option(p, 0, bCardFirst) == XUI_OK &&
		create_option(p, 1, !bCardFirst) == XUI_OK &&
		create_option(p, 2, bCardFirst) == XUI_OK &&
		xuiRadioGroupSetSelectedIndex(p->pGroup, 0) == XUI_OK &&
		xuiLayout(p->pContext) == XUI_OK;
}

static int add_group(fixture_t* p, xui_widget* ppGroup)
{
	return xuiRadioGroupCreate(p->pContext, ppGroup, NULL) == XUI_OK &&
		xuiWidgetAddChild(p->pRoot, *ppGroup) == XUI_OK;
}

static int checked(fixture_t* p, int i)
{
	return p->bCard[i] ? xuiCheckCardGetChecked(p->pOption[i]) : xuiRadioGetChecked(p->pOption[i]);
}

static void option_changed(xui_widget pWidget, int bChecked, void* pUser)
{
	(void)pWidget;
	(void)bChecked;
	++*(int*)pUser;
}

static int watch_option(fixture_t* p, int i)
{
	return p->bCard[i] ? xuiCheckCardSetChange(p->pOption[i], option_changed, &p->iOptionCalls[i]) :
		xuiRadioSetChange(p->pOption[i], option_changed, &p->iOptionCalls[i]);
}

static int key(fixture_t* p, int iKey, int bDown)
{
	int iRet = bDown ? xuiInputKeyDown(p->pContext, iKey, 0) : xuiInputKeyUp(p->pContext, iKey, 0);
	return iRet == XUI_OK ? xuiDispatchPendingEvents(p->pContext) : iRet;
}

static void changed(xui_widget pGroup, xui_widget pSelected, int iIndex, void* pUser)
{
	fixture_t* p = pUser;

	p->iCalls++;
	p->iIndex = iIndex;
	p->pReported = pSelected;
	if ( iIndex == 1 ) {
		switch ( p->iMutation ) {
		case DISABLE: p->iMutationResult = xuiWidgetSetEnabled(pSelected, 0); break;
		case HIDE: p->iMutationResult = xuiWidgetSetVisible(pSelected, 0); break;
		case RESELECT: p->iMutationResult = xuiRadioGroupSetSelectedIndex(pGroup, 2); break;
		case FOCUS_ELSEWHERE: p->iMutationResult = xuiSetFocusWidget(p->pContext, p->pElsewhere); break;
		}
	} else if ( iIndex == -1 ) {
		if ( p->iMutation == DESTROY_DEST ) {
			xuiWidgetDestroy(p->pDest);
		} else if ( p->iMutation == MOVE_ELSEWHERE ) {
			p->iMutationResult = xuiWidgetAddChild(p->pElsewhere, p->pOption[0]);
		}
	}
}

static void invalidated(void* pUser)
{
	++((fixture_t*)pUser)->iInvalidations;
}

static void navigation(const char* sCase, int bCardFirst, int iMutation)
{
	fixture_t p = {.iMutation = iMutation, .iMutationResult = XUI_ERROR_INVALID_STATE};
	int iSelected = iMutation == RESELECT ? 2 : 1;
	int iEntry = (iMutation == DISABLE || iMutation == HIDE) ? 0 : iSelected;
	xui_widget pExpectedFocus;

	REQUIRE(init(&p, bCardFirst));
	if ( iMutation == FOCUS_ELSEWHERE ) {
		REQUIRE(xuiRadioCreate(p.pContext, &p.pElsewhere, NULL) == XUI_OK &&
			xuiWidgetAddChild(p.pRoot, p.pElsewhere) == XUI_OK);
	}
	REQUIRE(xuiSetFocusWidget(p.pContext, p.pOption[0]) == XUI_OK &&
		xuiDispatchPendingEvents(p.pContext) == XUI_OK &&
		xuiRadioGroupSetChange(p.pGroup, changed, &p) == XUI_OK);
	CHECK(key(&p, XUI_KEY_RIGHT, 1) == XUI_OK, "arrow completes despite application mutation");
	CHECK(p.iMutationResult == XUI_OK, "callback mutation completes");
	CHECK(p.iCalls == (iMutation == RESELECT ? 2 : 1), "outer and nested callback counts");
	CHECK(p.pReported == p.pOption[iSelected] && p.iIndex == iSelected, "last callback reports final selection/index");
	CHECK(xuiRadioGroupGetSelectedWidget(p.pGroup) == p.pOption[iSelected] &&
		!checked(&p, 0) && checked(&p, 1) == (iSelected == 1) && checked(&p, 2) == (iSelected == 2),
		"exactly the final option is checked");
	pExpectedFocus = iMutation == FOCUS_ELSEWHERE ? p.pElsewhere : p.pOption[iEntry];
	CHECK(xuiGetFocusWidget(p.pContext) == pExpectedFocus, "focus tracks final eligible selection or respects app focus");
	for ( int i = 0; i < 3; ++i ) {
		CHECK(xuiWidgetGetTabStop(p.pOption[i]) == (i == iEntry), "one eligible group Tab entry");
	}
	CHECK(key(&p, XUI_KEY_RIGHT, 0) == XUI_OK, "arrow release is harmless");

done:
	if ( p.pContext ) xuiDestroy(p.pContext);
}

static void transfer(const char* sCase, int bCardFirst, int iMutation)
{
	fixture_t p = {.iMutation = iMutation, .iMutationResult = XUI_ERROR_INVALID_STATE};
	xui_lifetime_link_t tLink = {0};
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	int iRet;

	REQUIRE(init(&p, bCardFirst) && add_group(&p, &p.pDest));
	if ( iMutation == MOVE_ELSEWHERE ) REQUIRE(add_group(&p, &p.pElsewhere));
	REQUIRE(xuiRadioGroupSetChange(p.pGroup, changed, &p) == XUI_OK &&
		xuiWidgetLifetimeWatch(p.pDest, &tLink, invalidated, &p) == XUI_OK && watch_option(&p, 0) == XUI_OK);
	iRet = bCardFirst ? xuiRadioGroupAddCheckCard(p.pDest, p.pOption[0]) :
		xuiRadioGroupAddRadio(p.pDest, p.pOption[0]);
	CHECK(iRet == XUI_OK, "callback may cancel the outer transfer");
	CHECK(p.iCalls == 1 && p.iIndex == -1 && p.pReported == NULL, "old group reports removal once");
	CHECK(xuiRadioGroupGetSelectedIndex(p.pGroup) == -1 && xuiWidgetGetTabStop(p.pOption[1]),
		"old group becomes empty and exposes the first eligible Tab entry");
	CHECK(checked(&p, 0) && p.iOptionCalls[0] == 0, "moving preserves the option's checked state without an option change");
	CHECK(xuiRadioGroupSetSelectedWidget(p.pGroup, p.pOption[0]) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiRadioGroupGetSelectedWidget(p.pGroup) == NULL && p.iCalls == 1,
		"old membership handle cannot select or republish in the original group");
	if ( iMutation == DESTROY_DEST ) {
		CHECK(p.iInvalidations == 1 && xuiWidgetGetParent(p.pOption[0]) == NULL,
			"destination destruction leaves the live option detached");
	} else {
		CHECK(p.iMutationResult == XUI_OK && xuiWidgetGetParent(p.pOption[0]) == p.pElsewhere,
			"callback reparenting is preserved");
		CHECK(xuiRadioGroupGetSelectedWidget(p.pElsewhere) == p.pOption[0] &&
			xuiRadioGroupGetSelectedWidget(p.pDest) == NULL, "only the callback destination owns the selection");
	}
	CHECK(xuiWidgetGetAccessibleNode(p.pOption[0], 0, &tNode) == XUI_OK &&
		tNode.iRole == ((bCardFirst && iMutation == DESTROY_DEST) ?
			XUI_ACCESSIBLE_ROLE_CHECKBOX : XUI_ACCESSIBLE_ROLE_RADIO_BUTTON),
		"retained option has the accessible role of its current membership");

done:
	xuiLifetimeUnwatch(&tLink);
	if ( p.pContext ) xuiDestroy(p.pContext);
}

static int option_armed(const fixture_t* p)
{
	return ((p->bCard[1] ? xuiCheckCardGetState(p->pOption[1]) : xuiRadioGetState(p->pOption[1])) &
		XUI_WIDGET_STATE_ACTIVE) != 0;
}

static void cancel_scope(xui_widget pWidget, void* pUser)
{
	fixture_t* p = pUser;

	(void)pWidget;
	p->iCancels++;
	p->bArmedAtCancel = option_armed(p);
}

static void escape_key(const char* sCase, int iKey, int bCard)
{
	fixture_t p = {0};
	REQUIRE(init(&p, !bCard) &&
		xuiWidgetSetFocusScope(p.pGroup, 1) == XUI_OK &&
		xuiWidgetSetCancelAction(p.pGroup, cancel_scope, &p) == XUI_OK);
	REQUIRE(xuiSetFocusWidget(p.pContext, p.pOption[1]) == XUI_OK &&
		xuiDispatchPendingEvents(p.pContext) == XUI_OK &&
		xuiRadioGroupSetChange(p.pGroup, changed, &p) == XUI_OK && watch_option(&p, 1) == XUI_OK);
	CHECK(key(&p, iKey, 1) == XUI_OK, "arm activation");
	CHECK(option_armed(&p), "armed visual");
	CHECK(key(&p, XUI_KEY_ESCAPE, 1) == XUI_OK, "cancel activation");
	CHECK(!option_armed(&p), "cancel clears the armed visual");
	CHECK(p.iCancels == 1 && !p.bArmedAtCancel, "focus scope receives Escape once after the control is disarmed");
	CHECK(key(&p, iKey, 1) == XUI_OK && key(&p, iKey, 0) == XUI_OK &&
		key(&p, XUI_KEY_ESCAPE, 0) == XUI_OK, "repeat and release canceled activation");
	CHECK(!checked(&p, 1) && p.iOptionCalls[1] == 0 && checked(&p, 0) && p.iCalls == 0,
		"canceled key does not select or notify");
	CHECK(key(&p, iKey, 1) == XUI_OK && key(&p, iKey, 0) == XUI_OK, "fresh activation works");
	CHECK(checked(&p, 1) && p.iOptionCalls[1] == 1 && !checked(&p, 0) && p.iCalls == 1,
		"fresh key selects and notifies exactly once");

done:
	if ( p.pContext ) xuiDestroy(p.pContext);
}

static void navigation_order(void)
{
	const char* sCase = "mixed navigation and Tab";
	fixture_t p = {0};
	xui_widget pAfter = NULL;
	xui_widget pDecoration = NULL;
	int iCalls;

	REQUIRE(init(&p, 0) &&
		xuiWidgetCreate(p.pContext, &pDecoration) == XUI_OK &&
		xuiWidgetInsertBefore(p.pGroup, pDecoration, p.pOption[1]) == XUI_OK &&
		xuiRadioCreate(p.pContext, &pAfter, NULL) == XUI_OK &&
		xuiWidgetAddChild(p.pRoot, pAfter) == XUI_OK &&
		xuiWidgetSetFocusable(p.pOption[1], 0) == XUI_OK &&
		xuiRadioGroupSetChange(p.pGroup, changed, &p) == XUI_OK &&
		xuiSetFocusWidget(p.pContext, NULL) == XUI_OK);
	CHECK(key(&p, XUI_KEY_TAB, 1) == XUI_OK &&
		xuiGetFocusWidget(p.pContext) == p.pOption[0], "Tab enters on the selected option");
	CHECK(key(&p, XUI_KEY_TAB, 0) == XUI_OK, "release Tab");
	CHECK(key(&p, XUI_KEY_RIGHT, 1) == XUI_OK &&
		xuiGetFocusWidget(p.pContext) == p.pOption[2] && p.iIndex == 2 && p.iCalls == 1,
		"skips a non-option child and non-focusable member without changing public index semantics");
	CHECK(key(&p, XUI_KEY_RIGHT, 0) == XUI_OK, "release Right");
	REQUIRE(xuiRadioGroupSetSelectedIndex(p.pGroup, 2) == XUI_OK &&
		xuiSetFocusWidget(p.pContext, p.pOption[2]) == XUI_OK);
	iCalls = p.iCalls;
	CHECK(key(&p, XUI_KEY_DOWN, 1) == XUI_OK &&
		xuiGetFocusWidget(p.pContext) == p.pOption[0] && p.iIndex == 0 && p.iCalls == iCalls + 1,
		"wraps forward at the last member");
	CHECK(key(&p, XUI_KEY_DOWN, 0) == XUI_OK, "release Down");
	CHECK(key(&p, XUI_KEY_UP, 1) == XUI_OK &&
		xuiGetFocusWidget(p.pContext) == p.pOption[2] && p.iIndex == 2 && p.iCalls == iCalls + 2,
		"wraps backward at the first member");
	CHECK(key(&p, XUI_KEY_UP, 0) == XUI_OK, "release Up");
	CHECK(key(&p, XUI_KEY_TAB, 1) == XUI_OK &&
		xuiGetFocusWidget(p.pContext) == pAfter && p.iCalls == iCalls + 2, "Tab leaves the group without a selection change");

done:
	if ( p.pContext ) xuiDestroy(p.pContext);
}

static void cache_and_geometry(void)
{
	const char* sCase = "mixed layout and caches";
	fixture_t p = {0};
	const float arrDpi[] = {1.0f, 1.25f, 1.5f, 2.0f};
	int iCold[2] = {0}, iWarm[2] = {0};
	xui_surface arrCache[2];
	xui_rect_t tBefore, tAfter, tCorner;

	REQUIRE(init(&p, 0) &&
		xuiWidgetSetRect(p.pGroup, (xui_rect_t){10, 12, 260, 180}) == XUI_OK &&
		xuiRadioGroupSetGap(p.pGroup, 7) == XUI_OK);
	for ( int i = 0; i < 4; ++i ) {
		int bRow = i % 2;
		REQUIRE(xuiInputDpi(p.pContext, arrDpi[i]) == XUI_OK &&
			xuiRadioGroupSetOrientation(p.pGroup,
				bRow ? XUI_RADIO_GROUP_HORIZONTAL : XUI_RADIO_GROUP_VERTICAL) == XUI_OK &&
			xuiLayout(p.pContext) == XUI_OK && xuiRenderPrepare(p.pContext) == XUI_OK);
		tBefore = xuiWidgetGetRect(p.pOption[0]);
		tAfter = xuiWidgetGetRect(p.pOption[1]);
		CHECK(xuiGetVirtualDpi(p.pContext) == arrDpi[i], "virtual DPI applied");
		CHECK(bRow ? tAfter.fX == tBefore.fX + tBefore.fW + 7 :
			tAfter.fY == tBefore.fY + tBefore.fH + 7, "orientation and gap match option geometry");
		tCorner = xuiCheckCardGetCornerRect(p.pOption[1]);
		CHECK(tCorner.fX >= 0 && tCorner.fY >= 0 && tCorner.fW > 0 && tCorner.fH > 0 &&
			tCorner.fX + tCorner.fW <= tAfter.fW && tCorner.fY + tCorner.fH <= tAfter.fH,
			"CheckCard corner fits local geometry");
		for ( int j = 0; j < 2; ++j ) {
			arrCache[j] = xuiWidgetGetCacheSurface(p.pOption[j], xuiWidgetGetStateId(p.pOption[j]));
			REQUIRE(arrCache[j] != NULL);
			iCold[j] += xuiTestSurfaceGetDrawCount(arrCache[j]);
			xuiTestSurfaceReset(arrCache[j]);
		}
		xuiTestProxyResetTextCounters(&p.tProxy);
		REQUIRE(xuiRenderPrepare(p.pContext) == XUI_OK);
		for ( int j = 0; j < 2; ++j ) {
			int iDraws = xuiTestSurfaceGetDrawCount(arrCache[j]);
			iWarm[j] += iDraws;
			CHECK(iDraws == 0, "warm cache does not redraw");
		}
		CHECK(xuiTestProxyGetTextMeasureCount(&p.tProxy) == 0, "warm cache does not remeasure");
	}
	CHECK(iCold[0] > 0 && iCold[1] > 0, "both cold cache counters recorded draws");
	printf("Mixed geometry: 4 virtual DPIs, radio/card cold draws %d/%d, warm draws %d/%d\n",
		iCold[0], iCold[1], iWarm[0], iWarm[1]);

done:
	if ( p.pContext ) xuiDestroy(p.pContext);
}

static void selection_work(void)
{
	enum { NUM_OPTIONS = 32, NUM_CHANGES = 128, NUM_NOOPS = 32 };
	const char* sCase = "32-member mixed group";
	fixture_t p = {0};
	xui_widget arrOptions[NUM_OPTIONS];
	int iOptionCalls = 0;

	REQUIRE(init(&p, 0) && add_group(&p, &p.pDest));
	for ( int i = 0; i < NUM_OPTIONS; ++i ) {
		if ( i % 2 ) {
			REQUIRE(xuiCheckCardCreate(p.pContext, &arrOptions[i], NULL) == XUI_OK &&
				xuiRadioGroupAddCheckCard(p.pDest, arrOptions[i]) == XUI_OK &&
				xuiCheckCardSetChange(arrOptions[i], option_changed, &iOptionCalls) == XUI_OK);
		} else {
			REQUIRE(xuiRadioGroupAddOption(p.pDest, &arrOptions[i], NULL) == XUI_OK &&
				xuiRadioSetChange(arrOptions[i], option_changed, &iOptionCalls) == XUI_OK);
		}
	}
	REQUIRE(xuiRadioGroupSetSelectedIndex(p.pDest, NUM_OPTIONS - 1) == XUI_OK &&
		xuiRadioGroupSetChange(p.pDest, changed, &p) == XUI_OK);
	iOptionCalls = 0;
	for ( int i = 0; i < NUM_CHANGES; ++i ) {
		int iIndex = i % NUM_OPTIONS;
		REQUIRE(xuiRadioGroupSetSelectedIndex(p.pDest, iIndex) == XUI_OK);
		CHECK(p.iCalls == i + 1 && iOptionCalls == 2 * (i + 1) &&
			p.iIndex == iIndex && p.pReported == arrOptions[iIndex],
			"one group notification and two option notifications per change");
	}
	for ( int i = 0; i < NUM_NOOPS; ++i ) {
		REQUIRE(xuiRadioGroupSetSelectedWidget(p.pDest, arrOptions[NUM_OPTIONS - 1]) == XUI_OK);
	}
	CHECK(p.iCalls == NUM_CHANGES && iOptionCalls == 2 * NUM_CHANGES, "no notifications for same-selection calls");
	for ( int i = 0; i < NUM_OPTIONS; ++i ) {
		int bChecked = (i % 2) ? xuiCheckCardGetChecked(arrOptions[i]) : xuiRadioGetChecked(arrOptions[i]);
		CHECK(bChecked == (i == NUM_OPTIONS - 1) && xuiWidgetGetTabStop(arrOptions[i]) == bChecked,
			"final group has exactly one checked option and Tab stop");
	}
	printf("Mixed group: %d changes, %d repeats, %d group callbacks, %d option callbacks\n",
		NUM_CHANGES, NUM_NOOPS, p.iCalls, iOptionCalls);

done:
	if ( p.pContext ) xuiDestroy(p.pContext);
}

int main(void)
{
	navigation("Radio -> disabled card", 0, DISABLE);
	navigation("CheckCard -> hidden radio", 1, HIDE);
	navigation("Radio -> nested selection", 0, RESELECT);
	navigation("CheckCard -> explicit focus", 1, FOCUS_ELSEWHERE);
	transfer("Radio -> destroyed group", 0, DESTROY_DEST);
	transfer("CheckCard -> destroyed group", 1, DESTROY_DEST);
	transfer("Radio -> callback reparent", 0, MOVE_ELSEWHERE);
	transfer("CheckCard -> callback reparent", 1, MOVE_ELSEWHERE);
	escape_key("Radio Space Escape", XUI_KEY_SPACE, 0);
	escape_key("CheckCard Space Escape", XUI_KEY_SPACE, 1);
	escape_key("CheckCard Enter Escape", XUI_KEY_ENTER, 1);
	navigation_order();
	cache_and_geometry();
	selection_work();
	printf("Radio/RadioGroup/CheckCard round25: %d assertions, %d failures\n", g_checks, g_failures);
	return g_failures != 0;
}
