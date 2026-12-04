/* Included by the Document edit adapter. This is a projection over the same
 * Document positions and changes used by the editor, not another text store. */
struct doc_accessible_text_range {
    xui_internal_accessible_text_range base;
    atomic_uint refs;
    doc_view_data* owner;
    xui_doc_range_t positions;
    int stale;
    doc_accessible_text_range* next;
};
static const xui_internal_accessible_text_ops doc_text_ops;
enum { DOC_EDITOR_TEXT_PRUNE_BUDGET = 8 };
static void doc_text_tag_positions(doc_view_data* view, xui_doc_range_t* positions)
{
    if (view->visual_input) {
        xui_doc_prepare_info_t info = {0}; info.iSize = sizeof(info);
        if (xuiDocumentPrepareGetInfo(view->visual_input, &info) == XUI_OK)
            positions->tAnchor.iInputGeneration = positions->tCaret.iInputGeneration = info.iGeneration;
    }
}
static doc_accessible_text_range* doc_text_cast(xui_internal_accessible_text_range* range)
{ return (doc_accessible_text_range*)range; }
static void doc_text_retain(xui_internal_accessible_text_range* range)
{ atomic_fetch_add(&doc_text_cast(range)->refs, 1); }
static void doc_text_release(xui_internal_accessible_text_range* range)
{
    if (atomic_fetch_sub(&doc_text_cast(range)->refs, 1) == 1) free(range);
}
/* The UI thread owns the circular queue (accessible_ranges is its tail).
 * A COM release can drop a reference on another thread, but cannot unlink. */
