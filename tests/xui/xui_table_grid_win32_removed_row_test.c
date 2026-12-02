#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

enum { WIDTH = 520, HEIGHT = 420, ROWS = 2 };
enum { INLINE, MULTILINE, COLUMNS };
enum { REFRESH, ENTER, END_EDIT, COUNT_ERROR, REMOVE_AND_ACCEPT, REMOVE_AND_REJECT };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget grid, table;
	int rows, validations, writes, changes, stale_validations, stale_writes, bad_changes;
	int count_error, remove_in_validate, reenter_count, reenter_result;
	char values[ROWS][COLUMNS][32];
} fixture_t;

static int checks, failures, completed;
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "TableGrid removed row line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) goto done; } while (0)
#define OK(expr) ((expr) == XUI_OK)

static int row_count(xui_widget widget, void* user)
{
	fixture_t* f = user;
	if (f->reenter_count) {
		f->reenter_count = 0;
		f->reenter_result = xuiTableGridEndEdit(widget, 1);
	}
	return f->count_error ? XUI_ERROR_INVALID_ARGUMENT : f->rows;
}

static int get_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	(void)widget;
	cell->sText = ((fixture_t*)user)->values[row][column];
	return XUI_OK;
}

static int get_cell_owned(xui_widget widget, int row, int column, xui_table_view_cell_output_t* cell, void* user)
{
	(void)widget;
	const char* value = ((fixture_t*)user)->values[row][column];
	return xuiTableViewCellOutputSetText(cell, (xstrview){value, strlen(value)});
}

static int validate(xui_widget widget, int row, int column, const char* value, int type, void* user)
{
	fixture_t* f = user;
	(void)widget;
	(void)column;
	(void)value;
	(void)type;
	++f->validations;
	if (row >= f->rows) ++f->stale_validations;
	if (f->remove_in_validate) f->rows = 1;
	return f->remove_in_validate != REMOVE_AND_REJECT;
}

static void set_cell(xui_widget widget, int row, int column, const char* value, int type, void* user)
{
	fixture_t* f = user;
	(void)widget;
	(void)type;
	++f->writes;
	if (row >= f->rows) {
		++f->stale_writes;
		return;
	}
	snprintf(f->values[row][column], sizeof(f->values[row][column]), "%s", value);
}

static void changed(xui_widget widget, int row, int column, const char* value, int type, void* user)
{
	fixture_t* f = user;
	(void)widget;
	++f->changes;
	if (row >= f->rows || strcmp(f->values[row][column], value) ||
		type != (column == MULTILINE ? XUI_TABLE_CELL_TYPE_TEXTAREA : XUI_TABLE_CELL_TYPE_TEXT))
		++f->bad_changes;
}

static int pump(const fixture_t* f)
{
	return OK(xuiProxyXgePumpInput(f->context)) && OK(xuiDispatchPendingEvents(f->context));
}

static int tap(const fixture_t* f, UINT vk)
{
	const LPARAM scan = (LPARAM)(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16);
	SendMessageW(f->window, WM_KEYDOWN, vk, scan | 1);
	/* SendMessage does not run TranslateMessage. */
	if (vk == VK_RETURN) SendMessageW(f->window, WM_CHAR, '\r', scan | 1);
	SendMessageW(f->window, WM_KEYUP, vk, scan | 0xc0000001L);
	return pump(f);
}

static int editing(const fixture_t* f, int row, int column)
{
	int editing_row, editing_column;
	return xuiTableGridIsEditing(f->grid) &&
		OK(xuiTableGridGetEditingCell(f->grid, &editing_row, &editing_column)) &&
		editing_row == row && editing_column == column;
}

static const char* editor_text(xui_widget editor, int column)
{
	return column == MULTILINE ? xuiTextEditGetText(editor) : xuiInputGetText(editor);
}

