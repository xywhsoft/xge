#include "xui_config.h"
#if !defined(_WIN32) || !XUI_ENABLE_DOCUMENT_VIEW
int main(void) { return 0; }
#else
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xui_document_ui.h"
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(e) do { if (!(e)) { fprintf(stderr, "%d: %s\n", __LINE__, #e); exit(1); } } while (0)
#define HR(e) do { HRESULT hr_ = (e); if (FAILED(hr_)) { \
    fprintf(stderr, "%d: %s: 0x%08lx\n", __LINE__, #e, (unsigned long)hr_); exit(1); } } while (0)

enum { VIEW, EDITOR, SOURCE };
enum { MOVE_DELETE = WM_APP + 1, SET_MODE, INSTALL_CUSTOM, FILTER_CUSTOM, CUSTOM_READS };
static xui_document document;
static xui_widget view;
static uint64_t moved_id, deleted_id;
static int blocks, custom_mutated, custom_reads;

static uint64_t insert(xui_document_transaction t, uint64_t parent, uint32_t kind, const char* text)
{
    xui_doc_node_desc_t desc = {.iSize = sizeof(desc), .iKind = kind, .sText = text,
        .iTextBytes = text ? strlen(text) : 0};
    uint64_t id = 0;
    REQUIRE(xuiDocumentTxnInsertNode(t, parent, XUI_DOCUMENT_APPEND, &desc, &id) == XUI_OK);
    return id;
}

static int custom_count(xui_widget widget, void* user)
{
    (void)widget; (void)user;
    return custom_mutated ? 3 : 4;
}

static int custom_get(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
    static const char* const names[] = {"Document ID fixture", "Custom A", "Custom B", "Custom C"};
    static const int filtered[] = {0, 3, 1};
    ++custom_reads;
    if (index < 0 || index >= custom_count(widget, user)) return XUI_ERROR_NOT_FOUND;
    int item = custom_mutated ? filtered[index] : index;
    node->iId = item ? UINT64_C(0xf000000000000000) + item : XUI_DOCUMENT_ROOT;
    node->iParentId = item ? XUI_DOCUMENT_ROOT : 0;
    node->iRole = item ? XUI_ACCESSIBLE_ROLE_TEXT : XUI_ACCESSIBLE_ROLE_DOCUMENT;
    node->sName = names[item];
    node->tBounds = (xui_rect_t){0, 0, 100, 100};
    return XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case MOVE_DELETE: {
        xui_document_transaction t;
        REQUIRE(xuiDocumentBeginTransaction(document, NULL, &t) == XUI_OK);
        REQUIRE(xuiDocumentTxnDeleteNode(t, deleted_id) == XUI_OK);
        REQUIRE(xuiDocumentTxnMoveNode(t, moved_id, XUI_DOCUMENT_ROOT, XUI_DOCUMENT_APPEND) == XUI_OK);
        REQUIRE(xuiDocumentTxnCommit(t, NULL) == XUI_OK);
        xuiDocumentTxnRelease(t);
        /* Warm only the snapshot order index, leaving the UIA elements' old hints intact. */
        REQUIRE(xuiWidgetGetAccessibleNodeCount(view) == 2 * (blocks - 1) + 1);
        return 1;
    }
    case SET_MODE:
        REQUIRE(xuiDocumentViewSetMode(view, (uint32_t)wp) == XUI_OK);
        REQUIRE(xuiWidgetGetAccessibleNodeCount(view) == (wp == XUI_DOC_VISUAL ? 7 : 1));
        return 1;
    case INSTALL_CUSTOM:
        REQUIRE(xuiWidgetSetAccessibilityProvider(view, custom_count, custom_get, NULL,
            xuiWidgetGetTypeData(view)) == XUI_OK);
        return 1;
    case FILTER_CUSTOM:
        custom_mutated = 1;
        custom_reads = 0;
        return 1;
    case CUSTOM_READS:
        return custom_reads;
    default:
        return DefWindowProcW(window, msg, wp, lp);
    }
}

static double wall_ms(void)
{
    LARGE_INTEGER ticks, frequency;
    REQUIRE(QueryPerformanceCounter(&ticks) && QueryPerformanceFrequency(&frequency));
    return 1000.0 * (double)ticks.QuadPart / (double)frequency.QuadPart;
}

static void expect_name(IUIAutomationElement* element, const wchar_t* expected)
{
    BSTR name = NULL;
    REQUIRE(element);
    HR(IUIAutomationElement_get_CurrentName(element, &name));
    REQUIRE(name && !wcscmp(name, expected));
    SysFreeString(name);
}

static void expect_missing(IUIAutomationElement* element)
{
    BSTR name = NULL;
    HRESULT result = IUIAutomationElement_get_CurrentName(element, &name);
    SysFreeString(name);
    REQUIRE(result == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
}

static void expect_same(IUIAutomation* ui, IUIAutomationElement* expected, IUIAutomationElement* actual)
{
    BOOL same = FALSE;
    REQUIRE(expected && actual);
    HR(IUIAutomation_CompareElements(ui, expected, actual, &same));
    REQUIRE(same);
    IUIAutomationElement_Release(actual);
}

static IUIAutomationElement* find_document(IUIAutomation* ui, IUIAutomationElement* host)
{
    VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"Document ID fixture")};
    IUIAutomationCondition* filter = NULL;
    IUIAutomationElement* tree = NULL;
    REQUIRE(name.bstrVal);
    HR(IUIAutomation_CreatePropertyCondition(ui, UIA_NamePropertyId, name, &filter));
    HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, filter, &tree));
    IUIAutomationCondition_Release(filter);
    VariantClear(&name);
    REQUIRE(tree);
    return tree;
}