static doc_accessible_text_range* doc_text_first(doc_view_data* view)
{
    return view->accessible_ranges ? view->accessible_ranges->next : NULL;
}
static doc_accessible_text_range* doc_text_next(doc_view_data* view, doc_accessible_text_range* range)
{
    return range == view->accessible_ranges ? NULL : range->next;
}
static void doc_text_prune(doc_view_data* view, size_t budget)
{
    doc_accessible_text_range* tail = view->accessible_ranges;
    doc_accessible_text_range* last = tail;
    while (tail && budget) {
        doc_accessible_text_range* range = tail->next;
        int end = range == last;
        --budget;
        if (atomic_load(&range->refs) == 1) {
            if (range == tail) tail = NULL;
            else tail->next = range->next;
            range->owner = NULL;
            doc_text_release(&range->base);
        } else tail = range;
        if (end) break;
    }
    view->accessible_ranges = tail;
}
void doc_view_text_ranges_clear(doc_view_data* view)
{
    doc_accessible_text_range* range = doc_text_first(view);
    if (!range) return;
    view->accessible_ranges->next = NULL;
    view->accessible_ranges = NULL;
    while (range) {
        doc_accessible_text_range* next = range->next;
        range->owner = NULL; range->stale = 1;
        doc_text_release(&range->base); range = next;
    }
}
void doc_view_text_ranges_changed(doc_view_data* view, xui_document_change_set changes)
{
    doc_accessible_text_range* range;
    doc_text_prune(view, SIZE_MAX);
    for (range = doc_text_first(view); range; range = doc_text_next(view, range)) {
        xui_doc_range_t before = range->positions, mapped; int mapping, result = XUI_OK; unsigned i;
        if (range->stale) continue;
        /* External writes supersede accepted input. Restore its base positions
         * before applying that write; a publication maps its exact generation
         * directly through the ChangeSet, without replaying input patches. */
        for (i = 0; changes && result == XUI_OK && i < 2; i++) {
            xui_doc_position_t* p = i ? &before.tCaret : &before.tAnchor;
            if (p->iInputGeneration && p->iInputGeneration != changes->input_generation)
                result = xuiDocumentPrepareMapPosition(view->visual_input ? view->visual_input : view->input,
                    NULL, p, p, &mapping);
        }
        if (!changes || result != XUI_OK ||
            xuiDocumentMapPosition(changes, &before.tAnchor,
                &mapped.tAnchor, &mapping) != XUI_OK ||
            xuiDocumentMapPosition(changes, &before.tCaret,
                &mapped.tCaret, &mapping) != XUI_OK) range->stale = 1;
        else range->positions = mapped;
    }
}
void doc_view_text_ranges_visual(doc_view_data* view, xui_document_prepare previous,
    xui_document_prepare next)
{
    doc_accessible_text_range* range;
    doc_text_prune(view, SIZE_MAX);
    for (range = doc_text_first(view); range; range = doc_text_next(view, range)) {
        xui_doc_range_t mapped = range->positions; unsigned i; int result = XUI_OK, quality;
        if (range->stale) continue;
        for (i = 0; i < 2 && result == XUI_OK; i++) {
            xui_doc_position_t* p = i ? &mapped.tCaret : &mapped.tAnchor;
            if (p->iInputGeneration || next)
                result = xuiDocumentPrepareMapPosition(p->iInputGeneration ? previous : NULL,
                    next, p, p, &quality);
        }
        if (result == XUI_OK) range->positions = mapped;
        else range->stale = 1;
    }
}
void doc_view_text_ranges_input(doc_view_data* view, xui_document_prepare previous,
    xui_document_prepare next)
{
    doc_accessible_text_range* range;
    doc_text_prune(view, SIZE_MAX);
    for (range = doc_text_first(view); range; range = doc_text_next(view, range)) {
        xui_doc_range_t mapped = range->positions; unsigned i; int result = XUI_OK, quality;
        if (range->stale) continue;
        for (i = 0; i < 2 && result == XUI_OK; i++) {
            xui_doc_position_t* p = i ? &mapped.tCaret : &mapped.tAnchor;
            if (p->iInputGeneration) {
                result = xuiDocumentPrepareMapSourcePosition(previous, next, p, p, &quality);
            } else if (next) {
                if (p->iKind != XUI_DOC_POSITION_SOURCE) {
                    uint64_t offset;
                    result = xuiDocumentPositionToSource(view->renderer->snapshot, p, &offset, &quality);
                    if (result != XUI_OK) break;
                    p->iKind = XUI_DOC_POSITION_SOURCE; p->iNodeId = DOC_ROOT; p->iOffset = offset;
                }
                result = xuiDocumentPrepareMapSourcePosition(NULL, next, p, p, &quality);
            }
            /* Publication/external-write callbacks have already mapped and
             * cleared generation. Forgetting the input must leave them alone. */
        }
        if (result == XUI_OK) range->positions = mapped;
        else range->stale = 1;
    }
}
static int doc_text_begin(doc_accessible_text_range* range, xui_context* context, int action)
{
    doc_view_data* view = range->owner; xui_widget widget; xui_widget modal;
    *context = NULL;
    if (!view || range->stale) return XUI_DOC_ERROR_STALE;
    widget = view->widget;
    if (!xuiInternalWidgetIsValid(widget) ||
        xuiInternalContextDestroyPending(widget->pContext) || widget->pContext->bDestroying)
        return XUI_DOC_ERROR_STALE;
    if (action) {
        modal = xuiInternalInputModalRoot(widget->pContext);
        if (widget->bAccessibleActionActive || widget->bAccessibleQueryActive ||
            !xuiWidgetGetEffectiveVisible(widget) || !xuiWidgetGetEffectiveEnabled(widget) ||
            (modal && !xuiInternalInputFocusContains(modal, widget)))
            return XUI_ERROR_INVALID_STATE;
    }
    *context = widget->pContext; xuiInternalOperationEnter(*context);
    return XUI_OK;
}
static int doc_text_end(xui_context context, int result)
{
    if (context) xuiInternalOperationLeave(context);
    return result;
}
static int doc_text_project(doc_accessible_text_range* range, xui_doc_range_t* mapped,
    uint64_t* first, uint64_t* last)
{
    doc_view_data* view = range->owner; int result;
    result = doc_view_project_edit(view); if (result != XUI_OK) return result;
    *mapped = range->positions;
    if (view->visual_input) {
        int quality;
        result = xuiDocumentPrepareMapPosition(view->visual_input, view->visual_input,
            &mapped->tAnchor, &mapped->tAnchor, &quality);
        if (result == XUI_OK) result = xuiDocumentPrepareMapPosition(view->visual_input, view->visual_input,
            &mapped->tCaret, &mapped->tCaret, &quality);
        if (result != XUI_OK) return result;
        mapped->tAnchor.iInputGeneration = mapped->tCaret.iInputGeneration = 0;
    }
    result = doc_view_map_range(view, view->renderer->mode, mapped);
    if (result != XUI_OK) return result;
    result = doc_plain_project_position(&view->edit_projection, &mapped->tAnchor, first);
    if (result == XUI_OK)
        result = doc_plain_project_position(&view->edit_projection, &mapped->tCaret, last);
    if (result == XUI_OK && *first > *last) {
        uint64_t offset = *first; xui_doc_position_t position = mapped->tAnchor;
        *first = *last; *last = offset;
        mapped->tAnchor = mapped->tCaret; mapped->tCaret = position;
    }
    return result;
}
static int doc_text_new(doc_view_data* view, const xui_doc_range_t* positions,
    xui_internal_accessible_text_range** out)
{
    doc_accessible_text_range* range;
    *out = NULL;
    range = calloc(1, sizeof(*range)); if (!range) return XUI_ERROR_OUT_OF_MEMORY;
    range->base.ops = &doc_text_ops; atomic_init(&range->refs, 2);
    range->owner = view; range->positions = *positions;
    doc_text_tag_positions(view, &range->positions);
    /* Only the editor's adapter registers Undo. Advance its sweep and append
     * behind it; document edits and read-only views still sweep the whole queue. */
    doc_text_prune(view, (xuiEditGetCapabilities(view->widget) & XUI_EDIT_CAP_UNDO) ?
        DOC_EDITOR_TEXT_PRUNE_BUDGET : SIZE_MAX);
    range->next = doc_text_first(view);
    if (view->accessible_ranges) view->accessible_ranges->next = range;
    else range->next = range;
    view->accessible_ranges = range;
    *out = &range->base; return XUI_OK;
}
static int doc_text_clone(xui_internal_accessible_text_range* base,
    xui_internal_accessible_text_range** out)
{
    doc_accessible_text_range* range = doc_text_cast(base); xui_context context; int result;
    if (!out) return XUI_ERROR_INVALID_ARGUMENT;
    *out = NULL;
    result = doc_text_begin(range, &context, 0);
    if (result == XUI_OK) result = doc_text_new(range->owner, &range->positions, out);
    return doc_text_end(context, result);
}
static int doc_text_offsets(xui_internal_accessible_text_range* base,
    uint64_t* first, uint64_t* last, uint64_t* length)
{
    doc_accessible_text_range* range = doc_text_cast(base); xui_context context;
    xui_doc_range_t mapped; uint64_t a, b; int result;
    if (!first || !last || !length) return XUI_ERROR_INVALID_ARGUMENT;
    *first = *last = *length = 0;
    result = doc_text_begin(range, &context, 0);
    if (result == XUI_OK) result = doc_text_project(range, &mapped, &a, &b);
    if (result == XUI_OK) { *first = a; *last = b; *length = range->owner->edit_projection.bytes; }
    return doc_text_end(context, result);
}
static int doc_text_set_offsets(xui_internal_accessible_text_range* base, uint64_t first, uint64_t last)
{
    doc_accessible_text_range* range = doc_text_cast(base); xui_context context;
    xui_doc_range_t mapped; doc_plain_projection* projection; uint64_t a, b; int result;
    result = doc_text_begin(range, &context, 0);
    if (result == XUI_OK) result = doc_text_project(range, &mapped, &a, &b);
    if (result == XUI_OK) {
        projection = &range->owner->edit_projection;
        if (first > last || last > projection->bytes) result = XUI_ERROR_INVALID_ARGUMENT;
        else if ((first < projection->bytes && ((unsigned char)projection->text[first] & 0xc0) == 0x80) ||
            (last < projection->bytes && ((unsigned char)projection->text[last] & 0xc0) == 0x80))
            result = XUI_DOC_ERROR_UTF8;
        else {
            mapped.tAnchor = doc_plain_unproject(projection, first, 1);
            mapped.tCaret = first == last ? mapped.tAnchor : doc_plain_unproject(projection, last, 0);
            range->positions = mapped;
            doc_text_tag_positions(range->owner, &range->positions);
        }
    }
    return doc_text_end(context, result);
}
static int doc_text_get_text(xui_internal_accessible_text_range* base,
    char* buffer, uint64_t capacity, uint64_t* bytes)
{
    doc_accessible_text_range* range = doc_text_cast(base); xui_context context;
    xui_doc_range_t mapped; uint64_t first, last; int result;
    if (!bytes || (!buffer && capacity)) return XUI_ERROR_INVALID_ARGUMENT;
    *bytes = 0;
    result = doc_text_begin(range, &context, 0);
    if (result == XUI_OK) result = doc_text_project(range, &mapped, &first, &last);
    if (result == XUI_OK) {
        *bytes = last - first;
        if (buffer && capacity <= *bytes) result = XUI_ERROR_BUFFER_TOO_SMALL;
        else if (buffer) {
            memcpy(buffer, range->owner->edit_projection.text + first, (size_t)*bytes);
            buffer[*bytes] = 0;
        }
    }
    return doc_text_end(context, result);
}
/* Match the render tree: only attached, visible widgets paint, and ancestor
 * CLIP/HIDDEN overflow intersects the context viewport. Popup focus owners
 * are not rendering parents and must not become an extra clip. */
