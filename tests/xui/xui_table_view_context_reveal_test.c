#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>

enum { ROWS = 22, COLS = 6, ROW_HEIGHT = 24, COLUMN_WIDTH = 80 };
enum { STABLE, RESELECT_ON_COUNT, MOVE_FOCUS_ON_DROP };

typedef struct fixture_t {
	xui_context ui;
	xui_widget table, other;
	xui_test_recorder_t proxy;
	int action, reentries, result, reads;
	size_t refs;
	int calls, part, row, column;
	float x, y;
} fixture_t;

static int failures, regressions;
#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) ((expr) ? 1 : (++failures, fprintf(stderr, "line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) goto done; } while (0)

static void expect(int matched, const char* label)
{
	printf("%s %s\n", matched ? "PASS" : "FAIL", label);
	if (!matched) ++regressions;
}

static int rows(xui_widget widget, void* user)
{
	fixture_t* f = user;
	++f->reads;
	if (f->action == RESELECT_ON_COUNT) {
		f->action = STABLE;
		++f->reentries;
		f->result = xuiTableViewSetSelectedRow(widget, 2);
	}
	return ROWS;
}

static int cell(xui_widget widget, int row, int column, xui_table_view_cell_output_t* output, void* user)
{
	(void)widget;
	++((fixture_t*)user)->reads;
	if (row == 10 && column == 3) {
		output->iRowSpan = 2;
		output->iColSpan = 2;
	}
	return XUI_OK;
}

static bool owner_count(const void* raw, size_t* refs)
{
	*refs = ((const fixture_t*)raw)->refs;
	return true;
}

static bool owner_children(const void* raw, xrtownershipvisitor visit, void* user)
{
	(void)raw;
	(void)visit;
	(void)user;
	return true;
}

static bool owner_hold(const void* raw)
{
	++((fixture_t*)raw)->refs;
	return true;
}

static bool owner_drop(const void* raw)
{
	fixture_t* f = (fixture_t*)raw;
	--f->refs;
	if (f->action == MOVE_FOCUS_ON_DROP) {
		f->action = STABLE;
		++f->reentries;
		f->result = xuiSetFocusWidget(f->ui, f->other);
	}
	return true;
}

static int on_menu(xui_widget widget, int part, int row, int column, float x, float y, void* user)
{
	fixture_t* f = user;
	CHECK(widget == f->table);
	++f->calls;
	f->part = part;
	f->row = row;
	f->column = column;
	f->x = x;
	f->y = y;
	return XUI_EVENT_DISPATCH_STOP;
}

static int setup(fixture_t* f, int mode, float row_height)
{
	static const xrtownershipops ops = {owner_count, owner_children};
	const xui_callback_owner_t owner = {{f, &ops}, owner_hold, owner_drop};
	xui_table_view_column_t columns[COLS];
	xui_widget root = NULL;
	for (int i = 0; i < COLS; ++i) {
		columns[i] = (xui_table_view_column_t){.iId = i + 1, .sTitle = "Column", .fWidth = COLUMN_WIDTH};
	}
	const xui_table_view_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns, .iColumnCount = COLS,
		.iRowCount = ROWS, .fDefaultRowHeight = row_height, .fHeaderHeight = 22,
		.iSelectionMode = mode, .iScrollbarMode = XUI_SCROLLBAR_MODE_FULL};
	xuiTestRecorderInit(&f->proxy);
	f->refs = 1;
	return OK(xuiCreate(&f->ui)) && OK(xuiTestRecord(f->ui, &f->proxy.hooks)) &&
		OK(xuiSetViewportSize(f->ui, 320, 240)) && OK(xuiWidgetCreate(f->ui, &root)) &&
		OK(xuiSetRootWidget(f->ui, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiTableViewCreate(f->ui, &f->table, &desc)) && OK(xuiWidgetAddChild(root, f->table)) &&
		OK(xuiWidgetSetRect(f->table, (xui_rect_t){37, 45, 150, 105})) &&
		OK(xuiTableViewSetAdapterOwned(f->table, rows, f, NULL, cell, f, &owner)) &&
		OK(xuiTableViewSetContextMenu(f->table, on_menu, f)) &&
		OK(xuiWidgetCreate(f->ui, &f->other)) && OK(xuiWidgetAddChild(root, f->other)) &&
		OK(xuiWidgetSetRect(f->other, (xui_rect_t){205, 25, 50, 35})) &&
		OK(xuiWidgetSetFocusable(f->other, 1)) && OK(xuiLayout(f->ui)) && OK(xuiSetFocusWidget(f->ui, f->table));
}

