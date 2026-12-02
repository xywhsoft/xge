#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

enum { ROWS = 16, COLS = 6, ROW = 7, ROW_HEIGHT = 24, COLUMN_WIDTH = 80 };

typedef struct fixture_t {
	xui_context ui;
	xui_widget root;
	xui_widget table;
	xui_test_proxy_state_t proxy;
	xui_table_view_column_t columns[COLS];
	const char* label;
	int provider_calls;
	int disabled_column;
	int merge_selected;
	int select_row_on_read;
	int reentered;
	int selects, select_row, select_column;
	int contexts, context_part, context_row, context_column;
	int writes, changes;
} fixture_t;

static int failures, checks;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "%s line %d: %s\n", f->label, __LINE__, #expr); } } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)
#define REQUIRE(expr) do { int previous = failures; CHECK(expr); if (failures != previous) goto done; } while (0)

static int count_rows(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return ROWS;
}

static int get_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	fixture_t* f = user;
	++f->provider_calls;
	if (f->select_row_on_read) {
		f->select_row_on_read = 0;
		++f->reentered;
		OK(xuiTableViewSetSelectedRow(widget, 1));
	}
	if (f->merge_selected && row == ROW && column == 2) cell->iColSpan = 2;
	cell->bDisabled = column == f->disabled_column;
	cell->sText = "original";
	return 1;
}

static void set_cell(xui_widget widget, int row, int column, const char* text, int type, void* user)
{
	(void)widget; (void)row; (void)column; (void)text; (void)type;
	++((fixture_t*)user)->writes;
}

static void changed(xui_widget widget, int row, int column, const char* text, int type, void* user)
{
	(void)widget; (void)row; (void)column; (void)text; (void)type;
	++((fixture_t*)user)->changes;
}

static void selected(xui_widget widget, int row, int column, int mode, void* user)
{
	fixture_t* f = user;
	CHECK(widget == f->table && mode == XUI_TABLE_VIEW_SELECTION_CELL);
	++f->selects;
	f->select_row = row;
	f->select_column = column;
}

static int context_menu(xui_widget widget, int part, int row, int column, float x, float y, void* user)
{
	fixture_t* f = user;
	(void)widget; (void)x; (void)y;
	++f->contexts;
	f->context_part = part;
	f->context_row = row;
	f->context_column = column;
	return XUI_EVENT_DISPATCH_STOP;
}

static int setup(fixture_t* f, const char* label)
{
	f->label = label;
	f->disabled_column = -1;
	for (int i = 0; i < COLS; ++i) {
		f->columns[i] = (xui_table_view_column_t){.iId = i + 1, .sTitle = "Column",
			.fWidth = COLUMN_WIDTH, .bVisibleSet = 1, .bVisible = 1};
	}
	xuiTestProxyInit(&f->proxy);
	return xuiCreate(&f->ui) == XUI_OK && xuiSetProxy(f->ui, &f->proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(f->ui, 320, 240) == XUI_OK && xuiWidgetCreate(f->ui, &f->root) == XUI_OK &&
		xuiSetRootWidget(f->ui, f->root) == XUI_OK && xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK;
}

static int attach(fixture_t* f, xui_widget widget)
{
	return xuiWidgetAddChild(f->root, widget) == XUI_OK &&
		xuiWidgetSetRect(widget, (xui_rect_t){10, 10, 190, 150}) == XUI_OK && xuiLayout(f->ui) == XUI_OK &&
		xuiSetFocusWidget(f->ui, f->table) == XUI_OK;
}

static void key(fixture_t* f, int code)
{
	OK(xuiInputKeyDown(f->ui, code, 0));
	OK(xuiDispatchPendingEvents(f->ui));
	OK(xuiInputKeyUp(f->ui, code, 0));
	OK(xuiDispatchPendingEvents(f->ui));
}

static void cell(fixture_t* f, const char* step, int expected_row, int expected_column, int reveal)
{
	int row = -2, column = -2;
	float x = -1, y = -1;
	OK(xuiTableViewGetSelectedCell(f->table, &row, &column));
	OK(xuiTableViewGetOffset(f->table, &x, &y));
	printf("%s %s: selection=(%d,%d) scroll=(%g,%g)\n", f->label, step, row, column, x, y);
	CHECK(row == expected_row && column == expected_column);
	if (expected_column >= 0) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		unsigned mask = XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED;
		OK(xuiWidgetGetAccessibleNode(f->table, 1 + expected_row * COLS + expected_column, &node));
		CHECK((node.iState & mask) == mask);
		if (reveal) {
			xui_rect_t rect = {0}, view = xuiTableViewGetViewportRect(f->table);
			OK(xuiTableViewGetCellRect(f->table, expected_row, expected_column, &rect));
			CHECK(rect.fW > 0 && rect.fX >= view.fX && rect.fX + rect.fW <= view.fX + view.fW &&
				rect.fY >= view.fY && rect.fY + rect.fH <= view.fY + view.fH);
		}
	}
}

