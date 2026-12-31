#include "xui_test_recorder.h"
#ifdef XUI_TEXT_EDIT_TEST_NATIVE
#include "xge.h"
#endif
#include "../src/xui/core/xui_text_edit.c"
#include <math.h>

static int failures, checks, shapes, draws, failAllocation = -1;
static char drawn[16][128];
static xui_text_shape_proc originalShape;
static xui_draw_text_proc originalDraw;
void* __real_xrtMalloc(size_t size);
void* __wrap_xrtMalloc(size_t size)
{
    if (failAllocation >= 0 && failAllocation-- == 0) return NULL;
    return __real_xrtMalloc(size);
}
#define CHECK(e) do { checks++; if (!(e)) { failures++; printf("FAIL %d: %s\n", __LINE__, #e); } } while (0)

static int shape(xui_test_hooks proxy, const xui_text_item_t* pTextItem, xui_text_shape_t* out)
{
    const char* text = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;
    int size = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->iTextSize : 0;

    int ret, i, count = 0;
    shapes++;
    ret = originalShape(proxy, pTextItem, out);
    if (ret != XUI_OK) return ret;
    for (i = 0; i < out->iClusterCount; i++) {
        xui_text_cluster_t cluster = out->pClusters[i];
        if (i + 2 < out->iClusterCount && cluster.iTextStart + 3 <= size &&
            memcmp(text + cluster.iTextStart, "ffi", 3) == 0) {
            cluster.iTextEnd = out->pClusters[i + 2].iTextEnd;
            cluster.fAdvance = 15;
            i += 2;
        }
        out->pClusters[count++] = cluster;
    }
    out->iClusterCount = count;
    out->fWidth = 0;
    for (i = 0; i < count; i++) out->fWidth += out->pClusters[i].fAdvance;
    return XUI_OK;
}
static int draw_text(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* pTextItem, xui_rect_t rect, uint32_t color, uint32_t flags)
{
    const char* text = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;
    int size = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->iTextSize : 0;

    if (draws < 16) {
        if (size < 0) size = text != NULL ? (int)strlen(text) : 0;
        if (size >= (int)sizeof(drawn[draws])) size = (int)sizeof(drawn[draws]) - 1;
        if (size > 0 && text != NULL) memcpy(drawn[draws], text, (size_t)size);
        drawn[draws][size] = '\0';
    }
    draws++;
    return originalDraw(proxy, draw, pTextItem, rect, color, flags);
}

