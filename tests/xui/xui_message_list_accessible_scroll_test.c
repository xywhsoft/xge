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

#if XUI_ENABLE_SCROLL_VIEW
static xui_widget scroll_host(xui_widget parent, xui_rect_t rect, float height)
{
    xui_widget host;
    OK(xuiScrollViewCreate(xuiWidgetGetContext(parent), &host, NULL));
    OK(xuiWidgetAddChild(parent, host));
    OK(xuiWidgetSetRect(host, rect));
    OK(xuiScrollViewSetContentSize(host, rect.fW - 16, height));
    return host;
}

static float scroll_axis(xui_widget host, int horizontal)
{
    float x, y;
    OK(xuiScrollViewGetOffset(host, &x, &y));
    return horizontal ? x : y;
}

static void expect_nested_reveal(xui_widget list, int index, int height, xui_widget inner,
    xui_widget outer, xui_widget focus, int direction, const char* scenario)
{
    float start_list = xuiMessageListGetScroll(list), start_inner = scroll_axis(inner, 0);
    float start_outer = scroll_axis(outer, 0), end_list, end_inner, end_outer;
    float end_inner_x, end_outer_x;
    int selected = xuiMessageListGetSelected(list);
    xui_accessible_node_t before = get_node(list, index), after;
    CHECK(before.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN);
    OK(xuiWidgetPerformAccessibleAction(list, before.iId, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL));
    after = get_node(list, index);
    end_list = xuiMessageListGetScroll(list);
    end_inner = scroll_axis(inner, 0);
    end_outer = scroll_axis(outer, 0);
    end_inner_x = scroll_axis(inner, 1);
    end_outer_x = scroll_axis(outer, 1);
    printf("%s: height %d/%d; list %.0f -> %.0f, inner %.0f -> %.0f, outer %.0f -> %.0f\n",
        scenario, after.tBounds.fH, height, start_list, end_list,
        start_inner, end_inner, start_outer, end_outer);
    CHECK(after.tBounds.fH == height && !(after.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN));
    CHECK(after.iId == before.iId);
    CHECK((end_list - start_list) * direction > 0);
    CHECK((end_inner - start_inner) * direction > 0);
    CHECK((end_outer - start_outer) * direction > 0);
    OK(xuiWidgetPerformAccessibleAction(list, before.iId, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL));
    CHECK(xuiMessageListGetScroll(list) == end_list && scroll_axis(inner, 0) == end_inner &&
        scroll_axis(outer, 0) == end_outer && scroll_axis(inner, 1) == end_inner_x &&
        scroll_axis(outer, 1) == end_outer_x);
    CHECK(xuiGetFocusWidget(xuiWidgetGetContext(list)) == focus && xuiMessageListGetSelected(list) == selected);
}