static void table_case(fixture_t* f, int provider)
{
	int next = provider ? 4 : 3;
	int original_selects;
	float x = -1, y = -1;
	REQUIRE(setup(f, provider ? "provider" : "direct"));
	f->disabled_column = provider ? 3 : -1;
	xui_table_view_desc_t desc = {.iSize = sizeof(desc), .arrColumns = f->columns, .iColumnCount = COLS,
		.iRowCount = ROWS, .fDefaultRowHeight = ROW_HEIGHT, .iScrollbarMode = XUI_SCROLLBAR_MODE_FULL,
		.onCount = provider ? count_rows : NULL, .onCell = provider ? get_cell : NULL, .pAdapterUser = f};
	REQUIRE(xuiTableViewCreate(f->ui, &f->table, &desc) == XUI_OK && attach(f, f->table));
	OK(xuiTableViewSetSelect(f->table, selected, f));
	OK(xuiTableViewSetContextMenu(f->table, context_menu, f));
	OK(xuiTableViewSetSelectedCell(f->table, ROW, 2));
	cell(f, "before hide", ROW, 2, 1);
	OK(xuiTableViewSetOffset(f->table, 0, 0));
	original_selects = xuiTableViewGetSelectCount(f->table);
	f->columns[COLS - 1].bVisible = 0;
	OK(xuiTableViewSetColumns(f->table, f->columns, COLS));
	cell(f, "unrelated hide", ROW, 2, 0);
	OK(xuiTableViewGetOffset(f->table, &x, &y));
	CHECK(x == 0 && y == 0);

	f->columns[2].bVisible = 0;
	OK(xuiTableViewSetColumns(f->table, f->columns, COLS));
	CHECK(xuiTableViewGetColumnWidth(f->table, 2) == 0);
	cell(f, "right fallback", ROW, next, 1);
	CHECK(f->selects == 0 && xuiTableViewGetSelectCount(f->table) == original_selects);
	key(f, XUI_KEY_CONTEXT_MENU);
	printf("%s keyboard context: part=%d target=(%d,%d)\n", f->label,
		f->context_part, f->context_row, f->context_column);
	CHECK(f->contexts == 1 && f->context_part == XUI_CONTEXT_TARGET_ITEM &&
		f->context_row == ROW && f->context_column == next);
	key(f, XUI_KEY_DOWN);
	cell(f, "Down from fallback", ROW + 1, next, 1);
	CHECK(f->selects == 1 && f->select_row == ROW + 1 && f->select_column == next &&
		xuiTableViewGetSelectCount(f->table) == original_selects + 1);
	OK(xuiLayout(f->ui));
	cell(f, "after layout", ROW + 1, next, 1);

	for (int i = 3; i < COLS; ++i) f->columns[i].bVisible = 0;
	OK(xuiTableViewSetColumnsCopy(f->table, f->columns, COLS));
	cell(f, "left fallback", ROW + 1, 1, 1);
	f->columns[0].bVisible = f->columns[1].bVisible = 0;
	OK(xuiTableViewSetColumns(f->table, f->columns, COLS));
	cell(f, "no fallback", -1, -1, 0);
	CHECK(f->selects == 1 && xuiTableViewGetSelectCount(f->table) == original_selects + 1);
	CHECK(provider ? f->provider_calls > 0 : f->provider_calls == 0);

	OK(xuiTableViewSetSelectedRow(f->table, ROW));
	f->columns[1].bVisible = 1;
	OK(xuiTableViewSetColumns(f->table, f->columns, COLS));
	f->columns[1].bVisible = 0;
	OK(xuiTableViewSetColumns(f->table, f->columns, COLS));
	CHECK(xuiTableViewGetSelectionMode(f->table) == XUI_TABLE_VIEW_SELECTION_ROW);
	cell(f, "row selection survives", ROW, -1, 0);
done:
	if (f->ui) xuiDestroy(f->ui);
}

