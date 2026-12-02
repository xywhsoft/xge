#include "xui_document_ui.h"
#include "xui_test_proxy.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++failures; \
} } while (0)
#define OK(expr) do { int status = (expr); if (status != XUI_OK) { \
    fprintf(stderr, "line %d: %s returned %d\n", __LINE__, #expr, status); exit(2); \
} } while (0)

static int find_node(xui_widget list, int role, const char* value)
{
    const int count = xuiWidgetGetAccessibleNodeCountChecked(list);
    for (int i = 0; i < count; ++i) {
        xui_accessible_node_t node = {.iSize = sizeof(node)};
        OK(xuiWidgetGetAccessibleNode(list, i, &node));
        if (node.iRole == role && (!value || (node.sValue && !strcmp(node.sValue, value))))
            return i;
    }
    fprintf(stderr, "missing accessible role %d (%s)\n", role, value ? value : "any value");
    exit(2);
}

static xui_accessible_node_t get_node(xui_widget list, int index)
{
    xui_accessible_node_t node = {.iSize = sizeof(node)};
    OK(xuiWidgetGetAccessibleNode(list, index, &node));
    return node;
}

static void expect_reveal(xui_widget list, int index, int height, const char* scenario)
{
    xui_accessible_node_t node = get_node(list, index);
    const uint64_t id = node.iId;
    float scroll;
    CHECK(node.tBounds.fH < height);
    CHECK(node.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW));
    OK(xuiWidgetPerformAccessibleAction(list, id, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL));
    node = get_node(list, index);
    if (node.tBounds.fH != height || (node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN)) {
        fprintf(stderr, "%s: visible height %d, expected %d (scroll %.2f)\n",
            scenario, node.tBounds.fH, height, xuiMessageListGetScroll(list));
        ++failures;
    }
    CHECK(node.iId == id);
    scroll = xuiMessageListGetScroll(list);
    OK(xuiWidgetPerformAccessibleAction(list, id, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL));
    CHECK(fabsf(xuiMessageListGetScroll(list) - scroll) < 0.01f);
}

int main(void)
{
    static const char markdown[] = "Start marker\n\n"
        "Paragraph one\n\nParagraph two\n\nParagraph three\n\nParagraph four\n\n"
        "Paragraph five\n\nParagraph six\n\nParagraph seven\n\nParagraph eight\n\n"
        "Paragraph nine\n\nParagraph ten\n\nParagraph eleven\n\nParagraph twelve\n\n"
        "| Column |\n| --- |\n| Cell marker |\n\nEnd marker\n";
    const xui_doc_desc_t doc_desc = {.iSize = sizeof(doc_desc), .iProfile = XUI_DOCUMENT_MARKDOWN};
    xui_test_proxy_state_t proxy;
    xui_context context = NULL;
    xui_widget root_widget = NULL, host = NULL, list = NULL;
    xui_font font = NULL;
    xui_document document = NULL;
    xui_message_node_t rows[] = {
        {.iSize = sizeof(rows[0]), .iType = XUI_MESSAGE_NODE_OTHER, .sId = "document"},
        {.iSize = sizeof(rows[0]), .iType = XUI_MESSAGE_NODE_OTHER, .sText = "Later message"},
    };
    int first, last, cell, root, first_height, last_height, cell_height;
    float first_top, last_top, cell_top, scroll;
    xui_rect_t content, world;
    xui_accessible_node_t node;

    xuiTestProxyInit(&proxy);
    OK(xuiCreate(&context));
    OK(xuiSetProxy(context, &proxy.tProxy));
    OK(proxy.tProxy.fontLoadMemory(&proxy.tProxy, &font, NULL, 0, 14, 0));
    OK(xuiSetDefaultFont(context, font));
    OK(xuiInputViewport(context, 320, 240));
    OK(xuiWidgetCreate(context, &root_widget));
    OK(xuiSetRootWidget(context, root_widget));
    OK(xuiWidgetCreate(context, &host));
    OK(xuiWidgetAddChild(root_widget, host));
    OK(xuiWidgetSetRect(host, (xui_rect_t){0, 0, 320, 240}));
    OK(xuiMessageListCreate(context, &list, NULL));
    OK(xuiWidgetAddChild(host, list));
    OK(xuiWidgetSetRect(list, (xui_rect_t){12, 20, 280, 156}));
    OK(xuiWidgetSetOverflow(host, XUI_OVERFLOW_CLIP));
    OK(xuiMessageListSetAutoScroll(list, 0));
    OK(xuiMessageListSetNodes(list, rows, 2));
    OK(xuiDocumentCreate(&doc_desc, &document));
    OK(xuiDocumentLoadMarkdown(document, markdown, sizeof(markdown) - 1));
    OK(xuiMessageListSetNodeDocument(list, "document", &(xui_message_document_desc_t){
        .iSize = sizeof(xui_message_document_desc_t), .pDocument = document}));
    OK(xuiLayout(context));

    first = find_node(list, XUI_ACCESSIBLE_ROLE_TEXT, "Start marker");
    last = find_node(list, XUI_ACCESSIBLE_ROLE_TEXT, "End marker");
    cell = find_node(list, XUI_ACCESSIBLE_ROLE_CELL, "Cell marker");
    root = find_node(list, XUI_ACCESSIBLE_ROLE_DOCUMENT, NULL);
    world = xuiWidgetGetWorldRect(list);
    content = xuiWidgetGetContentRect(list);
    node = get_node(list, first);
    first_height = node.tBounds.fH;
    first_top = node.tBounds.fY - world.fY - content.fY;
    CHECK(first_height > 2 && (get_node(list, last).iState & XUI_ACCESSIBLE_STATE_OFFSCREEN));

    OK(xuiMessageListScrollToEnd(list));
    scroll = xuiMessageListGetScroll(list);
    node = get_node(list, last);
    last_height = node.tBounds.fH;
    last_top = node.tBounds.fY - world.fY - content.fY + scroll;
    node = get_node(list, cell);
    cell_height = node.tBounds.fH;
    cell_top = node.tBounds.fY - world.fY - content.fY + scroll;
    CHECK(last_height > 2 && cell_height > 2 && last_top > cell_top);
    CHECK(get_node(list, first).iState & XUI_ACCESSIBLE_STATE_OFFSCREEN);
    expect_reveal(list, first, first_height, "wholly above viewport");

    OK(xuiMessageListSetScroll(list, 0));
    expect_reveal(list, last, last_height, "wholly below viewport");
    OK(xuiMessageListSetScroll(list, last_top - content.fH + last_height / 2));
    expect_reveal(list, last, last_height, "partly below viewport");
    OK(xuiMessageListSetScroll(list, first_top + first_height / 2));
    expect_reveal(list, first, first_height, "partly above viewport");

    OK(xuiMessageListSetScroll(list, last_top / 2));
    scroll = xuiMessageListGetScroll(list);
    node = get_node(list, root);
    CHECK(node.tBounds.fH == content.fH);
    OK(xuiWidgetPerformAccessibleAction(list, node.iId, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL));
    CHECK(fabsf(xuiMessageListGetScroll(list) - scroll) < 0.01f);

    OK(xuiWidgetSetRect(host, (xui_rect_t){0, 0, 320, 122}));
    OK(xuiLayout(context));
    OK(xuiMessageListSetScroll(list, cell_top - content.fH + cell_height));
    expect_reveal(list, cell, cell_height, "table cell outside ancestor-clipped viewport");

    xuiDocumentRelease(document);
    OK(xuiDestroyChecked(context));
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    if (!failures) puts("Embedded MessageList accessibility scroll passed");
    return failures ? 1 : 0;
}
