#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>

#define CHECK(expr) do { if ( !(expr) ) { printf("  line %d: %s\n", __LINE__, #expr); return 0; } } while ( 0 )

enum { FIRST_ENABLED = 3, LAST_ENABLED = 6, FIRST_VALUE = 40, LAST_VALUE = 70 };

typedef struct test_t {
	xui_test_recorder_t hooks;
	xui_context pContext;
	xui_widget pOwner;
	xui_widget pPanel;
	int iChanges;
} test_t;

static void changed(xui_widget pWidget, int iLeaf, const int* arrPath, int iDepth, void* pUser)
{
	test_t* pTest = pUser;
	(void)pWidget;
	(void)iLeaf;
	(void)arrPath;
	(void)iDepth;
	pTest->iChanges++;
}

static int init(test_t* pTest)
{
	static const xui_cascader_item_t arrItems[] = {
		{"Disabled A", 10, -1, XUI_CASCADER_ITEM_DISABLED, NULL},
		{"Disabled B", 20, -1, XUI_CASCADER_ITEM_DISABLED, NULL},
		{"Disabled C", 30, -1, XUI_CASCADER_ITEM_DISABLED, NULL},
		{"First enabled", FIRST_VALUE, -1, 0u, NULL},
		{"Next enabled", 50, -1, 0u, NULL},
		{"Another enabled", 60, -1, 0u, NULL},
		{"Last enabled", LAST_VALUE, -1, 0u, NULL}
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
	tDesc.fItemHeight = 32;
	tDesc.fPopupMaxHeight = 64;
	CHECK(xuiCascaderCreate(pContext, &pTest->pOwner, &tDesc) == XUI_OK);
	CHECK(xuiWidgetSetRect(pTest->pOwner, (xui_rect_t){24, 24, 180, 32}) == XUI_OK);
	CHECK(xuiWidgetAddChild(pRoot, pTest->pOwner) == XUI_OK);
	CHECK(xuiCascaderSetChange(pTest->pOwner, changed, pTest) == XUI_OK);
	pTest->pPanel = xuiCascaderGetPanelWidget(pTest->pOwner);
	CHECK(pTest->pPanel != NULL && xuiLayout(pContext) == XUI_OK);
	CHECK(xuiSetFocusWidget(pContext, pTest->pOwner) == XUI_OK);
	return 1;
}

static int key(test_t* pTest, int iKey)
{
	uint32_t iResult = 0;
	return xuiInputKeyDownEx(pTest->pContext, iKey, 0, &iResult) == XUI_OK &&
	       xuiDispatchPendingEvents(pTest->pContext) == XUI_OK && (iResult & XUI_INPUT_RESULT_CONSUMED) != 0u;
}

static int open_with_keyboard(test_t* pTest)
{
	CHECK(key(pTest, XUI_KEY_ENTER) && xuiLayout(pTest->pContext) == XUI_OK);
	CHECK(xuiCascaderIsOpen(pTest->pOwner) && xuiGetFocusWidget(pTest->pContext) == pTest->pPanel);
	return 1;
}

static int row_visible(test_t* pTest, int iItem)
{
	xui_rect_t tRow = xuiCascaderGetItemRect(pTest->pOwner, 0, iItem);
	xui_rect_t tPanel = xuiWidgetGetWorldRect(pTest->pPanel);
	return tRow.fH > 0 && tRow.fY >= 0 && tRow.fY + tRow.fH <= tPanel.fH;
}

static int commit_initial_row(test_t* pTest)
{
	xui_rect_t tRow = xuiCascaderGetItemRect(pTest->pOwner, 0, FIRST_ENABLED);
	xui_rect_t tPanel = xuiWidgetGetWorldRect(pTest->pPanel);
	int bVisible = row_visible(pTest, FIRST_ENABLED);
	int iValue = 0;

	CHECK(xuiCascaderGetSelectedDepth(pTest->pOwner) == 0 && pTest->iChanges == 0);
	CHECK(key(pTest, XUI_KEY_ENTER));
	CHECK(!xuiCascaderIsOpen(pTest->pOwner) && xuiGetFocusWidget(pTest->pContext) == pTest->pOwner);
	CHECK(xuiCascaderGetSelectedPath(pTest->pOwner, &iValue, 1) == 1);
	CHECK(iValue == FIRST_VALUE && pTest->iChanges == 1);
	printf("  before Enter: target y=[%d, %d), panel y=[0, %d); committed value=%d\n",
	       tRow.fY, tRow.fY + tRow.fH, tPanel.fH, iValue);
	CHECK(bVisible);
	return 1;
}

static int first_open(test_t* pTest)
{
	return open_with_keyboard(pTest) && commit_initial_row(pTest);
}

static int reopen_after_escape(test_t* pTest)
{
	CHECK(open_with_keyboard(pTest));
	CHECK(key(pTest, XUI_KEY_END) && row_visible(pTest, LAST_ENABLED));
	CHECK(!row_visible(pTest, FIRST_ENABLED));
	CHECK(key(pTest, XUI_KEY_ESCAPE));
	CHECK(!xuiCascaderIsOpen(pTest->pOwner) && xuiGetFocusWidget(pTest->pContext) == pTest->pOwner);
	CHECK(xuiCascaderGetSelectedDepth(pTest->pOwner) == 0 && pTest->iChanges == 0);
	return open_with_keyboard(pTest) && commit_initial_row(pTest);
}

static int reopen_selected(test_t* pTest)
{
	const int iSelected = LAST_VALUE;
	int iValue = 0;

	CHECK(xuiCascaderSetSelectedPath(pTest->pOwner, &iSelected, 1) == XUI_OK);
	CHECK(open_with_keyboard(pTest) && row_visible(pTest, LAST_ENABLED));
	CHECK(key(pTest, XUI_KEY_HOME) && row_visible(pTest, FIRST_ENABLED));
	CHECK(!row_visible(pTest, LAST_ENABLED));
	CHECK(key(pTest, XUI_KEY_ESCAPE));
	CHECK(open_with_keyboard(pTest) && row_visible(pTest, LAST_ENABLED));
	CHECK(key(pTest, XUI_KEY_ENTER) && !xuiCascaderIsOpen(pTest->pOwner));
	CHECK(xuiCascaderGetSelectedPath(pTest->pOwner, &iValue, 1) == 1);
	CHECK(iValue == LAST_VALUE && pTest->iChanges == 0);
	return 1;
}

int main(void)
{
	static const struct { const char* sName; int (*run)(test_t*); } arrTests[] = {
		{"initial keyboard row after disabled roots", first_open},
		{"initial keyboard row after Escape and reopen", reopen_after_escape},
		{"selected keyboard row after Escape and reopen", reopen_selected}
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
