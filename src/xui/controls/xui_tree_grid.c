#include "xui_config.h"
#if XUI_ENABLE_TREE_GRID
#include "xui_internal.h"
#include "xui_table_view_outline.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct tree_grid_node {
	int id, parent, depth, first, next, row;
	bool expanded, disabled, readOnly;
	char** cells;
} tree_grid_node;

typedef struct tree_grid_index {
	int id, index;
} tree_grid_index;

typedef struct tree_grid_model {
	tree_grid_node* nodes;
	char** cells;
	tree_grid_index* ids;
	int* visible;
	int count, columns, root, rows;
} tree_grid_model;

typedef struct tree_grid {
	xui_widget widget, view, editor;
	tree_grid_model model;
	int column, sort;
	bool descending, busy;
	float indent;
	xui_tree_grid_event_proc event;
	void* user;
	xui_widget_event_proc tableKey;
	void* keyUser;
#if XUI_ENABLE_TABLE_GRID
	char* pending;
	bool resort;
#endif
} tree_grid;

static int treeGridInit(xui_widget widget, void* data, const void* desc, void* user);

static tree_grid* treeGridData(xui_widget widget)
{
	xui_widget_type type = xuiWidgetGetType(widget);
	return type && type->onInit == treeGridInit ? widget->pTypeData : NULL;
}

#include "xui_tree_grid_model.inl"

static bool treeGridEditing(tree_grid* g)
{
#if XUI_ENABLE_TABLE_GRID
	return g->editor && xuiTableGridIsEditing(g->editor);
#else
	(void)g;
	return false;
#endif
}

static int treeGridEnter(tree_grid* g)
{
	if (!g) return XUI_ERROR_INVALID_ARGUMENT;
	if (g->busy || treeGridEditing(g)) return XUI_ERROR_BUSY;
	xuiInternalOperationEnter(g->widget->pContext);
	g->busy = true;
	return XUI_OK;
}

static int treeGridLeave(tree_grid* g, int rc)
{
	g->busy = false;
	xuiInternalOperationLeave(g->widget->pContext);
	return rc;
}

static void treeGridNotify(tree_grid* g, int event, int id, int column, int value)
{
	if (g->event && treeGridData(g->widget) == g && !xuiInternalContextDestroyPending(g->widget->pContext))
		XUI_INTERNAL_CALLBACK_VOID(g->widget, g->event, xui_tree_grid_event_proc, g->user,
			g->widget, event, id, column, value);
}

static int treeGridCount(xui_widget view, void* user)
{
	(void)view;
	return ((tree_grid*)user)->model.rows;
}

static int treeGridCell(xui_widget view, int row, int col, xui_table_view_cell_t* cell, void* user)
{
	(void)view;
	tree_grid* g = user;
	tree_grid_node* n = treeGridAt(&g->model, row);
	if (!n || col < 0 || col >= g->model.columns) return 0;
	cell->sText = treeGridText(n, col);
	cell->bDisabled = n->disabled;
	cell->bReadOnly = !g->editor || n->readOnly;
	return 1;
}

static int treeGridDisabled(void* user, int row)
{
	tree_grid_node* n = treeGridAt(&((tree_grid*)user)->model, row);
	return !n || n->disabled;
}

static int treeGridState(void* user, int row)
{
	tree_grid_node* n = treeGridAt(&((tree_grid*)user)->model, row);
	return n && n->first >= 0 ? n->expanded : -1;
}

static int treeGridSelectRow(tree_grid* g, int row, int col)
{
	if (xuiTableViewGetSelectionMode(g->view) == XUI_TABLE_VIEW_SELECTION_ROW)
		return xuiTableViewSetSelectedRow(g->view, row);
	if (row >= 0 && xuiTableViewGetColumnWidth(g->view, col) <= 0) col = g->column;
	return xuiTableViewSetSelectedCell(g->view, row, row < 0 ? -1 : col);
}

/* A branch occupies a contiguous range in preorder. Its children are all
 * hidden before expansion, so the unused end of visible can hold the suffix. */
static int treeGridProject(tree_grid* g, int id, int col, int parent)
{
	tree_grid_model* m = &g->model;
	int row = 0, end = m->rows, first = m->root;
	if (parent >= 0) {
		tree_grid_node* p = &m->nodes[parent];
		row = end = p->row + 1;
		first = p->expanded ? p->first : -1;
		if (!p->expanded)
			while (end < m->rows && m->nodes[m->visible[end]].depth > p->depth) ++end;
	}
	for (int j = row; j < end; ++j) m->nodes[m->visible[j]].row = -1;
	int tail = m->rows - end;
	if (tail && first >= 0) {
		memmove(m->visible + m->count - tail, m->visible + end, (size_t)tail * sizeof(int));
		end = m->count - tail;
	}
	for (int i = first; i >= 0; i = treeGridNext(m, i, parent, false)) {
		m->nodes[i].row = row;
		m->visible[row++] = i;
		if (row == m->count - tail) break;
	}
	if (tail && end != row) memmove(m->visible + row, m->visible + end, (size_t)tail * sizeof(int));
	m->rows = row + tail;
	for (; row < m->rows; ++row) m->nodes[m->visible[row]].row = row;
	int i = treeGridFind(m, id);
	while (i >= 0 && (m->nodes[i].row < 0 || m->nodes[i].disabled)) i = m->nodes[i].parent;
	int rc = xuiTableViewRefresh(g->view);
	if (rc == XUI_OK) rc = treeGridSelectRow(g, i < 0 ? -1 : m->nodes[i].row, col);
	return rc;
}

