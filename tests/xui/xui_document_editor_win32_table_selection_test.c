#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "xui_document_ui.h"
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(e) do { if (!(e)) { \
    fprintf(stderr, "table selection setup line %d: %s\n", __LINE__, #e); ExitProcess(2); \
} } while (0)
#define HR(e) do { HRESULT hr_ = (e); if (FAILED(hr_)) { \
    fprintf(stderr, "table selection HRESULT line %d: %08lx (%s)\n", \
        __LINE__, (unsigned long)hr_, #e); ExitProcess(2); \
} } while (0)
#define CHECK(e) do { ++checks; if (!(e)) { ++failures; \
    fprintf(stderr, "%s line %d: %s\n", stage, __LINE__, #e); \
} } while (0)

enum { STEP = WM_APP + 1, REVISION, SEMANTIC_COUNT };
enum { PUMP, RECTANGLE, SWITCH_TABLE, MOVE_EDITOR, WIDTH, MERGE, UNDO, REDO,
    INNER_RECTANGLE, ADD_UNRELATED_BLOCKS };
enum { UNRELATED_BLOCKS = 512, SELECTION_CALLS = 8 };
static xui_context context;
static xui_widget editor;
static xui_document document;
static xui_doc_node_id ids[2], inner_id;
static unsigned checks, failures;
static const char* stage;

static void add_unrelated_blocks(void)
{
    static const char text[] = "Unrelated quoted text must not be projected by a grid selection query.";
    const xui_doc_node_desc_t quote = {.iSize = sizeof(quote), .iKind = XUI_DOC_QUOTE};
    const xui_doc_node_desc_t paragraph = {.iSize = sizeof(paragraph), .iKind = XUI_DOC_PARAGRAPH};
    const xui_doc_node_desc_t run = {.iSize = sizeof(run), .iKind = XUI_DOC_TEXT,
        .sText = text, .iTextBytes = sizeof(text) - 1};
    xui_document_transaction txn;
    REQUIRE(xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    for (unsigned i = 0; i < UNRELATED_BLOCKS; ++i) {
        xui_doc_node_id block, line, leaf;
        REQUIRE(xuiDocumentTxnInsertNode(txn, XUI_DOCUMENT_ROOT, i + COUNT(ids), &quote, &block) == XUI_OK);
        REQUIRE(xuiDocumentTxnInsertNode(txn, block, 0, &paragraph, &line) == XUI_OK);
        REQUIRE(xuiDocumentTxnInsertNode(txn, line, 0, &run, &leaf) == XUI_OK);
    }
    REQUIRE(xuiDocumentTxnCommit(txn, NULL) == XUI_OK);
    xuiDocumentTxnRelease(txn);
}

static LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == REVISION) return (LRESULT)xuiDocumentGetRevision(document);
    if (msg == SEMANTIC_COUNT) return xuiWidgetGetAccessibleNodeCount(editor);
    if (msg != STEP) return DefWindowProcW(window, msg, wp, lp);
    switch (wp) {
    case PUMP: break;
    case RECTANGLE:
    case SWITCH_TABLE:
    case INNER_RECTANGLE: {
        xui_doc_table_selection_t rect = {.iSize = sizeof(rect),
            .iTableId = wp == INNER_RECTANGLE ? inner_id : ids[wp == SWITCH_TABLE],
            .iRows = 2, .iColumns = 2};
        REQUIRE(xuiDocumentViewSetTableSelection(editor, &rect) == XUI_OK);
        break;
    }
    case MOVE_EDITOR:
        REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){35, 30, 590, 380}) == XUI_OK);
        break;
    case WIDTH:
        REQUIRE(xuiDocumentEditorSetTableColumnWidth(editor, ids[1], 0, 150) == XUI_OK);
        break;
    case MERGE: REQUIRE(xuiDocumentEditorExecute(editor, XUI_DOC_EDIT_TABLE_MERGE_CELLS) == XUI_OK); break;
    case UNDO: REQUIRE(xuiDocumentEditorExecute(editor, XUI_DOC_EDIT_UNDO) == XUI_OK); break;
    case REDO: REQUIRE(xuiDocumentEditorExecute(editor, XUI_DOC_EDIT_REDO) == XUI_OK); break;
    case ADD_UNRELATED_BLOCKS: add_unrelated_blocks(); break;
    default: return 0;
    }
    REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
    return 1;
}

