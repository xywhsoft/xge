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
    RESET_SCROLL, DOCUMENT_SCROLL, INNER_SCROLL, OUTER_SCROLL, SIBLING_FOCUSED, REBIND, DESTROY_EDITOR };
enum { RETAINED_RANGE, NESTED_EDITOR, NESTED_VIEW, CLONE_SCALE };
enum { SPARSE_CLONES = 32, DENSE_CLONES = 16384, CLONE_BATCH = 64 };
static const char original[] = "Keep these several wrapped words and then abcde\n\nfghij\n\nlater\n";
static const char joined[] = "Keep these several wrapped words and then abcZhij\n\nlater\n";
static const wchar_t needle[] = L"these several wrapped words";
static const wchar_t scroll_needle[] = L"scroll target";
static const wchar_t kept_selection[] = L"Selected phrase";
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
    char actual[sizeof(original)];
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
        return !xuiDocumentHasPrepare(document) && source_is(joined);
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
        REQUIRE(xuiDocumentLoadMarkdown(replacement, original, sizeof(original) - 1) == XUI_OK);
        REQUIRE(xuiDocumentViewSetDocument(editor, replacement) == XUI_OK);
        xuiDocumentRelease(document);
        document = replacement;
        return 1;
    }
    case DESTROY_EDITOR:
        xuiWidgetDestroy(editor);
        editor = NULL;
        return 1;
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

static int range_visible(IUIAutomationTextRange* range)
{
    SAFEARRAY* rects = NULL;
    LONG low, high;
    HR(IUIAutomationTextRange_GetBoundingRectangles(range, &rects));
    REQUIRE(rects);
    HR(SafeArrayGetLBound(rects, 1, &low));
    HR(SafeArrayGetUBound(rects, 1, &high));
    HR(SafeArrayDestroy(rects));
    return high - low + 1 >= 4;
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
        REQUIRE(probe_mode >= RETAINED_RANGE && probe_mode <= CLONE_SCALE);
        return client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
    }
    if (argc == 2 && !strcmp(argv[1], "--nested-editor")) probe_mode = NESTED_EDITOR;
    else if (argc == 2 && !strcmp(argv[1], "--nested-view")) probe_mode = NESTED_VIEW;
    else if (argc == 2 && !strcmp(argv[1], "--clone-scale")) probe_mode = CLONE_SCALE;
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
