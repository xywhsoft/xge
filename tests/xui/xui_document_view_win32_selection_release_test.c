#include "xge.h"
#include "xui_document_ui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 380, HEIGHT = 105, PADDING = 12 };
static const char text[] = "abcdefghijklmnopqrstuvwxyz";
static const char markdown[] = "[abcdefghijklmnopqrstuvwxyz](/target)\n";
static const char* scenario = "initialization";
static unsigned checks, failures;
static char copied[sizeof(text)];

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s: setup failed at line %d: %s\n", scenario, __LINE__, #expr); exit(2); \
} } while (0)
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    ++failures; fprintf(stderr, "%s: line %d: %s\n", scenario, __LINE__, #expr); \
} } while (0)

typedef struct {
    HWND window;
    xui_context context;
    xui_widget view;
    xui_document document;
    unsigned activations;
} fixture;

int __wrap_xuiClipboardSetText(xui_context context, const char* value)
{
    size_t bytes = strlen(value);
    (void)context;
    REQUIRE(bytes < sizeof(copied));
    memcpy(copied, value, bytes + 1);
    return XUI_OK;
}

int __wrap_xuiClipboardSetItems(xui_context context, const xui_clipboard_item_t* items, int count)
{
    for (int i = 0; i < count; ++i) {
        if (!strcmp(items[i].sFormat, XUI_CLIPBOARD_FORMAT_TEXT_UTF8)) {
            REQUIRE(items[i].iDataSize < sizeof(copied));
            memcpy(copied, items[i].pData, items[i].iDataSize);
            copied[items[i].iDataSize] = 0;
            return XUI_OK;
        }
    }
    (void)context;
    return XUI_ERROR_UNSUPPORTED;
}

static void activate(xui_widget view, xui_doc_node_id node, const char* target, void* user)
{
    fixture* f = user;
    REQUIRE(view == f->view && node && target && !strcmp(target, "/target"));
    ++f->activations;
}

static void pump(const fixture* f)
{
    REQUIRE(xuiPumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
    REQUIRE(xuiDispatchPendingEvents(f->context) == XUI_OK);
}

static void mouse(const fixture* f, UINT message, WPARAM flags, POINT point)
{
    SendMessageW(f->window, message, flags, MAKELPARAM(point.x, point.y));
    pump(f);
}

static POINT link_point(const fixture* f, LONG y, unsigned offset, LONG after_x)
{
    for (LONG x = after_x + 1; x < WIDTH - PADDING; ++x) {
        xui_doc_position_t hit = {0};
        if (xuiDocumentViewHitTest(f->view, x, y, &hit) == XUI_OK &&
            hit.iKind == XUI_DOC_POSITION_TEXT && hit.iOffset == offset &&
            xuiQueryCursor(f->context, x, y) == XUI_CURSOR_HAND)
            return (POINT){x, y};
    }
    REQUIRE(0 && "no linked pixel for expected offset");
    return (POINT){0, 0};
}

static void selection(const fixture* f, unsigned anchor, unsigned caret)
{
    xui_doc_range_t range;
    xui_accessible_node_t node = {.iSize = sizeof(node)};
    REQUIRE(xuiDocumentViewGetSelection(f->view, &range) == XUI_OK);
    CHECK(range.tAnchor.iKind == XUI_DOC_POSITION_TEXT &&
        range.tCaret.iKind == XUI_DOC_POSITION_TEXT && range.tAnchor.iNodeId == range.tCaret.iNodeId);
    ++checks;
    if (range.tAnchor.iOffset != anchor || range.tCaret.iOffset != caret) {
        ++failures;
        fprintf(stderr, "%s: selection %llu->%llu, expected %u->%u\n", scenario,
            (unsigned long long)range.tAnchor.iOffset, (unsigned long long)range.tCaret.iOffset,
            anchor, caret);
    }
    REQUIRE(xuiWidgetGetAccessibleNode(f->view, 0, &node) == XUI_OK);
    CHECK(node.iRole == XUI_ACCESSIBLE_ROLE_DOCUMENT &&
        (node.iState & XUI_ACCESSIBLE_STATE_READONLY) &&
        !(node.iState & XUI_ACCESSIBLE_STATE_EDITABLE));
    ++checks;
    if (node.iTextStart != (int)anchor || node.iTextEnd != (int)caret ||
        !!(node.iState & XUI_ACCESSIBLE_STATE_SELECTED) != (anchor != caret)) {
        ++failures;
        fprintf(stderr, "%s: accessible selection %d->%d, expected %u->%u\n",
            scenario, node.iTextStart, node.iTextEnd, anchor, caret);
    }
}

static void copy_selection(const fixture* f, unsigned start, unsigned end)
{
    char expected[sizeof(text)] = {0};
    int result;
    memcpy(expected, text + start, end - start);
    copied[0] = '\0';
    result = xuiEditCopy(f->view);
    ++checks;
    if (result != XUI_OK || strcmp(copied, expected)) {
        ++failures;
        fprintf(stderr, "%s: copied '%s' (status %d), expected '%s'\n",
            scenario, copied, result, expected);
    }
}

static void run_case(fixture* f, const char* name, POINT down, POINT move, POINT up,
    int cancel, unsigned anchor, unsigned caret, unsigned activations)
{
    xui_doc_renderer_stats_t before = {.iSize = sizeof(before)}, after = {.iSize = sizeof(after)};
    uint64_t revision = xuiDocumentGetRevision(f->document);
    scenario = name;
    f->activations = 0;
    mouse(f, WM_MOUSEMOVE, 0, down);
    mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, down);
    REQUIRE(GetCapture() == f->window && xuiGetPointerCapture(f->context) == f->view);
    if (move.x >= 0) mouse(f, WM_MOUSEMOVE, MK_LBUTTON, move);
    if (cancel) {
        SendMessageW(f->window, WM_CANCELMODE, 0, 0);
        pump(f);
        CHECK(!GetCapture() && !xuiGetPointerCapture(f->context));
    }
    REQUIRE(xuiDocumentViewGetRenderStats(f->view, &before) == XUI_OK);
    mouse(f, WM_LBUTTONUP, 0, up);
    REQUIRE(xuiDocumentViewGetRenderStats(f->view, &after) == XUI_OK);
    CHECK(after.iLayoutPasses == before.iLayoutPasses && after.iShapedBytes == before.iShapedBytes);
    CHECK(!GetCapture() && !xuiGetPointerCapture(f->context));
    selection(f, anchor, caret);
    if (anchor != caret)
        copy_selection(f, anchor < caret ? anchor : caret, anchor < caret ? caret : anchor);
    CHECK(f->activations == activations);
    CHECK(xuiDocumentGetRevision(f->document) == revision);
    printf("Checked %s\n", scenario);
}