static void run_case(const char* raw, int width, int wrap, const char* first,
    const char* second, float firstWidth, int joined)
{
    xui_test_recorder_t proxy;
    xui_context context = NULL;
    xui_widget edit = NULL;
    xui_font font = NULL;
    xui_surface surface = NULL;
    xui_draw_context draw = NULL;
    xui_text_edit_desc_t desc = {0};
    xui_text_edit_data_t* data;
    xui_text_layout normal;
    xui_rect_t content;
    int i, before, next, direct, length = (int)strlen(raw);
    xui_vec2_t measured;
    xuiTestRecorderInit(&proxy);
    originalShape = proxy.hooks.textShape; proxy.hooks.textShape = shape;
    originalDraw = proxy.hooks.drawText; proxy.hooks.drawText = draw_text;
    CHECK(xuiCreate(&context) == XUI_OK);
    CHECK(xuiTestRecord(context, &proxy.hooks) == XUI_OK);
    CHECK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "display.ttf", 20, 0) == XUI_OK);
    CHECK(xuiSetDefaultFont(context, font) == XUI_OK);
    CHECK(xuiSetViewportSize(context, width, 160) == XUI_OK);
    desc.iSize = sizeof(desc); desc.pFont = font; desc.sText = raw; desc.bWordWrap = wrap;
    CHECK(xuiTextEditCreate(context, &edit, &desc) == XUI_OK);
    CHECK(xuiWidgetSetPadding(edit, (xui_thickness_t){0, 0, 0, 0}) == XUI_OK);
    CHECK(xuiSetRootWidget(context, edit) == XUI_OK);
    CHECK(xuiLayout(context) == XUI_OK);
    CHECK(xuiTextEditGetLineCount(edit) == (second != NULL ? 2 : 1));
    data = __xuiTextEditGetData(edit);
    CHECK(data != NULL && (data->tTextLayout.pLayout != NULL || data->bDirectLayout));
    if (data == NULL || data->pLines == NULL) goto cleanup;
    CHECK(data->iLineCount == (second != NULL ? 2 : 1));
    CHECK(fabsf(data->pLines[0].fW - firstWidth) < 0.001f);
    CHECK(strcmp(xuiTextEditGetText(edit), raw) == 0);
    CHECK(xuiTestSurfaceCreate(&proxy, &surface, width, 160, XUI_SURFACE_USAGE_TARGET) == XUI_OK);
    CHECK(proxy.hooks.drawBegin(&proxy.hooks, &draw, surface) == XUI_OK);
    draws = 0;
    CHECK(__xuiTextEditCacheRender(edit, draw, 0, NULL) == XUI_OK);
    CHECK(draws == (second != NULL ? 2 : 1));
    CHECK(strcmp(drawn[0], first) == 0);
    if (second) CHECK(strcmp(drawn[1], second) == 0);
    measured = __xuiTextEditMeasureRange(edit, data, font, 0, data->pLines[0].iEnd);
    CHECK(measured.fX == firstWidth);
    content = xuiTextEditGetTextRect(edit);
    CHECK(content.fX == 0 && content.fY == 0 && content.fW == width && content.fH == 160);
    const xui_rect_t painted = data->tCursorRect, queried = xuiTextEditGetCursorRect(edit);
    CHECK(painted.fX == queried.fX && painted.fY == queried.fY &&
        painted.fW == queried.fW && painted.fH == queried.fH && painted.fH > 0);
    (void)__xuiTextEditOffsetFromPoint(edit, data, content.fX + firstWidth + 1,
        content.fY + data->fLineHeight * 0.5f, 0, NULL, NULL);
    before = shapes;
    for (i = 0; i < 32; i++) {
        CHECK(__xuiTextEditOffsetFromPoint(edit, data, content.fX + firstWidth + 1,
            content.fY + data->fLineHeight * 0.5f, 0, NULL, NULL) == data->pLines[0].iEnd);
    }
    CHECK(shapes == before);
    if (second && strcmp(first, "ab-") == 0) {
        /* The visible hyphen occupies [20,30) and maps to the two-byte SHY. */
        float y = content.fY + data->fLineHeight * 0.5f;
        CHECK(__xuiTextEditOffsetFromPoint(edit, data, content.fX + 22, y, 0, NULL, NULL) == 2);
        CHECK(__xuiTextEditOffsetFromPoint(edit, data, content.fX + 25, y, 0, NULL, NULL) == 4);
        CHECK(__xuiTextEditOffsetFromPoint(edit, data, content.fX + 28, y, 1, NULL, NULL) == 2);
        CHECK(shapes == before);
    }
    if (joined == 1) {
        CHECK(xuiInternalTextLayoutNextCaret(data->tTextLayout.pLayout, 1, length, &next) == XUI_OK);
        CHECK(next == length - 1);
        for (i = 0; i < 35; i++) {
            int offset = __xuiTextEditOffsetFromPoint(edit, data, content.fX + i,
                content.fY + data->fLineHeight * 0.5f, 0, NULL, NULL);
            CHECK(offset == 0 || offset == 1 || offset == length - 1 || offset == length);
        }
    }
    if (joined == 2) {
        for (i = 1; i < 20; i += 8) {
            int start = -1, end = -1;
            int offset = __xuiTextEditOffsetFromPoint(edit, data, content.fX + i,
                content.fY + data->fLineHeight * 0.5f, 1, NULL, NULL);
            CHECK(__xuiTextEditSelectWordAt(edit, data, offset) == XUI_OK);
            CHECK(xuiTextEditGetSelection(edit, &start, &end) == XUI_OK);
            CHECK(start == (i < 10 ? 0 : 3) && end == (i < 10 ? 3 : 6));
        }
    }
    if (!second && strcmp(raw, "ab\xC2\xAD" "cd") == 0) {
        measured = __xuiTextEditMeasureRange(edit, data, font, 2, 4);
        CHECK(measured.fX == 0.0f);
        CHECK(xuiTextEditSetSelection(edit, 2, 4) == XUI_OK);
        CHECK(xuiTextEditCopy(edit) == XUI_OK);
        CHECK(strcmp(xuiTestRecorderGetClipboardText(&proxy), "\xC2\xAD") == 0);
    }
    CHECK(xuiTextEditSetSelection(edit, 0, length) == XUI_OK);
    CHECK(xuiTextEditCopy(edit) == XUI_OK);
    CHECK(strcmp(xuiTestRecorderGetClipboardText(&proxy), raw) == 0);
    CHECK(xuiTextEditSetSelection(edit, length, length) == XUI_OK);
    CHECK(__xuiTextEditInsertText(edit, data, "!", 1) == XUI_OK);
    CHECK(xuiTextEditUndo(edit) == XUI_OK);
    CHECK(strcmp(xuiTextEditGetText(edit), raw) == 0);
    CHECK(xuiLayout(context) == XUI_OK);
    /* The optimized undo path may patch a direct line without invalidating its
     * geometry. Force the dirty state required by this allocation rollback test. */
    __xuiTextEditMarkLinesDirty(data);
    normal = data->tTextLayout.pLayout;
    failAllocation = 0;
    CHECK(__xuiTextEditBuildLines(edit, data, font, data->fLineGap, (float)width + 1) == XUI_ERROR_OUT_OF_MEMORY);
    failAllocation = -1;
    CHECK(data->tTextLayout.pLayout == normal && data->bLinesDirty);
    CHECK(__xuiTextEditBuildLines(edit, data, font, data->fLineGap, (float)width) == XUI_OK);
    CHECK(xuiSetVirtualDpi(context, 1.5f) == XUI_OK);
    CHECK(xuiLayout(context) == XUI_OK);
    CHECK(xuiTextEditGetLineCount(edit) > 0);
    CHECK(data->tTextLayout.iDpiGeneration == context->iDpiGeneration);
    CHECK(xuiSetFocusWidget(context, edit) == XUI_OK);
    CHECK(xuiTextEditSetSelection(edit, length, length) == XUI_OK);
    normal = data->tTextLayout.pLayout;
    direct = data->bDirectLayout;
    CHECK(xuiInputImeComposition(context, "x\xC2\xAD" "y", -1, 0, 4) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
    CHECK(data->bImeActive);
    draws = 0;
    CHECK(__xuiTextEditCacheRender(edit, draw, 0, NULL) == XUI_OK);
    CHECK(data->tTextLayout.pLayout == normal);
    CHECK(data->tImeTextLayout.pLayout != NULL && data->tImeTextLayout.pLayout != normal);
    if (normal != NULL) CHECK(strcmp(xuiTextLayoutGetText(normal), raw) == 0);
    else CHECK(data->bDirectLayout == direct);
    CHECK(strcmp(xuiTextEditGetText(edit), raw) == 0);
    CHECK(__xuiTextEditImeRect(edit, NULL).fH > 0);
    CHECK(data->tTextLayout.pLayout == normal);
    CHECK(proxy.hooks.drawEnd(&proxy.hooks, draw) == XUI_OK);
cleanup:
    xuiDestroy(context);
    proxy.hooks.surfaceDestroy(&proxy.hooks, surface);
    proxy.hooks.fontDestroy(&proxy.hooks, font);
}
static void fontless_case(void)
{
    static const char raw[] = "ab\xC2\xAD" "cd\r\nE\rF\nG\vH\fI\xC2\x85" "J\xE2\x80\xA8" "K\xE2\x80\xA9";
    const xui_context_desc_t config = {.iSize=sizeof(config), .iSystemFontPolicy=XUI_SYSTEM_FONT_DISABLED};
    xui_test_recorder_t proxy;
    xui_context context = NULL;
    xui_widget edit = NULL;
    xui_font font = NULL;
    xui_text_edit_desc_t desc = {0};
    xui_text_edit_data_t* data;
    int start, end, i, offsets[9][2];
    xuiTestRecorderInit(&proxy);
    CHECK(xuiCreateEx(&config, &context) == XUI_OK);
    CHECK(xuiTestRecord(context, &proxy.hooks) == XUI_OK);
    CHECK(xuiGetDefaultFont(context) == NULL);
    CHECK(xuiSetViewportSize(context, 100, 300) == XUI_OK);
    desc.iSize = sizeof(desc); desc.sText = raw; desc.bWordWrap = 1;
    CHECK(xuiTextEditCreate(context, &edit, &desc) == XUI_OK);
    CHECK(xuiSetRootWidget(context, edit) == XUI_OK);
    CHECK(xuiLayout(context) == XUI_OK);
    CHECK(xuiTextEditGetLineCount(edit) == 9);
    CHECK(xuiTextEditSetSelection(edit, 2, 4) == XUI_OK);
    CHECK(xuiTextEditGetSelection(edit, &start, &end) == XUI_OK && start == 2 && end == 4);
    CHECK(xuiTextEditCopy(edit) == XUI_OK);
    CHECK(strcmp(xuiTestRecorderGetClipboardText(&proxy), "\xC2\xAD") == 0);
    data = __xuiTextEditGetData(edit);
    CHECK(data->tTextLayout.pLayout == NULL && data->fContentWidth == 0);
    for (i = 0; i < 9; i++) {
        offsets[i][0] = data->pLines[i].iStart;
        offsets[i][1] = data->pLines[i].iEnd;
    }
    CHECK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "display.ttf", 20, 0) == XUI_OK);
    CHECK(xuiTextEditSetFont(edit, font) == XUI_OK);
    CHECK(xuiTextEditGetLineCount(edit) == 9);
    CHECK(data->tTextLayout.pLayout != NULL && data->pLines[0].fW == 40);
    for (i = 0; i < 9; i++) {
        CHECK(data->pLines[i].iStart == offsets[i][0] && data->pLines[i].iEnd == offsets[i][1]);
    }
    CHECK(xuiTextEditSetFont(edit, NULL) == XUI_OK);
    CHECK(xuiTextEditGetLineCount(edit) == 9);
    CHECK(data->tTextLayout.pLayout == NULL && data->fContentWidth == 0);
    CHECK(xuiTextEditGetSelection(edit, &start, &end) == XUI_OK && start == 2 && end == 4);
    CHECK(strcmp(xuiTextEditGetText(edit), raw) == 0);
    xuiDestroy(context);
    proxy.hooks.fontDestroy(&proxy.hooks, font);
}
static void check_long_wrap(xui_context context, xui_widget edit, xui_font font, bool cached)
{
    xui_text_layout reference = NULL;
    xui_text_edit_data_t* data = __xuiTextEditGetData(edit);
    int count = xuiTextEditGetLineCount(edit);
    CHECK((data->tWrapText.tChunks.bValid != 0) == cached);
    const xui_text_layout_desc_t desc = {.iSize = sizeof(desc), .pFont = font,
        .sText = xuiTextEditGetText(edit), .iTextSize = -1, .fMaxWidth = data->fLastLayoutWidth,
        .fMaxHeight = XUI_LAYOUT_UNBOUNDED, .iWrapMode = XUI_TEXT_WRAP_WORD};
    CHECK(xuiTextLayoutCreate(context, &reference, &desc) == XUI_OK);
    if (!reference) return;
    int referenceCount = xuiTextLayoutGetLineCount(reference);
    CHECK(referenceCount == count);
    for (int i = 0; i < count && i < referenceCount; i++) {
        xui_text_line_t row;
        int status = xuiTextLayoutGetLine(reference, i, &row);
        CHECK(status == XUI_OK);
        if (status != XUI_OK) break;
        CHECK(data->pLines[i].iStart == row.iTextOffset &&
              data->pLines[i].iEnd == row.iTextOffset + row.iTextSize &&
              fabsf(data->pLines[i].fW - row.fW) < 0.001f);
    }
    xuiTextLayoutDestroy(reference);
}

