#include "xui.h"
#include "xui_document_ui.h"
#include "xui_test_recorder.h"
#include <stdio.h>
#include <string.h>

enum { MATCHES = 2048, NEXT = 1, PREVIOUS = 0, REPLACE = 3 };
static char text[MATCHES * 7 + 1];
static int failures, checks;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } } while (0)
#define REQUIRE(c) do { int before = failures; CHECK(c); if (failures != before) goto done; } while (0)
#define OK(c) ((c) == XUI_OK)

typedef struct {
    xui_widget table;
    int tree_events, selection_events;
} probe_t;

static void audit_event(xui_context c, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
    probe_t* probe = user;
    (void)c;
    if (widget != probe->table) return;
    if (event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED) ++probe->tree_events;
    if (event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED) ++probe->selection_events;
}

static xui_widget child(xui_widget parent, xui_widget_type type, int n)
{
    for (xui_widget w = xuiWidgetGetFirstChild(parent); w; w = xuiWidgetGetNextSibling(w))
        if (xuiWidgetIsType(w, type) && n-- == 0) return w;
    return NULL;
}

static int frame(xui_context c)
{
    return OK(xuiDispatchPendingEvents(c)) && OK(xuiUpdate(c, .016f)) && OK(xuiLayout(c));
}

static int step_key(xui_context c, uint32_t modifiers)
{
    return OK(xuiInputKeyDown(c, XUI_KEY_F3, modifiers)) &&
        OK(xuiInputKeyUp(c, XUI_KEY_F3, modifiers)) && frame(c);
}

static int invoke(xui_context c, xui_widget button)
{
    xui_accessible_node_t node = {.iSize = sizeof(node)};
    return OK(xuiWidgetGetAccessibleNode(button, 0, &node)) &&
        OK(xuiWidgetPerformAccessibleAction(button, node.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL)) &&
        frame(c);
}

static int result_selected(xui_widget editor, xui_widget table, int row)
{
    xui_doc_range_t match, selection;
    int active = 0;
    return xuiTableViewGetSelectedRow(table) == row &&
        OK(xuiDocumentViewGetFindResult(editor, (uint64_t)row, &match, &active)) &&
        active && OK(xuiDocumentViewGetSelection(editor, &selection)) &&
        match.tAnchor.iNodeId == selection.tAnchor.iNodeId &&
        match.tAnchor.iOffset == selection.tAnchor.iOffset &&
        match.tCaret.iNodeId == selection.tCaret.iNodeId &&
        match.tCaret.iOffset == selection.tCaret.iOffset;
}