static void exercise(fixture_t* f, int column, int removed, int action)
{
	const int row = removed ? 1 : 0;
	const int validations = f->validations, writes = f->writes, changes = f->changes;
	const int cancels = xuiTableGridGetCancelCount(f->grid);
	const char* draft = removed ? "x" : action == COUNT_ERROR ? "r" : "s";
	xui_widget editor, popup = NULL;
	xui_rect_t rect;
	int edit_row, edit_column;

	f->rows = ROWS;
	REQUIRE(OK(xuiTableViewRefresh(f->table)) && OK(xuiLayout(f->context)));
	REQUIRE(OK(xuiTableViewSetSelectedCell(f->table, row, column)) &&
		OK(xuiSetFocusWidget(f->context, f->table)) && tap(f, VK_F2) && editing(f, row, column));
	editor = xuiGetFocusWidget(f->context);
	REQUIRE(editor && editor != f->table && !strcmp(editor_text(editor, column), f->values[row][column]));
	if (column == MULTILINE) {
		for (popup = editor; popup && !xuiWidgetIsType(popup, xuiPopupGetType(f->context));)
			popup = xuiWidgetGetParent(popup);
		REQUIRE(popup && xuiPopupIsOpen(popup) && OK(xuiTextEditSelectAll(editor)));
	}
	SendMessageW(f->window, WM_CHAR, draft[0], 1);
	REQUIRE(pump(f) && !strcmp(editor_text(editor, column), draft));

	if (action == REFRESH) {
		f->rows = 1;
		REQUIRE(OK(xuiTableViewRefresh(f->table)) && xuiTableViewGetRowCount(f->table) == 1);
		REQUIRE(xuiTableViewGetCellRect(f->table, row, column, &rect) ==
			(removed ? XUI_ERROR_INVALID_ARGUMENT : XUI_OK));
		REQUIRE(OK(xuiUpdate(f->context, 0.016f)));
	} else if (action == COUNT_ERROR) {
		f->count_error = 1;
		REQUIRE(xuiTableViewGetRowCount(f->table) == 0);
		REQUIRE(xuiTableViewGetCellRect(f->table, row, column, &rect) == XUI_ERROR_INVALID_ARGUMENT);
		REQUIRE(OK(xuiUpdate(f->context, 0.016f)));
		CHECK(!xuiTableGridEndEdit(f->grid, 1));
		CHECK(editing(f, row, column) && xuiGetFocusWidget(f->context) == editor &&
			!strcmp(editor_text(editor, column), draft) && xuiWidgetGetVisible(editor));
		CHECK(f->validations == validations && f->writes == writes && f->changes == changes &&
			xuiTableGridGetCancelCount(f->grid) == cancels);
		f->count_error = 0;
		/* The first provider read at submission must not permit recursive EndEdit. */
		f->reenter_result = -1;
		f->reenter_count = 1;
		CHECK(xuiTableGridEndEdit(f->grid, 1) && f->reenter_result == 0);
		CHECK(!xuiTableGridIsEditing(f->grid) && f->validations == validations + 1 &&
			f->writes == writes + 1 && f->changes == changes + 1 && !strcmp(f->values[row][column], draft));
		printf("provider count error: nested EndEdit result=%d\n", f->reenter_result);
		++completed;
		goto done;
	} else {
		const int validate_removal = action == REMOVE_AND_ACCEPT || action == REMOVE_AND_REJECT;
		const char* route = action == END_EDIT ? "EndEdit" : action == ENTER ? "Enter" :
			action == REMOVE_AND_ACCEPT ? "validator removes and accepts" : "validator removes and rejects";
		if (validate_removal) f->remove_in_validate = action;
		else f->rows = 1;
		/* No refresh, update, layout, or other read of the new row count before submitting. */
		REQUIRE(action == END_EDIT ? xuiTableGridEndEdit(f->grid, 1) : tap(f, VK_RETURN));
		f->remove_in_validate = 0;
		printf("%s: %s without update: validations=%d writes=%d changes=%d cancels=%d\n",
			popup ? "popup" : "inline", route, f->validations - validations, f->writes - writes,
			f->changes - changes, xuiTableGridGetCancelCount(f->grid) - cancels);
		CHECK(!xuiTableGridIsEditing(f->grid) && xuiGetFocusWidget(f->context) == f->table &&
			!(popup ? xuiPopupIsOpen(popup) : xuiWidgetGetVisible(editor)));
		CHECK(xuiTableGridGetCancelCount(f->grid) == cancels + 1);
		CHECK(f->validations == validations + validate_removal && f->writes == writes &&
			f->changes == changes);
		++completed;
		goto done;
	}
	if (!removed) {
		REQUIRE(editing(f, row, column) && xuiGetFocusWidget(f->context) == editor &&
			!strcmp(editor_text(editor, column), draft) &&
			(popup ? xuiPopupIsOpen(popup) : xuiWidgetGetVisible(editor)));
		REQUIRE(tap(f, VK_RETURN) && !xuiTableGridIsEditing(f->grid) &&
			xuiGetFocusWidget(f->context) == f->table && !strcmp(f->values[row][column], draft));
		REQUIRE(f->validations == validations + 1 && f->writes == writes + 1 &&
			f->changes == changes + 1 && xuiTableGridGetCancelCount(f->grid) == cancels);
		printf("%s: surviving row kept its draft and committed it once\n", popup ? "popup" : "inline");
	} else {
		const int open = popup ? xuiPopupIsOpen(popup) : xuiWidgetGetVisible(editor);
		printf("%s: removed row after update: editing=%d editor-open=%d table-focused=%d cancels=%d\n",
			popup ? "popup" : "inline", xuiTableGridIsEditing(f->grid), open,
			xuiGetFocusWidget(f->context) == f->table, xuiTableGridGetCancelCount(f->grid) - cancels);
		CHECK(!xuiTableGridIsEditing(f->grid) &&
			OK(xuiTableGridGetEditingCell(f->grid, &edit_row, &edit_column)) && edit_row == -1 && edit_column == -1);
		CHECK(!open && xuiGetFocusWidget(f->context) == f->table);
		CHECK(xuiTableGridGetCancelCount(f->grid) == cancels + 1);
		REQUIRE(tap(f, VK_RETURN));
		printf("%s: removed row after Enter: validations=%d writes=%d changes=%d\n",
			popup ? "popup" : "inline", f->validations - validations, f->writes - writes, f->changes - changes);
		CHECK(f->validations == validations && f->writes == writes && f->changes == changes);
	}
	++completed;
done:
	f->count_error = f->remove_in_validate = f->reenter_count = 0;
	(void)xuiTableGridEndEdit(f->grid, 0);
}

