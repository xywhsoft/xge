#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "xui_document_ui.h"
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(e) do { if (!(e)) { \
    fprintf(stderr, "DocumentEditor retained range setup line %d: %s\n", __LINE__, #e); ExitProcess(2); \
} } while (0)
#define HR(e) do { HRESULT h_ = (e); if (FAILED(h_)) { \
    fprintf(stderr, "DocumentEditor retained range line %d: %08lx (%s)\n", \
        __LINE__, (unsigned long)h_, #e); ExitProcess(2); \
} } while (0)

enum { JOIN_PARAGRAPHS = WM_APP + 1, PUBLISH, UNDO, REDO, REVISION,
    RESET_SCROLL, DOCUMENT_SCROLL, INNER_SCROLL, OUTER_SCROLL, SIBLING_FOCUSED, REBIND, DESTROY_EDITOR,
    TABLE_GEOMETRY_STEP, TABLE_GEOMETRY_WIDTH, TABLE_GEOMETRY_X, SOURCE_GEOMETRY_STEP,
    SOURCE_GEOMETRY_EDIT, LIVE_GEOMETRY_STEP, LIVE_GEOMETRY_EDIT, REVERSE_LIVE_STEP, REVERSE_LIVE_EDIT,
    REVERSE_LIVE_CLIP, REVERSE_SOURCE_MODE, RTL_RENDERED_STEP, RTL_RENDERED_CLIP, RTL_RENDERED_STRIP,
    RTL_RENDERED_EDIT };
enum { RETAINED_RANGE, NESTED_EDITOR, NESTED_VIEW, CLONE_SCALE, TABLE_GEOMETRY, SOURCE_GEOMETRY,
    LIVE_GEOMETRY, REVERSE_LIVE, RTL_RENDERED };
enum { SPARSE_CLONES = 32, DENSE_CLONES = 16384, CLONE_BATCH = 64 };
static const char original[] = "Keep these several wrapped words and then abcde\n\nfghij\n\nlater\n";
static const char joined[] = "Keep these several wrapped words and then abcZhij\n\nlater\n";
static const wchar_t needle[] = L"these several wrapped words";
static const wchar_t scroll_needle[] = L"scroll target";
static const wchar_t kept_selection[] = L"Selected phrase";
static const char table_markdown[] =
    "Above table.\n\n| First | Second |\n| --- | --- |\n| Amber | Cobalt |\n\n"
    "Below table.\n\nFirst trailing paragraph.\n\nSecond trailing paragraph.\n\n"
    "Third trailing paragraph.\n\nFourth trailing paragraph.\n\nFifth trailing paragraph.\n\n"
    "Sixth trailing paragraph.\n\nSeventh trailing paragraph.\n\nEighth trailing paragraph.\n";
static const char source_markdown[] = "ABCDEFGHIJKL\r\nabcdefghijkl\r\n0123456789\n"
    "P\xd7\x90\xd7\x91\xd6\xb7\xd7\x92Q\n";
static const char live_markdown[] = "# ABCDEFGHIJKL\r\nabcdefghijkl **&amp; &fjlig;**\n\n# Later\n";
static const char reverse_markdown[] =
    "## **ALPHA**bravo\r\n## SourceOne\r\n\r\n## **DELTA**echo&fjlig;\r\n## SourceTwo\r\n";
static const char reverse_edited[] =
    "## **ALPHA**bravo\r\n## !SourceOne\r\n\r\n## **DELTA**echo&fjlig;\r\n## SourceTwo\r\n";
#define RTL_HEADING "## **\xd7\x90\xd7\x91&#x5B7;\xd7\x92** ID42&fjlig; \xd7\x93\xd7\x94\r\n"
static const char rtl_markdown[] = RTL_HEADING "## SourceRow\r\n";
static const char rtl_edited[] = RTL_HEADING "## !SourceRow\r\n";
#undef RTL_HEADING
static xui_context context;
static xui_widget editor;
static xui_widget outer, inner, wrapper, sibling;
static xui_document document;
static unsigned checks, failures;
static int probe_mode;

static void check(int passed, const char* label)
{
    ++checks;
    if (!passed) { ++failures; fprintf(stderr, "FAIL: %s\n", label); }
}

