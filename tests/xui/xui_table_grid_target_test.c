#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

enum { ROWS = 3, COLS = 4, TEXT = 0, HIDDEN_TEXT = 1, HIDDEN_BOOL = 2, BOOL = 3 };
static int failures;

#define OK(c) ((c) == XUI_OK)
#define CHECK(c) do { if (!(c)) { ++failures; fprintf(stderr, "TableGrid target:%d: %s\n", __LINE__, #c); } } while (0)
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "TableGrid target control:%d: %s\n", __LINE__, #c); goto cleanup; } } while (0)

typedef struct model_t {
	int rows, writes, changes, invalid_reads, shrink_on_write;
	int last_row, last_column;
	int validations, reject;
	xui_widget table;
	xui_table_view_column_t* columns;
	char value[ROWS][COLS][32];
} model_t;

static int row_count(xui_widget widget, void* user)
{
	(void)widget;
	return ((model_t*)user)->rows;
}

static int get_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	model_t* model = user;
	(void)widget;
	if (row < 0 || row >= model->rows || column < 0 || column >= COLS) {
		++model->invalid_reads;
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	cell->sText = model->value[row][column];
	return XUI_OK;
}

static void set_cell(xui_widget widget, int row, int column, const char* text, int type, void* user)
{
	model_t* model = user;
	(void)widget;
	CHECK(row >= 0 && row < model->rows && column >= 0 && column < COLS);
	if (row < 0 || row >= model->rows || column < 0 || column >= COLS) return;
	CHECK(type == (column >= HIDDEN_BOOL ? XUI_TABLE_CELL_TYPE_BOOL : XUI_TABLE_CELL_TYPE_TEXT));
	++model->writes;
	model->last_row = row;
	model->last_column = column;
	snprintf(model->value[row][column], sizeof(model->value[row][column]), "%s", text);
	if (model->shrink_on_write) model->rows = 1;
}

static void change_cell(xui_widget widget, int row, int column, const char* text, int type, void* user)
{
	model_t* model = user;
	(void)widget;
	(void)type;
	CHECK(row == model->last_row && column == model->last_column && !strcmp(model->value[row][column], text));
	++model->changes;
}

static int hide_on_validate(xui_widget widget, int row, int column, const char* value, int type, void* user)
{
	model_t* model = user;
	(void)widget;
	(void)value;
	CHECK(row == 0 && column == HIDDEN_TEXT && type == XUI_TABLE_CELL_TYPE_TEXT);
	++model->validations;
	model->columns[HIDDEN_TEXT].bVisible = 0;
	CHECK(OK(xuiTableViewSetColumnsCopy(model->table, model->columns, COLS)));
	return !model->reject;
}

static int selected(xui_widget table, int row, int column)
{
	int r, c;
	return OK(xuiTableViewGetSelectedCell(table, &r, &c)) && r == row && c == column;
}

static int editing(xui_widget grid, int row, int column)
{
	int r, c;
	return xuiTableGridIsEditing(grid) && OK(xuiTableGridGetEditingCell(grid, &r, &c)) && r == row && c == column;
}

