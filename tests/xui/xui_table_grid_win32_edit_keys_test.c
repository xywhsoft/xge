#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

enum { WIDTH = 360, HEIGHT = 200 };
enum { LABEL, HIDDEN, TEXT, FLAG, COLS };
enum { KEY_PRESS = 1u, KEY_HELD = 0x40000001u, KEY_RELEASE = 0xc0000001u };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget before, grid, table, after;
	char values[COLS][32];
	int writes, changes, last_column, bad_callback, validations, reject;
} fixture_t;

static int checks, failures, ran;
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "TableGrid edit keys line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) goto done; } while (0)
#define OK(expr) ((expr) == XUI_OK)

static int row_count(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return 1;
}

static int get_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	(void)widget;
	(void)row;
	cell->sText = ((fixture_t*)user)->values[column];
	return XUI_OK;
}

static void set_cell(xui_widget widget, int row, int column, const char* value, int type, void* user)
{
	fixture_t* f = user;
	(void)widget;
	if (row != 0 || (column != TEXT && column != FLAG) ||
		type != (column == FLAG ? XUI_TABLE_CELL_TYPE_BOOL : XUI_TABLE_CELL_TYPE_TEXT)) {
		++f->bad_callback;
		return;
	}
	snprintf(f->values[column], sizeof(f->values[column]), "%s", value);
	f->last_column = column;
	++f->writes;
}

static void changed(xui_widget widget, int row, int column, const char* value, int type, void* user)
{
	fixture_t* f = user;
	(void)widget;
	(void)type;
	if (row != 0 || (column != TEXT && column != FLAG) || column != f->last_column ||
		strcmp(f->values[column], value)) ++f->bad_callback;
	++f->changes;
}

static int validate(xui_widget widget, int row, int column, const char* value, int type, void* user)
{
	fixture_t* f = user;
	(void)widget;
	(void)row;
	(void)column;
	(void)value;
	(void)type;
	++f->validations;
	return !f->reject;
}

static int pump(const fixture_t* f)
{
	return OK(xuiProxyXgePumpInput(f->context)) && OK(xuiDispatchPendingEvents(f->context));
}

static void key(const fixture_t* f, UINT vk, unsigned flags)
{
	const UINT msg = flags == KEY_RELEASE ? WM_KEYUP : WM_KEYDOWN;
	const UINT scan = vk == VK_RIGHT ? 0x14du : vk == VK_LEFT ? 0x14bu : MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
	const LPARAM bits = (scan << 16) | flags;
	SendMessageW(f->window, msg, vk, bits);
	/* SendMessage bypasses TranslateMessage. Include the normal character packets. */
	if (msg == WM_KEYDOWN && (vk == VK_RETURN || vk == VK_TAB || vk == VK_SPACE))
		SendMessageW(f->window, WM_CHAR, vk, bits);
	CHECK(pump(f));
}

static void tap(const fixture_t* f, UINT vk)
{
	key(f, vk, KEY_PRESS);
	key(f, vk, KEY_RELEASE);
}

static int editing(const fixture_t* f, int column)
{
	int row, cell;
	return xuiTableGridIsEditing(f->grid) && OK(xuiTableGridGetEditingCell(f->grid, &row, &cell)) &&
		row == 0 && cell == column;
}

static int create_button(fixture_t* f, xui_widget root, xui_widget* button, int y)
{
	const xui_button_desc_t desc = {.iSize = sizeof(desc), .sText = "Outside grid"};
	return OK(xuiButtonCreate(f->context, button, &desc)) && OK(xuiWidgetAddChild(root, *button)) &&
		OK(xuiWidgetSetRect(*button, (xui_rect_t){16, y, 104, 24}));
}