static int doc_text_visible_clip(doc_view_data* view, double* left, double* top,
    double* right, double* bottom)
{
    xui_widget widget = view->widget, parent; xui_context context = widget->pContext;
    xui_rect_t world, content;
    if (!xuiWidgetIsAttachedToContext(widget) || !xuiWidgetGetEffectiveVisible(widget) ||
        context->fViewportWidth <= 0 || context->fViewportHeight <= 0) return 0;
    world = xuiWidgetGetWorldRect(widget); content = xuiWidgetGetContentRect(widget);
    *left = fmax(0, (double)world.fX + content.fX);
    *top = fmax(0, (double)world.fY + content.fY);
    *right = fmin(context->fViewportWidth, (double)world.fX + content.fX + content.fW);
    *bottom = fmin(context->fViewportHeight, (double)world.fY + content.fY + content.fH);
    for (parent = widget->pParent; parent; parent = parent->pParent) {
        if (parent->tLayout.iOverflow == XUI_OVERFLOW_CLIP || parent->tLayout.iOverflow == XUI_OVERFLOW_HIDDEN) {
            xui_rect_t bounds = xuiWidgetGetWorldRect(parent);
            *left = fmax(*left, bounds.fX); *top = fmax(*top, bounds.fY);
            *right = fmin(*right, (double)bounds.fX + bounds.fW);
            *bottom = fmin(*bottom, (double)bounds.fY + bounds.fH);
        }
    }
    return *right > *left && *bottom > *top;
}

