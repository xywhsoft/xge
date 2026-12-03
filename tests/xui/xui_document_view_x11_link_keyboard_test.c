#include "xge.h"
#include "xui_document_ui.h"
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 540, HEIGHT = 360, GAP = 256 };
static Display* sender;
static xui_context context;
static xui_proxy_t proxy;
static xui_widget prev, view, next;
static xui_font font;
static xui_document document;
static xui_doc_range_t selection;
static xge_platform_runtime_t original;
static unsigned phase, checks, activations;
static const char* target;
static int done;

#define REQUIRE(e) do { ++checks; if (!(e)) { fprintf(stderr, "DocumentView X11 line %d phase %u: %s\n", __LINE__, phase, #e); xgeQuit(); return XGE_ERROR_INVALID_STATE; } } while (0)

static int send_key(Window window, KeySym symbol, unsigned modifiers)
{
    XEvent ev = {0};
    ev.xkey.display = sender; ev.xkey.window = window;
    ev.xkey.root = DefaultRootWindow(sender); ev.xkey.same_screen = True;
    ev.xkey.keycode = XKeysymToKeycode(sender, symbol);
    ev.xkey.state = modifiers; ev.xkey.time = CurrentTime;
    ev.xkey.type = KeyPress;
    if (!ev.xkey.keycode || !XSendEvent(sender, window, False, KeyPressMask, &ev)) return 0;
    ev.xkey.type = KeyRelease;
    return XSendEvent(sender, window, False, KeyReleaseMask, &ev) != 0;
}

static void activated(xui_widget widget, xui_doc_node_id id, const char* url, void* unused)
{
    (void)unused;
    ++activations;
    target = widget == view && id && !strcmp(url, "/a") ? "A" :
        widget == view && id && !strcmp(url, "/b") ? "B" : "unexpected";
}

static int initial(const char* family)
{
    xui_widget root;
    const xui_doc_desc_t model = {.iSize = sizeof(model), .iProfile = XUI_DOCUMENT_MARKDOWN};
    const xui_button_desc_t button = {.iSize = sizeof(button), .sText = "Focus control"};
    char source[6 * GAP + 64];
    char* out = source;
    static const char first[] = "[Link A](/a)\n\n";
    static const char gap[] = "body\n\n";
    static const char last[] = "[Link B](/b)\n";
    memcpy(out, first, sizeof(first) - 1); out += sizeof(first) - 1;
    for (int i = 0; i < GAP; ++i) { memcpy(out, gap, sizeof(gap) - 1); out += sizeof(gap) - 1; }
    memcpy(out, last, sizeof(last) - 1); out += sizeof(last) - 1;
    proxy = xuiProxyXge();
    REQUIRE(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy) == XUI_OK);
    REQUIRE(proxy.fontLoadFile(&proxy, &font, family, 16, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK && xuiSetViewportSize(context, WIDTH, HEIGHT) == XUI_OK);
    REQUIRE(xuiDocumentCreate(&model, &document) == XUI_OK);
    REQUIRE(xuiDocumentLoadMarkdown(document, source, (size_t)(out - source)) == XUI_OK);
    const xui_doc_view_desc_t desc = {.iSize = sizeof(desc), .pDocument = document, .onActivate = activated};
    REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
    REQUIRE(xuiButtonCreate(context, &prev, &button) == XUI_OK && xuiWidgetAddChild(root, prev) == XUI_OK);
    REQUIRE(xuiDocumentViewCreate(context, &desc, &view) == XUI_OK && xuiWidgetAddChild(root, view) == XUI_OK);
    REQUIRE(xuiButtonCreate(context, &next, &button) == XUI_OK && xuiWidgetAddChild(root, next) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(prev, (xui_rect_t){12, 8, 100, 24}) == XUI_OK &&
        xuiWidgetSetRect(view, (xui_rect_t){12, 40, 470, 270}) == XUI_OK &&
        xuiWidgetSetRect(next, (xui_rect_t){12, 320, 100, 24}) == XUI_OK);
    REQUIRE(xuiLayout(context) == XUI_OK && xuiEditSetSelection(view, 1, 4) == XUI_OK);
    REQUIRE(xuiDocumentViewGetSelection(view, &selection) == XUI_OK && xuiSetFocusWidget(context, prev) == XUI_OK);
    REQUIRE(xgePlatformRuntimeGet(&original) == XGE_OK);
    return XGE_OK;
}

