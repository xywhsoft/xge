#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>

typedef struct test_t {
	xui_test_recorder_t hooks;
	xui_context pContext;
	xui_widget pOwner;
	xui_widget pPanel;
	xui_widget pOther;
	int iChanges;
	int iLeaf;
	int iDepth;
	int arrPath[3];
	int bOpenAtChange;
	xui_widget pFocusAtChange;
	int iRestoreAction;
	int iRestoreCalls;
	int iRestoreInitialLeaf;
	int iReentryResult;
} test_t;

#define CHECK(expr) do { if ( !(expr) ) { printf("  line %d: %s\n", __LINE__, #expr); return 0; } } while ( 0 )

enum {
	RESTORE_REDIRECT = 1,
	RESTORE_CLEAR,
	RESTORE_ABA,
	RESTORE_REPLACE,
	RESTORE_SAME
};

static void changed(xui_widget pWidget, int iLeaf, const int* arrPath, int iDepth, void* pUser)
{
	test_t* pTest = pUser;
	pTest->iChanges++;
	pTest->iLeaf = iLeaf;
	pTest->iDepth = iDepth;
	for ( int i = 0; i < iDepth && i < 3; i++ ) pTest->arrPath[i] = arrPath[i];
	pTest->bOpenAtChange = xuiCascaderIsOpen(pWidget);
	pTest->pFocusAtChange = xuiGetFocusWidget(pTest->pContext);
}

static int init(test_t* pTest)
{
	static const xui_cascader_item_t arrItems[] = {
		{"Root A", 1, -1, 0u, NULL},
		{"Root B", 2, -1, 0u, NULL},
		{"Disabled child", 10, 0, XUI_CASCADER_ITEM_DISABLED | XUI_CASCADER_ITEM_LEAF, NULL},
		{"Branch", 11, 0, 0u, NULL},
		{"Another child", 12, 0, XUI_CASCADER_ITEM_LEAF, NULL},
		{"First leaf", 111, 3, XUI_CASCADER_ITEM_LEAF, NULL},
		{"Second leaf", 112, 3, XUI_CASCADER_ITEM_LEAF, NULL},
		{"Other leaf", 21, 1, XUI_CASCADER_ITEM_LEAF, NULL}
	};
	xui_cascader_desc_t tDesc = {0};
	xui_widget pRoot;
	xui_context pContext;

	xuiTestRecorderInit(&pTest->hooks);
	CHECK(xuiCreate(&pTest->pContext) == XUI_OK);
	pContext = pTest->pContext;
	CHECK(xuiTestRecord(pContext, &pTest->hooks.hooks) == XUI_OK);
	CHECK(xuiInputViewport(pContext, 500, 320) == XUI_OK);
	CHECK(xuiWidgetCreate(pContext, &pRoot) == XUI_OK);
	CHECK(xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 500, 320}) == XUI_OK);
	CHECK(xuiSetRootWidget(pContext, pRoot) == XUI_OK);
	tDesc.iSize = sizeof(tDesc);
	tDesc.arrItems = arrItems;
	tDesc.iItemCount = (int)(sizeof(arrItems) / sizeof(arrItems[0]));
	tDesc.fColumnWidth = 100;
	CHECK(xuiCascaderCreate(pContext, &pTest->pOwner, &tDesc) == XUI_OK);
	CHECK(xuiWidgetSetRect(pTest->pOwner, (xui_rect_t){24, 24, 180, 30}) == XUI_OK);
	CHECK(xuiWidgetAddChild(pRoot, pTest->pOwner) == XUI_OK);
	CHECK(xuiCascaderSetChange(pTest->pOwner, changed, pTest) == XUI_OK);
	pTest->pPanel = xuiCascaderGetPanelWidget(pTest->pOwner);
	CHECK(pTest->pPanel != NULL);
	CHECK(xuiWidgetCreate(pContext, &pTest->pOther) == XUI_OK);
	CHECK(xuiWidgetSetFocusable(pTest->pOther, 1) == XUI_OK);
	CHECK(xuiWidgetSetRect(pTest->pOther, (xui_rect_t){400, 24, 70, 30}) == XUI_OK);
	CHECK(xuiWidgetAddChild(pRoot, pTest->pOther) == XUI_OK);
	CHECK(xuiLayout(pContext) == XUI_OK);
	return 1;
}

