#include "xui_config.h"
#if XUI_ENABLE_DOCUMENT
#include "xui_document_internal.h"
#include <math.h>

typedef struct doc_grid_cell { uint64_t id; uint32_t row, column, rows, columns; } doc_grid_cell;
typedef struct doc_grid { doc_grid_cell* cells; uint64_t count; uint32_t rows, columns; } doc_grid;
static int doc_table_add_columns(const doc_state* state, const doc_sequence* cells, uint32_t* columns)
{
    for (; cells; cells = cells->right) {
        if (cells->left && !doc_table_add_columns(state, cells->left, columns)) return 0;
        doc_node* cell = doc_index_get(state->index, cells->id);
        if (!cell || cell->kind != XUI_DOC_CELL || cell->attrs->iColumnSpan > 1024 - *columns) return 0;
        *columns += cell->attrs->iColumnSpan;
    }
    return 1;
}
static uint32_t doc_table_row_width(const doc_state* state, const doc_node* row)
{
    uint32_t columns = 0;
    return row && row->kind == XUI_DOC_ROW && doc_table_add_columns(state, row->children, &columns)
        ? columns : 0;
}
uint32_t doc_table_column_count(const doc_state* state, const doc_node* table)
{
    if (!state || !table || table->kind != XUI_DOC_TABLE || !doc_seq_size(table->children)) return 0;
    return doc_table_row_width(state, doc_index_get(state->index, doc_seq_get_id(table->children, 0)));
}
/* In a rectangular table a row that starts all columns cannot be crossed by
 * a span from above. Such rows bound the work for a snapshot rectangle. */
static uint32_t doc_table_boundary(const doc_state* state, const doc_node* table,
    uint32_t row, uint32_t columns, int direction)
{
    uint32_t rows = (uint32_t)doc_seq_size(table->children);
    for (unsigned probes = 0; row && row < rows; probes++) {
        /* Staggered spans can leave no boundary. Avoid a second full scan. */
        if (probes == 16) return direction < 0 ? 0 : rows;
        doc_node* node = doc_index_get(state->index, doc_seq_get_id(table->children, row));
        if (!node || doc_seq_size(node->children) == columns ||
            doc_table_row_width(state, node) == columns) break;
        row += direction;
    }
    return row;
}
float doc_table_column_width(const doc_node* table, uint32_t column)
{
    float width = 0;
    if (table && table->column_widths &&
        column < table->column_widths->size / sizeof(width))
        memcpy(&width, table->column_widths->data + (size_t)column * sizeof(width), sizeof(width));
    return width;
}
typedef struct doc_table_cell_walk {
    uint32_t first_row; /* Earliest cell origin to report, including spans for merge checks. */
    uint32_t grid_columns; /* Reuse the width already checked by a merge query. */
    uint64_t end_row;
    doc_table_cell_visit_fn visit;
    void* user;
} doc_table_cell_walk;