static int same_position(const xui_doc_position_t* a, const xui_doc_position_t* b)
{
    return a->iNodeId == b->iNodeId && a->iOffset == b->iOffset && a->iKind == b->iKind &&
        a->iDocumentId == b->iDocumentId && a->iRevision == b->iRevision;
}

static int frame(void* family)
{
    Window window = (Window)(uintptr_t)xgePlatformNativeHandle();
    REQUIRE(window);
    if (!phase) {
        int result = initial(family);
        if (result != XGE_OK) return result;
    }
    REQUIRE(xuiProxyXgePumpInputRect(context, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
    REQUIRE(xuiDispatchPendingEvents(context) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
    double x, y;
    xui_doc_range_t current;
    REQUIRE(xuiDocumentViewGetSelection(view, &current) == XUI_OK &&
        same_position(&selection.tAnchor, &current.tAnchor) && same_position(&selection.tCaret, &current.tCaret));
    REQUIRE(xuiDocumentViewGetScroll(view, &x, &y) == XUI_OK);
    switch (phase++) {
    case 0: REQUIRE(send_key(window, XK_Tab, 0) && send_key(window, XK_Return, 0)); break;
    case 1:
        REQUIRE(xuiGetFocusWidget(context) == view && activations == 1 && !strcmp(target, "A"));
        REQUIRE(y == 0 && send_key(window, XK_Tab, 0) && send_key(window, XK_Return, 0));
        break;
    case 2:
        REQUIRE(xuiGetFocusWidget(context) == view && activations == 2 && !strcmp(target, "B"));
        REQUIRE(y > 0 && send_key(window, XK_Tab, ShiftMask) && send_key(window, XK_Return, 0));
        break;
    case 3:
        REQUIRE(xuiGetFocusWidget(context) == view && activations == 3 && !strcmp(target, "A"));
        REQUIRE(y == 0 && send_key(window, XK_Tab, ShiftMask));
        break;
    case 4:
        REQUIRE(xuiGetFocusWidget(context) == prev);
        REQUIRE(send_key(window, XK_Tab, 0) && send_key(window, XK_Tab, 0) && send_key(window, XK_Tab, 0));
        break;
    case 5: {
        xge_platform_runtime_t now;
        REQUIRE(xuiGetFocusWidget(context) == next && activations == 3);
        REQUIRE(xgePlatformRuntimeGet(&now) == XGE_OK && now.iKeyEventCount > original.iKeyEventCount);
        printf("DocumentView X11 keyboard: %u checks, %d native key events, %u link activations\n",
            checks, now.iKeyEventCount - original.iKeyEventCount, activations);
        done = 1;
        xgeQuit();
        break;
    }
    }
    XSync(sender, False);
    return XGE_OK;
}

int main(int argc, char** argv)
{
    if (argc != 2 || !getenv("XUI_TEST_PRIVATE_DISPLAY")) return 2;
    sender = XOpenDisplay(NULL);
    if (!sender) return 2;
    const xge_desc_t desc = {.sTitle = "DocumentView X11 link probe", .iWidth = WIDTH, .iHeight = HEIGHT,
        .iRunMode = XGE_RUN_GAME_LOOP, .iTargetFPS = 60};
    int result = xgeInit(&desc);
    if (result == XGE_OK) {
        result = xgeRun(frame, argv[1]);
        if (context) xuiDestroy(context);
        if (document) xuiDocumentRelease(document);
        if (font) proxy.fontDestroy(&proxy, font);
        xgeUnit();
    }
    XCloseDisplay(sender);
    return result != XGE_OK || !done;
}