static int doc_text_visible_join(const doc_plain_projection* p, uint64_t end, uint64_t start)
{
    uint64_t lo = 0, hi = p->count;
    if (start <= end) return 1;
    if (p->origin.iKind == XUI_DOC_POSITION_SOURCE) {
        if (start - end == 1) return p->text[end] == '\n' || p->text[end] == '\r';
        return start - end == 2 && p->text[end] == '\r' && p->text[end + 1] == '\n';
    }
    if (start - end != 1) return 0;
    /* Structural tabs/newlines have no box. Keep one between visible
     * neighbours, but do not bridge any missing text or append a separator. */
    while (lo < hi) {
        uint64_t mid = lo + (hi - lo) / 2;
        if (p->spans[mid].start < end) lo = mid + 1;
        else hi = mid;
    }
    return lo < p->count && p->spans[lo].start == end && p->spans[lo].length == 1 && !p->spans[lo].literal;
}

static int doc_text_visible_live_edge(xui_document_renderer r, xui_doc_position_t* at,
    unsigned affinity, uint64_t* offset)
{
    int mapping, result;
    at->iAffinity = affinity;
    result = xuiDocumentPositionToSource(r->snapshot, at, offset, &mapping);
    if (result == XUI_OK && mapping == XUI_DOC_MAP_COLLAPSED) {
        /* A glyph inside an expansion still represents its indivisible
         * source token (for example, a multi-scalar character reference). */
        at->iAffinity = affinity == XUI_DOC_AFTER ? XUI_DOC_BEFORE : XUI_DOC_AFTER;
        result = xuiDocumentPositionToSource(r->snapshot, at, offset, &mapping);
    }
    return result == XUI_OK && r->input ? doc_render_live_base_to_input(r, *offset, offset) : result;
}