static int treeGridReproject(tree_grid* g, int parent)
{
	int col = -1;
	int id = xuiTreeGridGetSelected(g->widget, &col);
	return treeGridProject(g, id, col, parent);
}

static int treeGridOrder(tree_grid* g, tree_grid_model* m, int col, bool desc)
{
	const xui_table_view_column_t* c = col < 0 ? NULL : xuiTableViewGetColumn(g->view, col);
	return treeGridLink(m, col, c ? c->iType : 0, desc);
}

static int treeGridReplace(tree_grid* g, const xui_tree_grid_node_t* nodes, int count)
{
	float height = 0;
	xuiTableViewGetDefaultMetrics(g->view, NULL, &height, NULL);
	if ((double)count * height > XUI_LAYOUT_UNBOUNDED) return XUI_ERROR_LIMIT_EXCEEDED;
	tree_grid_model next;
	int rc = treeGridBuild(&next, g->model.columns, nodes, count);
	if (rc == XUI_OK && g->sort >= 0) rc = treeGridOrder(g, &next, g->sort, g->descending);
	if (rc == XUI_OK) {
		int col = -1;
		int id = xuiTreeGridGetSelected(g->widget, &col);
		tree_grid_model old = g->model;
		g->model = next;
		rc = treeGridProject(g, id, col, -1);
		if (rc == XUI_OK) {
			treeGridFree(&old);
			return XUI_OK;
		}
		g->model = old;
		if (treeGridData(g->widget) == g) (void)treeGridProject(g, id, col, -1);
	}
	treeGridFree(&next);
	return rc;
}

XUI_API int xuiTreeGridSetNodes(xui_widget w, const xui_tree_grid_node_t* nodes, int count)
{
	tree_grid* g = treeGridData(w);
	int rc = treeGridEnter(g);
	if (rc != XUI_OK) return rc;
	return treeGridLeave(g, treeGridReplace(g, nodes, count));
}

/* Convenience changes use the same validated snapshot as bulk imports. */
static int treeGridSplice(tree_grid* g, const xui_tree_grid_node_t* add, int remove)
{
	tree_grid_model* m = &g->model;
	if (add && m->count == INT_MAX) return XUI_ERROR_LIMIT_EXCEEDED;
	size_t capacity = (size_t)m->count + (add != NULL);
	if (capacity > SIZE_MAX / sizeof(xui_tree_grid_node_t)) return XUI_ERROR_LIMIT_EXCEEDED;
	xui_tree_grid_node_t* records = xrtCalloc(capacity, sizeof(*records));
	if (!records) return XUI_ERROR_OUT_OF_MEMORY;
	if (remove >= 0) {
		/* Mark in preorder, then emit in insertion order even after sorting. */
		for (int i = remove; i >= 0; i = treeGridNext(m, i, remove, true)) records[i].iId = -1;
	}
	int count = 0;
	for (int i = 0; i < m->count; ++i) {
		if (records[i].iId < 0) continue;
		tree_grid_node* n = &m->nodes[i];
		records[count++] = (xui_tree_grid_node_t){
			n->id, n->parent < 0 ? -1 : m->nodes[n->parent].id,
			(const char* const*)n->cells, m->columns, n->expanded, n->disabled, n->readOnly};
	}
	if (add) records[count++] = *add;
	int rc = treeGridReplace(g, records, count);
	xrtFree(records);
	return rc;
}

XUI_API int xuiTreeGridAddNode(xui_widget w, const xui_tree_grid_node_t* node)
{
	if (!node) return XUI_ERROR_INVALID_ARGUMENT;
	tree_grid* g = treeGridData(w);
	int rc = treeGridEnter(g);
	if (rc != XUI_OK) return rc;
	return treeGridLeave(g, treeGridSplice(g, node, -1));
}

XUI_API int xuiTreeGridRemoveNode(xui_widget w, int id)
{
	tree_grid* g = treeGridData(w);
	int rc = treeGridEnter(g);
	if (rc != XUI_OK) return rc;
	int index = treeGridFind(&g->model, id);
	return treeGridLeave(g, index < 0 ? XUI_ERROR_NOT_FOUND : treeGridSplice(g, NULL, index));
}

XUI_API int xuiTreeGridGetNodeCount(xui_widget w)
{
	tree_grid* g = treeGridData(w);
	return g ? g->model.count : 0;
}

