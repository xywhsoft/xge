#include "xui_document_ui.h"
#include "xui_test_proxy.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #expr); exit(1); \
} } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)

static xui_accessible_node_t node_at(xui_widget list, int index)
{
    xui_accessible_node_t node = {0};
    OK(xuiWidgetGetAccessibleNode(list, index, &node));
    return node;
}

static uint64_t document_at(xui_widget list, int index, uint64_t parent)
{
    xui_accessible_node_t node = node_at(list, index);
    CHECK(node.iRole == XUI_ACCESSIBLE_ROLE_DOCUMENT && node.iParentId == parent);
    return node.iId;
}

static xui_document create_doc(const char* text)
{
    xui_document document = NULL;
    const xui_doc_desc_t desc = {.iSize = sizeof(desc), .iProfile = XUI_DOCUMENT_MARKDOWN};
    OK(xuiDocumentCreate(&desc, &document));
    OK(xuiDocumentLoadMarkdown(document, text, strlen(text)));
    return document;
}

static void bind(xui_widget list, const char* id, xui_document document)
{
    const xui_message_document_desc_t desc = {.iSize = sizeof(desc), .pDocument = document};
    OK(xuiMessageListSetNodeDocument(list, id, document ? &desc : NULL));
}

static xui_message_node_t message(const char* id)
{
    return (xui_message_node_t){.iSize = sizeof(xui_message_node_t),
        .iType = XUI_MESSAGE_NODE_OTHER, .sId = id, .sText = "body"};
}

static void check_order(xui_widget list)
{
    xui_message_node_t messages[] = {message("first"), message("fold"), message("gap"), message("last")};
    xui_document first = create_doc("first\n"), fold = create_doc("fold\n"), last = create_doc("last\n");
    xui_document replacement = create_doc("replacement\n");
    uint64_t first_row, fold_row, gap_row, last_row, first_root, fold_root, last_root;
    xui_accessible_node_t invalid = {0};
    messages[1].iType = XUI_MESSAGE_NODE_AUXILIARY;
    messages[1].iFlags = XUI_MESSAGE_NODE_FLAG_COLLAPSIBLE;
    OK(xuiMessageListSetNodes(list, messages, 4));
    first_row = node_at(list, 1).iId;
    fold_row = node_at(list, 2).iId;
    gap_row = node_at(list, 3).iId;
    last_row = node_at(list, 4).iId;
    bind(list, "last", last);
    bind(list, "first", first);
    bind(list, "fold", fold);
    CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == 14);
    CHECK(node_at(list, 1).iId == first_row && node_at(list, 5).iId == fold_row);
    CHECK(node_at(list, 9).iId == gap_row && node_at(list, 10).iId == last_row);
    first_root = document_at(list, 2, first_row);
    fold_root = document_at(list, 6, fold_row);
    last_root = document_at(list, 11, last_row);

    OK(xuiWidgetPerformAccessibleAction(list, fold_row, XUI_ACCESSIBLE_ACTION_COLLAPSE, NULL));
    CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == 11);
    CHECK(node_at(list, 6).iId == gap_row && document_at(list, 8, last_row) == last_root);
    CHECK(xuiWidgetPerformAccessibleAction(list, fold_root, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL) != XUI_OK);
    OK(xuiMessageListSetNodeCollapsed(list, "fold", 0));
    CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == 14 && document_at(list, 6, fold_row) == fold_root);

    OK(xuiDocumentLoadMarkdown(first, "first\n\nsecond\n", 14));
    CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == 16);
    CHECK(document_at(list, 2, first_row) == first_root && document_at(list, 8, fold_row) == fold_root);
    CHECK(node_at(list, 11).iId == gap_row && document_at(list, 13, last_row) == last_root);
    bind(list, "fold", replacement);
    CHECK(document_at(list, 8, fold_row) != fold_root && document_at(list, 13, last_row) == last_root);
    CHECK(xuiWidgetPerformAccessibleAction(list, fold_root, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL) != XUI_OK);
    bind(list, "first", NULL);
    bind(list, "last", NULL);
    CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == 8 && node_at(list, 7).iId == last_row);
    OK(xuiMessageListAddNode(list, &messages[0]));
    CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == 9 && node_at(list, 8).iId > last_root);
    CHECK(xuiWidgetGetAccessibleNode(list, 9, &invalid) == XUI_ERROR_NOT_FOUND);
    OK(xuiWidgetPerformAccessibleAction(list, gap_row, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL));
    OK(xuiMessageListClear(list));
    CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == 1);
    OK(xuiMessageListSetNodes(list, messages, 4));
    bind(list, "first", first);
    CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == 10 &&
        document_at(list, 2, node_at(list, 1).iId) > last_root);
    OK(xuiMessageListImportText(list, "MESSAGELIST2\n"));
    CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == 1);
    xuiDocumentRelease(first);
    xuiDocumentRelease(fold);
    xuiDocumentRelease(last);
    xuiDocumentRelease(replacement);
}

static void benchmark(xui_widget list, int count)
{
    xui_message_node_t* messages = calloc((size_t)count, sizeof(*messages));
    xui_document document = create_doc("embedded document\n");
    CHECK(messages);
    for (int i = 0; i < count; ++i) messages[i] = message(NULL);
    messages[count / 2].sId = "embedded";
    OK(xuiMessageListSetNodes(list, messages, count));
    free(messages);
    bind(list, "embedded", document);
    CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == count + 4);
    const uint64_t tail = node_at(list, count + 3).iId;

    clock_t start = clock();
    for (int i = 0; i < 5000; ++i) CHECK(xuiWidgetGetAccessibleNodeCountChecked(list) == count + 4);
    clock_t counted = clock();
    for (int i = 0; i < 1500; ++i) CHECK(node_at(list, count + 3).iId == tail);
    clock_t located = clock();
    printf("rows=%d count-5000=%.3fms locate-1500=%.3fms\n", count,
        1000.0 * (counted - start) / CLOCKS_PER_SEC, 1000.0 * (located - counted) / CLOCKS_PER_SEC);
    OK(xuiMessageListClear(list));
    xuiDocumentRelease(document);
}

int main(int argc, char** argv)
{
    xui_test_proxy_state_t proxy;
    xui_context context = NULL;
    xui_widget list = NULL;
    xui_font font = NULL;
    xuiTestProxyInit(&proxy);
    OK(xuiCreate(&context));
    OK(xuiSetProxy(context, &proxy.tProxy));
    OK(proxy.tProxy.fontLoadMemory(&proxy.tProxy, &font, NULL, 0, 14, 0));
    OK(xuiSetDefaultFont(context, font));
    OK(xuiInputViewport(context, 280, 180));
    OK(xuiMessageListCreate(context, &list, NULL));
    OK(xuiSetRootWidget(context, list));
    OK(xuiWidgetSetRect(list, (xui_rect_t){0, 0, 280, 180}));
    check_order(list);
    puts("Mixed accessible message order, ids and mutations passed");
    if (argc == 2 && !strcmp(argv[1], "--bench")) {
        benchmark(list, 128);
        benchmark(list, 10000);
        benchmark(list, 50000);
    } else CHECK(argc == 1);
    OK(xuiDestroyChecked(context));
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    return 0;
}