typedef struct {
    IUIAutomationEventHandler iface;
    IUIAutomation* client;
    IUIAutomationElement* editor;
    LONG refs, matched, wrong;
} sink_t;

static ULONG STDMETHODCALLTYPE sink_addref(IUIAutomationEventHandler* p)
{ return (ULONG)InterlockedIncrement(&((sink_t*)p)->refs); }
static ULONG STDMETHODCALLTYPE sink_release(IUIAutomationEventHandler* p)
{ return (ULONG)InterlockedDecrement(&((sink_t*)p)->refs); }
static HRESULT STDMETHODCALLTYPE sink_query(IUIAutomationEventHandler* p, REFIID iid, void** out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationEventHandler))
        return E_NOINTERFACE;
    *out = p;
    sink_addref(p);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE sink_event(IUIAutomationEventHandler* p, IUIAutomationElement* sender, EVENTID id)
{
    sink_t* sink = (sink_t*)p;
    BOOL same = FALSE;
    if (id == UIA_Text_TextSelectionChangedEventId && sender &&
        SUCCEEDED(IUIAutomation_CompareElements(sink->client, sink->editor, sender, &same)) && same)
        InterlockedIncrement(&sink->matched);
    else InterlockedIncrement(&sink->wrong);
    return S_OK;
}
static IUIAutomationEventHandlerVtbl sink_vtbl = {sink_query, sink_addref, sink_release, sink_event};
static sink_t sink = {{&sink_vtbl}, NULL, NULL, 1, 0, 0};
static LONG event_count(LONG volatile* count)
{ return InterlockedCompareExchange(count, 0, 0); }

static void expect_event(LONG before, int delta)
{
    ULONGLONG start = GetTickCount64();
    while (event_count(&sink.matched) < before + delta && GetTickCount64() - start < 1500)
        Sleep(10);
    Sleep(150);
    LONG observed = event_count(&sink.matched) - before;
    printf("%s: editor TextSelectionChanged delta=%ld (expected %d)\n", stage, observed, delta);
    CHECK(observed == delta);
}

typedef struct {
    IUIAutomationElement* element;
    IUIAutomationGridPattern* grid;
    IUIAutomationSelectionPattern* selection;
} remote_table;

static int same_element(IUIAutomationElement* a, IUIAutomationElement* b)
{
    BOOL same = FALSE;
    if (a && b) HR(IUIAutomation_CompareElements(sink.client, a, b, &same));
    return same != FALSE;
}

static IUIAutomationElement* cell_at(const remote_table* table, int row, int column)
{
    IUIAutomationElement* cell = NULL;
    HR(IUIAutomationGridPattern_GetItem(table->grid, row, column, &cell));
    REQUIRE(cell);
    return cell;
}

static IUIAutomationSelectionItemPattern* selection_item(IUIAutomationElement* cell)
{
    IUIAutomationSelectionItemPattern* item = NULL;
    HR(IUIAutomationElement_GetCurrentPattern(cell, UIA_SelectionItemPatternId, (IUnknown**)&item));
    REQUIRE(item);
    return item;
}