static int doc_table_walk_cell(const doc_state* state, uint64_t table_id, uint64_t wanted_id,
    uint32_t wanted_row, uint32_t wanted_column, doc_table_cell_slot* out,
    const doc_table_cell_walk* walk)
{
    doc_node* table = doc_index_get(state->index, table_id);
    uint32_t occupied[1024] = {0}, rows, columns, r; /* Exclusive end row per column. */
    if (!table || table->kind != XUI_DOC_TABLE || (!out && !walk) ||
        doc_seq_size(table->children) > UINT32_MAX) return XUI_ERROR_INVALID_ARGUMENT;
    rows = (uint32_t)doc_seq_size(table->children);
    columns = walk && walk->grid_columns ? walk->grid_columns : doc_table_column_count(state, table);
    if (!columns || columns > 1024) return XUI_DOC_ERROR_SCHEMA;
    if (!walk && !wanted_id && (wanted_row >= rows || wanted_column >= columns))
        return XUI_ERROR_INVALID_ARGUMENT;
    r = doc_table_boundary(state, table, wanted_row, columns, -1);
    for (; r < rows && (walk ? r < walk->end_row : r <= wanted_row); r++) {
        doc_node* row = doc_index_get(state->index, doc_seq_get_id(table->children, r));
        uint32_t column = 0; uint64_t i = 0;
        if (!row || row->kind != XUI_DOC_ROW) return XUI_DOC_ERROR_SCHEMA;
        /* On a full row each cell occupies one column and no span enters
         * from above. Its sibling index is its grid column. */
        if (!walk && r == wanted_row && doc_seq_size(row->children) == columns) {
            i = wanted_id ? doc_child_index(row, wanted_id) : wanted_column;
            column = (uint32_t)i;
        }
        for (; i < doc_seq_size(row->children); i++) {
            doc_node* cell; uint32_t k, w, h;
            while (column < columns && occupied[column] > r) column++;
            /* Later cells cannot affect occupancy to the left of their origin. */
            if (column > wanted_column) break;
            cell = doc_index_get(state->index, doc_seq_get_id(row->children, i));
            if (!cell || cell->kind != XUI_DOC_CELL) return XUI_DOC_ERROR_SCHEMA;
            w = cell->attrs->iColumnSpan; h = cell->attrs->iRowSpan;
            if (!w || !h || column >= columns || w > columns - column || h > rows - r)
                return XUI_DOC_ERROR_SCHEMA;
            if (!walk && ((wanted_id && cell->id == wanted_id) ||
                (!wanted_id && wanted_row - r < h && wanted_column - column < w))) {
                *out = (doc_table_cell_slot){table_id, cell->id, r, column, h, w, rows, columns};
                return XUI_OK;
            }
            for (k = 0; k < w; k++) {
                if (occupied[column + k] > r) return XUI_DOC_ERROR_SCHEMA;
                occupied[column + k] = r + h;
            }
            if (walk && r >= walk->first_row && r + h > wanted_row) {
                doc_table_cell_slot slot = {table_id, cell->id, r, column, h, w, rows, columns};
                int status = walk->visit(&slot, walk->user);
                if (status != XUI_OK) return status;
            }
            column += w;
        }
    }
    return walk ? XUI_OK : XUI_ERROR_NOT_FOUND;
}
int doc_table_locate_cell(const doc_state* state, uint64_t cell_id, doc_table_cell_slot* out)
{
    doc_node *cell, *row, *table; uint64_t index;
    if (!state || !out) return XUI_ERROR_INVALID_ARGUMENT;
    cell = doc_index_get(state->index, cell_id);
    if (!cell || cell->kind != XUI_DOC_CELL) return XUI_ERROR_NOT_FOUND;
    row = doc_index_get(state->index, cell->parent);
    if (!row || row->kind != XUI_DOC_ROW) return XUI_DOC_ERROR_SCHEMA;
    table = doc_index_get(state->index, row->parent);
    if (!table || table->kind != XUI_DOC_TABLE) return XUI_ERROR_INVALID_ARGUMENT;
    index = doc_child_index(table, row->id);
    if (index > UINT32_MAX) return XUI_ERROR_NOT_FOUND;
    return doc_table_walk_cell(state, table->id, cell_id, (uint32_t)index, UINT32_MAX, out, NULL);
}
int doc_table_cell_at(const doc_state* state, uint64_t table, uint32_t row, uint32_t column,
    doc_table_cell_slot* out)
{
    if (!state || !out) return XUI_ERROR_INVALID_ARGUMENT;
    return doc_table_walk_cell(state, table, 0, row, column, out, NULL);
}
int doc_table_visit_cells(const doc_state* state, uint64_t table, uint32_t first_row, uint32_t row_count,
    doc_table_cell_visit_fn visit, void* user)
{
    if (!state || !visit) return XUI_ERROR_INVALID_ARGUMENT;
    if (!row_count) return XUI_OK;
    const doc_table_cell_walk walk = {first_row, 0, (uint64_t)first_row + row_count, visit, user};
    return doc_table_walk_cell(state, table, 0, first_row, UINT32_MAX, NULL, &walk);
}
typedef struct doc_merge_range {
    uint32_t top, left, bottom, right;
    uint64_t included;
} doc_merge_range;
static int doc_table_merge_cell(const doc_table_cell_slot* cell, void* user)
{
    doc_merge_range* range = user;
    uint32_t bottom = cell->row + cell->row_span, right = cell->column + cell->column_span;
    if (right <= range->left) return XUI_OK;
    if (cell->row < range->top || cell->column < range->left ||
        bottom > range->bottom || right > range->right) return XUI_DOC_ERROR_SCHEMA;
    range->included++;
    return XUI_OK;
}
int doc_table_can_merge(const doc_state* state, uint64_t table_id, uint32_t row,
    uint32_t column, uint32_t rows, uint32_t columns)
{
    doc_node* table; uint32_t grid_rows, grid_columns;
    if (!state || !(table = doc_index_get(state->index, table_id)) ||
        table->kind != XUI_DOC_TABLE || !rows || !columns) return XUI_ERROR_INVALID_ARGUMENT;
    if (doc_seq_size(table->children) > UINT32_MAX) return XUI_DOC_ERROR_LIMIT;
    grid_rows = (uint32_t)doc_seq_size(table->children);
    grid_columns = doc_table_column_count(state, table);
    if (row >= grid_rows || rows > grid_rows - row || column >= grid_columns ||
        columns > grid_columns - column) return XUI_ERROR_INVALID_ARGUMENT;
    doc_merge_range range = {row, column, row + rows, column + columns, 0};
    /* Include any cells starting above the top edge of the merge. */
    const doc_table_cell_walk walk = {0, grid_columns, range.bottom, doc_table_merge_cell, &range};
    int status = doc_table_walk_cell(state, table_id, 0, row, range.right - 1, NULL, &walk);
    if (status != XUI_OK) return status;
    return range.included > 1 ? XUI_OK : XUI_ERROR_INVALID_STATE;
}
static int doc_table_set_widths(xui_document_transaction t, uint64_t id, const float* widths, uint32_t columns)
{
    doc_node* table = doc_index_get(t->draft->index, id); doc_node* copy;
    doc_blob* blob = NULL; xui_doc_operation_t op = {0}; uint32_t i; int any = 0, result;
    if (!table || table->kind != XUI_DOC_TABLE || !widths || !columns || columns > 1024)
        return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    for (i = 0; i < columns; i++) {
        if (!isfinite(widths[i]) || widths[i] < 0 || widths[i] > 1000000) return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
        if (widths[i] > 0) any = 1;
    }
    if ((!any && !table->column_widths) ||
        (any && table->column_widths && table->column_widths->size == (uint64_t)columns * sizeof(float) &&
            !memcmp(table->column_widths->data, widths, (size_t)columns * sizeof(float)))) return XUI_OK;
    if (any) {
        blob = doc_blob_new(t->draft->allocator, (const char*)widths, (uint64_t)columns * sizeof(float));
        if (!blob) return doc_txn_fail(t, XUI_ERROR_OUT_OF_MEMORY);
    }
    copy = doc_node_clone(t->draft->allocator, table);
    if (!copy) { doc_blob_release(blob); return doc_txn_fail(t, XUI_ERROR_OUT_OF_MEMORY); }
    doc_blob_release(copy->column_widths); copy->column_widths = blob;
    result = doc_state_set(t->draft, copy); doc_node_release(copy);
    if (result != XUI_OK) return doc_txn_fail(t, result);
    op.iKind = XUI_DOC_OP_ATTRIBUTES; op.iFlags = XUI_DOC_CHANGE_STYLE; op.iNodeId = id;
    return doc_txn_op(t, &op);
}
/* A null cell buffer checks geometry without building a mutation plan. */
typedef struct doc_grid_scan {
    doc_grid* grid;
    uint64_t row, rows;
    uint32_t column;
    uint16_t occupied[1024];
} doc_grid_scan;

static int doc_grid_scan_cell(doc_state* state, doc_node* cell, void* user)
{
    doc_grid_scan* scan = user;
    uint32_t column = scan->column, w, h;
    (void)state;
    if (!cell || cell->kind != XUI_DOC_CELL) return XUI_DOC_ERROR_SCHEMA;
    w = cell->attrs->iColumnSpan; h = cell->attrs->iRowSpan;
    if (!w || !h || h > scan->rows - scan->row) return XUI_DOC_ERROR_SCHEMA;
    while (column < 1024 && scan->occupied[column]) column++;
    if (w > 1024 - column) return XUI_DOC_ERROR_LIMIT;
    for (uint32_t k = 0; k < w; k++) {
        if (scan->occupied[column + k]) return XUI_DOC_ERROR_SCHEMA;
        scan->occupied[column + k] = (uint16_t)h;
    }
    doc_grid* grid = scan->grid;
    if (grid->cells)
        grid->cells[grid->count++] = (doc_grid_cell){cell->id, (uint32_t)scan->row, column, h, w};
    scan->column = column + w;
    return XUI_OK;
}
static int doc_grid_scan_row(doc_state* state, doc_node* row, void* user)
{
    doc_grid_scan* scan = user;
    if (!row || row->kind != XUI_DOC_ROW) return XUI_DOC_ERROR_SCHEMA;
    scan->column = 0;
    int result = doc_visit_children(state, row->children, 0, doc_seq_size(row->children),
        doc_grid_scan_cell, scan);
    if (result != XUI_OK) return result;
    if (!scan->row) scan->grid->columns = scan->column;
    if (!scan->grid->columns || scan->column > scan->grid->columns) return XUI_DOC_ERROR_SCHEMA;
    for (uint32_t k = 0; k < scan->grid->columns; k++) {
        if (!scan->occupied[k]) return XUI_DOC_ERROR_SCHEMA;
        scan->occupied[k]--;
    }
    scan->row++;
    return XUI_OK;
}
int doc_table_validate_grid(doc_state* state, const doc_node* table, uint32_t* columns)
{
    doc_grid grid = {0};
    doc_grid_scan scan = {.grid = &grid, .rows = doc_seq_size(table->children)};
    int result = doc_visit_children(state, table->children, 0, scan.rows, doc_grid_scan_row, &scan);
    *columns = grid.columns;
    return result;
}
static int doc_table_checked_columns(xui_document_transaction t, const doc_node* table, uint32_t* columns)
{
    if (!table || table->kind != XUI_DOC_TABLE) return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    if (t->base && t->draft->index == t->base->index) {
        *columns = doc_table_column_count(t->draft, table);
        return XUI_OK;
    }
    if (doc_seq_size(table->children) > UINT32_MAX) return doc_txn_fail(t, XUI_DOC_ERROR_LIMIT);
    int result = doc_table_validate_grid(t->draft, table, columns);
    return result == XUI_OK ? result : doc_txn_fail(t, XUI_DOC_ERROR_SCHEMA);
}
/* Import only the declared prefix. HTML colgroups can be shorter or longer
 * than the grid, and native fragments store floats in a packed byte blob. */