static void long_wrap_case(bool native, const char* fontPath)
{
    xui_test_recorder_t mock;
    xui_test_hooks proxy = NULL;
    xui_context context = NULL;
    xui_widget edit = NULL;
    xui_font font = NULL;
    const char unit[] = "AV ffi, M--W /.. 120.4; aaaaaaaaaaaaa... ";
    char raw[5 * 4096 + 19];
    for (size_t i = 0; i < sizeof(raw) - 1; i++) raw[i] = unit[i % (sizeof(unit) - 1)];
    memcpy(raw + 4095, "ffi", 3);
    memset(raw + sizeof(raw) - 15, ' ', 14);
    raw[sizeof(raw) - 1] = '\0';
    if (!native) {
        xuiTestRecorderInit(&mock);
        proxy = &mock.hooks;
        originalShape = proxy->textShape; proxy->textShape = shape;
    }
    CHECK(xuiCreate(&context) == XUI_OK);
    if (!native) CHECK(xuiTestRecord(context, proxy) == XUI_OK);
    CHECK((native ? xuiContextXgeLoadFont(context, &font, fontPath, 20, XUI_FONT_FORMAT_TTF) :
        proxy->fontLoadFile(proxy, &font, fontPath, 20, 0)) == XUI_OK);
    if (!font) { xuiDestroy(context); return; }
    CHECK(xuiSetDefaultFont(context, font) == XUI_OK);
    CHECK(xuiSetViewportSize(context, 177, 160) == XUI_OK);
    const xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .pFont = font, .sText = raw, .bWordWrap = 1};
    CHECK(xuiTextEditCreate(context, &edit, &desc) == XUI_OK);
    CHECK(xuiWidgetSetPadding(edit, (xui_thickness_t){0, 0, 0, 0}) == XUI_OK);
    CHECK(xuiSetRootWidget(context, edit) == XUI_OK);
    CHECK(xuiLayout(context) == XUI_OK);
    check_long_wrap(context, edit, font, XGE_ENABLE_HARFBUZZ != 0);
    CHECK(xuiSetViewportSize(context, 341, 160) == XUI_OK);
    CHECK(xuiLayout(context) == XUI_OK);
    check_long_wrap(context, edit, font, XGE_ENABLE_HARFBUZZ != 0);
    CHECK(xuiTextEditSetSelection(edit, 4095, 4095) == XUI_OK);
    CHECK(__xuiTextEditInsertText(edit, __xuiTextEditGetData(edit), "office ", 7) == XUI_OK);
    check_long_wrap(context, edit, font, XGE_ENABLE_HARFBUZZ != 0);
    CHECK(xuiTextEditUndo(edit) == XUI_OK);
    CHECK(strcmp(xuiTextEditGetText(edit), raw) == 0);
    check_long_wrap(context, edit, font, XGE_ENABLE_HARFBUZZ != 0);
    CHECK(xuiTextEditRedo(edit) == XUI_OK);
    check_long_wrap(context, edit, font, XGE_ENABLE_HARFBUZZ != 0);
    xui_text_edit_data_t* data = __xuiTextEditGetData(edit);
    CHECK(xuiSetFocusWidget(context, edit) == XUI_OK);
    CHECK(xuiTextEditSetSelection(edit, 4099, 4100) == XUI_OK);
    CHECK(xuiInputImeComposition(context, "a", 1, 0, 1) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(context) == XUI_OK && data->bImeActive);
    CHECK(xuiTextEditGetLineCount(edit) > 0 && (data->tWrapText.tChunks.bValid != 0) == (XGE_ENABLE_HARFBUZZ != 0));
    CHECK(xuiTextEditDeleteSelection(edit) == XUI_OK);
    CHECK(data->tWrapText.tChunks.iPreparation == 0);
    CHECK(xuiInputImeComposition(context, "", 0, 0, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(context) == XUI_OK && !data->bImeActive);
    check_long_wrap(context, edit, font, XGE_ENABLE_HARFBUZZ != 0);
    const int tail = (int)strlen(xuiTextEditGetText(edit));
    CHECK(xuiTextEditSetSelection(edit, tail, tail) == XUI_OK);
    CHECK(__xuiTextEditInsertText(edit, __xuiTextEditGetData(edit), "\xE4\xBD\xA0", 3) == XUI_OK);
    check_long_wrap(context, edit, font, false);
    xuiDestroy(context);
    CHECK(xuiFontReleaseChecked(font) == XUI_OK);
}