XUI_API int xuiTreeGridGetNodeState(xui_widget w, int id, xui_tree_node_state_t* state)
{
	tree_grid* g = treeGridData(w);
	if (!g || !state) return XUI_ERROR_INVALID_ARGUMENT;
	int i = treeGridFind(&g->model, id);
	if (i < 0) return XUI_ERROR_NOT_FOUND;
	tree_grid_node* n = &g->model.nodes[i];
	*state = (xui_tree_node_state_t){.iId = id, .iParent = n->parent < 0 ? -1 : g->model.nodes[n->parent].id,
		.iDepth = n->depth, .bExpanded = n->expanded && n->first >= 0,
		.bEnabled = !n->disabled, .bHasChildren = n->first >= 0};
	return XUI_OK;
}

XUI_API int xuiTreeGridGetVisibleCount(xui_widget w)
{
	tree_grid* g = treeGridData(w);
	return g ? g->model.rows : 0;
}

XUI_API int xuiTreeGridGetVisibleNode(xui_widget w, int row)
{
	tree_grid* g = treeGridData(w);
	tree_grid_node* n = g ? treeGridAt(&g->model, row) : NULL;
	return n ? n->id : -1;
}

XUI_API int xuiTreeGridGetVisibleIndex(xui_widget w, int id)
{
	tree_grid* g = treeGridData(w);
	int i = g ? treeGridFind(&g->model, id) : -1;
	return i < 0 ? -1 : g->model.nodes[i].row;
}

XUI_API int xuiTreeGridGetSelected(xui_widget w, int* column)
{
	tree_grid* g = treeGridData(w);
	int row = -1;
	if (column) *column = -1;
	if (!g || xuiTableViewGetSelectedCell(g->view, &row, column) != XUI_OK) return -1;
	return xuiTreeGridGetVisibleNode(w, row);
}

XUI_API const char* xuiTreeGridGetCellText(xui_widget w, int id, int col)
{
	tree_grid* g = treeGridData(w);
	int i = g ? treeGridFind(&g->model, id) : -1;
	if (i < 0 || col < 0 || col >= g->model.columns) return NULL;
	return treeGridText(&g->model.nodes[i], col);
}

XUI_API int xuiTreeGridSetExpanded(xui_widget w, int id, int expanded)
{
	tree_grid* g = treeGridData(w);
	int rc = treeGridEnter(g);
	if (rc != XUI_OK) return rc;
	int i = treeGridFind(&g->model, id);
	if (i < 0) rc = XUI_ERROR_NOT_FOUND;
	else {
		tree_grid_node* n = &g->model.nodes[i];
		if (n->first >= 0 && n->expanded != !!expanded) {
			n->expanded = expanded != 0;
			if (n->row >= 0) rc = treeGridReproject(g, i);
		}
	}
	return treeGridLeave(g, rc);
}

XUI_API int xuiTreeGridSetAllExpanded(xui_widget w, int expanded)
{
	tree_grid* g = treeGridData(w);
	int rc = treeGridEnter(g);
	if (rc != XUI_OK) return rc;
	bool changed = false;
	for (int i = 0; i < g->model.count; ++i) {
		tree_grid_node* n = g->model.nodes + i;
		if (n->first < 0 || n->expanded == !!expanded) continue;
		n->expanded = expanded != 0;
		changed = true;
	}
	return treeGridLeave(g, changed ? treeGridReproject(g, -1) : XUI_OK);
}

static int treeGridReveal(tree_grid* g, int id, int col, bool select)
{
	if (id == -1 && select) return treeGridSelectRow(g, -1, -1);
	int i = treeGridFind(&g->model, id);
	if (i < 0) return XUI_ERROR_NOT_FOUND;
	if (col == -1) col = g->column;
	if (col < 0 || col >= g->model.columns || xuiTableViewGetColumnWidth(g->view, col) <= 0)
		return XUI_ERROR_INVALID_ARGUMENT;
	tree_grid_node* n = &g->model.nodes[i];
	if (select && n->disabled) return XUI_ERROR_INVALID_STATE;
	if (n->row < 0) {
		int p = n->parent;
		while (g->model.nodes[p].row < 0) {
			g->model.nodes[p].expanded = true;
			p = g->model.nodes[p].parent;
		}
		g->model.nodes[p].expanded = true;
		int rc = treeGridReproject(g, p);
		if (rc != XUI_OK) return rc;
	}
	int rc = select ? treeGridSelectRow(g, n->row, col) : XUI_OK;
	return rc == XUI_OK ? xuiTableViewEnsureCellVisible(g->view, n->row, col) : rc;
}

XUI_API int xuiTreeGridEnsureVisible(xui_widget w, int id)
{
	tree_grid* g = treeGridData(w);
	int rc = treeGridEnter(g);
	if (rc != XUI_OK) return rc;
	return treeGridLeave(g, treeGridReveal(g, id, g->column, false));
}

XUI_API int xuiTreeGridSetSelected(xui_widget w, int id, int col)
{
	tree_grid* g = treeGridData(w);
	int rc = treeGridEnter(g);
	if (rc != XUI_OK) return rc;
	return treeGridLeave(g, treeGridReveal(g, id, col, true));
}