static int source_is(const char* expected)
{
    xui_document_snapshot snapshot;
    char actual[sizeof(reverse_edited) > sizeof(original) ? sizeof(reverse_edited) : sizeof(original)];
    uint64_t bytes;
    REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotCopySource(snapshot, actual, sizeof(actual), &bytes) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    return bytes == strlen(expected) && memcmp(actual, expected, (size_t)bytes) == 0;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    switch (message) {
    case JOIN_PARAGRAPHS: {
        xui_document_snapshot snapshot;
        xui_doc_range_t a, b;
        uint64_t found;
        REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
        REQUIRE(xuiDocumentSnapshotFind(snapshot, XUI_DOC_SEMANTIC, "abcde", 5, NULL,
            &a, 1, &found) == XUI_OK && found == 1);
        REQUIRE(xuiDocumentSnapshotFind(snapshot, XUI_DOC_SEMANTIC, "fghij", 5, NULL,
            &b, 1, &found) == XUI_OK && found == 1);
        xuiDocumentSnapshotRelease(snapshot);
        a.tAnchor.iOffset += 3;
        a.tCaret = b.tAnchor;
        a.tCaret.iOffset += 2;
        REQUIRE(xuiDocumentViewSetSelection(editor, &a) == XUI_OK);
        REQUIRE(xuiDocumentEditorInsertText(editor, "Z", 1) == XUI_OK);
        return xuiDocumentHasPrepare(document) && source_is(original);
    }
    case PUBLISH: {
        ULONGLONG start = GetTickCount64();
        int result;
        do {
            result = xuiDocumentEditorFlush(editor);
            if (result != XUI_DOC_ERROR_BUSY) break;
            Sleep(1);
        } while (GetTickCount64() - start < 5000);
        REQUIRE(result == XUI_OK);
        const char* expected = probe_mode == RTL_RENDERED ? rtl_edited :
            probe_mode == REVERSE_LIVE ? reverse_edited : joined;
        return !xuiDocumentHasPrepare(document) && source_is(expected);
    }
    case UNDO:
        REQUIRE(xuiDocumentEditorExecute(editor, XUI_DOC_EDIT_UNDO) == XUI_OK);
        return source_is(original);
    case REDO:
        REQUIRE(xuiDocumentEditorExecute(editor, XUI_DOC_EDIT_REDO) == XUI_OK);
        return source_is(joined);
    case REVISION:
        return (LRESULT)xuiDocumentGetRevision(document);
    case REBIND: {
        xui_doc_desc_t desc = {.iSize = sizeof(desc), .iProfile = XUI_DOCUMENT_MARKDOWN};
        xui_document replacement;
        REQUIRE(xuiDocumentCreate(&desc, &replacement) == XUI_OK);
        const char* markdown = probe_mode == REVERSE_LIVE ? reverse_markdown : original;
        REQUIRE(xuiDocumentLoadMarkdown(replacement, markdown, strlen(markdown)) == XUI_OK);
        REQUIRE(xuiDocumentViewSetDocument(editor, replacement) == XUI_OK);
        xuiDocumentRelease(document);
        document = replacement;
        return 1;
    }
    case DESTROY_EDITOR:
        xuiWidgetDestroy(editor);
        editor = NULL;
        return 1;
    case TABLE_GEOMETRY_STEP:
        REQUIRE(xuiScrollViewSetOffset(outer, 0, (float)wp) == XUI_OK);
        REQUIRE(xuiDocumentViewSetScroll(editor, 0, (double)lp) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    case TABLE_GEOMETRY_WIDTH:
        REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){0, 150, (float)wp, 175}) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    case TABLE_GEOMETRY_X:
        REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){(float)lp, 150, 295, 175}) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    case SOURCE_GEOMETRY_STEP: {
        static const struct { xui_rect_t rect; float clip_width; double scroll_y; } steps[] = {
            {{-17, -5, 230, 100}, 44, 0}, {{0, -5, 230, 100}, 130, 0},
            {{-180, -5, 230, 100}, 44, 0}, {{0, 29, 230, 100}, 44, 0}, {{0, 0, 64, 16}, 19, 48}
        };
        REQUIRE(wp < COUNT(steps));
        REQUIRE(xuiWidgetSetRect(wrapper, (xui_rect_t){20, 15, steps[wp].clip_width, 25}) == XUI_OK);
        REQUIRE(xuiWidgetSetRect(editor, steps[wp].rect) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK);
        REQUIRE(xuiDocumentViewSetScroll(editor, 0, steps[wp].scroll_y) == XUI_OK);
        REQUIRE(xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    }
    case SOURCE_GEOMETRY_EDIT:
        REQUIRE(xuiEditSetSelection(editor, 0, 0) == XUI_OK);
        REQUIRE(xuiDocumentEditorInsertText(editor, "!", 1) == XUI_OK);
        return xuiDocumentHasPrepare(document);
    case LIVE_GEOMETRY_STEP: {
        static const struct { xui_rect_t rect; float width; } steps[] = {
            {{-33, -5, 230, 100}, 44}, {{0, -5, 230, 100}, 160},
            {{-180, -5, 230, 100}, 44}, {{0, 60, 230, 100}, 160}
        };
        REQUIRE(wp < COUNT(steps));
        REQUIRE(xuiWidgetSetRect(wrapper, (xui_rect_t){20, 15, steps[wp].width, 32}) == XUI_OK);
        REQUIRE(xuiWidgetSetRect(editor, steps[wp].rect) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    }
    case LIVE_GEOMETRY_EDIT:
        REQUIRE(xuiEditSetSelection(editor, 2, 2) == XUI_OK);
        REQUIRE(xuiDocumentEditorInsertText(editor, "!", 1) == XUI_OK);
        return xuiDocumentHasPrepare(document);
    case REVERSE_LIVE_STEP: {
        const char* markdown = wp ? reverse_edited : reverse_markdown;
        const char* active = strstr(markdown, wp ? "SourceTwo" : "SourceOne");
        REQUIRE(active);
        uint64_t offset = (uint64_t)(active - markdown);
        REQUIRE(xuiDocumentViewSetMode(editor, XUI_DOC_LIVE_MARKDOWN) == XUI_OK);
        REQUIRE(xuiEditSetSelection(editor, offset, offset) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    }
    case REVERSE_LIVE_EDIT:
        REQUIRE(xuiDocumentEditorInsertText(editor, "!", 1) == XUI_OK);
        return xuiDocumentHasPrepare(document);
    case REVERSE_LIVE_CLIP:
        REQUIRE(xuiWidgetSetRect(wrapper, (xui_rect_t){20, 15, (float)wp, (float)lp}) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    case REVERSE_SOURCE_MODE:
        REQUIRE(xuiDocumentViewSetMode(editor, XUI_DOC_SOURCE_TEXT) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    case RTL_RENDERED_STEP: {
        const char* row = strstr(rtl_markdown, wp == 1 ? "SourceRow" : "ID42");
        REQUIRE(xuiDocumentViewSetMode(editor, wp ? XUI_DOC_LIVE_MARKDOWN : XUI_DOC_VISUAL) == XUI_OK);
        if (wp) {
            REQUIRE(row);
            REQUIRE(xuiEditSetSelection(editor, row - rtl_markdown, row - rtl_markdown) == XUI_OK);
        }
        REQUIRE(xuiLayout(context) == XUI_OK);
        REQUIRE(xuiDocumentViewSetScroll(editor, 0, 0) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    }
    case RTL_RENDERED_CLIP:
        REQUIRE(xuiWidgetSetRect(wrapper, (xui_rect_t){20, 15, (float)wp, (float)lp}) == XUI_OK);
        /* An update can publish the worker result during the preview check. */
        REQUIRE(xuiLayout(context) == XUI_OK);
        return 1;
    case RTL_RENDERED_STRIP:
        REQUIRE(xuiWidgetSetRect(wrapper, (xui_rect_t){20 + (float)wp, 15, (float)lp, 24}) == XUI_OK);
        REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){-(float)wp, 0, 260, 180}) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK);
        return 1;
    case RTL_RENDERED_EDIT:
        REQUIRE(xuiDocumentEditorInsertText(editor, "!", 1) == XUI_OK);
        return xuiDocumentHasPrepare(document) && source_is(rtl_markdown);
    case RESET_SCROLL:
        REQUIRE(xuiWidgetSetOverflow(wrapper, lp ? XUI_OVERFLOW_CLIP : XUI_OVERFLOW_VISIBLE) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK);
        REQUIRE(xuiDocumentViewSetScroll(editor, 0, 0) == XUI_OK);
        REQUIRE(xuiScrollViewSetOffset(inner, 0, wp ? 70 : 0) == XUI_OK);
        REQUIRE(xuiScrollViewSetOffset(outer, 0, wp ? 180 : 150) == XUI_OK);
        REQUIRE(xuiSetFocusWidget(context, sibling) == XUI_OK);
        return 1;
    case DOCUMENT_SCROLL: {
        double x, y;
        REQUIRE(xuiDocumentViewGetScroll(editor, &x, &y) == XUI_OK);
        return (LRESULT)y;
    }
    case INNER_SCROLL: case OUTER_SCROLL: {
        float x, y;
        REQUIRE(xuiScrollViewGetOffset(message == INNER_SCROLL ? inner : outer, &x, &y) == XUI_OK);
        return (LRESULT)y;
    }
    case SIBLING_FOCUSED:
        return xuiGetFocusWidget(context) == sibling;
    default:
        return DefWindowProcW(window, message, wp, lp);
    }
}

static int text_is(IUIAutomationTextRange* range, const wchar_t* expected)
{
    BSTR actual = NULL;
    HR(IUIAutomationTextRange_GetText(range, -1, &actual));
    int same = actual && wcscmp(actual, expected) == 0;
    if (!same) fprintf(stderr, "UIA range text: got %lu UTF-16 units, expected %zu\n",
        (unsigned long)SysStringLen(actual), wcslen(expected));
    SysFreeString(actual);
    return same;
}

static int selection_matches(IUIAutomationTextPattern* text, const wchar_t* expected)
{
    IUIAutomationTextRangeArray* selections = NULL;
    int count;
    HR(IUIAutomationTextPattern_GetSelection(text, &selections));
    REQUIRE(selections);
    HR(IUIAutomationTextRangeArray_get_Length(selections, &count));
    int same = 0;
    if (count == 1) {
        IUIAutomationTextRange* selected = NULL;
        HR(IUIAutomationTextRangeArray_GetElement(selections, 0, &selected));
        REQUIRE(selected);
        same = text_is(selected, expected);
        IUIAutomationTextRange_Release(selected);
    }
    IUIAutomationTextRangeArray_Release(selections);
    return same;
}

static int spans_wrapped_rows(IUIAutomationTextRange* range)
{
    SAFEARRAY* rects = NULL;
    LONG low, high;
    double* coordinates;
    int wrapped = 0;
    HR(IUIAutomationTextRange_GetBoundingRectangles(range, &rects));
    REQUIRE(rects);
    HR(SafeArrayGetLBound(rects, 1, &low));
    HR(SafeArrayGetUBound(rects, 1, &high));
    HR(SafeArrayAccessData(rects, (void**)&coordinates));
    for (LONG i = 4; i + 3 <= high - low; i += 4)
        if (coordinates[i + 1] != coordinates[1]) wrapped = 1;
    HR(SafeArrayUnaccessData(rects));
    HR(SafeArrayDestroy(rects));
    return wrapped;
}

static LONG read_range_rects(IUIAutomationTextRange* range, double first[4])
{
    SAFEARRAY* rects = NULL;
    LONG low, high;
    HR(IUIAutomationTextRange_GetBoundingRectangles(range, &rects));
    REQUIRE(rects);
    HR(SafeArrayGetLBound(rects, 1, &low));
    HR(SafeArrayGetUBound(rects, 1, &high));
    const LONG size = high - low + 1;
    REQUIRE(size >= 0 && size % 4 == 0);
    if (first && size) {
        double* coordinates;
        HR(SafeArrayAccessData(rects, (void**)&coordinates));
        memcpy(first, coordinates, 4 * sizeof(*first));
        HR(SafeArrayUnaccessData(rects));
    }
    HR(SafeArrayDestroy(rects));
    return size / 4;
}

static int range_visible(IUIAutomationTextRange* range)
{
    return read_range_rects(range, NULL) > 0;
}

static IUIAutomationElement* range_table(IUIAutomationTextRange* range)
{
    IUIAutomationElementArray* children = NULL;
    IUIAutomationElement* table = NULL;
    int count;
    HR(IUIAutomationTextRange_GetChildren(range, &children));
    REQUIRE(children);
    HR(IUIAutomationElementArray_get_Length(children, &count));
    for (int i = 0; i < count; ++i) {
        IUIAutomationElement* child = NULL;
        CONTROLTYPEID type;
        HR(IUIAutomationElementArray_GetElement(children, i, &child));
        REQUIRE(child);
        HR(IUIAutomationElement_get_CurrentControlType(child, &type));
        if (type == UIA_TableControlTypeId) { REQUIRE(!table); table = child; }
        else IUIAutomationElement_Release(child);
    }
    return table;
}

static UINT visible_text_units(IUIAutomationTextPattern* text, int* count)
{
    IUIAutomationTextRangeArray* ranges = NULL;
    unsigned units = 0;
    HR(IUIAutomationTextPattern_GetVisibleRanges(text, &ranges));
    REQUIRE(ranges);
    HR(IUIAutomationTextRangeArray_get_Length(ranges, count));
    for (int i = 0; i < *count; ++i) {
        IUIAutomationTextRange* range = NULL;
        BSTR value = NULL;
        HR(IUIAutomationTextRangeArray_GetElement(ranges, i, &range));
        REQUIRE(range);
        HR(IUIAutomationTextRange_GetText(range, -1, &value));
        units += SysStringLen(value);
        SysFreeString(value);
        IUIAutomationTextRange_Release(range);
    }
    IUIAutomationTextRangeArray_Release(ranges);
    return units;
}

static void check_visible_text(IUIAutomationTextPattern* text, const char* name,
    const wchar_t* const* expected, size_t expected_count)
{
    IUIAutomationTextRangeArray* ranges = NULL;
    int count, match;
    HR(IUIAutomationTextPattern_GetVisibleRanges(text, &ranges));
    REQUIRE(ranges);
    HR(IUIAutomationTextRangeArray_get_Length(ranges, &count));
    match = count >= 0 && (size_t)count == expected_count;
    printf("%s: %d visible ranges\n", name, count);
    for (int i = 0; i < count; ++i) {
        IUIAutomationTextRange* range = NULL;
        BSTR value = NULL;
        HR(IUIAutomationTextRangeArray_GetElement(ranges, i, &range));
        REQUIRE(range);
        HR(IUIAutomationTextRange_GetText(range, -1, &value));
        REQUIRE(value);
        printf("  [");
        for (UINT j = 0, units = SysStringLen(value); j < units; ++j) {
            unsigned c = value[j];
            if (c == '\r') printf("\\r");
            else if (c == '\n') printf("\\n");
            else if (c == '\t') printf("\\t");
            else if (c == '\\') printf("\\\\");
            else if (c < 32 || c > 126) printf("\\u%04X", c);
            else putchar((int)c);
        }
        puts("]");
        if ((size_t)i >= expected_count || wcscmp(value, expected[i])) match = 0;
        SysFreeString(value);
        IUIAutomationTextRange_Release(range);
    }
    check(match, name);
    IUIAutomationTextRangeArray_Release(ranges);
}

static void source_geometry(HWND window, IUIAutomationTextPattern* text, IUIAutomationTextRange* whole)
{
    IUIAutomationTextRange *first = NULL, *inside = NULL, *below = NULL, *hebrew = NULL, *hidden = NULL;
    BSTR a = SysAllocString(L"A"), c = SysAllocString(L"C"), zero = SysAllocString(L"0");
    BSTR cluster = SysAllocString(L"\x05d1\x05b7"), alef = SysAllocString(L"\x05d0");
    LRESULT revision = SendMessageW(window, REVISION, 0, 0);
    REQUIRE(a && c && zero && cluster && alef);
    HR(IUIAutomationTextRange_FindText(whole, a, FALSE, FALSE, &first));
    HR(IUIAutomationTextRange_FindText(whole, c, FALSE, FALSE, &inside));
    HR(IUIAutomationTextRange_FindText(whole, zero, FALSE, FALSE, &below));
    HR(IUIAutomationTextRange_FindText(whole, cluster, FALSE, FALSE, &hebrew));
    HR(IUIAutomationTextRange_FindText(whole, alef, FALSE, FALSE, &hidden));
    REQUIRE(first && inside && below && hebrew && hidden);
    SysFreeString(a); SysFreeString(c); SysFreeString(zero); SysFreeString(cluster); SysFreeString(alef);

    const wchar_t* const split[] = {L"CDEFGH", L"cdefgh"};
    const wchar_t* const joined_rows[] = {L"ABCDEFGHIJKL\r\nabcdefghijkl"};
    const wchar_t* const empty[] = {L""};
    double partial[4] = {0}, restored[4] = {0};
    check(read_range_rects(inside, partial) == 1 && partial[2] > 0 && partial[2] < 8 &&
        partial[3] > 0 && partial[3] < 16, "SOURCE first grapheme is partially visible on both axes");
    check(!range_visible(first) && !range_visible(below), "SOURCE left and bottom text are offscreen");
    check_visible_text(text, "SOURCE includes only the two clipped row segments", split, COUNT(split));

    REQUIRE(SendMessageW(window, SOURCE_GEOMETRY_STEP, 1, 0) == 1);
    check(read_range_rects(inside, restored) == 1 && restored[2] == 8 && restored[3] == partial[3] &&
        range_visible(first) && !range_visible(below), "SOURCE horizontal restore preserves vertical clipping");
    check_visible_text(text, "SOURCE joins visible row ends across CRLF only", joined_rows, COUNT(joined_rows));

    REQUIRE(SendMessageW(window, SOURCE_GEOMETRY_STEP, 2, 0) == 1);
    check(!range_visible(inside), "SOURCE blank visible strip has no text geometry");
    check_visible_text(text, "SOURCE blank visible strip returns a degenerate range", empty, COUNT(empty));
    REQUIRE(SendMessageW(window, SOURCE_GEOMETRY_STEP, 3, 0) == 1);
    check_visible_text(text, "SOURCE fully clipped editor returns a degenerate range", empty, COUNT(empty));

    REQUIRE(SendMessageW(window, SOURCE_GEOMETRY_STEP, 4, 0) == 1);
    check(SendMessageW(window, DOCUMENT_SCROLL, 0, 0) == 48, "SOURCE editor scrolled to the mixed-direction row");
    check(read_range_rects(hebrew, partial) == 1 && partial[2] > 0 && partial[2] < 8 &&
        !range_visible(hidden), "SOURCE clips the RTL grapheme next to a hidden logical neighbour");
    const wchar_t* const bidi[] = {L"P", L"\x05d1\x05b7\x05d2"};
    check_visible_text(text, "SOURCE bidi spans stay in logical order and retain the combining mark",
        bidi, COUNT(bidi));

    REQUIRE(SendMessageW(window, SOURCE_GEOMETRY_STEP, 0, 0) == 1);
    check_visible_text(text, "SOURCE restores the two clipped segments", split, COUNT(split));
    check(text_is(inside, L"C") && revision == SendMessageW(window, REVISION, 0, 0),
        "SOURCE geometry changes preserve retained text and revision");
    REQUIRE(SendMessageW(window, SOURCE_GEOMETRY_EDIT, 0, 0) == 1);
    const wchar_t* const pending[] = {L"BCDEFG", L"cdefgh"};
    check_visible_text(text, "SOURCE uses pending text offsets before publication", pending, COUNT(pending));
    check(text_is(inside, L"C") && revision == SendMessageW(window, REVISION, 0, 0),
        "SOURCE visible query neither publishes the pending edit nor breaks the retained range");
    IUIAutomationTextRange_Release(first);
    IUIAutomationTextRange_Release(inside);
    IUIAutomationTextRange_Release(below);
    IUIAutomationTextRange_Release(hebrew);
    IUIAutomationTextRange_Release(hidden);
}

static IUIAutomationTextRange* find_range(IUIAutomationTextRange* whole, const wchar_t* needle)
{
    IUIAutomationTextRange* range = NULL;
    BSTR query = SysAllocString(needle);
    REQUIRE(query);
    HR(IUIAutomationTextRange_FindText(whole, query, FALSE, FALSE, &range));
    SysFreeString(query);
    REQUIRE(range);
    return range;
}

static void live_geometry(HWND window, IUIAutomationTextPattern* text, IUIAutomationTextRange* whole)
{
    IUIAutomationTextRange* source = find_range(whole, L"C");
    IUIAutomationTextRange* visual = find_range(whole, L"e");
    IUIAutomationTextRange* marker = find_range(whole, L"#");
    IUIAutomationTextRange* later = find_range(whole, L"Later");
    LRESULT revision = SendMessageW(window, REVISION, 0, 0);
    const wchar_t* const split[] = {L"CDEFGH", L"efghij"};
    const wchar_t* const joined_rows[] = {L"# ABCDEFGHIJKL\r\nabcdefghijkl ", L"&amp; &fjlig;"};
    const wchar_t* const pending_split[] = {L"BCDEFG", L"efghij"};
    const wchar_t* const pending_join[] = {L"# !ABCDEFGHIJKL\r\nabcdefghijkl ", L"&amp; &fjlig;"};
    const wchar_t* const empty[] = {L""};
    double partial[4] = {0}, restored[4] = {0};
    check(read_range_rects(source, partial) == 1 && partial[2] > 0 && partial[2] < 8 &&
        partial[3] > 0 && partial[3] < 16, "LIVE source grapheme is clipped on both axes");
    check(range_visible(visual) && !range_visible(marker) && !range_visible(later),
        "LIVE neighbouring visual text intersects the clip but source marker and later heading do not");
    check_visible_text(text, "LIVE splits clipped source and visual text at the hidden transition",
        split, COUNT(split));

    REQUIRE(SendMessageW(window, LIVE_GEOMETRY_STEP, 1, 0) == 1);
    check(read_range_rects(source, restored) == 1 && restored[2] == 8 && restored[3] == partial[3] &&
        range_visible(marker) && !range_visible(later), "LIVE horizontal restore leaves vertical clipping intact");
    check_visible_text(text, "LIVE joins across CRLF but excludes the visual emphasis markers",
        joined_rows, COUNT(joined_rows));

    REQUIRE(SendMessageW(window, LIVE_GEOMETRY_STEP, 2, 0) == 1);
    check_visible_text(text, "LIVE blank visible strip returns a degenerate range", empty, COUNT(empty));
    REQUIRE(SendMessageW(window, LIVE_GEOMETRY_STEP, 3, 0) == 1);
    check_visible_text(text, "LIVE fully clipped editor returns a degenerate range", empty, COUNT(empty));

    REQUIRE(SendMessageW(window, LIVE_GEOMETRY_STEP, 0, 0) == 1);
    REQUIRE(SendMessageW(window, LIVE_GEOMETRY_EDIT, 0, 0) == 1);
    check_visible_text(text, "LIVE pending edit shifts source and visual offsets without joining clipped text",
        pending_split, COUNT(pending_split));
    REQUIRE(SendMessageW(window, LIVE_GEOMETRY_STEP, 1, 0) == 1);
    check_visible_text(text, "LIVE fully visible neighbours still join with pending source offsets",
        pending_join, COUNT(pending_join));
    check(text_is(source, L"C") && text_is(visual, L"e") &&
        revision == SendMessageW(window, REVISION, 0, 0),
        "LIVE visible queries preserve the pending revision and retained ranges on both sides");
    IUIAutomationTextRange_Release(source);
    IUIAutomationTextRange_Release(visual);
    IUIAutomationTextRange_Release(marker);
    IUIAutomationTextRange_Release(later);
}

static void table_geometry(HWND window, IUIAutomation* automation,
    IUIAutomationTextPattern* text, IUIAutomationTextRange* whole)
{
    IUIAutomationElement* table = range_table(whole);
    IUIAutomationGridPattern* grid = NULL;
    IUIAutomationElement* cell = NULL;
    IUIAutomationTextRange *table_range = NULL, *amber = NULL;
    BSTR query = SysAllocString(L"Amber");
    LRESULT revision = SendMessageW(window, REVISION, 0, 0);
    REQUIRE(table && query);
    HR(IUIAutomationTextPattern_RangeFromChild(text, table, &table_range));
    REQUIRE(table_range);
    HR(IUIAutomationTextRange_FindText(table_range, query, FALSE, FALSE, &amber));
    REQUIRE(amber);
    HR(IUIAutomationElement_GetCurrentPattern(table, UIA_GridPatternId, (IUnknown**)&grid));
    REQUIRE(grid);
    HR(IUIAutomationGridPattern_GetItem(grid, 1, 0, &cell));
    REQUIRE(cell);
    const struct { const char* name; int ancestor, scroll, width, visible, partial; } steps[] = {
        {"warm", 150, 0, 0, 1, 0}, {"cached editor scroll", 150, 10, 0, 1, 0},
        {"ancestor clips text row", 107, 0, 0, 1, 1},
        {"ancestor clips editor", 0, 10, 0, 0, 0}, {"restore", 150, 0, 0, 1, 0},
        {"narrow layout", 150, 0, 235, 1, 0}, {"restore layout", 150, 0, 295, 1, 0}
    };
    RECT initial = {0};
    double original_rect[4] = {0};
    for (size_t i = 0; i < COUNT(steps); ++i) {
        RECT bounds;
        double rect[4] = {0};
        BOOL offscreen, same = FALSE;
        int ranges;
        if (steps[i].width)
            REQUIRE(SendMessageW(window, TABLE_GEOMETRY_WIDTH, steps[i].width, 0) == 1);
        REQUIRE(SendMessageW(window, TABLE_GEOMETRY_STEP, steps[i].ancestor, steps[i].scroll) == 1);
        const LONG rect_count = read_range_rects(amber, rect);
        const unsigned units = visible_text_units(text, &ranges);
        if (steps[i].partial) {
            const wchar_t* const expected[] = {L"Above table.\nFirst\tSecond\nAmber\tCobalt"};
            check_visible_text(text, "bottom clip keeps the partial row and excludes the hidden rows",
                expected, COUNT(expected));
        }
        HR(IUIAutomationElement_get_CurrentBoundingRectangle(cell, &bounds));
        HR(IUIAutomationElement_get_CurrentIsOffscreen(cell, &offscreen));
        printf("%s: range rects=%ld (%.1f,%.1f %.1fx%.1f), visible ranges=%d UTF-16=%u, "
            "cell=(%ld,%ld)-(%ld,%ld), offscreen=%d\n", steps[i].name, rect_count,
            rect[0], rect[1], rect[2], rect[3], ranges, units, bounds.left, bounds.top, bounds.right, bounds.bottom, offscreen);
        check(rect_count == steps[i].visible, "retained text range follows the effective clip");
        check(steps[i].visible ? units > 0 : ranges == 1 && units == 0,
            "GetVisibleRanges returns one degenerate span when fully clipped");
        check((!offscreen) == steps[i].visible, "retained grid cell follows the effective clip");
        if (!i) { initial = bounds; memcpy(original_rect, rect, sizeof(rect)); }
        if (steps[i].visible) {
            const int dy = steps[0].ancestor - steps[i].ancestor - steps[i].scroll;
            check(bounds.right > bounds.left && bounds.bottom > bounds.top, "visible cell has bounds");
            check(bounds.top == initial.top + dy, "cached cell Y tracks both scroll offsets");
            check(rect[0] >= bounds.left && rect[1] >= bounds.top && rect[2] > 0 && rect[3] > 0 &&
                rect[0] + rect[2] <= bounds.right && rect[1] + rect[3] <= bounds.bottom,
                "visible text rectangle stays in its cell");
            check(rect[1] == original_rect[1] + dy, "cached range Y tracks both scroll offsets");
            check(steps[i].partial ? rect[3] < original_rect[3] : rect[3] == original_rect[3],
                "partly visible text row is clipped to the scroll viewport");
            int width_delta = (bounds.right - bounds.left) - (initial.right - initial.left);
            check(steps[i].width == 235 ? width_delta < -20 : width_delta == 0,
                "retained cell width changes and restores with layout");
        } else {
            check(IsRectEmpty(&bounds), "fully clipped cell has no native bounds");
        }
        IUIAutomationElement* from_children = range_table(whole);
        if (from_children) HR(IUIAutomation_CompareElements(automation, table, from_children, &same));
        check(same, "GetChildren retains the table even when it is offscreen");
        if (from_children) IUIAutomationElement_Release(from_children);
        from_children = range_table(amber);
        check(!from_children, "a text range within one cell does not contain the table");
        if (from_children) IUIAutomationElement_Release(from_children);
        IUIAutomationElement* from_grid = NULL;
        HR(IUIAutomationGridPattern_GetItem(grid, 1, 0, &from_grid));
        same = FALSE;
        if (from_grid) HR(IUIAutomation_CompareElements(automation, cell, from_grid, &same));
        check(same, "Grid GetItem retains cell identity");
        if (from_grid) IUIAutomationElement_Release(from_grid);
        check(text_is(amber, L"Amber"), "layout and scrolling preserve retained child text");
    }
    check(revision == SendMessageW(window, REVISION, 0, 0), "geometry queries and scrolling do not edit");
    IUIAutomationTextRange_Release(amber);
    IUIAutomationTextRange_Release(table_range);
    REQUIRE(SendMessageW(window, TABLE_GEOMETRY_STEP, 107, 0) == 1);
    REQUIRE(SendMessageW(window, TABLE_GEOMETRY_X, 0, -50) == 1);
    const wchar_t* const left_clipped[] = {L"table.", L"Second", L"Cobalt"};
    check_visible_text(text, "left and bottom clipping leaves three disjoint spans",
        left_clipped, COUNT(left_clipped));
    REQUIRE(SendMessageW(window, TABLE_GEOMETRY_X, 0, 300) == 1);
    const wchar_t* const right_clipped[] = {L"Abo", L"Fi", L"Am"};
    check_visible_text(text, "right and bottom clipping leaves only the intersecting prefixes",
        right_clipped, COUNT(right_clipped));
    REQUIRE(SendMessageW(window, TABLE_GEOMETRY_X, 0, -285) == 1);
    const wchar_t* const no_text[] = {L""};
    check_visible_text(text, "a visible strip with no text returns one degenerate span",
        no_text, COUNT(no_text));
    REQUIRE(SendMessageW(window, TABLE_GEOMETRY_X, 0, 0) == 1);
    const wchar_t* const restored[] = {L"Above table.\nFirst\tSecond\nAmber\tCobalt"};
    check_visible_text(text, "restoring X coalesces the visible spans again", restored, COUNT(restored));
    IUIAutomationElement_Release(cell);
    IUIAutomationGridPattern_Release(grid);
    IUIAutomationElement_Release(table);
    SysFreeString(query);
}

static void nested_scroll(HWND window, IUIAutomationTextPattern* text, IUIAutomationTextRange* whole)
{
    IUIAutomationTextRange *target = NULL, *selection = NULL;
    BSTR query = SysAllocString(scroll_needle), keep = SysAllocString(kept_selection);
    LRESULT revision = SendMessageW(window, REVISION, 0, 0);
    REQUIRE(query && keep);
    HR(IUIAutomationTextRange_FindText(whole, query, FALSE, FALSE, &target));
    HR(IUIAutomationTextRange_FindText(whole, keep, FALSE, FALSE, &selection));
    REQUIRE(target && selection);
    HR(IUIAutomationTextRange_Select(selection));
    for (int top = 0; top <= 1; ++top) {
        const int seed_high = top && probe_mode == NESTED_EDITOR;
        REQUIRE(SendMessageW(window, RESET_SCROLL, seed_high, 0) == 1);
        LRESULT inner_before = SendMessageW(window, INNER_SCROLL, 0, 0);
        LRESULT outer_before = SendMessageW(window, OUTER_SCROLL, 0, 0);
        check(!range_visible(target), "target starts outside the effective viewport");
        HR(IUIAutomationTextRange_ScrollIntoView(target, top ? TRUE : FALSE));
        const int visible = range_visible(target);
        LRESULT document_y = SendMessageW(window, DOCUMENT_SCROLL, 0, 0);
        LRESULT inner_y = SendMessageW(window, INNER_SCROLL, 0, 0);
        LRESULT outer_y = SendMessageW(window, OUTER_SCROLL, 0, 0);
        printf("ScrollIntoView(%s): document Y %ld, inner Y %ld -> %ld, outer Y %ld -> %ld, visible %d\n",
            top ? "top" : "bottom", (long)document_y, (long)inner_before, (long)inner_y,
            (long)outer_before, (long)outer_y, visible);
        check(visible, "text is visible after native scroll");
        check(probe_mode == NESTED_EDITOR ? document_y > 200 : document_y == 0,
            "fixed editor scrolls internally; auto-height document stays at zero");
        check(seed_high ? inner_y < inner_before : inner_y > inner_before,
            "inner ancestor settled toward target");
        check(seed_high ? outer_y < outer_before : !top ? outer_y > outer_before : outer_y >= outer_before,
            "outer ancestor settled toward target");
        check(text_is(target, scroll_needle) && selection_matches(text, kept_selection),
            "native range and current selection remain unchanged");
        check(SendMessageW(window, SIBLING_FOCUSED, 0, 0) == 1 &&
            SendMessageW(window, REVISION, 0, 0) == revision,
            "scroll neither focuses nor edits the document");
        HR(IUIAutomationTextRange_ScrollIntoView(target, top ? TRUE : FALSE));
        const int repeated_visible = range_visible(target);
        LRESULT document_again = SendMessageW(window, DOCUMENT_SCROLL, 0, 0);
        LRESULT inner_again = SendMessageW(window, INNER_SCROLL, 0, 0);
        LRESULT outer_again = SendMessageW(window, OUTER_SCROLL, 0, 0);
        printf("Repeated %s: document Y %ld, inner Y %ld, outer Y %ld, visible %d\n",
            top ? "top" : "bottom", (long)document_again, (long)inner_again, (long)outer_again, repeated_visible);
        check(repeated_visible && document_again == document_y && inner_again == inner_y &&
            outer_again == outer_y, "repeating the same scroll keeps all three offsets");
    }
    if (probe_mode == NESTED_EDITOR) {
        REQUIRE(SendMessageW(window, RESET_SCROLL, 0, 1) == 1);
        LRESULT inner_before = SendMessageW(window, INNER_SCROLL, 0, 0);
        LRESULT outer_before = SendMessageW(window, OUTER_SCROLL, 0, 0);
        HR(IUIAutomationTextRange_ScrollIntoView(target, FALSE));
        check(!range_visible(target) && SendMessageW(window, DOCUMENT_SCROLL, 0, 0) > 200,
            "an intervening fixed clip is respected");
        check(SendMessageW(window, INNER_SCROLL, 0, 0) == inner_before &&
            SendMessageW(window, OUTER_SCROLL, 0, 0) == outer_before,
            "ancestors do not move for a range entirely inside a fixed clip");
    }
    IUIAutomationTextRange_Release(selection);
    IUIAutomationTextRange_Release(target);
    SysFreeString(keep);
    SysFreeString(query);
}

static int compare_cycles(const void* a, const void* b)
{
    ULONG64 left = *(const ULONG64*)a, right = *(const ULONG64*)b;
    return left < right ? -1 : left > right;
}

static ULONG64 clone_cycles(HANDLE thread, IUIAutomationTextRange* range)
{
    ULONG64 samples[5];
    for (size_t i = 0; i < COUNT(samples); ++i) {
        IUIAutomationTextRange* batch[CLONE_BATCH] = {0};
        ULONG64 start, end;
        REQUIRE(QueryThreadCycleTime(thread, &start));
        for (size_t j = 0; j < COUNT(batch); ++j) {
            HR(IUIAutomationTextRange_Clone(range, &batch[j]));
            REQUIRE(batch[j]);
        }
        REQUIRE(QueryThreadCycleTime(thread, &end));
        samples[i] = end - start;
        for (size_t j = 0; j < COUNT(batch); ++j) IUIAutomationTextRange_Release(batch[j]);
    }
    qsort(samples, COUNT(samples), sizeof(samples[0]), compare_cycles);
    return samples[COUNT(samples) / 2];
}

static IUIAutomationTextPattern* editor_text_pattern(IUIAutomationElement* host, IUIAutomationCondition* named)
{
    IUIAutomationElement* element = NULL;
    IUIAutomationTextPattern* text = NULL;
    HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, named, &element));
    REQUIRE(element);
    HR(IUIAutomationElement_GetCurrentPattern(element, UIA_TextPatternId, (IUnknown**)&text));
    IUIAutomationElement_Release(element);
    REQUIRE(text);
    return text;
}