int doc_table_import_widths(xui_document_transaction t, uint64_t id, const void* data, uint32_t count)
{
    float widths[1024]; int any = 0;
    doc_node* table = doc_index_get(t->draft->index, id);
    uint32_t columns = doc_table_column_count(t->draft, table);
    for (uint32_t i = 0; i < columns; i++) {
        float width = 0;
        if (i < count) memcpy(&width, (const char*)data + i * sizeof(width), sizeof(width));
        widths[i] = width > 0 ? width : 0;
        if (widths[i]) any = 1;
    }
    if (!any) return XUI_OK;
    if (t->draft->profile != XUI_DOCUMENT_RICH) return doc_txn_fail(t, XUI_DOC_ERROR_UNREPRESENTABLE);
    int result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (result == XUI_OK) result = doc_table_checked_columns(t, table, &columns);
    if (result != XUI_OK) return result;
    return doc_table_set_widths(t, id, widths, columns);
}
XUI_API int xuiDocumentSnapshotGetTableColumnWidth(xui_document_snapshot snapshot,
    xui_doc_node_id id, uint32_t column, float* out)
{
    doc_node* table; uint32_t columns;
    if (out) *out = 0;
    if (!snapshot || !out) return XUI_ERROR_INVALID_ARGUMENT;
    table = doc_index_get(snapshot->state->index, id);
    if (!table || table->kind != XUI_DOC_TABLE) return XUI_ERROR_NOT_FOUND;
    columns = doc_table_column_count(snapshot->state, table);
    if (column >= columns) return XUI_ERROR_INVALID_ARGUMENT;
    *out = doc_table_column_width(table, column); return XUI_OK;
}
XUI_API int xuiDocumentTxnSetTableColumnWidth(xui_document_transaction t,
    xui_doc_node_id id, uint32_t column, float width)
{
    return doc_table_set_column_width(t, id, column, width, 0);
}
int doc_table_set_column_width(xui_document_transaction t, uint64_t id, uint32_t column,
    float width, float pin_auto)
{
    doc_node* table; float widths[1024]; uint32_t columns, i;
    int result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (result != XUI_OK) return result;
    if (t->draft->profile != XUI_DOCUMENT_RICH) return doc_txn_fail(t, XUI_DOC_ERROR_UNREPRESENTABLE);
    if (!isfinite(width) || width < 0 || width > 1000000) return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    table = doc_index_get(t->draft->index, id);
    result = doc_table_checked_columns(t, table, &columns);
    if (result != XUI_OK) return result;
    if (column >= columns) return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    for (i = 0; i < columns; i++) {
        widths[i] = doc_table_column_width(table, i);
        if (pin_auto && !widths[i]) widths[i] = pin_auto;
    }
    widths[column] = width;
    return doc_table_set_widths(t, id, widths, columns);
}
static int doc_table_grid_state(doc_state* state, uint64_t id, doc_grid* grid,
    uint32_t first, uint32_t count_rows)
{
    doc_node* table; uint64_t r, count = 0;
    memset(grid, 0, sizeof(*grid));
    table = doc_index_get(state->index, id);
    if (!table || table->kind != XUI_DOC_TABLE) return XUI_ERROR_INVALID_ARGUMENT;
    if (doc_seq_size(table->children) > UINT32_MAX) return XUI_DOC_ERROR_LIMIT;
    grid->rows = (uint32_t)doc_seq_size(table->children);
    uint32_t end = grid->rows;
    if (count_rows && (first || count_rows != end)) {
        if (first >= end || count_rows > end - first) return XUI_ERROR_INVALID_ARGUMENT;
        grid->columns = doc_table_column_count(state, table);
        end = doc_table_boundary(state, table, first + count_rows, grid->columns, 1);
        first = doc_table_boundary(state, table, first, grid->columns, -1);
    }
    for (r = first; r < end; r++) {
        doc_node* row = doc_index_get(state->index, doc_seq_get_id(table->children, r));
        if (!row || row->kind != XUI_DOC_ROW || doc_seq_size(row->children) > UINT64_MAX - count)
            return XUI_DOC_ERROR_SCHEMA;
        count += doc_seq_size(row->children);
    }
    if (count > SIZE_MAX / sizeof(*grid->cells)) return XUI_DOC_ERROR_LIMIT;
    grid->cells = doc_alloc(state->allocator, (size_t)(count ? count : 1) * sizeof(*grid->cells));
    if (!grid->cells) return XUI_ERROR_OUT_OF_MEMORY;
    doc_grid_scan scan = {.grid = grid, .row = first, .rows = grid->rows};
    if (doc_visit_children(state, table->children, first, end, doc_grid_scan_row, &scan) == XUI_OK)
        return XUI_OK;
    doc_free(grid->cells); grid->cells = NULL; return XUI_DOC_ERROR_SCHEMA;
}
static int doc_table_edit_grid(xui_document_transaction t, uint64_t id, doc_grid* grid,
    uint32_t first, uint32_t rows)
{
    int result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (result != XUI_OK) return result;
    if (t->draft->profile == XUI_DOCUMENT_MARKDOWN && !t->parsing)
        return doc_txn_fail(t, XUI_ERROR_UNSUPPORTED);
    /* Only published grids have known span boundaries. A ragged draft
     * or a paste extending beyond the last row still needs the full grid. */
    if (rows && t->base && t->draft->index == t->base->index) {
        doc_node* table = doc_index_get(t->draft->index, id);
        if (!table || (uint64_t)first + rows > doc_seq_size(table->children)) rows = 0;
    } else rows = 0;
    result = doc_table_grid_state(t->draft, id, grid, rows ? first : 0, rows);
    return result == XUI_OK ? result : doc_txn_fail(t, result);
}
static int doc_table_grid(xui_document_transaction t, uint64_t id, doc_grid* grid)
{
    return doc_table_edit_grid(t, id, grid, 0, 0);
}
static uint64_t doc_table_row(xui_document_transaction t, uint64_t table, uint32_t row)
{
    return doc_seq_get_id(doc_index_get(t->draft->index, table)->children, row);
}
static int doc_table_span(xui_document_transaction t, uint64_t id, uint32_t rows, uint32_t columns)
{
    xui_doc_attributes_t attrs = *doc_index_get(t->draft->index, id)->attrs; attrs.iRowSpan = rows; attrs.iColumnSpan = columns;
    return xuiDocumentTxnSetAttributes(t, id, &attrs);
}
static int doc_table_empty_cell_attrs(xui_document_transaction t, uint64_t row,
    uint64_t index, const xui_doc_attributes_t* attributes)
{
    xui_doc_node_desc_t desc = {0}; uint64_t cell, paragraph, text; int result;
    desc.iSize = sizeof(desc); desc.iKind = XUI_DOC_CELL;
    if (attributes) desc.tAttributes = *attributes;
    desc.tAttributes.iRowSpan = desc.tAttributes.iColumnSpan = 1;
    result = doc_txn_insert(t, row, index, &desc, &cell); if (result != XUI_OK) return result;
    desc.iKind = XUI_DOC_PARAGRAPH;
    desc.tAttributes = (xui_doc_attributes_t){0};
    desc.tAttributes.iRowSpan = desc.tAttributes.iColumnSpan = 1;
    result = doc_txn_insert(t, cell, DOC_NONE, &desc, &paragraph); if (result != XUI_OK) return result;
    desc.iKind = XUI_DOC_TEXT; return doc_txn_insert(t, paragraph, DOC_NONE, &desc, &text);
}
static int doc_table_empty_cell(xui_document_transaction t, uint64_t row,
    uint64_t index, uint32_t flags)
{
    xui_doc_attributes_t attributes = {0};
    attributes.iFlags = flags;
    return doc_table_empty_cell_attrs(t, row, index, &attributes);
}
static int doc_table_append_rows(xui_document_transaction t, uint64_t table,
    uint32_t rows, uint32_t columns, int header)
{
    xui_doc_node_desc_t desc = {0}; uint64_t row; uint32_t r, c; int result = XUI_OK;
    desc.iSize = sizeof(desc); desc.iKind = XUI_DOC_ROW;
    for (r = 0; r < rows && result == XUI_OK; r++) {
        result = doc_txn_insert(t, table, DOC_NONE, &desc, &row);
        for (c = 0; c < columns && result == XUI_OK; c++)
            result = doc_table_empty_cell(t, row, DOC_NONE, header && !r ? XUI_DOC_HEADER : 0);
    }
    return result;
}
static int doc_table_insert(xui_document_transaction t, uint64_t parent, uint64_t index, uint32_t rows, uint32_t columns, int header, uint64_t* out)
{
    xui_doc_node_desc_t desc = {0}; uint64_t table, required;
    int result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (out) *out = 0;
    if (result != XUI_OK) return result;
    if (!out || !rows || !columns || columns > 1024) return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    required = 1 + (uint64_t)rows + (uint64_t)rows * columns * 3;
    if (t->draft->node_count > t->document->max_nodes ||
        required > t->document->max_nodes - t->draft->node_count)
        return doc_txn_fail(t, XUI_DOC_ERROR_LIMIT);
    desc.iSize = sizeof(desc); desc.iKind = XUI_DOC_TABLE; result = doc_txn_insert(t, parent, index, &desc, &table);
    if (result == XUI_OK) result = doc_table_append_rows(t, table, rows, columns, header);
    if (result == XUI_OK) *out = table;
    return result;
}
static int doc_table_insert_row(xui_document_transaction t, uint64_t table, uint32_t row)
{
    doc_grid g; uint64_t i, id; uint32_t c, covered[1024] = {0}; xui_doc_node_desc_t desc = {0}; int result = doc_table_grid(t, table, &g);
    if (result != XUI_OK) return result;
    if (row > g.rows || !g.columns) { result = XUI_ERROR_INVALID_ARGUMENT; goto done; }
    for (i = 0; i < g.count; i++) {
        doc_grid_cell* cell = &g.cells[i];
        if (cell->row < row && cell->row + cell->rows > row) {
            result = doc_table_span(t, cell->id, cell->rows + 1, cell->columns); if (result != XUI_OK) goto done;
            for (c = cell->column; c < cell->column + cell->columns; c++) covered[c] = 1;
        }
    }
    desc.iSize = sizeof(desc); desc.iKind = XUI_DOC_ROW; result = doc_txn_insert(t, table, row, &desc, &id);
    for (c = 0; c < g.columns && result == XUI_OK; c++) if (!covered[c]) result = doc_table_empty_cell(t, id, DOC_NONE, 0);
done:
    doc_free(g.cells); return result == XUI_OK ? result : doc_txn_fail(t, result);
}
static int doc_table_delete_row(xui_document_transaction t, uint64_t table, uint32_t row)
{
    doc_grid g; uint64_t i, j, row_id; int result = doc_table_grid(t, table, &g);
    if (result != XUI_OK) return result;
    if (row >= g.rows) { result = XUI_ERROR_INVALID_ARGUMENT; goto done; }
    if (g.rows == 1) { result = doc_txn_delete(t, table); goto done; }
    row_id = doc_table_row(t, table, row);
    /* Reverse order means each moved cell is inserted before already moved
     * cells to its right. Existing cells retain their original ordering. */
    for (i = g.count; i > 0; i--) {
        doc_grid_cell* cell = &g.cells[i - 1];
        if (cell->row <= row && cell->row + cell->rows > row && cell->rows > 1) {
            result = doc_table_span(t, cell->id, cell->rows - 1, cell->columns); if (result != XUI_OK) goto done;
            if (cell->row == row) {
                uint64_t index = 0;
                for (j = 0; j < g.count; j++) if (g.cells[j].row == row + 1 && g.cells[j].column < cell->column) index++;
                result = xuiDocumentTxnMoveNode(t, cell->id, doc_table_row(t, table, row + 1), index); if (result != XUI_OK) goto done;
            }
        }
    }
    result = doc_txn_delete(t, row_id);
done:
    doc_free(g.cells); return result == XUI_OK ? result : doc_txn_fail(t, result);
}
static int doc_table_insert_column(xui_document_transaction t, uint64_t table, uint32_t column)
{
    doc_grid g; uint64_t i; uint32_t row, covered_end = 0; int result = doc_table_grid(t, table, &g);
    if (result != XUI_OK) return result;
    if (column > g.columns || g.columns == 1024) { result = XUI_ERROR_INVALID_ARGUMENT; goto done; }
    for (i = 0; i < g.count; i++) if (g.cells[i].column < column && g.cells[i].column + g.cells[i].columns > column) {
        result = doc_table_span(t, g.cells[i].id, g.cells[i].rows, g.cells[i].columns + 1); if (result != XUI_OK) goto done;
    }
    /* The grid is in row order. Only one span can cross this column at a time. */
    for (row = 0, i = 0; row < g.rows; row++) {
        uint64_t index = 0; uint32_t flags = 0;
        while (i < g.count && g.cells[i].row == row) {
            const doc_grid_cell* cell = &g.cells[i++];
            if (cell->column < column) {
                index++;
                if (cell->column + cell->columns > column) covered_end = row + cell->rows;
            }
            flags |= doc_index_get(t->draft->index, cell->id)->attrs->iFlags & XUI_DOC_HEADER;
        }
        if (row >= covered_end) {
            result = doc_table_empty_cell(t, doc_table_row(t, table, row), index, flags);
            if (result != XUI_OK) goto done;
        }
    }
    if (doc_index_get(t->draft->index, table)->column_widths) {
        float widths[1024]; doc_node* node = doc_index_get(t->draft->index, table); uint32_t c;
        for (c = 0; c < g.columns + 1; c++)
            widths[c] = c == column ? 0 : doc_table_column_width(node, c < column ? c : c - 1);
        result = doc_table_set_widths(t, table, widths, g.columns + 1);
    }
done:
    doc_free(g.cells); return result == XUI_OK ? result : doc_txn_fail(t, result);
}
static int doc_table_delete_column(xui_document_transaction t, uint64_t table, uint32_t column)
{
    doc_grid g; uint64_t i; int result = doc_table_grid(t, table, &g);
    if (result != XUI_OK) return result;
    if (column >= g.columns) { result = XUI_ERROR_INVALID_ARGUMENT; goto done; }
    if (g.columns == 1) { result = doc_txn_delete(t, table); goto done; }
    for (i = 0; i < g.count; i++) if (g.cells[i].column <= column && g.cells[i].column + g.cells[i].columns > column) {
        result = g.cells[i].columns > 1 ? doc_table_span(t, g.cells[i].id, g.cells[i].rows, g.cells[i].columns - 1) : doc_txn_delete(t, g.cells[i].id);
        if (result != XUI_OK) goto done;
    }
    if (doc_index_get(t->draft->index, table)->column_widths) {
        float widths[1024]; doc_node* node = doc_index_get(t->draft->index, table); uint32_t c;
        for (c = 0; c < g.columns - 1; c++) widths[c] = doc_table_column_width(node, c < column ? c : c + 1);
        result = doc_table_set_widths(t, table, widths, g.columns - 1);
    }
done:
    doc_free(g.cells); return result == XUI_OK ? result : doc_txn_fail(t, result);
}
/* GFM always has one header row and one alignment per column. Row/column
 * commands preserve those invariants, including replacing the first row. */
