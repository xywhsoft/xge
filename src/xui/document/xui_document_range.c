#include "xui_config.h"
#if XUI_ENABLE_DOCUMENT
#include "xui_document_internal.h"
#include <math.h>

typedef struct doc_mark_target { uint64_t id, start, end; } doc_mark_target;
typedef struct doc_mark_collect {
    doc_mark_target* targets;
    uint64_t count, capacity;
    int links;
    /* Readers fold each leaf in place. Only edits need stable target IDs. */
    enum { DOC_COLLECT_TARGETS, DOC_READ_MARKS, DOC_READ_STYLE_OR_LINK } mode;
    int presence_only, has_text;
    uint32_t common, any;
    doc_block_fields* blocks;
    xui_doc_text_style_query_t* style;
    xui_doc_link_info_t* link;
    const doc_node* previous;
} doc_mark_collect;

static int doc_inline_read_style_or_link(doc_mark_collect*, doc_state*, doc_node*, int empty);
static inline int doc_inline_read(doc_mark_collect* c, doc_state* state, doc_node* n, int empty)
{
    if (c->mode == DOC_READ_STYLE_OR_LINK) return doc_inline_read_style_or_link(c, state, n, empty);
    uint32_t marks = n->attrs->iMarks;
    c->any |= marks;
    c->common &= marks;
    c->has_text |= !empty;
    return c->presence_only && c->has_text ? DOC_VISIT_DONE : XUI_OK;
}

static int doc_inline_query_kind(const doc_node* node, int links)
{
    return node->kind == XUI_DOC_TEXT || node->kind == XUI_DOC_SOFT_BREAK ||
        node->kind == XUI_DOC_HARD_BREAK || (links && (node->kind == XUI_DOC_IMAGE ||
        (node->kind == XUI_DOC_HTML && !(node->attrs->iFlags & XUI_DOC_BLOCK))));
}

static doc_node* doc_inline_edge(doc_state* state, uint64_t id, int last, int links)
{
    doc_node* node = doc_index_get(state->index, id);
    uint64_t count, i;
    if (!node) return NULL;
    if (doc_inline_query_kind(node, links)) return node;
    count = doc_seq_size(node->children);
    for (i = 0; i < count; i++) {
        uint64_t child = doc_seq_get_id(node->children, last ? count - i - 1 : i);
        doc_node* found = doc_inline_edge(state, child, last, links);
        if (found) return found;
    }
    return NULL;
}

static doc_node* doc_inline_at_position(doc_state* state,
    const xui_doc_position_t* position, int links)
{
    doc_node* node = doc_index_get(state->index, position->iNodeId);
    if (!node || position->iKind != XUI_DOC_POSITION_GAP) return node;
    if (doc_seq_size(node->children)) {
        uint64_t index = position->iOffset ? position->iOffset - 1 : 0;
        node = doc_inline_edge(state, doc_seq_get_id(node->children, index),
            position->iOffset != 0, links);
    }
    return node;
}

/* Only the two edge branches need child lookups. Interior subtrees are
 * wholly selected, including empty styled runs and semantic breaks. */
typedef struct doc_mark_edge {
    doc_node* path[DOC_MAX_DEPTH];
    unsigned depth;
    uint64_t offset;
} doc_mark_edge;

typedef struct doc_mark_children {
    doc_mark_collect* collect;
    doc_mark_edge *left, *right;
    uint64_t remaining;
} doc_mark_children;

static int doc_mark_visit(doc_state* s, doc_node* n, void* user)
{
    doc_mark_children* siblings = user;
    doc_mark_collect* c = siblings->collect;
    /* Only the first and last selected children inherit partial edges. */
    doc_mark_edge* left = siblings->left;
    doc_mark_edge* right = --siblings->remaining ? NULL : siblings->right;
    uint64_t start = 0, end;
    siblings->left = NULL;
    if (doc_inline_query_kind(n, c->links)) {
        if ((left && left->offset == doc_seq_size(n->text)) || (right && !right->offset)) return XUI_OK;
        if (c->mode != DOC_COLLECT_TARGETS) return doc_inline_read(c, s, n, !n->text && n->kind == XUI_DOC_TEXT);
        if (c->count == c->capacity) {
            uint64_t capacity = c->capacity ? c->capacity * 2 : 16; doc_mark_target* targets;
            if (capacity < c->capacity || capacity > SIZE_MAX / sizeof(*targets)) return XUI_DOC_ERROR_LIMIT;
            targets = doc_realloc(s->allocator, c->targets, (size_t)capacity * sizeof(*targets));
            if (!targets) return XUI_ERROR_OUT_OF_MEMORY;
            c->targets = targets; c->capacity = capacity;
        }
        c->targets[c->count++] = (doc_mark_target){n->id,
            left ? left->offset : 0, right ? right->offset : doc_seq_size(n->text)};
        return XUI_OK;
    }
    if (c->blocks && (n->kind == XUI_DOC_PARAGRAPH || n->kind == XUI_DOC_HEADING))
        doc_read_block_fields(c->blocks, s, n);
    end = doc_seq_size(n->children);
    if (!end) return XUI_OK;
    if (left) {
        if (left->depth) start = doc_child_index(n, left->path[--left->depth]->id);
        else { start = left->offset; left = NULL; }
    }
    if (right) {
        if (right->depth) end = doc_child_index(n, right->path[--right->depth]->id) + 1;
        else { end = right->offset; right = NULL; }
    }
    doc_mark_children children = {c, left, right, end - start};
    return doc_visit_children(s, n->children, start, end, doc_mark_visit, &children);
}