static int range_is_retired(IUIAutomationTextRange* range)
{
    BSTR actual = NULL;
    HRESULT hr = IUIAutomationTextRange_GetText(range, -1, &actual);
    int retired = hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && !actual;
    SysFreeString(actual);
    return retired;
}

static int point_matches_edge(IUIAutomationTextPattern* text, const double rect[4], int right,
    IUIAutomationTextRange* reference, enum TextPatternRangeEndpoint edge)
{
    POINT at = {(LONG)(rect[0] + rect[2] * (right ? .75 : .25)), (LONG)(rect[1] + rect[3] * .5)};
    IUIAutomationTextRange* hit = NULL;
    int order = 1;
    HR(IUIAutomationTextPattern_RangeFromPoint(text, at, &hit));
    REQUIRE(hit);
    HR(IUIAutomationTextRange_CompareEndpoints(hit, TextPatternRangeEndpoint_Start, reference, edge, &order));
    int same = !order && text_is(hit, L"");
    if (!same) fprintf(stderr, "Point (%ld,%ld), right %d: endpoint comparison %d\n", at.x, at.y, right, order);
    IUIAutomationTextRange_Release(hit);
    return same;
}

static void rtl_second_glyph_strip(HWND window, IUIAutomationTextPattern* text,
    IUIAutomationTextRange* range, const double j[4], const wchar_t* expected, const char* phase)
{
    POINT origin = {20, 15};
    REQUIRE(ClientToScreen(window, &origin));
    const LONG strip_x = (LONG)(j[0] + j[2] / 4), strip_width = (LONG)(j[2] / 2);
    REQUIRE(SendMessageW(window, RTL_RENDERED_STRIP, strip_x - origin.x, strip_width) == 1);
    const wchar_t* const entity_strip[] = {expected};
    check_visible_text(text, "Only the second rendered glyph intersects the clip strip",
        entity_strip, COUNT(entity_strip));
    double rect[4] = {0};
    LONG rect_count = read_range_rects(range, rect);
    printf("%s second-glyph strip: rects=%ld, expected x/width %ld/%ld, got %.1f/%.1f\n",
        phase, rect_count, strip_x, strip_width, rect[0], rect[2]);
    check(rect_count == 1 && rect[0] == strip_x && rect[2] == strip_width,
        "The visible range has geometry even when only the token's second glyph is visible");
    REQUIRE(SendMessageW(window, RTL_RENDERED_STRIP, 0, 260) == 1);
    REQUIRE(SendMessageW(window, RTL_RENDERED_CLIP, 260, 160) == 1);
}