static int doc_table_markdown_normalize(xui_document_transaction t, uint64_t id)
{
    doc_node* table = doc_index_get(t->draft->index, id); uint64_t r, c; uint32_t align[1024] = {0}; int result;
    if (!table) return XUI_OK;
    for (r = 0; r < doc_seq_size(table->children); r++) {
        doc_node* row = doc_index_get(t->draft->index, doc_seq_get_id(table->children, r));
        for (c = 0; c < doc_seq_size(row->children); c++) {
            doc_node* cell = doc_index_get(t->draft->index, doc_seq_get_id(row->children, c));
            if (c >= 1024) return XUI_DOC_ERROR_LIMIT;
            if (cell->attrs->iAlignment) align[c] = cell->attrs->iAlignment;
        }
    }
    for (r = 0; r < doc_seq_size(table->children); r++) {
        doc_node* row = doc_index_get(t->draft->index, doc_seq_get_id(table->children, r));
        uint64_t row_id = row->id, count = doc_seq_size(row->children);
        for (c = 0; c < count; c++) {
            doc_node* cell; xui_doc_attributes_t attrs;
            row = doc_index_get(t->draft->index, row_id);
            cell = doc_index_get(t->draft->index, doc_seq_get_id(row->children, c)); attrs = *cell->attrs;
            attrs.iFlags = (attrs.iFlags & ~XUI_DOC_HEADER) | (!r ? XUI_DOC_HEADER : 0); attrs.iAlignment = align[c];
            result = xuiDocumentTxnSetAttributes(t, cell->id, &attrs); if (result != XUI_OK) return result;
        }
        table = doc_index_get(t->draft->index, id);
    }
    return XUI_OK;
}
XUI_API int xuiDocumentTxnInsertTable(xui_document_transaction t, uint64_t parent, uint64_t index, uint32_t rows, uint32_t columns, int header, uint64_t* out)
{
    struct xui_doc_transaction_t shadow; uint64_t created; int result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (out) *out = 0;
    if (result != XUI_OK) return result;
    if (t->draft->profile != XUI_DOCUMENT_MARKDOWN || t->parsing) return doc_table_insert(t, parent, index, rows, columns, header, out);
    if (!out) return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    result = doc_markdown_shadow_begin(t, &shadow); if (result != XUI_OK) return result;
    result = doc_table_insert(&shadow, parent, index, rows, columns, header, &created);
    result = doc_markdown_shadow_end(t, &shadow, result, NULL, NULL);
    if (result == XUI_OK) *out = created;
    return result;
}
typedef int (*doc_table_command_proc)(xui_document_transaction, uint64_t, uint32_t);
static int doc_table_command(xui_document_transaction t, uint64_t table, uint32_t index, doc_table_command_proc command)
{
    struct xui_doc_transaction_t shadow; int result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (result != XUI_OK) return result;
    if (t->draft->profile != XUI_DOCUMENT_MARKDOWN || t->parsing) return command(t, table, index);
    result = doc_markdown_shadow_begin(t, &shadow); if (result != XUI_OK) return result;
    result = command(&shadow, table, index);
    if (result == XUI_OK) result = doc_table_markdown_normalize(&shadow, table);
    if (command == doc_table_insert_row || command == doc_table_delete_row)
        return doc_markdown_shadow_end_table_row(t, &shadow, result, table,
            index, command == doc_table_insert_row);
    if (command == doc_table_insert_column || command == doc_table_delete_column)
        return doc_markdown_shadow_end_table_column(t, &shadow, result, table,
            index, command == doc_table_insert_column);
    return doc_markdown_shadow_end(t, &shadow, result, NULL, NULL);
}
XUI_API int xuiDocumentTxnInsertTableRow(xui_document_transaction t, uint64_t table, uint32_t row) { return doc_table_command(t, table, row, doc_table_insert_row); }
XUI_API int xuiDocumentTxnDeleteTableRow(xui_document_transaction t, uint64_t table, uint32_t row) { return doc_table_command(t, table, row, doc_table_delete_row); }
XUI_API int xuiDocumentTxnInsertTableColumn(xui_document_transaction t, uint64_t table, uint32_t column) { return doc_table_command(t, table, column, doc_table_insert_column); }
XUI_API int xuiDocumentTxnDeleteTableColumn(xui_document_transaction t, uint64_t table, uint32_t column) { return doc_table_command(t, table, column, doc_table_delete_column); }

