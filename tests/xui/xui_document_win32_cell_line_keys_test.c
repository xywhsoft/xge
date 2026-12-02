#include "xge.h"
#include "xui_document_ui.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned cases, checks, failures;

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "Setup failed at line %d: %s\n", __LINE__, #expr); exit(2); \
} } while (0)

static void key(xui_context context, HWND window, UINT message, UINT vk, unsigned scan)
{
    unsigned flags = message == WM_KEYUP ? 0xc0000001u : 1u;
    REQUIRE(GetFocus() == window);
    SendMessageW(window, message, vk, (LPARAM)((scan << 16) | flags));
    REQUIRE(xuiProxyXgePumpInput(context) == XUI_OK);
    REQUIRE(xuiDispatchPendingEvents(context) == XUI_OK);
}

static xui_doc_node_id child(xui_document_snapshot snapshot, xui_doc_node_id parent, unsigned index)
{
    xui_doc_node_id id = 0;
    REQUIRE(xuiDocumentSnapshotGetChild(snapshot, parent, index, &id) == XUI_OK);
    return id;
}

static int matches(const xui_doc_position_t* actual, const xui_doc_position_t* expected, int affinity)
{
    return actual->iKind == expected->iKind && actual->iNodeId == expected->iNodeId &&
        actual->iOffset == expected->iOffset && actual->iRevision == expected->iRevision &&
        actual->iDocumentId == expected->iDocumentId &&
        (!affinity || actual->iAffinity == expected->iAffinity);
}

static void send_line_key(xui_context context, HWND window, int end, int modifiers)
{
    BYTE previous_keys[256], keys[256];
    /* SendMessage does not update the receiving thread's GetKeyState. */
    REQUIRE(GetKeyboardState(previous_keys));
    memcpy(keys, previous_keys, sizeof(keys));
    keys[VK_SHIFT] = keys[VK_LSHIFT] = (modifiers & XUI_MOD_SHIFT) ? 0x80 : 0;
    keys[VK_CONTROL] = keys[VK_LCONTROL] = (modifiers & XUI_MOD_CTRL) ? 0x80 : 0;
    keys[VK_RSHIFT] = keys[VK_RCONTROL] = keys[VK_MENU] = 0;
    REQUIRE(SetKeyboardState(keys));
    key(context, window, WM_KEYDOWN, end ? VK_END : VK_HOME, end ? 0x14f : 0x147);
    key(context, window, WM_KEYUP, end ? VK_END : VK_HOME, end ? 0x14f : 0x147);
    REQUIRE(SetKeyboardState(previous_keys));
}

static xui_doc_position_t position(xui_document document, xui_doc_node_id leaf, unsigned offset)
{
    return (xui_doc_position_t){.iSize = sizeof(xui_doc_position_t), .iKind = XUI_DOC_POSITION_TEXT,
        .iDocumentId = xuiDocumentGetIdentity(document), .iRevision = xuiDocumentGetRevision(document),
        .iNodeId = leaf, .iOffset = offset, .iAffinity = XUI_DOC_AFTER};
}

