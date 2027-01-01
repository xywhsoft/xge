#include "xge.h"
#include "xui.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { WIDTH = 340, HEIGHT = 240, ROW_HEIGHT = 24 };
static xui_table_view_column_t columns[] = {
	{.sTitle = "A", .fWidth = 72},
	{.sTitle = "Hidden", .fWidth = 80, .bVisibleSet = 1},
	{.sTitle = "B", .fWidth = 90},
	{.sTitle = "C", .fWidth = 88},
	{.sTitle = "D", .fWidth = 92},
};
static xui_table_view_row_t rows[20];
static HWND window;
static xui_context ui;
static xui_widget table;
static int checks, failures, ran, provider_reentry_only, removed_column_only;

#define FAIL(expr) do { ++failures; \
	fprintf(stderr, "TableView Win32 line %d: %s\n", __LINE__, #expr); } while (0)
#define CHECK(expr) do { ++checks; if (!(expr)) FAIL(expr); } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)
#define REQUIRE(expr) do { ++checks; if (!(expr)) { FAIL(expr); goto done; } } while (0)

static void pump(void)
{
	OK(xuiPumpInput(ui));
	OK(xuiDispatchPendingEvents(ui));
}

static void key(UINT vk, UINT scan)
{
	LPARAM data = 1 | ((LPARAM)scan << 16);
	SendMessageW(window, WM_KEYDOWN, vk, data);
	pump();
	SendMessageW(window, WM_KEYUP, vk, data | 0xc0000000u);
	pump();
}

static void cell(const char* label, int row, int col, float x, float y, int notifications)
{
	int r = -1, c = -1;
	float ox = -1, oy = -1;
	xui_rect_t rect, view = xuiTableViewGetViewportRect(table);
	OK(xuiTableViewGetSelectedCell(table, &r, &c));
	OK(xuiTableViewGetOffset(table, &ox, &oy));
	printf("%s: cell=(%d,%d) offset=(%g,%g) notifications=%d\n",
		label, r, c, ox, oy, xuiTableViewGetSelectCount(table));
	CHECK(r == row && c == col && ox == x && oy == y);
	CHECK(xuiTableViewGetSelectCount(table) == notifications);
	if (r == row && c == col) {
		OK(xuiTableViewGetCellRect(table, r, c, &rect));
		CHECK(rect.fX >= view.fX && rect.fX + rect.fW <= view.fX + view.fW &&
			rect.fY >= view.fY && rect.fY + rect.fH <= view.fY + view.fH);
	}
}

static void keyboard(void)
{
	xui_rect_t view = xuiTableViewGetViewportRect(table);
	float x = 72 + 90 + 88 - view.fW;
	int row = (ROW_HEIGHT + (int)view.fH) / ROW_HEIGHT - 1;
	float y = (row + 2) * ROW_HEIGHT - view.fH;
	int n = xuiTableViewGetSelectCount(table);
	CHECK(x > 0 && y > ROW_HEIGHT && xuiTableViewGetColumnWidth(table, 1) == 0);
	OK(xuiSetFocusWidget(ui, table));
	OK(xuiTableViewSetSelectedCell(table, row, 0));
	OK(xuiTableViewSetOffset(table, 0, ROW_HEIGHT));
	key(VK_RIGHT, 0x14d);
	cell("Right skips the hidden column", row, 2, 0, ROW_HEIGHT, ++n);
	key(VK_RIGHT, 0x14d);
	cell("Right reveals the clipped column", row, 3, x, ROW_HEIGHT, ++n);
	key(VK_DOWN, 0x150);
	cell("Down reveals the clipped row", row + 1, 3, x, y, ++n);
	key(VK_LEFT, 0x14b);
	cell("Left keeps vertical scroll", row + 1, 2, x, y, ++n);
	key(VK_LEFT, 0x14b);
	cell("Left skips hidden and reveals the first column", row + 1, 0, 0, y, ++n);
}

static void gesture(int x, int y, int release_x)
{
	SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
	pump();
	CHECK(xuiGetPointerCapture(ui) == table && GetCapture() == window);
	SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(release_x, y));
	pump();
	CHECK(xuiGetPointerCapture(ui) == NULL && GetCapture() == NULL);
}