int main(void)
{
	xui_test_recorder_t proxy;
	xui_context context = NULL;
	xui_widget root, grid, table, editor;
	xui_table_view_column_t columns[] = {
		{.sTitle = "Text", .fWidth = 76, .iType = XUI_TABLE_CELL_TYPE_TEXT},
		{.sTitle = "Other text", .fWidth = 76, .iType = XUI_TABLE_CELL_TYPE_TEXT, .bVisibleSet = 1, .bVisible = 1},
		{.sTitle = "Other flag", .fWidth = 76, .iType = XUI_TABLE_CELL_TYPE_BOOL, .bVisibleSet = 1, .bVisible = 1},
		{.sTitle = "Flag", .fWidth = 76, .iType = XUI_TABLE_CELL_TYPE_BOOL},
	};
	model_t model = {.rows = ROWS};
	xui_table_grid_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns, .iColumnCount = COLS,
		.fDefaultRowHeight = 24, .fHeaderHeight = 24, .iSelectionMode = XUI_TABLE_VIEW_SELECTION_CELL,
		.onCount = row_count, .onCell = get_cell, .onSet = set_cell, .pAdapterUser = &model,
		.onChange = change_cell, .pChangeUser = &model};
	int code = 1, writes, invalid_reads, began;
	float before_x, before_y, x, y;
	for (int row = 0; row < ROWS; ++row) {
		strcpy(model.value[row][TEXT], "original");
		strcpy(model.value[row][HIDDEN_TEXT], "other");
		strcpy(model.value[row][HIDDEN_BOOL], "false");
		strcpy(model.value[row][BOOL], "false");
	}
	xuiTestRecorderInit(&proxy);
	REQUIRE(OK(xuiCreate(&context)) && OK(xuiTestRecord(context, &proxy.hooks)) && OK(xuiInputViewport(context, 480, 310)));
	REQUIRE(OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiTableGridCreate(context, &grid, &desc)) && OK(xuiWidgetAddChild(root, grid)) &&
		OK(xuiWidgetSetRect(grid, (xui_rect_t){23, 19, 338, 152})) && OK(xuiLayout(context)));
	table = xuiTableGridGetTableView(grid);
	REQUIRE(table && OK(xuiSetFocusWidget(context, table)));
	REQUIRE(xuiTableGridBeginEdit(grid, 0, HIDDEN_TEXT) && editing(grid, 0, HIDDEN_TEXT));
	editor = xuiGetFocusWidget(context);
	REQUIRE(editor && editor != table && OK(xuiInputSetText(editor, "discard on hide")));
	columns[HIDDEN_TEXT].bVisible = columns[HIDDEN_BOOL].bVisible = 0;
	REQUIRE(OK(xuiTableGridSetColumnsCopy(grid, columns, COLS)) && OK(xuiLayout(context)));
	REQUIRE(!xuiTableGridIsEditing(grid) && model.writes == 0 && model.changes == 0 &&
		xuiGetFocusWidget(context) == table && xuiTableViewGetColumnWidth(table, HIDDEN_TEXT) == 0 &&
		xuiTableViewGetColumnWidth(table, HIDDEN_BOOL) == 0);
	puts("hiding an edited column still cancels its draft without writing");

	REQUIRE(OK(xuiTableViewSetSelectedCell(table, 0, TEXT)) && OK(xuiTableViewGetOffset(table, &before_x, &before_y)));
	began = xuiTableGridBeginEdit(grid, 0, HIDDEN_TEXT);
	printf("hidden text target: begin=%d, previous selection kept=%d\n", began, selected(table, 0, TEXT));
	CHECK(!began && !xuiTableGridIsEditing(grid) && selected(table, 0, TEXT) && xuiGetFocusWidget(context) == table);
	CHECK(OK(xuiTableViewGetOffset(table, &x, &y)) && x == before_x && y == before_y);
	REQUIRE(OK(xuiTableViewSetSelectedCell(table, 0, TEXT)));
	began = xuiTableGridBeginEdit(grid, 0, HIDDEN_BOOL);
	printf("hidden Boolean target: begin=%d, writes=%d, value=%s\n", began, model.writes, model.value[0][HIDDEN_BOOL]);
	CHECK(!began && !xuiTableGridIsEditing(grid) && selected(table, 0, TEXT) &&
		model.writes == 0 && model.changes == 0 && !strcmp(model.value[0][HIDDEN_BOOL], "false"));

	REQUIRE(xuiTableGridBeginEdit(grid, 0, TEXT) && editing(grid, 0, TEXT));
	editor = xuiGetFocusWidget(context);
	REQUIRE(editor && editor != table && OK(xuiInputSetText(editor, "keep this draft")));
	writes = model.writes;
	began = xuiTableGridBeginEdit(grid, 0, HIDDEN_TEXT);
	printf("switch to hidden target: begin=%d, writes=%d, open draft=%d\n", began, model.writes - writes, editing(grid, 0, TEXT));
	CHECK(!began && editing(grid, 0, TEXT) && model.writes == writes && model.changes == writes &&
		xuiGetFocusWidget(context) == editor && !strcmp(xuiInputGetText(editor), "keep this draft") && selected(table, 0, TEXT));
	REQUIRE(xuiTableGridEndEdit(grid, 0));
	REQUIRE(xuiTableGridBeginEdit(grid, 0, BOOL) && !xuiTableGridIsEditing(grid) && selected(table, 0, BOOL) &&
		!strcmp(model.value[0][BOOL], "true") && model.last_column == BOOL);
	puts("visible Boolean target still toggles the selected cell");

	/* Bypass the grid setter, which cancels its draft before changing columns. */
	model.table = table;
	model.columns = columns;
	for (int scenario = 0; scenario <= 2; ++scenario) {
		int hide_during_validate = scenario != 0;
		model.reject = scenario == 2;
		columns[HIDDEN_TEXT].bVisible = 1;
		REQUIRE(OK(xuiTableViewSetColumnsCopy(table, columns, COLS)) && OK(xuiLayout(context)));
		REQUIRE(xuiTableGridBeginEdit(grid, 0, HIDDEN_TEXT));
		editor = xuiGetFocusWidget(context);
		REQUIRE(editor && editor != table && OK(xuiInputSetText(editor,
			hide_during_validate ? "hidden by validator" : "hidden before commit")));
		writes = model.writes;
		int validations = model.validations, cancels = xuiTableGridGetCancelCount(grid);
		if (hide_during_validate) {
			REQUIRE(OK(xuiTableGridSetValidate(grid, hide_on_validate, &model)));
		} else {
			columns[HIDDEN_TEXT].bVisible = 0;
			REQUIRE(OK(xuiTableViewSetColumnsCopy(table, columns, COLS)));
		}
		int closed = xuiTableGridEndEdit(grid, 1);
		printf("column hidden %s: writes=%d, cancels=%d, validations=%d\n",
			!hide_during_validate ? "before commit" : model.reject ? "in rejecting validator" : "in accepting validator",
			model.writes - writes, xuiTableGridGetCancelCount(grid) - cancels, model.validations - validations);
		CHECK(model.validations == validations + hide_during_validate);
		CHECK(closed && !xuiTableGridIsEditing(grid) && model.writes == writes && model.changes == writes &&
			xuiTableGridGetCancelCount(grid) == cancels + 1 && xuiGetFocusWidget(context) == table);
		CHECK(xuiTableViewGetColumnWidth(table, HIDDEN_TEXT) == 0);
		REQUIRE(xuiTableGridEndEdit(grid, 0) && OK(xuiTableGridSetValidate(grid, NULL, NULL)));
	}
	columns[HIDDEN_TEXT].bVisible = 1;
	REQUIRE(OK(xuiTableViewSetColumnsCopy(table, columns, COLS)) && OK(xuiLayout(context)) &&
		xuiTableGridBeginEdit(grid, 0, HIDDEN_TEXT));
	editor = xuiGetFocusWidget(context);
	REQUIRE(editor && editor != table && OK(xuiInputSetText(editor, "fresh draft")));
	writes = model.writes;
	REQUIRE(xuiTableGridEndEdit(grid, 1));
	CHECK(model.writes == writes + 1 && model.changes == writes + 1 && !strcmp(model.value[0][HIDDEN_TEXT], "fresh draft"));

	REQUIRE(xuiTableGridBeginEdit(grid, 0, TEXT));
	editor = xuiGetFocusWidget(context);
	REQUIRE(editor && editor != table && OK(xuiInputSetText(editor, "shrink rows now")));
	writes = model.writes;
	invalid_reads = model.invalid_reads;
	model.shrink_on_write = 1;
	began = xuiTableGridBeginEdit(grid, ROWS - 1, TEXT);
	printf("target removed by prior commit: begin=%d, stale cell reads=%d, anchor kept=%d\n",
		began, model.invalid_reads - invalid_reads, selected(table, 0, TEXT));
	CHECK(!began && model.invalid_reads == invalid_reads && model.writes == writes + 1 && model.changes == writes + 1 &&
		model.last_row == 0 && model.last_column == TEXT && !strcmp(model.value[0][TEXT], "shrink rows now") &&
		!xuiTableGridIsEditing(grid) && selected(table, 0, TEXT) && xuiGetFocusWidget(context) == table);
	REQUIRE(xuiTableViewGetRowCount(table) == 1);

	printf("TableGrid target: %d mismatches\n", failures);
	code = failures ? 2 : 0;
cleanup:
	if (context) xuiDestroy(context);
	return code;
}