static void run(HWND window)
{
	fixture_t f = {.window = window, .values = {"Label", "Hidden", "Original", "false"}};
	xui_test_proxy_state_t proxy;
	xui_widget root, editor;
	int col;
	const xui_table_view_column_t columns[COLS] = {
		{.sTitle = "Label", .fWidth = 74},
		{.sTitle = "Hidden", .fWidth = 74, .bVisibleSet = 1},
		{.sTitle = "Text", .fWidth = 100, .iType = XUI_TABLE_CELL_TYPE_TEXT},
		{.sTitle = "Flag", .fWidth = 74, .iType = XUI_TABLE_CELL_TYPE_BOOL},
	};
	const xui_table_grid_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns, .iColumnCount = COLS,
		.onCount = row_count, .onCell = get_cell, .onSet = set_cell, .pAdapterUser = &f,
		.onChange = changed, .pChangeUser = &f, .onValidate = validate, .pValidateUser = &f,
		.iSelectionMode = XUI_TABLE_VIEW_SELECTION_CELL,
		.fDefaultRowHeight = 26, .fHeaderHeight = 24};
	xuiTestProxyInit(&proxy);
	REQUIRE(window != NULL && IsWindow(window) && OK(xuiCreate(&f.context)) &&
		OK(xuiSetProxy(f.context, &proxy.tProxy)) && OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)));
	REQUIRE(OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && create_button(&f, root, &f.before, 8));
	REQUIRE(OK(xuiTableGridCreate(f.context, &f.grid, &desc)) && OK(xuiWidgetAddChild(root, f.grid)) &&
		OK(xuiWidgetSetRect(f.grid, (xui_rect_t){16, 40, 300, 110})) &&
		create_button(&f, root, &f.after, 160) && OK(xuiLayout(f.context)) && pump(&f));
	f.table = xuiTableGridGetTableView(f.grid);
	REQUIRE(f.table && OK(xuiTableViewSetSelectedCell(f.table, 0, LABEL)) &&
		OK(xuiSetFocusWidget(f.context, f.before)));
	tap(&f, VK_TAB);
	REQUIRE(xuiGetFocusWidget(f.context) == f.table);
	key(&f, VK_RIGHT, KEY_PRESS);
	REQUIRE(OK(xuiTableViewGetSelectedCell(f.table, NULL, &col)) && col == TEXT);
	key(&f, VK_RIGHT, KEY_HELD);
	REQUIRE(OK(xuiTableViewGetSelectedCell(f.table, NULL, &col)) && col == FLAG);
	key(&f, VK_RIGHT, KEY_RELEASE);
	tap(&f, VK_LEFT);
	key(&f, VK_RETURN, KEY_PRESS);
	REQUIRE(editing(&f, TEXT));
	editor = xuiGetFocusWidget(f.context);
	key(&f, VK_RETURN, KEY_HELD);
	CHECK(editing(&f, TEXT) && xuiGetFocusWidget(f.context) == editor && f.writes == 0);
	key(&f, VK_RETURN, KEY_RELEASE);
	REQUIRE(xuiTableGridEndEdit(f.grid, 0));

	tap(&f, VK_F2);
	REQUIRE(editing(&f, TEXT) && OK(xuiInputSetText(xuiGetFocusWidget(f.context), "Saved with Enter")));
	key(&f, VK_RETURN, KEY_PRESS);
	REQUIRE(!xuiTableGridIsEditing(f.grid) && xuiGetFocusWidget(f.context) == f.table &&
		f.writes == 1 && f.changes == 1 && !strcmp(f.values[TEXT], "Saved with Enter"));
	key(&f, VK_RETURN, KEY_HELD);
	CHECK(!xuiTableGridIsEditing(f.grid) && xuiGetFocusWidget(f.context) == f.table &&
		f.writes == 1 && f.changes == 1);
	key(&f, VK_RETURN, KEY_RELEASE);
	REQUIRE(xuiTableGridEndEdit(f.grid, 0));

	tap(&f, VK_F2);
	REQUIRE(editing(&f, TEXT) && OK(xuiInputSetText(xuiGetFocusWidget(f.context), "Saved with Tab")));
	tap(&f, VK_TAB);
	REQUIRE(!xuiTableGridIsEditing(f.grid) && xuiGetFocusWidget(f.context) == f.after &&
		f.writes == 2 && f.changes == 2 && !strcmp(f.values[TEXT], "Saved with Tab"));
	BYTE saved[256], shift[256];
	REQUIRE(GetKeyboardState(saved));
	memcpy(shift, saved, sizeof(shift));
	shift[VK_SHIFT] = 0x80;
	REQUIRE(SetKeyboardState(shift));
	tap(&f, VK_TAB);
	REQUIRE(SetKeyboardState(saved) && xuiGetFocusWidget(f.context) == f.table);
	tap(&f, VK_F2);
	REQUIRE(editing(&f, TEXT) && !strcmp(xuiInputGetText(xuiGetFocusWidget(f.context)), "Saved with Tab"));
	editor = xuiGetFocusWidget(f.context);
	REQUIRE(OK(xuiInputSetText(editor, "Rejected draft")));
	const int validations = f.validations;
	f.reject = 1;
	key(&f, VK_RETURN, KEY_PRESS);
	REQUIRE(editing(&f, TEXT) && f.validations == validations + 1 && f.writes == 2);
	key(&f, VK_RETURN, KEY_HELD);
	CHECK(editing(&f, TEXT) && xuiGetFocusWidget(f.context) == editor && f.validations == validations + 1 &&
		f.writes == 2 && !strcmp(xuiInputGetText(editor), "Rejected draft"));
	key(&f, VK_RETURN, KEY_RELEASE);
	tap(&f, VK_ESCAPE);
	REQUIRE(!xuiTableGridIsEditing(f.grid) && xuiGetFocusWidget(f.context) == f.table && f.writes == 2);
	f.reject = 0;

	tap(&f, VK_RIGHT);
	const UINT keys[] = {VK_F2, VK_RETURN, VK_SPACE};
	for (int i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); ++i) {
		int writes = f.writes;
		const char* next = !strcmp(f.values[FLAG], "false") ? "true" : "false";
		key(&f, keys[i], KEY_PRESS);
		REQUIRE(!xuiTableGridIsEditing(f.grid) && f.writes == writes + 1 && f.last_column == FLAG &&
			!strcmp(f.values[FLAG], next));
		key(&f, keys[i], KEY_HELD);
		CHECK(!xuiTableGridIsEditing(f.grid) && xuiGetFocusWidget(f.context) == f.table &&
			f.writes == writes + 1 && f.changes == f.writes && !strcmp(f.values[FLAG], next));
		key(&f, keys[i], KEY_RELEASE);
	}
	CHECK(f.bad_callback == 0);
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
	snprintf(name, sizeof(name), "XUI-TableGrid-EditKeys-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "TableGrid edit keys", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("TableGrid Win32 edit keys: %d checks, %d failures; completed=%d status=%d\n",
		checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