/* Keep the selected cells in row order. Reject partial spans before editing. */
static int doc_table_select_grid(doc_grid* grid, uint32_t row, uint32_t column,
    uint32_t rows, uint32_t columns, int unmerged)
{
    uint64_t i, count = 0;
    if (!rows || !columns || row >= grid->rows || rows > grid->rows - row ||
        column >= grid->columns || columns > grid->columns - column) return XUI_ERROR_INVALID_ARGUMENT;
    for (i = 0; i < grid->count; i++) {
        const doc_grid_cell* cell = &grid->cells[i];
        if (cell->row >= row + rows) break;
        if (cell->row + cell->rows <= row || cell->column >= column + columns ||
            cell->column + cell->columns <= column) continue;
        if (cell->row < row || cell->column < column || cell->row + cell->rows > row + rows ||
            cell->column + cell->columns > column + columns ||
            (unmerged && (cell->rows != 1 || cell->columns != 1))) return XUI_DOC_ERROR_SCHEMA;
        grid->cells[count++] = *cell;
    }
    grid->count = count;
    return count ? XUI_OK : XUI_DOC_ERROR_SCHEMA;
}
XUI_API int xuiDocumentTxnMergeCells(xui_document_transaction t, uint64_t table, uint32_t row, uint32_t column, uint32_t rows, uint32_t columns, uint64_t* out)
{
    doc_grid g; uint64_t i, anchor = 0; int result = doc_table_edit_grid(t, table, &g, row, rows);
    if (out) *out = 0;
    if (result != XUI_OK) return result;
    result = out ? doc_table_select_grid(&g, row, column, rows, columns, 0) : XUI_ERROR_INVALID_ARGUMENT;
    if (result != XUI_OK) goto done;
    anchor = g.cells[0].id;
    for (i = 1; i < g.count; i++) {
        doc_grid_cell* c = &g.cells[i]; doc_node* n;
        while (doc_seq_size((n = doc_index_get(t->draft->index, c->id))->children)) {
            result = xuiDocumentTxnMoveNode(t, doc_seq_get_id(n->children, 0), anchor, DOC_NONE); if (result != XUI_OK) goto done;
        }
        result = doc_txn_delete(t, c->id); if (result != XUI_OK) goto done;
    }
    result = doc_table_span(t, anchor, rows, columns); if (result == XUI_OK) *out = anchor;
done:
    doc_free(g.cells); return result == XUI_OK ? result : doc_txn_fail(t, result);
}
XUI_API int xuiDocumentTxnSplitCell(xui_document_transaction t, uint64_t cell)
{
    doc_grid g; doc_grid_cell original = {0}; doc_node *n, *row;
    xui_doc_attributes_t attributes;
    uint64_t table, i; uint32_t r, c; int result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (result != XUI_OK) return result;
    n = doc_index_get(t->draft->index, cell); if (!n || n->kind != XUI_DOC_CELL) return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    attributes = *n->attrs;
    row = doc_index_get(t->draft->index, n->parent); table = row->parent;
    result = doc_table_edit_grid(t, table, &g,
        (uint32_t)doc_child_index(doc_index_get(t->draft->index, table), row->id), attributes.iRowSpan);
    if (result != XUI_OK) return result;
    for (i = 0; i < g.count; i++) if (g.cells[i].id == cell) { original = g.cells[i]; break; }
    if (original.rows == 1 && original.columns == 1) {
        result = XUI_ERROR_INVALID_STATE; goto done;
    }
    attributes.iRowSpan = attributes.iColumnSpan = 1;
    result = doc_table_span(t, cell, 1, 1); if (result != XUI_OK) goto done;
    /* The merged area has no other cell origins. All new cells in a row
     * share one insertion index, just after the anchor on the first row. */
    i = 0;
    for (r = original.row; r < original.row + original.rows; r++) {
        uint64_t index = 0;
        for (; i < g.count && g.cells[i].row <= r; i++)
            if (g.cells[i].row == r && g.cells[i].column <= original.column) index++;
        uint64_t row_id = doc_table_row(t, table, r);
        for (c = r == original.row ? 1 : 0; c < original.columns; c++) {
            result = doc_table_empty_cell_attrs(t, row_id, index, &attributes);
            if (result != XUI_OK) goto done;
        }
    }
done:
    doc_free(g.cells); return result == XUI_OK ? result : doc_txn_fail(t, result);
}