static void check_cell_owner(const remote_table* table, IUIAutomationElement* cell)
{
    IUIAutomationElement *container = NULL, *grid = NULL;
    IUIAutomationSelectionItemPattern* item = selection_item(cell);
    IUIAutomationGridItemPattern* coordinates = NULL;
    HR(IUIAutomationElement_GetCurrentPattern(cell, UIA_GridItemPatternId, (IUnknown**)&coordinates));
    REQUIRE(coordinates);
    HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(item, &container));
    HR(IUIAutomationGridItemPattern_get_CurrentContainingGrid(coordinates, &grid));
    CHECK(same_element(grid, table->element));
    CHECK(same_element(container, table->element));
    if (grid) IUIAutomationElement_Release(grid);
    if (container) IUIAutomationElement_Release(container);
    IUIAutomationGridItemPattern_Release(coordinates);
    IUIAutomationSelectionItemPattern_Release(item);
}

static void check_selection(const remote_table* table, unsigned mask)
{
    IUIAutomationElementArray* selected = NULL;
    unsigned actual = 0;
    int length = 0, expected = 0, previous = -1;
    HR(IUIAutomationSelectionPattern_GetCurrentSelection(table->selection, &selected));
    if (selected) HR(IUIAutomationElementArray_get_Length(selected, &length));
    for (int i = 0; i < 4; ++i) expected += !!(mask & (1u << i));
    for (int i = 0; i < length; ++i) {
        IUIAutomationElement *cell = NULL, *grid = NULL;
        IUIAutomationGridItemPattern* coordinates = NULL;
        int row = -1, column = -1;
        HR(IUIAutomationElementArray_GetElement(selected, i, &cell));
        HR(IUIAutomationElement_GetCurrentPattern(cell, UIA_GridItemPatternId, (IUnknown**)&coordinates));
        if (coordinates) {
            HR(IUIAutomationGridItemPattern_get_CurrentContainingGrid(coordinates, &grid));
            HR(IUIAutomationGridItemPattern_get_CurrentRow(coordinates, &row));
            HR(IUIAutomationGridItemPattern_get_CurrentColumn(coordinates, &column));
            IUIAutomationGridItemPattern_Release(coordinates);
        }
        if (same_element(grid, table->element) && row >= 0 && row < 2 && column >= 0 && column < 2) {
            IUIAutomationElement* from_grid = cell_at(table, row, column);
            int position = row * 2 + column;
            CHECK(same_element(cell, from_grid) && position > previous);
            IUIAutomationElement_Release(from_grid);
            previous = position;
            actual |= 1u << position;
        }
        if (grid) IUIAutomationElement_Release(grid);
        IUIAutomationElement_Release(cell);
    }
    if (length != expected || actual != mask)
        fprintf(stderr, "%s: selection length=%d mask=%x, expected length=%d mask=%x\n",
            stage, length, actual, expected, mask);
    CHECK(length == expected && actual == mask);
    if (selected) IUIAutomationElementArray_Release(selected);
}

static int compare_cycles(const void* a, const void* b)
{
    ULONG64 left = *(const ULONG64*)a, right = *(const ULONG64*)b;
    return left < right ? -1 : left > right;
}

static ULONG64 selection_cycles(HANDLE thread, const remote_table* table, int expected)
{
    ULONG64 samples[3], start, finish;
    /* Count CPU work on the provider thread, excluding the client and scheduler. */
    for (size_t sample = 0; sample < COUNT(samples); ++sample) {
        REQUIRE(QueryThreadCycleTime(thread, &start));
        for (int i = 0; i < SELECTION_CALLS; ++i) {
            IUIAutomationElementArray* selected = NULL;
            int length = 0;
            HR(IUIAutomationSelectionPattern_GetCurrentSelection(table->selection, &selected));
            if (selected) {
                HR(IUIAutomationElementArray_get_Length(selected, &length));
                IUIAutomationElementArray_Release(selected);
            }
            REQUIRE(length == expected);
        }
        REQUIRE(QueryThreadCycleTime(thread, &finish));
        samples[sample] = finish - start;
    }
    qsort(samples, COUNT(samples), sizeof(samples[0]), compare_cycles);
    return samples[COUNT(samples) / 2];
}

