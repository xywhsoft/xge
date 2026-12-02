#include "xge.h"
#include "xui_test_proxy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

enum { WIDTH = 900, HEIGHT = 600, EDIT_ROW = 2, ROWS = 10 };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget grid, table;
	char value[64];
	int writes, changes, bad_callback;
} fixture_t;

static int checks, failures, ran;
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "TableGrid popup line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) goto done; } while (0)
#define OK(expr) ((expr) == XUI_OK)

static int row_count(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return ROWS;
}

static int get_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	(void)widget;
	cell->sText = row == EDIT_ROW && column == 0 ? ((fixture_t*)user)->value : "Other cell";
	return XUI_OK;
}

static void set_cell(xui_widget widget, int row, int column, const char* value, int type, void* user)
{
	fixture_t* f = user;
	if (widget != f->grid || row != EDIT_ROW || column != 0 || type != XUI_TABLE_CELL_TYPE_TEXTAREA)
		++f->bad_callback;
	snprintf(f->value, sizeof(f->value), "%s", value);
	++f->writes;
}

static void changed(xui_widget widget, int row, int column, const char* value, int type, void* user)
{
	fixture_t* f = user;
	if (widget != f->grid || row != EDIT_ROW || column != 0 || type != XUI_TABLE_CELL_TYPE_TEXTAREA ||
		strcmp(f->value, value)) ++f->bad_callback;
	++f->changes;
}

static void enter(const fixture_t* f, unsigned bits)
{
	const UINT message = (bits & 0x80000000u) != 0u ? WM_KEYUP : WM_KEYDOWN;
	const LPARAM key = (MapVirtualKeyW(VK_RETURN, MAPVK_VK_TO_VSC) << 16) | bits;
	SendMessageW(f->window, message, VK_RETURN, key);
	/* SendMessage bypasses TranslateMessage. Include its usual character packet. */
	if (message == WM_KEYDOWN) SendMessageW(f->window, WM_CHAR, '\r', key);
	CHECK(OK(xuiProxyXgePumpInput(f->context)) && OK(xuiDispatchPendingEvents(f->context)));
}

static int near_pixel(float a, float b)
{
	return fabsf(a - b) < 0.01f;
}

static void check_placement(xui_widget popup, xui_rect_t world, xui_rect_t cell, xui_rect_t viewport)
{
	const float left = fmaxf(cell.fX, viewport.fX);
	const float top = fmaxf(cell.fY, viewport.fY);
	const float right = fminf(cell.fX + cell.fW, viewport.fX + viewport.fW);
	const float bottom = fminf(cell.fY + cell.fH, viewport.fY + viewport.fH);
	const xui_rect_t anchor = xuiPopupGetAnchorRect(popup);
	const xui_rect_t placed = xuiPopupGetPopupRect(popup);
	CHECK(right - left > 4 && bottom - top > 4);
	CHECK(near_pixel(anchor.fX, world.fX + left) && near_pixel(anchor.fY, world.fY + top));
	CHECK(near_pixel(anchor.fW, right - left) && near_pixel(anchor.fH, bottom - top));
	CHECK(placed.fW > 0 && placed.fH > 0 && near_pixel(placed.fX, world.fX + left) &&
		near_pixel(placed.fY, world.fY + bottom + xuiPopupGetGap(popup)));
}

