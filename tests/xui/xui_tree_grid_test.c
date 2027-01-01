#include "xui_control_fixture.h"

static int events[6], lastId, lastColumn;
static xui_widget view;

static void notify(xui_widget widget, int event, int id, int col, int value, void* user)
{
	(void)value;
	CHECK(widget == w && user == events && event > 0 && event < 6);
	lastId = id;
	lastColumn = col;
	events[event]++;
}

static void click(float x, float y)
{
	OK(xuiInputPointerDown(ui, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(ui));
	OK(xuiInputPointerUp(ui, x, y, XUI_POINTER_BUTTON_LEFT, 0));
	OK(xuiDispatchPendingEvents(ui));
}

static void key(int code)
{
	OK(xuiInputKeyDown(ui, code, 0));
	OK(xuiDispatchPendingEvents(ui));
	OK(xuiInputKeyUp(ui, code, 0));
	OK(xuiDispatchPendingEvents(ui));
}

static xui_table_view_column_t columns[] = {
	{.sTitle = "Name", .fWidth = 142}, {.sTitle = "Count", .fWidth = 88, .iType = XUI_TABLE_CELL_TYPE_INT},
	{.sTitle = "Enabled", .fWidth = 112, .iType = XUI_TABLE_CELL_TYPE_BOOL}
};
#define NODE(id, parent, label, num) {id, parent, (const char*[]){label, num, "true"}, 3, 1, 0, 0}

static void verifyModel(void)
{
	xui_tree_node_state_t state;
	CHECK(xuiTreeGridGetNodeCount(w) == 7 && xuiTreeGridGetVisibleCount(w) == 7);
	OK(xuiTreeGridGetNodeState(w, 30, &state));
	CHECK(state.iParent == 20 && state.iDepth == 2 && !state.bHasChildren);
	CHECK(!strcmp(xuiTreeGridGetCellText(w, 30, 0), "Leaf"));
	CHECK(!strcmp(xuiTableViewGetColumn(view, 0)->sTitle, "Name"));
	CHECK(xuiTreeGridGetVisibleIndex(w, 0) == 0 && xuiTreeGridGetVisibleIndex(w, 30) == 2);
	CHECK(xuiTreeGridGetVisibleNode(w, 7) == -1 && !xuiTreeGridGetCellText(w, 999, 0));
	xui_tree_grid_node_t bad[] = {NODE(1, 2, "", ""), NODE(2, 1, "", "")};
	CHECK(xuiTreeGridSetNodes(w, bad, 2) == XUI_ERROR_INVALID_ARGUMENT);
	bad[1].iParent = -1;
	bad[0].iId = 2;
	CHECK(xuiTreeGridSetNodes(w, bad, 2) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiTreeGridSetNodes(w, bad, 1) == XUI_ERROR_INVALID_ARGUMENT);
	bad[0].iParent = 999;
	CHECK(xuiTreeGridSetNodes(w, bad, 1) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiTreeGridGetNodeCount(w) == 7 && xuiTableViewGetRowCount(view) == 7);
	CHECK(xuiTreeGridSetSelected(w, 40, -1) == XUI_ERROR_INVALID_STATE);
	OK(xuiTreeGridSetSelected(w, 30, 1));
	OK(xuiTreeGridSetExpanded(w, 0, 0));
	CHECK(xuiTreeGridGetVisibleCount(w) == 3 && xuiTreeGridGetVisibleIndex(w, 30) == -1);
	CHECK(xuiTreeGridGetSelected(w, NULL) == 0);
	OK(xuiTreeGridEnsureVisible(w, 30));
	CHECK(xuiTreeGridGetVisibleCount(w) == 7 && xuiTreeGridGetSelected(w, NULL) == 0);
	OK(xuiTreeGridSetAllExpanded(w, 0));
	CHECK(xuiTreeGridGetVisibleCount(w) == 2);
	OK(xuiTreeGridSetSelected(w, 30, 0));
	CHECK(xuiTreeGridGetVisibleIndex(w, 30) == 2);
	OK(xuiTreeGridSetAllExpanded(w, 1));
	OK(xuiTreeGridSetSort(w, 1, 0));
	CHECK(xuiTreeGridGetVisibleNode(w, 0) == 10);
	CHECK(xuiTreeGridGetVisibleNode(w, 1) == 60);
	CHECK(xuiTreeGridGetVisibleNode(w, 2) == 0);
	CHECK(xuiTreeGridGetVisibleNode(w, 3) == 50 && xuiTreeGridGetVisibleNode(w, 4) == 40);
	CHECK(xuiTreeGridGetVisibleNode(w, 5) == 20 && xuiTreeGridGetVisibleNode(w, 6) == 30);
	CHECK(xuiTreeGridGetSelected(w, NULL) == 30 && xuiTableViewGetSelectedRow(view) == 6);
	OK(xuiTreeGridSetCellText(w, 20, 1, "1"));
	CHECK(xuiTreeGridGetVisibleNode(w, 3) == 20 && xuiTreeGridGetVisibleNode(w, 4) == 30);
	OK(xuiTreeGridSetSort(w, -1, 0));
	CHECK(xuiTreeGridGetVisibleIndex(w, 30) == 2 && xuiTreeGridGetSelected(w, NULL) == 30);
	OK(xuiTreeGridSetSelected(w, -1, -1));
	OK(xuiTableViewSetOffset(view, 0, 0));
	CHECK(events[XUI_TREE_GRID_EVENT_SELECT] == 0 && events[XUI_TREE_GRID_EVENT_EXPAND] == 0);
}

static void verifyInteraction(void)
{
	draw(0);
	xui_rect_t r, origin = xuiWidgetGetWorldRect(w);
	OK(xuiTreeGridGetCellRect(w, 0, 0, &r));
	CHECK(r.fY > 20 && r.fW == 142);
	int id, col, glyph;
	OK(xuiTreeGridHitTest(w, r.fX + 12, r.fY + 12, &id, &col, &glyph));
	CHECK(id == 0 && col == 0 && glyph);
	OK(xuiTreeGridHitTest(w, 12, 4, &id, &col, &glyph));
	CHECK(id == -1 && col == -1 && !glyph);
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	OK(xuiWidgetGetAccessibleNode(view, 1, &node));
	CHECK(node.iState & XUI_ACCESSIBLE_STATE_EXPANDED);
	uint64_t old = node.iId;
	OK(xuiWidgetPerformAccessibleAction(view, old, XUI_ACCESSIBLE_ACTION_COLLAPSE, NULL));
	CHECK(xuiTreeGridGetVisibleCount(w) == 3 && events[XUI_TREE_GRID_EVENT_EXPAND] == 1);
	OK(xuiWidgetGetAccessibleNode(view, 1, &node));
	CHECK(node.iState & XUI_ACCESSIBLE_STATE_COLLAPSED);
	CHECK(node.iId != old);
	OK(xuiWidgetPerformAccessibleAction(view, node.iId, XUI_ACCESSIBLE_ACTION_EXPAND, NULL));
	CHECK(xuiWidgetPerformAccessibleAction(view, node.iId, XUI_ACCESSIBLE_ACTION_COLLAPSE, NULL) != XUI_OK);
	draw(0);
	int y = (int)(origin.fY + r.fY + 12), x = (int)(origin.fX + r.fX);
	click(x + 12, y);
	CHECK(events[XUI_TREE_GRID_EVENT_EXPAND] == 3 && lastId == 0 && xuiTreeGridGetVisibleCount(w) == 3);
	draw(0);
	click(x + 60, y);
	CHECK(xuiTreeGridGetSelected(w, NULL) == 0 && events[XUI_TREE_GRID_EVENT_SELECT] > 0);
	key(XUI_KEY_RIGHT);
	CHECK(xuiTreeGridGetVisibleCount(w) == 7);
	key(XUI_KEY_RIGHT);
	CHECK(xuiTreeGridGetSelected(w, NULL) == 20);
	key(XUI_KEY_RIGHT);
	CHECK(xuiTreeGridGetSelected(w, NULL) == 30);
	key(XUI_KEY_LEFT);
	CHECK(xuiTreeGridGetSelected(w, NULL) == 20);
	key(XUI_KEY_LEFT);
	CHECK(xuiTreeGridGetVisibleCount(w) == 6);
	key(XUI_KEY_DOWN);
	CHECK(xuiTreeGridGetSelected(w, NULL) == 50);
	key(XUI_KEY_DOWN);
	CHECK(xuiTreeGridGetSelected(w, NULL) == 10);
	key(XUI_KEY_SPACE);
	CHECK(xuiTreeGridGetVisibleCount(w) == 5);
	draw(0);
	click(x + 166, origin.fY + 12);
	CHECK(events[XUI_TREE_GRID_EVENT_SORT] == 1 && lastColumn == 1);
	CHECK(xuiTreeGridGetVisibleNode(w, 0) == 10 && xuiTreeGridGetSelected(w, NULL) == 10);
	OK(xuiTreeGridSetIndent(w, 24));
	CHECK(xuiTreeGridSetIndent(w, NAN) == XUI_ERROR_INVALID_ARGUMENT);
	OK(xuiTreeGridSetSort(w, -1, 0));
	OK(xuiTreeGridSetAllExpanded(w, 1));
	OK(xuiTableViewSetOffset(view, 0, 0));
	draw(0);
	OK(xuiTreeGridGetCellRect(w, 20, 0, &r));
	OK(xuiTreeGridHitTest(w, r.fX + 12, r.fY + 12, &id, &col, &glyph));
	CHECK(id == 20 && !glyph);
	OK(xuiTreeGridHitTest(w, r.fX + 36, r.fY + 12, &id, &col, &glyph));
	CHECK(id == 20 && glyph);
	OK(xuiTreeGridRemoveNode(w, 20));
	CHECK(xuiTreeGridGetNodeCount(w) == 5 && !xuiTreeGridGetCellText(w, 30, 0));
	xui_tree_grid_node_t more = NODE(70, 0, "Added", "3");
	OK(xuiTreeGridAddNode(w, &more));
	CHECK(xuiTreeGridGetVisibleIndex(w, 70) == 3 && xuiTreeGridGetNodeCount(w) == 6);
}

/* Compare local branch changes with the complete preorder after every edit.
 * Hidden descendants remember their own expansion state. */
static void verifyBranches(void)
{
	enum { COUNT = 48 };
	static const int parent[] = {-1, 0, 1, 1, 0, 4, 5, 0};
	xui_tree_grid_node_t rows[COUNT] = {0};
	for (int i = 0; i < COUNT; ++i) {
		rows[i].iId = i;
		rows[i].iParent = i % 8 ? i / 8 * 8 + parent[i % 8] : -1;
	}
	OK(xuiTreeGridSetNodes(w, rows, COUNT));
	OK(xuiTreeGridSetSelected(w, COUNT - 8, 0));
	unsigned seed = 73;
	for (int step = 0; step < 240; ++step) {
		seed = 1664525u * seed + 1013904223u;
		int id = (seed >> 12) % COUNT;
		if (step % 5) {
			rows[id].bExpanded ^= 1;
			OK(xuiTreeGridSetExpanded(w, id, rows[id].bExpanded));
		} else {
			OK(xuiTreeGridEnsureVisible(w, id));
			for (int p = rows[id].iParent; p >= 0; p = rows[p].iParent) rows[p].bExpanded = 1;
		}
		int visible = 0;
		for (int i = 0; i < COUNT; ++i) {
			int p = rows[i].iParent;
			while (p >= 0 && rows[p].bExpanded) p = rows[p].iParent;
			CHECK(xuiTreeGridGetVisibleIndex(w, i) == (p < 0 ? visible : -1));
			if (p < 0) CHECK(xuiTreeGridGetVisibleNode(w, visible++) == i);
		}
		CHECK(xuiTreeGridGetVisibleCount(w) == visible && xuiTableViewGetRowCount(view) == visible);
		CHECK(xuiTreeGridGetSelected(w, NULL) == COUNT - 8);
	}
}

static void verifyScale(void)
{
	enum { COUNT = 20000 };
	xui_tree_grid_node_t* nodes = calloc(COUNT, sizeof(*nodes));
	CHECK(nodes);
	for (int i = 0; i < COUNT; ++i)
		nodes[i] = (xui_tree_grid_node_t){.iId = i, .iParent = i - 1};
	OK(xuiTreeGridSetNodes(w, nodes, COUNT));
	CHECK(xuiTreeGridGetVisibleCount(w) == 1);
	free(nodes);
	OK(xuiTreeGridSetSelected(w, COUNT - 1, 0));
	draw(0);
	CHECK(xuiTableViewGetRowCount(view) == COUNT && xuiTableViewGetFirstVisible(view) > COUNT - 12);
	CHECK(xuiTableViewGetPaintVisibleCount(view) > 0 && xuiTableViewGetPaintVisibleCount(view) < 12);
	xui_tree_node_state_t state;
	OK(xuiTreeGridGetNodeState(w, COUNT - 1, &state));
	CHECK(state.iDepth == COUNT - 1);
	/* A deep branch still has a reachable expander in a narrow column. */
	xui_rect_t cell;
	int id, col, glyph;
	OK(xuiTreeGridGetCellRect(w, COUNT - 2, 0, &cell));
	OK(xuiTreeGridHitTest(w, cell.fX + cell.fW - 50, cell.fY + 12, &id, &col, &glyph));
	CHECK(id == COUNT - 2 && col == 0 && glyph);
	OK(xuiTreeGridSetExpanded(w, 0, 0));
	CHECK(xuiTreeGridGetSelected(w, NULL) == 0 && xuiTreeGridGetVisibleCount(w) == 1);
	OK(xuiTreeGridSetNodes(w, NULL, 0));
	CHECK(xuiTreeGridGetNodeCount(w) == 0 && xuiTreeGridGetSelected(w, NULL) == -1);
}

static void verifyColumn(void)
{
	xui_table_view_column_t setup[] = {
		{.sTitle = "Ref", .fWidth = 236}, {.sTitle = "Tree", .fWidth = 186}
	};
	const xui_tree_grid_node_t records[] = {
		{.iId = 4, .iParent = -1, .bExpanded = 1}, {.iId = 5, .iParent = 4}
	};
	OK(xuiTreeGridSetColumns(w, setup, 2, 1));
	OK(xuiTreeGridSetNodes(w, records, 2));
	CHECK(xuiTreeGridSetColumns(w, columns, 3, 0) == XUI_ERROR_INVALID_STATE);
	OK(xuiTableViewSetSelectionMode(view, XUI_TABLE_VIEW_SELECTION_CELL));
	draw(0);
	OK(xuiTreeGridSetSelected(w, 5, 1));
	draw(0);
	xui_rect_t cell;
	int id, col, glyph;
	OK(xuiTreeGridGetCellRect(w, 4, 1, &cell));
	CHECK(cell.fX < 200 && cell.fX > 0);
	OK(xuiTreeGridHitTest(w, cell.fX + 12, cell.fY + 12, &id, &col, &glyph));
	CHECK(id == 4 && col == 1 && glyph);
	xui_rect_t world = xuiWidgetGetWorldRect(w);
	click(world.fX + cell.fX + 12, world.fY + cell.fY + 12);
	CHECK(xuiTreeGridGetSelected(w, &col) == 4 && col == 1 && xuiTreeGridGetVisibleCount(w) == 1);
}

static void verifyEditor(void)
{
	xui_widget edit = NULL;
	xui_tree_grid_node_t rows[] = {NODE(11, -1, "Parent", "3"), NODE(22, 11, "Child", "8")};
	rows[0].bReadOnly = 1;
	xui_tree_grid_desc_t d = {.iSize = sizeof(d), .arrNodes = rows, .iNodeCount = 2,
		.arrColumns = columns, .iColumnCount = 3, .bCellSelection = 1, .bEditable = 1};
#if XUI_ENABLE_TABLE_GRID
	OK(xuiTreeGridCreate(ui, &edit, &d));
	w = edit;
	attach(4, 3, 306, 178);
	OK(xuiTreeGridSetOnEvent(w, notify, events));
	draw(0);
	CHECK(xuiTreeGridGetTableGrid(w));
	CHECK(!xuiTreeGridBeginEdit(w, 11, 2));
	CHECK(xuiTreeGridBeginEdit(w, 22, 2));
	CHECK(!strcmp(xuiTreeGridGetCellText(w, 22, 2), "false"));
	CHECK(lastId == 22 && lastColumn == 2 && events[XUI_TREE_GRID_EVENT_EDIT] == 1);
	CHECK(xuiTreeGridBeginEdit(w, 22, 0));
	CHECK(xuiTreeGridSetExpanded(w, 11, 0) == XUI_ERROR_BUSY);
	CHECK(xuiTreeGridRemoveNode(w, 22) == XUI_ERROR_BUSY);
	CHECK(xuiTreeGridEndEdit(w, 0));
	CHECK(!strcmp(xuiTreeGridGetCellText(w, 22, 0), "Child"));
	view = xuiTreeGridGetTableView(w);
	OK(xuiTableViewSetSelectionMode(view, XUI_TABLE_VIEW_SELECTION_ROW));
	OK(xuiTreeGridSetSelected(w, 22, 0));
	OK(xuiSetFocusWidget(ui, view));
	key(XUI_KEY_F2);
	CHECK(xuiTableGridIsEditing(xuiTreeGridGetTableGrid(w)));
	OK(xuiInputSetText(xuiGetFocusWidget(ui), "Renamed"));
	key(XUI_KEY_ENTER);
	CHECK(!strcmp(xuiTreeGridGetCellText(w, 22, 0), "Renamed"));
	CHECK(lastId == 22 && lastColumn == 0 && events[XUI_TREE_GRID_EVENT_EDIT] == 2);
	OK(xuiTreeGridSetExpanded(w, 11, 0));
	CHECK(xuiTreeGridGetVisibleCount(w) == 1);
	xui_tree_grid_node_t added = NODE(23, 11, "Zebra", "6");
	OK(xuiTreeGridAddNode(w, &added));
	OK(xuiTreeGridSetSort(w, 0, 0));
	CHECK(xuiTreeGridBeginEdit(w, 23, 0));
	OK(xuiInputSetText(xuiGetFocusWidget(ui), "Alpha"));
	CHECK(xuiTreeGridEndEdit(w, 1));
	draw(0);
	CHECK(xuiTreeGridGetVisibleIndex(w, 23) == 1 && xuiTreeGridGetSelected(w, NULL) == 23);
#else
	CHECK(xuiTreeGridCreate(ui, &edit, &d) == XUI_ERROR_UNSUPPORTED && !edit);
#endif
}

int main(void)
{
	start();
	char label[] = "Leaf", title[] = "Name";
	columns[0].sTitle = title;
	xui_tree_grid_node_t rows[] = {
		NODE(30, 20, label, "7"), NODE(0, -1, "Root", "12"), NODE(20, 0, "Folder", "10"),
		NODE(50, 0, "Second", "2"), NODE(40, 0, "Disabled", "2"),
		NODE(10, -1, "Other", "2"), NODE(60, 10, "Last", "3")
	};
	rows[4].bDisabled = 1;
	xui_tree_grid_desc_t d = {.iSize = sizeof(d), .arrColumns = columns, .iColumnCount = 3,
		.arrNodes = rows, .iNodeCount = 7};
	OK(xuiTreeGridCreate(ui, &w, &d));
	attach(6, 4, 300, 180);
	OK(xuiTreeGridSetOnEvent(w, notify, events));
	view = xuiTreeGridGetTableView(w);
	CHECK(view && !xuiTreeGridGetTableGrid(w));
	label[0] = title[0] = 'X';
	columns[0].sTitle = "Name";
	draw(0);
	verifyModel();
	verifyInteraction();
	verifyBranches();
	verifyScale();
	verifyColumn();
	xuiWidgetDestroy(w);
	verifyEditor();
	finish();
	puts("TreeGrid tests passed");
	return 0;
}