static int treeGridSort(tree_grid* g, int col, bool desc)
{
	if (col < -1 || col >= g->model.columns) return XUI_ERROR_INVALID_ARGUMENT;
	if (col < 0) desc = false;
	int rc = treeGridOrder(g, &g->model, col, desc);
	if (rc == XUI_OK) {
		g->sort = col;
		g->descending = desc;
		rc = treeGridReproject(g, -1);
	}
	if (rc == XUI_OK) rc = xuiInternalTableViewSetSortIndicator(g->view, col, desc);
	return rc;
}

XUI_API int xuiTreeGridSetSort(xui_widget w, int col, int descending)
{
	tree_grid* g = treeGridData(w);
	int rc = treeGridEnter(g);
	if (rc != XUI_OK) return rc;
	return treeGridLeave(g, treeGridSort(g, col, descending != 0));
}

XUI_API int xuiTreeGridSetCellText(xui_widget w, int id, int col, const char* text)
{
	tree_grid* g = treeGridData(w);
	if (!g || col < 0 || col >= g->model.columns) return XUI_ERROR_INVALID_ARGUMENT;
	int i = treeGridFind(&g->model, id);
	if (i < 0) return XUI_ERROR_NOT_FOUND;
	int rc = treeGridEnter(g);
	if (rc != XUI_OK) return rc;
	tree_grid_node* n = &g->model.nodes[i];
	if (!text) text = "";
	if (strcmp(treeGridText(n, col), text)) {
		char* copy = xrtStrDup(text);
		if (!copy) return treeGridLeave(g, XUI_ERROR_OUT_OF_MEMORY);
		char* old = n->cells[col];
		n->cells[col] = copy;
		if (g->sort == col) rc = treeGridSort(g, col, g->descending);
		else if (n->row >= 0) rc = xuiInternalTableViewRefreshPresentation(g->view);
		if (rc == XUI_OK) xrtFree(old);
		else {
			n->cells[col] = old;
			xrtFree(copy);
		}
	}
	return treeGridLeave(g, rc);
}

XUI_API int xuiTreeGridSetIndent(xui_widget w, float indent)
{
	tree_grid* g = treeGridData(w);
	if (!g || !isfinite(indent) || indent <= 0 || indent > XUI_LAYOUT_UNBOUNDED) return XUI_ERROR_INVALID_ARGUMENT;
	g->indent = indent;
	return xuiInternalTableViewRefreshPresentation(g->view);
}

static xui_rect_t treeGridGlyph(tree_grid* g, tree_grid_node* n, xui_rect_t cell)
{
	float size = fminf(14, fminf(cell.fH - 2, cell.fW - 8));
	if (size < 8) return (xui_rect_t){0};
	/* Cap indentation before a deep branch consumes its disclosure target
	 * and the last two characters of its label. Hit testing uses this too. */
	float limit = fmaxf(6, cell.fW - size - 5 - 32 - 6);
	float offset = fminf(limit, 6 + n->depth * g->indent);
	return xuiInternalSnapRect((xui_rect_t){cell.fX + offset, cell.fY + (cell.fH - size) * .5f, size, size});
}

static int treeGridDraw(void* user, int row, xui_draw_context draw, xui_rect_t cell,
	uint32_t color, xui_rect_t* text)
{
	tree_grid* g = user;
	tree_grid_node* n = treeGridAt(&g->model, row);
	if (!n) return XUI_OK;
	xui_rect_t glyph = treeGridGlyph(g, n, cell);
	if (!glyph.fW) {
		text->fW = fmaxf(0, cell.fW - 16);
		return XUI_OK;
	}
	text->fX = glyph.fX + glyph.fW + 5;
	text->fW = fmaxf(0, cell.fX + cell.fW - text->fX - 6);
	return n->first < 0 ? XUI_OK : xuiInternalDrawDisclosureChevron(draw, glyph, n->expanded, color);
}

static xui_rect_t treeGridViewOrigin(tree_grid* g)
{
	xui_rect_t base = xuiWidgetGetWorldRect(g->widget);
	xui_rect_t view = xuiWidgetGetWorldRect(g->view);
	view.fX -= base.fX;
	view.fY -= base.fY;
	return view;
}

XUI_API int xuiTreeGridGetCellRect(xui_widget w, int id, int col, xui_rect_t* rect)
{
	tree_grid* g = treeGridData(w);
	if (!g || !rect || col < 0 || col >= g->model.columns) return XUI_ERROR_INVALID_ARGUMENT;
	*rect = (xui_rect_t){0};
	int row = xuiTreeGridGetVisibleIndex(w, id);
	if (row < 0) return XUI_ERROR_NOT_FOUND;
	int rc = xuiTableViewGetCellRect(g->view, row, col, rect);
	if (rc == XUI_OK) {
		xui_rect_t origin = treeGridViewOrigin(g);
		rect->fX += origin.fX;
		rect->fY += origin.fY;
	}
	return rc;
}

