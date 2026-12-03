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
    fprintf(stderr, "DocumentView Win32 TextPattern setup line %d: %s\n", __LINE__, #e); ExitProcess(2); \
} } while (0)
#define HR(e) do { HRESULT h_ = (e); if (FAILED(h_)) { \
    fprintf(stderr, "DocumentView Win32 TextPattern HRESULT line %d: %08lx (%s)\n", \
        __LINE__, (unsigned long)h_, #e); ExitProcess(2); \
} } while (0)

enum { PUMP = WM_APP + 1, OTHER_SELECTION, REVISION };
enum { LARGE = 1, DESCENDANTS = 2, PROVIDER = 4, PROJECTION = 8 };
static xui_context context;
static xui_widget other;
static xui_document document;
static xui_doc_range_t other_range;
static DWORD checks, failures;
typedef struct lookup_watchdog {
    HANDLE child, finished;
} lookup_watchdog;

static DWORD WINAPI bound_lookup(void* data)
{
    lookup_watchdog* watch = data;
    if (WaitForSingleObject(watch->finished, 50000) == WAIT_TIMEOUT) {
        fprintf(stderr, "native: Descendants run exceeded 50 seconds, including teardown\n");
        fflush(stderr);
        TerminateProcess(watch->child, 124);
        TerminateProcess(GetCurrentProcess(), 124);
    }
    return 0;
}

static double milliseconds(void)
{
    LARGE_INTEGER now, frequency;
    REQUIRE(QueryPerformanceCounter(&now) && QueryPerformanceFrequency(&frequency));
    return 1000.0 * (double)now.QuadPart / (double)frequency.QuadPart;
}

static void check(int passed, const char* name)
{
    ++checks;
    if (!passed) { ++failures; fprintf(stderr, "DocumentView Win32 TextPattern: %s\n", name); }
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
    switch (message) {
    case PUMP:
        REQUIRE(xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    case OTHER_SELECTION:
        REQUIRE(xuiDocumentViewSetSelection(other, &other_range) == XUI_OK);
        REQUIRE(xuiUpdate(context, 0.0f) == XUI_OK);
        return 1;
    case REVISION:
        return (LRESULT)xuiDocumentGetRevision(document);
    default:
        return DefWindowProcW(hwnd, message, wp, lp);
    }
}

typedef struct event_sink {
    IUIAutomationEventHandler listener;
    LONG refs, selection, text;
} event_sink;

static ULONG STDMETHODCALLTYPE add_ref(IUIAutomationEventHandler* p)
{ return (ULONG)InterlockedIncrement(&((event_sink*)p)->refs); }
static ULONG STDMETHODCALLTYPE release(IUIAutomationEventHandler* p)
{ return (ULONG)InterlockedDecrement(&((event_sink*)p)->refs); }
static HRESULT STDMETHODCALLTYPE query(IUIAutomationEventHandler* p, REFIID iid, void** out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationEventHandler)) return E_NOINTERFACE;
    *out = p;
    add_ref(p);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE handle(IUIAutomationEventHandler* p, IUIAutomationElement* sender, EVENTID event)
{
    event_sink* sink = (event_sink*)p;
    (void)sender;
    if (event == UIA_Text_TextSelectionChangedEventId) InterlockedIncrement(&sink->selection);
    if (event == UIA_Text_TextChangedEventId) InterlockedIncrement(&sink->text);
    return S_OK;
}
static IUIAutomationEventHandlerVtbl events = {query, add_ref, release, handle};
static event_sink view_events = {{&events}, 1, 0, 0};
static event_sink other_events = {{&events}, 1, 0, 0};

