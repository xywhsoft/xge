#include "xui_document_ui.h"
#include "xui_test_proxy.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static xui_document markdown(const char* text)
{
    xui_doc_desc_t desc = {0}; xui_document document;
    desc.iSize = sizeof(desc); desc.iProfile = XUI_DOCUMENT_MARKDOWN;
    CHECK(xuiDocumentCreate(&desc, &document) == XUI_OK);
    CHECK(xuiDocumentLoadMarkdown(document, text, strlen(text)) == XUI_OK);
    return document;
}

static void count_change(xui_document document, xui_document_change_set changes, void* user)
{
    (void)document; (void)changes;
    ++*(unsigned*)user;
}

static void document_default_noop(void)
{
    xui_document document; xui_document_transaction txn; xui_document_snapshot saved;
    xui_doc_node_desc_t heading = {0}; xui_doc_attributes_t defaults = {0};
    xui_document_change_set change = NULL; xui_doc_stats_t before = {0}, after = {0};
    uint64_t id, revision, subscription; unsigned notifications = 0;

    CHECK(xuiDocumentCreate(NULL, &document) == XUI_OK);
    CHECK(xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    heading.iSize = sizeof(heading); heading.iKind = XUI_DOC_HEADING;
    CHECK(xuiDocumentTxnInsertNode(txn, 1, 0, &heading, &id) == XUI_OK);
    CHECK(xuiDocumentTxnCommit(txn, NULL) == XUI_OK);
    xuiDocumentTxnRelease(txn);
    CHECK(xuiDocumentClearHistory(document) == XUI_OK);
    CHECK(xuiDocumentAcquireSnapshot(document, &saved) == XUI_OK);
    CHECK(xuiDocumentMarkSaved(document, saved) == XUI_OK);
    CHECK(xuiDocumentSubscribe(document, count_change, &notifications, &subscription) == XUI_OK);
    revision = xuiDocumentGetRevision(document);
    CHECK(xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    before.iSize = sizeof(before); after.iSize = sizeof(after);
    CHECK(xuiDocumentGetStats(document, &before) == XUI_OK);
    CHECK(xuiDocumentTxnSetAttributes(txn, id, &defaults) == XUI_OK);
    CHECK(xuiDocumentTxnCommit(txn, &change) == XUI_OK);
    CHECK(xuiDocumentGetStats(document, &after) == XUI_OK);
    CHECK(change == NULL && notifications == 0 && xuiDocumentGetRevision(document) == revision);
    CHECK(!xuiDocumentIsDirty(document) && !xuiDocumentCanUndo(document));
    CHECK(after.iAllocations == before.iAllocations);
    xuiDocumentTxnRelease(txn);
    xuiDocumentUnsubscribe(document, subscription);
    xuiDocumentSnapshotRelease(saved);
    xuiDocumentRelease(document);
}

static void expect_source(xui_document document, const char* expected)
{
    xui_document_snapshot snapshot; char buffer[64]; uint64_t length;
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    CHECK(xuiDocumentSnapshotCopySource(snapshot, buffer, sizeof(buffer), &length) == XUI_OK);
    CHECK(length == strlen(expected) && strcmp(buffer, expected) == 0);
    xuiDocumentSnapshotRelease(snapshot);
}

static void document_markdown_defaults(void)
{
    xui_document document = markdown("word\n"); xui_document_transaction txn;
    xui_document_snapshot snapshot; xui_doc_node_id block, text;
    xui_doc_attributes_t attrs = {0};

    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    CHECK(xuiDocumentSnapshotGetChild(snapshot, 1, 0, &block) == XUI_OK);
    CHECK(xuiDocumentSnapshotGetChild(snapshot, block, 0, &text) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    CHECK(xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    attrs.iMarks = XUI_DOC_BOLD;
    CHECK(xuiDocumentTxnSetAttributes(txn, text, &attrs) == XUI_OK);
    CHECK(xuiDocumentTxnCommit(txn, NULL) == XUI_OK);
    xuiDocumentTxnRelease(txn);
    expect_source(document, "**word**\n");
    CHECK(xuiDocumentUndo(document, NULL) == XUI_OK);
    expect_source(document, "word\n");
    CHECK(xuiDocumentRedo(document, NULL) == XUI_OK);
    expect_source(document, "**word**\n");
    xuiDocumentRelease(document);
}

static xui_context widget_context(xui_test_proxy_state_t* proxy, xui_font* font)
{
    xui_context context;
    xuiTestProxyInit(proxy);
    CHECK(xuiCreate(&context) == XUI_OK);
    CHECK(xuiSetProxy(context, &proxy->tProxy) == XUI_OK);
    CHECK(proxy->tProxy.fontLoadFile(&proxy->tProxy, font, "test.ttf", 14, 0) == XUI_OK);
    CHECK(xuiSetDefaultFont(context, *font) == XUI_OK);
    return context;
}

static int same_position(const xui_doc_position_t* a, const xui_doc_position_t* b)
{
    return a->iDocumentId == b->iDocumentId && a->iRevision == b->iRevision &&
        a->iKind == b->iKind && a->iNodeId == b->iNodeId &&
        a->iOffset == b->iOffset && a->iAffinity == b->iAffinity;
}

typedef struct view_link_clicks {
    unsigned count;
    xui_doc_node_id node;
    char resource[32];
} view_link_clicks;

static void view_link_activate(xui_widget widget, xui_doc_node_id node,
    const char* resource, void* user)
{
    view_link_clicks* clicks = user;
    (void)widget;
    ++clicks->count;
    clicks->node = node;
    snprintf(clicks->resource, sizeof(clicks->resource), "%s", resource ? resource : "");
}

static void view_link_pointer(xui_context context, int down, int x, int y)
{
    const int left = XUI_POINTER_BUTTON_LEFT;
    CHECK((down ? xuiInputPointerDown : xuiInputPointerUp)(context, x, y, left,
        down ? left : 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
}

static void view_link_hit(const char* scenario)
{
    xui_test_proxy_state_t proxy; xui_font font;
    xui_context context = widget_context(&proxy, &font);
    int wrapped = strcmp(scenario, "view-link-wrapped-scroll") == 0;
    xui_document document = markdown(wrapped ?
        "above\n\n[abcdefghij klm](/target)\n\nbelow\n\nlast\n" : "[go](/target)\n");
    xui_doc_view_desc_t desc = {0}; xui_widget view;
    xui_doc_position_t hit, nearest;
    xui_doc_range_t selection;
    view_link_clicks clicks = {0};
    int whitespace = strcmp(scenario, "view-link-padding") != 0;
    int cursor_only = strcmp(scenario, "view-link-cursor") == 0;
    int width = wrapped ? 96 : 200, height = wrapped ? 48 : 64;
    int miss_x = wrapped ? 70 : whitespace ? 110 : 4;

    desc.iSize = sizeof(desc); desc.pDocument = document;
    desc.bDisableSelection = cursor_only;
    desc.onActivate = view_link_activate; desc.pUser = &clicks;
    CHECK(xuiDocumentViewCreate(context, &desc, &view) == XUI_OK);
    CHECK(xuiSetRootWidget(context, view) == XUI_OK);
    CHECK(xuiWidgetSetPadding(view, (xui_thickness_t){8, 8, 8, 8}) == XUI_OK);
    CHECK(xuiWidgetSetRect(view, (xui_rect_t){0, 0, (float)width, (float)height}) == XUI_OK);
    CHECK(xuiInputViewport(context, width, height) == XUI_OK);
    CHECK(xuiUpdate(context, .016f) == XUI_OK);
    if (wrapped) {
        double scroll_x, scroll_y;
        /* Show the short continuation line; miss_x is past its end but
         * still falls inside the first line's horizontal extent. */
        CHECK(xuiDocumentViewSetScroll(view, 0, 36) == XUI_OK);
        CHECK(xuiDocumentViewGetScroll(view, &scroll_x, &scroll_y) == XUI_OK &&
            scroll_x == 0 && scroll_y == 36);
    }
    CHECK(xuiDocumentViewHitTest(view, 12, 15, &hit) == XUI_OK &&
        hit.iKind == XUI_DOC_POSITION_TEXT && (!wrapped || hit.iOffset >= 11));
    CHECK(xuiDocumentViewHitTest(view, miss_x, 15, &nearest) == XUI_OK &&
        nearest.iNodeId == hit.iNodeId && nearest.iOffset != hit.iOffset);
    CHECK(xuiQueryCursor(context, 12, 15) == XUI_CURSOR_HAND);
    view_link_pointer(context, 1, 12, 15);
    view_link_pointer(context, 0, 12, 15);
    CHECK(clicks.count == 1 && clicks.node == hit.iNodeId &&
        strcmp(clicks.resource, "/target") == 0);

    if (cursor_only) {
        CHECK(xuiQueryCursor(context, miss_x, 15) == XUI_CURSOR_ARROW);
    } else if (whitespace) {
        view_link_pointer(context, 1, miss_x, 15);
        view_link_pointer(context, 0, miss_x, 15);
        CHECK(xuiDocumentViewGetSelection(view, &selection) == XUI_OK &&
            same_position(&selection.tAnchor, &nearest) &&
            same_position(&selection.tCaret, &nearest));
        CHECK(clicks.count == 1);
        CHECK(xuiQueryCursor(context, miss_x, 15) == XUI_CURSOR_IBEAM);
    } else {
        view_link_pointer(context, 1, 12, 15);
        CHECK(xuiGetPointerCapture(context) == view);
        view_link_pointer(context, 0, miss_x, 15);
        CHECK(xuiGetPointerCapture(context) == NULL);
        CHECK(clicks.count == 1);
    }
    xuiWidgetDestroy(view);
    xuiDocumentRelease(document);
    xuiDestroy(context);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
}

static void view_affinity(uint32_t mode)
{
    xui_test_proxy_state_t proxy; xui_font font;
    xui_context context = widget_context(&proxy, &font);
    xui_document document = markdown("`aa` **bb**\n\ncc\n"); xui_document_snapshot snapshot;
    xui_doc_view_desc_t desc = {0}; xui_widget view;
    xui_doc_range_t range = {0}, selected, scope, expected; int mapping;

    desc.iSize = sizeof(desc); desc.pDocument = document;
    CHECK(xuiDocumentViewCreate(context, &desc, &view) == XUI_OK);
    CHECK(xuiDocumentViewSetMode(view, mode) == XUI_OK);
    range.tAnchor.iSize = sizeof(range.tAnchor);
    range.tAnchor.iDocumentId = xuiDocumentGetIdentity(document);
    range.tAnchor.iRevision = xuiDocumentGetRevision(document);
    range.tAnchor.iNodeId = 1; range.tAnchor.iKind = XUI_DOC_POSITION_SOURCE;
    range.tCaret = range.tAnchor;
    range.tAnchor.iOffset = 7; range.tAnchor.iAffinity = XUI_DOC_AFTER;
    range.tCaret.iOffset = 4; range.tCaret.iAffinity = XUI_DOC_BEFORE;
    CHECK(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    CHECK(xuiDocumentSourceToPositionEx(snapshot, 7, XUI_DOC_AFTER, &expected.tAnchor, &mapping) == XUI_OK);
    CHECK(xuiDocumentSourceToPositionEx(snapshot, 4, XUI_DOC_BEFORE, &expected.tCaret, &mapping) == XUI_OK);
    CHECK(xuiDocumentViewSetSelection(view, &range) == XUI_OK);
    CHECK(xuiDocumentViewSetFindScope(view, &range) == XUI_OK);
    CHECK(xuiDocumentViewSetMode(view, XUI_DOC_VISUAL) == XUI_OK);
    CHECK(xuiDocumentViewGetSelection(view, &selected) == XUI_OK);
    CHECK(xuiDocumentViewGetFindScope(view, &scope) == XUI_OK);
    CHECK(same_position(&selected.tAnchor, &expected.tAnchor) && same_position(&selected.tCaret, &expected.tCaret));
    CHECK(same_position(&scope.tAnchor, &expected.tAnchor) && same_position(&scope.tCaret, &expected.tCaret));
    xuiDocumentSnapshotRelease(snapshot);
    xuiWidgetDestroy(view);
    xuiDocumentRelease(document);
    xuiDestroy(context);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
}

typedef struct view_drop_probe {
    xui_widget view;
    xui_document next;
    size_t refs;
    unsigned drops;
    int saw_current_selection;
} view_drop_probe;

static bool view_drop_hold(const void* data)
{
    ++((view_drop_probe*)data)->refs;
    return true;
}
static bool view_drop_count(const void* data, size_t* count)
{
    *count = ((const view_drop_probe*)data)->refs;
    return true;
}
static bool view_drop_trace(const void* data, xrtownershipvisitor visit, void* user)
{
    (void)data; (void)visit; (void)user;
    return true;
}
static bool view_drop_callback(const void* data)
{
    view_drop_probe* probe = (view_drop_probe*)data; xui_doc_range_t range;
    --probe->refs; ++probe->drops;
    probe->saw_current_selection = xuiDocumentViewGetDocument(probe->view) == probe->next &&
        xuiDocumentViewGetSelection(probe->view, &range) == XUI_OK &&
        range.tAnchor.iDocumentId == xuiDocumentGetIdentity(probe->next) &&
        range.tCaret.iDocumentId == range.tAnchor.iDocumentId;
    return false;
}
static int view_drop_notify(xui_document document, xui_document_change_set changes, void* user)
{
    (void)document; (void)changes; (void)user;
    return XUI_OK;
}

static void view_rebind_drop(void)
{
    static const xrtownershipops ops = {view_drop_count, view_drop_trace};
    xui_test_proxy_state_t proxy; xui_font font; xui_document first;
    xui_context context = widget_context(&proxy, &font);
    view_drop_probe probe = {.refs = 1};
    xui_callback_owner_t owner = {{&probe, &ops}, view_drop_hold, view_drop_callback};
    xui_doc_view_desc_t desc = {0}; xui_doc_range_t selection; uint64_t token;

    CHECK(xuiDocumentCreateOwned(NULL, &first) == XUI_OK);
    CHECK(xuiDocumentCreateOwned(NULL, &probe.next) == XUI_OK);
    CHECK(xuiDocumentSubscribeOwned(first, view_drop_notify, NULL, &owner, &token) == XUI_OK);
    desc.iSize = sizeof(desc); desc.pDocument = first;
    CHECK(xuiDocumentViewCreate(context, &desc, &probe.view) == XUI_OK);
    CHECK(xuiDocumentReleaseChecked(first) == XUI_OK && probe.drops == 0);
    CHECK(xuiDocumentViewSetDocument(probe.view, probe.next) == XUI_ERROR_CALLBACK_FAILED);
    CHECK(probe.drops == 1 && probe.refs == 1 && probe.saw_current_selection);
    CHECK(xuiDocumentViewGetSelection(probe.view, &selection) == XUI_OK);
    CHECK(selection.tCaret.iDocumentId == xuiDocumentGetIdentity(probe.next));
    CHECK(xuiDocumentViewSetSelection(probe.view, &selection) == XUI_OK);
    xuiWidgetDestroy(probe.view);
    CHECK(xuiDocumentReleaseChecked(probe.next) == XUI_OK);
    xuiDestroy(context);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
}

static void editor_rebind_format(void)
{
    xui_test_proxy_state_t proxy; xui_font font;
    xui_context context = widget_context(&proxy, &font);
    xui_document first, second; xui_document_snapshot snapshot;
    xui_doc_editor_desc_t desc = {0}; xui_widget editor;
    xui_doc_text_style_t style = {0}; xui_doc_node_info_t node = {0};
    xui_doc_node_id block, text; char buffer[8]; uint64_t length;

    CHECK(xuiDocumentCreate(NULL, &first) == XUI_OK);
    CHECK(xuiDocumentCreate(NULL, &second) == XUI_OK);
    desc.iSize = sizeof(desc); desc.tView.iSize = sizeof(desc.tView); desc.tView.pDocument = first;
    CHECK(xuiDocumentEditorCreate(context, &desc, &editor) == XUI_OK);
    CHECK(xuiDocumentEditorSetMarks(editor, XUI_DOC_BOLD, 0) == XUI_OK);
    style.iSize = sizeof(style); style.fFontSize = 26;
    CHECK(xuiDocumentEditorSetTextStyle(editor, XUI_DOC_TEXT_STYLE_FONT_SIZE, &style) == XUI_OK);
    CHECK(xuiDocumentViewSetDocument(editor, second) == XUI_OK);
    CHECK(xuiDocumentViewGetDocument(editor) == second);
    CHECK(xuiDocumentEditorInsertText(editor, "new", 3) == XUI_OK);
    CHECK(!xuiDocumentIsDirty(first));
    CHECK(xuiDocumentAcquireSnapshot(second, &snapshot) == XUI_OK);
    CHECK(xuiDocumentSnapshotGetChild(snapshot, 1, 0, &block) == XUI_OK);
    CHECK(xuiDocumentSnapshotGetChild(snapshot, block, 0, &text) == XUI_OK);
    CHECK(xuiDocumentSnapshotCopyText(snapshot, text, buffer, sizeof(buffer), &length) == XUI_OK);
    CHECK(length == 3 && !strcmp(buffer, "new"));
    node.iSize = sizeof(node);
    CHECK(xuiDocumentSnapshotGetNode(snapshot, text, &node) == XUI_OK);
    CHECK(node.tAttributes.iMarks == 0 && node.tAttributes.fFontSize == 0);
    CHECK(!xuiDocumentCanUndo(first) && xuiDocumentCanUndo(second));
    xuiDocumentSnapshotRelease(snapshot);
    xuiWidgetDestroy(editor);
    xuiDocumentRelease(second);
    xuiDocumentRelease(first);
    xuiDestroy(context);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
}

int main(int argc, char** argv)
{
    CHECK(argc == 2);
    if (!strcmp(argv[1], "document-default-noop")) document_default_noop();
    else if (!strcmp(argv[1], "document-markdown-defaults")) document_markdown_defaults();
    else if (!strcmp(argv[1], "view-source-affinity")) view_affinity(XUI_DOC_SOURCE_TEXT);
    else if (!strcmp(argv[1], "view-live-affinity")) view_affinity(XUI_DOC_LIVE_MARKDOWN);
    else if (!strcmp(argv[1], "view-link-cursor") || !strcmp(argv[1], "view-link-whitespace") ||
        !strcmp(argv[1], "view-link-padding") || !strcmp(argv[1], "view-link-wrapped-scroll"))
        view_link_hit(argv[1]);
    else if (!strcmp(argv[1], "view-rebind-drop")) view_rebind_drop();
    else if (!strcmp(argv[1], "editor-rebind-format")) editor_rebind_format();
    else CHECK(!"unknown test case");
    printf("PASS %s\n", argv[1]);
    return 0;
}
