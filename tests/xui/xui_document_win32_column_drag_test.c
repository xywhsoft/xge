#include "xge.h"
#include "xui_document_ui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum { WIDTH = 480, HEIGHT = 240, FIRST_WIDTH = 124, SECOND_WIDTH = 138 };

typedef struct {
    xui_document document;
    xui_doc_node_id table, first_cell, second_text;
} table_fixture;

typedef struct {
    HWND window;
    xui_context context;
    xui_widget editor;
    table_fixture table;
    xui_doc_position_t caret;
} fixture;

static const char* scenario;
static unsigned checks, failures;
#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s: setup failed at line %d: %s\n", scenario, __LINE__, #expr); exit(2); \
} } while (0)
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    ++failures; fprintf(stderr, "%s: line %d: %s\n", scenario, __LINE__, #expr); \
} } while (0)

static xui_doc_node_id child(xui_document_snapshot snapshot, xui_doc_node_id parent,
    unsigned index)
{
    xui_doc_node_id id = 0;
    REQUIRE(xuiDocumentSnapshotGetChild(snapshot, parent, index, &id) == XUI_OK);
    return id;
}

static table_fixture make_table(void)
{
    table_fixture table = {0};
    xui_document_transaction transaction = NULL;
    xui_document_snapshot snapshot = NULL;
    xui_doc_node_id row, second;
    REQUIRE(xuiDocumentCreate(NULL, &table.document) == XUI_OK);
    REQUIRE(xuiDocumentBeginTransaction(table.document, NULL, &transaction) == XUI_OK);
    REQUIRE(xuiDocumentTxnInsertTable(transaction, XUI_DOCUMENT_ROOT, 0, 2, 2, 0,
        &table.table) == XUI_OK);
    REQUIRE(xuiDocumentTxnSetTableColumnWidth(transaction, table.table, 0, FIRST_WIDTH) == XUI_OK);
    REQUIRE(xuiDocumentTxnSetTableColumnWidth(transaction, table.table, 1, SECOND_WIDTH) == XUI_OK);
    REQUIRE(xuiDocumentTxnCommit(transaction, NULL) == XUI_OK);
    xuiDocumentTxnRelease(transaction);
    REQUIRE(xuiDocumentClearHistory(table.document) == XUI_OK);
    REQUIRE(xuiDocumentAcquireSnapshot(table.document, &snapshot) == XUI_OK);
    row = child(snapshot, table.table, 0);
    table.first_cell = child(snapshot, row, 0);
    second = child(snapshot, row, 1);
    table.second_text = child(snapshot, child(snapshot, second, 0), 0);
    xuiDocumentSnapshotRelease(snapshot);
    return table;
}

static void pump(const fixture* f)
{
    REQUIRE(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
    REQUIRE(xuiDispatchPendingEvents(f->context) == XUI_OK);
}

static void mouse(const fixture* f, UINT message, WPARAM flags, POINT point, int dx)
{
    SendMessageW(f->window, message, flags, MAKELPARAM(point.x + dx, point.y));
    pump(f);
}

static POINT press(fixture* f)
{
    xui_doc_cell_hit_t cell = {.iSize = sizeof(cell)};
    POINT point;
    REQUIRE(xuiDocumentViewGetCellRect(f->editor, f->table.first_cell, &cell) == XUI_OK);
    point.x = (LONG)lround(cell.tBounds.x + cell.tBounds.width);
    point.y = (LONG)lround(cell.tBounds.y + cell.tBounds.height / 2);
    mouse(f, WM_MOUSEMOVE, 0, point, 0);
    mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, point, 0);
    REQUIRE(GetCapture() == f->window && xuiGetPointerCapture(f->context) == f->editor);
    return point;
}

static int uncaptured(const fixture* f)
{
    return !GetCapture() && !xuiGetPointerCapture(f->context);
}