static void register_events(IUIAutomation* client, IUIAutomationElement* element, event_sink* sink, int add)
{
    const EVENTID requested[] = {UIA_Text_TextSelectionChangedEventId, UIA_Text_TextChangedEventId};
    for (size_t i = 0; i < COUNT(requested); ++i) {
        if (add) HR(IUIAutomation_AddAutomationEventHandler(client, requested[i], element,
            TreeScope_Element, NULL, &sink->listener));
        else HR(IUIAutomation_RemoveAutomationEventHandler(client, requested[i], element, &sink->listener));
    }
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* root,
    enum TreeScope scope, const wchar_t* name)
{
    VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
    IUIAutomationCondition* condition = NULL;
    IUIAutomationElement* element = NULL;
    REQUIRE(value.bstrVal);
    HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
    HR(IUIAutomationElement_FindFirst(root, scope, condition, &element));
    IUIAutomationCondition_Release(condition);
    VariantClear(&value);
    REQUIRE(element);
    return element;
}

static int text_is(IUIAutomationTextRange* range, const wchar_t* expected)
{
    BSTR actual = NULL;
    HR(IUIAutomationTextRange_GetText(range, -1, &actual));
    int same = actual && wcscmp(actual, expected) == 0;
    if (!same) {
        UINT count = SysStringLen(actual);
        fprintf(stderr, "TextPattern unexpected %u UTF-16 units:", count);
        for (UINT i = 0; i < count && i < 32; ++i) fprintf(stderr, " %04x", (unsigned)actual[i]);
        fputc('\n', stderr);
    }
    SysFreeString(actual);
    return same;
}

static void expect_selection(IUIAutomationTextPattern* text, const wchar_t* expected)
{
    IUIAutomationTextRangeArray* selections = NULL;
    IUIAutomationTextRange* selected = NULL;
    int count = 0;
    HR(IUIAutomationTextPattern_GetSelection(text, &selections));
    REQUIRE(selections);
    HR(IUIAutomationTextRangeArray_get_Length(selections, &count));
    check(count == 1, "one selected range");
    if (count == 1) {
        HR(IUIAutomationTextRangeArray_GetElement(selections, 0, &selected));
        REQUIRE(selected);
        check(text_is(selected, expected), "selection round-trips exact UTF-16 text");
        IUIAutomationTextRange_Release(selected);
    }
    IUIAutomationTextRangeArray_Release(selections);
}

static LONG event_count(LONG volatile* counter)
{
    return InterlockedCompareExchange(counter, 0, 0);
}

static void settle(HWND window, LONG view, LONG peer)
{
    REQUIRE(SendMessageW(window, PUMP, 0, 0) == 1);
    ULONGLONG start = GetTickCount64();
    while ((event_count(&view_events.selection) < view || event_count(&other_events.selection) < peer) &&
        GetTickCount64() - start < 1300)
        Sleep(10);
    Sleep(120);
}