static void run(HWND window)
{
	fixture_t f = {.window = window, .value = "Original"};
	xui_test_proxy_state_t proxy;
	xui_widget root, editor, popup;
	xui_rect_t cell, viewport;
	const xui_table_view_column_t columns[] = {
		{.sTitle = "Notes", .fWidth = 450, .iType = XUI_TABLE_CELL_TYPE_TEXTAREA},
		{.sTitle = "Other", .fWidth = 210},
	};
	const xui_table_grid_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns, .iColumnCount = 2,
		.onCount = row_count, .onCell = get_cell, .onSet = set_cell, .pAdapterUser = &f,
		.onChange = changed, .pChangeUser = &f, .iSelectionMode = XUI_TABLE_VIEW_SELECTION_CELL,
		.fDefaultRowHeight = 38, .fHeaderHeight = 26};
	xuiTestProxyInit(&proxy);
	REQUIRE(window != NULL && IsWindow(window) && OK(xuiCreate(&f.context)) &&
		OK(xuiSetProxy(f.context, &proxy.tProxy)) && OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)));
	REQUIRE(OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiTableGridCreate(f.context, &f.grid, &desc)) &&
		OK(xuiWidgetAddChild(root, f.grid)) && OK(xuiWidgetSetRect(f.grid, (xui_rect_t){154, 50, 310, 200})) &&
		OK(xuiLayout(f.context)) && OK(xuiProxyXgePumpInput(f.context)) && OK(xuiDispatchPendingEvents(f.context)));
	f.table = xuiTableGridGetTableView(f.grid);
	REQUIRE(f.table && OK(xuiTableViewSetSelectedCell(f.table, EDIT_ROW, 0)) && OK(xuiSetFocusWidget(f.context, f.table)));
	enter(&f, 1u);
	REQUIRE(xuiTableGridIsEditing(f.grid));
	editor = xuiGetFocusWidget(f.context);
	REQUIRE(editor && xuiWidgetIsType(editor, xuiTextEditGetType(f.context)));
	for (popup = xuiWidgetGetParent(editor); popup && !xuiWidgetIsType(popup, xuiPopupGetType(f.context)); )
		popup = xuiWidgetGetParent(popup);
	REQUIRE(popup && xuiPopupIsOpen(popup) && xuiPopupGetOwner(popup) == f.grid);
	REQUIRE(OK(xuiTableViewGetCellRect(f.table, EDIT_ROW, 0, &cell)));
	viewport = xuiTableViewGetViewportRect(f.table);
	REQUIRE(cell.fX + cell.fW > viewport.fX + viewport.fW);
	check_placement(popup, xuiWidgetGetWorldRect(f.table), cell, viewport);

	enter(&f, 0x40000001u);
	CHECK(xuiTableGridIsEditing(f.grid) && xuiPopupIsOpen(popup) && xuiGetFocusWidget(f.context) == editor &&
		!strcmp(xuiTextEditGetText(editor), "Original") && f.writes == 0 && f.changes == 0);
	enter(&f, 0xc0000001u);
	REQUIRE(OK(xuiTextEditSetText(editor, "Draft\nsecond line")));

	REQUIRE(OK(xuiWidgetSetRect(f.grid, (xui_rect_t){154, 50, 310, 125})) && OK(xuiLayout(f.context)) &&
		OK(xuiTableViewSetOffset(f.table, 80, 0)) && OK(xuiUpdate(f.context, 0.016f)) && OK(xuiLayout(f.context)));
	REQUIRE(OK(xuiTableViewGetCellRect(f.table, EDIT_ROW, 0, &cell)));
	viewport = xuiTableViewGetViewportRect(f.table);
	REQUIRE(cell.fX < viewport.fX && cell.fY + cell.fH > viewport.fY + viewport.fH);
	check_placement(popup, xuiWidgetGetWorldRect(f.table), cell, viewport);
	CHECK(xuiTableGridIsEditing(f.grid) && xuiPopupIsOpen(popup) && xuiGetFocusWidget(f.context) == editor &&
		!strcmp(xuiTextEditGetText(editor), "Draft\nsecond line") && f.writes == 0 && f.changes == 0);

	enter(&f, 1u);
	enter(&f, 0xc0000001u);
	CHECK(!xuiTableGridIsEditing(f.grid) && !xuiPopupIsOpen(popup) && xuiGetFocusWidget(f.context) == f.table);
	CHECK(f.writes == 1 && f.changes == 1 && f.bad_callback == 0 && !strcmp(f.value, "Draft\nsecond line"));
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
	snprintf(name, sizeof(name), "XUI-TableGrid-Popup-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "TableGrid popup anchor", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("TableGrid Win32 popup anchor: %d checks, %d failures; completed=%d status=%d\n",
		checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