static void check_nested_selection(HWND window, const remote_table* outer, IUIAutomationElement* outer_cell)
{
    remote_table inner = {0};
    IUIAutomationCondition* condition = NULL;
    VARIANT role = {.vt = VT_I4, .lVal = UIA_TableControlTypeId};
    HR(IUIAutomation_CreatePropertyCondition(sink.client, UIA_ControlTypePropertyId, role, &condition));
    HR(IUIAutomationElement_FindFirst(outer_cell, TreeScope_Children, condition, &inner.element));
    IUIAutomationCondition_Release(condition);
    REQUIRE(inner.element);
    HR(IUIAutomationElement_GetCurrentPattern(inner.element, UIA_GridPatternId, (IUnknown**)&inner.grid));
    HR(IUIAutomationElement_GetCurrentPattern(inner.element, UIA_SelectionPatternId, (IUnknown**)&inner.selection));
    REQUIRE(inner.grid && inner.selection);
    stage = "outer rectangle excludes inner table";
    REQUIRE(SendMessageW(window, STEP, RECTANGLE, 0) == 1);
    check_selection(outer, 15);
    check_selection(&inner, 0);

    stage = "select inner span by covered coordinate";
    IUIAutomationElement* anchor = cell_at(&inner, 0, 0);
    IUIAutomationElement* covered = cell_at(&inner, 1, 0);
    CHECK(same_element(anchor, covered));
    check_cell_owner(&inner, covered);
    IUIAutomationSelectionItemPattern* item = selection_item(covered);
    HR(IUIAutomationSelectionItemPattern_Select(item));
    check_selection(&inner, 1);
    check_selection(outer, 0);
    IUIAutomationSelectionItemPattern_Release(item);
    IUIAutomationElement_Release(covered);
    IUIAutomationElement_Release(anchor);

    stage = "select below an earlier row span";
    IUIAutomationElement* lower_right = cell_at(&inner, 1, 1);
    item = selection_item(lower_right);
    HR(IUIAutomationSelectionItemPattern_Select(item));
    check_selection(&inner, 8);
    check_selection(outer, 0);
    IUIAutomationSelectionItemPattern_Release(item);
    IUIAutomationElement_Release(lower_right);

    stage = "nested GetSelection cost";
    HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetWindowThreadProcessId(window, NULL));
    REQUIRE(thread);
    REQUIRE(SendMessageW(window, STEP, INNER_RECTANGLE, 0) == 1);
    LRESULT sparse = SendMessageW(window, SEMANTIC_COUNT, 0, 0);
    check_selection(&inner, 11);
    check_selection(outer, 0);
    ULONG64 sparse_selected = selection_cycles(thread, &inner, 3);
    ULONG64 sparse_empty = selection_cycles(thread, outer, 0);
    REQUIRE(SendMessageW(window, STEP, ADD_UNRELATED_BLOCKS, 0) == 1);
    REQUIRE(SendMessageW(window, STEP, INNER_RECTANGLE, 0) == 1);
    LRESULT dense = SendMessageW(window, SEMANTIC_COUNT, 0, 0);
    CHECK(sparse > 0 && dense - sparse == UNRELATED_BLOCKS * 3);
    check_selection(&inner, 11);
    check_selection(outer, 0);
    ULONG64 dense_selected = selection_cycles(thread, &inner, 3);
    ULONG64 dense_empty = selection_cycles(thread, outer, 0);
    CloseHandle(thread);
    printf("Nested GetSelection, %lld -> %lld nodes, median cycles per %d calls: "
        "selected %llu -> %llu; empty %llu -> %llu\n", (long long)sparse, (long long)dense,
        SELECTION_CALLS, (unsigned long long)sparse_selected, (unsigned long long)dense_selected,
        (unsigned long long)sparse_empty, (unsigned long long)dense_empty);
    CHECK(dense_selected <= sparse_selected * 8 + 1000000);
    CHECK(dense_empty <= sparse_empty * 8 + 1000000);
    IUIAutomationSelectionPattern_Release(inner.selection);
    IUIAutomationGridPattern_Release(inner.grid);
    IUIAutomationElement_Release(inner.element);
}