static void rtl_rendered(HWND window, IUIAutomationTextPattern* text, IUIAutomationTextRange* whole)
{
    const wchar_t* visual_cluster = L"\x05d1\x05b7";
    const wchar_t* live_cluster = L"\x05d1&#x5B7;";
    const wchar_t* const visual[] = {L"\x05d0\x05d1\x05b7\x05d2 ID42fj \x05d3\x05d4\nSourceRow"};
    const wchar_t* const live_rows[] = {L"\x05d0\x05d1&#x5B7;\x05d2", L" ID42&fjlig; \x05d3\x05d4\r\n## SourceRow"};
    const wchar_t* const active_rows[] = {L"## **\x05d0\x05d1&#x5B7;\x05d2** ID42&fjlig; \x05d3\x05d4",
        L"SourceRow"};
    IUIAutomationTextRange* retained = find_range(whole, visual_cluster);
    IUIAutomationTextRange *clone = NULL, *live = NULL;
    HR(IUIAutomationTextRange_Clone(retained, &clone));
    REQUIRE(clone);
    LRESULT revision = SendMessageW(window, REVISION, 0, 0);
    double j[4] = {0};
    IUIAutomationTextRange* visual_j = find_range(whole, L"j");
    REQUIRE(read_range_rects(visual_j, j) == 1 && j[2] >= 4);
    IUIAutomationTextRange_Release(visual_j);

    for (int mode = 0; mode < 2; ++mode) {
        if (mode) {
            REQUIRE(SendMessageW(window, RTL_RENDERED_STEP, 1, 0) == 1);
            HR(IUIAutomationTextPattern_get_DocumentRange(text, &live));
            REQUIRE(live);
        }
        check_visible_text(text, mode ? "LIVE omits markup from the rendered RTL heading" :
            "VISUAL exposes the heading in logical order", mode ? live_rows : visual,
            mode ? COUNT(live_rows) : COUNT(visual));
        IUIAutomationTextRange* current = mode ? live : whole;
        IUIAutomationTextRange* cluster = find_range(current, mode ? live_cluster : visual_cluster);
        IUIAutomationTextRange* alef = find_range(current, L"\x05d0");
        IUIAutomationTextRange* gimel = find_range(current, L"\x05d2");
        IUIAutomationTextRange* four = find_range(current, L"4");
        IUIAutomationTextRange* two = find_range(current, L"2");
        IUIAutomationTextRange* source = find_range(current, L"SourceRow");
        double b[4] = {0}, a[4] = {0}, g[4] = {0}, d4[4] = {0}, d2[4] = {0}, row[4] = {0}, partial[4] = {0};
        REQUIRE(read_range_rects(cluster, b) == 1 && read_range_rects(alef, a) == 1 &&
            read_range_rects(gimel, g) == 1 && read_range_rects(four, d4) == 1 &&
            read_range_rects(two, d2) == 1 && read_range_rects(source, row) == 1);
        printf("%s: gimel %.1f, cluster %.1f+%.1f, alef %.1f, digits %.1f/%.1f, y %.1f/%.1f\n",
            mode ? "LIVE" : "VISUAL", g[0], b[0], b[2], a[0], d4[0], d2[0], b[1], row[1]);
        check(g[0] < b[0] && b[0] < a[0] && d4[0] < d2[0] && b[1] == d4[1] && b[1] < row[1],
            "Rendered Hebrew reverses visually while the embedded digits advance left to right");
        check(point_matches_edge(text, b, 0, cluster, TextPatternRangeEndpoint_End),
            mode ? "LIVE left quarter hits the trailing source edge of the RTL grapheme" :
            "VISUAL left quarter hits the logical end of the RTL grapheme");
        check(point_matches_edge(text, b, 1, cluster, TextPatternRangeEndpoint_Start),
            "The RTL grapheme's right quarter hits its logical start");
        check(point_matches_edge(text, g, 0, gimel, TextPatternRangeEndpoint_End),
            "The trailing edge of a styled RTL run hits before its closing syntax");
        check(point_matches_edge(text, d4, 0, four, TextPatternRangeEndpoint_Start) &&
            point_matches_edge(text, d4, 1, four, TextPatternRangeEndpoint_End),
            "The digit's physical quarters map in the opposite direction to Hebrew");
        check(text_is(retained, mode ? live_cluster : visual_cluster) &&
            text_is(clone, mode ? live_cluster : visual_cluster), "Retained cluster and clone track the mode projection");
        if (mode) {
            IUIAutomationTextRange* syntax = find_range(current, L"**");
            IUIAutomationTextRange* crossing = find_range(current, L"\x05d3\x05d4\r\n## SourceRow");
            check(!range_visible(syntax), "Hidden emphasis syntax does not have rendered geometry");
            check(read_range_rects(crossing, partial) == 2 && partial[1] < row[1],
                "RTL-to-source crossing has geometry on both rows");
            IUIAutomationTextRange_Release(crossing);
            IUIAutomationTextRange_Release(syntax);
        }

        POINT origin = {20, 15};
        REQUIRE(ClientToScreen(window, &origin));
        REQUIRE(SendMessageW(window, RTL_RENDERED_CLIP, (WPARAM)(b[0] + b[2] / 2 - origin.x),
            (LPARAM)(b[1] + b[3] / 2 - origin.y)) == 1);
        check(read_range_rects(cluster, partial) == 1 && partial[2] > 0 && partial[2] < b[2] &&
            partial[3] > 0 && partial[3] < b[3] && !range_visible(alef) && !range_visible(source),
            "Ancestor clips the rendered grapheme on both axes without exposing its hidden neighbour");
        const wchar_t* const visual_clip[] = {L"\x05d1\x05b7\x05d2 ID42fj \x05d3\x05d4"};
        const wchar_t* const live_clip[] = {L"\x05d1&#x5B7;\x05d2", L" ID42&fjlig; \x05d3\x05d4"};
        check_visible_text(text, "Visible ranges keep the whole partially visible RTL grapheme in logical order",
            mode ? live_clip : visual_clip, mode ? COUNT(live_clip) : COUNT(visual_clip));
        REQUIRE(SendMessageW(window, RTL_RENDERED_CLIP, (WPARAM)(d4[0] + d4[2] / 2 - origin.x),
            (LPARAM)(b[1] + b[3] / 2 - origin.y)) == 1);
        const wchar_t* const split[] = {L"ID4", L" \x05d3\x05d4"};
        check_visible_text(text, "Clipping embedded digits leaves disjoint logical ranges in both modes",
            split, COUNT(split));
        const wchar_t* strip_text = mode ? L"&fjlig;" : L"j";
        IUIAutomationTextRange* expansion = find_range(current, strip_text);
        rtl_second_glyph_strip(window, text, expansion, j, strip_text, mode ? "LIVE" : "VISUAL");
        IUIAutomationTextRange_Release(expansion);
        IUIAutomationTextRange_Release(source);
        IUIAutomationTextRange_Release(two);
        IUIAutomationTextRange_Release(four);
        IUIAutomationTextRange_Release(gimel);
        IUIAutomationTextRange_Release(alef);
        IUIAutomationTextRange_Release(cluster);
    }
    REQUIRE(SendMessageW(window, RTL_RENDERED_STEP, 2, 0) == 1);
    check_visible_text(text, "Activating the RTL heading exposes source syntax only on its active row",
        active_rows, COUNT(active_rows));
    check(text_is(retained, live_cluster) && range_visible(retained), "Retained RTL grapheme survives source activation");
    REQUIRE(SendMessageW(window, RTL_RENDERED_STEP, 1, 0) == 1);
    check_visible_text(text, "Returning the caret to the adjacent row restores the rendered RTL heading",
        live_rows, COUNT(live_rows));
    REQUIRE(SendMessageW(window, RTL_RENDERED_STEP, 0, 0) == 1);
    check(text_is(retained, visual_cluster) && text_is(clone, visual_cluster) && range_visible(clone) &&
        SendMessageW(window, REVISION, 0, 0) == revision,
        "Mode and geometry queries do not edit the document or collapse either retained range");
    REQUIRE(SendMessageW(window, RTL_RENDERED_STEP, 1, 0) == 1);
    IUIAutomationTextRange* entity = find_range(live, L"&fjlig;");
    REQUIRE(SendMessageW(window, RTL_RENDERED_EDIT, 0, 0) == 1);
    rtl_second_glyph_strip(window, text, entity, j, L"&fjlig;", "LIVE pending");
    check(text_is(retained, live_cluster) && text_is(entity, L"&fjlig;") &&
        SendMessageW(window, REVISION, 0, 0) == revision,
        "A pending edit on the source row preserves rendered ranges and does not publish");
    check(SendMessageW(window, PUBLISH, 0, 0) == 1 &&
        SendMessageW(window, REVISION, 0, 0) == revision + 1, "The source row edit publishes exactly once");
    rtl_second_glyph_strip(window, text, entity, j, L"&fjlig;", "LIVE published");
    check(text_is(clone, live_cluster) && text_is(entity, L"&fjlig;"),
        "Publication preserves the retained RTL and entity ranges");
    REQUIRE(SendMessageW(window, DESTROY_EDITOR, 0, 0) == 1);
    check(range_is_retired(retained) && range_is_retired(clone) && range_is_retired(live) &&
        range_is_retired(entity),
        "Destroying the editor invalidates all retained RTL ranges");
    IUIAutomationTextRange_Release(entity);
    IUIAutomationTextRange_Release(live);
    IUIAutomationTextRange_Release(clone);
    IUIAutomationTextRange_Release(retained);
}