static void provider_edge(fixture_t* f, int reenter)
{
	REQUIRE(setup(f, reenter ? "reentrant provider" : "merged provider"));
	f->merge_selected = !reenter;
	xui_table_view_desc_t desc = {.iSize = sizeof(desc), .arrColumns = f->columns, .iColumnCount = COLS,
		.iRowCount = ROWS, .fDefaultRowHeight = ROW_HEIGHT, .iScrollbarMode = XUI_SCROLLBAR_MODE_FULL,
		.onCount = count_rows, .onCell = get_cell, .pAdapterUser = f};
	REQUIRE(xuiTableViewCreate(f->ui, &f->table, &desc) == XUI_OK && attach(f, f->table));
	OK(xuiTableViewSetSelectedCell(f->table, ROW, 2));
	f->columns[2].bVisible = 0;
	f->select_row_on_read = reenter;
	OK(xuiTableViewSetColumns(f->table, f->columns, COLS));
	if (reenter) {
		CHECK(f->reentered == 1 && xuiTableViewGetSelectionMode(f->table) == XUI_TABLE_VIEW_SELECTION_ROW);
		cell(f, "provider's selection wins", 1, -1, 0);
	} else {
		cell(f, "skips cell covered by hidden anchor", ROW, 4, 1);
	}
done:
	if (f->ui) xuiDestroy(f->ui);
}

static void editing_case(fixture_t* f)
{
	xui_widget grid = NULL;
	int cancels, row = -1, column = -1;
	REQUIRE(setup(f, "grid provider"));
	xui_table_grid_desc_t desc = {.iSize = sizeof(desc), .arrColumns = f->columns, .iColumnCount = COLS,
		.iRowCount = ROWS, .fDefaultRowHeight = ROW_HEIGHT, .iScrollbarMode = XUI_SCROLLBAR_MODE_FULL,
		.onCount = count_rows, .onCell = get_cell, .onSet = set_cell, .pAdapterUser = f,
		.onChange = changed, .pChangeUser = f};
	REQUIRE(xuiTableGridCreate(f->ui, &grid, &desc) == XUI_OK);
	f->table = xuiTableGridGetTableView(grid);
	REQUIRE(f->table && attach(f, grid));
	REQUIRE(xuiTableGridBeginEdit(grid, ROW, 2) != 0 && xuiTableGridIsEditing(grid));
	OK(xuiInputSetText(xuiGetFocusWidget(f->ui), "uncommitted draft"));
	cancels = xuiTableGridGetCancelCount(grid);
	f->columns[2].bVisible = 0;
	OK(xuiTableGridSetColumns(grid, f->columns, COLS));
	CHECK(!xuiTableGridIsEditing(grid) && xuiTableGridGetCancelCount(grid) == cancels + 1);
	CHECK(f->writes == 0 && f->changes == 0 && xuiGetFocusWidget(f->ui) == f->table);
	cell(f, "after edit cancellation", ROW, 3, 1);
	key(f, XUI_KEY_F2);
	CHECK(xuiTableGridIsEditing(grid));
	OK(xuiTableGridGetEditingCell(grid, &row, &column));
	printf("%s F2: edit=(%d,%d) cancels=%d writes=%d changes=%d\n", f->label, row, column,
		xuiTableGridGetCancelCount(grid) - cancels, f->writes, f->changes);
	CHECK(row == ROW && column == 3 && f->writes == 0 && f->changes == 0);
done:
	if (f->ui) xuiDestroy(f->ui);
}

int main(void)
{
	static fixture_t direct, provider, grid, merged, reentrant;
	setvbuf(stdout, NULL, _IONBF, 0);
	table_case(&direct, 0);
	table_case(&provider, 1);
	provider_edge(&merged, 0);
	provider_edge(&reentrant, 1);
	editing_case(&grid);
	printf("TableView column visibility: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