static int open_popup(test_t* pTest, int bSelected, int bHover)
{
	const int arrPath[] = {1, 11, 111};
	xui_context pContext = pTest->pContext;
	if ( bSelected ) CHECK(xuiCascaderSetSelectedPath(pTest->pOwner, arrPath, 3) == XUI_OK);
	if ( bHover ) CHECK(xuiCascaderSetExpandTrigger(pTest->pOwner, XUI_CASCADER_EXPAND_HOVER) == XUI_OK);
	CHECK(xuiSetFocusWidget(pContext, pTest->pOwner) == XUI_OK);
	CHECK(xuiCascaderOpen(pTest->pOwner) == XUI_OK && xuiLayout(pContext) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiGetFocusWidget(pContext) == pTest->pPanel);
	CHECK((xuiCascaderGetState(pTest->pOwner) & (XUI_CASCADER_STATE_OPEN | XUI_WIDGET_STATE_FOCUS)) ==
	      (XUI_CASCADER_STATE_OPEN | XUI_WIDGET_STATE_FOCUS));
	return 1;
}

static int key(test_t* pTest, int iKey)
{
	uint32_t iResult = 0;
	return xuiInputKeyDownEx(pTest->pContext, iKey, 0, &iResult) == XUI_OK &&
	       xuiDispatchPendingEvents(pTest->pContext) == XUI_OK && (iResult & XUI_INPUT_RESULT_CONSUMED) != 0u;
}

static int item_point(test_t* pTest, int iColumn, int iItem, int* pX, int* pY)
{
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pTest->pPanel);
	xui_rect_t tItem = xuiCascaderGetItemRect(pTest->pOwner, iColumn, iItem);
	CHECK(tItem.fW > 0 && tItem.fH > 0);
	*pX = (int)(tWorld.fX + tItem.fX + tItem.fW * 0.5f);
	*pY = (int)(tWorld.fY + tItem.fY + tItem.fH * 0.5f);
	return 1;
}