static void reverse_live(HWND window, IUIAutomationElement* host, IUIAutomationCondition* named,
    IUIAutomationTextPattern* text, IUIAutomationTextRange* whole)
{
    const wchar_t* const first[] = {L"ALPHA", L"bravo\r\n## SourceOne", L"DELTA", L"echo&fjlig;", L"SourceTwo"};
    const wchar_t* const clipped[] = {L"ALPHA", L"br", L"## SourceO"};
    const wchar_t* const pending[] = {L"ALPHA", L"bravo\r\n## !SourceOne", L"DELTA", L"echo&fjlig;", L"SourceTwo"};
    const wchar_t* const second[] = {L"ALPHA", L"bravo", L"!SourceOne", L"DELTA", L"echo&fjlig;\r\n## SourceTwo"};
    const wchar_t* const raw[] = {L"## **ALPHA**bravo\r\n## !SourceOne", L"## **DELTA**echo&fjlig;\r\n## SourceTwo"};
    IUIAutomationTextRange* alpha = find_range(whole, L"ALPHA");
    IUIAutomationTextRange* delta = find_range(whole, L"DELTA");
    IUIAutomationTextRange* two = find_range(whole, L"SourceTwo");
    IUIAutomationTextRange *live = NULL, *one, *first_crossing;
    LRESULT revision = SendMessageW(window, REVISION, 0, 0);
    double above[4] = {0}, below[4] = {0}, partial[4] = {0};

    REQUIRE(SendMessageW(window, REVERSE_LIVE_STEP, 0, 0) == 1);
    HR(IUIAutomationTextPattern_get_DocumentRange(text, &live));
    REQUIRE(live);
    one = find_range(live, L"SourceOne");
    first_crossing = find_range(live, L"bravo\r\n## SourceOne");
    check_visible_text(text, "First reverse transition joins only the adjacent CRLF", first, COUNT(first));
    check(read_range_rects(first_crossing, above) == 2 && read_range_rects(one, below) == 1 && above[1] < below[1],
        "The visual-to-source range has a rectangle on each row");
    check(text_is(alpha, L"ALPHA") && text_is(delta, L"DELTA") && text_is(two, L"SourceTwo"),
        "Ranges acquired in Visual still refer to their text in Live Markdown");

    POINT clip_origin = {20, 15};
    REQUIRE(ClientToScreen(window, &clip_origin));
    /* Cut the heading partway through "bravo" and the source row halfway down. */
    REQUIRE(SendMessageW(window, REVERSE_LIVE_CLIP, 75, (LPARAM)(below[1] - clip_origin.y + 8)) == 1);
    check_visible_text(text, "Clipping the visual tail splits it from the partial source row",
        clipped, COUNT(clipped));
    check(read_range_rects(one, partial) == 1 && partial[2] > 0 && partial[2] < below[2] &&
        partial[3] > 0 && partial[3] < below[3] && !range_visible(delta),
        "The source range is clipped on both axes and the later visual section is offscreen");
    REQUIRE(SendMessageW(window, REVERSE_LIVE_CLIP, 180, 160) == 1);

    REQUIRE(SendMessageW(window, REVERSE_LIVE_EDIT, 0, 0) == 1);
    check_visible_text(text, "First reverse transition uses the provisional source offsets", pending, COUNT(pending));
    check(text_is(alpha, L"ALPHA") && text_is(delta, L"DELTA") && text_is(two, L"SourceTwo") &&
        text_is(one, L"SourceOne") && text_is(first_crossing, L"bravo\r\n## !SourceOne"),
        "Both sides of the edit and the range crossing it keep their endpoints");
    IUIAutomationTextRange* provisional = find_range(live, L"bravo\r\n## !");
    check(read_range_rects(provisional, NULL) == 2, "A range created during the edit still crosses both rows");
    check(SendMessageW(window, REVISION, 0, 0) == revision, "Native range queries leave the edit provisional");
    check(SendMessageW(window, PUBLISH, 0, 0) == 1 &&
        SendMessageW(window, REVISION, 0, 0) == revision + 1, "The edit publishes exactly once");
    check_visible_text(text, "Published reverse geometry matches the provisional projection", pending, COUNT(pending));
    check(text_is(provisional, L"bravo\r\n## !") && read_range_rects(provisional, NULL) == 2,
        "The range acquired during the edit keeps its text and geometry after publication");

    REQUIRE(SendMessageW(window, REVERSE_LIVE_STEP, 1, 0) == 1);
    check_visible_text(text, "Moving the caret activates the second reverse transition", second, COUNT(second));
    check(text_is(alpha, L"ALPHA") && text_is(delta, L"DELTA") && text_is(one, L"SourceOne") &&
        text_is(two, L"SourceTwo") && range_visible(alpha) && range_visible(delta) &&
        range_visible(one) && range_visible(two), "Retained ranges follow both sections after activation");
    IUIAutomationTextRange* second_crossing = find_range(live, L"echo&fjlig;\r\n## SourceTwo");
    check(read_range_rects(second_crossing, above) == 2 &&
        read_range_rects(two, below) == 1 && above[1] < below[1],
        "The second visual-to-source range has a rectangle on each row");

    REQUIRE(SendMessageW(window, REVERSE_SOURCE_MODE, 0, 0) == 1);
    check_visible_text(text, "Source mode restores the markup hidden in both rendered headings", raw, COUNT(raw));
    check(text_is(alpha, L"ALPHA") && text_is(delta, L"DELTA") &&
        read_range_rects(first_crossing, NULL) == 2 && read_range_rects(second_crossing, NULL) == 2,
        "The same native ranges work when both sections render as source");

    REQUIRE(SendMessageW(window, REBIND, 0, 0) == 1);
    check(range_is_retired(alpha) && range_is_retired(delta) && range_is_retired(one) &&
        range_is_retired(two) && range_is_retired(first_crossing) && range_is_retired(second_crossing) &&
        range_is_retired(provisional) && range_is_retired(live),
        "Same-widget rebind retires ranges across both transitions");
    REQUIRE(SendMessageW(window, REVERSE_LIVE_STEP, 0, 0) == 1);
    IUIAutomationTextPattern* fresh = editor_text_pattern(host, named);
    check_visible_text(fresh, "The replacement document exposes fresh reverse geometry", first, COUNT(first));
    IUIAutomationTextPattern_Release(fresh);
    IUIAutomationTextRange_Release(second_crossing);
    IUIAutomationTextRange_Release(provisional);
    IUIAutomationTextRange_Release(first_crossing);
    IUIAutomationTextRange_Release(one);
    IUIAutomationTextRange_Release(live);
    IUIAutomationTextRange_Release(two);
    IUIAutomationTextRange_Release(delta);
    IUIAutomationTextRange_Release(alpha);
}

