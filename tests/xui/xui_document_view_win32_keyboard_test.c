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
} fixture;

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
    for (unsigned i = 0; i < repeats; ++i)
        SendMessageW(f->window, WM_KEYDOWN, vk, bits | 0x40000000u);
    SendMessageW(f->window, WM_KEYUP, vk, bits | 0xc0000000u);
    REQUIRE(SetKeyboardState(saved));
    REQUIRE(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
    REQUIRE(xuiDispatchPendingEvents(f->context) == XUI_OK);
    if (expected) CHECK(f->target_key == expected);
}

static xui_doc_rect_t scroll(fixture* f)
{
    xui_doc_rect_t position = {0};
    REQUIRE(xuiDocumentViewGetScroll(f->view, &position.x, &position.y) == XUI_OK);
    return position;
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

static int frame(void* arg)
{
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
    REQUIRE(xuiSetProxy(f.context, &proxy) == XUI_OK);
    REQUIRE(proxy.fontLoadFile(&proxy, &font, arg, 16, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(f.context, font) == XUI_OK);
    REQUIRE(xuiSetViewportSize(f.context, WIDTH, HEIGHT) == XUI_OK);
    REQUIRE(xuiWidgetCreate(f.context, &f.root) == XUI_OK);
    REQUIRE(xuiSetRootWidget(f.context, f.root) == XUI_OK);
    REQUIRE(xuiWidgetSetLayoutType(f.root, XUI_LAYOUT_MANUAL) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(f.root, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
    REQUIRE(xuiWidgetSetEventCallback(f.root, parent_event, &f) == XUI_OK);
    REQUIRE(xuiDocumentCreate(&desc, &document) == XUI_OK);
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
    REQUIRE(argc == 2);
    snprintf(desktop_name, sizeof(desktop_name), "XUI-DocumentView-Keyboard-%lu", GetCurrentProcessId());
    HDESK desktop = CreateDesktopA(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desktop && SetThreadDesktop(desktop));
    REQUIRE(xgeInit(&desc) == XGE_OK);
    REQUIRE(xgeRun(frame, argv[1]) == XGE_OK);
    xgeUnit();
    (void)SetThreadDesktop(original);
    (void)CloseDesktop(desktop);
    REQUIRE(checks > 0);
    printf("DocumentView Win32 keyboard: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