static void line_key(xui_context context, HWND window, xui_widget editor, xui_document document,
    const char* region, xui_doc_node_id leaf, xui_doc_node_id edge_leaf, unsigned expected,
    int end, int modifiers)
{
    xui_doc_position_t middle = position(document, leaf, 2), edge = position(document, edge_leaf, expected);
    xui_doc_range_t selection = {middle, middle}, actual;
    int shift = !!(modifiers & XUI_MOD_SHIFT);
    const char* ctrl_name = (modifiers & XUI_MOD_CTRL) ? "Ctrl+" : "";
    const char* shift_name = shift ? "Shift+" : "";
    const char* name = end ? "End" : "Home";
    REQUIRE(xuiDocumentViewSetSelection(editor, &selection) == XUI_OK);
    send_line_key(context, window, end, modifiers);
    REQUIRE(xuiDocumentViewGetSelection(editor, &actual) == XUI_OK);
    ++cases;
    checks += 3;
    if (!matches(&actual.tCaret, &edge, 0)) {
        ++failures;
        fprintf(stderr, "%s %s%s%s caret: node %llu offset %llu, expected %llu:%llu\n",
            region, ctrl_name, shift_name, name,
            (unsigned long long)actual.tCaret.iNodeId, (unsigned long long)actual.tCaret.iOffset,
            (unsigned long long)edge.iNodeId, (unsigned long long)edge.iOffset);
    }
    if (!matches(&actual.tAnchor, shift ? &middle : &edge, shift)) {
        ++failures;
        fprintf(stderr, "%s %s%s%s changed the anchor incorrectly\n", region, ctrl_name, shift_name, name);
    }
    if (xuiDocumentGetRevision(document) != middle.iRevision) {
        ++failures;
        fprintf(stderr, "%s %s%s%s changed the document revision\n", region, ctrl_name, shift_name, name);
    }
}

static void exact_source(xui_document document, const char* expected, const char* stage)
{
    xui_document_snapshot snapshot = NULL;
    char source[256];
    uint64_t size = 0;
    REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotCopySource(snapshot, source, sizeof(source), &size) == XUI_OK);
    ++checks;
    if (size != strlen(expected) || memcmp(source, expected, (size_t)size) != 0) {
        ++failures;
        fprintf(stderr, "%s did not produce the exact expected Markdown\n", stage);
    }
    xuiDocumentSnapshotRelease(snapshot);
}

static void replace_cell_selection(xui_context context, HWND window, xui_widget editor,
    xui_document document, xui_doc_node_id leaf, const char* original)
{
    static const char edited[] = "# Heading\n\n| Left | Xnter | Right |\n"
        "| --- | --- | --- |\n| West | Middle | East |\n";
    xui_doc_position_t middle = position(document, leaf, 2);
    xui_doc_range_t selection = {middle, middle};
    REQUIRE(xuiDocumentViewSetSelection(editor, &selection) == XUI_OK);
    send_line_key(context, window, 0, XUI_MOD_SHIFT);
    key(context, window, WM_CHAR, 'X', 0x2d);
    REQUIRE(xuiDocumentEditorFlush(editor) == XUI_OK);
    exact_source(document, edited, "Shift+Home then typing");
    ++checks;
    if (xuiDocumentEditorExecute(editor, XUI_DOC_EDIT_UNDO) != XUI_OK) {
        ++failures;
        fprintf(stderr, "Undo could not restore the original table\n");
    }
    exact_source(document, original, "Undo");
    ++cases;
}