static int doc_collect_marks(doc_state* s, const xui_doc_range_t* range, int order, doc_mark_collect* c)
{
    const xui_doc_position_t* first = order < 0 ? &range->tAnchor : &range->tCaret;
    const xui_doc_position_t* last = order < 0 ? &range->tCaret : &range->tAnchor;
    doc_mark_edge left, right;
    doc_node* a = doc_index_get(s->index, first->iNodeId);
    doc_node* b = doc_index_get(s->index, last->iNodeId);
    if (first->iKind == XUI_DOC_POSITION_SOURCE) return XUI_DOC_ERROR_DOMAIN;
    /* A gap span in one container or a range between text leaves visits
     * exactly the selected paragraphs. Other endpoints need block resolution. */
    if (a != b && c->blocks && (!a || !b || a->kind != XUI_DOC_TEXT || b->kind != XUI_DOC_TEXT))
        c->blocks = NULL;
    left.offset = first->iOffset; right.offset = last->iOffset;
    left.depth = right.depth = 0;
    if (a != b) {
        for (; a && left.depth < DOC_MAX_DEPTH; a = doc_index_get(s->index, a->parent))
            left.path[left.depth++] = a;
        for (; b && right.depth < DOC_MAX_DEPTH; b = doc_index_get(s->index, b->parent))
            right.path[right.depth++] = b;
        a = NULL;
        while (left.depth && right.depth && left.path[left.depth - 1] == right.path[right.depth - 1]) {
            a = left.path[--left.depth]; right.depth--;
        }
    }
    if (!a) return XUI_DOC_ERROR_SCHEMA;
    doc_mark_children root = {c, &left, &right, 1};
    int result = doc_mark_visit(s, a, &root);
    return result == DOC_VISIT_DONE ? XUI_OK : result;
}
int doc_marks_range(xui_document_transaction t, const xui_doc_range_t* range, uint32_t set, uint32_t clear)
{
    doc_mark_collect c = {0}; xui_doc_range_t part = *range;
    uint64_t i; int order, result;
    result = doc_position_compare(t->draft, &range->tAnchor, &range->tCaret, &order);
    if (result != XUI_OK) return doc_txn_fail(t, result);
    result = doc_collect_marks(t->draft, range, order, &c);
    part.tAnchor.iKind = part.tCaret.iKind = XUI_DOC_POSITION_TEXT;
    for (i = c.count; i > 0 && result == XUI_OK; i--) {
        doc_mark_target* target = &c.targets[i - 1];
        doc_node* node = doc_index_get(t->draft->index, target->id);
        if (node->kind != XUI_DOC_TEXT) {
            xui_doc_attributes_t attrs = *node->attrs;
            attrs.iMarks = (attrs.iMarks | set) & ~clear;
            result = xuiDocumentTxnSetAttributes(t, target->id, &attrs);
            continue;
        }
        part.tAnchor.iNodeId = part.tCaret.iNodeId = target->id;
        part.tAnchor.iOffset = target->start; part.tCaret.iOffset = target->end;
        result = xuiDocumentTxnSetMarks(t, &part, set, clear);
        if (result != XUI_OK) break;
    }
    doc_free(c.targets); return result == XUI_OK ? result : doc_txn_fail(t, result);
}
/* Use the same semantic collection as SetLink and QueryLink. Container GAP
 * endpoints need the selected inline atoms' sources, not the next sibling's
 * syntax or the whole paragraph's approximate source position. */