static void fractional_row_hit(const char* label, float offset, int row, int column,
	int viewport_y, int expected_row)
{
	xui_rect_t world = xuiWidgetGetWorldRect(table), view = xuiTableViewGetViewportRect(table), rect;
	int x = (int)view.fX + 10, y = (int)view.fY + viewport_y;
	int hit, hit_column, hover, hover_column, selected, selected_column;
	int before = xuiTableViewGetSelectCount(table);
	OK(xuiTableViewSetSelectedCell(table, -1, -1));
	OK(xuiTableViewSetOffset(table, 0, offset));
	OK(xuiTableViewGetCellRect(table, row, column, &rect));
	CHECK((y >= rect.fY && y < rect.fY + rect.fH) == (expected_row >= 0));
	OK(xuiTableViewGetItemAt(table, x, y, &hit, &hit_column));
	x += (int)world.fX;
	y += (int)world.fY;
	SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
	pump();
	OK(xuiTableViewGetHoverCell(table, &hover, &hover_column));
	SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
	pump();
	SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
	pump();
	OK(xuiTableViewGetSelectedCell(table, &selected, &selected_column));
	int expected_column = expected_row < 0 ? -1 : column;
	int notified = xuiTableViewGetSelectCount(table) - before;
	printf("%s: content offset=%g cell y=%d h=%d expected row=%d, hit/hover/click=%d/%d/%d notifications=%d\n",
		label, offset, rect.fY - view.fY, rect.fH, expected_row, hit, hover, selected, notified);
	CHECK(hit == expected_row && hit_column == expected_column);
	CHECK(hover == expected_row && hover_column == expected_column);
	CHECK(selected == expected_row && selected_column == expected_column);
	CHECK(notified == (expected_row >= 0));
}

static int adapter_rows(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return 20;
}

static int adapter_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	(void)widget;
	cell->sText = "Virtual row";
	if (user && row == 1 && column == 0) cell->iRowSpan = 2;
	return XUI_OK;
}

static int edge_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	const int mode = *(const int*)user;
	(void)widget;
	cell->sText = "Boundary";
	cell->bDisabled = mode == 2 || (mode == 1 && (row == 0 || row == 19)) ||
		(column == 0 && row <= mode) || (column == 4 && row >= 19 - mode);
	return XUI_OK;
}

static void expect_key_cell(UINT vk, UINT scan, int ctrl, int row, int column)
{
	BYTE saved[256], keys[256] = {0};
	int before = xuiTableViewGetSelectCount(table), actual_row = -2, actual_column = -2;
	if (!GetKeyboardState(saved)) { FAIL(GetKeyboardState(saved)); return; }
	keys[VK_CONTROL] = keys[VK_LCONTROL] = ctrl ? 0x80 : 0;
	if (!SetKeyboardState(keys)) { FAIL(SetKeyboardState(keys)); return; }
	key(vk, scan);
	CHECK(SetKeyboardState(saved));
	OK(xuiTableViewGetSelectedCell(table, &actual_row, &actual_column));
	printf("%sVK 0x%02x: expected=(%d,%d) selected=(%d,%d) notifications=%d\n", ctrl ? "Ctrl+" : "",
		(unsigned)vk, row, column, actual_row, actual_column,
		xuiTableViewGetSelectCount(table) - before);
	CHECK(actual_row == row && actual_column == column);
	CHECK(xuiTableViewGetSelectCount(table) == before + (row >= 0));
	if (actual_row == row && actual_column == column && row >= 0) {
		xui_rect_t rect, view = xuiTableViewGetViewportRect(table);
		OK(xuiTableViewGetCellRect(table, row, column, &rect));
		CHECK(rect.fX >= view.fX && rect.fX + rect.fW <= view.fX + view.fW &&
			rect.fY >= view.fY && rect.fY + rect.fH <= view.fY + view.fH);
	}
}

static void keyboard_edges(void)
{
	int mode = 0;
	OK(xuiTableViewSetAdapter(table, adapter_rows, edge_cell, &mode));
	OK(xuiTableViewSetSelectedCell(table, 5, 2));
	expect_key_cell(VK_HOME, 0x147, 0, 5, 0);
	expect_key_cell(VK_END, 0x14f, 0, 5, 4);
	expect_key_cell(VK_HOME, 0x147, 1, 0, 2);
	expect_key_cell(VK_END, 0x14f, 1, 19, 3);
	mode = 1;
	OK(xuiTableViewSetSelectedCell(table, 5, 2));
	expect_key_cell(VK_HOME, 0x147, 1, 1, 2);
	expect_key_cell(VK_END, 0x14f, 1, 18, 3);
	mode = 2;
	OK(xuiTableViewSetSelectedCell(table, -1, -1));
	expect_key_cell(VK_HOME, 0x147, 1, -1, -1);
	expect_key_cell(VK_END, 0x14f, 1, -1, -1);
	OK(xuiTableViewSetAdapter(table, NULL, NULL, NULL));
}