static int doc_text_visible(doc_view_data* view, uint64_t after, uint64_t* first, uint64_t* last)
{
    xui_widget widget = view->widget;
    uint32_t mode = view->renderer->mode;
    int source = mode == XUI_DOC_SOURCE_TEXT;
    int live = mode == XUI_DOC_LIVE_MARKDOWN;
    xui_document_prepare input = view->input;
    xui_document_renderer renderer;
    const doc_plain_projection* p = &view->edit_projection;
    double left, top, right, bottom;
    xui_rect_t world, content;
    int result = doc_view_layout(view);
    if (result != XUI_OK) return result;
    if (!xuiInternalWidgetIsValid(widget) || doc_view_get(widget) != view)
        return XUI_ERROR_INVALID_STATE;
    if (!doc_text_visible_clip(view, &left, &top, &right, &bottom)) return XUI_OK;
    renderer = view->renderer;
    if (renderer->mode != mode || view->edit_snapshot != renderer->snapshot ||
        ((source || live) && (view->input != input || renderer->input != input)))
        return XUI_ERROR_INVALID_STATE;
    world = xuiWidgetGetWorldRect(widget); content = xuiWidgetGetContentRect(widget);
    double x = (double)world.fX + content.fX - view->scroll_x;
    double y = (double)world.fY + content.fY - view->scroll_y;
    left -= x; right -= x; top = fmax(0, top - y); bottom -= y;
    if (bottom <= top) return XUI_OK;
    result = doc_render_cover_x(renderer, fmax(0, right), top, bottom - top);
    if (result != XUI_OK) return result;
    if (!xuiInternalWidgetIsValid(widget) || doc_view_get(widget) != view ||
        view->renderer != renderer || renderer->mode != mode ||
        view->edit_snapshot != renderer->snapshot ||
        ((source || live) && (view->input != input || renderer->input != input)))
        return XUI_ERROR_INVALID_STATE;

    size_t index = doc_render_block_at(renderer, top);
    /* Live blocks mix snapshot and candidate offsets; keep the viewport's
     * starting block and compare only offsets in the current projection. */
    if (after && !live) {
        size_t previous = source ? doc_render_source_at(renderer, after) :
            doc_render_find(renderer, doc_plain_unproject(p, after, 0).iNodeId);
        if (previous != SIZE_MAX && previous > index) index = previous;
    }
    for (; index < renderer->count; ++index) {
        double block_top = doc_render_height_before(renderer, index);
        if (block_top >= bottom) break;
        const doc_render_block* block = doc_render_block_at_index(renderer, index);
        int source_row = block->source_line;
        if (source_row && after >= block->source_end) continue;
        if (live && !source_row && after) {
            uint64_t end = block->source_end;
            if (input) {
                result = doc_render_live_base_to_input(renderer, end, &end);
                if (result != XUI_OK) return result;
            }
            if (after >= end) continue;
        }
        size_t i = 0, limit = block->fragment_count;
        if (block->lines_sorted && block->line_count) {
            size_t lo = 0, hi = block->line_count;
            while (lo < hi) {
                size_t mid = lo + (hi - lo) / 2;
                if (block_top + block->lines[mid].bottom <= top) lo = mid + 1;
                else hi = mid;
            }
            if (lo == block->line_count) continue;
            i = block->lines[lo].first;
            hi = block->line_count;
            while (lo < hi) {
                size_t mid = lo + (hi - lo) / 2;
                if (block_top + block->lines[mid].top < bottom) lo = mid + 1;
                else hi = mid;
            }
            if (lo) limit = block->lines[lo - 1].end;
        }
        if (source_row && after > block->source_start) {
            size_t lo = i, hi = limit;
            while (lo < hi) {
                size_t mid = lo + (hi - lo) / 2;
                if (block->fragments[mid].end <= after) lo = mid + 1;
                else hi = mid;
            }
            while (lo > i && (block->fragments[lo - 1].flags & DOC_GRAPHEME_JOIN)) lo--;
            i = lo;
        }
        /* Fragments are in document order even when bidi layout or table
         * cells make their positions non-monotonic in screen coordinates. */
        while (i < limit) {
            size_t head = i;
            double l = block->fragments[i].x, r = l + block->fragments[i].width;
            double t = block->fragments[i].y, b = t + block->fragments[i].height;
            while (++i < limit && (block->fragments[i - 1].flags & DOC_GRAPHEME_JOIN)) {
                const doc_fragment* f = &block->fragments[i];
                l = fmin(l, f->x); r = fmax(r, f->x + f->width);
                t = fmin(t, f->y); b = fmax(b, f->y + f->height);
            }
            if (r <= l || b <= t || r <= left || l >= right ||
                block_top + b <= top || block_top + t >= bottom) continue;
            const doc_fragment *begin = NULL, *end = NULL;
            for (; head < i; ++head) {
                const doc_fragment* f = &block->fragments[head];
                if (f->run >= block->run_count || f->start == f->end || !doc_text_kind(f->kind)) continue;
                if (!begin) begin = f;
                end = f;
            }
            if (!begin) continue;
            uint64_t a, z;
            if (source_row) {
                /* Source rows retain absolute offsets, including provisional input. */
                a = begin->start; z = end->end;
            } else {
                xui_doc_position_t at = p->origin;
                at.iKind = XUI_DOC_POSITION_TEXT; at.iNodeId = begin->node; at.iOffset = begin->start;
                /* Inactive Live Markdown blocks retain snapshot positions
                 * while the accessible text is the current Markdown source. */
                at.iInputGeneration = 0;
                result = live ? doc_text_visible_live_edge(renderer, &at, XUI_DOC_AFTER, &a) :
                    doc_plain_project_position(p, &at, &a);
                if (live && result == XUI_ERROR_NOT_FOUND) continue;
                if (result != XUI_OK) return result;
                at.iNodeId = end->node; at.iOffset = end->end;
                result = live ? doc_text_visible_live_edge(renderer, &at, XUI_DOC_BEFORE, &z) :
                    doc_plain_project_position(p, &at, &z);
                if (live && result == XUI_ERROR_NOT_FOUND) continue;
                if (result != XUI_OK) return result;
            }
            if (a < after) a = after;
            if (z <= a) continue;
            if (!*last) *first = a;
            else if (!doc_text_visible_join(p, *last, a)) return XUI_OK;
            if (z > *last) *last = z;
        }
    }
    return XUI_OK;
}