static void expect_fixed_clip(xui_widget list, int index, xui_widget inner, xui_widget outer,
    const char* scenario)
{
    float inner_x = scroll_axis(inner, 1), inner_y = scroll_axis(inner, 0);
    float outer_x = scroll_axis(outer, 1), outer_y = scroll_axis(outer, 0);
    xui_accessible_node_t node = get_node(list, index);
    CHECK(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN);
    OK(xuiWidgetPerformAccessibleAction(list, node.iId, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL));
    node = get_node(list, index);
    CHECK((node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && node.tBounds.fH == 0);
    CHECK(scroll_axis(inner, 1) == inner_x && scroll_axis(inner, 0) == inner_y &&
        scroll_axis(outer, 1) == outer_x && scroll_axis(outer, 0) == outer_y);
    printf("%s: height %d, inner %.0f/%.0f -> %.0f/%.0f, outer %.0f/%.0f -> %.0f/%.0f\n",
        scenario, node.tBounds.fH, inner_x, inner_y, scroll_axis(inner, 1), scroll_axis(inner, 0),
        outer_x, outer_y, scroll_axis(outer, 1), scroll_axis(outer, 0));
}

static int clear_on_arrange(xui_widget host, xui_rect_t rect, void* user)
{
    (void)host; (void)rect;
    return xuiMessageListClear((xui_widget)user);
}
#endif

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

#if XUI_ENABLE_SCROLL_VIEW
    {
        xui_widget outer = scroll_host(root_widget, (xui_rect_t){0, 0, 350, 72}, 450);
        xui_widget inner = scroll_host(xuiScrollViewGetContentWidget(outer),
            (xui_rect_t){0, 140, 330, 104}, 460);
        xui_widget focus;
        int tail = find_node(list, XUI_ACCESSIBLE_ROLE_LIST_ITEM, "Later message");
        int tail_height = xuiMessageListGetNodeRect(list, 1).fH;
        int cell_width = get_node(list, cell).tBounds.fW;
        uint64_t cell_id = get_node(list, cell).iId;
        OK(xuiWidgetRemoveFromParent(host));
        OK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(inner), host));
        OK(xuiWidgetSetRect(host, (xui_rect_t){0, 160, 308, 136}));
        OK(xuiWidgetSetRect(list, (xui_rect_t){12, -20, 280, 156}));
        OK(xuiWidgetCreate(context, &focus));
        OK(xuiWidgetAddChild(root_widget, focus));
        OK(xuiWidgetSetRect(focus, (xui_rect_t){0, 150, 70, 30}));
        OK(xuiWidgetSetFocusable(focus, 1));
        OK(xuiLayout(context));
        OK(xuiSetFocusWidget(context, focus));
        OK(xuiMessageListSetSelected(list, 0));

        OK(xuiMessageListSetScroll(list, 0));
        expect_nested_reveal(list, tail, tail_height, inner, outer, focus, 1, "plain row below two hosts");
        OK(xuiScrollViewSetOffset(inner, 0, 460));
        OK(xuiScrollViewSetOffset(outer, 0, 450));
        OK(xuiMessageListScrollToEnd(list));
        expect_nested_reveal(list, first, first_height, inner, outer, focus, -1, "document text above two hosts");
        OK(xuiScrollViewSetOffset(inner, 0, 0));
        OK(xuiScrollViewSetOffset(outer, 0, 0));
        OK(xuiMessageListSetScroll(list, 0));
        expect_nested_reveal(list, cell, cell_height, inner, outer, focus, 1, "table cell below two hosts");

        OK(xuiWidgetSetRect(inner, (xui_rect_t){380, 140, 330, 104}));
        OK(xuiWidgetSetRect(host, (xui_rect_t){360, 160, 308, 136}));
        OK(xuiScrollViewSetContentSize(inner, 700, 460));
        OK(xuiScrollViewSetContentSize(outer, 750, 450));
        OK(xuiLayout(context));
        OK(xuiScrollViewSetOffset(inner, 0, 0));
        OK(xuiScrollViewSetOffset(outer, 0, 0));
        OK(xuiMessageListSetScroll(list, 0));
        expect_nested_reveal(list, cell, cell_height, inner, outer, focus, 1, "table cell below and right");
        CHECK(cell_width > 0 && get_node(list, cell).tBounds.fW == cell_width);
        CHECK(scroll_axis(inner, 1) > 0 && scroll_axis(outer, 1) > 0);

        node = get_node(list, cell);
        if (node.tBounds.fH == cell_height) {
            /* Place a short viewport inside the cell while the cell still crosses the list edge. */
            float list_y = xuiMessageListGetScroll(list) - 10;
            float inner_y = scroll_axis(inner, 0), inner_x = scroll_axis(inner, 1);
            float outer_y = scroll_axis(outer, 0) + node.tBounds.fY + 12;
            float outer_x = scroll_axis(outer, 1);
            int scrollbar = 72 - xuiScrollViewGetViewportRect(outer).fH;
            CHECK(scrollbar == 8);
            for (int height = 12; height <= 20; height += 8) {
                int short_height;
                OK(xuiWidgetSetRect(outer, (xui_rect_t){0, 0, 350, height}));
                OK(xuiLayout(context));
                OK(xuiMessageListSetScroll(list, list_y));
                OK(xuiScrollViewSetOffset(outer, outer_x, outer_y));
                short_height = xuiScrollViewGetViewportRect(outer).fH;
                node = get_node(list, cell);
                printf("short ScrollView height %d: viewport %d, cell visible height %d\n",
                    height, short_height, node.tBounds.fH);
                CHECK(short_height == height - 8 && node.tBounds.fH == short_height);
                OK(xuiWidgetPerformAccessibleAction(list, cell_id, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL));
                CHECK(xuiMessageListGetScroll(list) == list_y && scroll_axis(inner, 0) == inner_y &&
                    scroll_axis(outer, 0) == outer_y && scroll_axis(inner, 1) == inner_x &&
                    scroll_axis(outer, 1) == outer_x);
            }
            OK(xuiWidgetSetRect(outer, (xui_rect_t){0, 0, 350, 72}));
            OK(xuiLayout(context));
        }

        OK(xuiWidgetSetRect(host, (xui_rect_t){360, 160, 308, 20}));
        OK(xuiWidgetSetRect(list, (xui_rect_t){12, 40, 280, 156}));
        OK(xuiLayout(context));
        OK(xuiScrollViewSetOffset(inner, 70, 60));
        OK(xuiScrollViewSetOffset(outer, 50, 90));
        expect_fixed_clip(list, cell, inner, outer, "ordinary clip between list and inner ScrollView");
        OK(xuiWidgetSetRect(host, (xui_rect_t){360, 160, 308, 136}));
        OK(xuiWidgetSetRect(list, (xui_rect_t){12, -20, 280, 156}));

        xui_widget fixed;
        OK(xuiWidgetCreate(context, &fixed));
        OK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(outer), fixed));
        OK(xuiWidgetSetRect(fixed, (xui_rect_t){380, 100, 330, 20}));
        OK(xuiWidgetSetOverflow(fixed, XUI_OVERFLOW_CLIP));
        OK(xuiWidgetRemoveFromParent(inner));
        OK(xuiWidgetAddChild(fixed, inner));
        OK(xuiWidgetSetRect(inner, (xui_rect_t){0, 40, 330, 104}));
        OK(xuiLayout(context));
        expect_fixed_clip(list, cell, inner, outer, "ordinary clip between the two ScrollViews");
        OK(xuiWidgetRemoveFromParent(inner));
        OK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(outer), inner));
        OK(xuiWidgetSetRect(inner, (xui_rect_t){380, 140, 330, 104}));
        OK(xuiLayout(context));

        OK(xuiScrollViewSetOffset(inner, 0, 0));
        OK(xuiScrollViewSetOffset(outer, 0, 0));
        OK(xuiMessageListSetScroll(list, 0));
        OK(xuiWidgetSetLayoutCompleteCallback(host, clear_on_arrange, list));
        OK(xuiWidgetInvalidate(host, XUI_WIDGET_DIRTY_LAYOUT));
        CHECK(xuiWidgetPerformAccessibleAction(list, cell_id,
            XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL) == XUI_ERROR_BUSY);
        CHECK(xuiMessageListGetNodeCount(list) == 0 && scroll_axis(outer, 0) == 0 && scroll_axis(outer, 1) == 0);
        OK(xuiWidgetSetLayoutCompleteCallback(host, NULL, NULL));
    }
#endif

    xuiDocumentRelease(document);
    OK(xuiDestroyChecked(context));
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    if (!failures) puts("Embedded MessageList accessibility scroll passed");
    return failures ? 1 : 0;
}