static void clone_scale(HWND window, IUIAutomationElement* host, IUIAutomationCondition* named,
    IUIAutomationTextRange* range, BSTR query)
{
    IUIAutomationTextRange** clones = calloc(DENSE_CLONES, sizeof(*clones));
    HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetWindowThreadProcessId(window, NULL));
    ULONG64 sparse = 0, dense;
    REQUIRE(clones && thread);
    for (size_t i = 0; i < DENSE_CLONES; ++i) {
        if (i == SPARSE_CLONES) sparse = clone_cycles(thread, range);
        HR(IUIAutomationTextRange_Clone(range, &clones[i]));
        REQUIRE(clones[i]);
    }
    dense = clone_cycles(thread, range);
    CloseHandle(thread);
    printf("Clone median provider cycles per %d calls at %d -> %d retained clones: %llu -> %llu\n",
        CLONE_BATCH, SPARSE_CLONES, DENSE_CLONES, (unsigned long long)sparse, (unsigned long long)dense);
    check(sparse > 0 && dense <= sparse * 2 + 1000000, "retained population does not dominate clone cost");

    for (size_t i = 0; i < DENSE_CLONES; i += 2) IUIAutomationTextRange_Release(clones[i]);
    const size_t survivors[] = {1, DENSE_CLONES / 2 + 1, DENSE_CLONES - 1};
    REQUIRE(SendMessageW(window, JOIN_PARAGRAPHS, 0, 0) == 1);
    for (size_t i = 0; i < COUNT(survivors); ++i)
        check(text_is(clones[survivors[i]], needle), "survivor follows preview after interleaved release");
    REQUIRE(SendMessageW(window, PUBLISH, 0, 0) == 1);
    for (size_t i = 0; i < COUNT(survivors); ++i)
        check(text_is(clones[survivors[i]], needle), "survivor follows publication after interleaved release");
    REQUIRE(SendMessageW(window, REBIND, 0, 0) == 1);
    for (size_t i = 0; i < COUNT(survivors); ++i)
        check(range_is_retired(clones[survivors[i]]), "rebind retires old clone even with identical text");
    IUIAutomationTextPattern* text = editor_text_pattern(host, named);
    IUIAutomationTextRange *whole = NULL, *fresh = NULL;
    HR(IUIAutomationTextPattern_get_DocumentRange(text, &whole));
    REQUIRE(whole);
    HR(IUIAutomationTextRange_FindText(whole, query, FALSE, FALSE, &fresh));
    REQUIRE(fresh);
    check(text_is(fresh, needle), "fresh range works after rebind");
    REQUIRE(SendMessageW(window, DESTROY_EDITOR, 0, 0) == 1);
    check(range_is_retired(fresh) && range_is_retired(whole), "editor destruction retires attached ranges");
    IUIAutomationTextRange_Release(fresh);
    IUIAutomationTextRange_Release(whole);
    IUIAutomationTextPattern_Release(text);
    for (size_t i = 1; i < DENSE_CLONES; i += 2) IUIAutomationTextRange_Release(clones[i]);
    free(clones);
}

