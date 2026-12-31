#include "xui_control_pixel_test.h"

enum { LIST, TREE, TABLE, COUNT = 40, HEIGHT = 20 };

typedef struct hover_log {
	int calls, row, column;
} hover_log;

static void hover(xui_widget w, int row, int column, int mode, void* user)
{
	hover_log* log = user;
	*log = (hover_log){log->calls + 1, row, column};
}

static void close_table(xui_widget w, int row, int column, int mode, void* user)
{
	int* calls = user;
	++*calls;
	if ( row < 0 ) {
		/* Detaching the hovered subtree sends one synchronous leave. */
		PIXEL_CHECK(*calls == 2 && column == -1);
		return;
	}
	PIXEL_CHECK(*calls == 1 && row == 6 && column == 1);
	PIXEL_CHECK(xuiWidgetDestroyChecked(w) == XUI_OK);
}

static int hovered(xui_widget w, int kind)
{
	if (kind == LIST) return xuiListViewGetHoverIndex(w);
	if (kind == TREE) return xuiTreeViewGetHoverIndex(w);
	int row = -1;
	PIXEL_CHECK(xuiTableViewGetHoverCell(w, &row, NULL) == XUI_OK);
	return row;
}

static void check_scroll(int kind)
{
	pixel_fixture_t f;
	xui_widget w = NULL;
	hover_log log = {0};
	const char* labels[COUNT];
	xui_tree_view_node_t nodes[COUNT];
	xui_table_view_row_t rows[COUNT] = {0};
	xui_table_view_column_t columns[] = {
		{.sTitle = "Name", .fWidth = 120}, {.sTitle = "Value", .fWidth = 140}
	};
	for (int i = 0; i < COUNT; ++i) {
		labels[i] = "Row";
		nodes[i] = (xui_tree_view_node_t){.iId = i + 1, .iParent = -1, .sText = labels[i], .bEnabled = 1};
	}
	xui_list_view_desc_t list = {.iSize = sizeof(list), .arrItems = labels, .iItemCount = COUNT,
		.fItemHeight = HEIGHT, .iSelected = -1};
	xui_tree_view_desc_t tree = {.iSize = sizeof(tree), .arrNodes = nodes, .iNodeCount = COUNT,
		.fItemHeight = HEIGHT, .iSelectedId = -1};
	xui_table_view_desc_t table = {.iSize = sizeof(table), .arrColumns = columns, .iColumnCount = 2,
		.arrRows = rows, .iRowCount = COUNT, .fDefaultRowHeight = HEIGHT, .fHeaderHeight = 24,
		.iSelectionMode = XUI_TABLE_VIEW_SELECTION_CELL, .iSelectedRow = -1, .iSelectedColumn = -1};
	if (!pixel_init(&f)) { PIXEL_CHECK(0); goto cleanup; }
	xui_context c = f.context;
	int status = kind == LIST ? xuiListViewCreate(c, &w, &list) :
		kind == TREE ? xuiTreeViewCreate(c, &w, &tree) : xuiTableViewCreate(c, &w, &table);
	PIXEL_CHECK(status == XUI_OK && w);
	if (!w) goto cleanup;
	PIXEL_CHECK(xuiWidgetAddChild(f.root, w) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){30, 25, 180, 135}) == XUI_OK);
	if (kind == TABLE) PIXEL_CHECK(xuiTableViewSetHover(w, hover, &log) == XUI_OK);
	PIXEL_CHECK(xuiLayout(c) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
	xui_widget viewport = kind == LIST ? xuiListViewGetViewportWidget(w) :
		kind == TREE ? xuiTreeViewGetViewportWidget(w) : xuiTableViewGetViewportWidget(w);
	xui_rect_t view = xuiWidgetGetWorldRect(viewport);
	int x = view.fX + 55, y = view.fY + HEIGHT / 2;
	PIXEL_CHECK(xuiInputPointerMove(c, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
	PIXEL_CHECK(hovered(w, kind) == 0);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
	/* An unconsumed wheel at the top must not erase the hover or dirty either cache. */
	PIXEL_CHECK(xuiInputPointerWheel(c, x, y, 0, 1, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
	PIXEL_CHECK(hovered(w, kind) == 0);
	PIXEL_CHECK(!(xuiWidgetGetDirtyFlags(viewport) & XUI_WIDGET_DIRTY_CACHE));
	if (kind == TABLE) PIXEL_CHECK(log.calls == 1 && log.row == 0);
	PIXEL_CHECK(xuiInputPointerWheel(c, x, y, 0, -1, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
	int row = kind == LIST ? 1 : 3;
	PIXEL_CHECK(hovered(w, kind) == row);
	PIXEL_CHECK(!(xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_CACHE));
	PIXEL_CHECK(xuiWidgetGetDirtyFlags(viewport) & XUI_WIDGET_DIRTY_CACHE);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
	if (kind == TABLE) {
		PIXEL_CHECK(log.calls == 2 && log.row == row && log.column == 0);
		PIXEL_CHECK(xuiTableViewGetFirstVisible(w) == row);
		PIXEL_CHECK(xuiTableViewSetOffset(w, 0, HEIGHT * 8) == XUI_OK);
		PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK && xuiTableViewGetFirstVisible(w) == 8);
		PIXEL_CHECK(xuiTableViewEnsureCellVisible(w, 0, 0) == XUI_OK);
		PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK && xuiTableViewGetFirstVisible(w) == 0);
		int left = xuiTableViewGetColumn(w, 0)->tRect.fX;
		PIXEL_CHECK(xuiTableViewSetOffset(w, 50, 0) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
		PIXEL_CHECK(xuiTableViewGetColumn(w, 0)->tRect.fX == left - 50);
		PIXEL_CHECK(xuiInputSetModifiers(c, XUI_MOD_SHIFT) == XUI_OK);
		PIXEL_CHECK(xuiInputPointerWheel(c, x, y, 0, -1, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
		PIXEL_CHECK(xuiInputSetModifiers(c, 0) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
		PIXEL_CHECK(log.row == 0 && log.column == 1 && xuiTableViewGetColumn(w, 0)->tRect.fX < left - 50);

		/* The wheel lands inside a merged cell. A later queued move must not
		 * replace its coordinates or generate a second hover for the same owner. */
		xui_table_view_merge_span_t span = {3, 0, 2, 2};
		PIXEL_CHECK(xuiTableViewSetMergeSpans(w, &span, 1) == XUI_OK);
		int before = log.calls;
		PIXEL_CHECK(xuiInputPointerWheel(c, x, y, 0, -1, 0) == XUI_OK);
		PIXEL_CHECK(xuiInputPointerMove(c, x, y + HEIGHT, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
		PIXEL_CHECK(log.calls == before + 1 && log.row == 3 && log.column == 0);

		int closes = 0;
		PIXEL_CHECK(xuiTableViewSetHover(w, close_table, &closes) == XUI_OK);
		PIXEL_CHECK(xuiInputPointerWheel(c, x, y, 0, -1, 0) == XUI_OK);
		/* This later move targets column zero. The wheel still belongs to column one. */
		PIXEL_CHECK(xuiInputPointerMove(c, x - 40, y, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
		PIXEL_CHECK(closes == 2 && xuiWidgetGetChildCount(f.root) == 0);
	}
cleanup:
	pixel_cleanup(&f);
}

int main(void)
{
	for (int kind = LIST; kind <= TABLE; ++kind) check_scroll(kind);
	return pixel_result("xui_collection_scroll_test");
}