static int fractional_grid(test_t* pTest)
{
	static const xui_cascader_item_t items[] = {
		{"First", 1, 2, 0, NULL}, {"Other", 2, -1, 0, NULL}, {"Root", 1, -1, 0, NULL},
		{"Second", 2, 2, 0, NULL}, {"Third", 3, 2, 0, NULL}, {"Fourth", 4, 2, 0, NULL}
	};
	const int path[] = {1, 1};
	xui_widget owner = pTest->pOwner, panel = pTest->pPanel;
	xui_context ctx = pTest->pContext;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	CHECK(xuiCascaderSetItems(owner, items, 6) == XUI_OK);
	CHECK(xuiCascaderSetPopupSize(owner, 100.5f, 64, 0) == XUI_OK);
	CHECK(xuiCascaderSetMetrics(owner, 19.5f, 1) == XUI_OK);
	CHECK(xuiCascaderSetSelectedPath(owner, path, 2) == XUI_OK && open_popup(pTest, 0, 0));
	xui_rect_t world = xuiWidgetGetWorldRect(panel);
	int x = world.fX + 101, y = world.fY + 59;
	/* The last five pixels of the panel do not contain a rendered row. */
	CHECK(xuiWidgetGetAccessibleNode(panel, 6, &node) == XUI_OK && (node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN));
	CHECK(xuiInputPointerDown(ctx, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
	      xuiDispatchPendingEvents(ctx) == XUI_OK && !xuiGetPointerCapture(ctx));
	CHECK(xuiInputPointerUp(ctx, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
	      xuiDispatchPendingEvents(ctx) == XUI_OK && xuiCascaderIsOpen(owner) && !pTest->iChanges);
	xui_rect_t first = xuiCascaderGetItemRect(owner, 1, 0);
	xui_rect_t second = xuiCascaderGetItemRect(owner, 1, 3);
	CHECK(xuiCascaderGetItemRect(owner, 0, 2).fW == 101 && first.fX == 101 && first.fW == 100);
	CHECK(first.fY == 0 && first.fH == 20 && second.fY == 20 && second.fH == 19);
	CHECK(xuiWidgetGetAccessibleNode(panel, 4, &node) == XUI_OK && node.tBounds.fX == x &&
	      node.tBounds.fY == world.fY + 20 && node.tBounds.fW == 100 && node.tBounds.fH == 19);
	CHECK(xuiInputPointerWheel(ctx, x - 1, world.fY + 10, 0, -1, 0) == XUI_OK &&
	      xuiDispatchPendingEvents(ctx) == XUI_OK && xuiCascaderGetItemRect(owner, 1, 3).fY == 20);
	CHECK(xuiInputPointerWheel(ctx, x, world.fY + 10, 0, -1, 0) == XUI_OK &&
	      xuiDispatchPendingEvents(ctx) == XUI_OK && xuiCascaderGetItemRect(owner, 1, 3).fY == 0);
	CHECK(xuiInputPointerDown(ctx, x, y - 1, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
	      xuiDispatchPendingEvents(ctx) == XUI_OK && xuiGetPointerCapture(ctx) == panel);
	CHECK(xuiInputPointerUp(ctx, x, y - 1, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
	      xuiDispatchPendingEvents(ctx) == XUI_OK && pTest->iChanges == 1 && pTest->iLeaf == 5);
	return 1;
}

static int focus_reentry(test_t* pTest)
{
	xui_context pContext = pTest->pContext;
	CHECK(open_popup(pTest, 1, 0));
	CHECK(key(pTest, XUI_KEY_DOWN));
	CHECK(xuiSetFocusWidget(pContext, pTest->pOther) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiCascaderIsOpen(pTest->pOwner) && !(xuiCascaderGetState(pTest->pOwner) & XUI_WIDGET_STATE_FOCUS));
	CHECK(xuiSetFocusWidget(pContext, pTest->pOwner) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiCascaderIsOpen(pTest->pOwner) && (xuiCascaderGetState(pTest->pOwner) & XUI_WIDGET_STATE_FOCUS));
	CHECK(key(pTest, XUI_KEY_ENTER));
	CHECK(xuiCascaderGetSelectedLeaf(pTest->pOwner) == 6 && pTest->iChanges == 1);
	CHECK(pTest->iLeaf == 6 && pTest->iDepth == 3 && pTest->arrPath[0] == 1 &&
	      pTest->arrPath[1] == 11 && pTest->arrPath[2] == 112);
	CHECK(!pTest->bOpenAtChange && pTest->pFocusAtChange == pTest->pOwner);
	return 1;
}

static xui_rect_t change_during_restore(xui_widget pWidget, void* pUser)
{
	static const int arrCommit[] = {1, 11, 112};
	static const int arrRedirect[] = {2, 21};
	static const int arrReplacement[] = {42};
	static const xui_cascader_item_t tReplacement = {"Replacement", 42, -1, XUI_CASCADER_ITEM_LEAF, NULL};
	test_t* pTest = pUser;
	int iAction = pTest->iRestoreAction;

	if ( iAction != 0 && !xuiCascaderIsOpen(pWidget) && xuiGetFocusWidget(pTest->pContext) == pWidget ) {
		pTest->iRestoreAction = 0;
		pTest->iRestoreCalls++;
		pTest->iRestoreInitialLeaf = xuiCascaderGetSelectedLeaf(pWidget);
		switch ( iAction ) {
		case RESTORE_REDIRECT:
			pTest->iReentryResult = xuiCascaderSetSelectedPath(pWidget, arrRedirect, 2);
			break;
		case RESTORE_CLEAR:
		case RESTORE_ABA:
			pTest->iReentryResult = xuiCascaderClear(pWidget);
			if ( iAction == RESTORE_ABA && pTest->iReentryResult == XUI_OK ) {
				pTest->iReentryResult = xuiCascaderSetSelectedPath(pWidget, arrCommit, 3);
			}
			break;
		case RESTORE_REPLACE:
			pTest->iReentryResult = xuiCascaderSetItems(pWidget, &tReplacement, 1);
			if ( pTest->iReentryResult == XUI_OK ) {
				pTest->iReentryResult = xuiCascaderSetSelectedPath(pWidget, arrReplacement, 1);
			}
			break;
		case RESTORE_SAME:
			pTest->iReentryResult = xuiCascaderSetSelectedPath(pWidget, arrCommit, 3);
			break;
		}
	}
	return (xui_rect_t){0, 0, 1, 1};
}

static int restore_change(test_t* pTest, int iAction, int iExpectedLeaf, int iExpectedValue)
{
	int arrPath[3];
	int iDepth;
	CHECK(open_popup(pTest, 1, 0));
	CHECK(key(pTest, XUI_KEY_DOWN));
	CHECK(xuiWidgetSetImeMode(pTest->pOwner, XUI_IME_ENABLED) == XUI_OK);
	CHECK(xuiWidgetSetImeCandidateRect(pTest->pOwner, change_during_restore, pTest) == XUI_OK);
	pTest->iRestoreAction = iAction;
	CHECK(key(pTest, XUI_KEY_ENTER));
	CHECK(pTest->iRestoreCalls == 1 && pTest->iRestoreInitialLeaf == 6 && pTest->iReentryResult == XUI_OK);
	CHECK(!xuiCascaderIsOpen(pTest->pOwner) && xuiGetFocusWidget(pTest->pContext) == pTest->pOwner);
	CHECK(xuiCascaderGetSelectedLeaf(pTest->pOwner) == iExpectedLeaf);
	iDepth = xuiCascaderGetSelectedPath(pTest->pOwner, arrPath, 3);
	CHECK(iExpectedLeaf == -1 ? iDepth == 0 : iDepth > 0 && iDepth <= 3 && arrPath[iDepth - 1] == iExpectedValue);
	CHECK(pTest->iChanges == (iAction == RESTORE_SAME ? 1 : 0));
	return 1;
}

static int restore_redirect(test_t* pTest) { return restore_change(pTest, RESTORE_REDIRECT, 7, 21); }
static int restore_clear(test_t* pTest) { return restore_change(pTest, RESTORE_CLEAR, -1, 0); }
static int restore_aba(test_t* pTest) { return restore_change(pTest, RESTORE_ABA, 6, 112); }
static int restore_replace(test_t* pTest) { return restore_change(pTest, RESTORE_REPLACE, 0, 42); }
static int restore_same(test_t* pTest) { return restore_change(pTest, RESTORE_SAME, 6, 112); }

static void change_during_notification(xui_widget pWidget, int iLeaf, const int* arrPath, int iDepth, void* pUser)
{
	static const int arrRedirect[] = {2, 21};
	test_t* pTest = pUser;
	changed(pWidget, iLeaf, arrPath, iDepth, pUser);
	pTest->iReentryResult = xuiCascaderSetSelectedPath(pWidget, arrRedirect, 2);
}

static int notify_then_reenter(test_t* pTest)
{
	CHECK(open_popup(pTest, 1, 0));
	CHECK(xuiCascaderSetChange(pTest->pOwner, change_during_notification, pTest) == XUI_OK);
	CHECK(key(pTest, XUI_KEY_DOWN) && key(pTest, XUI_KEY_ENTER));
	CHECK(pTest->iChanges == 1 && pTest->iLeaf == 6 && pTest->iDepth == 3 && pTest->arrPath[2] == 112);
	CHECK(!pTest->bOpenAtChange && pTest->pFocusAtChange == pTest->pOwner);
	CHECK(pTest->iReentryResult == XUI_OK && xuiCascaderGetSelectedLeaf(pTest->pOwner) == 7);
	return 1;
}

static int keyboard_cascade(test_t* pTest)
{
	CHECK(open_popup(pTest, 0, 0));
	CHECK(key(pTest, XUI_KEY_ENTER) && xuiCascaderGetColumnCount(pTest->pOwner) == 2);
	CHECK(key(pTest, XUI_KEY_SPACE) && xuiCascaderGetColumnCount(pTest->pOwner) == 3);
	CHECK(pTest->iChanges == 0 && xuiCascaderGetSelectedLeaf(pTest->pOwner) == -1);
	CHECK(key(pTest, XUI_KEY_LEFT) && key(pTest, XUI_KEY_RIGHT));
	CHECK(key(pTest, XUI_KEY_ENTER) && pTest->iChanges == 1 && pTest->iLeaf == 5 && !pTest->bOpenAtChange);
	return 1;
}

static int selectable_branch(test_t* pTest)
{
	CHECK(xuiCascaderSetSelectAnyLevel(pTest->pOwner, 1) == XUI_OK);
	CHECK(open_popup(pTest, 0, 0));
	CHECK(key(pTest, XUI_KEY_ENTER));
	CHECK(pTest->iChanges == 1 && pTest->iLeaf == 0 && pTest->iDepth == 1 && pTest->arrPath[0] == 1);
	CHECK(!pTest->bOpenAtChange && pTest->pFocusAtChange == pTest->pOwner);
	return 1;
}

static int modified_commit_passes_through(test_t* pTest)
{
	xui_context pContext = pTest->pContext;
	uint32_t iResult = 0;
	CHECK(open_popup(pTest, 1, 0));
	CHECK(key(pTest, XUI_KEY_DOWN));
	CHECK(xuiInputKeyDownEx(pContext, XUI_KEY_ENTER, XUI_MOD_CTRL, &iResult) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK && iResult == 0u);
	CHECK(xuiCascaderIsOpen(pTest->pOwner) && pTest->iChanges == 0 && xuiGetFocusWidget(pContext) == pTest->pPanel);
	CHECK(key(pTest, XUI_KEY_ENTER) && pTest->iChanges == 1 && pTest->iLeaf == 6);
	return 1;
}

static int leave_preserves_cursor(test_t* pTest)
{
	xui_context pContext = pTest->pContext;
	int x, y;
	CHECK(open_popup(pTest, 1, 0));
	CHECK(item_point(pTest, 2, 6, &x, &y));
	CHECK(xuiInputPointerMove(pContext, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiInputPointerLeave(pContext) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(key(pTest, XUI_KEY_ENTER) && pTest->iChanges == 1 && pTest->iLeaf == 6);
	return 1;
}

static int hover_opens_current_branch(test_t* pTest)
{
	xui_context pContext = pTest->pContext;
	int x, y;
	CHECK(open_popup(pTest, 0, 1));
	CHECK(item_point(pTest, 0, 0, &x, &y));
	CHECK(xuiInputPointerMove(pContext, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiCascaderGetColumnCount(pTest->pOwner) == 2 && pTest->iChanges == 0);
	return 1;
}

static int hover_active_ancestor(test_t* pTest)
{
	xui_context pContext = pTest->pContext;
	int x, y;
	CHECK(open_popup(pTest, 1, 1));
	CHECK(item_point(pTest, 0, 0, &x, &y));
	CHECK(xuiInputPointerMove(pContext, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiCascaderGetColumnCount(pTest->pOwner) == 3);
	CHECK(item_point(pTest, 0, 1, &x, &y));
	CHECK(xuiInputPointerMove(pContext, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiCascaderGetColumnCount(pTest->pOwner) == 2 && xuiCascaderGetItemRect(pTest->pOwner, 1, 7).fW > 0);
	CHECK(pTest->iChanges == 0 && xuiCascaderGetSelectedLeaf(pTest->pOwner) == 5);
	return 1;
}

static int captured_drag(test_t* pTest)
{
	xui_context pContext = pTest->pContext;
	int x, y, xOther, yOther;
	CHECK(open_popup(pTest, 1, 1));
	CHECK(item_point(pTest, 2, 6, &x, &y) && item_point(pTest, 0, 1, &xOther, &yOther));
	CHECK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pTest->pPanel);
	CHECK(xuiInputPointerMoveEx(pContext, 9, XUI_POINTER_TYPE_PEN, xOther, yOther, 0) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK && xuiCascaderGetColumnCount(pTest->pOwner) == 3);
	CHECK(xuiInputPointerMove(pContext, xOther, yOther, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK && xuiCascaderGetColumnCount(pTest->pOwner) == 3);
	CHECK(xuiInputPointerMove(pContext, x, y, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL);
	CHECK(pTest->iChanges == 1 && pTest->iLeaf == 6 && !pTest->bOpenAtChange);
	return 1;
}

static int blur_cancels_capture(test_t* pTest)
{
	xui_context pContext = pTest->pContext;
	int x, y;
	CHECK(open_popup(pTest, 1, 0));
	CHECK(item_point(pTest, 2, 6, &x, &y));
	CHECK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pTest->pPanel);
	CHECK(xuiSetFocusWidget(pContext, pTest->pOther) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiGetPointerCapture(pContext) == NULL && xuiCascaderIsOpen(pTest->pOwner));
	CHECK(xuiSetFocusWidget(pContext, pTest->pPanel) == XUI_OK);
	CHECK(xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(pTest->iChanges == 0 && xuiCascaderGetSelectedLeaf(pTest->pOwner) == 5);
	return 1;
}

static int capture_loss_cancels_press(test_t* pTest)
{
	xui_context pContext = pTest->pContext;
	int x, y;
	CHECK(open_popup(pTest, 1, 1));
	CHECK(item_point(pTest, 2, 6, &x, &y));
	CHECK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pTest->pPanel);
	CHECK(xuiInputPointerCancelEx(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL);
	CHECK(xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiCascaderIsOpen(pTest->pOwner) && pTest->iChanges == 0 && xuiCascaderGetSelectedLeaf(pTest->pOwner) == 5);
	CHECK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pTest->pPanel);
	CHECK(xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(pTest->iChanges == 1 && pTest->iLeaf == 6 && !pTest->bOpenAtChange);
	return 1;
}

static int owner_release_state(test_t* pTest)
{
	xui_context pContext = pTest->pContext;
	CHECK(xuiInputPointerDown(pContext, 45, 40, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK && xuiCascaderIsOpen(pTest->pOwner));
	CHECK((xuiWidgetGetStateId(pTest->pOwner) & XUI_WIDGET_STATE_ACTIVE) != 0);
	CHECK(xuiInputPointerUp(pContext, 45, 40, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiWidgetGetStateId(pTest->pOwner) == xuiCascaderGetState(pTest->pOwner));
	CHECK((xuiWidgetGetStateId(pTest->pOwner) & XUI_WIDGET_STATE_ACTIVE) == 0);
	return 1;
}

int main(void)
{
	static const struct { const char* sName; int (*run)(test_t*); } arrTests[] = {
		{"fractional rows, column edges and empty panel space", fractional_grid},
		{"focus reentry commits current row", focus_reentry},
		{"focus restore can redirect without notifying", restore_redirect},
		{"focus restore can clear without notifying", restore_clear},
		{"focus restore ABA suppresses the original notification", restore_aba},
		{"focus restore can replace the model without notifying", restore_replace},
		{"focus restore reselecting the same row does not suppress notification", restore_same},
		{"issued notification allows intentional reentrant selection", notify_then_reenter},
		{"keyboard cascades through enabled children", keyboard_cascade},
		{"select-any-level commits a branch", selectable_branch},
		{"modified commit stays available to shortcuts", modified_commit_passes_through},
		{"pointer leave preserves keyboard cursor", leave_preserves_cursor},
		{"hover opens the initially current branch", hover_opens_current_branch},
		{"hover keeps the active ancestor's descendants", hover_active_ancestor},
		{"captured drag cannot switch branches", captured_drag},
		{"panel blur cancels capture without committing", blur_cancels_capture},
		{"capture loss cancels the old gesture and allows a new one", capture_loss_cancels_press},
		{"owner release clears active style state", owner_release_state}
	};
	int iFailures = 0;
	for ( size_t i = 0; i < sizeof(arrTests) / sizeof(arrTests[0]); i++ ) {
		test_t tTest = {0};
		int bPassed = init(&tTest) && arrTests[i].run(&tTest);
		printf("%s: %s\n", bPassed ? "PASS" : "FAIL", arrTests[i].sName);
		if ( tTest.pContext != NULL ) xuiDestroy(tTest.pContext);
		if ( !bPassed ) iFailures++;
	}
	return iFailures ? 1 : 0;
}