int doc_link_source_targets(doc_state* state, const xui_doc_range_t* range,
    doc_link_source_target** out, uint64_t* count)
{
    doc_mark_collect c = {0}; doc_link_source_target* targets = NULL;
    uint64_t i, used = 0; int order, result;
    *out = NULL; *count = 0;
    result = doc_position_compare(state, &range->tAnchor, &range->tCaret, &order);
    if (result != XUI_OK || !order) return XUI_ERROR_NOT_FOUND;
    c.links = 1; result = doc_collect_marks(state, range, order, &c);
    if (result != XUI_OK) goto done;
    if (!c.count) { result = XUI_ERROR_NOT_FOUND; goto done; }
    /* Unlinked content requires structural wrapping, so field-only edits are
     * not a complete representation of that semantic selection. */
    for (i = 0; i < c.count; i++) {
        doc_node* node = doc_index_get(state->index, c.targets[i].id);
        if (node->kind == XUI_DOC_TEXT && c.targets[i].start == c.targets[i].end) continue;
        if (!(node->attrs->iMarks & XUI_DOC_LINK)) { result = XUI_ERROR_NOT_FOUND; goto done; }
    }
    if (c.count > SIZE_MAX / sizeof(*targets)) { result = XUI_DOC_ERROR_LIMIT; goto done; }
    targets = doc_alloc(state->allocator, (size_t)c.count * sizeof(*targets));
    if (!targets) { result = XUI_ERROR_OUT_OF_MEMORY; goto done; }
    for (i = 0; i < c.count && result == XUI_OK; i++) {
        const doc_mark_target* target = &c.targets[i]; doc_node* node = doc_index_get(state->index, target->id);
        doc_node_source_range source; uint64_t a, b; int quality;
        doc_node_source_range_get(state, node, &source); a = source.source_start; b = source.source_end;
        if (node->kind == XUI_DOC_TEXT) {
            if (target->start == target->end) continue;
            if (doc_source_map_text(state, node, target->start, XUI_DOC_AFTER, &a, &quality) != XUI_OK ||
                doc_source_map_text(state, node, target->end, XUI_DOC_BEFORE, &b, &quality) != XUI_OK) {
                result = XUI_ERROR_NOT_FOUND; break;
            }
        } else if (a == DOC_NONE || b == DOC_NONE) { a = source.syntax_start; b = source.syntax_end; }
        if (a == DOC_NONE || b == DOC_NONE || a > b) { result = XUI_ERROR_NOT_FOUND; break; }
        targets[used++] = (doc_link_source_target){node->id, a, b,
            doc_string(node->kind == XUI_DOC_IMAGE ? node->link_target : node->resource),
            doc_string(node->kind == XUI_DOC_IMAGE ? node->link_title : node->title)};
    }
    if (result == XUI_OK && !used) result = XUI_ERROR_NOT_FOUND;
    if (result == XUI_OK) { *out = targets; *count = used; targets = NULL; }
done:
    doc_free(c.targets); doc_free(targets); return result;
}
static int doc_link_range_apply(xui_document_transaction t, const xui_doc_range_t* range,
    const char* uri, const char* title)
{
    doc_mark_collect c = {0}; uint64_t i; int order, result;
    c.links = 1;
    result = doc_position_compare(t->draft, &range->tAnchor, &range->tCaret, &order);
    if (result != XUI_OK) return doc_txn_fail(t, result);
    if (!order) return doc_txn_fail(t, XUI_ERROR_UNSUPPORTED);
    result = doc_collect_marks(t->draft, range, order, &c);
    if (result == XUI_OK && !c.count) result = XUI_ERROR_UNSUPPORTED;
    /* Work right-to-left so splitting a run cannot invalidate the remaining
     * target IDs or offsets. All edits stay in the transaction draft. */
    for (i = c.count; i && result == XUI_OK; i--) {
        doc_mark_target* target = &c.targets[i - 1];
        doc_node* node = doc_index_get(t->draft->index, target->id);
        xui_doc_attributes_t attrs;
        uint64_t id = target->id, tail = 0, length;
        if (!node) { result = XUI_ERROR_NOT_FOUND; break; }
        if (node->kind == XUI_DOC_TEXT) {
            length = doc_seq_size(node->text);
            if (target->start > target->end || target->end > length ||
                !doc_seq_boundary(node->text, target->start) || !doc_seq_boundary(node->text, target->end)) {
                result = XUI_DOC_ERROR_UTF8; break;
            }
            if (target->start == target->end ||
                (!!(node->attrs->iMarks & XUI_DOC_LINK) == !!*uri &&
                 !strcmp(doc_string(node->resource), uri) &&
                 !strcmp(doc_string(node->title), *uri ? title : ""))) continue;
            if (target->end < length) result = doc_split_text(t, id, target->end, &tail);
            if (result == XUI_OK && target->start) {
                result = doc_split_text(t, id, target->start, &tail);
                if (result == XUI_OK) id = tail;
            }
        } else if (node->kind == XUI_DOC_IMAGE || node->kind == XUI_DOC_HTML) {
            /* Objects participate as complete inline atoms. Their payload is
             * never split merely to attach a surrounding hyperlink. */
            if (target->start || target->end != doc_seq_size(node->text))
                result = XUI_ERROR_UNSUPPORTED;
            else if (!!(node->attrs->iMarks & XUI_DOC_LINK) == !!*uri &&
                !strcmp(doc_string(node->kind == XUI_DOC_IMAGE ? node->link_target : node->resource), uri) &&
                !strcmp(doc_string(node->kind == XUI_DOC_IMAGE ? node->link_title : node->title), *uri ? title : ""))
                continue;
        } else if (node->kind != XUI_DOC_SOFT_BREAK && node->kind != XUI_DOC_HARD_BREAK) {
            result = XUI_ERROR_UNSUPPORTED;
        }
        if (result != XUI_OK) break;
        node = doc_index_get(t->draft->index, id);
        attrs = *node->attrs;
        if (*uri) attrs.iMarks |= XUI_DOC_LINK;
        else attrs.iMarks &= ~XUI_DOC_LINK;
        result = xuiDocumentTxnSetAttributes(t, id, &attrs);
        if (result == XUI_OK) {
            node = doc_index_get(t->draft->index, id);
            if (node->kind == XUI_DOC_IMAGE) {
                xui_doc_image_desc_t image = {0};
                image.sLinkTarget = uri; image.sLinkTitle = *uri ? title : "";
                result = doc_image_link_set(t, id, &image);
            } else result = xuiDocumentTxnSetResource(t, id, *uri ? uri : "",
                doc_string(node->info), *uri ? title : "");
        }
    }
    doc_free(c.targets);
    return result == XUI_OK ? result : doc_txn_fail(t, result);
}
XUI_API int xuiDocumentTxnSetLink(xui_document_transaction t, const xui_doc_range_t* range,
    const char* uri, const char* title)
{
    doc_blob *uri_copy = NULL, *title_copy = NULL;
    int result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (result != XUI_OK) return result;
    if (!range || range->tAnchor.iSize != sizeof(range->tAnchor) ||
        range->tCaret.iSize != sizeof(range->tCaret) ||
        range->tAnchor.iDocumentId != t->document->identity ||
        range->tCaret.iDocumentId != t->document->identity ||
        range->tAnchor.iRevision != t->base_revision ||
        range->tCaret.iRevision != t->base_revision)
        return doc_txn_fail(t, XUI_DOC_ERROR_STALE);
    if (range->tAnchor.iKind == XUI_DOC_POSITION_SOURCE ||
        range->tCaret.iKind == XUI_DOC_POSITION_SOURCE)
        return doc_txn_fail(t, XUI_DOC_ERROR_DOMAIN);
    if (!uri) uri = "";
    if (!title) title = "";
    if ((!*uri && *title) || !doc_utf8(uri, strlen(uri)) || !doc_utf8(title, strlen(title)))
        return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    /* The arguments may point into a retained node. Splitting that node can
     * release its last resource blob before every selected run is updated. */
    if (*uri && !(uri_copy = doc_blob_new(t->draft->allocator, uri, strlen(uri))))
        return doc_txn_fail(t, XUI_ERROR_OUT_OF_MEMORY);
    if (*title && !(title_copy = doc_blob_new(t->draft->allocator, title, strlen(title)))) {
        doc_blob_release(uri_copy); return doc_txn_fail(t, XUI_ERROR_OUT_OF_MEMORY);
    }
    uri = doc_string(uri_copy); title = doc_string(title_copy);
    if (t->draft->profile == XUI_DOCUMENT_MARKDOWN && !t->parsing)
        result = doc_markdown_link(t, range, uri, title);
    else result = doc_link_range_apply(t, range, uri, title);
    doc_blob_release(uri_copy); doc_blob_release(title_copy);
    return result;
}
XUI_API int xuiDocumentTxnInsertLink(xui_document_transaction t, const xui_doc_range_t* range,
    const char* label, uint64_t label_bytes, const char* uri, const char* title, xui_doc_position_t* caret)
{
    doc_blob *label_copy = NULL, *uri_copy = NULL, *title_copy = NULL;
    doc_state* before_link = NULL; xui_doc_position_t end, mapped;
    xui_doc_range_t inserted; uint64_t first_op; int mapping, result;
    struct xui_doc_change_set_t changes = {0};
    result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (result != XUI_OK) return result;
    if (!range || !caret || !label || !label_bytes || !uri || !*uri ||
        label_bytes >= SIZE_MAX || !doc_utf8(label, label_bytes) ||
        memchr(label, '\n', (size_t)label_bytes) || memchr(label, '\r', (size_t)label_bytes) ||
        !doc_utf8(uri, strlen(uri)) || (title && !doc_utf8(title, strlen(title))))
        return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    if (!(label_copy = doc_blob_new(t->draft->allocator, label, label_bytes)) ||
        !(uri_copy = doc_blob_new(t->draft->allocator, uri, strlen(uri))) ||
        (title && *title && !(title_copy = doc_blob_new(t->draft->allocator, title, strlen(title))))) {
        result = XUI_ERROR_OUT_OF_MEMORY; goto done;
    }
    result = xuiDocumentTxnReplaceRange(t, range, doc_string(label_copy), label_bytes, &end);
    if (result != XUI_OK) goto done;
    if (end.iKind != XUI_DOC_POSITION_TEXT || end.iOffset < label_bytes) {
        result = XUI_DOC_ERROR_UNREPRESENTABLE; goto done;
    }
    inserted.tAnchor = inserted.tCaret = end;
    inserted.tAnchor.iOffset -= label_bytes;
    if (!doc_position_valid(t->draft, &inserted.tAnchor)) {
        result = XUI_DOC_ERROR_UNREPRESENTABLE; goto done;
    }
    before_link = doc_state_clone(t->draft);
    if (!before_link) { result = XUI_ERROR_OUT_OF_MEMORY; goto done; }
    first_op = t->count;
    result = xuiDocumentTxnSetLink(t, &inserted, doc_string(uri_copy), doc_string(title_copy));
    if (result != XUI_OK) goto done;
    changes.before = before_link; changes.after = t->draft;
    changes.identity = t->document->identity;
    changes.before_revision = changes.after_revision = t->base_revision;
    changes.domain = XUI_DOC_SEMANTIC; changes.ops = t->ops + first_op; changes.count = t->count - first_op;
    result = xuiDocumentMapPosition(&changes, &end, &mapped, &mapping);
    if (result == XUI_OK && (!doc_position_valid(t->draft, &mapped) || mapping == XUI_DOC_MAP_DELETED))
        result = XUI_DOC_ERROR_UNREPRESENTABLE;
    if (result == XUI_OK) *caret = mapped;
done:
    doc_state_release(before_link);
    doc_blob_release(label_copy); doc_blob_release(uri_copy); doc_blob_release(title_copy);
    return result == XUI_OK ? result : doc_txn_fail(t, result);
}
static int doc_read_range(xui_document_snapshot snapshot, const xui_doc_range_t* range,
    const int* known_order, doc_mark_collect* c)
{
    int order;
    if (known_order) order = *known_order;
    else {
        int result = xuiDocumentSnapshotComparePositions(snapshot, &range->tAnchor, &range->tCaret, &order);
        if (result != XUI_OK) return result;
    }
    if (range->tAnchor.iKind == XUI_DOC_POSITION_SOURCE) return XUI_DOC_ERROR_DOMAIN;
    c->links = c->link != NULL;
    c->mode = c->style || c->link ? DOC_READ_STYLE_OR_LINK : DOC_READ_MARKS;
    if (!order) {
        doc_node* n = doc_inline_at_position(snapshot->state, &range->tCaret, c->links);
        if (n && doc_inline_query_kind(n, c->links)) doc_inline_read(c, snapshot->state, n, 0);
        return XUI_OK;
    }
    return doc_collect_marks(snapshot->state, range, order, c);
}
int doc_query_marks(xui_document_snapshot snapshot, const xui_doc_range_t* range,
    const int* known_order, uint32_t* common, uint32_t* mixed, int* has_text, doc_block_fields* blocks)
{
    doc_mark_collect c = {.presence_only = !common, .common = UINT32_MAX};
    if (blocks && snapshot->state->profile == XUI_DOCUMENT_RICH) c.blocks = blocks;
    int result = doc_read_range(snapshot, range, known_order, &c);
    /* An empty range leaves any at zero, so neither result has set bits. */
    if (common) { *common = c.any & c.common; *mixed = c.any & ~c.common; }
    if (has_text) *has_text = c.has_text;
    return result;
}
XUI_API int xuiDocumentSnapshotQueryMarks(xui_document_snapshot snapshot, const xui_doc_range_t* range, uint32_t* common, uint32_t* mixed)
{
    if (!snapshot || !range || !common || !mixed) return XUI_ERROR_INVALID_ARGUMENT;
    return doc_query_marks(snapshot, range, NULL, common, mixed, NULL, NULL);
}
XUI_API int xuiDocumentSnapshotQueryLink(xui_document_snapshot snapshot, const xui_doc_range_t* range,
    xui_doc_link_info_t* out)
{
    doc_mark_collect c = {.link = out};
    if (!snapshot || !range || !out || out->iSize != sizeof(*out)) return XUI_ERROR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out)); out->iSize = sizeof(*out);
    return doc_read_range(snapshot, range, NULL, &c);
}
enum {
    DOC_TEXT_STYLE_FIELDS = XUI_DOC_TEXT_STYLE_COLOR | XUI_DOC_TEXT_STYLE_BACKGROUND |
        XUI_DOC_TEXT_STYLE_FONT_SIZE | XUI_DOC_TEXT_STYLE_FONT_FAMILY | XUI_DOC_TEXT_STYLE_LANGUAGE
};
int doc_text_style_valid(uint32_t fields, const xui_doc_text_style_t* style)
{
    if (!style || style->iSize != sizeof(*style) || !fields || (fields & ~DOC_TEXT_STYLE_FIELDS)) return 0;
    if (style->iExplicitFields & fields &
        ~(XUI_DOC_TEXT_STYLE_COLOR | XUI_DOC_TEXT_STYLE_BACKGROUND)) return 0;
    if (style->iCurrentColorFields &
        ~(fields & (XUI_DOC_TEXT_STYLE_COLOR | XUI_DOC_TEXT_STYLE_BACKGROUND))) return 0;
    if (style->iCurrentColorFields & style->iExplicitFields) return 0;
    if ((style->iCurrentColorFields & XUI_DOC_TEXT_STYLE_COLOR) && style->iTextColor) return 0;
    if ((style->iCurrentColorFields & XUI_DOC_TEXT_STYLE_BACKGROUND) && style->iBackgroundColor) return 0;
    if (fields & XUI_DOC_TEXT_STYLE_FONT_SIZE && (!isfinite(style->fFontSize) ||
        style->fFontSize < 0 || style->fFontSize > DOC_MAX_LAYOUT_VALUE)) return 0;
    if (fields & XUI_DOC_TEXT_STYLE_FONT_FAMILY) {
        const char* end = memchr(style->sFontFamily, 0, sizeof(style->sFontFamily));
        if (!end || !doc_utf8(style->sFontFamily, (uint64_t)(end - style->sFontFamily))) return 0;
    }
    if (fields & XUI_DOC_TEXT_STYLE_LANGUAGE &&
        (!memchr(style->sLanguage, 0, sizeof(style->sLanguage)) ||
         !doc_language_valid(style->sLanguage))) return 0;
    return 1;
}
static void doc_text_style_apply(xui_doc_attributes_t* attrs, uint32_t fields,
    const xui_doc_text_style_t* style)
{
    if (fields & XUI_DOC_TEXT_STYLE_COLOR) {
        attrs->iTextColor = style->iTextColor;
        attrs->iFlags &= ~(XUI_DOC_TEXT_COLOR_EXPLICIT_ZERO | XUI_DOC_TEXT_COLOR_CURRENT);
        if (style->iCurrentColorFields & XUI_DOC_TEXT_STYLE_COLOR)
            attrs->iFlags |= XUI_DOC_TEXT_COLOR_CURRENT;
        if (!style->iTextColor && (style->iExplicitFields & XUI_DOC_TEXT_STYLE_COLOR))
            attrs->iFlags |= XUI_DOC_TEXT_COLOR_EXPLICIT_ZERO;
    }
    if (fields & XUI_DOC_TEXT_STYLE_BACKGROUND) {
        attrs->iBackgroundColor = style->iBackgroundColor;
        attrs->iFlags &= ~(XUI_DOC_BACKGROUND_COLOR_EXPLICIT_ZERO |
            XUI_DOC_BACKGROUND_COLOR_CURRENT);
        if (style->iCurrentColorFields & XUI_DOC_TEXT_STYLE_BACKGROUND)
            attrs->iFlags |= XUI_DOC_BACKGROUND_COLOR_CURRENT;
        if (!style->iBackgroundColor &&
            (style->iExplicitFields & XUI_DOC_TEXT_STYLE_BACKGROUND))
            attrs->iFlags |= XUI_DOC_BACKGROUND_COLOR_EXPLICIT_ZERO;
    }
    if (fields & XUI_DOC_TEXT_STYLE_FONT_SIZE) attrs->fFontSize = style->fFontSize;
    if (fields & XUI_DOC_TEXT_STYLE_LANGUAGE)
        attrs->sLanguage = style->sLanguage[0] ? style->sLanguage : NULL;
    if (fields & XUI_DOC_TEXT_STYLE_FONT_FAMILY) {
        size_t bytes = strlen(style->sFontFamily);
        memset(attrs->sFontFamily, 0, sizeof(attrs->sFontFamily));
        memcpy(attrs->sFontFamily, style->sFontFamily, bytes);
    }
}
static int doc_read_text_style(doc_mark_collect* c, doc_state* state, const doc_node* n)
{
    /* Siblings with identical local attributes inherit the same style. */
    if (c->previous && c->previous->parent == n->parent && c->previous->attrs == n->attrs)
        return XUI_OK;
    c->previous = n;
    xui_doc_attributes_t attrs = doc_effective_text_attrs(state, n);
    xui_doc_text_style_query_t* q = c->style;
    xui_doc_text_style_t* first = &q->tStyle;
    uint32_t current = 0, literal = 0;
    if (attrs.iFlags & XUI_DOC_TEXT_COLOR_CURRENT) {
        current |= XUI_DOC_TEXT_STYLE_COLOR;
        attrs.iTextColor = 0;
    } else if (doc_text_color_set(&attrs)) literal |= XUI_DOC_TEXT_STYLE_COLOR;
    if (attrs.iFlags & XUI_DOC_BACKGROUND_COLOR_CURRENT) {
        current |= XUI_DOC_TEXT_STYLE_BACKGROUND;
        attrs.iBackgroundColor = 0;
    } else if (doc_background_color_set(&attrs)) literal |= XUI_DOC_TEXT_STYLE_BACKGROUND;
    if (!q->bHasText) {
        q->bHasText = 1;
        first->iCurrentColorFields = current;
        first->iExplicitFields = literal;
        first->iTextColor = attrs.iTextColor;
        first->iBackgroundColor = attrs.iBackgroundColor;
        first->fFontSize = attrs.fFontSize;
        strcpy(first->sFontFamily, attrs.sFontFamily);
        strcpy(first->sLanguage, doc_language(attrs.sLanguage));
        return XUI_OK;
    }
    uint32_t mixed = q->iMixedFields | (first->iCurrentColorFields ^ current) |
        (first->iExplicitFields ^ literal);
    if (first->iTextColor != attrs.iTextColor) mixed |= XUI_DOC_TEXT_STYLE_COLOR;
    if (first->iBackgroundColor != attrs.iBackgroundColor) mixed |= XUI_DOC_TEXT_STYLE_BACKGROUND;
    if (first->fFontSize != attrs.fFontSize) mixed |= XUI_DOC_TEXT_STYLE_FONT_SIZE;
    if (strcmp(first->sFontFamily, attrs.sFontFamily)) mixed |= XUI_DOC_TEXT_STYLE_FONT_FAMILY;
    if (!doc_language_equal(first->sLanguage, attrs.sLanguage)) mixed |= XUI_DOC_TEXT_STYLE_LANGUAGE;
    q->iMixedFields = mixed;
    return mixed == DOC_TEXT_STYLE_FIELDS ? DOC_VISIT_DONE : XUI_OK;
}
XUI_API int xuiDocumentTxnSetTextStyle(xui_document_transaction t, const xui_doc_range_t* range,
    uint32_t fields, const xui_doc_text_style_t* style)
{
    doc_mark_collect c = {0}; xui_doc_text_style_t value = {0};
    uint64_t i; int order, result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (result != XUI_OK) return result;
    if (!doc_text_style_valid(fields, style)) return doc_txn_fail(t, XUI_ERROR_INVALID_ARGUMENT);
    if (!range || range->tAnchor.iSize != sizeof(range->tAnchor) ||
        range->tCaret.iSize != sizeof(range->tCaret) ||
        range->tAnchor.iDocumentId != t->document->identity ||
        range->tCaret.iDocumentId != t->document->identity ||
        range->tAnchor.iRevision != t->base_revision ||
        range->tCaret.iRevision != t->base_revision)
        return doc_txn_fail(t, XUI_DOC_ERROR_STALE);
    if (range->tAnchor.iKind == XUI_DOC_POSITION_SOURCE ||
        range->tCaret.iKind == XUI_DOC_POSITION_SOURCE)
        return doc_txn_fail(t, XUI_DOC_ERROR_DOMAIN);
    result = doc_position_compare(t->draft, &range->tAnchor, &range->tCaret, &order);
    if (result != XUI_OK) return doc_txn_fail(t, result);
    if (!order) return doc_txn_fail(t, XUI_ERROR_UNSUPPORTED);
    if (t->draft->profile == XUI_DOCUMENT_MARKDOWN && !t->parsing)
        return doc_txn_fail(t, XUI_DOC_ERROR_UNREPRESENTABLE);
    /* Read only selected fields: callers need not initialize unrelated ones,
     * and the input may be borrowed from a node that is about to split. */
    value.iSize = sizeof(value);
    value.iExplicitFields = style->iExplicitFields & fields;
    value.iCurrentColorFields = style->iCurrentColorFields & fields;
    if (fields & XUI_DOC_TEXT_STYLE_COLOR) value.iTextColor = style->iTextColor;
    if (fields & XUI_DOC_TEXT_STYLE_BACKGROUND) value.iBackgroundColor = style->iBackgroundColor;
    if (fields & XUI_DOC_TEXT_STYLE_FONT_SIZE) value.fFontSize = style->fFontSize;
    if (fields & XUI_DOC_TEXT_STYLE_FONT_FAMILY)
        memcpy(value.sFontFamily, style->sFontFamily, strlen(style->sFontFamily) + 1);
    if (fields & XUI_DOC_TEXT_STYLE_LANGUAGE)
        strcpy(value.sLanguage, style->sLanguage);
    result = doc_collect_marks(t->draft, range, order, &c);
    if (result == XUI_OK && !c.count) result = XUI_ERROR_UNSUPPORTED;
    for (i = c.count; i && result == XUI_OK; i--) {
        doc_mark_target* target = &c.targets[i - 1];
        doc_node* node = doc_index_get(t->draft->index, target->id);
        xui_doc_attributes_t attrs;
        uint64_t id = target->id, tail = 0, length;
        if (!node) { result = XUI_ERROR_NOT_FOUND; break; }
        attrs = *node->attrs; doc_text_style_apply(&attrs, fields, &value);
        if (!doc_schema_attrs(node->kind, &attrs)) { result = XUI_DOC_ERROR_SCHEMA; break; }
        if (doc_attributes_equal(&attrs, node->attrs)) continue;
        if (node->kind == XUI_DOC_TEXT) {
            length = doc_seq_size(node->text);
            if (target->start > target->end || target->end > length ||
                !doc_seq_boundary(node->text, target->start) ||
                !doc_seq_boundary(node->text, target->end)) { result = XUI_DOC_ERROR_UTF8; break; }
            if (target->start == target->end) continue;
            if (target->end < length) result = doc_split_text(t, id, target->end, &tail);
            if (result == XUI_OK && target->start) {
                result = doc_split_text(t, id, target->start, &tail);
                if (result == XUI_OK) id = tail;
            }
        } else if (node->kind != XUI_DOC_SOFT_BREAK && node->kind != XUI_DOC_HARD_BREAK)
            result = XUI_ERROR_UNSUPPORTED;
        if (result == XUI_OK) result = xuiDocumentTxnSetAttributes(t, id, &attrs);
    }
    doc_free(c.targets);
    return result == XUI_OK ? result : doc_txn_fail(t, result);
}