static int client(HWND window)
{
    IUIAutomation* automation = NULL;
    IUIAutomationElement* host = NULL;
    IUIAutomationCondition* named = NULL;
    IUIAutomationTextPattern* text = NULL;
    IUIAutomationTextRange *whole = NULL, *retained = NULL, *clone = NULL;
    VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"Audit DocumentEditor")};
    BSTR query = SysAllocString(needle);
    LRESULT revision = SendMessageW(window, REVISION, 0, 0);
    DWORD parent_process;
    REQUIRE(name.bstrVal && query && revision > 0);
    REQUIRE(GetWindowThreadProcessId(window, &parent_process) && parent_process != GetCurrentProcessId());
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER,
        &IID_IUIAutomation, (void**)&automation));
    HR(IUIAutomation_ElementFromHandle(automation, window, &host));
    REQUIRE(host);
    HR(IUIAutomation_CreatePropertyCondition(automation, UIA_NamePropertyId, name, &named));
    text = editor_text_pattern(host, named);
    HR(IUIAutomationTextPattern_get_DocumentRange(text, &whole));
    REQUIRE(whole);
    if (probe_mode == TABLE_GEOMETRY) {
        table_geometry(window, automation, text, whole);
        goto cleanup;
    }
    if (probe_mode == SOURCE_GEOMETRY) {
        source_geometry(window, text, whole);
        goto cleanup;
    }
    if (probe_mode == LIVE_GEOMETRY) {
        live_geometry(window, text, whole);
        goto cleanup;
    }
    if (probe_mode == REVERSE_LIVE) {
        reverse_live(window, host, named, text, whole);
        goto cleanup;
    }
    if (probe_mode == RTL_RENDERED) {
        rtl_rendered(window, text, whole);
        goto cleanup;
    }
    if (probe_mode == NESTED_EDITOR || probe_mode == NESTED_VIEW) {
        nested_scroll(window, text, whole);
        goto cleanup;
    }
    HR(IUIAutomationTextRange_FindText(whole, query, FALSE, FALSE, &retained));
    REQUIRE(retained);
    if (probe_mode == CLONE_SCALE) {
        clone_scale(window, host, named, retained, query);
        goto cleanup;
    }
    HR(IUIAutomationTextRange_Clone(retained, &clone));
    REQUIRE(clone);
    check(text_is(retained, needle), "committed range has exact text");
    check(spans_wrapped_rows(retained), "committed range spans multiple visual rows");

    REQUIRE(SendMessageW(window, JOIN_PARAGRAPHS, 0, 0) == 1);
    check(SendMessageW(window, REVISION, 0, 0) == revision, "join is still provisional");
    check(text_is(retained, needle), "retained range follows the preview");
    HR(IUIAutomationTextRange_Select(retained));
    check(selection_matches(text, needle), "native selection matches the retained range before publication");
    check(SendMessageW(window, REVISION, 0, 0) == revision, "native selection did not publish the edit");

    check(SendMessageW(window, PUBLISH, 0, 0) == 1, "published join has exact Markdown");
    check(SendMessageW(window, REVISION, 0, 0) == revision + 1, "join published exactly one revision");
    check(text_is(retained, needle) && text_is(clone, needle), "both retained ranges follow publication");
    check(spans_wrapped_rows(retained), "published range still spans multiple visual rows");
    check(selection_matches(text, needle), "native selection survives publication without selecting again");
    HR(IUIAutomationTextRange_Select(clone));
    check(selection_matches(text, needle), "the clone can still select after publication");
    check(SendMessageW(window, UNDO, 0, 0) == 1, "Undo restores the exact original Markdown");
    check(SendMessageW(window, REDO, 0, 0) == 1, "Redo restores the exact joined Markdown");

cleanup:
    printf("DocumentEditor Win32 mode %d: %u checks, %u failures\n", probe_mode, checks, failures);
    if (clone) IUIAutomationTextRange_Release(clone);
    if (retained) IUIAutomationTextRange_Release(retained);
    IUIAutomationTextRange_Release(whole);
    IUIAutomationTextPattern_Release(text);
    IUIAutomationCondition_Release(named);
    IUIAutomationElement_Release(host);
    IUIAutomation_Release(automation);
    VariantClear(&name);
    SysFreeString(query);
    CoUninitialize();
    return failures != 0;
}

static xui_widget scroll_host(xui_widget parent, xui_rect_t rect, float height)
{
    xui_scroll_view_desc_t desc = {.iSize = sizeof(desc)};
    xui_widget host;
    REQUIRE(xuiScrollViewCreate(context, &host, &desc) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(parent, host) == XUI_OK && xuiWidgetSetRect(host, rect) == XUI_OK);
    REQUIRE(xuiScrollViewSetContentSize(host, rect.fW - 20, height) == XUI_OK);
    return host;
}