#ifdef XUI_TEXT_EDIT_TEST_NATIVE
static int native_frame(void* user)
{
    int status = xgeBegin();
    CHECK(status == XGE_OK);
    if (status == XGE_OK) {
        long_wrap_case(true, (const char*)user);
        CHECK(xgeEnd() == XGE_OK);
    }
    xgeQuit();
    return status;
}
#endif

int main(int argc, char** argv)
{
#ifdef XUI_TEXT_EDIT_TEST_NATIVE
    if (argc == 2) {
        const xge_desc_t desc = {.iWidth = 360, .iHeight = 180, .iFlags = XGE_INIT_OFFSCREEN,
            .iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "TextEdit wrap geometry"};
        int status = xgeInit(&desc);
        CHECK(status == XGE_OK);
        if (status == XGE_OK) CHECK(xgeRun(native_frame, argv[1]) == XGE_OK);
        xgeUnit();
        printf("TextEdit native wrap: %d checks, %d failures\n", checks, failures);
        return failures != 0;
    }
#else
    (void)argc;
    (void)argv;
#endif
    run_case("ab\xC2\xAD" "cd", 30, 1, "ab-", "cd", 30, 0);
    run_case("ab\xC2\xAD" "cd", 100, 1, "abcd", NULL, 40, 0);
    run_case("A\xE2\x80\x8B" "B\xE2\x81\xA0" "C\xEF\xBB\xBF" "D", 100, 1, "ABCD", NULL, 40, 0);
    run_case("A\xE2\x80\x8B" "B\xC2\xAD" "C", 100, 0, "ABC", NULL, 30, 0);
    run_case("Af\xC2\xAD" "fiB", 100, 1, "AffiB", NULL, 35, 1);
    run_case("Af\xE2\x81\xA0" "fiB", 100, 0, "AffiB", NULL, 35, 1);
    run_case("a\r\nb", 100, 1, "a", "b", 10, 0);
    run_case("a\n", 100, 1, "a", "", 10, 0);
    run_case("\xE4\xBD\xA0\xE5\xA5\xBD", 100, 1, "\xE4\xBD\xA0\xE5\xA5\xBD", NULL, 20, 2);
    fontless_case();
    long_wrap_case(false, "display.ttf");
    printf("TextEdit display: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
