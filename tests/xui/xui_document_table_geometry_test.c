#include "xui_document_ui.h"
#include "xui_test_recorder.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #e); exit(1); } } while (0)
static int (*base_fill)(xui_test_hooks, xui_draw_context, xui_rect_t, uint32_t);
static struct fill_record { xui_rect_t rect; uint32_t color; } fills[128];
static size_t fill_count;
static int record_fill(xui_test_hooks p, xui_draw_context d, xui_rect_t rect, uint32_t color)
{
    if (fill_count < sizeof(fills) / sizeof(fills[0])) fills[fill_count++] = (struct fill_record){rect, color};
    return base_fill(p, d, rect, color);
}
static uint64_t insert(xui_document_transaction t, uint64_t parent, uint32_t kind,
    uint32_t rows, uint32_t columns, uint32_t color)
{
    xui_doc_node_desc_t desc = {0}; uint64_t id = 0;
    desc.iSize = sizeof(desc); desc.iKind = kind;
    desc.tAttributes.iRowSpan = rows; desc.tAttributes.iColumnSpan = columns;
    desc.tAttributes.iBackgroundColor = color;
    {
        int result = xuiDocumentTxnInsertNode(t, parent, XUI_DOCUMENT_APPEND, &desc, &id);
        if (result != XUI_OK) fprintf(stderr,
            "insert kind=%u parent=%llu row_span=%u column_span=%u result=%d\n",
            kind, (unsigned long long)parent, rows, columns, result);
        CHECK(result == XUI_OK);
    }
    return id;
}
static int near(double a, double b) { return fabs(a - b) < .0005; }
static int pixel(double value) { return (int)floor(value + .5); }
static int has_fill(uint32_t color, double x, double y, double width, double height, double scroll)
{
    int left = pixel(x), top = pixel(y - scroll);
    int right = pixel(x + width), bottom = pixel(y + height - scroll);
    size_t i;
    for (i = 0; i < fill_count; i++) if (fills[i].color == color &&
        fills[i].rect.fX == left && fills[i].rect.fY == top &&
        fills[i].rect.fW == right - left && fills[i].rect.fH == bottom - top) return 1;
    return 0;
}
static void table_text_after_row_relocation(xui_context context,
    xui_test_recorder_t* proxy, xui_surface target, int edit_narrow)
{
    xui_document document; xui_document_transaction txn;
    xui_document_snapshot snapshot; xui_document_renderer renderer;
    xui_doc_position_t caret = {0}, hit = {0}; xui_doc_rect_t rect;
    xui_doc_cell_hit_t bounds = {.iSize = sizeof(bounds)}, merged = {.iSize = sizeof(merged)};
    xui_doc_renderer_stats_t stats = {.iSize = sizeof(stats)}; xui_draw_context draw;
    uint64_t table, row, cell = 0, paragraph, text_id = 0, merged_text = 0;
    uint64_t first_paragraph = 0, inserted = 0, first_text = 0; int i;
    CHECK(xuiDocumentCreate(NULL, &document) == XUI_OK &&
        xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    table = insert(txn, 1, XUI_DOC_TABLE, 1, 1, 0);
    for (i = 0; i < 128; i++) {
        xui_doc_node_desc_t text = {0};
        row = insert(txn, table, XUI_DOC_ROW, 1, 1, 0);
        text.iSize = sizeof(text); text.iKind = XUI_DOC_TEXT;
        text.sText = i % 2 ? "ab中文cd" : "sample"; text.iTextBytes = strlen(text.sText);
        if (!(i % 2)) {
            cell = insert(txn, row, XUI_DOC_CELL, 2, 1, 0x225566ff);
            paragraph = insert(txn, cell, XUI_DOC_PARAGRAPH, 1, 1, 0);
            CHECK(xuiDocumentTxnInsertNode(txn, paragraph, XUI_DOCUMENT_APPEND,
                &text, &merged_text) == XUI_OK);
            if (!i) first_text = merged_text;
        }
        cell = insert(txn, row, XUI_DOC_CELL, 1, 1, 0);
        paragraph = insert(txn, cell, XUI_DOC_PARAGRAPH, 1, 1, i == 127 ? 0x776622ff : 0);
        CHECK(xuiDocumentTxnInsertNode(txn, paragraph, XUI_DOCUMENT_APPEND,
            &text, &text_id) == XUI_OK);
        /* A later edit gives the first row a higher ID than the last. */
        if (!i) first_paragraph = paragraph;
        if (i == 127) CHECK(xuiDocumentTxnInsertNode(txn, first_paragraph, 0,
            &text, &inserted) == XUI_OK);
    }
    CHECK(xuiDocumentTxnCommit(txn, NULL) == XUI_OK); xuiDocumentTxnRelease(txn);
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    CHECK(xuiDocumentRendererCreate(context, NULL, &renderer) == XUI_OK &&
        xuiDocumentRendererSetSnapshot(renderer, snapshot, NULL) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    CHECK(xuiDocumentRendererLayout(renderer, 160, 0, 160) == XUI_OK);
    caret.iSize = sizeof(caret); caret.iKind = XUI_DOC_POSITION_TEXT;
    caret.iDocumentId = xuiDocumentGetIdentity(document);
    caret.iRevision = xuiDocumentGetRevision(document);
    caret.iNodeId = inserted; caret.iOffset = 2;
    CHECK(xuiDocumentRendererGetCaretRect(renderer, &caret, &rect) == XUI_OK && rect.y < 25);
    caret.iNodeId = text_id;
    CHECK(xuiDocumentRendererGetCaretRect(renderer, &caret, &rect) == XUI_OK && rect.y > 25);
    CHECK(xuiDocumentRendererHitTest(renderer, rect.x + 1,
        rect.y + rect.height / 2, &hit) == XUI_OK && hit.iNodeId == text_id);
    CHECK(xuiDocumentRendererGetCellRect(renderer, cell, &bounds) == XUI_OK);
    CHECK(xuiDocumentRendererHitTest(renderer, rect.x, bounds.tBounds.y, &hit) == XUI_OK &&
        hit.iNodeId == text_id);
    /* The left cell starts a row earlier. Its text still owns the lower padding. */
    CHECK(xuiDocumentRendererHitTest(renderer, 10, rect.y, &hit) == XUI_OK &&
        hit.iNodeId == merged_text);
    CHECK(xuiDocumentRendererHitTestCell(renderer, 10, rect.y, &merged) == XUI_OK &&
        merged.iRow == 126 && merged.iRowSpan == 2);
    CHECK(xuiDocumentRendererGetNodeRect(renderer, merged.iCellId, &rect) == XUI_OK &&
        near(rect.y, merged.tBounds.y) && near(rect.height, merged.tBounds.height));
    CHECK(xuiDocumentRendererGetNodeRect(renderer, paragraph, &rect) == XUI_OK);
    fill_count = 0;
    CHECK(proxy->hooks.drawBegin(&proxy->hooks, &draw, target) == XUI_OK);
    CHECK(xuiDocumentRendererDraw(renderer, draw, 0, -bounds.tBounds.y,
        (xui_rect_t){0, 0, 160, 24}, NULL, 0) == XUI_OK);
    CHECK(proxy->hooks.drawEnd(&proxy->hooks, draw) == XUI_OK);
    if (proxy->bRetainedText) CHECK(proxy->iTextShapeRangeDrawCount > 0);
    else CHECK(!strcmp(xuiTestSurfaceGetLastText(target), "cd"));
    CHECK(has_fill(0x225566ff, merged.tBounds.x, merged.tBounds.y,
        merged.tBounds.width, merged.tBounds.height, bounds.tBounds.y));
    CHECK(has_fill(0x776622ff, rect.x, rect.y, rect.width, rect.height, bounds.tBounds.y));
    CHECK(xuiDocumentRendererGetStats(renderer, &stats) == XUI_OK);
    /* Three hits should skip neighbouring text runs, even across a span. */
    CHECK(stats.iHitFragmentsExamined > 0 && stats.iHitFragmentsExamined < 40);
    CHECK(stats.iDrawFragmentsExamined > 0 && stats.iDrawFragmentsExamined < 100);
    /* Edit the first spanning cell. Changing script and length shifts runs,
     * paint spans and the last row. A taller cell must also move later rows. */
    const char* edits[] = {"ab中文cd", "甲X乙", "a", "a\nb\nc\nd\ne\nf", "abcdefgh ijklmn opqrstuv wxyz abc "};
    size_t bytes = strlen("sample");
    for (i = 0; i < 5; i++) {
        xui_document_change_set changes; xui_document_renderer fresh;
        uint64_t shaped = stats.iShapedBytes, fragments = stats.iFragments;
        xui_doc_rect_t reference;
        CHECK(xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
        if (i == 1) {
            /* Replacing selected text records two operations on one leaf. */
            xui_doc_range_t range = {.tAnchor = caret, .tCaret = caret};
            range.tAnchor.iNodeId = range.tCaret.iNodeId = first_text;
            range.tAnchor.iOffset = 0; range.tCaret.iOffset = bytes;
            CHECK(xuiDocumentTxnReplaceRange(txn, &range, edits[i], strlen(edits[i]), &hit) == XUI_OK);
        } else CHECK(xuiDocumentTxnReplaceText(txn, first_text, 0, bytes, edits[i], strlen(edits[i])) == XUI_OK);
        CHECK(xuiDocumentTxnCommit(txn, &changes) == XUI_OK);
        xuiDocumentTxnRelease(txn);
        bytes = strlen(edits[i]);
        CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK &&
            xuiDocumentRendererSetSnapshot(renderer, snapshot, changes) == XUI_OK &&
            xuiDocumentRendererCreate(context, NULL, &fresh) == XUI_OK &&
            xuiDocumentRendererSetSnapshot(fresh, snapshot, NULL) == XUI_OK);
        xuiDocumentSnapshotRelease(snapshot); xuiDocumentChangeSetRelease(changes);
        caret.iRevision = xuiDocumentGetRevision(document);
        double edit_width = edit_narrow && i == 2 ? 88 : 160;
        CHECK(xuiDocumentRendererLayout(renderer, edit_width, 0, 160) == XUI_OK &&
            xuiDocumentRendererGetStats(renderer, &stats) == XUI_OK);
        if (i < 3) CHECK(stats.iShapedBytes > shaped && stats.iShapedBytes - shaped < 64 &&
            stats.iFragments > fragments && stats.iFragments - fragments < 8);
        for (int pass = 0; pass < 2; pass++) {
            double width = pass ? 168.5 : 160;
            CHECK(xuiDocumentRendererLayout(renderer, width, 0, 160) == XUI_OK &&
                xuiDocumentRendererLayout(fresh, width, 0, 160) == XUI_OK);
            if (!pass) {
                xui_doc_renderer_stats_t cold = {.iSize = sizeof(cold)};
                CHECK(xuiDocumentRendererGetStats(fresh, &cold) == XUI_OK);
                /* These short replacements fit in the original arrays. */
                if (i < (proxy->bRetainedText ? 2 : 3)) CHECK(stats.iLayoutCacheBytes == cold.iLayoutCacheBytes);
                if (i == 4) CHECK(stats.iShapedBytes - shaped <= cold.iShapedBytes);
            }
            CHECK(xuiDocumentRendererGetNodeRect(renderer, first_text, &rect) == XUI_OK &&
                xuiDocumentRendererGetNodeRect(fresh, first_text, &reference) == XUI_OK &&
                near(rect.width, reference.width) && near(rect.height, reference.height));
            CHECK(xuiDocumentRendererGetCaretRect(renderer, &caret, &rect) == XUI_OK &&
                xuiDocumentRendererGetCaretRect(fresh, &caret, &reference) == XUI_OK &&
                near(rect.x, reference.x) && near(rect.y, reference.y));
            CHECK(xuiDocumentRendererHitTest(renderer, rect.x, rect.y + rect.height / 2, &hit) == XUI_OK &&
                hit.iNodeId == text_id);
            xui_doc_range_t line;
            CHECK(xuiDocumentRendererGetLineRange(renderer, &caret, &line) == XUI_OK &&
                line.tAnchor.iNodeId == text_id && !line.tAnchor.iOffset &&
                line.tCaret.iNodeId == text_id && line.tCaret.iOffset == strlen("ab中文cd"));
        }
        CHECK(proxy->hooks.drawBegin(&proxy->hooks, &draw, target) == XUI_OK);
        CHECK(xuiDocumentRendererDraw(renderer, draw, 0, 0,
            (xui_rect_t){0, 0, 160, 160}, NULL, 0) == XUI_OK);
        CHECK(proxy->hooks.drawEnd(&proxy->hooks, draw) == XUI_OK);
        xuiDocumentRendererRelease(fresh);
        /* Narrow ASCII cells wrap between cached mixed-script spans.
         * The next edit must stay local both before and after expanding. */
        if (proxy->bRetainedText && i == 1) CHECK(xuiDocumentRendererLayout(renderer, 88, 0, 160) == XUI_OK);
        if (!edit_narrow || i != 1) CHECK(xuiDocumentRendererLayout(renderer, 160, 0, 160) == XUI_OK);
        CHECK(xuiDocumentRendererGetStats(renderer, &stats) == XUI_OK);
    }
    /* This text was inserted in row zero after the last row. A color
     * change must find it even though the run IDs are out of order. */
    xui_document_change_set colors;
    xui_doc_attributes_t tint = {.iBackgroundColor = 0x19aaddff};
    uint64_t shaped = stats.iShapedBytes;
    CHECK(xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK &&
        xuiDocumentTxnSetAttributes(txn, inserted, &tint) == XUI_OK &&
        xuiDocumentTxnCommit(txn, &colors) == XUI_OK);
    xuiDocumentTxnRelease(txn);
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK &&
        xuiDocumentRendererSetSnapshot(renderer, snapshot, colors) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot); xuiDocumentChangeSetRelease(colors);
    xuiTestSurfaceReset(target);
    CHECK(proxy->hooks.drawBegin(&proxy->hooks, &draw, target) == XUI_OK &&
        xuiDocumentRendererDraw(renderer, draw, 0, 0, (xui_rect_t){0, 0, 160, 160}, NULL, 0) == XUI_OK &&
        proxy->hooks.drawEnd(&proxy->hooks, draw) == XUI_OK &&
        xuiTestSurfaceGetRectFillColorCount(target, tint.iBackgroundColor) > 0 &&
        xuiDocumentRendererGetStats(renderer, &stats) == XUI_OK && stats.iShapedBytes == shaped);
    xuiDocumentRendererRelease(renderer); xuiDocumentRelease(document);
    puts("Table row index bounds drawing and text hits across merged rows");
}
/* Empty cells do not run paragraph layout. A short RTL prefix must not
 * require a permutation entry for every subsequent empty cell. */
static void bidi_table_tail(xui_context context)
{
    xui_document document; xui_document_transaction txn; xui_document_snapshot snapshot;
    xui_document_renderer renderer; xui_doc_range_t range = {0};
    xui_doc_position_t hit; xui_doc_renderer_stats_t stats = {.iSize = sizeof(stats)};
    xui_doc_node_desc_t text = {.iSize = sizeof(text), .iKind = XUI_DOC_TEXT,
        .sText = "אבגדהוזחטיכלמנס"};
    uint64_t table, cell = 0, id = 0, count; xui_doc_rect_t rect;
    CHECK(xuiDocumentCreate(NULL, &document) == XUI_OK &&
        xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    table = insert(txn, 1, XUI_DOC_TABLE, 1, 1, 0);
    for (int i = 0; i < 32; i++) {
        uint64_t row = insert(txn, table, XUI_DOC_ROW, 1, 1, 0);
        cell = insert(txn, row, XUI_DOC_CELL, 1, 1, 0);
        if (!i) {
            uint64_t paragraph = insert(txn, cell, XUI_DOC_PARAGRAPH, 1, 1, 0);
            text.iTextBytes = strlen(text.sText);
            CHECK(xuiDocumentTxnInsertNode(txn, paragraph, XUI_DOCUMENT_APPEND, &text, &id) == XUI_OK);
        }
    }
    CHECK(xuiDocumentTxnCommit(txn, NULL) == XUI_OK); xuiDocumentTxnRelease(txn);
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK &&
        xuiDocumentRendererCreate(context, NULL, &renderer) == XUI_OK &&
        xuiDocumentRendererSetSnapshot(renderer, snapshot, NULL) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    CHECK(xuiDocumentRendererLayout(renderer, 320, 0, 100) == XUI_OK);
    CHECK(xuiDocumentRendererHitTest(renderer, 8, 10, &hit) == XUI_OK && hit.iNodeId == id);
    CHECK(xuiDocumentRendererGetStats(renderer, &stats) == XUI_OK && stats.iHitFragmentsExamined < 16);
    range.tAnchor = range.tCaret = hit;
    range.tAnchor.iOffset = range.tCaret.iOffset = 0;
    range.tCaret.iNodeId = cell; range.tCaret.iKind = XUI_DOC_POSITION_GAP;
    /* The empty tail cell owns a gap, unrelated to the initial RTL text. */
    CHECK(xuiDocumentRendererGetCaretRect(renderer, &range.tCaret, &rect) == XUI_OK);
    CHECK(xuiDocumentRendererGetStats(renderer, &stats) == XUI_OK &&
        stats.iCaretFragmentsExamined > 0 && stats.iCaretFragmentsExamined < 8);
    CHECK(xuiDocumentRendererHitTest(renderer, rect.x, rect.y + rect.height / 2, &hit) == XUI_OK &&
        hit.iNodeId == cell && hit.iKind == XUI_DOC_POSITION_GAP);
    CHECK(xuiDocumentRendererGetRangeRects(renderer, &range, NULL, 0, &count) == XUI_OK && count == 1);
    xuiDocumentRendererRelease(renderer); xuiDocumentRelease(document);
}
static void large_row_span(xui_context context, xui_test_recorder_t* proxy, xui_surface target, int mixed)
{
    const uint32_t rows = 1024;
    const double width = mixed ? 200 : 100;
    char body[32768]; uint64_t text_id, suffix = 0;
    xui_document document; xui_document_transaction txn; xui_document_snapshot snapshot;
    xui_document_renderer renderer; xui_doc_cell_hit_t hit = {0};
    xui_doc_renderer_desc_t desc = {0}; uint64_t table, row, spanning = 0, last = 0;
    uint32_t i;
    CHECK(xuiDocumentCreate(NULL, &document) == XUI_OK &&
        xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    table = insert(txn, 1, XUI_DOC_TABLE, 1, 1, 0);
    for (i = 0; i < rows; i++) {
        row = insert(txn, table, XUI_DOC_ROW, 1, 1, 0);
        if (i == 0) {
            spanning = insert(txn, row, XUI_DOC_CELL, rows, 1, 0);
            if (mixed) {
                /* A hit in the other column must not walk these style changes. */
                uint64_t p = insert(txn, spanning, XUI_DOC_PARAGRAPH, 1, 1, 0), id;
                xui_doc_node_desc_t part = {.iSize = sizeof(part), .iKind = XUI_DOC_TEXT,
                    .sText = "a", .iTextBytes = 1};
                for (unsigned k = 0; k < 96; ++k) {
                    part.tAttributes.iMarks = k & 1 ? XUI_DOC_BOLD : 0;
                    CHECK(xuiDocumentTxnInsertNode(txn, p, XUI_DOCUMENT_APPEND, &part, &id) == XUI_OK);
                }
            }
            insert(txn, row, XUI_DOC_CELL, 1, 1, 0);
        } else if (i == 1) {
            last = insert(txn, row, XUI_DOC_CELL, rows - 1, 1, 0);
            uint64_t p = insert(txn, last, XUI_DOC_PARAGRAPH, 1, 1, 0);
            for (size_t j = 0; j < sizeof(body); j += 8) memcpy(body + j, "aaa bbb ", 8);
            xui_doc_node_desc_t text = {.iSize = sizeof(text), .iKind = XUI_DOC_TEXT,
                .sText = body, .iTextBytes = sizeof(body)};
            CHECK(xuiDocumentTxnInsertNode(txn, p, XUI_DOCUMENT_APPEND, &text, &text_id) == XUI_OK);
            if (mixed) {
                text.tAttributes.iMarks = XUI_DOC_BOLD; text.iTextBytes = 8;
                CHECK(xuiDocumentTxnInsertNode(txn, p, XUI_DOCUMENT_APPEND, &text, &suffix) == XUI_OK);
            }
        }
    }
    CHECK(xuiDocumentTxnCommit(txn, NULL) == XUI_OK); xuiDocumentTxnRelease(txn);
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    desc.iSize = sizeof(desc); desc.fLineGap = mixed ? 4.5 : 0;
    CHECK(xuiDocumentRendererCreate(context, &desc, &renderer) == XUI_OK &&
        xuiDocumentRendererSetSnapshot(renderer, snapshot, NULL) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    CHECK(xuiDocumentRendererLayout(renderer, width, 0, 100) == XUI_OK);
    hit.iSize = sizeof(hit);
    CHECK(xuiDocumentRendererGetCellRect(renderer, spanning, &hit) == XUI_OK &&
        hit.iColumn == 0 && hit.iRowSpan == rows && near(hit.tBounds.x, 0));
    CHECK(xuiDocumentRendererGetCellRect(renderer, last, &hit) == XUI_OK &&
        hit.iColumn == 1 && hit.iRowSpan == rows - 1 && near(hit.tBounds.x, width / 2));
    /* One leaf can wrap across many rows and span several shaping runs. */
    xui_doc_position_t at = {.iSize = sizeof(at), .iKind = XUI_DOC_POSITION_TEXT,
        .iDocumentId = xuiDocumentGetIdentity(document), .iRevision = xuiDocumentGetRevision(document),
        .iNodeId = text_id, .iOffset = sizeof(body) / 2 + 2}, found;
    xui_doc_rect_t caret; xui_doc_renderer_stats_t stats = {.iSize = sizeof(stats)};
    CHECK(xuiDocumentRendererGetCaretRect(renderer, &at, &caret) == XUI_OK &&
        xuiDocumentRendererHitTest(renderer, caret.x, caret.y + caret.height / 2, &found) == XUI_OK &&
        found.iNodeId == text_id && found.iOffset == at.iOffset);
    if (mixed) {
        /* Hit the gap above the target line and the padding at both ends of the cell. */
        CHECK(xuiDocumentRendererHitTest(renderer, caret.x, caret.y - 1, &found) == XUI_OK &&
            found.iNodeId == text_id && found.iOffset == at.iOffset);
        CHECK(xuiDocumentRendererHitTest(renderer, hit.tBounds.x + 1, hit.tBounds.y + 1, &found) == XUI_OK &&
            found.iNodeId == text_id && found.iOffset == 0);
        CHECK(xuiDocumentRendererHitTest(renderer, caret.x, hit.tBounds.y + hit.tBounds.height - 1, &found) == XUI_OK &&
            found.iNodeId == suffix);
    }
    CHECK(xuiDocumentRendererGetStats(renderer, &stats) == XUI_OK &&
        stats.iHitFragmentsExamined < (mixed ? 256u : 48u));
    /* Keep partially visible rows at both edges without walking the whole cell. */
    xui_draw_context draw;
    xui_doc_range_t range = {.tAnchor = at, .tCaret = at};
    range.tAnchor.iOffset = 0; range.tCaret.iOffset = sizeof(body);
    xuiTestSurfaceReset(target);
    CHECK(proxy->hooks.drawBegin(&proxy->hooks, &draw, target) == XUI_OK);
    CHECK(xuiDocumentRendererDraw(renderer, draw, 0, -caret.y,
        (xui_rect_t){0, 0, 160, 24}, mixed ? &range : NULL, 0x3467aaff) == XUI_OK);
    CHECK(proxy->hooks.drawEnd(&proxy->hooks, draw) == XUI_OK);
    CHECK(xuiTestSurfaceGetRectFillColorCount(target, 0x3467aaff) == (mixed ? 16 : 0) &&
        xuiTestSurfaceGetTextDrawCount(target) == (mixed ? 2 : 3));
    CHECK(xuiDocumentRendererGetStats(renderer, &stats) == XUI_OK && stats.iDrawFragmentsExamined < 512);
    xuiDocumentRendererRelease(renderer); xuiDocumentRelease(document);
    puts("Unified Document table maximum 1024-row merged span: column occupancy and cell geometry passed");
}
static void nested_cells(xui_context context)
{
    xui_document document; xui_document_transaction txn; xui_document_snapshot snapshot;
    xui_document_renderer renderer; xui_doc_renderer_desc_t desc = {0};
    xui_doc_position_t caret; xui_doc_rect_t rect;
    xui_doc_cell_hit_t hit = {0}; uint64_t outer_table, outer_row, outer_cell;
    uint64_t inner_table, inner_row[2], inner_cell[4]; int i;
    CHECK(xuiDocumentCreate(NULL, &document) == XUI_OK &&
        xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    outer_table = insert(txn, 1, XUI_DOC_TABLE, 1, 1, 0);
    outer_row = insert(txn, outer_table, XUI_DOC_ROW, 1, 1, 0);
    outer_cell = insert(txn, outer_row, XUI_DOC_CELL, 1, 1, 0);
    inner_table = insert(txn, outer_cell, XUI_DOC_TABLE, 1, 1, 0);
    for (i = 0; i < 2; i++) inner_row[i] = insert(txn, inner_table, XUI_DOC_ROW, 1, 1, 0);
    for (i = 0; i < 4; i++) inner_cell[i] = insert(txn, inner_row[i / 2], XUI_DOC_CELL, 1, 1, 0);
    CHECK(xuiDocumentTxnCommit(txn, NULL) == XUI_OK); xuiDocumentTxnRelease(txn);
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    desc.iSize = sizeof(desc);
    CHECK(xuiDocumentRendererCreate(context, &desc, &renderer) == XUI_OK &&
        xuiDocumentRendererSetSnapshot(renderer, snapshot, NULL) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    CHECK(xuiDocumentRendererLayout(renderer, 100, 0, 20) == XUI_OK);
    hit.iSize = sizeof(hit);
    CHECK(xuiDocumentRendererGetCellRect(renderer, outer_cell, &hit) == XUI_OK);
    CHECK(
        hit.iTableId == outer_table && near(hit.tBounds.x, 0) && near(hit.tBounds.y, 0) &&
        near(hit.tBounds.width, 100) && near(hit.tBounds.height, 64));
    CHECK(xuiDocumentRendererGetCellRect(renderer, inner_cell[3], &hit) == XUI_OK);
    CHECK(
        hit.iTableId == inner_table && hit.iRow == 1 && hit.iColumn == 1 &&
        near(hit.tBounds.x, 50) && near(hit.tBounds.y, 32) &&
        near(hit.tBounds.width, 44) && near(hit.tBounds.height, 26));
    CHECK(xuiDocumentRendererGetNodeRect(renderer, inner_cell[3], &rect) == XUI_OK &&
        near(rect.x, hit.tBounds.x) && near(rect.y, hit.tBounds.y) &&
        near(rect.width, hit.tBounds.width) && near(rect.height, hit.tBounds.height));
    CHECK(xuiDocumentRendererHitTestCell(renderer, 1, 1, &hit) == XUI_OK &&
        hit.iCellId == outer_cell);
    CHECK(xuiDocumentRendererHitTestCell(renderer, 70, 50, &hit) == XUI_OK &&
        hit.iCellId == inner_cell[3]);
    CHECK(xuiDocumentRendererHitTest(renderer, 70, 50, &caret) == XUI_OK &&
        caret.iKind == XUI_DOC_POSITION_GAP && caret.iNodeId == inner_cell[3]);
    xuiDocumentRendererRelease(renderer); xuiDocumentRelease(document);
    puts("Unified Document nested table cell bounds, off-viewport lookup and innermost hit passed");
}
static void wide_table_clip(xui_context context, xui_test_recorder_t* proxy, xui_surface target)
{
    enum { columns = 64, width = 192 };
    xui_document document; xui_document_transaction txn; xui_document_snapshot snapshot;
    xui_document_renderer renderer; xui_draw_context draw;
    xui_doc_renderer_stats_t stats = {.iSize = sizeof(stats)};
    uint64_t first = 0, last = 0, nodes[columns];
    CHECK(xuiDocumentCreate(NULL, &document) == XUI_OK &&
        xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    uint64_t table = insert(txn, 1, XUI_DOC_TABLE, 1, 1, 0);
    uint64_t row = insert(txn, table, XUI_DOC_ROW, 1, 1, 0);
    for (int col = 0; col < columns; col++) {
        uint64_t cell = insert(txn, row, XUI_DOC_CELL, 1, 1, 0);
        uint64_t p = insert(txn, cell, XUI_DOC_PARAGRAPH, 1, 1, 0);
        xui_doc_node_desc_t text = {.iSize = sizeof(text), .iKind = XUI_DOC_TEXT,
            .sText = col ? "abcdefghijklmnop" : "\xd7\x90\xd7\x91", .iTextBytes = col ? 16 : 4};
        CHECK(xuiDocumentTxnInsertNode(txn, p, XUI_DOCUMENT_APPEND, &text, &last) == XUI_OK);
        nodes[col] = last;
        if (!col) first = last;
    }
    CHECK(xuiDocumentTxnCommit(txn, NULL) == XUI_OK); xuiDocumentTxnRelease(txn);
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK &&
        xuiDocumentRendererCreate(context, NULL, &renderer) == XUI_OK &&
        xuiDocumentRendererSetSnapshot(renderer, snapshot, NULL) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    CHECK(xuiDocumentRendererLayout(renderer, columns * width, 0, 100) == XUI_OK);
    xui_doc_position_t start = {.iSize = sizeof(start), .iKind = XUI_DOC_POSITION_TEXT,
        .iDocumentId = xuiDocumentGetIdentity(document), .iRevision = xuiDocumentGetRevision(document),
        .iNodeId = first};
    for (int col = 0; col < columns; ++col) {
        xui_doc_cell_hit_t cell = {.iSize = sizeof(cell)};
        xui_doc_position_t hit = {.iSize = sizeof(hit)};
        CHECK(xuiDocumentRendererHitTestCell(renderer, col * width, 12, &cell) == XUI_OK &&
            cell.iColumn == (uint32_t)col);
        CHECK(xuiDocumentRendererHitTest(renderer, col * width + 15, 12, &hit) == XUI_OK &&
            hit.iNodeId == nodes[col]);
    }
    xui_doc_range_t range = {.tAnchor = start, .tCaret = start};
    range.tCaret.iNodeId = last; range.tCaret.iOffset = 16;
    xuiTestSurfaceReset(target);
    CHECK(proxy->hooks.drawBegin(&proxy->hooks, &draw, target) == XUI_OK);
    CHECK(xuiDocumentRendererDraw(renderer, draw, -(columns - 1) * width - .25, 0,
        (xui_rect_t){0, 0, 160, 24}, &range, 0x3467aaff) == XUI_OK);
    CHECK(proxy->hooks.drawEnd(&proxy->hooks, draw) == XUI_OK);
    CHECK(xuiTestSurfaceGetRectFillColorCount(target, 0x3467aaff) == 16 &&
        xuiTestSurfaceGetTextDrawCount(target) == 1);
    CHECK(xuiDocumentRendererGetStats(renderer, &stats) == XUI_OK && stats.iDrawFragmentsExamined < 512);
    xuiDocumentRendererRelease(renderer); xuiDocumentRelease(document);
}
static void preferred_column_widths(xui_context context)
{
    xui_document document; xui_document_transaction txn; xui_document_snapshot snapshot;
    xui_document_change_set changes; xui_document_renderer renderer;
    xui_doc_renderer_desc_t desc = {0}; xui_doc_cell_hit_t hit = {0};
    xui_doc_rect_t size; uint64_t table, merged, row, first, middle, last;
    int exact;
    CHECK(xuiDocumentCreate(NULL, &document) == XUI_OK &&
        xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    CHECK(xuiDocumentTxnInsertTable(txn, 1, 0, 2, 3, 0, &table) == XUI_OK);
    CHECK(xuiDocumentTxnSetTableColumnWidth(txn, table, 0, 30) == XUI_OK);
    CHECK(xuiDocumentTxnSetTableColumnWidth(txn, table, 2, 20) == XUI_OK);
    CHECK(xuiDocumentTxnMergeCells(txn, table, 0, 0, 1, 2, &merged) == XUI_OK);
    CHECK(xuiDocumentTxnCommit(txn, NULL) == XUI_OK); xuiDocumentTxnRelease(txn);
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    CHECK(xuiDocumentSnapshotGetChild(snapshot, table, 1, &row) == XUI_OK);
    CHECK(xuiDocumentSnapshotGetChild(snapshot, row, 0, &first) == XUI_OK &&
        xuiDocumentSnapshotGetChild(snapshot, row, 1, &middle) == XUI_OK &&
        xuiDocumentSnapshotGetChild(snapshot, row, 2, &last) == XUI_OK);
    desc.iSize = sizeof(desc); desc.fZoom = 1.5f;
    CHECK(xuiDocumentRendererCreate(context, &desc, &renderer) == XUI_OK &&
        xuiDocumentRendererSetSnapshot(renderer, snapshot, NULL) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    CHECK(xuiDocumentRendererLayout(renderer, 150, 0, 100) == XUI_OK);
    hit.iSize = sizeof(hit);
    CHECK(xuiDocumentRendererGetCellRect(renderer, merged, &hit) == XUI_OK &&
        near(hit.tBounds.x, 0) && near(hit.tBounds.width, 120));
    CHECK(xuiDocumentRendererGetCellRect(renderer, first, &hit) == XUI_OK &&
        near(hit.tBounds.x, 0) && near(hit.tBounds.width, 45));
    CHECK(xuiDocumentRendererGetCellRect(renderer, middle, &hit) == XUI_OK &&
        near(hit.tBounds.x, 45) && near(hit.tBounds.width, 75));
    CHECK(xuiDocumentRendererGetCellRect(renderer, last, &hit) == XUI_OK &&
        near(hit.tBounds.x, 120) && near(hit.tBounds.width, 30));
    CHECK(xuiDocumentRendererLayout(renderer, 60, 0, 100) == XUI_OK);
    CHECK(xuiDocumentRendererGetSize(renderer, &size, &exact) == XUI_OK && exact && near(size.width, 111));
    CHECK(xuiDocumentRendererGetCellRect(renderer, middle, &hit) == XUI_OK &&
        near(hit.tBounds.x, 45) && near(hit.tBounds.width, 36));
    CHECK(xuiDocumentRendererGetCellRect(renderer, last, &hit) == XUI_OK &&
        near(hit.tBounds.x, 81) && near(hit.tBounds.width, 30));
    CHECK(xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    CHECK(xuiDocumentTxnSetTableColumnWidth(txn, table, 0, 40) == XUI_OK);
    CHECK(xuiDocumentTxnCommit(txn, &changes) == XUI_OK); xuiDocumentTxnRelease(txn);
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    CHECK(xuiDocumentRendererSetSnapshot(renderer, snapshot, changes) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot); xuiDocumentChangeSetRelease(changes);
    CHECK(xuiDocumentRendererLayout(renderer, 150, 0, 100) == XUI_OK);
    CHECK(xuiDocumentRendererGetCellRect(renderer, first, &hit) == XUI_OK &&
        near(hit.tBounds.width, 60));
    CHECK(xuiDocumentRendererGetCellRect(renderer, middle, &hit) == XUI_OK &&
        near(hit.tBounds.x, 60) && near(hit.tBounds.width, 60));
    xuiDocumentRendererRelease(renderer); xuiDocumentRelease(document);
    puts("Unified Document table preferred column widths: spans, zoom, overflow and change-set reflow passed");
}
int main(int argc, char** argv)
{
    static const double scrolls[] = {0, .25, .5};
    const double width = 101.3, column_width = width / 3, row_height = 32.5;
    const uint32_t colors[] = {0x223344ffu, 0x334455ffu, 0x445566ffu,
        0x556677ffu, 0x667788ffu, 0x778899ffu};
    xui_test_recorder_t proxy; xui_context context; xui_font font; xui_surface target;
    xui_document document; xui_document_transaction txn; xui_document_snapshot snapshot;
    xui_document_renderer renderer; xui_doc_renderer_desc_t desc = {0};
    xui_doc_view_desc_t view_desc = {0}; xui_doc_cell_hit_t hit = {0};
    xui_widget view; xui_draw_context draw; xui_doc_rect_t size;
    uint64_t table, row[3], cells[6]; int exact, phase, i;
    xui_doc_rect_t expected[6] = {
        {0, 0, 2 * column_width, 2 * row_height},
        {2 * column_width, 0, column_width, row_height},
        {2 * column_width, row_height, column_width, row_height},
        {0, 2 * row_height, column_width, row_height},
        {column_width, 2 * row_height, column_width, row_height},
        {2 * column_width, 2 * row_height, column_width, row_height}
    };
    const uint32_t rows[] = {0, 0, 1, 2, 2, 2};
    const uint32_t columns[] = {0, 2, 2, 0, 1, 2};
    xuiTestRecorderInit(&proxy); base_fill = proxy.hooks.drawRectFill;
    proxy.hooks.drawRectFill = record_fill;
    CHECK(xuiTestCreate(&proxy.hooks, NULL, &context) == XUI_OK);
    CHECK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "table-geometry.ttf", 14, 0) == XUI_OK);
    CHECK(xuiSetDefaultFont(context, font) == XUI_OK &&
        xuiTestSurfaceCreate(&proxy, &target, 160, 160, XUI_SURFACE_USAGE_TARGET) == XUI_OK);
    CHECK(xuiDocumentCreate(NULL, &document) == XUI_OK &&
        xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    table = insert(txn, 1, XUI_DOC_TABLE, 1, 1, 0);
    for (i = 0; i < 3; i++) row[i] = insert(txn, table, XUI_DOC_ROW, 1, 1, 0);
    /* Create the second row's cell first so ID order differs from visual order. */
    cells[2] = insert(txn, row[1], XUI_DOC_CELL, 1, 1, colors[2]);
    cells[0] = insert(txn, row[0], XUI_DOC_CELL, 2, 2, colors[0]);
    cells[1] = insert(txn, row[0], XUI_DOC_CELL, 1, 1, colors[1]);
    for (i = 3; i < 6; i++) cells[i] = insert(txn, row[2], XUI_DOC_CELL, 1, 1, colors[i]);
    CHECK(xuiDocumentTxnCommit(txn, NULL) == XUI_OK); xuiDocumentTxnRelease(txn);
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    desc.iSize = sizeof(desc); desc.fZoom = 1.25f;
    CHECK(xuiDocumentRendererCreate(context, &desc, &renderer) == XUI_OK &&
        xuiDocumentRendererSetSnapshot(renderer, snapshot, NULL) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    CHECK(xuiDocumentRendererLayout(renderer, width, 0, 160) == XUI_OK);
    CHECK(xuiDocumentRendererGetSize(renderer, &size, &exact) == XUI_OK && exact &&
        near(size.height, 3 * row_height));
    for (i = 0; i < 6; i++) {
        hit.iSize = sizeof(hit);
        CHECK(xuiDocumentRendererGetCellRect(renderer, cells[i], &hit) == XUI_OK);
        CHECK(hit.iTableId == table && hit.iCellId == cells[i] &&
            hit.iRow == rows[i] && hit.iColumn == columns[i] &&
            hit.iRowSpan == (i == 0 ? 2u : 1u) && hit.iColumnSpan == (i == 0 ? 2u : 1u));
        CHECK(near(hit.tBounds.x, expected[i].x) && near(hit.tBounds.y, expected[i].y) &&
            near(hit.tBounds.width, expected[i].width) && near(hit.tBounds.height, expected[i].height));
        CHECK(xuiDocumentRendererHitTestCell(renderer,
            expected[i].x + expected[i].width / 2,
            expected[i].y + expected[i].height / 2, &hit) == XUI_OK && hit.iCellId == cells[i]);
    }
    hit.iSize = sizeof(hit);
    CHECK(xuiDocumentRendererHitTestCell(renderer, -1, 10, &hit) == XUI_ERROR_NOT_FOUND);
    CHECK(xuiDocumentRendererHitTestCell(renderer, 10, 3 * row_height + 1, &hit) == XUI_ERROR_NOT_FOUND);
    CHECK(xuiDocumentRendererGetCellRect(renderer, table, &hit) == XUI_ERROR_NOT_FOUND);
    CHECK(xuiDocumentRendererHitTestCell(renderer, 2 * column_width, 10, &hit) == XUI_OK && hit.iCellId == cells[1]);
    CHECK(xuiDocumentRendererHitTestCell(renderer, column_width, row_height, &hit) == XUI_OK && hit.iCellId == cells[0]);
    for (phase = 0; phase < 3; phase++) {
        fill_count = 0;
        CHECK(proxy.hooks.drawBegin(&proxy.hooks, &draw, target) == XUI_OK);
        CHECK(xuiDocumentRendererDraw(renderer, draw, 0, -scrolls[phase],
            (xui_rect_t){0, 0, 160, 160}, NULL, 0) == XUI_OK);
        CHECK(proxy.hooks.drawEnd(&proxy.hooks, draw) == XUI_OK);
        for (i = 0; i < 6; i++) CHECK(has_fill(colors[i], expected[i].x, expected[i].y,
            expected[i].width, expected[i].height, scrolls[phase]));
    }
    CHECK(xuiInputViewport(context, 101, 50) == XUI_OK);
    view_desc.iSize = sizeof(view_desc); view_desc.pDocument = document;
    view_desc.tRenderer.iSize = sizeof(view_desc.tRenderer); view_desc.tRenderer.fZoom = 1.25f;
    CHECK(xuiDocumentViewCreate(context, &view_desc, &view) == XUI_OK &&
        xuiSetRootWidget(context, view) == XUI_OK);
    CHECK(xuiWidgetSetRect(view, (xui_rect_t){0, 0, 101, 50}) == XUI_OK && xuiLayout(context) == XUI_OK);
    CHECK(xuiDocumentViewSetScroll(view, 0, .25) == XUI_OK);
    hit.iSize = sizeof(hit);
    CHECK(xuiDocumentViewGetCellRect(view, cells[0], &hit) == XUI_OK &&
        near(hit.tBounds.y, -.25));
    CHECK(xuiDocumentViewHitTestCell(view, 10, 10, &hit) == XUI_OK && hit.iCellId == cells[0]);
    CHECK(xuiDocumentViewHitTestCell(view, 90, 40, &hit) == XUI_OK && hit.iCellId == cells[2]);
    CHECK(xuiSetRootWidget(context, NULL) == XUI_OK);
    xuiWidgetDestroy(view); xuiDocumentRendererRelease(renderer);
    xuiDocumentRelease(document);
    table_text_after_row_relocation(context, &proxy, target, 0);
    nested_cells(context);
    wide_table_clip(context, &proxy, target);
    bidi_table_tail(context);
    preferred_column_widths(context);
    if (argc > 1 && !strcmp(argv[1], "span")) {
        large_row_span(context, &proxy, target, 0);
        large_row_span(context, &proxy, target, 1);
    }
    xuiTestRecorderEnableRetainedText(&proxy);
    wide_table_clip(context, &proxy, target);
    table_text_after_row_relocation(context, &proxy, target, 0);
    table_text_after_row_relocation(context, &proxy, target, 1);
    xuiDestroy(context);
    proxy.hooks.surfaceDestroy(&proxy.hooks, target); proxy.hooks.fontDestroy(&proxy.hooks, font);
    puts("Unified Document table geometry: merged spans, fractionally aligned cell paint, renderer/view rect and padded-cell hit passed");
    return 0;
}