XUI_API int xuiDocumentTxnClearFormatting(xui_document_transaction t,
    const xui_doc_range_t* range)
{
    doc_mark_collect c = {0}; uint64_t i;
    int order, result = doc_txn_check(t, XUI_DOC_SEMANTIC);
    if (result != XUI_OK) return result;
    if (!range || range->tAnchor.iSize != sizeof(range->tAnchor) ||
        range->tCaret.iSize != sizeof(range->tCaret) ||
        range->tAnchor.iDocumentId != t->document->identity ||
        range->tCaret.iDocumentId != t->document->identity ||
        range->tAnchor.iRevision != t->base_revision ||
        range->tCaret.iRevision != t->base_revision)
        return doc_txn_fail(t, XUI_DOC_ERROR_STALE);
    if (range->tAnchor.iKind == XUI_DOC_POSITION_SOURCE ||
        range->tCaret.iKind == XUI_DOC_POSITION_SOURCE)
        return doc_txn_fail(t, XUI_DOC_ERROR_DOMAIN);
    result = doc_position_compare(t->draft, &range->tAnchor, &range->tCaret, &order);
    if (result != XUI_OK) return doc_txn_fail(t, result);
    if (!order) return doc_txn_fail(t, XUI_ERROR_UNSUPPORTED);
    if (t->draft->profile == XUI_DOCUMENT_MARKDOWN && !t->parsing) {
        struct xui_doc_transaction_t shadow = {0};
        result = doc_markdown_shadow_begin(t, &shadow);
        if (result != XUI_OK) return result;
        result = xuiDocumentTxnClearFormatting(&shadow, range);
        return doc_markdown_shadow_end(t, &shadow, result, NULL, NULL);
    }
    result = doc_collect_marks(t->draft, range, order, &c);
    if (result == XUI_OK && !c.count) result = XUI_ERROR_UNSUPPORTED;
    /* Work backwards: a split at the selected edge must not invalidate a
     * later target ID or offset. All mutations stay in the transaction draft. */
    for (i = c.count; i && result == XUI_OK; i--) {
        doc_mark_target* target = &c.targets[i - 1];
        doc_node* node = doc_index_get(t->draft->index, target->id);
        xui_doc_attributes_t attrs;
        uint64_t id = target->id, tail = 0, length;
        int had_link;
        if (!node) { result = XUI_ERROR_NOT_FOUND; break; }
        had_link = !!(node->attrs->iMarks & XUI_DOC_LINK) ||
            *doc_string(node->resource) || *doc_string(node->title);
        if (!node->attrs->iMarks && !doc_text_color_set(node->attrs) &&
            !(node->attrs->iFlags & XUI_DOC_TEXT_COLOR_CURRENT) &&
            !doc_background_color_set(node->attrs) && !node->attrs->fFontSize &&
            !*node->attrs->sFontFamily && !had_link) continue;
        if (node->kind == XUI_DOC_TEXT) {
            length = doc_seq_size(node->text);
            if (target->start > target->end || target->end > length ||
                !doc_seq_boundary(node->text, target->start) ||
                !doc_seq_boundary(node->text, target->end)) {
                result = XUI_DOC_ERROR_UTF8; break;
            }
            if (target->start == target->end) continue;
            if (target->end < length) result = doc_split_text(t, id, target->end, &tail);
            if (result == XUI_OK && target->start) {
                result = doc_split_text(t, id, target->start, &tail);
                if (result == XUI_OK) id = tail;
            }
        } else if (node->kind != XUI_DOC_SOFT_BREAK && node->kind != XUI_DOC_HARD_BREAK)
            result = XUI_ERROR_UNSUPPORTED;
        if (result != XUI_OK) break;
        node = doc_index_get(t->draft->index, id);
        attrs = *node->attrs;
        attrs.iMarks = 0;
        attrs.iTextColor = attrs.iBackgroundColor = 0;
        attrs.iFlags &= ~(XUI_DOC_TEXT_COLOR_EXPLICIT_ZERO |
            XUI_DOC_BACKGROUND_COLOR_EXPLICIT_ZERO |
            XUI_DOC_TEXT_COLOR_CURRENT | XUI_DOC_BACKGROUND_COLOR_CURRENT);
        attrs.fFontSize = 0; attrs.sFontFamily[0] = 0;
        if (!doc_attributes_equal(&attrs, node->attrs))
            result = xuiDocumentTxnSetAttributes(t, id, &attrs);
        if (result == XUI_OK && had_link) {
            node = doc_index_get(t->draft->index, id);
            result = xuiDocumentTxnSetResource(t, id, "", doc_string(node->info), "");
        }
    }
    doc_free(c.targets);
    return result == XUI_OK ? result : doc_txn_fail(t, result);
}
static int doc_inline_read_style_or_link(doc_mark_collect* c, doc_state* state, doc_node* n, int empty)
{
    /* Interior empty text contributes marks, but no text style or link.
     * A collapsed caret still inherits all three from its adjacent run. */
    if (empty) return XUI_OK;
    if (c->style) return doc_read_text_style(c, state, n);
    xui_doc_link_info_t* out = c->link;
    int linked = !!(n->attrs->iMarks & XUI_DOC_LINK);
    const char* uri = doc_string(n->kind == XUI_DOC_IMAGE ? n->link_target : n->resource);
    const char* title = doc_string(n->kind == XUI_DOC_IMAGE ? n->link_title : n->title);
    if (!c->count++) {
        out->bLinked = linked;
        if (linked) { out->sUri = uri; out->sTitle = title; }
    } else if (linked != out->bLinked || (linked && !out->bMixed &&
        (strcmp(uri, out->sUri) || strcmp(title, out->sTitle)))) {
        out->bMixed = 1; out->bLinked &= linked;
        out->sUri = out->sTitle = NULL;
        if (!out->bLinked) return DOC_VISIT_DONE;
    }
    return XUI_OK;
}
int doc_query_text_style(xui_document_snapshot snapshot, const xui_doc_range_t* range,
    const int* known_order, xui_doc_text_style_query_t* out)
{
    doc_mark_collect c = {.style = out};
    return doc_read_range(snapshot, range, known_order, &c);
}
XUI_API int xuiDocumentSnapshotQueryTextStyle(xui_document_snapshot snapshot, const xui_doc_range_t* range,
    xui_doc_text_style_query_t* out)
{
    if (!snapshot || !range || !out || out->iSize != sizeof(*out)) return XUI_ERROR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out)); out->iSize = sizeof(*out); out->tStyle.iSize = sizeof(out->tStyle);
    return doc_query_text_style(snapshot, range, NULL, out);
}
typedef struct doc_plain { char* text; uint64_t size, capacity; int error; } doc_plain;
static void doc_plain_append(doc_plain* b, const char* s, uint64_t size)
{
    if (b->error || !size) return;
    if (size > UINT64_MAX - b->size || size > b->capacity - b->size) { b->error = XUI_DOC_ERROR_LIMIT; return; }
    memcpy(b->text + b->size, s, (size_t)size); b->size += size;
}
static void doc_plain_node(doc_state* s, uint64_t id, doc_plain* b)
{
    doc_node* n = doc_index_get(s->index, id); uint64_t i;
    if (n->text && !b->error) {
        uint64_t size = doc_seq_size(n->text);
        if (size > b->capacity - b->size) { b->error = XUI_DOC_ERROR_LIMIT; return; }
        doc_seq_read(n->text, 0, b->text + b->size, size); b->size += size;
    }
    if (n->kind == XUI_DOC_SOFT_BREAK || n->kind == XUI_DOC_HARD_BREAK) doc_plain_append(b, "\n", 1);
    for (i = 0; i < doc_seq_size(n->children); i++) {
        if (i && n->kind == XUI_DOC_ROW) doc_plain_append(b, "\t", 1);
        doc_plain_node(s, doc_seq_get_id(n->children, i), b);
    }
    if (n->kind == XUI_DOC_PARAGRAPH || n->kind == XUI_DOC_HEADING || n->kind == XUI_DOC_CODE_BLOCK || n->kind == XUI_DOC_ROW) {
        doc_node* parent = doc_index_get(s->index, n->parent);
        if (parent && parent->kind == XUI_DOC_CELL && doc_seq_get_id(parent->children, doc_seq_size(parent->children) - 1) == id) return;
        doc_plain_append(b, "\n", 1);
    }
}
XUI_API int xuiDocumentSnapshotCopyPlainText(xui_document_snapshot s, char** out, uint64_t* bytes)
{
    doc_plain b = {0};
    if (out) *out = NULL;
    if (bytes) *bytes = 0;
    if (!s || !out || !bytes) return XUI_ERROR_INVALID_ARGUMENT;
    if (s->state->node_count > (UINT64_MAX - s->state->text_bytes - 1) / 2) return XUI_DOC_ERROR_LIMIT;
    b.capacity = s->state->text_bytes + 2 * s->state->node_count;
    if (b.capacity >= SIZE_MAX) return XUI_DOC_ERROR_LIMIT;
    b.text = xrtMalloc((size_t)b.capacity + 1); if (!b.text) return XUI_ERROR_OUT_OF_MEMORY;
    doc_plain_node(s->state, DOC_ROOT, &b);
    if (b.error) { xrtFree(b.text); return b.error; }
    b.text[b.size] = 0; *out = b.text; *bytes = b.size; return XUI_OK;
}

#endif
