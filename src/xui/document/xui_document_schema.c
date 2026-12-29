#include "xui_config.h"
#if XUI_ENABLE_DOCUMENT
#include "xui_document_internal.h"
#include <math.h>

int doc_attributes_equal(const xui_doc_attributes_t* a, const xui_doc_attributes_t* b)
{
    return doc_attributes_match(a, b, false);
}

xui_doc_attributes_t doc_effective_text_attrs(const doc_state* state, const doc_node* node)
{
    xui_doc_attributes_t attrs = *node->attrs;
    doc_node* parent = doc_index_get(state->index, node->parent);
    int has_color = doc_text_color_set(&attrs);
    int themed_link = !!(attrs.iMarks & XUI_DOC_LINK) && !has_color &&
        !(attrs.iFlags & XUI_DOC_TEXT_COLOR_CURRENT);
    for (; parent; parent = doc_index_get(state->index, parent->parent)) {
        if (!themed_link && !has_color &&
            (parent->attrs->iFlags & XUI_DOC_TEXT_COLOR_CURRENT))
            attrs.iFlags |= XUI_DOC_TEXT_COLOR_CURRENT;
        if (!themed_link && !has_color && doc_text_color_set(parent->attrs)) {
            attrs.iTextColor = parent->attrs->iTextColor;
            attrs.iFlags = (attrs.iFlags & ~XUI_DOC_TEXT_COLOR_EXPLICIT_ZERO) |
                (parent->attrs->iFlags & XUI_DOC_TEXT_COLOR_EXPLICIT_ZERO);
            has_color = 1;
        }
        if (!attrs.fFontSize && parent->attrs->fFontSize)
            attrs.fFontSize = parent->attrs->fFontSize;
        if (!attrs.sFontFamily[0] && parent->attrs->sFontFamily[0])
            memcpy(attrs.sFontFamily, parent->attrs->sFontFamily,
                sizeof(attrs.sFontFamily));
        if (!attrs.sLanguage && parent->attrs->sLanguage)
            attrs.sLanguage = parent->attrs->sLanguage;
    }
    return attrs;
}

uint32_t doc_effective_alignment(const doc_state* state, const doc_node* node)
{
    for (; node; node = doc_index_get(state->index, node->parent)) {
        if (node->attrs->iAlignment ||
            (node->attrs->iFlags & XUI_DOC_ALIGNMENT_EXPLICIT_LEFT))
            return node->attrs->iAlignment;
    }
    return 0;
}

/* A table's cells cover a rectangular grid. Spans occupy following rows;
 * cells are stored once, at their upper-left position. */
