#include "xui_internal.h"
#include "xui_control_pixel_test.h"

static void activate(xui_widget w, int index, int button, void* user)
{
	++*(int*)user;
}

static void select_node(xui_widget w, int id, void* user)
{
	++*(int*)user;
}

static void select_cell(xui_widget w, int row, int column, int mode, void* user)
{
	++*(int*)user;
}

static void hold(xui_context c, int key, uint32_t modifiers)
{
	for (int repeat = 0; repeat <= 1; ++repeat) {
		uint32_t result = 0;
		PIXEL_CHECK(xuiInternalInputNativeKeyDown(c, key, modifiers, repeat, &result) == XUI_OK &&
			(result & XUI_INPUT_RESULT_CONSUMED));
	}
	PIXEL_CHECK(xuiInputKeyUp(c, key, modifiers) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
}

int main(void)
{
	pixel_fixture_t f;
	if (!pixel_init(&f)) return 1;
	xui_context c = f.context;
	xui_widget list = NULL, tree = NULL, table = NULL, grid = NULL;
	int selected[3] = {0}, calls = 0;
	const char* items[] = {"A", "B", "C"};
	xui_list_view_desc_t l = {.iSize = sizeof(l), .arrItems = items, .iItemCount = 3,
		.arrSelected = selected, .iSelectionCount = 3, .iSelectionMode = XUI_SELECTION_MULTI};
	xui_tree_view_node_t nodes[10];
	for (int i = 0; i < 10; ++i)
		nodes[i] = (xui_tree_view_node_t){.iId = i + 1, .iParent = -1, .sText = "A", .bEnabled = 1, .bCheckReserved = 1};
	xui_tree_view_desc_t t = {.iSize = sizeof(t), .arrNodes = nodes, .iNodeCount = 10,
		.iSelectedId = 1, .fItemHeight = 17.65f, .fBorderWidth = 1};
	xui_table_view_column_t column = {.sTitle = "Name", .fWidth = 80};
	xui_table_view_row_t row = {0};
	xui_table_view_desc_t v = {.iSize = sizeof(v), .arrColumns = &column, .iColumnCount = 1,
		.arrRows = &row, .iRowCount = 1, .iSelectedRow = 0, .iSelectedColumn = 0};
	xui_inventory_grid_desc_t g = {.iSize = sizeof(g), .iSlotCount = 3, .bHasLayout = 1,
		.tLayout = {.iColumns = 3, .iSelectionMode = XUI_INVENTORY_SELECTION_MULTI, .fSlotSize = 20}};

	PIXEL_CHECK(xuiListViewCreate(c, &list, &l) == XUI_OK && xuiListViewSetActivate(list, activate, &calls) == XUI_OK);
	PIXEL_CHECK(xuiTreeViewCreate(c, &tree, &t) == XUI_OK && xuiTreeViewSetSelect(tree, select_node, &calls) == XUI_OK);
	PIXEL_CHECK(xuiTableViewCreate(c, &table, &v) == XUI_OK && xuiTableViewSetSelect(table, select_cell, &calls) == XUI_OK);
	PIXEL_CHECK(xuiInventoryGridCreate(c, &grid, &g) == XUI_OK &&
		xuiInventoryGridSetActivateCallback(grid, activate, &calls) == XUI_OK);
	xui_widget widgets[] = {list, tree, table, grid};
	for (int i = 0; i < 4; ++i) {
		PIXEL_CHECK(xuiWidgetAddChild(f.root, widgets[i]) == XUI_OK &&
			xuiWidgetSetRect(widgets[i], (xui_rect_t){0, i * 100, 160, 90}) == XUI_OK);
	}
	PIXEL_CHECK(xuiLayout(c) == XUI_OK && xuiRenderPrepare(c) == XUI_OK && xuiSetFocusWidget(c, list) == XUI_OK);
	PIXEL_CHECK(xuiListViewSetSelected(list, 0) == XUI_OK);
	hold(c, XUI_KEY_DOWN, XUI_MOD_CTRL);
	PIXEL_CHECK(xuiListViewGetFocusIndex(list) == 2);
	hold(c, XUI_KEY_SPACE, XUI_MOD_CTRL);
	PIXEL_CHECK(selected[0] && selected[2]);
	hold(c, XUI_KEY_ENTER, 0);
	hold(c, XUI_KEY_ENTER, 0);
	PIXEL_CHECK(calls == 2);

	PIXEL_CHECK(xuiSetFocusWidget(c, tree) == XUI_OK);
	calls = 0;
	hold(c, XUI_KEY_SPACE, 0);
	PIXEL_CHECK(xuiTreeViewGetNodeChecked(tree, 1));
	hold(c, XUI_KEY_ENTER, 0);
	PIXEL_CHECK(calls == 1);

	/* Five rows occupy 88.25 logical pixels and end at the 88th pixel. */
	PIXEL_CHECK(xuiTreeViewSetScroll(tree, 0) == XUI_OK);
	xui_rect_t page = xuiTreeViewGetViewportRect(tree), last = xuiTreeViewGetItemRect(tree, 4);
	PIXEL_CHECK(page.fH == 88 && last.fY + last.fH == page.fY + page.fH);
	PIXEL_CHECK(xuiInputKeyDown(c, XUI_KEY_PAGE_DOWN, 0) == XUI_OK && xuiTreeViewGetSelected(tree) == 6);
	PIXEL_CHECK(xuiInputKeyUp(c, XUI_KEY_PAGE_DOWN, 0) == XUI_OK);
	PIXEL_CHECK(xuiInputKeyDown(c, XUI_KEY_PAGE_UP, 0) == XUI_OK && xuiTreeViewGetSelected(tree) == 1);
	PIXEL_CHECK(xuiInputKeyUp(c, XUI_KEY_PAGE_UP, 0) == XUI_OK);

	PIXEL_CHECK(xuiSetFocusWidget(c, table) == XUI_OK && xuiTableViewSetSelectedCell(table, 0, 0) == XUI_OK);
	calls = 0;
	hold(c, XUI_KEY_ENTER, 0);
	PIXEL_CHECK(calls == 1);
	PIXEL_CHECK(xuiTableViewSetSelectionMode(table, XUI_TABLE_VIEW_SELECTION_ROW) == XUI_OK);
	calls = 0;
	hold(c, XUI_KEY_SPACE, 0);
	PIXEL_CHECK(calls == 1);

	PIXEL_CHECK(xuiSetFocusWidget(c, grid) == XUI_OK && xuiInventoryGridSetCurrent(grid, 0, 0) == XUI_OK);
	calls = 0;
	int before = xuiInventoryGridGetSelected(grid, 0);
	hold(c, XUI_KEY_SPACE, XUI_MOD_CTRL);
	PIXEL_CHECK(xuiInventoryGridGetSelected(grid, 0) != before);
	hold(c, XUI_KEY_ENTER, 0);
	PIXEL_CHECK(calls == 1);
	pixel_cleanup(&f);
	return pixel_result("xui_collection_keyboard_test");
}