static int keyboard_merge_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	(void)widget;
	(void)user;
	cell->sText = "Keyboard merge";
	if ((row == 5 && column == 2) || (row == 19 && column == 3)) cell->iColSpan = 2;
	if (row == 9 && column == 2) cell->iRowSpan = 3;
	return XUI_OK;
}

static void keyboard_merges(void)
{
	OK(xuiTableViewSetAdapter(table, adapter_rows, keyboard_merge_cell, NULL));
	OK(xuiTableViewSetSelectedCell(table, 5, 2));
	expect_key_cell(VK_RIGHT, 0x14d, 0, 5, 4);
	expect_key_cell(VK_LEFT, 0x14b, 0, 5, 2);
	OK(xuiTableViewSetSelectedCell(table, 9, 2));
	expect_key_cell(VK_DOWN, 0x150, 0, 12, 2);
	expect_key_cell(VK_UP, 0x148, 0, 9, 2);
	const int page = (int)(xuiTableViewGetViewportRect(table).fH / ROW_HEIGHT);
	CHECK(page >= 2 && page <= 10);
	OK(xuiTableViewSetSelectedCell(table, 10 - page, 2));
	expect_key_cell(VK_NEXT, 0x151, 0, 9, 2);
	OK(xuiTableViewSetSelectedCell(table, 6, 3));
	expect_key_cell(VK_UP, 0x148, 0, 5, 2);
	expect_key_cell(VK_END, 0x14f, 1, 19, 3);
	OK(xuiTableViewSetAdapter(table, NULL, NULL, NULL));
}

typedef struct activation_t {
	int count, row, column, mode;
} activation_t;

typedef struct accessibility_events_t {
	int selection, focus;
} accessibility_events_t;

static void record_activation(xui_widget widget, int row, int column, int mode, void* user)
{
	activation_t* activation = user;
	(void)widget;
	++activation->count;
	activation->row = row;
	activation->column = column;
	activation->mode = mode;
}

static void record_accessibility(xui_context context, xui_widget widget,
	const xui_accessibility_event_t* event, void* user)
{
	accessibility_events_t* events = user;
	(void)context;
	if (widget != table || event->iNodeId != 1) return;
	if (event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED) ++events->selection;
	if (event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED) ++events->focus;
}

static void expect_selection(const char* label, int row, int column,
	const activation_t* activation, int calls)
{
	int actual_row = -2, actual_column = -2;
	OK(xuiTableViewGetSelectedCell(table, &actual_row, &actual_column));
	printf("%s: selection=(%d,%d) activations=%d last=(%d,%d)\n", label,
		actual_row, actual_column, activation->count, activation->row, activation->column);
	CHECK(actual_row == row && actual_column == column);
	CHECK(activation->count == calls);
	CHECK(xuiGetFocusWidget(ui) == table);
}