static void report(HANDLE provider, const char* label, double wall, ULONG64 cycles, int calls)
{
    ULONG64 end;
    double elapsed = wall_ms() - wall;
    REQUIRE(QueryProcessCycleTime(provider, &end));
    printf("%s: calls=%d wall_ms=%.3f provider_cycles=%llu\n", label, calls, elapsed,
        (unsigned long long)(end - cycles));
}

static void verify_move_delete(HWND window, HANDLE provider, IUIAutomation* ui,
    IUIAutomationTreeWalker* walker, IUIAutomationElement* tree)
{
    IUIAutomationElement *moved = NULL, *deleted = NULL, *next = NULL, *edge = NULL;
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &moved));
    expect_name(moved, L"Moved identity");
    HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, moved, &deleted));
    expect_name(deleted, L"Deleted identity");
    HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, deleted, &next));
    expect_name(next, L"New first");
    REQUIRE(SendMessageW(window, MOVE_DELETE, 0, 0) == 1);

    /* No navigation between the mutation and these single retained-ID property calls. */
    ULONG64 cycles;
    REQUIRE(QueryProcessCycleTime(provider, &cycles));
    double time = wall_ms();
    expect_name(moved, L"Moved identity");
    report(provider, "retained moved", time, cycles, 1);
    REQUIRE(QueryProcessCycleTime(provider, &cycles));
    time = wall_ms();
    expect_missing(deleted);
    report(provider, "retained deleted", time, cycles, 1);
    REQUIRE(QueryProcessCycleTime(provider, &cycles));
    time = wall_ms();
    for (int i = 0; i < 128; ++i) expect_name(moved, L"Moved identity");
    report(provider, "correct hint control", time, cycles, 128);

    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &edge));
    expect_same(ui, next, edge);
    HR(IUIAutomationTreeWalker_GetLastChildElement(walker, tree, &edge));
    expect_same(ui, moved, edge);
    IUIAutomationElement_Release(next);
    IUIAutomationElement_Release(deleted);
    IUIAutomationElement_Release(moved);
}