static int doc_text_rects(xui_internal_accessible_text_range* base,
    xui_rect_t* output, uint64_t capacity, uint64_t* total)
{
    doc_accessible_text_range* range = doc_text_cast(base); xui_context context;
    doc_view_data* view; xui_doc_range_t mapped; xui_doc_rect_t* rectangles = NULL;
    xui_rect_t world, content; uint64_t first, last, count = 0, i; int result, visible = 0;
    double clip_left = 0, clip_top = 0, clip_right = 0, clip_bottom = 0, origin_x, origin_y;
    if (!total || (capacity && !output)) return XUI_ERROR_INVALID_ARGUMENT;
    *total = 0;
    result = doc_text_begin(range, &context, 0);
    if (result != XUI_OK) return result;
    view = range->owner;
    result = doc_text_project(range, &mapped, &first, &last);
    if (result == XUI_OK) visible = doc_text_visible_clip(view, &clip_left, &clip_top, &clip_right, &clip_bottom);
    if (result == XUI_OK && visible) {
        result = doc_view_layout(view);
        if (result == XUI_OK) visible = doc_text_visible_clip(view, &clip_left, &clip_top, &clip_right, &clip_bottom);
    }
    if (result == XUI_OK && visible && first != last)
        result = xuiDocumentRendererGetRangeRects(view->renderer, &mapped, NULL, 0, &count);
    if (result == XUI_OK && count) {
        if (count > SIZE_MAX / sizeof(*rectangles)) result = XUI_DOC_ERROR_LIMIT;
        else {
            rectangles = malloc((size_t)count * sizeof(*rectangles));
            if (!rectangles) result = XUI_ERROR_OUT_OF_MEMORY;
            else result = xuiDocumentRendererGetRangeRects(view->renderer, &mapped, rectangles, count, &count);
        }
    }
    if (result == XUI_OK) {
        world = xuiWidgetGetWorldRect(view->widget); content = xuiWidgetGetContentRect(view->widget);
        origin_x = (double)world.fX + content.fX - view->scroll_x;
        origin_y = (double)world.fY + content.fY - view->scroll_y;
        for (i = 0; i < count; i++) {
            double left = fmax(clip_left, rectangles[i].x + origin_x);
            double top = fmax(clip_top, rectangles[i].y + origin_y);
            double right = fmin(clip_right, rectangles[i].x + rectangles[i].width + origin_x);
            double bottom = fmin(clip_bottom, rectangles[i].y + rectangles[i].height + origin_y);
            if (right <= left || bottom <= top) continue;
            if (*total < capacity) output[*total] = (xui_rect_t){(float)left, (float)top,
                (float)(right - left), (float)(bottom - top)};
            (*total)++;
        }
    }
    free(rectangles); return doc_text_end(context, result);
}
static int doc_text_select(xui_internal_accessible_text_range* base)
{
    doc_accessible_text_range* range = doc_text_cast(base); xui_context context;
    xui_doc_range_t mapped; uint64_t first, last; int result;
    result = doc_text_begin(range, &context, 1);
    if (result == XUI_OK && range->owner->desc.bDisableSelection) result = XUI_ERROR_UNSUPPORTED;
    if (result == XUI_OK) result = doc_text_project(range, &mapped, &first, &last);
    if (result == XUI_OK) result = xuiDocumentViewSetSelection(range->owner->widget, &mapped);
    return doc_text_end(context, result);
}
typedef struct doc_text_scroll_guard {
    doc_accessible_text_range* range;
    xui_document_renderer renderer;
    xui_document_snapshot snapshot;
    xui_document_prepare input, visual_input;
    uint32_t mode;
} doc_text_scroll_guard;