static void removed_column_keyboard(void)
{
	activation_t activation = {0, -1, -1, -1};
	accessibility_events_t events = {0};
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	OK(xuiTableViewSetColumns(table, columns, 5));
	OK(xuiTableViewSetAdapter(table, adapter_rows, keyboard_merge_cell, NULL));
	OK(xuiTableViewSetSelect(table, record_activation, &activation));
	OK(xuiSetFocusWidget(ui, table));

	OK(xuiTableViewSetSelectedCell(table, 5, 2));
	OK(xuiTableViewSetColumns(table, columns, 4));
	OK(xuiLayout(ui));
	OK(xuiWidgetGetAccessibleNode(table, 1 + 5 * 4 + 2, &node));
	CHECK((node.iState & (XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED)) ==
		(XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED) && node.iColumnCount == 2);
	key(VK_RETURN, 0x1c);
	expect_selection("unrelated column removed", 5, 2, &activation, 1);
	CHECK(activation.row == 5 && activation.column == 2 && activation.mode == XUI_TABLE_VIEW_SELECTION_CELL);

	OK(xuiTableViewSetColumns(table, columns, 5));
	OK(xuiTableViewSetSelectedCell(table, 19, 3));
	OK(xuiWidgetGetAccessibleNode(table, 1 + 19 * 5 + 3, &node));
	CHECK((node.iState & (XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED)) ==
		(XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED) && node.iColumnCount == 2);
	OK(xuiUpdate(ui, 0));
	OK(xuiSetAccessibilityEventCallback(ui, record_accessibility, &events));
	OK(xuiTableViewSetColumnsCopy(table, columns, 3));
	OK(xuiUpdate(ui, 0));
	printf("column removal accessibility invalidations: selection=%d focus=%d\n",
		events.selection, events.focus);
	CHECK(events.selection == 1 && events.focus == 1);
	OK(xuiSetAccessibilityEventCallback(ui, NULL, NULL));
	expect_selection("selected merge anchor removed", -1, -1, &activation, 1);
	OK(xuiWidgetGetAccessibleNode(table, 0, &node));
	CHECK(node.iColumnCount == 3 && (node.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	key(VK_RETURN, 0x1c);
	expect_selection("Enter after removal", -1, -1, &activation, 1);
	key(VK_SPACE, 0x39);
	expect_selection("Space after removal", -1, -1, &activation, 1);
	key(VK_DOWN, 0x150);
	expect_selection("Down starts a new selection", 0, 0, &activation, 2);

	activation.count = 0;
	OK(xuiTableViewSetSelectedCell(table, 0, 0));
	OK(xuiTableViewSetColumns(table, NULL, 0));
	OK(xuiLayout(ui));
	key(VK_RETURN, 0x1c);
	expect_selection("no columns", -1, -1, &activation, 0);
	CHECK(xuiWidgetGetAccessibleNodeCount(table) == 1);
	OK(xuiTableViewSetColumns(table, columns, 5));
	OK(xuiLayout(ui));
	expect_selection("restoring columns does not restore selection", -1, -1, &activation, 0);

	activation.count = 0;
	OK(xuiTableViewSetSelectedRow(table, 4));
	OK(xuiTableViewSetColumns(table, columns, 1));
	key(VK_RETURN, 0x1c);
	expect_selection("row selection is independent of removed columns", 4, -1, &activation, 1);
	CHECK(activation.row == 4 && activation.column == -1 && activation.mode == XUI_TABLE_VIEW_SELECTION_ROW);
	OK(xuiTableViewSetSelect(table, NULL, NULL));
	OK(xuiTableViewSetAdapter(table, NULL, NULL, NULL));
}

typedef struct navigation_provider_t {
	xui_widget sibling;
	int trigger_read, anchor_reads, reentries;
	int move_focus;
} navigation_provider_t;

static int navigation_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	navigation_provider_t* provider = user;
	cell->sText = "Virtual navigation";
	if (row == 9 && column == 2) {
		cell->iRowSpan = cell->iColSpan = 2;
		if (provider->trigger_read && ++provider->anchor_reads == provider->trigger_read) {
			provider->trigger_read = 0;
			++provider->reentries;
			if (provider->move_focus) OK(xuiSetFocusWidget(ui, provider->sibling));
			else OK(xuiTableViewSetSelectedCell(widget, 7, 3));
		}
	}
	return XUI_OK;
}

static void navigation_accessible_cell(int row, int column, unsigned expected)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	OK(xuiWidgetGetAccessibleNode(table, 1 + row * (int)ARRAYSIZE(columns) + column, &node));
	CHECK((node.iState & (XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED)) == expected);
}