XUI_API int xuiTreeGridHitTest(xui_widget w, float x, float y, int* id, int* column, int* expander)
{
	tree_grid* g = treeGridData(w);
	if (id) *id = -1;
	if (column) *column = -1;
	if (expander) *expander = 0;
	if (!g || !isfinite(x) || !isfinite(y)) return XUI_ERROR_INVALID_ARGUMENT;
	xui_rect_t origin = treeGridViewOrigin(g);
	int row, col;
	int rc = xuiTableViewGetItemAt(g->view, x - origin.fX, y - origin.fY, &row, &col);
	if (rc != XUI_OK || row < 0) return rc;
	tree_grid_node* n = treeGridAt(&g->model, row);
	if (!n) return XUI_OK;
	if (id) *id = n->id;
	if (column) *column = col;
	if (expander && col == g->column && n->first >= 0) {
		xui_rect_t cell;
		rc = xuiTableViewGetCellRect(g->view, row, col, &cell);
		if (rc == XUI_OK) {
			xui_rect_t glyph = treeGridGlyph(g, n, cell);
			float local = x - origin.fX;
			*expander = glyph.fW > 0 && local >= glyph.fX - 3 && local < glyph.fX + glyph.fW + 3;
		}
	}
	return rc;
}

static void treeGridOnSelect(xui_widget view, int row, int col, int mode, void* user)
{
	(void)view; (void)mode;
	tree_grid* g = user;
	tree_grid_node* n = treeGridAt(&g->model, row);
	if (!g->busy && n) treeGridNotify(g, XUI_TREE_GRID_EVENT_SELECT, n->id, col, 0);
}

static void treeGridOnSort(xui_widget view, int col, int descending, void* user)
{
	tree_grid* g = user;
	if (xuiTreeGridSetSort(g->widget, col, descending) != XUI_OK) {
		(void)xuiInternalTableViewSetSortIndicator(view, g->sort, g->descending);
		return;
	}
	treeGridNotify(g, XUI_TREE_GRID_EVENT_SORT, -1, col, descending);
}

static int treeGridExpand(void* user, int row, int expanded)
{
	tree_grid* g = user;
	tree_grid_node* n = treeGridAt(&g->model, row);
	if (!n || n->first < 0) return XUI_ERROR_UNSUPPORTED;
	if (n->disabled) return XUI_ERROR_INVALID_STATE;
	if (n->expanded == !!expanded) return XUI_OK;
	int id = n->id;
	int rc = xuiTreeGridSetExpanded(g->widget, id, expanded);
	if (rc == XUI_OK) treeGridNotify(g, XUI_TREE_GRID_EVENT_EXPAND, id, g->column, expanded);
	return rc;
}

static int treeGridKey(tree_grid* g, const xui_event_t* e)
{
	if (e->pTarget != g->view || e->iModifiers || treeGridEditing(g)) return XUI_OK;
	int row = -1, col = -1;
	xuiTableViewGetSelectedCell(g->view, &row, &col);
	if (col >= 0 && col != g->column) return XUI_OK;
	tree_grid_node* n = treeGridAt(&g->model, row);
	if (!n || n->disabled) return XUI_OK;
	int next = -1;
	switch (e->iKey) {
	case XUI_KEY_F2:
		if (!g->editor || col >= 0) return XUI_OK;
		if (!(e->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT))
			(void)xuiTreeGridBeginEdit(g->widget, n->id, g->column);
		break;
	case XUI_KEY_LEFT:
		if (n->first >= 0 && n->expanded) (void)treeGridExpand(g, row, 0);
		else {
			next = n->parent;
			while (next >= 0 && g->model.nodes[next].disabled) next = g->model.nodes[next].parent;
			if (next < 0) return XUI_OK;
		}
		break;
	case XUI_KEY_RIGHT:
		if (n->first < 0) return XUI_OK;
		if (!n->expanded) (void)treeGridExpand(g, row, 1);
		else {
			next = n->first;
			while (next >= 0 && g->model.nodes[next].disabled) next = g->model.nodes[next].next;
		}
		break;
	case XUI_KEY_ENTER:
	case XUI_KEY_SPACE:
		if (e->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) return XUI_EVENT_DISPATCH_STOP;
		if (n->first >= 0) (void)treeGridExpand(g, row, !n->expanded);
		else if (g->editor && !n->readOnly) (void)xuiTreeGridBeginEdit(g->widget, n->id, g->column);
		else treeGridNotify(g, XUI_TREE_GRID_EVENT_ACTIVATE, n->id, g->column, 0);
		break;
	default:
		return XUI_OK;
	}
	if (next >= 0) {
		int id = g->model.nodes[next].id;
		if (xuiTreeGridSetSelected(g->widget, id, g->column) == XUI_OK)
			treeGridNotify(g, XUI_TREE_GRID_EVENT_SELECT, id, col, 0);
	}
	return XUI_EVENT_DISPATCH_STOP;
}

/* XUI sends key events to the focused part. Preserve TableGrid's editor
 * route and TableView navigation for every key the outline does not use. */
static int treeGridTableKey(xui_widget view, const xui_event_t* e, void* user)
{
	tree_grid* g = user;
	if (e && e->iPhase == XUI_EVENT_PHASE_TARGET && !g->busy &&
		xuiWidgetGetEffectiveEnabled(view) && xuiWidgetGetEffectiveVisible(view)) {
		int rc = treeGridKey(g, e);
		if (rc != XUI_OK) return rc;
	}
	return g->tableKey ? g->tableKey(view, e, g->keyUser) : XUI_OK;
}