static int frame(void* user)
{
    const char* font_path = user;
    static const char markdown[] = "# Heading\n\n| Left | Center | Right |\n"
        "| --- | --- | --- |\n| West | Middle | East |\n";
    static const unsigned lengths[][3] = {{4, 6, 5}, {4, 6, 4}};
    HWND window = (HWND)xgePlatformNativeHandle();
    xui_proxy_t proxy = xuiProxyXge();
    xui_doc_desc_t doc_desc = {.iSize = sizeof(doc_desc), .iProfile = XUI_DOCUMENT_MARKDOWN,
        .iMarkdownDialect = XUI_MD_GFM};
    xui_doc_editor_desc_t editor_desc = {.iSize = sizeof(editor_desc), .iMode = XUI_DOC_VISUAL};
    xui_context context = NULL;
    xui_document document = NULL;
    xui_document_snapshot snapshot = NULL;
    xui_widget editor = NULL;
    xui_font font = NULL;
    xui_doc_node_id heading, table, leaves[2][3];

    REQUIRE(window && IsWindow(window));
    SetFocus(window);
    REQUIRE(GetFocus() == window);
    REQUIRE(xuiCreate(&context) == XUI_OK);
    REQUIRE(xuiSetProxy(context, &proxy) == XUI_OK);
    REQUIRE(proxy.fontLoadFile(&proxy, &font, font_path, 18, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK);
    REQUIRE(xuiDocumentCreate(&doc_desc, &document) == XUI_OK);
    REQUIRE(xuiDocumentLoadMarkdown(document, markdown, sizeof(markdown) - 1) == XUI_OK);
    editor_desc.tView.iSize = sizeof(editor_desc.tView);
    editor_desc.tView.pDocument = document;
    editor_desc.tView.tRenderer.iSize = sizeof(editor_desc.tView.tRenderer);
    editor_desc.tView.tRenderer.tFonts = (xui_doc_font_set_t){font, font, font, font, font};
    REQUIRE(xuiDocumentEditorCreate(context, &editor_desc, &editor) == XUI_OK);
    REQUIRE(xuiSetViewportSize(context, 480, 240) == XUI_OK);
    REQUIRE(xuiSetRootWidget(context, editor) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, 480, 240}) == XUI_OK);
    REQUIRE(xuiLayout(context) == XUI_OK);
    REQUIRE(xuiProxyXgePumpInput(context) == XUI_OK);
    REQUIRE(xuiSetFocusWidget(context, editor) == XUI_OK);
    REQUIRE(xuiGetFocusWidget(context) == editor);
    REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    heading = child(snapshot, child(snapshot, XUI_DOCUMENT_ROOT, 0), 0);
    table = child(snapshot, XUI_DOCUMENT_ROOT, 1);
    for (unsigned row = 0; row < 2; ++row) for (unsigned column = 0; column < 3; ++column) {
        xui_doc_node_id cell = child(snapshot, child(snapshot, table, row), column);
        leaves[row][column] = child(snapshot, child(snapshot, cell, 0), 0);
    }
    xuiDocumentSnapshotRelease(snapshot);
    for (int end = 0; end <= 1; ++end) for (int shift = 0; shift <= 1; ++shift) {
        int modifiers = shift ? XUI_MOD_SHIFT : 0;
        line_key(context, window, editor, document, "heading", heading, heading,
            end ? 7 : 0, end, modifiers);
        line_key(context, window, editor, document, "center cell", leaves[0][1],
            end ? leaves[1][2] : heading, end ? lengths[1][2] : 0, end, modifiers | XUI_MOD_CTRL);
        for (unsigned row = 0; row < 2; ++row) for (unsigned column = 0; column < 3; ++column) {
            char region[40];
            xui_doc_node_id leaf = leaves[row][column];
            snprintf(region, sizeof(region), "row %u column %u", row + 1, column + 1);
            line_key(context, window, editor, document, region, leaf, leaf,
                end ? lengths[row][column] : 0, end, modifiers);
        }
    }
    replace_cell_selection(context, window, editor, document, leaves[0][1], markdown);
    xuiDestroy(context);
    proxy.fontDestroy(&proxy, font);
    xuiDocumentRelease(document);
    xgeQuit();
    return XGE_OK;
}

int main(int argc, char** argv)
{
    char desktop[128];
    HDESK original = GetThreadDesktop(GetCurrentThreadId());
    xge_desc_t desc = {.sTitle = "DocumentEditor Win32 cell line keys", .iWidth = 480,
        .iHeight = 240, .iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
    REQUIRE(argc == 2);
    REQUIRE(original && GetUserObjectInformationA(original, UOI_NAME, desktop, sizeof(desktop), NULL));
    REQUIRE(xgeInit(&desc) == XGE_OK);
    REQUIRE(xgeRun(frame, argv[1]) == XGE_OK);
    xgeUnit();
    REQUIRE(GetThreadDesktop(GetCurrentThreadId()) == original);
    REQUIRE(cases == 33 && checks == 99);
    printf("DocumentEditor Win32 cell line keys on %s (unswitched): %u cases, %u checks, %u failures\n",
        desktop, cases, checks, failures);
    return failures != 0;
}