static int doc_validate_table(doc_state* s, doc_node* table)
{
    uint32_t width;
    int result = doc_table_validate_grid(s, table, &width);
    if (result != XUI_OK) return result;
    if (table->column_widths) {
        unsigned column;
        if (table->column_widths->size != (uint64_t)width * sizeof(float)) return XUI_DOC_ERROR_SCHEMA;
        for (column = 0; column < width; column++) {
            float value;
            memcpy(&value, table->column_widths->data + column * sizeof(float), sizeof(value));
            if (!isfinite(value) || value < 0 || value > 1000000) return XUI_DOC_ERROR_SCHEMA;
        }
    }
    return XUI_OK;
}
static int doc_validate_tree(doc_state* s, uint64_t id, uint64_t parent,
    unsigned depth, uint64_t* count, uint64_t* visited)
{
    doc_node* n = doc_index_get(s->index, id);
    uint64_t i;
    int result;
    if (++*count > s->node_count || depth > DOC_MAX_DEPTH) return XUI_DOC_ERROR_SCHEMA;
    visited[*count - 1] = id;
    if (!n || n->parent != parent || !doc_schema_attrs(n->kind, n->attrs) ||
        (!doc_text_kind(n->kind) && n->text) ||
        ((n->link_target || n->link_title) &&
            (n->kind != XUI_DOC_IMAGE || !(n->attrs->iMarks & XUI_DOC_LINK))) ||
        (n->kind != XUI_DOC_TABLE && n->column_widths) ||
        (n->kind == XUI_DOC_EXTENSION ?
            (!n->extension_version || ((n->extension_payload || n->extension_required) &&
                (!n->info || !n->info->size))) :
            (n->extension_payload || n->extension_version || n->extension_required)))
        return XUI_DOC_ERROR_SCHEMA;
    if (n->kind == XUI_DOC_TABLE && (result = doc_validate_table(s, n)) != XUI_OK) return result;
    for (i = 0; i < doc_seq_size(n->children); i++) {
        uint64_t child_id = doc_seq_get_id(n->children, i);
        doc_node* child = doc_index_get(s->index, child_id);
        if (!child || !doc_schema_child(n->kind, child->kind)) return XUI_DOC_ERROR_SCHEMA;
        result = doc_validate_tree(s, child_id, id, depth + 1, count, visited);
        if (result != XUI_OK) return result;
    }
    return XUI_OK;
}
static int doc_schema_id_order(const void* a, const void* b)
{
    uint64_t x = *(const uint64_t*)a, y = *(const uint64_t*)b; return x < y ? -1 : x != y;
}
int doc_schema_validate(doc_state* s)
{
    uint64_t count = 0, i, *visited;
    doc_node* root = doc_index_get(s->index, DOC_ROOT);
    int result;
    if (!root || root->kind != XUI_DOC_ROOT) return XUI_DOC_ERROR_SCHEMA;
    if (s->node_count > SIZE_MAX / sizeof(*visited)) return XUI_DOC_ERROR_LIMIT;
    visited = doc_alloc(s->allocator, (size_t)s->node_count * sizeof(*visited));
    if (!visited) return XUI_ERROR_OUT_OF_MEMORY;
    result = doc_validate_tree(s, DOC_ROOT, 0, 1, &count, visited);
    if (result == XUI_OK && count != s->node_count) result = XUI_DOC_ERROR_SCHEMA;
    if (result == XUI_OK) {
        qsort(visited, (size_t)count, sizeof(*visited), doc_schema_id_order);
        for (i = 1; i < count; i++) if (visited[i] == visited[i - 1]) { result = XUI_DOC_ERROR_SCHEMA; break; }
    }
    doc_free(visited); return result;
}
int doc_schema_validate_transaction(xui_document_transaction t)
{
    uint64_t i, last_table = 0;
    if (t->draft->profile == XUI_DOCUMENT_MARKDOWN) return XUI_OK;
    /* Only row/cell membership and cell spans affect the grid. A move
     * records both parents. Editing the contents of a cell touches neither. */
    for (i = 0; i < t->count; i++) {
        const xui_doc_operation_t* op = &t->ops[i];
        uint64_t parent = op->iParentId;
        if (op->iFlags & XUI_DOC_CHANGE_STYLE) {
            doc_node* cell = doc_index_get(t->draft->index, op->iNodeId);
            if (!cell || cell->kind != XUI_DOC_CELL) continue;
            doc_node* before = doc_index_get(t->base->index, cell->id);
            if (before && cell->attrs->iRowSpan == before->attrs->iRowSpan &&
                cell->attrs->iColumnSpan == before->attrs->iColumnSpan) continue;
            parent = cell->parent;
        } else if (!(op->iFlags & XUI_DOC_CHANGE_STRUCTURE)) continue;
        /* Like the moved node itself, its destination is checked first. */
        unsigned parents = op->iKind == XUI_DOC_OP_MOVE ? 2 : 1;
        for (; parents; parents--) {
            doc_node* n = doc_index_get(t->draft->index, parents == 2 ? op->iOtherNodeId : parent);
            if (n && n->kind == XUI_DOC_ROW) n = doc_index_get(t->draft->index, n->parent);
            if (!n || n->kind != XUI_DOC_TABLE || last_table == n->id) continue;
            last_table = n->id;
            int result = doc_validate_table(t->draft, n);
            if (result != XUI_OK) return result;
        }
    }
    return XUI_OK;
}
int doc_schema_depth(doc_state* s, uint64_t id, unsigned depth)
{
    doc_node* n = doc_index_get(s->index, id);
    uint64_t i;
    if (!n || depth > DOC_MAX_DEPTH) return XUI_DOC_ERROR_LIMIT;
    for (i = 0; i < doc_seq_size(n->children); i++) {
        int result = doc_schema_depth(s, doc_seq_get_id(n->children, i), depth + 1);
        if (result != XUI_OK) return result;
    }
    return XUI_OK;
}

#endif