static int treeGridEvent(xui_widget w, const xui_event_t* e, void* user)
{
	(void)user;
	tree_grid* g = treeGridData(w);
	if (!g || !e || e->iPhase != XUI_EVENT_PHASE_CAPTURE || g->busy ||
		!xuiWidgetGetEffectiveEnabled(w) || !xuiWidgetGetEffectiveVisible(w)) return XUI_OK;
	if (e->iButton != XUI_POINTER_BUTTON_LEFT) return XUI_OK;
	/* Never reinterpret a pointer event inside an active editor as a row hit. */
	xui_widget target = e->pTarget;
	while (target && target != g->view && target != w) target = xuiWidgetGetParent(target);
	if (target != g->view) return XUI_OK;
	xui_rect_t base = xuiWidgetGetWorldRect(w);
	int id, col, glyph;
	if (xuiTreeGridHitTest(w, e->fX - base.fX, e->fY - base.fY, &id, &col, &glyph) != XUI_OK ||
		id < 0 || col != g->column) return XUI_OK;
	bool twice = e->iType == XUI_EVENT_POINTER_DOUBLE_CLICK;
	if (!glyph && !twice) return XUI_OK;
	if (glyph && twice) return XUI_EVENT_DISPATCH_STOP;
	if (treeGridEditing(g) && !xuiTreeGridEndEdit(w, 1)) return XUI_EVENT_DISPATCH_STOP;
	if (treeGridData(w) != g) return XUI_EVENT_DISPATCH_STOP;
	int row = xuiTreeGridGetVisibleIndex(w, id);
	int state = treeGridState(g, row);
	if (treeGridDisabled(g, row)) return XUI_EVENT_DISPATCH_STOP;
	if (state < 0 && g->editor) return XUI_OK;
	if (xuiSetFocusWidget(w->pContext, g->view) != XUI_OK || treeGridData(w) != g ||
		xuiTreeGridGetVisibleNode(w, row) != id) return XUI_EVENT_DISPATCH_STOP;
	if (state >= 0) (void)treeGridExpand(g, row, !state);
	else treeGridNotify(g, XUI_TREE_GRID_EVENT_ACTIVATE, id, col, 0);
	return XUI_EVENT_DISPATCH_STOP;
}

XUI_API int xuiTreeGridSetOnEventOwned(xui_widget w, xui_tree_grid_event_proc event, void* user,
	const xui_callback_owner_t* owner)
{
	tree_grid* g = treeGridData(w);
	if (!g) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t update = {0};
	int rc = xuiInternalCallbackUpdateBegin(w, &g->event, event != NULL, user, owner, &update);
	if (rc != XUI_OK) return rc;
	g->event = event;
	g->user = user;
	xuiInternalCallbackUpdatePublish(&update);
	return xuiInternalCallbackUpdateEnd(&update, XUI_OK);
}

XUI_API int xuiTreeGridSetOnEvent(xui_widget w, xui_tree_grid_event_proc event, void* user)
{
	return xuiTreeGridSetOnEventOwned(w, event, user, NULL);
}

#if XUI_ENABLE_TABLE_GRID
/* Reserve storage before TableGrid accepts the edit. Never let an editor
 * write back through a visible row that has been reassigned to another ID. */
static int treeGridValidate(xui_widget editor, int row, int col, const char* text, int type, void* user)
{
	(void)editor; (void)type;
	tree_grid* g = user;
	tree_grid_node* n = treeGridAt(&g->model, row);
	if (!n || n->disabled || n->readOnly || col < 0 || col >= g->model.columns) return 0;
	xrtFree(g->pending);
	g->pending = xrtStrDup(text);
	return g->pending != NULL;
}

static void treeGridCommit(xui_widget editor, int row, int col, const char* text, int type, void* user)
{
	(void)editor; (void)text; (void)type;
	tree_grid* g = user;
	tree_grid_node* n = treeGridAt(&g->model, row);
	if (!n || !g->pending || col < 0 || col >= g->model.columns) return;
	xrtFree(n->cells[col]);
	n->cells[col] = g->pending;
	g->pending = NULL;
	if (col == g->sort) g->resort = true;
	treeGridNotify(g, XUI_TREE_GRID_EVENT_EDIT, n->id, col, 0);
}

static int treeGridUpdate(xui_widget w, float delta, void* user)
{
	(void)delta; (void)user;
	tree_grid* g = treeGridData(w);
	if (!g || !g->resort || treeGridEditing(g)) return XUI_OK;
	int rc = xuiTreeGridSetSort(w, g->sort, g->descending);
	if (rc == XUI_OK) g->resort = false;
	return rc;
}
#endif

XUI_API int xuiTreeGridBeginEdit(xui_widget w, int id, int col)
{
#if XUI_ENABLE_TABLE_GRID
	tree_grid* g = treeGridData(w);
	if (!g || !g->editor || col < 0 || col >= g->model.columns || treeGridEnter(g) != XUI_OK) return 0;
	int i = treeGridFind(&g->model, id);
	int accepted = i >= 0 && !g->model.nodes[i].readOnly && !g->model.nodes[i].disabled &&
		treeGridReveal(g, id, col, false) == XUI_OK &&
		xuiTableGridBeginEdit(g->editor, g->model.nodes[i].row, col);
	return treeGridLeave(g, accepted);
#else
	(void)w; (void)id; (void)col;
	return 0;
#endif
}