static int doc_text_scroll_current(xui_widget widget, const doc_view_data* view, const void* state)
{
    const doc_text_scroll_guard* guard = state;
    return xuiInternalWidgetIsValid(widget) && doc_view_get(widget) == view &&
        guard->range->owner == view && !guard->range->stale &&
        view->renderer == guard->renderer && view->renderer->snapshot == guard->snapshot &&
        view->renderer->mode == guard->mode && view->input == guard->input &&
        view->visual_input == guard->visual_input &&
        xuiWidgetGetEffectiveVisible(widget) && xuiWidgetGetEffectiveEnabled(widget);
}

static int doc_text_scroll(xui_internal_accessible_text_range* base, int align_top)
{
    doc_accessible_text_range* range = doc_text_cast(base); xui_context context;
    doc_view_data* view; xui_doc_range_t mapped; uint64_t first, last;
    xui_doc_rect_t rect; int result;
    result = doc_text_begin(range, &context, 1);
    if (result != XUI_OK) return result;
    view = range->owner;
    xui_widget widget = view->widget;
    result = doc_view_layout(view);
    if (result == XUI_OK && (!xuiInternalWidgetIsValid(widget) || range->owner != view || range->stale))
        result = XUI_DOC_ERROR_STALE;
    if (result == XUI_OK) result = doc_text_project(range, &mapped, &first, &last);
    if (result != XUI_OK) return doc_text_end(context, result);
    doc_text_scroll_guard guard = {range, view->renderer, view->renderer->snapshot,
        view->input, view->visual_input, view->renderer->mode};
    /* A cold jump can resolve estimated block heights near the requested
     * position. Measure the viewport's prefix from that caret, not from
     * an approximate numeric offset that can keep moving it. */
    const xui_doc_position_t* edge = align_top ? &mapped.tAnchor : &mapped.tCaret;
    for (unsigned pass = 0; ; ++pass) {
        if (!doc_text_scroll_current(widget, view, &guard))
            return doc_text_end(context, XUI_DOC_ERROR_STALE);
        xui_rect_t content = xuiWidgetGetContentRect(widget);
        result = !pass && !view->desc.bAutoHeight ?
            doc_render_prepare_caret_viewport(view->renderer, edge, align_top ? 0 : content.fH, &rect) :
            xuiDocumentRendererGetCaretRect(view->renderer, edge, &rect);
        if (result != XUI_OK) return doc_text_end(context, result);
        if (!doc_text_scroll_current(widget, view, &guard))
            return doc_text_end(context, XUI_DOC_ERROR_STALE);
        if (pass == 2) break;
        double x = view->scroll_x, y = view->scroll_y;
        if (rect.x < x) x = rect.x;
        else if (rect.x + rect.width > x + content.fW) x = rect.x + rect.width - content.fW;
        if (!view->desc.bAutoHeight) y = align_top ? rect.y : rect.y + rect.height - content.fH;
        x = fmax(0, x); y = fmax(0, y);
        const double before_x = view->scroll_x, before_y = view->scroll_y;
        if (x == before_x && y == before_y) break;
        result = xuiDocumentViewSetScroll(widget, x, y);
        if (result != XUI_OK) return doc_text_end(context, result);
        if (!doc_text_scroll_current(widget, view, &guard))
            return doc_text_end(context, XUI_DOC_ERROR_STALE);
        if (view->scroll_x == before_x && view->scroll_y == before_y) break;
        result = doc_view_layout(view);
        if (result != XUI_OK) return doc_text_end(context, result);
    }
    int align = view->desc.bAutoHeight ?
        (align_top ? DOC_VIEW_REVEAL_TOP : DOC_VIEW_REVEAL_BOTTOM) : DOC_VIEW_REVEAL_NEAREST;
    result = doc_view_reveal_ancestors(view, rect, align, doc_text_scroll_current, &guard);
    if (result == XUI_OK && !doc_text_scroll_current(widget, view, &guard)) result = XUI_DOC_ERROR_STALE;
    return doc_text_end(context, result);
}
#include "xui_document_accessible_navigation.inl"
static const xui_internal_accessible_text_ops doc_text_ops = {
    .retain = doc_text_retain, .release = doc_text_release,
    .clone = doc_text_clone, .getOffsets = doc_text_offsets,
    .setOffsets = doc_text_set_offsets, .getText = doc_text_get_text,
    .getRects = doc_text_rects, .select = doc_text_select,
    .scrollIntoView = doc_text_scroll, .compare = doc_text_compare,
    .compareEndpoints = doc_text_compare_endpoints, .setEndpoint = doc_text_set_endpoint,
    .findText = doc_text_find, .expand = doc_text_expand,
    .move = doc_text_move, .moveEndpoint = doc_text_move_endpoint
};
static int doc_view_accessible_text_create(xui_widget widget, uint64_t id,
    const xui_internal_accessible_text_request* request,
    xui_internal_accessible_text_range** out)
{
    doc_view_data* view = doc_view_get(widget); xui_doc_range_t range;
    doc_plain_projection* projection; xui_rect_t world; int result;
    *out = NULL;
    if (!view || id != DOC_ROOT) return XUI_ERROR_UNSUPPORTED;
    result = doc_view_project_edit(view); if (result != XUI_OK) return result;
    projection = &view->edit_projection;
    if (request->kind == XUI_INTERNAL_TEXT_DOCUMENT) {
        range.tAnchor = doc_plain_unproject(projection, 0, 1);
        range.tCaret = doc_plain_unproject(projection, projection->bytes, 0);
        if (!projection->bytes) range.tCaret = range.tAnchor;
    } else if (request->kind == XUI_INTERNAL_TEXT_VISIBLE || request->kind == XUI_INTERNAL_TEXT_VISIBLE_NEXT) {
        int next = request->kind == XUI_INTERNAL_TEXT_VISIBLE_NEXT;
        uint64_t after = next ? request->child : 0, first = 0, last = 0;
        double left, top, right, bottom;
        if (after < projection->bytes && doc_text_visible_clip(view, &left, &top, &right, &bottom)) {
            uint32_t mode = view->renderer->mode;
            if ((mode != XUI_DOC_VISUAL && mode != XUI_DOC_SOURCE_TEXT && mode != XUI_DOC_LIVE_MARKDOWN) ||
                !(xuiEditGetCapabilities(widget) & XUI_EDIT_CAP_UNDO))
                return next ? XUI_ERROR_NOT_FOUND : XUI_ERROR_UNSUPPORTED;
            result = doc_text_visible(view, after, &first, &last);
            if (result != XUI_OK) return result;
        }
        if (next && !last) return XUI_ERROR_NOT_FOUND;
        range.tAnchor = doc_plain_unproject(projection, first, 1);
        range.tCaret = last ? doc_plain_unproject(projection, last, 0) : range.tAnchor;
    } else if (request->kind == XUI_INTERNAL_TEXT_SELECTION || request->kind == XUI_INTERNAL_TEXT_CARET) {
        if (view->desc.bDisableSelection) return XUI_ERROR_UNSUPPORTED;
        range = view->selection;
        if (request->kind == XUI_INTERNAL_TEXT_CARET) range.tAnchor = range.tCaret;
    } else if (request->kind == XUI_INTERNAL_TEXT_CHILD) {
        doc_node* node = doc_index_get(view->renderer->snapshot->state->index, request->child);
        uint64_t a, b;
        if (view->renderer->mode != XUI_DOC_VISUAL || !node || node->id == DOC_ROOT)
            return XUI_ERROR_INVALID_ARGUMENT;
        result = doc_selectable_object_kind(node->kind) ?
            doc_accessible_snapshot_object_range(view->renderer->snapshot, node, &range) :
            doc_accessible_snapshot_selection_range(view->renderer->snapshot, node, NULL, &range);
        if (result != XUI_OK) return result;
        result = doc_plain_project_position(projection, &range.tAnchor, &a);
        if (result == XUI_OK) result = doc_plain_project_position(projection, &range.tCaret, &b);
        if (result != XUI_OK) return result;
    } else if (request->kind == XUI_INTERNAL_TEXT_POINT) {
        if (!isfinite(request->x) || !isfinite(request->y)) return XUI_ERROR_INVALID_ARGUMENT;
        world = xuiWidgetGetWorldRect(widget);
        result = xuiDocumentViewHitTest(widget, request->x - world.fX, request->y - world.fY, &range.tAnchor);
        if (result != XUI_OK) return result;
        range.tCaret = range.tAnchor;
    } else return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_view_map_range(view, view->renderer->mode, &range);
    if (result != XUI_OK) return result;
    return doc_text_new(view, &range, out);
}