typedef struct doc_table_matrix_field {
    uint64_t start, end;
    int quoted, separator;
} doc_table_matrix_field;
enum { DOC_MATRIX_END, DOC_MATRIX_TAB, DOC_MATRIX_ROW };
/* Spreadsheet TSV uses CSV-style double quoting for fields containing tabs,
 * newlines or quotes. Only a quote at the beginning of a field is structural. */
static int doc_table_matrix_next(const char* text, uint64_t bytes,
    uint64_t* cursor, doc_table_matrix_field* field)
{
    uint64_t i = *cursor;
    memset(field, 0, sizeof(*field));
    if (i < bytes && text[i] == '"') {
        field->quoted = 1; field->start = ++i;
        for (;;) {
            if (i >= bytes) return XUI_DOC_ERROR_FORMAT;
            if (text[i] != '"') { i++; continue; }
            if (i + 1 < bytes && text[i + 1] == '"') { i += 2; continue; }
            field->end = i++;
            if (i < bytes && text[i] != '\t' && text[i] != '\n' && text[i] != '\r')
                return XUI_DOC_ERROR_FORMAT;
            break;
        }
    } else {
        field->start = i;
        while (i < bytes && text[i] != '\t' && text[i] != '\n' && text[i] != '\r') i++;
        field->end = i;
    }
    if (i < bytes && text[i] == '\t') { field->separator = DOC_MATRIX_TAB; i++; }
    else if (i < bytes) {
        field->separator = DOC_MATRIX_ROW;
        if (text[i] == '\r' && i + 1 < bytes && text[i + 1] == '\n') i += 2;
        else i++;
    }
    *cursor = i; return XUI_OK;
}
static int doc_table_matrix_shape(const char* text, uint64_t bytes,
    uint32_t* rows, uint32_t* columns, int* multiline)
{
    uint64_t cursor = 0; uint32_t height = 1, width = 0, widest = 0;
    int result; doc_table_matrix_field field;
    *multiline = 0;
    for (;;) {
        result = doc_table_matrix_next(text, bytes, &cursor, &field);
        if (result != XUI_OK) return result;
        if (width == 1024) return XUI_DOC_ERROR_LIMIT;
        width++;
        if (field.quoted && (memchr(text + field.start, '\r', (size_t)(field.end - field.start)) ||
            memchr(text + field.start, '\n', (size_t)(field.end - field.start)))) *multiline = 1;
        if (field.separator == DOC_MATRIX_TAB) continue;
        if (width > widest) widest = width;
        if (field.separator != DOC_MATRIX_ROW || cursor == bytes) break;
        if (height == UINT32_MAX) return XUI_DOC_ERROR_LIMIT;
        height++; width = 0;
    }
    *rows = height; *columns = widest; return XUI_OK;
}
static int doc_table_matrix_value(xui_document_transaction t, const char* text,
    const doc_table_matrix_field* field, const char** value, uint64_t* bytes, char** owned)
{
    uint64_t i, size = 0, raw = field->end - field->start;
    *value = text + field->start; *bytes = raw; *owned = NULL;
    if (!field->quoted) return XUI_OK;
    if (raw >= SIZE_MAX) return XUI_DOC_ERROR_LIMIT;
    *owned = doc_alloc(t->document->allocator, (size_t)raw + 1);
    if (!*owned) return XUI_ERROR_OUT_OF_MEMORY;
    for (i = field->start; i < field->end; i++) {
        (*owned)[size++] = text[i];
        if (text[i] == '"') i++;
    }
    (*owned)[size] = 0; *value = *owned; *bytes = size; return XUI_OK;
}
static int doc_table_matrix_set_cell(xui_document_transaction t, uint64_t cell,
    const char* text, uint64_t bytes)
{
    xui_doc_node_desc_t desc = {0}; doc_node* node; uint64_t paragraph, id;
    int result;
    while ((node = doc_index_get(t->draft->index, cell)) && doc_seq_size(node->children)) {
        result = doc_txn_delete(t, doc_seq_get_id(node->children, 0));
        if (result != XUI_OK) return result;
    }
    desc.iSize = sizeof(desc); desc.iKind = XUI_DOC_PARAGRAPH;
    result = doc_txn_insert(t, cell, DOC_NONE, &desc, &paragraph);
    if (result != XUI_OK) return result;
    desc.iKind = XUI_DOC_TEXT; desc.sText = text; desc.iTextBytes = bytes;
    return doc_txn_insert(t, paragraph, DOC_NONE, &desc, &id);
}
static int doc_table_matrix_apply(xui_document_transaction t, uint64_t table,
    uint32_t row, uint32_t column, const char* text, uint64_t bytes,
    uint32_t rows, uint32_t columns, uint64_t* last_cell)
{
    doc_grid grid; uint64_t i, source_at = 0;
    uint32_t r = 0, c = 0, target_rows, target_columns; int result;
    result = doc_table_edit_grid(t, table, &grid, row, rows); if (result != XUI_OK) return result;
    if (row >= grid.rows || column >= grid.columns ||
        rows > UINT32_MAX - row || columns > 1024 - column) {
        result = XUI_ERROR_INVALID_ARGUMENT; goto done;
    }
    target_rows = row + rows; target_columns = column + columns;
    if (target_columns > grid.columns || target_rows > grid.rows) {
        for (i = grid.columns; i < target_columns && result == XUI_OK; i++)
            result = doc_table_insert_column(t, table, (uint32_t)i);
        /* No existing span can cross the bottom edge. Append all new rows at once. */
        if (result == XUI_OK && target_rows > grid.rows)
            result = doc_table_append_rows(t, table, target_rows - grid.rows,
                target_columns > grid.columns ? target_columns : grid.columns, 0);
        if (result != XUI_OK) goto done;
        doc_free(grid.cells);
        result = doc_table_grid(t, table, &grid); if (result != XUI_OK) return result;
    }
    result = doc_table_select_grid(&grid, row, column, rows, columns, 1);
    if (result != XUI_OK) goto done;
    *last_cell = grid.cells[grid.count - 1].id;
    for (;;) {
        doc_table_matrix_field field; const char* value; char* owned;
        uint64_t value_bytes;
        result = doc_table_matrix_next(text, bytes, &source_at, &field);
        if (result != XUI_OK) break;
        result = doc_table_matrix_value(t, text, &field, &value, &value_bytes, &owned);
        if (result != XUI_OK) break;
        result = doc_table_matrix_set_cell(t, grid.cells[(uint64_t)r * columns + c].id,
            value, value_bytes);
        doc_free(owned); if (result != XUI_OK) break;
        c++;
        if (field.separator == DOC_MATRIX_TAB) continue;
        while (c < columns && result == XUI_OK)
            result = doc_table_matrix_set_cell(t,
                grid.cells[(uint64_t)r * columns + c++].id, "", 0);
        if (result != XUI_OK || field.separator != DOC_MATRIX_ROW || source_at == bytes) break;
        r++; c = 0;
    }
done:
    doc_free(grid.cells);
    return result == XUI_OK ? result : doc_txn_fail(t, result);
}
XUI_API int xuiDocumentTxnPasteTableMatrix(xui_document_transaction t,
    xui_doc_node_id table, uint32_t row, uint32_t column, const char* utf8,
    uint64_t bytes, xui_doc_node_id* last_cell)
{
    struct xui_doc_transaction_t shadow; uint32_t rows, columns; int multiline;
    uint64_t target = 0; int result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (last_cell) *last_cell = 0;
    if (result != XUI_OK) return result;
    if (!last_cell || (!utf8 && bytes)) return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    if (bytes > t->document->max_bytes || bytes > SIZE_MAX)
        return doc_txn_fail(t, XUI_DOC_ERROR_LIMIT);
    if (!doc_utf8(utf8, bytes)) return doc_txn_fail(t, XUI_DOC_ERROR_UTF8);
    utf8 = utf8 ? utf8 : "";
    result = doc_table_matrix_shape(utf8, bytes, &rows, &columns, &multiline);
    if (result != XUI_OK) return doc_txn_fail(t, result);
    if (multiline && t->draft->profile == XUI_DOCUMENT_MARKDOWN)
        return doc_txn_fail(t, XUI_DOC_ERROR_UNREPRESENTABLE);
    if (t->draft->profile != XUI_DOCUMENT_MARKDOWN || t->parsing)
        result = doc_table_matrix_apply(t, table, row, column, utf8, bytes,
            rows, columns, &target);
    else {
        result = doc_markdown_shadow_begin(t, &shadow);
        if (result != XUI_OK) return result;
        result = doc_table_matrix_apply(&shadow, table, row, column, utf8, bytes,
            rows, columns, &target);
        if (result == XUI_OK) result = doc_table_markdown_normalize(&shadow, table);
        result = doc_markdown_shadow_end(t, &shadow, result, NULL, NULL);
    }
    if (result == XUI_OK) *last_cell = target;
    return result;
}
static int doc_table_matrix_clear_apply(xui_document_transaction t, uint64_t table,
    uint32_t row, uint32_t column, uint32_t rows, uint32_t columns,
    uint64_t* first_cell)
{
    doc_grid grid; uint64_t i; int result = doc_table_edit_grid(t, table, &grid, row, rows);
    if (result != XUI_OK) return result;
    result = doc_table_select_grid(&grid, row, column, rows, columns, 0);
    for (i = 0; result == XUI_OK && i < grid.count; i++)
        result = doc_table_matrix_set_cell(t, grid.cells[i].id, "", 0);
    if (result == XUI_OK) *first_cell = grid.cells[0].id;
    doc_free(grid.cells);
    return result == XUI_OK ? result : doc_txn_fail(t, result);
}
XUI_API int xuiDocumentTxnClearTableMatrix(xui_document_transaction t,
    xui_doc_node_id table, uint32_t row, uint32_t column, uint32_t rows,
    uint32_t columns, xui_doc_node_id* first_cell)
{
    struct xui_doc_transaction_t shadow; uint64_t target = 0;
    int result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (first_cell) *first_cell = 0;
    if (result != XUI_OK) return result;
    if (!first_cell) return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    if (t->draft->profile != XUI_DOCUMENT_MARKDOWN || t->parsing)
        result = doc_table_matrix_clear_apply(t, table, row, column,
            rows, columns, &target);
    else {
        result = doc_markdown_shadow_begin(t, &shadow);
        if (result != XUI_OK) return result;
        result = doc_table_matrix_clear_apply(&shadow, table, row, column,
            rows, columns, &target);
        if (result == XUI_OK) result = doc_table_markdown_normalize(&shadow, table);
        result = doc_markdown_shadow_end(t, &shadow, result, NULL, NULL);
    }
    if (result == XUI_OK) *first_cell = target;
    return result;
}