XUI_API int xuiTreeGridEndEdit(xui_widget w, int commit)
{
#if XUI_ENABLE_TABLE_GRID
	tree_grid* g = treeGridData(w);
	return g && g->editor && xuiTableGridEndEdit(g->editor, commit);
#else
	(void)w; (void)commit;
	return 0;
#endif
}

static int treeGridColumns(tree_grid* g, const xui_table_view_column_t* columns, int count, int tree)
{
	if (!columns || count <= 0 || count > XUI_TABLE_VIEW_COLUMN_CAPACITY || tree < 0 || tree >= count ||
		columns[tree].iType != XUI_TABLE_CELL_TYPE_TEXT ||
		(columns[tree].bVisibleSet && !columns[tree].bVisible)) return XUI_ERROR_INVALID_ARGUMENT;
	if (g->model.count && count != g->model.columns) return XUI_ERROR_INVALID_STATE;
	int rc = xuiTableViewSetColumnsCopy(g->view, columns, count);
	if (rc != XUI_OK) return rc;
	g->column = tree;
	g->model.columns = count;
	xui_table_view_outline_t outline = {.column = tree, .user = g, .disabled = treeGridDisabled,
		.draw = treeGridDraw, .state = treeGridState, .expand = treeGridExpand};
	rc = xuiInternalTableViewSetOutline(g->view, &outline);
	if (rc == XUI_OK && g->sort >= 0)
		rc = treeGridSort(g, g->sort < count ? g->sort : -1, g->descending);
	return rc;
}

XUI_API int xuiTreeGridSetColumns(xui_widget w, const xui_table_view_column_t* columns, int count, int tree)
{
	tree_grid* g = treeGridData(w);
	int rc = treeGridEnter(g);
	if (rc != XUI_OK) return rc;
	return treeGridLeave(g, treeGridColumns(g, columns, count, tree));
}

XUI_API xui_widget xuiTreeGridGetTableView(xui_widget w)
{
	tree_grid* g = treeGridData(w);
	return g ? g->view : NULL;
}

XUI_API xui_widget xuiTreeGridGetTableGrid(xui_widget w)
{
	tree_grid* g = treeGridData(w);
	return g ? g->editor : NULL;
}

static int treeGridCreateView(tree_grid* g, const xui_tree_grid_desc_t* d)
{
	float row = d->fRowHeight ? d->fRowHeight : 26;
	float header = d->fHeaderHeight ? d->fHeaderHeight : 30;
	int mode = d->bCellSelection ? XUI_TABLE_VIEW_SELECTION_CELL : XUI_TABLE_VIEW_SELECTION_ROW;
	if (d->bEditable) {
#if XUI_ENABLE_TABLE_GRID
		xui_table_grid_desc_t grid = {.iSize = sizeof(grid), .pFont = d->pFont,
			.iSelectionMode = mode, .iEditMode = d->iEditMode, .iScrollbarMode = d->iScrollbarMode,
			.fDefaultRowHeight = row, .fHeaderHeight = header, .tColors = d->tColors,
			.onCount = treeGridCount, .onCell = treeGridCell, .pAdapterUser = g,
			.onValidate = treeGridValidate, .pValidateUser = g, .onSet = treeGridCommit};
		int rc = xuiInternalTableGridCreatePart(g->widget, &g->editor, &grid);
		if (rc == XUI_OK) g->view = xuiTableGridGetTableView(g->editor);
		return rc;
#else
		return XUI_ERROR_UNSUPPORTED;
#endif
	}
	xui_table_view_desc_t view = {.iSize = sizeof(view), .pFont = d->pFont,
		.iSelectionMode = mode, .iSelectedRow = -1, .iSelectedColumn = -1, .iScrollbarMode = d->iScrollbarMode,
		.fDefaultRowHeight = row, .fHeaderHeight = header, .tColors = d->tColors,
		.onCount = treeGridCount, .onCell = treeGridCell, .pAdapterUser = g};
	return xuiInternalTableViewCreatePart(g->widget, &g->view, &view);
}

static void treeGridDestroy(xui_widget w, void* data, void* user)
{
	(void)w; (void)user;
	tree_grid* g = data;
	treeGridFree(&g->model);
#if XUI_ENABLE_TABLE_GRID
	xrtFree(g->pending);
	g->pending = NULL;
#endif
}