static void verify_fallback(HWND window, IUIAutomation* ui, IUIAutomationTreeWalker* walker,
    IUIAutomationElement* tree)
{
    IUIAutomationElement *first = NULL, *edge = NULL, *a = NULL, *b = NULL;
    CONTROLTYPEID type;
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &first));
    expect_name(first, L"Alpha");
    const uint32_t modes[] = {XUI_DOC_SOURCE_TEXT, XUI_DOC_LIVE_MARKDOWN};
    for (size_t i = 0; i < COUNT(modes); ++i) {
        REQUIRE(SendMessageW(window, SET_MODE, modes[i], 0) == 1);
        HR(IUIAutomationElement_get_CurrentControlType(tree, &type));
        REQUIRE(type == UIA_EditControlTypeId);
        expect_missing(first);
        HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &edge));
        REQUIRE(!edge);
        REQUIRE(SendMessageW(window, SET_MODE, XUI_DOC_VISUAL, 0) == 1);
        expect_name(first, L"Alpha");
        HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &edge));
        expect_same(ui, first, edge);
    }
    IUIAutomationElement_Release(first);
    REQUIRE(SendMessageW(window, INSTALL_CUSTOM, 0, 0) == 1);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &a));
    expect_name(a, L"Custom A");
    HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, a, &b));
    expect_name(b, L"Custom B");
    REQUIRE(SendMessageW(window, FILTER_CUSTOM, 0, 0) == 1);
    expect_name(a, L"Custom A");
    LRESULT reads = SendMessageW(window, CUSTOM_READS, 0, 0);
    REQUIRE(reads > 1);
    expect_missing(b);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &edge));
    expect_name(edge, L"Custom C");
    IUIAutomationElement_Release(edge);
    HR(IUIAutomationTreeWalker_GetLastChildElement(walker, tree, &edge));
    expect_same(ui, a, edge);
    printf("source/live fallback and custom reorder/filter passed (custom moved get calls=%lld)\n",
        (long long)reads);
    IUIAutomationElement_Release(b);
    IUIAutomationElement_Release(a);
}

static int client_main(HWND window, int mode)
{
    DWORD pid;
    REQUIRE(GetWindowThreadProcessId(window, &pid) && pid != GetCurrentProcessId());
    HANDLE provider = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    REQUIRE(provider);
    IUIAutomation* ui = NULL;
    IUIAutomationTreeWalker* walker = NULL;
    IUIAutomationElement* host = NULL;
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&ui));
    HR(IUIAutomation_get_RawViewWalker(ui, &walker));
    HR(IUIAutomation_ElementFromHandle(ui, window, &host));
    IUIAutomationElement* tree = find_document(ui, host);
    if (mode == SOURCE) verify_fallback(window, ui, walker, tree);
    else verify_move_delete(window, provider, ui, walker, tree);
    IUIAutomationElement_Release(tree);
    IUIAutomationElement_Release(host);
    IUIAutomationTreeWalker_Release(walker);
    IUIAutomation_Release(ui);
    CoUninitialize();
    CloseHandle(provider);
    puts("Document retained ID assertions passed");
    return 0;
}

static void init_document(xui_context context, int mode)
{
    xui_doc_desc_t create = {.iSize = sizeof(create), .iProfile = XUI_DOCUMENT_MARKDOWN};
    REQUIRE(xuiDocumentCreate(mode == SOURCE ? &create : NULL, &document) == XUI_OK);
    if (mode == SOURCE) {
        static const char markdown[] = "Alpha\n\nBravo\n\nCharlie\n";
        REQUIRE(xuiDocumentLoadMarkdown(document, markdown, sizeof(markdown) - 1) == XUI_OK);
    } else {
        xui_document_transaction t;
        REQUIRE(xuiDocumentBeginTransaction(document, NULL, &t) == XUI_OK);
        static const char* const names[] = {"Moved identity", "Deleted identity", "New first"};
        for (int i = 0; i < blocks; ++i) {
            uint64_t id = insert(t, XUI_DOCUMENT_ROOT, XUI_DOC_PARAGRAPH, NULL);
            insert(t, id, XUI_DOC_TEXT, i < (int)COUNT(names) ? names[i] : "Filler");
            if (i == 0) moved_id = id;
            else if (i == 1) deleted_id = id;
        }
        REQUIRE(xuiDocumentTxnCommit(t, NULL) == XUI_OK);
        xuiDocumentTxnRelease(t);
    }
    xui_doc_view_desc_t desc = {.iSize = sizeof(desc), .pDocument = document};
    if (mode == EDITOR) {
        xui_doc_editor_desc_t editor = {.iSize = sizeof(editor), .tView = desc};
        REQUIRE(xuiDocumentEditorCreate(context, &editor, &view) == XUI_OK);
    } else REQUIRE(xuiDocumentViewCreate(context, &desc, &view) == XUI_OK);
    REQUIRE(xuiWidgetSetAccessibleName(view, "Document ID fixture") == XUI_OK);
    REQUIRE(xuiWidgetSetRect(view, (xui_rect_t){0, 0, 300, 380}) == XUI_OK);
}