static void create_view(fixture* f, int disable_selection)
{
    xui_doc_view_desc_t desc = {.iSize = sizeof(desc), .pDocument = f->document,
        .bDisableSelection = disable_selection, .onActivate = activate, .pUser = f};
    REQUIRE(xuiDocumentViewCreate(f->context, &desc, &f->view) == XUI_OK);
    REQUIRE(xuiSetRootWidget(f->context, f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(f->view, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
    REQUIRE(xuiWidgetSetPadding(f->view, (xui_thickness_t){PADDING, PADDING, PADDING, PADDING}) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);
    pump(f);
}

static int frame(void* user)
{
    fixture f = {.window = (HWND)xgePlatformNativeHandle()};

    xui_doc_desc_t document = {.iSize = sizeof(document), .iProfile = XUI_DOCUMENT_MARKDOWN};
    xui_font font = NULL;
    POINT two, jitter, nine, seventeen, outside, none = {-1, 0};
    LONG y = PADDING + 9;

    REQUIRE(f.window && IsWindow(f.window));
    SetFocus(f.window);
    REQUIRE(GetFocus() == f.window);
    REQUIRE(xuiCreate(&f.context) == XUI_OK);

    REQUIRE(xuiContextXgeLoadFont(f.context, &font, user, 18, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(f.context, font) == XUI_OK);
    REQUIRE(xuiDocumentCreate(&document, &f.document) == XUI_OK);
    REQUIRE(xuiDocumentLoadMarkdown(f.document, markdown, sizeof(markdown) - 1) == XUI_OK);
    REQUIRE(xuiSetViewportSize(f.context, WIDTH, HEIGHT) == XUI_OK);
    create_view(&f, 0);
    two = link_point(&f, y, 2, PADDING);
    jitter = link_point(&f, y, 2, two.x);
    nine = link_point(&f, y, 9, jitter.x);
    seventeen = link_point(&f, y, 17, nine.x);
    outside = (POINT){-16, y};
    run_case(&f, "release without move on the same link", two, none, seventeen, 0, 2, 17, 0);
    run_case(&f, "release beyond last move", two, nine, seventeen, 0, 2, 17, 0);
    run_case(&f, "release outside the padded viewport", seventeen, none, outside, 0, 17, 0, 0);
    run_case(&f, "release at last move", two, nine, nine, 0, 2, 9, 0);
    run_case(&f, "stationary link click", two, none, two, 0, 2, 2, 1);
    run_case(&f, "link click within one caret stop", two, none, jitter, 0, 2, 2, 1);
    run_case(&f, "stale release after native capture loss", two, nine, seventeen, 1, 2, 9, 0);

    scenario = "link click with selection disabled";
    xuiWidgetDestroy(f.view);
    create_view(&f, 1);
    f.activations = 0;
    mouse(&f, WM_MOUSEMOVE, 0, two);
    mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, two);
    mouse(&f, WM_LBUTTONUP, 0, seventeen);
    CHECK(!xuiGetPointerCapture(f.context) && f.activations == 1);
    printf("Checked %s\n", scenario);

    xuiDestroy(f.context);
    xuiDocumentRelease(f.document);
    xuiFontReleaseChecked(font);
    xgeQuit();
    return XGE_OK;
}

int main(int argc, char** argv)
{
    xge_desc_t desc = {.sTitle = "DocumentView Win32 selection release", .iWidth = WIDTH,
        .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
    REQUIRE(argc == 2);
    REQUIRE(xgeInit(&desc) == XGE_OK);
    REQUIRE(xgeRun(frame, argv[1]) == XGE_OK);
    xgeUnit();
    REQUIRE(checks > 0);
    printf("DocumentView Win32 selection release: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