static void cleanup(fixture_t* f)
{
	f->action = STABLE;
	if (f->ui) CHECK(OK(xuiDestroyChecked(f->ui)));
	CHECK(f->refs == 1);
}

static int menu_key(fixture_t* f)
{
	f->calls = 0;
	return OK(xuiInputKeyDown(f->ui, XUI_KEY_CONTEXT_MENU, 0)) && OK(xuiDispatchPendingEvents(f->ui)) &&
		OK(xuiInputKeyUp(f->ui, XUI_KEY_CONTEXT_MENU, 0)) && OK(xuiDispatchPendingEvents(f->ui));
}

static int selected(fixture_t* f, int wanted_row, int wanted_column)
{
	int row, column;
	return OK(xuiTableViewGetSelectedCell(f->table, &row, &column)) && row == wanted_row && column == wanted_column;
}

static int item_menu(fixture_t* f, int row, int column)
{
	return f->calls == 1 && f->part == XUI_CONTEXT_TARGET_ITEM && f->row == row && f->column == column;
}

static void row_cases(float height)
{
	fixture_t f = {0};
	xui_rect_t before, after;
	float x, y;
	const int tall = height > ROW_HEIGHT;
	REQUIRE(setup(&f, XUI_TABLE_VIEW_SELECTION_ROW, height));
	const xui_rect_t world = xuiWidgetGetWorldRect(f.table), view = xuiTableViewGetViewportRect(f.table);
	const int notices = xuiTableViewGetSelectCount(f.table);
	REQUIRE(OK(xuiTableViewSetSelectedRow(f.table, 0)) && OK(xuiTableViewSetOffset(f.table, 190, 0)));
	if (tall) {
		REQUIRE(OK(xuiTableViewSetOffset(f.table, 190, height + 20)));
	} else {
		REQUIRE(OK(xuiInputPointerWheel(f.ui, world.fX + view.fX + 10, world.fY + view.fY + 10, 0, -3, 0)) &&
			OK(xuiDispatchPendingEvents(f.ui)));
	}
	REQUIRE(OK(xuiTableViewGetCellRect(f.table, 0, 0, &before)) && before.fY + before.fH <= view.fY &&
		before.fX + before.fW <= view.fX);
	REQUIRE(menu_key(&f) && item_menu(&f, 0, -1) && selected(&f, 0, -1) &&
		xuiGetFocusWidget(f.ui) == f.table && xuiTableViewGetSelectCount(f.table) == notices);
	REQUIRE(OK(xuiTableViewGetOffset(f.table, &x, &y)) && OK(xuiTableViewGetCellRect(f.table, 0, 0, &after)));
	printf("row: height=%g scroll=(%g,%g) anchor=(%g,%g) viewport=(%d,%d %dx%d)\n", height, x, y, f.x, f.y,
		world.fX + view.fX, world.fY + view.fY, view.fW, view.fH);
	expect(x == 190 && y == 0 && after.fY == view.fY && f.x == world.fX + view.fX &&
		f.y == world.fY + view.fY + (tall ? view.fH : ROW_HEIGHT), tall ? "clipped-tall-row" : "wheel-hidden-row");

	if (!tall) {
		/* The click stays fixed when selecting a partially visible row reveals it. */
		const int px = world.fX + view.fX + 10, py = world.fY + view.fY + 5;
		REQUIRE(OK(xuiTableViewSetSelectedRow(f.table, 5)) && OK(xuiTableViewSetOffset(f.table, 0, 12)));
		f.calls = 0;
		REQUIRE(OK(xuiInputPointerDown(f.ui, px, py, XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_RIGHT)) &&
			OK(xuiDispatchPendingEvents(f.ui)) && OK(xuiInputPointerUp(f.ui, px, py, XUI_POINTER_BUTTON_RIGHT, 0)) &&
			OK(xuiDispatchPendingEvents(f.ui)) && OK(xuiTableViewGetOffset(f.table, &x, &y)));
		CHECK(item_menu(&f, 0, 0) && f.x == px && f.y == py && selected(&f, 0, -1) && y == 0 &&
			xuiTableViewGetSelectCount(f.table) == notices + 1);

		REQUIRE(OK(xuiTableViewSetSelectedRow(f.table, -1)) && menu_key(&f));
		CHECK(f.calls == 1 && f.part == XUI_CONTEXT_TARGET_BACKGROUND && f.row == -1 && f.column == -1 &&
			f.x == world.fX && f.y == world.fY + world.fH);

		REQUIRE(OK(xuiTableViewSetSelectedRow(f.table, 0)));
		f.action = RESELECT_ON_COUNT;
		REQUIRE(menu_key(&f) && f.reentries == 1 && OK(f.result));
		expect(f.calls == 0 && selected(&f, 2, -1) && xuiGetFocusWidget(f.ui) == f.table &&
			xuiTableViewGetSelectCount(f.table) == notices + 1, "count-reselection");
	}
done:
	cleanup(&f);
}