static void keyboard_provider_reentry(xui_widget root)
{
	navigation_provider_t provider = {0};
	const unsigned selected_focused = XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED;
	const float x = 78.5f, y = 94.5f;
	xui_rect_t anchor, covered, view;
	xui_accessible_node_t hidden = {.iSize = sizeof(hidden)};

	REQUIRE(xuiWidgetCreate(ui, &provider.sibling) == XUI_OK &&
		xuiWidgetAddChild(root, provider.sibling) == XUI_OK &&
		xuiWidgetSetRect(provider.sibling, (xui_rect_t){280, 30, 25, 24}) == XUI_OK &&
		xuiWidgetSetFocusable(provider.sibling, 1) == XUI_OK);
	REQUIRE(xuiTableViewSetAdapter(table, adapter_rows, navigation_cell, &provider) == XUI_OK &&
		xuiTableViewSetDefaultMetrics(table, 0, 24.75f, 24) == XUI_OK && xuiLayout(ui) == XUI_OK);
	view = xuiTableViewGetViewportRect(table);
	OK(xuiWidgetGetAccessibleNode(table, 2, &hidden));
	CHECK((hidden.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && !hidden.iActions);

	for (int phase = 1; phase <= 4; ++phase) {
		int page = phase == 4;
		int start_row = page ? 10 - (int)(view.fH / 24.75f) : 8;
		int row = -1, column = -1;
		float ox = 0, oy = 0;
		OK(xuiSetFocusWidget(ui, table));
		OK(xuiTableViewSetSelectedCell(table, start_row, 3));
		OK(xuiTableViewSetOffset(table, x, y));
		OK(xuiTableViewGetCellRect(table, 9, 2, &anchor));
		OK(xuiTableViewGetCellRect(table, 9, 3, &covered));
		CHECK(anchor.fX == covered.fX && anchor.fY == covered.fY && anchor.fW == covered.fW && anchor.fH == covered.fH);
		CHECK(anchor.fX < view.fX && anchor.fY + anchor.fH > view.fY + view.fH);
		int before = xuiTableViewGetSelectCount(table);
		provider.trigger_read = page ? 1 : phase;
		int trigger_read = provider.trigger_read;
		provider.anchor_reads = provider.reentries = 0;
		provider.move_focus = phase == 2;
		key(page ? VK_NEXT : VK_DOWN, page ? 0x151 : 0x150);
		CHECK(provider.reentries == 1);
		provider.trigger_read = 0;
		OK(xuiTableViewGetSelectedCell(table, &row, &column));
		OK(xuiTableViewGetOffset(table, &ox, &oy));
		printf("%s after anchor read %d: cell=(%d,%d) offset=(%g,%g) table-focus=%d notifications=%d\n",
			page ? "Page Down" : "Down", trigger_read, row, column, ox, oy,
			xuiGetFocusWidget(ui) == table, xuiTableViewGetSelectCount(table) - before);
		CHECK(row == (provider.move_focus ? 8 : 7) && column == 3);
		CHECK(xuiGetFocusWidget(ui) == (provider.move_focus ? provider.sibling : table));
		CHECK(ox == x && oy == y);
		CHECK(xuiTableViewGetSelectCount(table) == before);
		navigation_accessible_cell(9, 2, 0);
		navigation_accessible_cell(provider.move_focus ? 8 : 7, 3,
			provider.move_focus ? XUI_ACCESSIBLE_STATE_SELECTED : selected_focused);
	}

	OK(xuiSetFocusWidget(ui, table));
	OK(xuiTableViewSetSelectedCell(table, 8, 3));
	OK(xuiTableViewSetOffset(table, x, y));
	expect_key_cell(VK_DOWN, 0x150, 0, 9, 2);
	navigation_accessible_cell(9, 2, selected_focused);
	OK(xuiTableViewSetSelectedCell(table, 10 - (int)(view.fH / 24.75f), 3));
	OK(xuiTableViewSetOffset(table, x, y));
	expect_key_cell(VK_NEXT, 0x151, 0, 9, 2);
	navigation_accessible_cell(9, 2, selected_focused);
done:
	OK(xuiTableViewSetAdapter(table, NULL, NULL, NULL));
}

typedef struct row_paint_t {
	int row, calls, top;
} row_paint_t;

static int record_row_paint(xui_widget widget, int row, int column, const xui_table_view_cell_t* cell,
	xui_draw_context draw, xui_rect_t rect, int state, void* user)
{
	row_paint_t* paint = user;
	(void)widget;
	(void)cell;
	(void)draw;
	(void)state;
	if (row == paint->row && column == 0) {
		++paint->calls;
		paint->top = rect.fY;
	}
	return 0;
}

static void fractional_rows(void)
{
	static int merged;
	xui_table_view_row_t prefix = {.fHeight = 24.75f};
	xui_surface target = NULL;
	const xui_surface_desc_t surface = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
		WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	const xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	row_paint_t paint = {.row = 6, .top = -1};
	OK(xuiTableViewSetRows(table, &prefix, 1));
	OK(xuiTableViewSetAdapter(table, adapter_rows, adapter_cell, NULL));
	OK(xuiTableViewSetDefaultMetrics(table, 0, 24.75f, 24));
	OK(xuiLayout(ui));
	fractional_row_hit("last pixel of stored row", 0, 0, 0, 24, 0);
	fractional_row_hit("first pixel of virtual row", 0, 1, 0, 25, 1);
	fractional_row_hit("first pixel at fractional scroll", 0.5f, 1, 0, 24, 1);
	fractional_row_hit("virtual row fills the former gap", 0, 1, 0, 48, 1);
	fractional_row_hit("last pixel after fractional top clipping", 24.5f, 1, 0, 24, 1);
	fractional_row_hit("next virtual row after clipping", 24.5f, 2, 0, 25, 2);

	xui_rect_t view = xuiTableViewGetViewportRect(table);
	float offset = 6 * 24.75f - view.fH + 1;
	OK(xuiTableViewSetOffset(table, 0, offset));
	OK(xuiTableViewSetCellRenderer(table, record_row_paint, &paint));
	OK(xuiSurfaceCreate(ui, &target, &surface));
	if (target) {
		OK(xuiRender(ui, target, &full, 1));
		printf("bottom-edge virtual row: renderer calls=%d top=%d expected=%d\n", paint.calls, paint.top, view.fH - 1);
		CHECK(paint.calls == 1 && paint.top == view.fH - 1);
		xuiSurfaceReleaseChecked(target);
	}
	OK(xuiTableViewSetCellRenderer(table, NULL, NULL));
	fractional_row_hit("last viewport pixel", offset, 6, 0, view.fH - 1, 6);

	OK(xuiTableViewSetAdapter(table, adapter_rows, adapter_cell, &merged));
	fractional_row_hit("merged cell owns last pixel of anchor row", 0, 1, 0, 49, 1);
	fractional_row_hit("merged cell owns first pixel of covered row", 0, 2, 0, 50, 1);
	fractional_row_hit("last pixel of merged cell", 0, 2, 0, 73, 1);
	fractional_row_hit("first pixel below a merge", 0, 3, 0, 74, 3);
	OK(xuiTableViewSetAdapter(table, NULL, NULL, NULL));
	OK(xuiLayout(ui));
	fractional_row_hit("blank space below the last row", 0, 0, 0, 25, -1);
}

static void sort_header(const char* label, int x, int y, int col, int descending)
{
	int sorts = xuiTableViewGetSortCount(table), resizes = xuiTableViewGetColumnResizeCount(table);
	int cursor = xuiQueryCursor(ui, x, y), direction = -1;
	gesture(x, y, x);
	int sorted = xuiTableViewGetSortColumn(table, &direction);
	printf("%s: cursor=%d sort delta=%d column=%d descending=%d resize delta=%d\n", label,
		cursor, xuiTableViewGetSortCount(table) - sorts, sorted, direction,
		xuiTableViewGetColumnResizeCount(table) - resizes);
	CHECK(cursor != XUI_CURSOR_RESIZE_EW);
	CHECK(xuiTableViewGetSortCount(table) == sorts + 1 && sorted == col && direction == descending);
	CHECK(xuiTableViewGetColumnResizeCount(table) == resizes);
}

static void headers(xui_widget clip)
{
	xui_rect_t world = xuiWidgetGetWorldRect(table), view = xuiTableViewGetViewportRect(table);
	int left = world.fX + view.fX, right = left + view.fW, y = world.fY + view.fY - 10;
	float edge = 72 + 90 + 88 - view.fW;
	CHECK(edge > 2 && right < world.fX + world.fW);
	OK(xuiTableViewSetOffset(table, 74, ROW_HEIGHT));
	sort_header("divider clipped on the left", left + 1, y, 2, 0);
	OK(xuiTableViewSetOffset(table, edge - 2, ROW_HEIGHT));
	sort_header("divider in the full-scrollbar gutter", right - 1, y, 3, 0);
	OK(xuiTableViewSetOffset(table, edge - 0.75f, ROW_HEIGHT));
	float fractional_offset = 0.0f;
	OK(xuiTableViewGetOffset(table, &fractional_offset, NULL));
	CHECK(fractional_offset == edge - 0.75f);
	sort_header("fractional offset snaps the divider out of the header", right - 1, y, 3, 1);
	OK(xuiTableViewSetOffset(table, 71.25f, ROW_HEIGHT));
	CHECK(xuiQueryCursor(ui, left, y) == XUI_CURSOR_RESIZE_EW);

	OK(xuiTableViewSetOffset(table, edge, ROW_HEIGHT));
	int sorts = xuiTableViewGetSortCount(table), resizes = xuiTableViewGetColumnResizeCount(table);
	CHECK(xuiQueryCursor(ui, right - 1, y) == XUI_CURSOR_RESIZE_EW);
	gesture(right - 1, y, right - 9);
	printf("visible divider on the last header pixel: width=%g sort delta=%d resize delta=%d\n",
		xuiTableViewGetColumnWidth(table, 3), xuiTableViewGetSortCount(table) - sorts,
		xuiTableViewGetColumnResizeCount(table) - resizes);
	CHECK(xuiTableViewGetColumnWidth(table, 3) == 80 && xuiTableViewGetSortCount(table) == sorts &&
		xuiTableViewGetColumnResizeCount(table) == resizes + 1);

	OK(xuiTableViewSetOffset(table, 20, ROW_HEIGHT));
	xui_rect_t bounds = xuiWidgetGetRect(clip);
	int clip_right = left + 72 + 90 - 20 - 2;
	bounds.fW = clip_right - bounds.fX;
	OK(xuiWidgetSetRect(clip, bounds));
	OK(xuiLayout(ui));
	sort_header("divider clipped by an ancestor", clip_right - 1, y, 2, 0);
	sort_header("repeated click on the clipped header", clip_right - 1, y, 2, 1);
}

static int frame(void* user)
{
	(void)user;
	xui_widget root, clip;

	RECT client;
	xui_table_view_desc_t desc = {.iSize = sizeof(desc),
		.arrColumns = columns, .iColumnCount = sizeof(columns) / sizeof(columns[0]),
		.arrRows = rows, .iRowCount = sizeof(rows) / sizeof(rows[0]),
		.fDefaultRowHeight = ROW_HEIGHT, .fHeaderHeight = 24,
		.iScrollbarMode = XUI_SCROLLBAR_MODE_FULL, .iSelectionMode = XUI_TABLE_VIEW_SELECTION_CELL};
	window = (HWND)xgePlatformNativeHandle();
	REQUIRE(window && IsWindow(window));
	ShowWindow(window, SW_HIDE);
	REQUIRE(GetClientRect(window, &client) && client.right == WIDTH && client.bottom == HEIGHT);
	REQUIRE(xuiCreate(&ui) == XUI_OK &&
		xuiSetViewportSize(ui, WIDTH, HEIGHT) == XUI_OK);
	REQUIRE(xuiWidgetCreate(ui, &root) == XUI_OK && xuiSetRootWidget(ui, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiWidgetCreate(ui, &clip) == XUI_OK && xuiWidgetAddChild(root, clip) == XUI_OK &&
		xuiWidgetSetLayoutType(clip, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiWidgetSetRect(clip, (xui_rect_t){20, 20, 280, 205}) == XUI_OK &&
		xuiWidgetSetOverflow(clip, XUI_OVERFLOW_CLIP) == XUI_OK);
	REQUIRE(xuiTableViewCreate(ui, &table, &desc) == XUI_OK && xuiWidgetAddChild(clip, table) == XUI_OK &&
		xuiWidgetSetRect(table, (xui_rect_t){10, 10, 210, 155}) == XUI_OK && xuiLayout(ui) == XUI_OK);
	ran = 1;
	pump();
	if (provider_reentry_only) {
		keyboard_provider_reentry(root);
		goto done;
	}
	if (removed_column_only) {
		removed_column_keyboard();
		goto done;
	}
	keyboard();
	keyboard_edges();
	keyboard_merges();
	headers(clip);
	fractional_rows();
	keyboard_provider_reentry(root);
	removed_column_keyboard();
done:
	if (ui) xuiDestroy(ui);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	if (argc > 1) {
		if (argc != 2) return 2;
		if (strcmp(argv[1], "--provider-reentry") == 0) provider_reentry_only = 1;
		else if (strcmp(argv[1], "--removed-column") == 0) removed_column_only = 1;
		else return 2;
	}
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-TableView-Test-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	xge_desc_t desc = {.sTitle = "XUI TableView Win32 test", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("TableView Win32: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