static DWORD WINAPI time_limit(void* child)
{
    if (WaitForSingleObject(child, 60000) == WAIT_TIMEOUT) {
        fputs("Document UIA client exceeded 60 seconds\n", stderr);
        TerminateProcess(child, 124);
        TerminateProcess(GetCurrentProcess(), 124);
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc == 4 && !strcmp(argv[1], "--client"))
        return client_main((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), atoi(argv[3]));
    int mode = argc == 2 && !strcmp(argv[1], "--source") ? SOURCE :
        argc == 3 && !strcmp(argv[1], "--editor") ? EDITOR : VIEW;
    REQUIRE(argc == 1 || mode != VIEW || (argc == 3 && !strcmp(argv[1], "--view")));
    char* end = NULL;
    long width = argc == 3 ? strtol(argv[2], &end, 10) : 8;
    REQUIRE((!end || !*end) && width >= 3 && width <= 10000);
    blocks = (int)width;
    printf("provider=%s paragraphs=%d\n", mode == SOURCE ? "source/custom" :
        mode == EDITOR ? "editor" : "view", mode == SOURCE ? 3 : blocks);
    fflush(stdout);

    wchar_t desktop_name[64], executable[MAX_PATH], command[MAX_PATH + 96];
    HDESK old_desktop = GetThreadDesktop(GetCurrentThreadId());
    REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-DocumentID-%lu", GetCurrentProcessId()) > 0);
    HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desktop && SetThreadDesktop(desktop));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
        .lpszClassName = L"XUI.DocumentID"};
    REQUIRE(RegisterClassW(&wc));
    HWND window = CreateWindowW(wc.lpszClassName, L"Document ID fixture host", WS_OVERLAPPEDWINDOW,
        0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
    REQUIRE(window);

    xui_context context;
    xui_widget root;
    xui_font font = NULL;
    xui_test_proxy_state_t proxy;
    xuiTestProxyInit(&proxy);
    REQUIRE(xuiCreate(&context) == XUI_OK);
    REQUIRE(xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
    REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK);
    REQUIRE(xuiSetViewportSize(context, 620, 430) == XUI_OK);
    REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
    init_document(context, mode);
    REQUIRE(xuiWidgetAddChild(root, view) == XUI_OK);
    REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
    REQUIRE(xuiWidgetGetAccessibleNodeCount(view) == 2 * (mode == SOURCE ? 3 : blocks) + 1);
    REQUIRE(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 620, 430}) == XUI_OK);
    ShowWindow(window, SW_SHOWNOACTIVATE);

    DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
    REQUIRE(length && length < COUNT(executable));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu %d", executable,
        (unsigned long long)(UINT_PTR)window, mode) > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
    PROCESS_INFORMATION child;
    REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    HANDLE watchdog = CreateThread(NULL, 0, time_limit, child.hProcess, 0, NULL);
    REQUIRE(watchdog);
    DWORD wait, result;
    while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, INFINITE, QS_ALLINPUT)) != WAIT_OBJECT_0) {
        REQUIRE(wait == WAIT_OBJECT_0 + 1);
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    REQUIRE(GetExitCodeProcess(child.hProcess, &result));
    REQUIRE(WaitForSingleObject(watchdog, INFINITE) == WAIT_OBJECT_0);
    CloseHandle(watchdog);
    CloseHandle(child.hProcess);
    xuiDestroy(context);
    xuiDocumentRelease(document);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    REQUIRE(SetThreadDesktop(old_desktop));
    REQUIRE(CloseDesktop(desktop));
    return (int)result;
}
#endif
