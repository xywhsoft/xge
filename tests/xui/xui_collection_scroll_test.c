#include "xui_control_pixel_test.h"

enum { LIST, TREE, TABLE, COUNT = 40, HEIGHT = 20 };

static int rows_seen;

static int row_callback(xui_widget w, int i, xui_draw_context draw, xui_rect_t r, int state, void* parent)
{
	PIXEL_CHECK((i == 0) == !(state & XUI_LIST_ITEM_DISABLED));
	if (!i) PIXEL_CHECK(xuiWidgetSetEnabled(parent, 0) == XUI_OK);
	++rows_seen;
	return 1;
}

static int node_callback(xui_widget w, int id, int i, const xui_tree_view_node_t* node,
	xui_draw_context draw, xui_rect_t r, int state, void* parent)
{
	return row_callback(w, i, draw, r, state, parent);
}

static xui_rect_t selection, outline;

static int fill_row(xui_test_hooks h, xui_draw_context draw, xui_rect_t rect, uint32_t color)
{
	if (color == 0x123456ff) selection = rect;
	return XUI_OK;
}

static int stroke_row(xui_test_hooks h, xui_draw_context draw, xui_rect_t rect, float width, uint32_t color)
{
	if (color == 0x345678ff) outline = rect;
	return XUI_OK;
}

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
		.fItemHeight = HEIGHT, .iSelected = 0, .iSelectedColor = 0x123456ff, .iFocusColor = 0x345678ff};
	xui_tree_view_desc_t tree = {.iSize = sizeof(tree), .arrNodes = nodes, .iNodeCount = COUNT,
		.fItemHeight = HEIGHT, .iSelectedId = 1, .iSelectedColor = 0x123456ff, .iFocusColor = 0x345678ff};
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
	if (kind == LIST) PIXEL_CHECK(xuiListViewGetScroll(w) == 0);
	if (kind == TREE) PIXEL_CHECK(xuiTreeViewGetScroll(w) == 0);
	xui_rect_t view = xuiWidgetGetWorldRect(viewport);
	int x = view.fX + 55, y = view.fY + HEIGHT / 2;
	/* Restore the last dispatched position, not a later queued mouse move. */
	PIXEL_CHECK(xuiInputPointerMove(c, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerMoveEx(c, 7, XUI_POINTER_TYPE_PEN, x + 80, y + 2 * HEIGHT, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && hovered(w, kind) == 2);
	PIXEL_CHECK(xuiInputPointerCancelEx(c, 7, XUI_POINTER_TYPE_PEN) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerMove(c, x, y + HEIGHT, 0) == XUI_OK);
	xui_event_t event;
	PIXEL_CHECK(xuiPollEvent(c, &event) == 1 && event.iType == XUI_EVENT_POINTER_LEAVE);
	PIXEL_CHECK(xuiDispatchEvent(c, &event) == XUI_OK && hovered(w, kind) == 0);
	if (kind == TABLE) PIXEL_CHECK(log.calls == 3 && log.row == 0 && log.column == 0);
	PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && hovered(w, kind) == 1);

	/* Pointer identity includes the device type. Capture loss followed by
	 * leave restores the touch once, even though the mouse also remains. */
	PIXEL_CHECK(xuiInputPointerMoveEx(c, 7, XUI_POINTER_TYPE_TOUCH, x + 80, y + 2 * HEIGHT, 0) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerMoveEx(c, 7, XUI_POINTER_TYPE_PEN, x, y + 3 * HEIGHT, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && hovered(w, kind) == 3);
	PIXEL_CHECK(xuiSetPointerCaptureEx(c, 7, XUI_POINTER_TYPE_PEN, w) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerCancelEx(c, 7, XUI_POINTER_TYPE_PEN) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && hovered(w, kind) == 2);
	if (kind == TABLE) PIXEL_CHECK(log.calls == 7 && log.row == 2 && log.column == 1);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerLeave(c) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
	PIXEL_CHECK(hovered(w, kind) == 2 && !(xuiWidgetGetDirtyFlags(viewport) & XUI_WIDGET_DIRTY_CACHE));
	PIXEL_CHECK(xuiInputPointerCancelEx(c, 7, XUI_POINTER_TYPE_TOUCH) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && hovered(w, kind) == -1);
	if (kind == TABLE) PIXEL_CHECK(log.calls == 8 && log.row == -1 && log.column == -1);
	log = (hover_log){0};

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
	} else {
		/* The first row is clipped by six pixels. Adjacent moves in both
		 * directions touch 34 pixels, a jump must not repaint intervening rows. */
		PIXEL_CHECK((kind == LIST ? xuiListViewSetScroll(w, 5.75f) : xuiTreeViewSetScroll(w, 5.75f)) == XUI_OK);
		PIXEL_CHECK(xuiInputPointerMove(c, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
		const int targets[] = {1, 0, 3, 3};
		for (int i = 0; i < 4; ++i) {
			PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
			xuiClearDamage(c);
			PIXEL_CHECK(xuiInputPointerMove(c, x, y + targets[i] * HEIGHT, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
			PIXEL_CHECK(hovered(w, kind) == targets[i]);
			xui_rect_i_t damage[2] = {0};
			PIXEL_CHECK(xuiGetDamageRects(c, damage, 2) == (i < 2 ? 1 : i == 2 ? 2 : 0));
			if (i < 2) PIXEL_CHECK(damage[0].iY == view.fY && damage[0].iH == 34);
			if (i == 2) PIXEL_CHECK(damage[0].iH + damage[1].iH == 34);
		}
		/* A compact row's selection and keyboard outline must not spill into the next row. */
		PIXEL_CHECK(xuiSetFocusWidget(c, w) == XUI_OK);
		PIXEL_CHECK((kind == LIST ? xuiListViewSetMetrics(w, 2, 4, 1) :
			xuiTreeViewSetMetrics(w, 2, 14, 4, 1)) == XUI_OK);
		PIXEL_CHECK(xuiLayout(c) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
		PIXEL_CHECK((kind == LIST ? xuiListViewSetSelected(w, 2) : xuiTreeViewSetSelected(w, 3)) == XUI_OK);
		f.proxy.hooks.drawRectFill = fill_row;
		f.proxy.hooks.drawRectStroke = stroke_row;
		selection = outline = (xui_rect_t){0};
		pixel_paint(&f, viewport, 0);
		PIXEL_CHECK(selection.fH > 0 && selection.fY >= 4 && selection.fY + selection.fH <= 6);
		PIXEL_CHECK(outline.fH == selection.fH && outline.fY == selection.fY && outline.fW == selection.fW);
		rows_seen = 0;
		PIXEL_CHECK((kind == LIST ? xuiListViewSetItemRenderer(w, row_callback, f.root) :
			xuiTreeViewSetItemRenderer(w, node_callback, f.root)) == XUI_OK);
		pixel_paint(&f, viewport, 0);
		PIXEL_CHECK(rows_seen == COUNT);
	}
cleanup:
	pixel_cleanup(&f);
}

static int merged_cell(xui_widget w, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	++*(int*)user;
	if (!row && column == 1) {
		cell->iRowSpan = 3;
		cell->iColSpan = 2;
	}
	return XUI_OK;
}

static void check_hover_damage(int mode)
{
	pixel_fixture_t f;
	xui_widget table;
	hover_log log = {0};
	int reads = 0;
	xui_table_view_column_t columns[3] = {{.fWidth=60}, {.fWidth=60}, {.fWidth=60}};
	xui_table_view_desc_t desc = {.iSize=sizeof(desc), .arrColumns=columns, .iColumnCount=3,
		.iRowCount=12, .fDefaultRowHeight=20.25f, .iSelectionMode=mode, .iSelectedRow=-1,
		.iSelectedColumn=-1, .onCell=merged_cell, .pAdapterUser=&reads};
	if (!pixel_init(&f)) { PIXEL_CHECK(0); goto cleanup; }
	xui_context c = f.context;
	PIXEL_CHECK(xuiTableViewCreate(c, &table, &desc) == XUI_OK && xuiWidgetAddChild(f.root, table) == XUI_OK);
	PIXEL_CHECK(xuiTableViewSetHover(table, hover, &log) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(table, (xui_rect_t){30, 25, 220, 176}) == XUI_OK && xuiLayout(c) == XUI_OK);
	xui_widget viewport = xuiTableViewGetViewportWidget(table);
	/* Isolate damage from the separate tooltip lookup on each pointer move. */
	PIXEL_CHECK(xuiWidgetSetTooltipResolver(viewport, NULL, NULL) == XUI_OK);
	xui_rect_t v = xuiWidgetGetWorldRect(viewport);
	int whole = mode == XUI_TABLE_VIEW_SELECTION_ROW;
	PIXEL_CHECK(xuiInputPointerMove(c, v.fX + 5, v.fY + 110, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
	for (int enter = 1; enter >= 0; --enter) {
		PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
		xuiClearDamage(c);
		reads = 0;
		/* Enter the row through an ordinary cell, or the merge through its covered corner. */
		int x = enter && !whole ? 150 : 5, y = enter ? (whole ? 5 : 55) : 110;
		PIXEL_CHECK(xuiInputPointerMove(c, v.fX + x, v.fY + y, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
		PIXEL_CHECK(reads == 0 && log.row == (enter ? 0 : 5) && log.column == (enter && !whole));
		xui_rect_i_t damage[2] = {0};
		PIXEL_CHECK(xuiGetDamageRects(c, damage, 2) == 2);
		xui_rect_i_t top = damage[damage[0].iY != v.fY];
		PIXEL_CHECK(top.iX == v.fX + (whole ? 0 : 60) && top.iW == (whole ? v.fW : 120));
		PIXEL_CHECK(top.iY == v.fY && top.iH == 61);
		if (enter) {
			PIXEL_CHECK(xuiInputPointerMove(c, v.fX + 70, v.fY + 5, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
			PIXEL_CHECK(reads == 0 && log.calls == 2 + whole && log.row == 0 && log.column == 1);
		}
	}
	PIXEL_CHECK(log.calls == 3 + whole);
cleanup:
	pixel_cleanup(&f);
}

int main(void)
{
	for (int kind = LIST; kind <= TABLE; ++kind) check_scroll(kind);
	check_hover_damage(XUI_TABLE_VIEW_SELECTION_ROW);
	check_hover_damage(XUI_TABLE_VIEW_SELECTION_CELL);
	return pixel_result("xui_collection_scroll_test");
}