static DWORD run_client(HWND window, int mode)
{
    IUIAutomation* client = NULL;
    IUIAutomationElement *host = NULL, *root, *view, *peer;
    IUIAutomationTextPattern* text = NULL;
    IUIAutomationTextRange *whole = NULL, *find = NULL;
    const wchar_t needle[] = L"beta \x03a9";
    BSTR query_text = SysAllocString(needle);
    CONTROLTYPEID type;
    VARIANT readonly = {0};
    LRESULT revision = SendMessageW(window, REVISION, 0, 0);
    REQUIRE(query_text && revision > 0);
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
    HR(IUIAutomation_ElementFromHandle(client, window, &host));
    REQUIRE(host);
    /* The two views are direct siblings; do not enumerate their virtual document nodes. */
    root = find_named(client, host, TreeScope_Descendants, L"Audit document siblings");
    view = find_named(client, root, TreeScope_Children, L"Audit standalone document");
    double started = milliseconds();
    if (mode & DESCENDANTS) {
        puts("native: starting Descendants lookup for the second view");
        fflush(stdout);
    }
    peer = find_named(client, root, mode & DESCENDANTS ? TreeScope_Descendants : TreeScope_Children,
        L"Audit independent document");
    printf("native: second view found in %.3f ms\n", milliseconds() - started);
    IUIAutomationElement_Release(root);
    HR(IUIAutomationElement_get_CurrentControlType(view, &type));
    check(type == UIA_DocumentControlTypeId, "standalone view has Document role");
    HR(IUIAutomationElement_GetCurrentPattern(view, UIA_TextPatternId, (IUnknown**)&text));
    REQUIRE(text);
    HR(IUIAutomationTextPattern_get_DocumentRange(text, &whole));
    REQUIRE(whole);
    HR(IUIAutomationTextRange_GetAttributeValue(whole, UIA_IsReadOnlyAttributeId, &readonly));
    check(readonly.vt == VT_BOOL && readonly.boolVal == VARIANT_TRUE, "text is read only");
    VariantClear(&readonly);
    if (!(mode & LARGE)) check(text_is(whole, L"alpha beta \x03a9 omega\n"), "document range exposes exact text");
    HR(IUIAutomationTextRange_FindText(whole, query_text, FALSE, FALSE, &find));
    REQUIRE(find);
    register_events(client, view, &view_events, 1);
    register_events(client, peer, &other_events, 1);
    HR(IUIAutomationTextRange_Select(find));
    settle(window, 1, 0);
    expect_selection(text, needle);
    check(event_count(&view_events.selection) == 1 && event_count(&other_events.selection) == 0,
        "selecting in the view emits precisely one view-sourced text-selection event");
    REQUIRE(SendMessageW(window, OTHER_SELECTION, 0, 0) == 1);
    settle(window, 1, 1);
    expect_selection(text, needle);
    LONG view_selection = event_count(&view_events.selection), peer_selection = event_count(&other_events.selection);
    LONG view_text = event_count(&view_events.text), peer_text = event_count(&other_events.text);
    check(view_selection == 1 && peer_selection == 1,
        "programmatic selection in the peer emits its own text-selection event");
    check(view_text == 0 && peer_text == 0, "selection never reports a text mutation");
    check(SendMessageW(window, REVISION, 0, 0) == revision, "selection never changes the shared document revision");
    printf("DocumentView Win32 text events: large=%d checks=%lu failures=%lu selection=%ld/%ld text=%ld/%ld\n",
        !!(mode & LARGE), (unsigned long)checks, (unsigned long)failures, (long)view_selection,
        (long)peer_selection, (long)view_text, (long)peer_text);
    register_events(client, peer, &other_events, 0);
    register_events(client, view, &view_events, 0);
    SysFreeString(query_text);
    IUIAutomationTextRange_Release(find);
    IUIAutomationTextRange_Release(whole);
    IUIAutomationTextPattern_Release(text);
    IUIAutomationElement_Release(peer);
    IUIAutomationElement_Release(view);
    IUIAutomationElement_Release(host);
    IUIAutomation_Release(client);
    CoUninitialize();
    return failures != 0;
}

static uint64_t insert(xui_document_transaction t, uint64_t parent, uint32_t kind, const char* value)
{
    xui_doc_node_desc_t desc = {.iSize = sizeof(desc), .iKind = kind, .sText = value,
        .iTextBytes = value ? strlen(value) : 0};
    uint64_t id = 0;
    REQUIRE(xuiDocumentTxnInsertNode(t, parent, XUI_DOCUMENT_APPEND, &desc, &id) == XUI_OK);
    return id;
}