static void cell_cases(void)
{
	fixture_t f = {0};
	xui_rect_t before, after;
	float x, y;
	REQUIRE(setup(&f, XUI_TABLE_VIEW_SELECTION_CELL, ROW_HEIGHT));
	const xui_rect_t world = xuiWidgetGetWorldRect(f.table), view = xuiTableViewGetViewportRect(f.table);
	const int notices = xuiTableViewGetSelectCount(f.table);
	REQUIRE(OK(xuiTableViewSetSelectedCell(f.table, 11, 4)) && OK(xuiTableViewSetOffset(f.table, 0, 0)) &&
		OK(xuiTableViewGetCellRect(f.table, 11, 4, &before)) && before.fW == 2 * COLUMN_WIDTH &&
		before.fH == 2 * ROW_HEIGHT && before.fX >= view.fX + view.fW && before.fY >= view.fY + view.fH);
	const size_t refs = f.refs;
	REQUIRE(menu_key(&f) && item_menu(&f, 11, 4) && selected(&f, 11, 4) && f.refs == refs &&
		xuiGetFocusWidget(f.ui) == f.table && xuiTableViewGetSelectCount(f.table) == notices);
	REQUIRE(OK(xuiTableViewGetOffset(f.table, &x, &y)) && OK(xuiTableViewGetCellRect(f.table, 11, 4, &after)));
	printf("cell: scroll=(%g,%g) anchor=(%g,%g) merged-owner=(%d,%d %dx%d)\n",
		x, y, f.x, f.y, after.fX, after.fY, after.fW, after.fH);
	expect(x == 5 * COLUMN_WIDTH - view.fW && y == 12 * ROW_HEIGHT - view.fH &&
		after.fX <= view.fX && after.fY + after.fH == view.fY + view.fH &&
		f.x == world.fX + view.fX && f.y == world.fY + view.fY + view.fH, "scrolled-merged-cell");

	REQUIRE(OK(xuiTableViewSetOffset(f.table, 0, 0)));
	f.action = MOVE_FOCUS_ON_DROP;
	REQUIRE(menu_key(&f) && f.reentries == 1 && OK(f.result) && f.refs == refs &&
		OK(xuiTableViewGetOffset(f.table, &x, &y)));
	expect(f.calls == 0 && selected(&f, 11, 4) && xuiGetFocusWidget(f.ui) == f.other && x == 0 && y == 0 &&
		xuiTableViewGetSelectCount(f.table) == notices, "lease-drop-focus-change");

	REQUIRE(OK(xuiSetFocusWidget(f.ui, f.table)) && OK(xuiTableViewSetContextMenu(f.table, NULL, NULL)) &&
		OK(xuiTableViewSetOffset(f.table, 0, 0)));
	const int reads = f.reads;
	REQUIRE(menu_key(&f) && OK(xuiTableViewGetOffset(f.table, &x, &y)));
	expect(f.reads == reads && f.calls == 0 && x == 0 && y == 0 && f.refs == refs && selected(&f, 11, 4) &&
		xuiGetFocusWidget(f.ui) == f.table && xuiTableViewGetSelectCount(f.table) == notices, "no-handler");
done:
	cleanup(&f);
}

int main(void)
{
	row_cases(ROW_HEIGHT);
	row_cases(150);
	cell_cases();
	printf("TableView context: regressions=%d other failures=%d\n", regressions, failures);
	return failures ? 2 : regressions != 0;
}