int main(int argc, char** argv)
{
    if (argc == 4 && !strcmp(argv[1], "--client")) {
        probe_mode = atoi(argv[3]);
        REQUIRE(probe_mode >= RETAINED_RANGE && probe_mode <= RTL_RENDERED);
        return client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
    }
    if (argc == 2 && !strcmp(argv[1], "--nested-editor")) probe_mode = NESTED_EDITOR;
    else if (argc == 2 && !strcmp(argv[1], "--nested-view")) probe_mode = NESTED_VIEW;
    else if (argc == 2 && !strcmp(argv[1], "--clone-scale")) probe_mode = CLONE_SCALE;
    else if (argc == 2 && !strcmp(argv[1], "--table-geometry")) probe_mode = TABLE_GEOMETRY;
    else if (argc == 2 && !strcmp(argv[1], "--source-geometry")) probe_mode = SOURCE_GEOMETRY;
    else if (argc == 2 && !strcmp(argv[1], "--live-geometry")) probe_mode = LIVE_GEOMETRY;
    else if (argc == 2 && !strcmp(argv[1], "--reverse-live")) probe_mode = REVERSE_LIVE;
    else if (argc == 2 && !strcmp(argv[1], "--rtl-rendered")) probe_mode = RTL_RENDERED;
    else REQUIRE(argc == 1);
    HDESK original_desktop = GetThreadDesktop(GetCurrentThreadId());
    wchar_t desktop_name[64], executable[MAX_PATH], command[MAX_PATH + 80];
    REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-DocEditorRange-%lu", GetCurrentProcessId()) > 0);
    HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desktop && SetThreadDesktop(desktop));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
        .lpszClassName = L"XUI.DocumentEditor.RetainedRange"};
    REQUIRE(RegisterClassW(&wc));
    HWND window = CreateWindowW(wc.lpszClassName, L"DocumentEditor retained range",
        WS_OVERLAPPEDWINDOW, 0, 0, 380, 420, NULL, NULL, wc.hInstance, NULL);
    RECT bounds;
    REQUIRE(window && GetClientRect(window, &bounds));
    xui_test_proxy_state_t proxy;
    xui_font font;
    xuiTestProxyInit(&proxy);
    REQUIRE(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
    REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK &&
        xuiSetViewportSize(context, bounds.right, bounds.bottom) == XUI_OK);
    xui_doc_desc_t doc = {.iSize = sizeof(doc), .iProfile = XUI_DOCUMENT_MARKDOWN};
    REQUIRE(xuiDocumentCreate(&doc, &document) == XUI_OK);
    if (probe_mode == RETAINED_RANGE || probe_mode == CLONE_SCALE)
        REQUIRE(xuiDocumentLoadMarkdown(document, original, sizeof(original) - 1) == XUI_OK);
    else if (probe_mode == TABLE_GEOMETRY)
        REQUIRE(xuiDocumentLoadMarkdown(document, table_markdown, sizeof(table_markdown) - 1) == XUI_OK);
    else if (probe_mode == SOURCE_GEOMETRY)
        REQUIRE(xuiDocumentLoadMarkdown(document, source_markdown, sizeof(source_markdown) - 1) == XUI_OK);
    else if (probe_mode == LIVE_GEOMETRY)
        REQUIRE(xuiDocumentLoadMarkdown(document, live_markdown, sizeof(live_markdown) - 1) == XUI_OK);
    else if (probe_mode == REVERSE_LIVE)
        REQUIRE(xuiDocumentLoadMarkdown(document, reverse_markdown, sizeof(reverse_markdown) - 1) == XUI_OK);
    else if (probe_mode == RTL_RENDERED)
        REQUIRE(xuiDocumentLoadMarkdown(document, rtl_markdown, sizeof(rtl_markdown) - 1) == XUI_OK);
    else {
        char markdown[3072] = "Selected phrase.\n\n";
        size_t bytes = strlen(markdown);
        for (int i = 0; i < 60; ++i) {
            int added = snprintf(markdown + bytes, sizeof(markdown) - bytes,
                i == 30 ? "The scroll target is here.\n\n" : "Paragraph %d.\n\n", i);
            REQUIRE(added > 0 && (size_t)added < sizeof(markdown) - bytes);
            bytes += (size_t)added;
        }
        REQUIRE(xuiDocumentLoadMarkdown(document, markdown, bytes) == XUI_OK);
    }
    REQUIRE(xuiDocumentClearHistory(document) == XUI_OK);
    xui_doc_editor_desc_t desc = {.iSize = sizeof(desc), .iMode = XUI_DOC_VISUAL,
        .iAsyncSourceThresholdBytes = 1, .tView = {.iSize = sizeof(desc.tView), .pDocument = document}};
    xui_widget root;
    REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
    if (probe_mode == RETAINED_RANGE || probe_mode == CLONE_SCALE) {
        REQUIRE(xuiDocumentEditorCreate(context, &desc, &editor) == XUI_OK);
        REQUIRE(xuiWidgetAddChild(root, editor) == XUI_OK);
        REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){10, 10, 160, 310}) == XUI_OK);
    } else if (probe_mode == TABLE_GEOMETRY) {
        outer = scroll_host(root, (xui_rect_t){20, 15, 330, 120}, 500);
        REQUIRE(xuiDocumentEditorCreate(context, &desc, &editor) == XUI_OK);
        REQUIRE(xuiWidgetAddChild(xuiScrollViewGetContentWidget(outer), editor) == XUI_OK);
        REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){0, 150, 295, 175}) == XUI_OK);
        REQUIRE(SendMessageW(window, TABLE_GEOMETRY_STEP, 150, 0) == 1);
    } else if (probe_mode == SOURCE_GEOMETRY || probe_mode == LIVE_GEOMETRY ||
        probe_mode == REVERSE_LIVE || probe_mode == RTL_RENDERED) {
        if (probe_mode == SOURCE_GEOMETRY || probe_mode == LIVE_GEOMETRY)
            desc.iMode = probe_mode == SOURCE_GEOMETRY ? XUI_DOC_SOURCE_TEXT : XUI_DOC_LIVE_MARKDOWN;
        REQUIRE(xuiWidgetCreate(context, &wrapper) == XUI_OK);
        REQUIRE(xuiWidgetSetLayoutType(wrapper, XUI_LAYOUT_MANUAL) == XUI_OK);
        REQUIRE(xuiWidgetSetOverflow(wrapper, XUI_OVERFLOW_CLIP) == XUI_OK);
        REQUIRE(xuiWidgetAddChild(root, wrapper) == XUI_OK);
        REQUIRE(xuiDocumentEditorCreate(context, &desc, &editor) == XUI_OK);
        REQUIRE(xuiWidgetAddChild(wrapper, editor) == XUI_OK);
        if (probe_mode == REVERSE_LIVE || probe_mode == RTL_RENDERED) {
            float width = probe_mode == RTL_RENDERED ? 260 : 230;
            REQUIRE(xuiWidgetSetRect(wrapper, (xui_rect_t){20, 15, probe_mode == RTL_RENDERED ? width : 180, 160}) == XUI_OK);
            REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, width, 180}) == XUI_OK);
        } else {
            REQUIRE(SendMessageW(window, probe_mode == SOURCE_GEOMETRY ? SOURCE_GEOMETRY_STEP :
                LIVE_GEOMETRY_STEP, 0, 0) == 1);
        }
    } else {
        outer = scroll_host(root, (xui_rect_t){20, 15, 260, 88}, 550);
        inner = scroll_host(xuiScrollViewGetContentWidget(outer),
            (xui_rect_t){0, 150, 220, 125}, probe_mode == NESTED_EDITOR ? 300 : 3000);
        REQUIRE(xuiWidgetCreate(context, &wrapper) == XUI_OK && xuiWidgetCreate(context, &sibling) == XUI_OK);
        REQUIRE(xuiWidgetSetLayoutType(wrapper, XUI_LAYOUT_MANUAL) == XUI_OK);
        REQUIRE(xuiWidgetSetOverflow(wrapper, XUI_OVERFLOW_VISIBLE) == XUI_OK);
        REQUIRE(xuiWidgetAddChild(xuiScrollViewGetContentWidget(inner), wrapper) == XUI_OK);
        REQUIRE(xuiWidgetSetRect(wrapper, (xui_rect_t){0, 0, 190, 48}) == XUI_OK);
        if (probe_mode == NESTED_EDITOR)
            REQUIRE(xuiDocumentEditorCreate(context, &desc, &editor) == XUI_OK);
        else {
            desc.tView.bAutoHeight = 1;
            REQUIRE(xuiDocumentViewCreate(context, &desc.tView, &editor) == XUI_OK);
        }
        REQUIRE(xuiWidgetAddChild(wrapper, editor) == XUI_OK);
        REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, 190, probe_mode == NESTED_EDITOR ? 240 : 2800}) == XUI_OK);
        REQUIRE(xuiWidgetSetPadding(editor, (xui_thickness_t){4, 8, 4, 8}) == XUI_OK);
        REQUIRE(xuiWidgetAddChild(root, sibling) == XUI_OK &&
            xuiWidgetSetRect(sibling, (xui_rect_t){4, 120, 84, 24}) == XUI_OK &&
            xuiWidgetSetFocusable(sibling, 1) == XUI_OK);
    }
    REQUIRE(xuiWidgetSetAccessibleName(editor, "Audit DocumentEditor") == XUI_OK);
    REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
    REQUIRE(xuiInternalNativeAccessibilityBind(context, window,
        (xui_rect_t){0, 0, bounds.right, bounds.bottom}) == XUI_OK);
    ShowWindow(window, SW_SHOWNOACTIVATE);

    DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
    REQUIRE(length > 0 && length < COUNT(executable));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu %d", executable,
        (unsigned long long)(UINT_PTR)window, probe_mode) > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
    PROCESS_INFORMATION child;
    REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    ULONGLONG start = GetTickCount64();
    DWORD wait, result;
    while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
        REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
        if (GetTickCount64() - start >= (probe_mode == CLONE_SCALE ? 45000 : 20000)) {
            (void)TerminateProcess(child.hProcess, 2);
            REQUIRE(0 && "remote UIA client timed out");
        }
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    REQUIRE(GetExitCodeProcess(child.hProcess, &result));
    CloseHandle(child.hProcess);
    xuiDestroy(context);
    xuiDocumentRelease(document);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    REQUIRE(SetThreadDesktop(original_desktop) && CloseDesktop(desktop));
    return (int)result;
}
