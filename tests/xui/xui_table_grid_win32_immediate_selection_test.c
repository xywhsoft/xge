#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

enum { WIDTH = 400, HEIGHT = 210 };
enum { TEXT, READONLY };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget grid, table;
	char value[32];
	int writes;
} fixture_t;

static int checks, failures, ran;
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "TableGrid immediate selection line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) goto done; } while (0)
#define OK(expr) ((expr) == XUI_OK)

static int row_count(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return 2;
}

static int get_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	fixture_t* f = user;
	(void)widget;
	cell->sText = column == READONLY ? "Read only" : row == 0 ? f->value : "Second row";
	cell->bReadOnly = column == READONLY;
	return XUI_OK;
}

static void set_cell(xui_widget widget, int row, int column, const char* value, int type, void* user)
{
	fixture_t* f = user;
	++f->writes;
	if (CHECK(widget == f->grid && row == 0 && column == TEXT && type == XUI_TABLE_CELL_TYPE_TEXT))
		snprintf(f->value, sizeof(f->value), "%s", value);
}

static int pump(const fixture_t* f)
{
	return OK(xuiProxyXgePumpInput(f->context)) && OK(xuiDispatchPendingEvents(f->context));
}

static int cell_point(const fixture_t* f, int row, int column, LPARAM* point)
{
	xui_rect_t cell;
	xui_rect_t world = xuiWidgetGetWorldRect(f->table);
	if (!OK(xuiTableViewGetCellRect(f->table, row, column, &cell)) || cell.fW <= 0 || cell.fH <= 0)
		return 0;
	*point = MAKELPARAM((int)(world.fX + cell.fX + cell.fW / 2), (int)(world.fY + cell.fY + cell.fH / 2));
	return 1;
}

static int mouse(const fixture_t* f, UINT message, LPARAM point)
{
	if (message == WM_LBUTTONDOWN) SendMessageW(f->window, WM_MOUSEMOVE, 0, point);
	SendMessageW(f->window, message, message == WM_LBUTTONDOWN ? MK_LBUTTON : 0, point);
	return pump(f);
}

static int selected(const fixture_t* f, int mode, int row, int column)
{
	int got_row, got_column;
	return OK(xuiTableViewGetSelectedCell(f->table, &got_row, &got_column)) &&
		xuiTableViewGetSelectionMode(f->table) == mode && got_row == row && got_column == column;
}

static int editing(const fixture_t* f, int row, int column)
{
	int got_row, got_column;
	return xuiTableGridIsEditing(f->grid) && OK(xuiTableGridGetEditingCell(f->grid, &got_row, &got_column)) &&
		got_row == row && got_column == column;
}

static void run(HWND window)
{
	fixture_t f = {.window = window, .value = "Original"};
	xui_test_proxy_state_t proxy;
	xui_widget root, editor;
	LPARAM text, readonly;
	const xui_table_view_column_t columns[] = {
		{.sTitle = "Text", .fWidth = 120, .iType = XUI_TABLE_CELL_TYPE_TEXT},
		{.sTitle = "Read only", .fWidth = 120, .iType = XUI_TABLE_CELL_TYPE_TEXT},
	};
	const xui_table_grid_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns, .iColumnCount = 2,
		.onCount = row_count, .onCell = get_cell, .onSet = set_cell, .pAdapterUser = &f,
		.iSelectionMode = XUI_TABLE_VIEW_SELECTION_ROW, .iEditMode = XUI_TABLE_GRID_EDIT_DISPLAY,
		.fDefaultRowHeight = 28, .fHeaderHeight = 24};
	xuiTestProxyInit(&proxy);
	REQUIRE(IsWindow(window) && OK(xuiCreate(&f.context)) && OK(xuiSetProxy(f.context, &proxy.tProxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiTableGridCreate(f.context, &f.grid, &desc)) && OK(xuiWidgetAddChild(root, f.grid)) &&
		OK(xuiWidgetSetRect(f.grid, (xui_rect_t){20, 16, 320, 140})) && OK(xuiLayout(f.context)) && pump(&f));
	f.table = xuiTableGridGetTableView(f.grid);
	REQUIRE(f.table && cell_point(&f, 0, TEXT, &text) && cell_point(&f, 1, READONLY, &readonly));

	/* Display-mode click selects a row without opening an editor. */
	REQUIRE(mouse(&f, WM_LBUTTONDOWN, readonly) && mouse(&f, WM_LBUTTONUP, readonly));
	CHECK(selected(&f, XUI_TABLE_VIEW_SELECTION_ROW, 1, -1) && !xuiTableGridIsEditing(f.grid) && f.writes == 0);

	/* Immediate cell mode still selects the hit cell; committing untouched text is a no-op. */
	REQUIRE(OK(xuiTableGridSetSelectionMode(f.grid, XUI_TABLE_VIEW_SELECTION_CELL)) &&
		OK(xuiTableGridSetEditMode(f.grid, XUI_TABLE_GRID_EDIT_IMMEDIATE)) && mouse(&f, WM_LBUTTONDOWN, text));
	REQUIRE(editing(&f, 0, TEXT) && selected(&f, XUI_TABLE_VIEW_SELECTION_CELL, 0, TEXT));
	REQUIRE(mouse(&f, WM_LBUTTONUP, text) && xuiTableGridEndEdit(f.grid, 1));
	CHECK(!xuiTableGridIsEditing(f.grid) && f.writes == 0 && xuiTableGridGetCommitCount(f.grid) == 0);

	REQUIRE(OK(xuiTableGridSetSelectionMode(f.grid, XUI_TABLE_VIEW_SELECTION_ROW)) &&
		OK(xuiTableViewSetSelectedRow(f.table, 1)) && mouse(&f, WM_LBUTTONDOWN, text));
	REQUIRE(editing(&f, 0, TEXT));
	CHECK(selected(&f, XUI_TABLE_VIEW_SELECTION_ROW, 0, -1));
	REQUIRE(mouse(&f, WM_LBUTTONUP, text));
	editor = xuiGetFocusWidget(f.context);
	REQUIRE(editor && xuiWidgetIsType(editor, xuiInputGetType(f.context)) && OK(xuiInputSetText(editor, "Draft")));

	/* Clicking a read-only cell while editing saves the old draft, but never starts another edit. */
	REQUIRE(mouse(&f, WM_LBUTTONDOWN, readonly) && mouse(&f, WM_LBUTTONUP, readonly));
	CHECK(selected(&f, XUI_TABLE_VIEW_SELECTION_ROW, 1, -1));
	CHECK(!xuiTableGridIsEditing(f.grid) && xuiGetFocusWidget(f.context) == f.table && f.writes == 1 &&
		xuiTableGridGetCommitCount(f.grid) == 1 && !strcmp(f.value, "Draft"));
	ran = 1;
done:
	if (f.context) xuiDestroy(f.context);
}

static int frame(void* user)
{
	(void)user;
	run((HWND)xgePlatformNativeHandle());
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-TableGrid-Immediate-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "TableGrid immediate selection", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("TableGrid Win32 immediate selection: %d checks, %d failures; completed=%d status=%d\n",
		checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