static int treeGridInit(xui_widget w, void* data, const void* desc, void* user)
{
	(void)user;
	const xui_tree_grid_desc_t empty = {0};
	const xui_tree_grid_desc_t* d = desc ? desc : &empty;
	if ((d->iSize && d->iSize < sizeof(*d)) || !isfinite(d->fIndent) || d->fIndent < 0 ||
		d->fIndent > XUI_LAYOUT_UNBOUNDED || !isfinite(d->fRowHeight) || d->fRowHeight < 0 ||
		!isfinite(d->fHeaderHeight) || d->fHeaderHeight < 0 || d->iColumnCount < 0 ||
		(!d->iColumnCount && (d->iTreeColumn || d->iNodeCount))) return XUI_ERROR_INVALID_ARGUMENT;
	tree_grid* g = data;
	*g = (tree_grid){.widget = w, .indent = d->fIndent ? d->fIndent : 18, .sort = -1,
		.model = {.root = -1}};
	int rc = treeGridCreateView(g, d);
	if (rc != XUI_OK) return rc;
	xui_widget part = g->editor ? g->editor : g->view;
	rc = xuiWidgetSetLayoutType(w, XUI_LAYOUT_OVERLAY);
	if (rc == XUI_OK) rc = xuiWidgetSetFocusable(w, 0);
	if (rc == XUI_OK) rc = xuiWidgetSetTabStop(w, 0);
	if (rc == XUI_OK) rc = xuiWidgetSetFlowMode(part, XUI_FLOW_BLOCK);
	if (rc == XUI_OK) rc = xuiWidgetSetSizeMode(part, XUI_SIZE_FILL, XUI_SIZE_FILL);
	if (rc == XUI_OK) rc = xuiWidgetSetAlign(part, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	if (rc == XUI_OK) rc = xuiInternalWidgetInsertPart(w, w, part, NULL);
	/* Explicitly empty spans prevent a virtual table from scanning all preceding
	 * cells when scrolling to the end of a large tree. */
	if (rc == XUI_OK) rc = xuiTableViewSetMergeSpans(g->view, NULL, 0);
	if (rc == XUI_OK && d->iColumnCount) rc = treeGridColumns(g, d->arrColumns, d->iColumnCount, d->iTreeColumn);
	if (rc == XUI_OK && d->iNodeCount) rc = treeGridReplace(g, d->arrNodes, d->iNodeCount);
	if (rc == XUI_OK) rc = xuiTableViewSetSort(g->view, treeGridOnSort, g);
	if (rc == XUI_OK) rc = xuiTableViewSetSelect(g->view, treeGridOnSelect, g);
	if (rc == XUI_OK) rc = xuiWidgetGetEventHandler(g->view, XUI_EVENT_KEY_DOWN, &g->tableKey, &g->keyUser);
	if (rc == XUI_OK) rc = xuiWidgetSetEventHandler(g->view, XUI_EVENT_KEY_DOWN, treeGridTableKey, g);
	if (rc == XUI_OK) rc = xuiWidgetSetEventHandler(w, XUI_EVENT_POINTER_DOWN, treeGridEvent, NULL);
	if (rc == XUI_OK) rc = xuiWidgetSetEventHandler(w, XUI_EVENT_POINTER_DOUBLE_CLICK, treeGridEvent, NULL);
	if (rc != XUI_OK) {
		if (xuiWidgetGetParent(part)) (void)xuiInternalWidgetDetachPart(w, part);
		(void)xuiInternalWidgetDestroyPart(w, part);
		treeGridDestroy(w, g, NULL);
	}
	return rc;
}

static int treeGridMeasure(xui_widget w, xui_vec2_t limit, xui_vec2_t* size, void* user)
{
	(void)w; (void)limit; (void)user;
	*size = (xui_vec2_t){420, 260};
	return XUI_OK;
}

static int treeGridAccessible(xui_widget w, xui_accessible_node_t* node)
{
	node->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
	if (!xuiWidgetGetAccessibleName(w)) node->sName = "Tree grid";
	return XUI_OK;
}

XUI_API xui_widget_type xuiTreeGridGetType(xui_context ctx)
{
	if (!xuiInternalContextIsValid(ctx)) return NULL;
	xui_widget_type type = xuiWidgetFindType(ctx, "treegrid");
	if (type) return type->onInit == treeGridInit ? type : NULL;
	xui_widget_type_desc_t d = {.iSize = sizeof(d), .sName = "treegrid", .pParent = xuiWidgetGetBaseType(),
		.iTypeDataSize = sizeof(tree_grid), .onInit = treeGridInit, .onDestroy = treeGridDestroy,
		.onContentMeasure = treeGridMeasure};
#if XUI_ENABLE_TABLE_GRID
	d.onUpdate = treeGridUpdate;
#endif
	if (xuiWidgetRegisterType(ctx, &type, &d) != XUI_OK) return NULL;
	static const xui_internal_accessibility_adapter_t adapter = {.getNode = treeGridAccessible};
	type->pAccessibleAdapter = &adapter;
	return type;
}

XUI_API int xuiTreeGridCreate(xui_context ctx, xui_widget* out, const xui_tree_grid_desc_t* desc)
{
	if (!out) return XUI_ERROR_INVALID_ARGUMENT;
	*out = NULL;
	if (!xuiInternalContextIsValid(ctx)) return XUI_ERROR_INVALID_ARGUMENT;
	xui_widget_type type = xuiTreeGridGetType(ctx);
	return type ? xuiWidgetCreateTyped(ctx, type, out, desc) : XUI_ERROR_NOT_INITIALIZED;
}

#endif
