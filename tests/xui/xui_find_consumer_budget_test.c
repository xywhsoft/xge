#include "xui.h"
#include "xui_document_ui.h"
#include "xui_test_proxy.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LENGTH = 256 * 1024, WARM_BUDGET = 16 * 1024 };
static char text[LENGTH + 1];

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "fixture line %d: %s\n", __LINE__, #c); exit(2); } } while (0)
#define OK(c) ((c) == XUI_OK)

static int frame(xui_context c)
{
    return OK(xuiDispatchPendingEvents(c)) && OK(xuiUpdate(c, 0)) && OK(xuiLayout(c));
}

static int step(xui_context c, uint32_t modifiers)
{
    return OK(xuiInputKeyDown(c, XUI_KEY_F3, modifiers)) && OK(xuiInputKeyUp(c, XUI_KEY_F3, modifiers)) && frame(c);
}

static xui_widget find_input(xui_widget w)
{
    if (!w) return NULL;
    if (xuiWidgetIsType(w, xuiInputGetType(xuiWidgetGetContext(w)))) return w;
    for (xui_widget child = xuiWidgetGetFirstChild(w); child; child = xuiWidgetGetNextSibling(child)) {
        xui_widget input = find_input(child);
        if (input) return input;
    }
    return NULL;
}

static int selection(xui_widget editor, int doc, int next)
{
    if (doc) {
        xui_doc_range_t match, selected;
        int active = 0;
        return OK(xuiDocumentViewGetFindResult(editor, next, &match, &active)) && active &&
            OK(xuiDocumentViewGetSelection(editor, &selected)) &&
            selected.tAnchor.iNodeId == match.tAnchor.iNodeId && selected.tAnchor.iOffset == match.tAnchor.iOffset &&
            selected.tCaret.iNodeId == match.tCaret.iNodeId && selected.tCaret.iOffset == match.tCaret.iOffset;
    }
    int start, end;
    return OK(xuiTextEditGetSelection(editor, &start, &end)) &&
        start == (next ? LENGTH - 6 : 0) && end == (next ? LENGTH : 6);
}

static void measure(xui_context c, xui_widget editor, int doc, int next)
{
    xallocationbudget* budget = NULL;
    xallocationscope scope = {0};
    xallocationbudgetinfo info = {.Size = sizeof(info)};
    REQUIRE(xrtAllocationBudgetCreate(SIZE_MAX, &budget) && xrtAllocationBudgetEnter(budget, &scope));
    int result = step(c, next ? 0 : XUI_MOD_SHIFT) && selection(editor, doc, next);
    REQUIRE(xrtAllocationBudgetLeave(&scope) && xrtAllocationBudgetInfo(budget, &info));
    printf("%s F3 %s: status=%d peak requested XRT bytes=%zu, rejected=%llu\n",
        doc ? "DocumentEditor" : "TextEdit", next ? "tail" : "head", result, info.PeakBytes,
        (unsigned long long)info.Rejections);
    xrtAllocationBudgetFree(budget);
    REQUIRE(result && !info.Rejections && info.PeakBytes <= WARM_BUDGET);
}

static void audit(int doc)
{
    const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
    xui_test_proxy_state_t proxy;
    xui_context c = NULL;
    xui_font font = NULL;
    xui_widget editor = NULL, window = NULL;
    xui_document document = NULL;
    xuiTestProxyInit(&proxy);
    REQUIRE(OK(xuiCreateEx(&desc, &c)) && OK(xuiSetProxy(c, &proxy.tProxy)) && OK(xuiInputViewport(c, 920, 660)));
    REQUIRE(OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "probe.ttf", 14, 0)) && OK(xuiSetDefaultFont(c, font)));
    if (doc) {
        REQUIRE(OK(xuiDocumentCreate(NULL, &document)));
        xui_doc_editor_desc_t setup = {.iSize = sizeof(setup), .tView = {.iSize = sizeof(setup.tView), .pDocument = document}};
        REQUIRE(OK(xuiDocumentEditorCreate(c, &setup, &editor)) && OK(xuiSetRootWidget(c, editor)) &&
            OK(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, 920, 660})) && OK(xuiEditSetText(editor, text)) &&
            OK(xuiDocumentEditorFlush(editor)) && frame(c) && OK(xuiDocumentEditorOpenFind(editor)) && frame(c));
        window = xuiDocumentEditorGetFindWindow(editor);
    } else {
        xui_text_edit_desc_t setup = {.iSize = sizeof(setup), .sText = text};
        REQUIRE(OK(xuiTextEditCreate(c, &editor, &setup)) && OK(xuiSetRootWidget(c, editor)) &&
            OK(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, 920, 660})) && OK(xuiTextEditSetSelection(editor, 0, 0)) &&
            frame(c) && OK(xuiTextEditOpenFind(editor)) && frame(c));
        window = xuiTextEditGetFindWindow(editor);
    }
    xui_widget input = window ? find_input(xuiWindowGetClientWidget(window)) : NULL;
    xui_accessible_node_t node = {.iSize = sizeof(node)};
    REQUIRE(input && OK(xuiWidgetGetAccessibleNode(input, 0, &node)) &&
        OK(xuiWidgetSetAccessibleTextValue(input, node.iId, "needle")) && frame(c));
    if (doc) {
        uint64_t count = 0;
        REQUIRE(OK(xuiDocumentViewGetFindResultCount(editor, &count)) && count == 2 &&
            OK(xuiDocumentViewActivateFindResult(editor, 0, NULL)) && frame(c));
    } else if (!selection(editor, 0, 0)) {
        REQUIRE(step(c, 0) && selection(editor, 0, 0));
    }
    REQUIRE(OK(xuiSetFocusWidget(c, input)) && frame(c));
    REQUIRE(step(c, 0) && selection(editor, doc, 1) && step(c, XUI_MOD_SHIFT) && selection(editor, doc, 0));
    const uint64_t revision = doc ? xuiDocumentGetRevision(document) : (uint64_t)xuiTextEditGetChangeCount(editor);
    for (int i = 0; i < 2; ++i) {
        measure(c, editor, doc, 1);
        measure(c, editor, doc, 0);
    }
    REQUIRE(xuiGetFocusWidget(c) == input);
    REQUIRE(revision == (doc ? xuiDocumentGetRevision(document) : (uint64_t)xuiTextEditGetChangeCount(editor)));
    REQUIRE(OK(xuiDestroyChecked(c)));
    if (document) xuiDocumentRelease(document);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
}

int main(void)
{
    memset(text, '.', LENGTH);
    for (size_t i = 127; i < LENGTH - 1; i += 128) text[i] = '\n';
    memcpy(text, "needle", 6);
    memcpy(text + LENGTH - 6, "needle", 6);
    audit(0);
    audit(1);
    printf("Find consumer warm-budget test passed (limit %d bytes per step)\n", WARM_BUDGET);
    return 0;
}