int main(void)
{
    const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
    xui_doc_editor_desc_t editor_desc = {.iSize = sizeof(editor_desc), .tView = {.iSize = sizeof(editor_desc.tView)}};
    xui_test_recorder_t proxy;
    xui_context c = NULL;
    xui_widget editor, window, body, input, replacement, next, previous, replace;
    xui_document doc = NULL;
    xui_font font = NULL;
    xui_doc_range_t scope;
    xui_scroll_model_t scroll;
    xui_accessible_node_t field = {.iSize = sizeof(field)};
    probe_t probe = {0};
    uint64_t count, revision;
    for (int i = 0; i < MATCHES; ++i) {
        memcpy(text + i * 7, "needle ", 7);
        if (i % 12 == 11) text[i * 7 + 6] = '\n';
    }
    xuiTestRecorderInit(&proxy);
    REQUIRE(OK(xuiCreateEx(&desc, &c)) && OK(xuiTestRecord(c, &proxy.hooks)));
    REQUIRE(OK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "probe.ttf", 14, 0)));
    REQUIRE(OK(xuiSetDefaultFont(c, font)) && OK(xuiInputViewport(c, 920, 660)));
    REQUIRE(OK(xuiDocumentCreate(NULL, &doc)));
    editor_desc.tView.pDocument = doc;
    REQUIRE(OK(xuiDocumentEditorCreate(c, &editor_desc, &editor)) && OK(xuiSetRootWidget(c, editor)));
    REQUIRE(OK(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, 920, 660})));
    REQUIRE(OK(xuiEditSetText(editor, text)) && OK(xuiDocumentEditorFlush(editor)) && frame(c));
    revision = xuiDocumentGetRevision(doc);
    REQUIRE(OK(xuiDocumentEditorOpenReplace(editor)) && frame(c));
    window = xuiDocumentEditorGetFindWindow(editor);
    REQUIRE(window && xuiWindowIsOpen(window));
    body = child(xuiWindowGetClientWidget(window), xuiScrollViewGetType(c), 0);
    REQUIRE(body);
    body = xuiScrollViewGetContentWidget(body);
    input = child(body, xuiInputGetType(c), 0);
    replacement = child(body, xuiInputGetType(c), 1);
    next = child(body, xuiButtonGetType(c), NEXT);
    previous = child(body, xuiButtonGetType(c), PREVIOUS);
    replace = child(body, xuiButtonGetType(c), REPLACE);
    probe.table = child(body, xuiTableViewGetType(c), 0);
    REQUIRE(input && replacement && next && previous && replace && probe.table);
    REQUIRE(OK(xuiSetAccessibilityEventCallback(c, audit_event, &probe)));
    REQUIRE(OK(xuiWidgetGetAccessibleNode(input, 0, &field)) &&
        OK(xuiWidgetSetAccessibleTextValue(input, field.iId, "needle")) && frame(c));
    REQUIRE(xuiTableViewGetRowCount(probe.table) == MATCHES && probe.tree_events == 1);
    REQUIRE(OK(xuiDocumentViewActivateFindResult(editor, MATCHES - 2, NULL)) && frame(c));
    REQUIRE(OK(xuiSetFocusWidget(c, input)) && frame(c));

    probe.tree_events = probe.selection_events = 0;
    REQUIRE(step_key(c, 0));
    CHECK(result_selected(editor, probe.table, MATCHES - 1));
    CHECK(OK(xuiTableViewGetScrollSnapshot(probe.table, &scroll)) && scroll.fScrollY > 0);
    REQUIRE(step_key(c, 0));
    CHECK(result_selected(editor, probe.table, 0));
    CHECK(OK(xuiTableViewGetScrollSnapshot(probe.table, &scroll)) && scroll.fScrollY == 0);
    REQUIRE(step_key(c, XUI_MOD_SHIFT));
    CHECK(result_selected(editor, probe.table, MATCHES - 1));
    REQUIRE(invoke(c, previous));
    CHECK(result_selected(editor, probe.table, MATCHES - 2));
    REQUIRE(invoke(c, next));
    CHECK(result_selected(editor, probe.table, MATCHES - 1));
    printf("Warm navigation: %d result structure events, %d result selection events\n",
        probe.tree_events, probe.selection_events);
    CHECK(probe.tree_events == 0 && probe.selection_events == 5);
    CHECK(xuiGetFocusWidget(c) == input && xuiDocumentGetRevision(doc) == revision);

    /* After a manual selection, seek from either edge, including equality. */
    {
        xui_doc_range_t hit, caret;
        REQUIRE(OK(xuiDocumentViewGetFindResult(editor, MATCHES / 2, &hit, NULL)));
        for (int back = 0; back <= 1; ++back) {
            caret.tAnchor = caret.tCaret = back ? hit.tCaret : hit.tAnchor;
            REQUIRE(OK(xuiDocumentViewSetSelection(editor, &caret)) &&
                step_key(c, back ? XUI_MOD_SHIFT : 0));
            CHECK(result_selected(editor, probe.table, MATCHES / 2));
        }
    }
    probe.tree_events = 0;
    REQUIRE(OK(xuiDocumentViewGetFindResult(editor, 0, &scope, NULL)));
    REQUIRE(OK(xuiDocumentViewSetFindScope(editor, &scope)) && frame(c));
    CHECK(xuiTableViewGetRowCount(probe.table) == 1 && probe.tree_events == 1);
    REQUIRE(OK(xuiDocumentViewSetFindScope(editor, NULL)) && frame(c));
    CHECK(xuiTableViewGetRowCount(probe.table) == MATCHES && probe.tree_events == 2);
    REQUIRE(OK(xuiDocumentViewClearFind(editor)) && frame(c));
    CHECK(OK(xuiDocumentViewGetFindResultCount(editor, &count)) && count == MATCHES && probe.tree_events == 3);
    CHECK(frame(c) && probe.tree_events == 3);
    REQUIRE(OK(xuiInputSetText(input, "unseen")) && frame(c));
    CHECK(xuiTableViewGetRowCount(probe.table) == 0 && probe.tree_events == 4);
    REQUIRE(OK(xuiInputSetText(input, "needle")) && frame(c));
    CHECK(xuiTableViewGetRowCount(probe.table) == MATCHES && probe.tree_events == 5);

    probe.tree_events = 0;
    REQUIRE(OK(xuiDocumentViewActivateFindResult(editor, 0, NULL)));
    REQUIRE(OK(xuiInputSetText(replacement, "changed")) && frame(c));
    REQUIRE(invoke(c, replace) && OK(xuiDocumentEditorFlush(editor)) && frame(c));
    CHECK(xuiDocumentGetRevision(doc) > revision);
    CHECK(xuiTableViewGetRowCount(probe.table) == MATCHES - 1 && probe.tree_events == 1);
    CHECK(frame(c) && probe.tree_events == 1);

    REQUIRE(OK(xuiWindowSetOpen(window, 0)) && frame(c));
    REQUIRE(OK(xuiDocumentViewClearFind(editor)) && frame(c));
    CHECK(OK(xuiDocumentViewGetFindResultCount(editor, &count)) && count == 0);
    REQUIRE(OK(xuiDocumentEditorOpenReplace(editor)) && frame(c));
    CHECK(xuiDocumentEditorGetFindWindow(editor) == window && xuiGetFocusWidget(c) == input);
    REQUIRE(OK(xuiWidgetSetAccessibleTextValue(input, field.iId, "needle")) && frame(c));
    CHECK(xuiTableViewGetRowCount(probe.table) == MATCHES - 1);
done:
    if (c) CHECK(OK(xuiDestroyChecked(c)));
    if (doc) xuiDocumentRelease(doc);
    if (font) proxy.hooks.fontDestroy(&proxy.hooks, font);
    printf("Document Find result navigation: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