typedef struct doc_table_copy_buffer { char* data; size_t length, capacity; } doc_table_copy_buffer;
static int doc_table_copy_reserve(doc_table_copy_buffer* b, size_t bytes)
{
    size_t wanted, capacity; char* grown;
    if (bytes > SIZE_MAX - b->length - 1) return XUI_DOC_ERROR_LIMIT;
    wanted = b->length + bytes + 1;
    if (wanted <= b->capacity) return XUI_OK;
    capacity = b->capacity ? b->capacity : 64;
    while (capacity < wanted) {
        if (capacity > SIZE_MAX / 2) { capacity = wanted; break; }
        capacity *= 2;
    }
    grown = xrtRealloc(b->data, capacity); if (!grown) return XUI_ERROR_OUT_OF_MEMORY;
    b->data = grown; b->capacity = capacity; return XUI_OK;
}
static int doc_table_copy_append(doc_table_copy_buffer* b, const char* text, size_t bytes)
{
    int result = doc_table_copy_reserve(b, bytes);
    if (result != XUI_OK) return result;
    if (bytes) memcpy(b->data + b->length, text, bytes);
    b->length += bytes; b->data[b->length] = 0; return XUI_OK;
}
static int doc_table_copy_plain_node(doc_state* state, uint64_t id,
    int last_child, doc_table_copy_buffer* b)
{
    doc_node* node = doc_index_get(state->index, id); uint64_t i, size;
    int result;
    if (!node) return XUI_DOC_ERROR_SCHEMA;
    if (doc_text_kind(node->kind)) {
        size = doc_seq_size(node->text);
        if (size > SIZE_MAX - b->length - 1) return XUI_DOC_ERROR_LIMIT;
        result = doc_table_copy_reserve(b, (size_t)size); if (result != XUI_OK) return result;
        result = doc_seq_read(node->text, 0, b->data + b->length, size);
        if (result != XUI_OK) return result;
        b->length += (size_t)size; b->data[b->length] = 0;
    }
    size = doc_seq_size(node->children);
    for (i = 0; i < size; i++) {
        result = doc_table_copy_plain_node(state, doc_seq_get_id(node->children, i),
            i + 1 == size, b);
        if (result != XUI_OK) return result;
    }
    if (node->kind == XUI_DOC_SOFT_BREAK || node->kind == XUI_DOC_HARD_BREAK)
        return doc_table_copy_append(b, "\n", 1);
    if (node->kind == XUI_DOC_CELL && !last_child)
        return doc_table_copy_append(b, "\t", 1);
    if (node->kind == XUI_DOC_PARAGRAPH || node->kind == XUI_DOC_HEADING ||
        node->kind == XUI_DOC_CODE_BLOCK || node->kind == XUI_DOC_ROW) {
        doc_node* parent = doc_index_get(state->index, node->parent);
        if (!(last_child && parent && parent->kind == XUI_DOC_CELL))
            return doc_table_copy_append(b, "\n", 1);
    }
    return XUI_OK;
}
static int doc_table_copy_cell(doc_state* state, uint64_t cell,
    doc_table_copy_buffer* scratch, doc_table_copy_buffer* output)
{
    doc_node* node = doc_index_get(state->index, cell); uint64_t i, count;
    size_t at, quotes = 0; int quote = 0, result;
    if (!node || node->kind != XUI_DOC_CELL) return XUI_DOC_ERROR_SCHEMA;
    scratch->length = 0;
    count = doc_seq_size(node->children);
    for (i = 0; i < count; i++) {
        result = doc_table_copy_plain_node(state, doc_seq_get_id(node->children, i),
            i + 1 == count, scratch);
        if (result != XUI_OK) return result;
    }
    for (at = 0; at < scratch->length; at++) {
        if (scratch->data[at] == '"') { quote = 1; quotes++; }
        else if (scratch->data[at] == '\t' || scratch->data[at] == '\n' ||
            scratch->data[at] == '\r') quote = 1;
    }
    if (!quote) return doc_table_copy_append(output, scratch->data, scratch->length);
    if (scratch->length > SIZE_MAX - quotes - 2) return XUI_DOC_ERROR_LIMIT;
    result = doc_table_copy_reserve(output, scratch->length + quotes + 2);
    if (result != XUI_OK) return result;
    output->data[output->length++] = '"';
    for (at = 0; at < scratch->length; at++) {
        output->data[output->length++] = scratch->data[at];
        if (scratch->data[at] == '"') output->data[output->length++] = '"';
    }
    output->data[output->length++] = '"'; output->data[output->length] = 0;
    return XUI_OK;
}
XUI_API int xuiDocumentSnapshotCopyTableMatrix(xui_document_snapshot snapshot,
    xui_doc_node_id table, uint32_t row, uint32_t column, uint32_t rows,
    uint32_t columns, char** out, uint64_t* bytes)
{
    doc_grid grid; const doc_grid_cell* active[1024] = {0};
    doc_table_copy_buffer scratch = {0}, output = {0};
    uint64_t next = 0; uint32_t r, c; int result;
    if (out) *out = NULL;
    if (bytes) *bytes = 0;
    if (!snapshot || !out || !bytes || !rows || !columns) return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_table_grid_state(snapshot->state, table, &grid, row, rows);
    if (result != XUI_OK) return result;
    if (column >= grid.columns || columns > grid.columns - column) {
        result = XUI_ERROR_INVALID_ARGUMENT; goto done;
    }
    for (; next < grid.count && grid.cells[next].row < row; next++) {
        const doc_grid_cell* cell = &grid.cells[next];
        if (cell->row + cell->rows > row)
            for (c = cell->column; c < cell->column + cell->columns; c++) active[c] = cell;
    }
    for (r = row; r < row + rows && result == XUI_OK; r++) {
        for (c = 0; c < grid.columns; c++)
            if (active[c] && active[c]->row + active[c]->rows <= r) active[c] = NULL;
        while (next < grid.count && grid.cells[next].row == r) {
            const doc_grid_cell* cell = &grid.cells[next++];
            for (c = cell->column; c < cell->column + cell->columns; c++) active[c] = cell;
        }
        for (c = column; c < column + columns && result == XUI_OK; c++) {
            const doc_grid_cell* cell = active[c];
            if (!cell || cell->row < row || cell->column < column ||
                cell->row + cell->rows > row + rows ||
                cell->column + cell->columns > column + columns) { result = XUI_DOC_ERROR_SCHEMA; break; }
            if (c > column) result = doc_table_copy_append(&output, "\t", 1);
            if (result == XUI_OK && cell->row == r && cell->column == c)
                result = doc_table_copy_cell(snapshot->state, cell->id, &scratch, &output);
        }
        if (result == XUI_OK && r + 1 < row + rows)
            result = doc_table_copy_append(&output, "\n", 1);
    }
    if (result == XUI_OK) {
        result = doc_table_copy_reserve(&output, 0);
        if (result == XUI_OK) {
            *bytes = output.length; *out = output.data; output.data = NULL;
        }
    }
done:
    xrtFree(output.data); xrtFree(scratch.data); doc_free(grid.cells);
    return result;
}
int doc_table_expand_selection(doc_state* state, uint64_t table, uint32_t* row,
    uint32_t* column, uint32_t* rows, uint32_t* columns)
{
    doc_grid grid; uint32_t first_row, first_column, end_row, end_column;
    uint64_t i; int changed, result;
    if (!state || !row || !column || !rows || !columns || !*rows || !*columns)
        return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_table_grid_state(state, table, &grid, *row, *rows);
    if (result != XUI_OK) return result;
    if (*column >= grid.columns || *columns > grid.columns - *column) {
        doc_free(grid.cells); return XUI_ERROR_INVALID_ARGUMENT;
    }
    first_row = *row; first_column = *column;
    end_row = first_row + *rows; end_column = first_column + *columns;
    do {
        changed = 0;
        for (i = 0; i < grid.count; i++) {
            const doc_grid_cell* cell = &grid.cells[i];
            if (cell->row >= end_row || cell->row + cell->rows <= first_row ||
                cell->column >= end_column || cell->column + cell->columns <= first_column)
                continue;
            if (cell->row < first_row) { first_row = cell->row; changed = 1; }
            if (cell->column < first_column) { first_column = cell->column; changed = 1; }
            if (cell->row + cell->rows > end_row) { end_row = cell->row + cell->rows; changed = 1; }
            if (cell->column + cell->columns > end_column) {
                end_column = cell->column + cell->columns; changed = 1;
            }
        }
    } while (changed);
    *row = first_row; *column = first_column;
    *rows = end_row - first_row; *columns = end_column - first_column;
    doc_free(grid.cells); return XUI_OK;
}

#endif
