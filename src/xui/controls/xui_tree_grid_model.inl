/* Storage order is insertion order. ID lookup, sibling order and visible row
 * order are independent. Even a degenerate chain needs no recursive calls. */
static void treeGridFree(tree_grid_model* m)
{
	for (size_t i = 0; i < (size_t)m->count * m->columns; ++i)
		if (m->cells[i]) xrtFree(m->cells[i]);
	xrtFree(m->cells);
	xrtFree(m->nodes);
	xrtFree(m->ids);
	xrtFree(m->visible);
	*m = (tree_grid_model){.root = -1};
}

static int treeGridCompareIds(const void* a, const void* b)
{
	int x = ((const tree_grid_index*)a)->id, y = ((const tree_grid_index*)b)->id;
	return (x > y) - (x < y);
}

static int treeGridFind(const tree_grid_model* m, int id)
{
	int lo = 0, hi = m->count;
	while (lo < hi) {
		int mid = lo + (hi - lo) / 2;
		if (m->ids[mid].id < id) lo = mid + 1;
		else hi = mid;
	}
	return lo < m->count && m->ids[lo].id == id ? m->ids[lo].index : -1;
}

static tree_grid_node* treeGridAt(tree_grid_model* m, int row)
{
	return row >= 0 && row < m->rows ? &m->nodes[m->visible[row]] : NULL;
}

static const char* treeGridText(const tree_grid_node* n, int col)
{
	return n->cells[col] ? n->cells[col] : "";
}

static int treeGridNext(const tree_grid_model* m, int i, int stop, bool all)
{
	const tree_grid_node* n = &m->nodes[i];
	if (n->first >= 0 && (all || n->expanded)) return n->first;
	while (i != stop && m->nodes[i].next < 0) i = m->nodes[i].parent;
	return i == stop ? -1 : m->nodes[i].next;
}

typedef struct tree_grid_key {
	int parent, index;
	bool descending, numeric;
	double number;
	const char* text;
} tree_grid_key;

static int treeGridCompareKeys(const void* a, const void* b)
{
	const tree_grid_key* x = a;
	const tree_grid_key* y = b;
	if (x->parent != y->parent) return x->parent < y->parent ? -1 : 1;
	int cmp;
	if (x->numeric != y->numeric) cmp = x->numeric ? -1 : 1;
	else if (x->numeric) cmp = (x->number > y->number) - (x->number < y->number);
	else cmp = strcmp(x->text, y->text);
	if (!cmp) return x->index - y->index;
	return (cmp < 0) != x->descending ? -1 : 1;
}

/* Sort all sibling lists in a single pass and link in reverse. No comparison
 * consults widget state or invokes an application callback. */
static int treeGridLink(tree_grid_model* m, int col, int type, bool descending)
{
	tree_grid_key* keys = NULL;
	if (col >= 0 && m->count > 0) {
		keys = xrtCalloc((size_t)m->count, sizeof(*keys));
		if (!keys) return XUI_ERROR_OUT_OF_MEMORY;
		for (int i = 0; i < m->count; ++i) {
			tree_grid_key* k = keys + i;
			k->parent = m->nodes[i].parent;
			k->index = i;
			k->descending = descending;
			k->text = treeGridText(&m->nodes[i], col);
			if (type == XUI_TABLE_CELL_TYPE_INT || type == XUI_TABLE_CELL_TYPE_FLOAT) {
				char* end;
				k->number = strtod(k->text, &end);
				k->numeric = end != k->text && !*end && isfinite(k->number);
			}
		}
		qsort(keys, (size_t)m->count, sizeof(*keys), treeGridCompareKeys);
	}
	m->root = -1;
	for (int i = 0; i < m->count; ++i) m->nodes[i].first = -1;
	for (int k = m->count - 1; k >= 0; --k) {
		int i = keys ? keys[k].index : k;
		tree_grid_node* n = m->nodes + i;
		int* head = n->parent < 0 ? &m->root : &m->nodes[n->parent].first;
		n->next = *head;
		*head = i;
	}
	xrtFree(keys);
	return XUI_OK;
}

static int treeGridBuild(tree_grid_model* m, int columns, const xui_tree_grid_node_t* src, int count)
{
	*m = (tree_grid_model){.root = -1, .columns = columns};
	if (count < 0 || (count && (!src || columns <= 0))) return XUI_ERROR_INVALID_ARGUMENT;
	if (!count) return XUI_OK;
	if (count > (INT_MAX - 1) / columns || (size_t)count > SIZE_MAX / sizeof(tree_grid_node) ||
		(size_t)count > SIZE_MAX / sizeof(tree_grid_key) ||
		(size_t)count * columns > SIZE_MAX / sizeof(*m->cells)) return XUI_ERROR_LIMIT_EXCEEDED;
	m->nodes = xrtCalloc((size_t)count, sizeof(*m->nodes));
	m->ids = xrtMalloc((size_t)count * sizeof(*m->ids));
	m->visible = xrtMalloc((size_t)count * sizeof(*m->visible));
	m->cells = xrtCalloc((size_t)count * columns, sizeof(*m->cells));
	if (!m->nodes || !m->ids || !m->visible || !m->cells) return XUI_ERROR_OUT_OF_MEMORY;
	m->count = count;
	for (int i = 0; i < count; ++i) {
		const xui_tree_grid_node_t* s = src + i;
		if (s->iId < 0 || s->iParent < -1 || s->iCellCount < 0 || s->iCellCount > columns ||
			(s->iCellCount && !s->arrCells)) return XUI_ERROR_INVALID_ARGUMENT;
		m->ids[i] = (tree_grid_index){s->iId, i};
	}
	qsort(m->ids, (size_t)count, sizeof(*m->ids), treeGridCompareIds);
	for (int i = 0; i < count; ++i) {
		if (i && m->ids[i].id == m->ids[i - 1].id) return XUI_ERROR_INVALID_ARGUMENT;
		const xui_tree_grid_node_t* s = src + i;
		tree_grid_node* n = m->nodes + i;
		n->id = s->iId;
		n->parent = treeGridFind(m, s->iParent);
		if (s->iParent >= 0 && n->parent < 0) return XUI_ERROR_INVALID_ARGUMENT;
		n->expanded = s->bExpanded != 0;
		n->disabled = s->bDisabled != 0;
		n->readOnly = s->bReadOnly != 0;
		n->row = -1;
		n->cells = m->cells + (size_t)i * columns;
		for (int c = 0; c < s->iCellCount; ++c) {
			if (!s->arrCells[c] || !s->arrCells[c][0]) continue;
			n->cells[c] = xrtStrDup(s->arrCells[c]);
			if (!n->cells[c]) return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	treeGridLink(m, -1, 0, false);
	/* With one parent per node a cycle is necessarily unreachable from a root. */
	int visited = 0;
	for (int i = m->root; i >= 0; i = treeGridNext(m, i, -1, true)) {
		tree_grid_node* n = m->nodes + i;
		n->depth = n->parent < 0 ? 0 : m->nodes[n->parent].depth + 1;
		++visited;
	}
	return visited == count ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}