static void run_mixed_projection(xui_widget view)
{
    xui_document mixed;
    xui_document_transaction t;
    REQUIRE(xuiDocumentCreate(NULL, &mixed) == XUI_OK);
    REQUIRE(xuiDocumentBeginTransaction(mixed, NULL, &t) == XUI_OK);
    uint64_t first = insert(t, XUI_DOCUMENT_ROOT, XUI_DOC_PARAGRAPH, NULL);
    uint64_t ab = insert(t, first, XUI_DOC_TEXT, "ab");
    insert(t, first, XUI_DOC_HARD_BREAK, NULL);
    uint64_t cd = insert(t, first, XUI_DOC_TEXT, "cd");
    insert(t, first, XUI_DOC_HARD_BREAK, NULL);
    uint64_t table = insert(t, XUI_DOCUMENT_ROOT, XUI_DOC_TABLE, NULL);
    uint64_t row = insert(t, table, XUI_DOC_ROW, NULL);
    uint64_t empty = insert(t, insert(t, row, XUI_DOC_CELL, NULL), XUI_DOC_PARAGRAPH, NULL);
    uint64_t right = insert(t, insert(t, row, XUI_DOC_CELL, NULL), XUI_DOC_PARAGRAPH, NULL);
    uint64_t ef = insert(t, right, XUI_DOC_TEXT, "ef");
    uint64_t last = insert(t, XUI_DOCUMENT_ROOT, XUI_DOC_PARAGRAPH, NULL);
    uint64_t image;
    xui_doc_node_desc_t image_desc = {.iSize = sizeof(image_desc), .iKind = XUI_DOC_IMAGE,
        .sText = "GH", .iTextBytes = 2, .sResource = "/projection-test.png"};
    REQUIRE(xuiDocumentTxnInsertNode(t, last, XUI_DOCUMENT_APPEND, &image_desc, &image) == XUI_OK);
    REQUIRE(xuiDocumentTxnCommit(t, NULL) == XUI_OK);
    xuiDocumentTxnRelease(t);

    REQUIRE(xuiDocumentViewSetDocument(view, mixed) == XUI_OK);
    const char* plain = xuiEditGetText(view);
    REQUIRE(plain);
    check(!strcmp(plain, "ab\ncd\n\n\tef\nGH\n"), "mixed projection preserves breaks, tab and image text");
    static const uint32_t gap = XUI_DOC_POSITION_GAP, text = XUI_DOC_POSITION_TEXT;
    const struct {uint64_t id, offset; uint32_t kind; int expected;} points[] = {
        {XUI_DOCUMENT_ROOT, 0, gap, 0}, {ab, 0, text, 0}, {ab, 1, text, 1}, {ab, 2, text, 2},
        {first, 1, gap, 2}, {first, 2, gap, 3}, {cd, 1, text, 4}, {first, 3, gap, 5},
        {first, 4, gap, 6}, {XUI_DOCUMENT_ROOT, 1, gap, 7}, {empty, 0, gap, 7},
        {row, 1, gap, 8}, {ef, 0, text, 8}, {ef, 1, text, 9}, {ef, 2, text, 10},
        {XUI_DOCUMENT_ROOT, 2, gap, 11}, {last, 0, gap, 11}, {image, 1, text, 12},
        {last, 1, gap, 13}, {XUI_DOCUMENT_ROOT, 3, gap, 14}
    };
    for (size_t i = 0; i < COUNT(points); ++i) {
        xui_doc_position_t position = {.iSize = sizeof(position), .iKind = points[i].kind,
            .iDocumentId = xuiDocumentGetIdentity(mixed), .iRevision = xuiDocumentGetRevision(mixed),
            .iNodeId = points[i].id, .iOffset = points[i].offset};
        xui_doc_range_t collapsed = {position, position};
        int anchor = -1, caret = -1;
        REQUIRE(xuiDocumentViewSetSelection(view, &collapsed) == XUI_OK);
        REQUIRE(xuiEditGetSelection(view, &anchor, &caret) == XUI_OK);
        if (anchor != points[i].expected || caret != points[i].expected)
            printf("mixed projection point %zu: got %d/%d, expected %d\n", i, anchor, caret, points[i].expected);
        check(anchor == points[i].expected && caret == points[i].expected,
            "mixed semantic position maps to its exact plain-text byte");
    }
    REQUIRE(xuiDocumentViewSetDocument(view, document) == XUI_OK);
    xuiDocumentRelease(mixed);
}