static void widths(const table_fixture* table, float expected)
{
    xui_document_snapshot snapshot = NULL;
    float first, second;
    REQUIRE(xuiDocumentAcquireSnapshot(table->document, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotGetTableColumnWidth(snapshot, table->table, 0, &first) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotGetTableColumnWidth(snapshot, table->table, 1, &second) == XUI_OK);
    ++checks;
    if (fabsf(first - expected) > .01f || fabsf(second - SECOND_WIDTH) > .01f) {
        ++failures;
        fprintf(stderr, "%s: widths %.2f/%.2f, expected %.2f/%d\n",
            scenario, first, second, expected, SECOND_WIDTH);
    }
    xuiDocumentSnapshotRelease(snapshot);
}

static int same_caret(const xui_doc_position_t* a, const xui_doc_position_t* b, uint64_t revision)
{
    return a->iDocumentId == b->iDocumentId && a->iRevision == revision &&
        a->iKind == b->iKind && a->iNodeId == b->iNodeId &&
        a->iOffset == b->iOffset && a->iAffinity == b->iAffinity;
}

static void check_selection(const fixture* f)
{
    xui_doc_range_t range;
    uint64_t revision = xuiDocumentGetRevision(f->table.document);
    REQUIRE(xuiDocumentViewGetSelection(f->editor, &range) == XUI_OK);
    CHECK(same_caret(&range.tAnchor, &f->caret, revision) &&
        same_caret(&range.tCaret, &f->caret, revision));
}

static void check_history(fixture* f, float final_width)
{
    if (final_width == FIRST_WIDTH) {
        CHECK(!xuiDocumentEditorCanExecute(f->editor, XUI_DOC_EDIT_UNDO));
        return;
    }
    CHECK(xuiDocumentEditorExecute(f->editor, XUI_DOC_EDIT_UNDO) == XUI_OK);
    widths(&f->table, FIRST_WIDTH);
    CHECK(!xuiDocumentEditorCanExecute(f->editor, XUI_DOC_EDIT_UNDO));
    CHECK(xuiDocumentEditorExecute(f->editor, XUI_DOC_EDIT_REDO) == XUI_OK);
    widths(&f->table, final_width);
    check_selection(f);
}

static void check_rectangle(const fixture* f, const char* stage, unsigned column, unsigned columns)
{
    xui_doc_table_selection_t selected = {.iSize = sizeof(selected)};
    int result = xuiDocumentViewGetTableSelection(f->editor, &selected);
    ++checks;
    if (result != XUI_OK || selected.iTableId != f->table.table ||
        selected.iRow != 0 || selected.iRows != 2 ||
        selected.iColumn != column || selected.iColumns != columns) {
        ++failures;
        fprintf(stderr, "%s: %s selection result %d, row %u+%u column %u+%u, expected row 0+2 column %u+%u\n",
            scenario, stage, result, selected.iRow, selected.iRows, selected.iColumn,
            selected.iColumns, column, columns);
    }
}

static void extend_rectangle(const fixture* f, int key)
{
    xui_event_t event = {.iSize = sizeof(event), .iType = XUI_EVENT_KEY_DOWN,
        .pTarget = f->editor, .iKey = key, .iModifiers = XUI_MOD_ALT | XUI_MOD_SHIFT};
    REQUIRE(xuiDispatchEvent(f->context, &event) == XUI_OK);
}

static void resize_with_rectangle(fixture* f)
{
    f->table = make_table();
    xui_doc_table_selection_t selected = {.iSize = sizeof(selected), .iTableId = f->table.table,
        .iRow = 1, .iColumn = 1, .iRows = 1, .iColumns = 1};
    REQUIRE(xuiDocumentViewSetDocument(f->editor, f->table.document) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);
    REQUIRE(xuiDocumentViewSetTableSelection(f->editor, &selected) == XUI_OK);
    extend_rectangle(f, XUI_KEY_LEFT);
    extend_rectangle(f, XUI_KEY_UP);
    check_rectangle(f, "before drag", 0, 2);

    POINT edge = press(f);
    mouse(f, WM_MOUSEMOVE, MK_LBUTTON, edge, 12);
    widths(&f->table, FIRST_WIDTH + 12);
    check_rectangle(f, "after move", 0, 2);
    mouse(f, WM_LBUTTONUP, 0, edge, 44);
    CHECK(uncaptured(f));
    widths(&f->table, FIRST_WIDTH + 44);
    check_rectangle(f, "after release", 0, 2);
    extend_rectangle(f, XUI_KEY_RIGHT);
    check_rectangle(f, "extend after release", 1, 1);

    CHECK(xuiDocumentEditorExecute(f->editor, XUI_DOC_EDIT_UNDO) == XUI_OK);
    widths(&f->table, FIRST_WIDTH);
    CHECK(!xuiDocumentEditorCanExecute(f->editor, XUI_DOC_EDIT_UNDO));
    check_rectangle(f, "after undo", 0, 2);
    extend_rectangle(f, XUI_KEY_RIGHT);
    check_rectangle(f, "extend after undo", 1, 1);
    REQUIRE(xuiDocumentViewSetTableSelection(f->editor, NULL) == XUI_OK);
    CHECK(xuiDocumentEditorExecute(f->editor, XUI_DOC_EDIT_REDO) == XUI_OK);
    widths(&f->table, FIRST_WIDTH + 44);
    check_rectangle(f, "after redo", 0, 2);
    extend_rectangle(f, XUI_KEY_RIGHT);
    check_rectangle(f, "extend after redo", 1, 1);
    xuiDocumentRelease(f->table.document);
}

enum drag_case { RELEASE_ONLY, MOVE_THEN_RELEASE, SAME_RELEASE, STATIONARY,
    CAPTURE_LOST, READ_ONLY, REBIND };

static void run_case(fixture* f, enum drag_case kind)
{
    xui_doc_range_t selection;
    table_fixture replacement = {0};
    uint64_t revision;
    float expected = FIRST_WIDTH;
    int moved = kind == MOVE_THEN_RELEASE || kind == SAME_RELEASE;
    int dx = kind == STATIONARY ? 0 : kind == SAME_RELEASE ? 12 : 44;
    unsigned revisions = 0;

    f->table = make_table();
    REQUIRE(xuiDocumentViewSetDocument(f->editor, f->table.document) == XUI_OK);
    revision = xuiDocumentGetRevision(f->table.document);
    f->caret = (xui_doc_position_t){.iSize = sizeof(f->caret), .iKind = XUI_DOC_POSITION_TEXT,
        .iDocumentId = xuiDocumentGetIdentity(f->table.document), .iRevision = revision,
        .iNodeId = f->table.second_text, .iAffinity = XUI_DOC_AFTER};
    selection.tAnchor = selection.tCaret = f->caret;
    REQUIRE(xuiDocumentViewSetSelection(f->editor, &selection) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);

    POINT edge = press(f);
    if (moved) {
        mouse(f, WM_MOUSEMOVE, MK_LBUTTON, edge, 12);
        widths(&f->table, FIRST_WIDTH + 12);
        CHECK(xuiDocumentGetRevision(f->table.document) == revision + 1);
    }
    if (kind == CAPTURE_LOST) {
        SendMessageW(f->window, WM_CANCELMODE, 0, 0);
        pump(f);
        CHECK(uncaptured(f));
    } else if (kind == READ_ONLY) {
        REQUIRE(xuiDocumentEditorSetReadOnly(f->editor, 1) == XUI_OK);
        CHECK(!xuiGetPointerCapture(f->context));
    } else if (kind == REBIND) {
        replacement = make_table();
        REQUIRE(xuiDocumentViewSetDocument(f->editor, replacement.document) == XUI_OK);
        CHECK(!xuiGetPointerCapture(f->context));
    } else if (kind != STATIONARY) {
        expected += dx;
        revisions = moved && kind == MOVE_THEN_RELEASE ? 2 : 1;
    }

    mouse(f, WM_LBUTTONUP, 0, edge, dx);
    CHECK(uncaptured(f));
    widths(&f->table, expected);
    CHECK(xuiDocumentGetRevision(f->table.document) == revision + revisions);
    if (kind == READ_ONLY) REQUIRE(xuiDocumentEditorSetReadOnly(f->editor, 0) == XUI_OK);
    if (kind == REBIND) {
        CHECK(xuiDocumentViewGetDocument(f->editor) == replacement.document);
        widths(&replacement, FIRST_WIDTH);
        CHECK(!xuiDocumentEditorCanExecute(f->editor, XUI_DOC_EDIT_UNDO));
        xuiDocumentRelease(replacement.document);
    } else {
        check_selection(f);
        check_history(f, expected);
    }
    xuiDocumentRelease(f->table.document);
}

static int frame(void* user)
{
    static const char* names[] = {"release without move", "release past last move",
        "release at last move", "stationary click", "native capture loss",
        "read-only transition", "document rebind"};
    fixture f = {.window = (HWND)xgePlatformNativeHandle()};
    xui_proxy_t proxy = xuiProxyXge();
    xui_font font = NULL;
    xui_document initial = NULL;
    xui_doc_editor_desc_t desc = {.iSize = sizeof(desc), .iMode = XUI_DOC_VISUAL};

    REQUIRE(f.window && IsWindow(f.window));
    SetFocus(f.window);
    REQUIRE(GetFocus() == f.window);
    REQUIRE(xuiCreate(&f.context) == XUI_OK);
    REQUIRE(xuiSetProxy(f.context, &proxy) == XUI_OK);
    REQUIRE(proxy.fontLoadFile(&proxy, &font, user, 18, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(f.context, font) == XUI_OK);
    REQUIRE(xuiDocumentCreate(NULL, &initial) == XUI_OK);
    desc.tView.iSize = sizeof(desc.tView);
    desc.tView.pDocument = initial;
    desc.tView.tRenderer.iSize = sizeof(desc.tView.tRenderer);
    desc.tView.tRenderer.tFonts = (xui_doc_font_set_t){font, font, font, font, font};
    REQUIRE(xuiDocumentEditorCreate(f.context, &desc, &f.editor) == XUI_OK);
    xuiDocumentRelease(initial);
    REQUIRE(xuiSetViewportSize(f.context, WIDTH, HEIGHT) == XUI_OK);
    REQUIRE(xuiSetRootWidget(f.context, f.editor) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(f.editor, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
    REQUIRE(xuiSetFocusWidget(f.context, f.editor) == XUI_OK);
    pump(&f);
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        scenario = names[i];
        run_case(&f, (enum drag_case)i);
    }
    scenario = "resize with reverse cell selection";
    resize_with_rectangle(&f);
    xuiDestroy(f.context);
    proxy.fontDestroy(&proxy, font);
    xgeQuit();
    return XGE_OK;
}

int main(int argc, char** argv)
{
    xge_desc_t desc = {.sTitle = "DocumentEditor Win32 column drag", .iWidth = WIDTH,
        .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
    scenario = "initialization";
    REQUIRE(argc == 2);
    REQUIRE(xgeInit(&desc) == XGE_OK);
    REQUIRE(xgeRun(frame, argv[1]) == XGE_OK);
    xgeUnit();
    REQUIRE(checks > 0);
    printf("DocumentEditor Win32 column drag: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