static void run(HWND window)
{
	fixture_t f = {.window = window, .values = {{"first", "first notes"}, {"second", "second notes"}}};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	const xui_table_view_column_t columns[COLUMNS] = {
		{.sTitle = "Text", .fWidth = 120, .iType = XUI_TABLE_CELL_TYPE_TEXT},
		{.sTitle = "Notes", .fWidth = 155, .iType = XUI_TABLE_CELL_TYPE_TEXTAREA},
	};
	const xui_table_grid_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns, .iColumnCount = COLUMNS,
		.onCount = row_count, .onCell = get_cell, .onSet = set_cell, .pAdapterUser = &f,
		.onValidate = validate, .pValidateUser = &f, .onChange = changed, .pChangeUser = &f,
		.iSelectionMode = XUI_TABLE_VIEW_SELECTION_CELL, .fDefaultRowHeight = 26, .fHeaderHeight = 24};

	xuiTestProxyInit(&proxy);
	REQUIRE(window && IsWindow(window) && OK(xuiCreate(&f.context)) &&
		OK(xuiSetProxy(f.context, &proxy.tProxy)) && OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)));
	REQUIRE(OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiTableGridCreate(f.context, &f.grid, &desc)) && OK(xuiWidgetAddChild(root, f.grid)) &&
		OK(xuiWidgetSetRect(f.grid, (xui_rect_t){16, 20, 330, 120})) && OK(xuiLayout(f.context)) && pump(&f));
	f.table = xuiTableGridGetTableView(f.grid);
	REQUIRE(f.table);
	for (int column = 0; column < COLUMNS; ++column) {
		exercise(&f, column, 0, REFRESH);
		exercise(&f, column, 1, REFRESH);
	}
	exercise(&f, INLINE, 1, END_EDIT);
	exercise(&f, MULTILINE, 1, ENTER);
	exercise(&f, INLINE, 1, REMOVE_AND_ACCEPT);
	exercise(&f, INLINE, 1, REMOVE_AND_REJECT);
	f.rows = ROWS;
	REQUIRE(OK(xuiTableGridSetAdapterOwned(f.grid, row_count, &f, NULL, get_cell_owned, &f, NULL,
		set_cell, &f, NULL)));
	exercise(&f, INLINE, 0, COUNT_ERROR);
	CHECK(f.stale_validations == 0 && f.stale_writes == 0 && f.bad_changes == 0);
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
	snprintf(name, sizeof(name), "XUI-TableGrid-RemovedRow-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "TableGrid removed row", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("TableGrid Win32 removed row: %d checks, %d failures; scenarios=%d/9 status=%d\n",
		checks, failures, completed, status);
	return status != XGE_OK || completed != 9 ? 2 : failures != 0;
}