static void run_projection(xui_widget view, xui_doc_position_t first_text,
    uint64_t last_text, int paragraphs)
{
    static const char initial[] = "alpha beta \xce\xa9 omega\n";
    static const char following[] = "one independent visual paragraph\n";
    const char* expected_tail = paragraphs > 1 ? following : initial;
    size_t tail_start = paragraphs > 1 ? sizeof(initial) - 1 +
        (size_t)(paragraphs - 2) * (sizeof(following) - 1) : 0;
    size_t projected_bytes = tail_start + strlen(expected_tail);
    xui_doc_position_t tail = first_text;
    tail.iNodeId = last_text;
    xui_doc_range_t reversed = {tail, tail};
    reversed.tAnchor.iOffset = 5;
    reversed.tCaret.iOffset = 1;
    REQUIRE(xuiDocumentViewSetSelection(view, &reversed) == XUI_OK);
    double started = milliseconds();
    const char* plain = xuiEditGetText(view);
    double build_ms = milliseconds() - started;
    REQUIRE(plain && strlen(plain) == projected_bytes);
    check(!memcmp(plain, initial, sizeof(initial) - 1) &&
        !strcmp(plain + tail_start, expected_tail), "projection content and final separator");
    int anchor = -1, caret = -1;
    started = milliseconds();
    REQUIRE(xuiEditGetSelection(view, &anchor, &caret) == XUI_OK);
    double mapping_ms = milliseconds() - started;
    check(anchor == (int)tail_start + 5 && caret == (int)tail_start + 1,
        "tail mapping preserves reversed endpoints");
    printf("projection: paragraphs=%d build_ms=%.3f tail_ms=%.3f bytes=%zu\n",
        paragraphs, build_ms, mapping_ms, projected_bytes);
    fflush(stdout);

    xui_doc_position_t gap = tail;
    gap.iNodeId = XUI_DOCUMENT_ROOT;
    gap.iKind = XUI_DOC_POSITION_GAP;
    gap.iOffset = (uint64_t)paragraphs - 1;
    xui_doc_range_t trailing = {gap, gap};
    trailing.tCaret.iOffset++;
    REQUIRE(xuiDocumentViewSetSelection(view, &trailing) == XUI_OK);
    REQUIRE(xuiEditGetSelection(view, &anchor, &caret) == XUI_OK);
    check(anchor == (int)tail_start && caret == (int)projected_bytes,
        "root gaps map to last paragraph start and document end");
    if (paragraphs > 1) {
        check(build_ms < 1000.0, "cold projection completes within the wide-document budget");
        check(mapping_ms < 1000.0, "tail mapping completes within the wide-document budget");
    } else run_mixed_projection(view);
    printf("projection: checks=%lu failures=%lu\n",
        (unsigned long)checks, (unsigned long)failures);
}

