#include "xui_document_ui.h"
#include "xui_test_recorder.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(2); \
} } while (0)

static const int left = XUI_POINTER_BUTTON_LEFT;
static const int right = XUI_POINTER_BUTTON_RIGHT;
static const int link_x = 12, blank_x = 120, row_y = 15;
static unsigned failures;

typedef struct link_probe {
    xui_widget view;
    xui_doc_node_id node;
    unsigned calls;
} link_probe;

static void activate(xui_widget view, xui_doc_node_id node, const char* resource, void* user)
{
    link_probe* probe = user;
    CHECK(view == probe->view && node == probe->node && resource && !strcmp(resource, "/target"));
    ++probe->calls;
}

static void pointer(xui_context context, int down, int x, int button, uint32_t buttons)
{
    CHECK((down ? xuiInputPointerDown : xuiInputPointerUp)(context, x, row_y,
        button, buttons) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
}

static void expect(xui_context context, const link_probe* probe, const char* step,
    unsigned calls, xui_widget capture)
{
    xui_widget actual = xuiGetPointerCapture(context);
    int ok = probe->calls == calls && actual == capture;
    printf("%s: %s (activations %u/%u, capture %s/%s)\n", ok ? "PASS" : "FAIL", step,
        probe->calls, calls, actual == probe->view ? "view" : actual ? "other" : "none",
        capture ? "view" : "none");
    if (!ok) ++failures;
}

static void exercise(int selectable, int chord)
{
    static const char source[] = "[linked text](/target)\n";
    xui_test_recorder_t proxy;
    xui_context context;
    xui_font font;
    xui_document document;
    xui_doc_desc_t document_desc = {0};
    xui_doc_view_desc_t view_desc = {0};
    xui_doc_position_t hit = {0};
    link_probe probe = {0};
    xui_widget capture;

    xuiTestRecorderInit(&proxy);
    CHECK(xuiTestCreate(&proxy.hooks, NULL, &context) == XUI_OK);
    CHECK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "test.ttf", 14, 0) == XUI_OK);
    CHECK(xuiSetDefaultFont(context, font) == XUI_OK);
    document_desc.iSize = sizeof(document_desc);
    document_desc.iProfile = XUI_DOCUMENT_MARKDOWN;
    document_desc.iMarkdownDialect = XUI_MD_GFM;
    CHECK(xuiDocumentCreate(&document_desc, &document) == XUI_OK);
    CHECK(xuiDocumentLoadMarkdown(document, source, sizeof(source) - 1) == XUI_OK);
    view_desc.iSize = sizeof(view_desc);
    view_desc.pDocument = document;
    view_desc.bDisableSelection = !selectable;
    view_desc.onActivate = activate;
    view_desc.pUser = &probe;
    CHECK(xuiDocumentViewCreate(context, &view_desc, &probe.view) == XUI_OK);
    CHECK(xuiSetRootWidget(context, probe.view) == XUI_OK);
    CHECK(xuiWidgetSetRect(probe.view, (xui_rect_t){0, 0, 200, 64}) == XUI_OK);
    CHECK(xuiWidgetSetPadding(probe.view, (xui_thickness_t){8, 8, 8, 8}) == XUI_OK);
    CHECK(xuiInputViewport(context, 200, 64) == XUI_OK);
    CHECK(xuiUpdate(context, .016f) == XUI_OK);
    CHECK(xuiDocumentViewHitTest(probe.view, link_x, row_y, &hit) == XUI_OK &&
        hit.iKind == XUI_DOC_POSITION_TEXT);
    probe.node = hit.iNodeId;
    CHECK(xuiQueryCursor(context, link_x, row_y) == XUI_CURSOR_HAND);
    CHECK(xuiQueryCursor(context, blank_x, row_y) != XUI_CURSOR_HAND);
    capture = selectable ? probe.view : NULL;
    printf("%s\n", selectable ? "Selection enabled" : "Selection disabled");

    if (chord) {
        const int other[] = {XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_MIDDLE};
        const char* names[] = {"right release while left held", "middle release while left held"};
        for (unsigned i = 0; i < sizeof(other) / sizeof(*other); ++i) {
            probe.calls = 0;
            pointer(context, 1, link_x, left, left);
            expect(context, &probe, "primary press", 0, capture);
            pointer(context, 1, link_x, other[i], left | other[i]);
            pointer(context, 0, link_x, other[i], left);
            expect(context, &probe, names[i], 0, capture);
            pointer(context, 0, link_x, left, 0);
            expect(context, &probe, "primary release on link", 1, NULL);
        }
        probe.calls = 0;
        pointer(context, 1, link_x, left, left);
        pointer(context, 1, link_x, right, left | right);
        pointer(context, 0, link_x, right, left);
        pointer(context, 0, blank_x, left, 0);
        expect(context, &probe, "primary release off link after right release", 0, NULL);
    } else {
        pointer(context, 1, link_x, right, right);
        pointer(context, 0, link_x, right, 0);
        expect(context, &probe, "right click alone", 0, NULL);
        pointer(context, 1, link_x, left, left);
        pointer(context, 0, blank_x, left, 0);
        expect(context, &probe, "primary release off link", 0, NULL);
        pointer(context, 1, link_x, left, left);
        pointer(context, 0, link_x, left, 0);
        expect(context, &probe, "primary click", 1, NULL);
        pointer(context, 1, link_x, right, right);
        pointer(context, 1, link_x, left, left | right);
        pointer(context, 0, link_x, left, right);
        expect(context, &probe, "primary release while right held", 2, NULL);
        pointer(context, 0, link_x, right, 0);
        expect(context, &probe, "right release after primary", 2, NULL);
    }

    if (chord) {
        static const char line[] = "0123456789[linked](/target) tail\n";
        CHECK(xuiDocumentLoadMarkdown(document, line, sizeof(line) - 1) == XUI_OK);
        CHECK(xuiUpdate(context, .016f) == XUI_OK);
        /* A click exactly between adjacent runs belongs to the run on the right. */
        CHECK(xuiQueryCursor(context, 77, row_y) != XUI_CURSOR_HAND);
        CHECK(xuiQueryCursor(context, 78, row_y) == XUI_CURSOR_HAND);
        CHECK(xuiQueryCursor(context, 119, row_y) == XUI_CURSOR_HAND);
        CHECK(xuiQueryCursor(context, 120, row_y) != XUI_CURSOR_HAND);
    } else {
        static const char table[] =
            "| [one two three four five **six seven eight nine ten** eleven twelve "
            "thirteen fourteen fifteen sixteen](/target) |\n| --- |\n| x |\n";
        CHECK(xuiDocumentLoadMarkdown(document, table, sizeof(table) - 1) == XUI_OK);
        CHECK(xuiUpdate(context, .016f) == XUI_OK);
        CHECK(xuiDocumentViewSetScroll(probe.view, 0, 32) == XUI_OK);
        CHECK(xuiUpdate(context, .016f) == XUI_OK);
        CHECK(xuiDocumentViewHitTest(probe.view, 14, row_y, &hit) == XUI_OK);
        probe.node = hit.iNodeId;
        probe.calls = 0;
        /* Nearest caret belongs to the link on both sides of its left edge. */
        CHECK(xuiQueryCursor(context, 13, row_y) != XUI_CURSOR_HAND);
        CHECK(xuiQueryCursor(context, 14, row_y) == XUI_CURSOR_HAND);
        pointer(context, 1, 14, left, left);
        pointer(context, 0, 13, left, 0);
        expect(context, &probe, "table link released in padding", 0, NULL);
        pointer(context, 1, 14, left, left);
        pointer(context, 0, 14, left, 0);
        expect(context, &probe, "wrapped table link", 1, NULL);
    }
    xuiWidgetDestroy(probe.view);
    xuiDocumentRelease(document);
    xuiDestroy(context);
}

int main(int argc, char** argv)
{
    int chord;
    if (argc != 2 || (strcmp(argv[1], "chord") && strcmp(argv[1], "controls"))) {
        fprintf(stderr, "usage: %s chord|controls\n", argv[0]);
        return 2;
    }
    chord = !strcmp(argv[1], "chord");
    exercise(1, chord);
    exercise(0, chord);
    return failures ? 1 : 0;
}
