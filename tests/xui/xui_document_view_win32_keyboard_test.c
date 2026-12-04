#include "xge.h"
#include "xui_document_ui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 360, HEIGHT = 205, VIEW_HEIGHT = 120, ROWS = 160 };
static unsigned checks, failures;
static const char* scenario = "setup";

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s: setup failed at %d: %s\n", scenario, __LINE__, #expr); exit(2); \
} } while (0)
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    ++failures; fprintf(stderr, "%s: line %d: %s\n", scenario, __LINE__, #expr); \
} } while (0)

typedef struct {
    HWND window;
    xui_context context;
    xui_widget root, view;
    unsigned bubbled;
    int target_key;
    unsigned activations;
    xui_doc_node_id activated_node;
    char destination[80];
    xui_document replace_on_activate;
} fixture;

static unsigned focus_strokes;
static xui_draw_rect_stroke_proc original_stroke;
#define LINK_FOCUS_COLOR XUI_COLOR_RGBA(173, 91, 51, 255)

static int record_stroke(xui_proxy proxy, xui_draw_context draw, xui_rect_t rect, float width, uint32_t color)
{
    if (color == LINK_FOCUS_COLOR && rect.fH > 1 && rect.fW > 1) ++focus_strokes;
    return original_stroke(proxy, draw, rect, width, color);
}

static void activate(xui_widget widget, xui_doc_node_id node, const char* destination, void* user)
{
    fixture* f = user;
    ++f->activations;
    f->activated_node = node;
    snprintf(f->destination, sizeof(f->destination), "%s", destination);
    if (f->replace_on_activate) {
        xui_document replacement = f->replace_on_activate;
        f->replace_on_activate = NULL;
        REQUIRE(xuiDocumentViewSetDocument(widget, replacement) == XUI_OK);
    }
}

static int parent_event(xui_widget widget, const xui_event_t* event, void* user)
{
    fixture* f = user;
    (void)widget;
    if (event->iType == XUI_EVENT_KEY_DOWN) ++f->bubbled;
    return XUI_OK;
}

static int target_key(xui_widget widget, const xui_event_t* event, void* user)
{
    (void)widget;
    ((fixture*)user)->target_key = event->iKey;
    return XUI_OK;
}