static void run_provider(xui_widget view, xui_test_proxy_state_t* proxy,
    xui_doc_position_t first_text, uint64_t last_paragraph, uint64_t last_text, int paragraphs)
{
    const int samples = paragraphs > 256 ? 256 : paragraphs;
    xui_doc_position_t first = first_text, last = first_text;
    first.iNodeId = last.iNodeId = last_text;
    first.iOffset = 5; last.iOffset = 1;
    xui_doc_range_t tail = {first, last};
    xui_accessible_node_t root = {.iSize = sizeof(root)};
    double started = milliseconds();
    REQUIRE(xuiDocumentViewSetSelection(view, &tail) == XUI_OK);
    printf("provider: tail selection setup ms=%.3f\n", milliseconds() - started);
    started = milliseconds();
    REQUIRE(xuiWidgetGetAccessibleNodeCount(view) == 1 + 2 * paragraphs);
    REQUIRE(xuiWidgetGetAccessibleNode(view, 0, &root) == XUI_OK);
    REQUIRE(root.iRole == XUI_ACCESSIBLE_ROLE_DOCUMENT && root.sValue);
    printf("provider: initial root read and index ms=%.3f\n", milliseconds() - started);
    fflush(stdout);

    for (int pass = 0; pass < 3; ++pass) {
        xui_accessible_node_t node = {.iSize = sizeof(node)};
        xuiTestProxyResetTextCounters(proxy);
        started = milliseconds();
        for (int i = 0; i < samples; ++i) {
            int paragraph = samples == 1 ? 0 : (paragraphs - 1) * i / (samples - 1);
            int index = 2 * paragraph + 1;
            REQUIRE(xuiWidgetGetAccessibleNode(view, index, &node) == XUI_OK);
            uint64_t parent = node.iId;
            const char* expected = paragraph == 0 ? "alpha beta \xce\xa9 omega" : "one independent visual paragraph";
            check(node.iRole == XUI_ACCESSIBLE_ROLE_PARAGRAPH && node.sValue &&
                !strcmp(node.sValue, expected), "provider paragraph role and value");
            check(!!(node.iState & XUI_ACCESSIBLE_STATE_SELECTED) == (paragraph == paragraphs - 1),
                "provider paragraph selection membership");
            if (paragraph == paragraphs - 1)
                check(node.iTextStart == 5 && node.iTextEnd == 1, "provider reversed paragraph offsets");
            REQUIRE(xuiWidgetGetAccessibleNode(view, index + 1, &node) == XUI_OK);
            check(node.iRole == XUI_ACCESSIBLE_ROLE_TEXT && node.iParentId == parent &&
                node.sValue && !strcmp(node.sValue, expected), "provider text role, parent and value");
            check(!!(node.iState & XUI_ACCESSIBLE_STATE_SELECTED) == (paragraph == paragraphs - 1),
                "provider text selection membership");
            if (paragraph == paragraphs - 1)
                check(node.iId == last_text && node.iTextStart == 5 && node.iTextEnd == 1,
                    "provider reversed text offsets");
        }
        printf("provider: paragraphs=%d pass=%d reads=%d ms=%.3f shape_calls=%d shape_bytes=%zu\n",
            paragraphs, pass, 2 * samples, milliseconds() - started,
            xuiTestProxyGetTextShapeCount(proxy), xuiTestProxyGetTextShapeBytes(proxy));
        fflush(stdout);
    }

    /* An ancestor gap must compare before its next child and after its previous child. */
    if (paragraphs > 1) {
        xui_doc_position_t gap = first_text;
        gap.iNodeId = XUI_DOCUMENT_ROOT; gap.iKind = XUI_DOC_POSITION_GAP;
        gap.iOffset = (uint64_t)paragraphs - 1;
        xui_doc_range_t from_gap = {gap, first};
        REQUIRE(xuiDocumentViewSetSelection(view, &from_gap) == XUI_OK);
        xui_accessible_node_t node = {.iSize = sizeof(node)};
        REQUIRE(xuiWidgetGetAccessibleNode(view, 2 * paragraphs - 2, &node) == XUI_OK);
        check(!(node.iState & XUI_ACCESSIBLE_STATE_SELECTED), "gap excludes preceding text sibling");
        for (int index = 2 * paragraphs - 1; index <= 2 * paragraphs; ++index) {
            REQUIRE(xuiWidgetGetAccessibleNode(view, index, &node) == XUI_OK);
            check((node.iState & XUI_ACCESSIBLE_STATE_SELECTED) && node.iTextStart == 0 && node.iTextEnd == 5,
                "gap includes following paragraph and text from offset zero");
        }
    }
    if (paragraphs == 3) {
        /* A move makes snapshot preorder differ from numeric node ID order. */
        xui_document_transaction t;
        REQUIRE(xuiDocumentBeginTransaction(document, NULL, &t) == XUI_OK);
        REQUIRE(xuiDocumentTxnMoveNode(t, last_paragraph, XUI_DOCUMENT_ROOT, 0) == XUI_OK);
        REQUIRE(xuiDocumentTxnCommit(t, NULL) == XUI_OK);
        xuiDocumentTxnRelease(t);
        first.iRevision = first_text.iRevision = xuiDocumentGetRevision(document);
        first.iOffset = 2; first_text.iOffset = 3;
        xui_doc_range_t across = {first, first_text};
        REQUIRE(xuiDocumentViewSetSelection(view, &across) == XUI_OK);
        xui_accessible_node_t node = {.iSize = sizeof(node)};
        REQUIRE(xuiWidgetGetAccessibleNodeCount(view) == 7);
        REQUIRE(xuiWidgetGetAccessibleNode(view, 1, &node) == XUI_OK);
        check(node.iId == last_paragraph && (node.iState & XUI_ACCESSIBLE_STATE_SELECTED) &&
            node.iTextStart == 2 && node.iTextEnd == (int)strlen("one independent visual paragraph"),
            "moved paragraph has partial start and clipped end");
        REQUIRE(xuiWidgetGetAccessibleNode(view, 2, &node) == XUI_OK);
        check(node.iId == last_text && node.iTextStart == 2 &&
            node.iTextEnd == (int)strlen("one independent visual paragraph"), "moved text has clipped end");
        REQUIRE(xuiWidgetGetAccessibleNode(view, 4, &node) == XUI_OK);
        check(node.iId == first_text.iNodeId && node.iTextStart == 0 && node.iTextEnd == 3,
            "following text has clipped start");
        xui_doc_range_t collapsed = {first, first};
        REQUIRE(xuiDocumentViewSetSelection(view, &collapsed) == XUI_OK);
        for (int index = 1; index <= 2; ++index) {
            REQUIRE(xuiWidgetGetAccessibleNode(view, index, &node) == XUI_OK);
            check(!(node.iState & XUI_ACCESSIBLE_STATE_SELECTED) && node.iTextStart == 2 && node.iTextEnd == 2,
                "collapsed caret stays inside moved paragraph and text");
        }
    }
    printf("provider: checks=%lu failures=%lu\n", (unsigned long)checks, (unsigned long)failures);
}

