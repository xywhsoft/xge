#include "xui.h"
#include "xui_document_ui.h"
#include "xui_test_proxy.h"
#include <stdio.h>
#include <string.h>

static int checks, failures;
static const char* phase;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("%s:%d: %s\n", phase, __LINE__, #c); } } while (0)
#define REQUIRE(c) do { int before = failures; CHECK(c); if (failures != before) goto done; } while (0)

static xui_widget part(xui_widget parent, xui_widget_type type, int n)
{
    for (xui_widget w = xuiWidgetGetFirstChild(parent); w; w = xuiWidgetGetNextSibling(w))
        if (xuiWidgetIsType(w, type) && n-- == 0) return w;
    return NULL;
}

static int frame(xui_context context)
{
    return xuiDispatchPendingEvents(context) == XUI_OK && xuiUpdate(context, .016f) == XUI_OK &&
        xuiLayout(context) == XUI_OK && xuiRenderPrepare(context) == XUI_OK;
}

static int inside(xui_rect_t outer, xui_rect_t inner)
{
    return inner.fW > 0 && inner.fH > 0 && inner.fX >= outer.fX && inner.fY >= outer.fY &&
        inner.fX + inner.fW <= outer.fX + outer.fW && inner.fY + inner.fH <= outer.fY + outer.fH;
}

static void state(xui_context c, xui_widget edit, xui_widget input, xui_widget replacement, xui_widget table)
{
    int start = -1, end = -1;
    uint64_t count = 0;
    CHECK(xuiGetFocusWidget(c) == input && xuiTableViewGetSelectedRow(table) == 1);
    CHECK(xuiDocumentViewGetFindResultCount(edit, &count) == XUI_OK && count == 2);
    CHECK(!strcmp(xuiInputGetText(input), "alpha") && !strcmp(xuiInputGetText(replacement), "draft"));
    CHECK(xuiInputGetSelection(input, &start, &end) == XUI_OK && start == 1 && end == 4);
}

int main(void)
{
    const xui_context_desc_t cd = {.iSize=sizeof(cd), .iSystemFontPolicy=XUI_SYSTEM_FONT_DISABLED};
    xui_doc_editor_desc_t ed = {.iSize=sizeof(ed), .tView={.iSize=sizeof(ed.tView)}};
    xui_test_proxy_state_t proxy;
    xui_context c = NULL;
    xui_document doc = NULL;
    xui_font small = NULL, large = NULL;
    xui_widget edit = NULL, window, input, replacement, action, option, table, scroll, body;
    xui_scroll_model_t snapshot = {0};
    xui_accessible_node_t node = {.iSize=sizeof(node)};
    float small_row = 0, small_header = 0, row = 0, header = 0;
    int small_input, large_input;

    phase = "open";
    xuiTestProxyInit(&proxy);
    REQUIRE(xuiCreateEx(&cd, &c) == XUI_OK && xuiSetProxy(c, &proxy.tProxy) == XUI_OK);
    REQUIRE(xuiSetLanguage(c, XUI_LANGUAGE_EN) == XUI_OK);
    REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &small, "small.ttf", 14, 0) == XUI_OK);
    REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &large, "large.ttf", 40, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(c, small) == XUI_OK && xuiInputViewport(c, 920, 680) == XUI_OK);
    REQUIRE(xuiDocumentCreate(NULL, &doc) == XUI_OK);
    ed.tView.pDocument = doc;
    REQUIRE(xuiDocumentEditorCreate(c, &ed, &edit) == XUI_OK && xuiSetRootWidget(c, edit) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(edit, (xui_rect_t){0,0,920,680}) == XUI_OK);
    REQUIRE(xuiEditSetText(edit, "alpha beta alpha") == XUI_OK && xuiDocumentEditorFlush(edit) == XUI_OK);
    REQUIRE(frame(c) && xuiDocumentEditorOpenReplace(edit) == XUI_OK && frame(c));
    window = xuiDocumentEditorGetFindWindow(edit);
    REQUIRE(window);
    body = xuiWindowGetClientWidget(window);
    scroll = part(body, xuiScrollViewGetType(c), 0);
    if (scroll) body = xuiScrollViewGetContentWidget(scroll);
    input = part(body, xuiInputGetType(c), 0);
    replacement = part(body, xuiInputGetType(c), 1);
    action = part(body, xuiButtonGetType(c), 2);
    option = part(body, xuiCheckBoxGetType(c), 3);
    table = part(body, xuiTableViewGetType(c), 0);
    REQUIRE(input && replacement && action && option && table);
    REQUIRE(xuiWidgetGetAccessibleNode(input, 0, &node) == XUI_OK && node.iRole == XUI_ACCESSIBLE_ROLE_TEXTBOX &&
        node.sName && !strcmp(node.sName, xuiTranslate(c, XUI_TR_FIND_PLACEHOLDER)) &&
        (node.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
    REQUIRE(xuiWidgetSetAccessibleTextValue(input, node.iId, "alpha") == XUI_OK &&
        xuiInputSetText(replacement, "draft") == XUI_OK);
    REQUIRE(xuiWidgetGetAccessibleNode(action, 0, &node) == XUI_OK && node.iRole == XUI_ACCESSIBLE_ROLE_BUTTON &&
        node.sName && !strcmp(node.sName, xuiTranslate(c, XUI_TR_FIND_ALL)));
    REQUIRE(xuiWidgetPerformAccessibleAction(action, node.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_OK && frame(c));
    REQUIRE(xuiSetFocusWidget(c, input) == XUI_OK && xuiInputSetSelection(input, 1, 4) == XUI_OK);
    REQUIRE(xuiTableViewSetSelectedRow(table, 1) == XUI_OK);
    CHECK(xuiWidgetGetAccessibleNode(table, 0, &node) == XUI_OK &&
        node.iRole == XUI_ACCESSIBLE_ROLE_TABLE && node.iRowCount == 2);
    REQUIRE(xuiTableViewGetDefaultMetrics(table, NULL, &small_row, &small_header) == XUI_OK);
    small_input = xuiWidgetGetRect(input).fH;
    float small_position = xuiTableViewGetColumnWidth(table, 0);
    uint64_t revision = xuiDocumentGetRevision(doc);
    state(c, edit, input, replacement, table);

    phase = "font";
    REQUIRE(xuiSetDefaultFont(c, large) == XUI_OK && xuiLayout(c) == XUI_OK);
    CHECK(xuiInputGetFont(input) == large && xuiButtonGetFont(action) == large && xuiCheckBoxGetFont(option) == large);
    CHECK(xuiWindowGetFont(window) == NULL && xuiTableViewGetFont(table) == NULL);
    CHECK(xuiWindowGetTitleBarRect(window).fH >= 40);
    large_input = xuiWidgetGetRect(input).fH;
    CHECK(large_input > small_input && large_input >= 40);
    REQUIRE(xuiTableViewGetDefaultMetrics(table, NULL, &row, &header) == XUI_OK);
    CHECK(row > small_row && header > small_header && xuiTableViewGetColumnWidth(table, 0) > small_position);
    REQUIRE(xuiRenderPrepare(c) == XUI_OK);
    xui_vec2_t measured = {0};
    xui_text_item_t label = {.iSize=sizeof(label), .pFont=large, .sText=xuiCheckBoxGetText(option),
        .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT};
    REQUIRE(proxy.tProxy.textMeasure(&proxy.tProxy, &label, &measured) == XUI_OK && measured.fX > 0);
    xui_rect_t rendered = xuiCheckBoxGetTextRect(option);
    CHECK(rendered.fW >= measured.fX && rendered.fH >= measured.fY);
    state(c, edit, input, replacement, table);
    CHECK(xuiDocumentGetRevision(doc) == revision);

    phase = "narrow";
    REQUIRE(xuiInputViewport(c, 330, 218) == XUI_OK && frame(c));
    CHECK(inside((xui_rect_t){0,0,330,218}, xuiWidgetGetWorldRect(window)));
    CHECK(scroll && xuiScrollViewGetScrollSnapshot(scroll, &snapshot) == XUI_OK &&
        snapshot.fContentHeight > snapshot.tViewportRect.fH);
    state(c, edit, input, replacement, table);
    if (scroll) {
        REQUIRE(xuiSetFocusWidget(c, option) == XUI_OK && frame(c));
        CHECK(xuiScrollViewGetScrollSnapshot(scroll, &snapshot) == XUI_OK && snapshot.fScrollY > 0);
        CHECK(inside(xuiWidgetGetWorldRect(xuiScrollViewGetViewportWidget(scroll)), xuiWidgetGetWorldRect(option)));
    }

    phase = "restore and idle";
    REQUIRE(xuiInputViewport(c, 920, 680) == XUI_OK && xuiSetDefaultFont(c, small) == XUI_OK && frame(c));
    CHECK(xuiWidgetGetRect(input).fH == small_input && xuiTableViewGetColumnWidth(table, 0) == small_position);
    REQUIRE(xuiInputKeyDown(c, 'F', XUI_MOD_CTRL) == XUI_OK && frame(c));
    CHECK(xuiDocumentEditorGetFindWindow(edit) == window && xuiGetFocusWidget(c) == input &&
        !xuiWidgetGetVisible(replacement) && xuiTableViewGetSelectedRow(table) == 1);
    int measures = xuiTestProxyGetTextMeasureCount(&proxy);
    REQUIRE(frame(c) && frame(c));
    CHECK(xuiTestProxyGetTextMeasureCount(&proxy) == measures && xuiDocumentGetRevision(doc) == revision);
    printf("Document Find input=%d->%d, result row=%.0f->%.0f, header=%.0f->%.0f\n",
        small_input, large_input, small_row, row, small_header, header);

done:
    if (c) CHECK(xuiDestroyChecked(c) == XUI_OK);
    if (doc) xuiDocumentRelease(doc);
    if (large) proxy.tProxy.fontDestroy(&proxy.tProxy, large);
    if (small) proxy.tProxy.fontDestroy(&proxy.tProxy, small);
    printf("Document Find font layout: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