static void pump(fixture* f)
{
    REQUIRE(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
    REQUIRE(xuiDispatchPendingEvents(f->context) == XUI_OK);
}

static void key(fixture* f, UINT vk, int expected, UINT modifier, unsigned repeats)
{
    BYTE saved[256], state[256] = {0};
    UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
    LPARAM bits = 1 | ((LPARAM)(scan & 0xff) << 16);
    /* Windows may map these virtual keys to the keypad's scan byte. */
    if (vk >= VK_PRIOR && vk <= VK_DOWN) bits |= 0x01000000u;
    f->target_key = 0;
    REQUIRE(GetKeyboardState(saved));
    if (modifier) state[modifier] = 0x80;
    REQUIRE(SetKeyboardState(state));
    SendMessageW(f->window, WM_KEYDOWN, vk, bits);
    if (vk == VK_RETURN) SendMessageW(f->window, WM_CHAR, '\r', bits);
    for (unsigned i = 0; i < repeats; ++i) {
        SendMessageW(f->window, WM_KEYDOWN, vk, bits | 0x40000000u);
        if (vk == VK_RETURN) SendMessageW(f->window, WM_CHAR, '\r', bits | 0x40000000u);
    }
    SendMessageW(f->window, WM_KEYUP, vk, bits | 0xc0000000u);
    REQUIRE(SetKeyboardState(saved));
    pump(f);
    if (expected) CHECK(f->target_key == expected);
}

static xui_doc_rect_t scroll(fixture* f)
{
    xui_doc_rect_t position = {0};
    REQUIRE(xuiDocumentViewGetScroll(f->view, &position.x, &position.y) == XUI_OK);
    return position;
}

static void focus(fixture* f, xui_widget widget)
{
    REQUIRE(xuiSetFocusWidget(f->context, widget) == XUI_OK);
    REQUIRE(xuiDispatchPendingEvents(f->context) == XUI_OK);
}

static xui_widget tab_neighbor(fixture* f, int tab_index)
{
    xui_widget widget;
    REQUIRE(xuiWidgetCreate(f->context, &widget) == XUI_OK);
    REQUIRE(xuiWidgetSetFocusable(widget, 1) == XUI_OK);
    REQUIRE(xuiWidgetSetTabStop(widget, 1) == XUI_OK);
    REQUIRE(xuiWidgetSetTabIndex(widget, tab_index) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(f->root, widget) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(widget, (xui_rect_t){20, 160 + 20 * (tab_index == 3), 100, 18}) == XUI_OK);
    return widget;
}

static void link_enter(fixture* f, const char* destination, unsigned repeats)
{
    unsigned before = f->activations, bubbled = f->bubbled;
    key(f, VK_RETURN, 0, 0, repeats);
    CHECK(f->activations == before + 1 && !strcmp(f->destination, destination));
    CHECK(f->bubbled == bubbled);
}

static void paint_links(fixture* f, xui_surface surface, int expected)
{
    xui_rect_i_t damage = {0, 0, WIDTH, HEIGHT};
    focus_strokes = 0;
    REQUIRE(xuiRender(f->context, surface, &damage, 1) == XUI_OK);
    CHECK((focus_strokes > 0) == expected);
}

static LPARAM first_link_point(fixture* f)
{
    xui_rect_t world = xuiWidgetGetWorldRect(f->view);
    for (int y = 8; y < VIEW_HEIGHT; ++y) {
        for (int x = 6; x < 42; ++x) {
            xui_doc_position_t hit;
            int wx = (int)world.fX + x, wy = (int)world.fY + y;
            if (xuiDocumentViewHitTest(f->view, x, y, &hit) == XUI_OK &&
                hit.iKind == XUI_DOC_POSITION_TEXT && hit.iOffset == 2 &&
                xuiQueryCursor(f->context, wx, wy) == XUI_CURSOR_HAND)
                return MAKELPARAM(wx, wy);
        }
    }
    REQUIRE(0 && "no hittable link pixel for the first text piece");
    return 0;
}

static void view(fixture* f, xui_document document, int disabled_selection, int auto_height)
{
    xui_doc_view_desc_t desc = {.iSize = sizeof(desc), .pDocument = document,
        .bDisableSelection = disabled_selection, .bAutoHeight = auto_height};
    if (f->view) xuiWidgetDestroy(f->view);
    REQUIRE(xuiDocumentViewCreate(f->context, &desc, &f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetEventHandler(f->view, XUI_EVENT_KEY_DOWN, target_key, f) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(f->root, f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(f->view, (xui_rect_t){20, 20, 260, VIEW_HEIGHT}) == XUI_OK);
    REQUIRE(xuiWidgetSetPadding(f->view, (xui_thickness_t){4, 8, 4, 8}) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);
}

static void test_vertical(fixture* f, xui_document document)
{
    xui_doc_range_t before = {0}, after = {0};
    xui_doc_rect_t size;
    xui_doc_renderer_stats_t stats_before = {.iSize = sizeof(stats_before)};
    xui_doc_renderer_stats_t stats_after = {.iSize = sizeof(stats_after)};
    int exact, order;
    xui_document_snapshot snapshot = NULL;
    uint64_t revision = xuiDocumentGetRevision(document);
    scenario = "vertical, selection and ancestor routing";
    REQUIRE(xuiGetFocusWidget(f->context) == f->view);
    REQUIRE(xuiEditSelectAll(f->view) == XUI_OK);
    REQUIRE(xuiDocumentViewGetSelection(f->view, &before) == XUI_OK);
    f->bubbled = 0;
    key(f, VK_UP, XUI_KEY_UP, 0, 0);
    CHECK(scroll(f).y == 0 && f->bubbled == 1);
    key(f, VK_DOWN, XUI_KEY_DOWN, 0, 2);
    double down = scroll(f).y;
    CHECK(down > 32 && f->bubbled == 1);
    key(f, VK_PRIOR, XUI_KEY_PAGE_UP, 0, 0);
    CHECK(scroll(f).y == 0 && f->bubbled == 1);
    key(f, VK_NEXT, XUI_KEY_PAGE_DOWN, 0, 0);
    double page = scroll(f).y;
    CHECK(page > down && page < VIEW_HEIGHT && f->bubbled == 1);
    key(f, VK_NEXT, XUI_KEY_PAGE_DOWN, VK_SHIFT, 0);
    CHECK(scroll(f).y == page && f->bubbled == 2);

    scenario = "cold End, repeated End, Home";
    REQUIRE(xuiDocumentViewGetRenderStats(f->view, &stats_before) == XUI_OK);
    key(f, VK_END, XUI_KEY_END, VK_CONTROL, 0);
    double tail = scroll(f).y;
    REQUIRE(xuiDocumentViewGetRenderStats(f->view, &stats_after) == XUI_OK);
    CHECK(stats_after.iShapedBytes - stats_before.iShapedBytes < 2000);
    REQUIRE(xuiDocumentViewGetContentSize(f->view, &size, &exact) == XUI_OK);
    CHECK(tail > 1000 && fabs(tail + xuiWidgetGetContentRect(f->view).fH - size.height) < 0.25);
    unsigned count = f->bubbled;
    key(f, VK_END, XUI_KEY_END, 0, 1);
    CHECK(scroll(f).y == tail && f->bubbled == count + 2);
    key(f, VK_HOME, XUI_KEY_HOME, VK_CONTROL, 0);
    CHECK(scroll(f).y == 0 && f->bubbled == count + 2);
    REQUIRE(xuiDocumentViewGetSelection(f->view, &after) == XUI_OK);
    REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotComparePositions(snapshot, &before.tAnchor, &after.tAnchor, &order) == XUI_OK);
    CHECK(order == 0);
    REQUIRE(xuiDocumentSnapshotComparePositions(snapshot, &before.tCaret, &after.tCaret, &order) == XUI_OK);
    CHECK(order == 0 && xuiDocumentGetRevision(document) == revision);
    xuiDocumentSnapshotRelease(snapshot);
    printf("Vertical: three arrows %.0f px, page %.0f px, bottom %.1f px\n", down, page, tail);
}

static void test_links(fixture* f, xui_proxy proxy)
{
    enum { GAP_ROWS = 4096 };
    static const char start[] = "[first **bold** ![picture](a.png) end](/same)[separate](/same)\n\n![plain](plain.png)\n\n";
    static const char middle[] = "An unlinked, unmeasured paragraph.\n\n";
    static const char finish[] = "[![target](/image-source.png)](/image-link)\n";
    static const char changed[] = "[changed](/changed)\n";
    static const char replacement[] = "[replacement](/replacement)\n";
    xui_doc_desc_t model = {.iSize = sizeof(model), .iProfile = XUI_DOCUMENT_MARKDOWN};
    xui_document document, other;
    xui_doc_renderer_stats_t before = {.iSize = sizeof(before)}, after = {.iSize = sizeof(after)};
    xui_doc_range_t selection, current;
    xui_document_snapshot snapshot;
    int order;
    LARGE_INTEGER timer, begin, end;
    xui_surface surface;
    xui_surface_desc_t surface_desc = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
        WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
    xui_style_property_t style = {.iSize = sizeof(style), .sName = "document.border.focus_color",
        .tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_COLOR, .iColor = LINK_FOCUS_COLOR}};
    const size_t capacity = sizeof(start) + GAP_ROWS * (sizeof(middle) - 1) + sizeof(finish);
    char* data = malloc(capacity);
    char* out = data;
    scenario = "inline-link fixture";
    REQUIRE(data);
    memcpy(out, start, sizeof(start) - 1); out += sizeof(start) - 1;
    for (int i = 0; i < GAP_ROWS; ++i) { memcpy(out, middle, sizeof(middle) - 1); out += sizeof(middle) - 1; }
    memcpy(out, finish, sizeof(finish) - 1); out += sizeof(finish) - 1;
    REQUIRE(xuiDocumentCreate(&model, &document) == XUI_OK);
    REQUIRE(xuiDocumentCreate(&model, &other) == XUI_OK);
    REQUIRE(xuiDocumentLoadMarkdown(document, data, (size_t)(out - data)) == XUI_OK);
    REQUIRE(xuiDocumentLoadMarkdown(other, replacement, sizeof(replacement) - 1) == XUI_OK);
    free(data);
    xuiWidgetDestroy(f->view);
    xui_widget prev = tab_neighbor(f, 1), next = tab_neighbor(f, 3);
    xui_doc_view_desc_t desc = {.iSize = sizeof(desc), .pDocument = document, .onActivate = activate, .pUser = f};
    REQUIRE(xuiDocumentViewCreate(f->context, &desc, &f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetInlineStyle(f->view, &style, 1) == XUI_OK);
    REQUIRE(xuiWidgetSetTabIndex(f->view, 2) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(f->root, f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(f->view, (xui_rect_t){20, 20, 260, VIEW_HEIGHT}) == XUI_OK);
    REQUIRE(xuiWidgetSetPadding(f->view, (xui_thickness_t){4, 8, 4, 8}) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);
    REQUIRE(proxy->surfaceCreate(proxy, &surface, &surface_desc) == XUI_OK);
    REQUIRE(xuiDocumentViewHitTest(f->view, 7, 15, &selection.tAnchor) == XUI_OK);
    REQUIRE(xuiDocumentViewHitTest(f->view, 31, 15, &selection.tCaret) == XUI_OK);
    REQUIRE(xuiDocumentViewSetSelection(f->view, &selection) == XUI_OK);
    REQUIRE(xuiDocumentViewGetSelection(f->view, &selection) == XUI_OK);
    REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotComparePositions(snapshot, &selection.tAnchor, &selection.tCaret, &order) == XUI_OK && order < 0);
    xuiDocumentSnapshotRelease(snapshot);
    uint64_t revision = xuiDocumentGetRevision(document);

    scenario = "forward entry and semantic link grouping";
    focus(f, prev);
    key(f, VK_TAB, 0, 0, 0);
    CHECK(xuiGetFocusWidget(f->context) == f->view);
    paint_links(f, surface, 1);
    link_enter(f, "/same", 3);
    xui_doc_node_id first = f->activated_node;
    key(f, VK_TAB, 0, 0, 0);
    CHECK(xuiGetFocusWidget(f->context) == f->view);
    link_enter(f, "/same", 0);
    xui_doc_node_id second = f->activated_node;
    CHECK(first && second && first != second);

    scenario = "cold linked image reveal skips plain image and unlinked paragraphs";
    REQUIRE(QueryPerformanceFrequency(&timer) && QueryPerformanceCounter(&begin));
    REQUIRE(xuiDocumentViewGetRenderStats(f->view, &before) == XUI_OK);
    key(f, VK_TAB, 0, 0, 0);
    REQUIRE(xuiDocumentViewGetRenderStats(f->view, &after) == XUI_OK && QueryPerformanceCounter(&end));
    CHECK(xuiGetFocusWidget(f->context) == f->view && scroll(f).y > 10000);
    CHECK(after.iMeasuredBlocks - before.iMeasuredBlocks < 40 && after.iShapedBytes - before.iShapedBytes < 3000);
    printf("Cold Tab across %d blocks: %.3f ms, %llu measured blocks, %llu shaped bytes, scroll Y %.1f\n",
        GAP_ROWS, (end.QuadPart - begin.QuadPart) * 1000.0 / timer.QuadPart,
        (unsigned long long)(after.iMeasuredBlocks - before.iMeasuredBlocks),
        (unsigned long long)(after.iShapedBytes - before.iShapedBytes), scroll(f).y);
    paint_links(f, surface, 1);
    link_enter(f, "/image-link", 2);
    xui_doc_node_id image = f->activated_node;
    CHECK(image && image != first && image != second);
    key(f, VK_TAB, 0, 0, 0);
    CHECK(xuiGetFocusWidget(f->context) == next);
    paint_links(f, surface, 0);

    scenario = "reverse entry, reverse traversal, exit and unchanged selection";
    focus(f, next);
    key(f, VK_TAB, 0, VK_SHIFT, 0);
    CHECK(xuiGetFocusWidget(f->context) == f->view);
    link_enter(f, "/image-link", 0);
    CHECK(f->activated_node == image);
    key(f, VK_TAB, 0, VK_SHIFT, 0);
    link_enter(f, "/same", 0);
    CHECK(f->activated_node == second && scroll(f).y < 100);
    key(f, VK_TAB, 0, VK_SHIFT, 0);
    link_enter(f, "/same", 0);
    CHECK(f->activated_node == first);
    key(f, VK_TAB, 0, VK_SHIFT, 0);
    CHECK(xuiGetFocusWidget(f->context) == prev);
    REQUIRE(xuiDocumentViewGetSelection(f->view, &current) == XUI_OK);
    REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotComparePositions(snapshot, &selection.tAnchor, &current.tAnchor, &order) == XUI_OK);
    CHECK(order == 0);
    REQUIRE(xuiDocumentSnapshotComparePositions(snapshot, &selection.tCaret, &current.tCaret, &order) == XUI_OK);
    CHECK(order == 0 && xuiDocumentGetRevision(document) == revision);
    xuiDocumentSnapshotRelease(snapshot);

    scenario = "pointer click, focus decoration clears, no stale Enter";
    focus(f, prev);
    REQUIRE(xuiDocumentViewSetScroll(f->view, 0, 0) == XUI_OK);
    key(f, VK_TAB, 0, 0, 0);
    unsigned hits = f->activations;
    LPARAM link_point = first_link_point(f);
    SendMessageW(f->window, WM_MOUSEMOVE, 0, link_point);
    pump(f);
    SendMessageW(f->window, WM_LBUTTONDOWN, MK_LBUTTON, link_point);
    pump(f);
    SendMessageW(f->window, WM_LBUTTONUP, 0, link_point);
    pump(f);
    CHECK(f->activations == hits + 1 && !strcmp(f->destination, "/same"));
    paint_links(f, surface, 0);
    hits = f->activations;
    key(f, VK_RETURN, 0, 0, 0);
    CHECK(f->activations == hits);

    scenario = "mutation and reentrant rebind cannot activate stale links";
    focus(f, prev);
    key(f, VK_TAB, 0, 0, 0);
    REQUIRE(xuiDocumentLoadMarkdown(document, changed, sizeof(changed) - 1) == XUI_OK);
    hits = f->activations;
    key(f, VK_RETURN, 0, 0, 0);
    CHECK(f->activations == hits);
    focus(f, f->view);
    key(f, VK_TAB, 0, 0, 0);
    f->replace_on_activate = other;
    link_enter(f, "/changed", 2);
    f->replace_on_activate = NULL;
    CHECK(xuiDocumentViewGetDocument(f->view) == other);
    hits = f->activations;
    key(f, VK_RETURN, 0, 0, 0);
    CHECK(f->activations == hits);
    focus(f, f->view);
    key(f, VK_TAB, 0, 0, 0);
    link_enter(f, "/replacement", 0);

    for (uint32_t mode = XUI_DOC_SOURCE_TEXT; mode <= XUI_DOC_LIVE_MARKDOWN; ++mode) {
        scenario = mode == XUI_DOC_SOURCE_TEXT ? "source mode" : "live mode";
        REQUIRE(xuiDocumentViewSetMode(f->view, mode) == XUI_OK);
        focus(f, prev);
        key(f, VK_TAB, 0, 0, 0);
        CHECK(xuiGetFocusWidget(f->context) == f->view);
        hits = f->activations;
        key(f, VK_RETURN, 0, 0, 0);
        CHECK(f->activations == hits);
        key(f, VK_TAB, 0, 0, 0);
        CHECK(xuiGetFocusWidget(f->context) == next);
    }
    proxy->surfaceDestroy(proxy, surface);

#if XUI_ENABLE_SCROLL_VIEW
    scenario = "nonselectable auto-height view in a ScrollView";
    xui_scroll_view_desc_t scroll_desc = {.iSize = sizeof(scroll_desc)};
    xui_widget host, content;
    float offset_x, offset_y;
    char small[1200];
    out = small;
    memcpy(out, start, sizeof(start) - 1); out += sizeof(start) - 1;
    for (int i = 0; i < 24; ++i) { memcpy(out, middle, sizeof(middle) - 1); out += sizeof(middle) - 1; }
    memcpy(out, finish, sizeof(finish) - 1); out += sizeof(finish) - 1;
    REQUIRE(xuiDocumentLoadMarkdown(document, small, (size_t)(out - small)) == XUI_OK);
    xuiWidgetDestroy(f->view);
    REQUIRE(xuiScrollViewCreate(f->context, &host, &scroll_desc) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(f->root, host) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(host, (xui_rect_t){20, 20, 260, VIEW_HEIGHT}) == XUI_OK);
    REQUIRE(xuiScrollViewSetContentSize(host, 220, 1500) == XUI_OK);
    content = xuiScrollViewGetContentWidget(host);
    REQUIRE(xuiWidgetSetLayoutType(content, XUI_LAYOUT_MANUAL) == XUI_OK);
    desc.bAutoHeight = 1; desc.bDisableSelection = 1;
    REQUIRE(xuiDocumentViewCreate(f->context, &desc, &f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetTabIndex(f->view, 2) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(content, f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(f->view, (xui_rect_t){0, 0, 220, 1500}) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);
    focus(f, next);
    key(f, VK_TAB, 0, VK_SHIFT, 0);
    CHECK(xuiGetFocusWidget(f->context) == f->view);
    REQUIRE(xuiUpdate(f->context, .016f) == XUI_OK);
    link_enter(f, "/image-link", 0);
    REQUIRE(xuiScrollViewGetOffset(host, &offset_x, &offset_y) == XUI_OK);
    CHECK(offset_y > 650 && offset_y < 1100 && scroll(f).y == 0);
    printf("Auto-height ScrollView reverse entry: Y %.1f\n", offset_y);
    key(f, VK_TAB, 0, VK_SHIFT, 0);
    REQUIRE(xuiScrollViewGetOffset(host, &offset_x, &offset_y) == XUI_OK);
    CHECK(offset_y < 60 && scroll(f).y == 0);
    xuiWidgetDestroy(host);
    f->view = NULL;
#endif
#if XUI_ENABLE_DOCUMENT_EDITOR
    scenario = "read-only DocumentEditor does not activate inline links from the keyboard";
    if (f->view) xuiWidgetDestroy(f->view);
    desc.pDocument = other; desc.bAutoHeight = desc.bDisableSelection = 0;
    xui_doc_editor_desc_t editor = {.iSize = sizeof(editor), .tView = desc, .bReadOnly = 1};
    REQUIRE(xuiDocumentEditorCreate(f->context, &editor, &f->view) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(f->root, f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(f->view, (xui_rect_t){20, 20, 260, VIEW_HEIGHT}) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);
    focus(f, f->view);
    hits = f->activations;
    key(f, VK_RETURN, 0, 0, 2);
    key(f, VK_TAB, 0, 0, 0);
    key(f, VK_RETURN, 0, 0, 0);
    CHECK(f->activations == hits);
#endif
    xuiDocumentRelease(other);
    xuiDocumentRelease(document);
}

#if XUI_ENABLE_DOCUMENT_EDITOR
static void test_editor(fixture* f, xui_document document)
{
    xui_doc_editor_desc_t desc = {.iSize = sizeof(desc),
        .tView = {.iSize = sizeof(desc.tView), .pDocument = document}};
    xui_document_snapshot snapshot = NULL;
    xui_doc_range_t before = {0}, after = {0};
    int order;

    scenario = "editor retains caret navigation";
    xuiWidgetDestroy(f->view);
    REQUIRE(xuiDocumentEditorCreate(f->context, &desc, &f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetEventHandler(f->view, XUI_EVENT_KEY_DOWN, target_key, f) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(f->root, f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(f->view, (xui_rect_t){20, 20, 260, VIEW_HEIGHT}) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);
    REQUIRE(xuiSetFocusWidget(f->context, f->view) == XUI_OK);
    REQUIRE(xuiDocumentViewGetSelection(f->view, &before) == XUI_OK);
    key(f, VK_DOWN, XUI_KEY_DOWN, 0, 0);
    REQUIRE(xuiDocumentViewGetSelection(f->view, &after) == XUI_OK);
    REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotComparePositions(snapshot, &before.tCaret, &after.tCaret, &order) == XUI_OK);
    CHECK(order < 0 && scroll(f).y == 0);
    xuiDocumentSnapshotRelease(snapshot);
}
#endif

#if XUI_ENABLE_SCROLL_VIEW
static xui_widget link_scroll_host(fixture* f, xui_widget parent, xui_rect_t rect, float height)
{
    xui_scroll_view_desc_t desc = {.iSize = sizeof(desc)};
    xui_widget host;
    REQUIRE(xuiScrollViewCreate(f->context, &host, &desc) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(parent, host) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(host, rect) == XUI_OK);
    REQUIRE(xuiScrollViewSetContentSize(host, rect.fW - 20, height) == XUI_OK);
    return host;
}

static int visible_link(fixture* f, xui_doc_node_id target)
{
    xui_rect_t world = xuiWidgetGetWorldRect(f->view);
    xui_rect_t content = xuiWidgetGetContentRect(f->view);
    /* The fixture links start their respective lines. Confirm an actual hand
     * cursor and the correct node, not just a caret hit snapped from blank space. */
    for (int y = 0; y < HEIGHT; y += 2) {
        float local_y = y - world.fY;
        if (local_y < content.fY || local_y >= content.fY + content.fH) continue;
        for (int x = (int)(world.fX + content.fX) + 2; x < world.fX + content.fX + 32; x += 3) {
            xui_doc_position_t hit = {0};
            if (xuiQueryCursor(f->context, x, y) == XUI_CURSOR_HAND &&
                xuiDocumentViewHitTest(f->view, x - world.fX, local_y, &hit) == XUI_OK &&
                hit.iNodeId == target) return 1;
        }
    }
    return 0;
}

static void nested_link_reveal(fixture* f, xui_document document)
{
    xui_doc_view_desc_t desc = {.iSize = sizeof(desc), .pDocument = document,
        .onActivate = activate, .pUser = f};
    xui_widget wrapper, next;
    xui_doc_range_t selection = {0}, after = {0};
    xui_document_snapshot snapshot;
    int order;
    float x, inner_start, outer_start, inner_far, outer_far, inner_back, outer_back;
    static const char start[] = "[First](/first)\n\n";
    static const char middle[] = "An intervening paragraph.\n\n";
    char markdown[2048];
    size_t used = sizeof(start) - 1;
    memcpy(markdown, start, used);
    for (int i = 0; i < 32; ++i) {
        memcpy(markdown + used, middle, sizeof(middle) - 1);
        used += sizeof(middle) - 1;
    }
    static const char finish[] = "[Last](/last)\n";
    memcpy(markdown + used, finish, sizeof(finish) - 1);
    REQUIRE(xuiDocumentLoadMarkdown(document, markdown, used + sizeof(finish) - 1) == XUI_OK);

    scenario = "fixed view inside two ScrollView clips";
    xui_widget previous = tab_neighbor(f, 1);
    next = tab_neighbor(f, 3);
    xui_widget outer = link_scroll_host(f, f->root, (xui_rect_t){20, 15, 260, 88}, 400);
    xui_widget inner = link_scroll_host(f, xuiScrollViewGetContentWidget(outer),
        (xui_rect_t){0, 150, 220, 125}, 300);
    REQUIRE(xuiWidgetCreate(f->context, &wrapper) == XUI_OK);
    REQUIRE(xuiWidgetSetLayoutType(wrapper, XUI_LAYOUT_MANUAL) == XUI_OK);
    REQUIRE(xuiWidgetSetOverflow(wrapper, XUI_OVERFLOW_VISIBLE) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(xuiScrollViewGetContentWidget(inner), wrapper) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(wrapper, (xui_rect_t){0, 0, 190, 48}) == XUI_OK);
    REQUIRE(xuiDocumentViewCreate(f->context, &desc, &f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetTabIndex(f->view, 2) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(wrapper, f->view) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(f->view, (xui_rect_t){0, 0, 190, 240}) == XUI_OK);
    REQUIRE(xuiWidgetSetPadding(f->view, (xui_thickness_t){4, 8, 4, 8}) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);
    REQUIRE(xuiDocumentViewHitTest(f->view, 13, 16, &selection.tAnchor) == XUI_OK);
    REQUIRE(xuiDocumentViewHitTest(f->view, 28, 16, &selection.tCaret) == XUI_OK);
    REQUIRE(xuiDocumentViewSetSelection(f->view, &selection) == XUI_OK);
    REQUIRE(xuiDocumentViewGetSelection(f->view, &selection) == XUI_OK);
    REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotComparePositions(snapshot, &selection.tAnchor, &selection.tCaret, &order) == XUI_OK && order < 0);

    focus(f, previous);
    key(f, VK_TAB, 0, 0, 0);
    REQUIRE(xuiUpdate(f->context, .016f) == XUI_OK);
    CHECK(xuiGetFocusWidget(f->context) == f->view);
    link_enter(f, "/first", 0);
    CHECK(visible_link(f, f->activated_node));
    REQUIRE(xuiScrollViewGetOffset(inner, &x, &inner_start) == XUI_OK && x == 0);
    REQUIRE(xuiScrollViewGetOffset(outer, &x, &outer_start) == XUI_OK && x == 0);

    key(f, VK_TAB, 0, 0, 0);
    CHECK(xuiGetFocusWidget(f->context) == f->view);
    link_enter(f, "/last", 2);
    int far_visible = visible_link(f, f->activated_node);
    CHECK(far_visible);
    double document_far = scroll(f).y;
    CHECK(document_far > 400);
    REQUIRE(xuiScrollViewGetOffset(inner, &x, &inner_far) == XUI_OK);
    CHECK(inner_far > inner_start + 40 && x == 0);
    REQUIRE(xuiScrollViewGetOffset(outer, &x, &outer_far) == XUI_OK);
    CHECK(outer_far > outer_start + 12 && x == 0);
    printf("Nested forward: document Y %.1f, inner Y %.1f -> %.1f, outer Y %.1f -> %.1f, visible %d\n",
        document_far, inner_start, inner_far, outer_start, outer_far, far_visible);

    key(f, VK_TAB, 0, VK_SHIFT, 0);
    CHECK(xuiGetFocusWidget(f->context) == f->view);
    link_enter(f, "/first", 0);
    int back_visible = visible_link(f, f->activated_node);
    CHECK(back_visible);
    CHECK(scroll(f).y < 2);
    REQUIRE(xuiScrollViewGetOffset(inner, &x, &inner_back) == XUI_OK);
    REQUIRE(xuiScrollViewGetOffset(outer, &x, &outer_back) == XUI_OK);
    CHECK(inner_back <= inner_start + 12 && outer_back <= outer_start + 12);
    printf("Nested reverse: document Y %.1f, inner Y %.1f, outer Y %.1f, visible %d\n",
        scroll(f).y, inner_back, outer_back, back_visible);

    scenario = "an intervening fixed clip cannot be scrolled away";
    REQUIRE(xuiWidgetSetOverflow(wrapper, XUI_OVERFLOW_CLIP) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);
    key(f, VK_TAB, 0, 0, 0);
    link_enter(f, "/last", 0);
    int clipped_visible = visible_link(f, f->activated_node);
    double clipped_document = scroll(f).y;
    CHECK(!clipped_visible);
    CHECK(clipped_document > 400);
    float clipped_inner, clipped_outer;
    REQUIRE(xuiScrollViewGetOffset(inner, &x, &clipped_inner) == XUI_OK);
    REQUIRE(xuiScrollViewGetOffset(outer, &x, &clipped_outer) == XUI_OK);
    CHECK(clipped_inner == inner_back && clipped_outer == outer_back);
    printf("Fixed clip: document Y %.1f, inner Y %.1f, outer Y %.1f, visible %d\n",
        clipped_document, clipped_inner, clipped_outer, clipped_visible);
    key(f, VK_TAB, 0, 0, 0);
    CHECK(xuiGetFocusWidget(f->context) == next);

    scenario = "reverse entry into the nested fixed view";
    REQUIRE(xuiWidgetSetOverflow(wrapper, XUI_OVERFLOW_VISIBLE) == XUI_OK);
    REQUIRE(xuiLayout(f->context) == XUI_OK);
    key(f, VK_TAB, 0, VK_SHIFT, 0);
    REQUIRE(xuiUpdate(f->context, .016f) == XUI_OK);
    CHECK(xuiGetFocusWidget(f->context) == f->view);
    link_enter(f, "/last", 0);
    CHECK(visible_link(f, f->activated_node));
    REQUIRE(xuiDocumentViewGetSelection(f->view, &after) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotComparePositions(snapshot, &selection.tAnchor, &after.tAnchor, &order) == XUI_OK);
    CHECK(order == 0);
    REQUIRE(xuiDocumentSnapshotComparePositions(snapshot, &selection.tCaret, &after.tCaret, &order) == XUI_OK);
    CHECK(order == 0);
    xuiDocumentSnapshotRelease(snapshot);
}
#endif

typedef struct { const char* font; int nested; } keyboard_args;

static int frame(void* arg)
{
    const keyboard_args* options = arg;
    fixture f = {.window = (HWND)xgePlatformNativeHandle()};
    xui_proxy_t proxy = xuiProxyXge();
    xui_doc_desc_t desc = {.iSize = sizeof(desc), .iProfile = XUI_DOCUMENT_MARKDOWN};
    xui_document document = NULL;
    xui_font font = NULL;
    char data[30000];
    size_t used = 0;

    REQUIRE(f.window && IsWindow(f.window));
    SetFocus(f.window);
    REQUIRE(GetFocus() == f.window);
    REQUIRE(xuiCreate(&f.context) == XUI_OK);
    original_stroke = proxy.drawRectStroke;
    proxy.drawRectStroke = record_stroke;
    REQUIRE(xuiSetProxy(f.context, &proxy) == XUI_OK);
    REQUIRE(proxy.fontLoadFile(&proxy, &font, options->font, 16, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(f.context, font) == XUI_OK);
    REQUIRE(xuiSetViewportSize(f.context, WIDTH, HEIGHT) == XUI_OK);
    REQUIRE(xuiWidgetCreate(f.context, &f.root) == XUI_OK);
    REQUIRE(xuiSetRootWidget(f.context, f.root) == XUI_OK);
    REQUIRE(xuiWidgetSetLayoutType(f.root, XUI_LAYOUT_MANUAL) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(f.root, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
    REQUIRE(xuiWidgetSetEventCallback(f.root, parent_event, &f) == XUI_OK);
    REQUIRE(xuiDocumentCreate(&desc, &document) == XUI_OK);
    if (options->nested) {
#if XUI_ENABLE_SCROLL_VIEW
        nested_link_reveal(&f, document);
        goto cleanup;
#else
        REQUIRE(0 && "nested link reveal requires ScrollView");
#endif
    }
    for (int i = 0; i < ROWS; ++i) {
        int n = snprintf(data + used, sizeof(data) - used, "Paragraph %d%s\n\n", i,
            i % 5 ? " short" : " with words that wrap around the viewport and make this paragraph more than one rendered row long");
        REQUIRE(n > 0 && (size_t)n < sizeof(data) - used);
        used += (size_t)n;
    }
    REQUIRE(xuiDocumentLoadMarkdown(document, data, used) == XUI_OK);
    view(&f, document, 0, 0);
    REQUIRE(xuiSetFocusWidget(f.context, f.view) == XUI_OK);
    test_vertical(&f, document);

    scenario = "source horizontal scroll and axis independence";
    REQUIRE(xuiDocumentViewSetMode(f.view, XUI_DOC_SOURCE_TEXT) == XUI_OK);
    REQUIRE(xuiDocumentViewSetScroll(f.view, 0, 0) == XUI_OK);
    key(&f, VK_RIGHT, XUI_KEY_RIGHT, 0, 1);
    double x = scroll(&f).x;
    CHECK(x > 16 && scroll(&f).y == 0);
    key(&f, VK_NEXT, XUI_KEY_PAGE_DOWN, 0, 0);
    double y = scroll(&f).y;
    CHECK(scroll(&f).x == x && y > 0);
    key(&f, VK_LEFT, XUI_KEY_LEFT, 0, 1);
    CHECK(scroll(&f).x == 0 && scroll(&f).y == y);

    scenario = "read-only nonselectable view is reachable by Tab";
    view(&f, document, 1, 0);
    key(&f, VK_TAB, 0, 0, 0);
    CHECK(xuiGetFocusWidget(f.context) == f.view);
    key(&f, VK_NEXT, 0, 0, 0);
    CHECK(scroll(&f).y > 0 && xuiEditIsReadonly(f.view));

    scenario = "auto-height view delegates scrolling to the parent";
    view(&f, document, 0, 1);
    REQUIRE(xuiSetFocusWidget(f.context, f.view) == XUI_OK);
    f.bubbled = 0;
    key(&f, VK_NEXT, XUI_KEY_PAGE_DOWN, 0, 0);
    CHECK(scroll(&f).y == 0 && f.bubbled == 1);

    view(&f, document, 1, 1);
    CHECK(!xuiWidgetGetFocusable(f.view) && !xuiWidgetGetTabStop(f.view));
#if XUI_ENABLE_DOCUMENT_EDITOR
    test_editor(&f, document);
#endif
    test_links(&f, &proxy);

#if XUI_ENABLE_SCROLL_VIEW
cleanup:
#endif
    xuiDestroy(f.context);
    xuiDocumentRelease(document);
    proxy.fontDestroy(&proxy, font);
    xgeQuit();
    return XGE_OK;
}

int main(int argc, char** argv)
{
    xge_desc_t desc = {.sTitle = "DocumentView Win32 keyboard", .iWidth = WIDTH,
        .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
    char desktop_name[64];
    HDESK original = GetThreadDesktop(GetCurrentThreadId());
    REQUIRE(argc == 2 || (argc == 3 && !strcmp(argv[2], "--nested-link-reveal")));
    keyboard_args options = {argv[1], argc == 3};
    snprintf(desktop_name, sizeof(desktop_name), "XUI-DocumentView-Keyboard-%lu", GetCurrentProcessId());
    HDESK desktop = CreateDesktopA(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desktop && SetThreadDesktop(desktop));
    REQUIRE(xgeInit(&desc) == XGE_OK);
    REQUIRE(xgeRun(frame, &options) == XGE_OK);
    xgeUnit();
    (void)SetThreadDesktop(original);
    (void)CloseDesktop(desktop);
    REQUIRE(checks > 0);
    printf("DocumentView Win32 keyboard: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