int main(int argc, char** argv)
{
    if (argc == 4 && !strcmp(argv[1], "--client"))
        return (int)run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), atoi(argv[3]));
    int mode = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--large")) mode |= LARGE;
        else if (!strcmp(argv[i], "--descendants")) mode |= DESCENDANTS;
        else if (!strcmp(argv[i], "--provider")) mode |= PROVIDER;
        else if (!strcmp(argv[i], "--projection")) mode |= PROJECTION;
        else REQUIRE(0 && "unknown option");
    }
    REQUIRE((mode & (DESCENDANTS | PROVIDER)) != (DESCENDANTS | PROVIDER));
    REQUIRE(!(mode & PROJECTION) || !(mode & (DESCENDANTS | PROVIDER)));
    int paragraphs = mode & LARGE ? 10000 : mode & PROVIDER ? 3 : 1;
    double started = milliseconds();
    lookup_watchdog watch = {0};
    HANDLE watchdog = NULL;
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
        .lpszClassName = L"XUI.DocumentView.TextEvents"};
    wchar_t desktop_name[64], executable[MAX_PATH], command[MAX_PATH + 80];
    HDESK old_desktop = GetThreadDesktop(GetCurrentThreadId());
    REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-DocViewText-%lu", GetCurrentProcessId()) > 0);
    HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desktop && SetThreadDesktop(desktop));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    REQUIRE(RegisterClassW(&wc));
    HWND window = CreateWindowW(wc.lpszClassName, L"DocumentView Win32 text events",
        WS_OVERLAPPEDWINDOW, 0, 0, 760, 460, NULL, NULL, wc.hInstance, NULL);
    RECT bounds;
    REQUIRE(window && GetClientRect(window, &bounds));
    xui_test_proxy_state_t proxy;
    xui_font font;
    xui_widget root, view;
    xui_document_transaction t;
    xuiTestProxyInit(&proxy);
    REQUIRE(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
    REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK &&
        xuiSetViewportSize(context, bounds.right, bounds.bottom) == XUI_OK);
    REQUIRE(xuiDocumentCreate(NULL, &document) == XUI_OK && xuiDocumentBeginTransaction(document, NULL, &t) == XUI_OK);
    uint64_t paragraph = insert(t, XUI_DOCUMENT_ROOT, XUI_DOC_PARAGRAPH, NULL);
    uint64_t node = insert(t, paragraph, XUI_DOC_TEXT, "alpha beta \xce\xa9 omega");
    uint64_t last_text = node;
    for (int i = 1; i < paragraphs; ++i) {
        paragraph = insert(t, XUI_DOCUMENT_ROOT, XUI_DOC_PARAGRAPH, NULL);
        last_text = insert(t, paragraph, XUI_DOC_TEXT, "one independent visual paragraph");
    }
    REQUIRE(xuiDocumentTxnCommit(t, NULL) == XUI_OK);
    xuiDocumentTxnRelease(t);
    xui_doc_position_t start = {.iSize = sizeof(start), .iKind = XUI_DOC_POSITION_TEXT,
        .iDocumentId = xuiDocumentGetIdentity(document), .iRevision = xuiDocumentGetRevision(document),
        .iNodeId = node, .iOffset = 0};
    other_range = (xui_doc_range_t){start, start};
    other_range.tCaret.iOffset = 5;
    xui_doc_view_desc_t desc = {.iSize = sizeof(desc), .pDocument = document};
    REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
    REQUIRE(xuiWidgetSetAccessibleName(root, "Audit document siblings") == XUI_OK);
    REQUIRE(xuiDocumentViewCreate(context, &desc, &view) == XUI_OK &&
        xuiDocumentViewCreate(context, &desc, &other) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(root, view) == XUI_OK && xuiWidgetAddChild(root, other) == XUI_OK);
    REQUIRE(xuiWidgetSetAccessibleName(view, "Audit standalone document") == XUI_OK &&
        xuiWidgetSetAccessibleName(other, "Audit independent document") == XUI_OK);
    REQUIRE(xuiWidgetSetRect(view, (xui_rect_t){10, 10, 340, 380}) == XUI_OK &&
        xuiWidgetSetRect(other, (xui_rect_t){365, 10, 340, 380}) == XUI_OK);
    REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
    printf("setup: paragraphs=%d ms=%.3f\n", paragraphs, milliseconds() - started);
    fflush(stdout);
    if (mode & PROJECTION) {
        run_projection(view, start, last_text, paragraphs);
        goto cleanup;
    }
    if (mode & PROVIDER) {
        run_provider(view, &proxy, start, paragraph, last_text, paragraphs);
        goto cleanup;
    }
    REQUIRE(xuiInternalNativeAccessibilityBind(context, window,
        (xui_rect_t){0, 0, bounds.right, bounds.bottom}) == XUI_OK);
    ShowWindow(window, SW_SHOWNOACTIVATE);

    DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
    REQUIRE(length > 0 && length < COUNT(executable));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu %d", executable,
        (unsigned long long)(UINT_PTR)window, mode) > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
    PROCESS_INFORMATION child;
    REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    if (mode & DESCENDANTS) {
        watch.child = child.hProcess;
        watch.finished = CreateEventW(NULL, TRUE, FALSE, NULL);
        REQUIRE(watch.finished);
        watchdog = CreateThread(NULL, 0, bound_lookup, &watch, 0, NULL);
        REQUIRE(watchdog);
    }
    ULONGLONG began = GetTickCount64();
    DWORD wait, result;
    while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
        REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
        if (GetTickCount64() - began >= 45000) {
            (void)TerminateProcess(child.hProcess, 2);
            REQUIRE(0 && "remote UIA client timed out");
        }
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    REQUIRE(GetExitCodeProcess(child.hProcess, &result));
    failures = result;
    if (mode & DESCENDANTS) {
        printf("native: client exit=%lu, starting cleanup\n", (unsigned long)result);
        fflush(stdout);
    } else CloseHandle(child.hProcess);
cleanup:
    xuiDestroy(context);
    xuiDocumentRelease(document);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    SetThreadDesktop(old_desktop);
    CloseDesktop(desktop);
    if (watchdog) {
        SetEvent(watch.finished);
        WaitForSingleObject(watchdog, INFINITE);
        CloseHandle(watchdog);
        CloseHandle(watch.finished);
        CloseHandle(watch.child);
    }
    return (int)failures;
}