static DWORD run_client(HWND window)
{
    IUIAutomationElement *host = NULL, *cell[2];
    IUIAutomationElementArray* tables = NULL;
    IUIAutomationCondition* condition = NULL;
    remote_table table[2] = {0};
    DWORD host_pid = 0;
    int count = 0;
    REQUIRE(GetWindowThreadProcessId(window, &host_pid) && host_pid != GetCurrentProcessId());
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER,
        &IID_IUIAutomation, (void**)&sink.client));
    HR(IUIAutomation_ElementFromHandle(sink.client, window, &host));
    REQUIRE(host);
    VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"Table selection editor")};
    REQUIRE(name.bstrVal);
    HR(IUIAutomation_CreatePropertyCondition(sink.client, UIA_NamePropertyId, name, &condition));
    VariantClear(&name);
    HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &sink.editor));
    IUIAutomationCondition_Release(condition);
    REQUIRE(sink.editor);
    VARIANT role = {.vt = VT_I4, .lVal = UIA_TableControlTypeId};
    HR(IUIAutomation_CreatePropertyCondition(sink.client, UIA_ControlTypePropertyId, role, &condition));
    HR(IUIAutomationElement_FindAll(sink.editor, TreeScope_Children, condition, &tables));
    IUIAutomationCondition_Release(condition);
    REQUIRE(tables);
    HR(IUIAutomationElementArray_get_Length(tables, &count));
    REQUIRE(count == 2);
    stage = "initial";
    for (int i = 0; i < 2; ++i) {
        HR(IUIAutomationElementArray_GetElement(tables, i, &table[i].element));
        HR(IUIAutomationElement_GetCurrentPattern(table[i].element, UIA_GridPatternId, (IUnknown**)&table[i].grid));
        HR(IUIAutomationElement_GetCurrentPattern(table[i].element, UIA_SelectionPatternId,
            (IUnknown**)&table[i].selection));
        REQUIRE(table[i].grid && table[i].selection);
        cell[i] = cell_at(&table[i], 0, 0);
        check_cell_owner(&table[i], cell[i]);
        check_selection(&table[i], 0);
    }
    CHECK(!same_element(cell[0], cell[1]));
    IUIAutomationElementArray_Release(tables);

    HR(IUIAutomation_AddAutomationEventHandler(sink.client, UIA_Text_TextSelectionChangedEventId,
        sink.editor, TreeScope_Element, NULL, &sink.iface));
    stage = "native single cell select";
    IUIAutomationSelectionItemPattern* item = selection_item(cell[0]);
    LRESULT revision = SendMessageW(window, REVISION, 0, 0);
    LONG before = event_count(&sink.matched);
    HR(IUIAutomationSelectionItemPattern_Select(item));
    REQUIRE(SendMessageW(window, STEP, PUMP, 0) == 1);
    expect_event(before, 1);
    CHECK(SendMessageW(window, REVISION, 0, 0) == revision);
    check_selection(&table[0], 1);
    check_selection(&table[1], 0);
    IUIAutomationSelectionItemPattern_Release(item);

    const struct {
        const char* name;
        unsigned command, first, second;
        int event, edit, merged, wide;
    } steps[] = {
        {"select rectangle", RECTANGLE, 15, 0, 1, 0, 0, 0},
        {"switch tables", SWITCH_TABLE, 0, 15, 1, 0, 0, 0},
        {"move editor", MOVE_EDITOR, 0, 15, 0, 0, 0, 0},
        {"set column width", WIDTH, 0, 15, -1, 1, 0, 1},
        {"undo width", UNDO, 0, 15, -1, 1, 0, 0},
        {"redo width", REDO, 0, 15, -1, 1, 0, 1},
        {"merge cells", MERGE, 0, 0, 1, 1, 1, 1},
        {"undo merge", UNDO, 0, 15, 1, 1, 0, 1},
        {"redo merge", REDO, 0, 0, 1, 1, 1, 1},
    };
    RECT bounds, original_cell;
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(table[1].element, &bounds));
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(cell[1], &original_cell));
    REQUIRE(bounds.right > bounds.left);
    IUIAutomationElement* old_corner = cell_at(&table[1], 1, 1);
    for (size_t i = 0; i < COUNT(steps); ++i) {
        stage = steps[i].name;
        revision = SendMessageW(window, REVISION, 0, 0);
        before = event_count(&sink.matched);
        REQUIRE(SendMessageW(window, STEP, steps[i].command, 0) == 1);
        LRESULT after = SendMessageW(window, REVISION, 0, 0);
        CHECK(steps[i].edit ? after > revision : after == revision);
        if (steps[i].event >= 0) expect_event(before, steps[i].event);
        check_selection(&table[0], steps[i].first);
        check_selection(&table[1], steps[i].second);
        if (steps[i].command == MOVE_EDITOR) {
            RECT moved;
            HR(IUIAutomationElement_get_CurrentBoundingRectangle(table[1].element, &moved));
            CHECK(moved.left > bounds.left && moved.top > bounds.top);
        }
        IUIAutomationElement *current = cell_at(&table[1], 0, 0), *last = cell_at(&table[1], 1, 1);
        BOOL selected = FALSE;
        if (steps[i].merged) {
            BSTR name = NULL;
            CHECK(same_element(current, last));
            CHECK(IUIAutomationElement_get_CurrentName(old_corner, &name) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
            SysFreeString(name);
        } else {
            RECT size;
            CHECK(same_element(cell[1], current));
            CHECK(!same_element(current, last));
            IUIAutomationSelectionItemPattern* last_item = selection_item(last);
            HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(last_item, &selected));
            CHECK(!!selected == !!steps[i].second);
            IUIAutomationSelectionItemPattern_Release(last_item);
            HR(IUIAutomationElement_get_CurrentBoundingRectangle(current, &size));
            int delta = size.right - size.left - (original_cell.right - original_cell.left);
            CHECK(steps[i].wide ? delta > 40 : abs(delta) <= 1);
        }
        IUIAutomationElement_Release(last);
        IUIAutomationElement_Release(current);
    }
    IUIAutomationElement_Release(old_corner);
    stage = "notifications";
    CHECK(event_count(&sink.wrong) == 0);
    HR(IUIAutomation_RemoveAutomationEventHandler(sink.client, UIA_Text_TextSelectionChangedEventId,
        sink.editor, &sink.iface));
    check_nested_selection(window, &table[0], cell[0]);
    for (int i = 0; i < 2; ++i) {
        IUIAutomationElement_Release(cell[i]);
        IUIAutomationSelectionPattern_Release(table[i].selection);
        IUIAutomationGridPattern_Release(table[i].grid);
        IUIAutomationElement_Release(table[i].element);
    }
    IUIAutomationElement_Release(sink.editor);
    IUIAutomationElement_Release(host);
    IUIAutomation_Release(sink.client);
    CoUninitialize();
    printf("DocumentEditor remote table selection: %u/%u checks passed\n", checks - failures, checks);
    return failures != 0;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 2) return (int)run_client((HWND)(UINT_PTR)strtoull(argv[1], NULL, 10));
    REQUIRE(argc == 1);
    wchar_t desktop_name[64], exe[MAX_PATH], command[MAX_PATH + 64];
    REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-DocTable-%lu", GetCurrentProcessId()) > 0);
    HDESK previous = GetThreadDesktop(GetCurrentThreadId());
    HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desktop && SetThreadDesktop(desktop));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
        .lpszClassName = L"XUI.DocumentEditor.TableSelection"};
    REQUIRE(RegisterClassW(&wc));
    HWND window = CreateWindowW(wc.lpszClassName, L"DocumentEditor table selection", WS_OVERLAPPEDWINDOW,
        0, 0, 720, 490, NULL, NULL, wc.hInstance, NULL);
    RECT bounds;
    REQUIRE(window && GetClientRect(window, &bounds));
    xui_test_proxy_state_t proxy;
    xui_font font;
    xuiTestProxyInit(&proxy);
    REQUIRE(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
    REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK &&
        xuiSetViewportSize(context, bounds.right, bounds.bottom) == XUI_OK);
    xui_document_transaction txn;
    REQUIRE(xuiDocumentCreate(NULL, &document) == XUI_OK &&
        xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    for (unsigned i = 0; i < COUNT(ids); ++i) {
        REQUIRE(xuiDocumentTxnInsertTable(txn, XUI_DOCUMENT_ROOT, i, 2, 2, 0, &ids[i]) == XUI_OK);
        REQUIRE(xuiDocumentTxnSetTableColumnWidth(txn, ids[i], 0, 90) == XUI_OK);
        REQUIRE(xuiDocumentTxnSetTableColumnWidth(txn, ids[i], 1, 90) == XUI_OK);
    }
    REQUIRE(xuiDocumentTxnCommit(txn, NULL) == XUI_OK);
    xuiDocumentTxnRelease(txn);
    xui_document_snapshot snapshot;
    xui_doc_node_id row, cell, merged;
    REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotGetChild(snapshot, ids[0], 0, &row) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotGetChild(snapshot, row, 0, &cell) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    REQUIRE(xuiDocumentBeginTransaction(document, NULL, &txn) == XUI_OK);
    REQUIRE(xuiDocumentTxnInsertTable(txn, cell, 0, 2, 2, 0, &inner_id) == XUI_OK);
    REQUIRE(xuiDocumentTxnMergeCells(txn, inner_id, 0, 0, 2, 1, &merged) == XUI_OK);
    REQUIRE(xuiDocumentTxnCommit(txn, NULL) == XUI_OK);
    xuiDocumentTxnRelease(txn);
    REQUIRE(xuiDocumentClearHistory(document) == XUI_OK);
    xui_doc_editor_desc_t desc = {.iSize = sizeof(desc),
        .tView = {.iSize = sizeof(desc.tView), .pDocument = document}};
    xui_widget root;
    REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
    REQUIRE(xuiDocumentEditorCreate(context, &desc, &editor) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(root, editor) == XUI_OK &&
        xuiWidgetSetAccessibleName(editor, "Table selection editor") == XUI_OK &&
        xuiWidgetSetRect(editor, (xui_rect_t){10, 10, 590, 380}) == XUI_OK);
    REQUIRE(SendMessageW(window, STEP, PUMP, 0) == 1);
    REQUIRE(xuiInternalNativeAccessibilityBind(context, window,
        (xui_rect_t){0, 0, bounds.right, bounds.bottom}) == XUI_OK);
    ShowWindow(window, SW_SHOWNOACTIVATE);
    DWORD length = GetModuleFileNameW(NULL, exe, COUNT(exe));
    REQUIRE(length && length < COUNT(exe));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" %llu", exe,
        (unsigned long long)(UINT_PTR)window) > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
    PROCESS_INFORMATION child;
    REQUIRE(CreateProcessW(exe, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    DWORD wait, result;
    ULONGLONG start = GetTickCount64();
    while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
        REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
        if (GetTickCount64() - start >= 25000) {
            TerminateProcess(child.hProcess, 2);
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
    /* COM can retain thread windows until process exit after UIA actions. */
    if (SetThreadDesktop(previous)) CloseDesktop(desktop);
    return (int)result;
}
