#ifndef _WIN32
int main(void) { return 0; }
#else
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xui.h"
#include "xui_native_accessibility_internal.h"
#if XUI_ENABLE_DOCUMENT_VIEW
#include "xui_document_ui.h"
#include "xui_test_proxy.h"
#endif

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(e) do { if (!(e)) { fprintf(stderr, "%d: %s\n", __LINE__, #e); exit(1); } } while (0)
#define HR(e) do { HRESULT h_ = (e); if (FAILED(h_)) { \
    fprintf(stderr, "%d: %s: 0x%08lx\n", __LINE__, #e, (unsigned long)h_); exit(1); } } while (0)

enum { GET_READS = WM_APP + 1, MUTATE, REPLACE_PROVIDER, RESET, DESTROY, SET_DOCUMENT_MODE,
    BEGIN_CACHE_BUDGET, END_CACHE_BUDGET, SET_TEST_DPI, ENABLE_DOCUMENT_ANCESTOR, REBIND_FIXTURE };
enum { NAV_DEFAULT, NAV_MEASURE, NAV_DOCUMENT, NAV_SOURCE, NAV_CACHE_BUDGET, NAV_METADATA, NAV_EDITOR };
static xui_context context;
static xui_widget source;
static int branches, mutation, reads;
static xallocationbudget* cache_budget;
static xallocationscope cache_scope;
#if XUI_ENABLE_DOCUMENT_VIEW
static xui_document document;
static uint64_t first_paragraph, last_paragraph;

static uint64_t insert(xui_document_transaction t, uint64_t parent, uint32_t kind, const char* value)
{
    xui_doc_node_desc_t desc = {.iSize = sizeof(desc), .iKind = kind, .sText = value,
        .iTextBytes = value ? strlen(value) : 0};
    uint64_t id = 0;
    REQUIRE(xuiDocumentTxnInsertNode(t, parent, XUI_DOCUMENT_APPEND, &desc, &id) == XUI_OK);
    return id;
}

static void mutate_document(void)
{
    xui_document_transaction t;
    REQUIRE(xuiDocumentBeginTransaction(document, NULL, &t) == XUI_OK);
    REQUIRE(xuiDocumentTxnMoveNode(t, last_paragraph, XUI_DOCUMENT_ROOT, 0) == XUI_OK);
    REQUIRE(xuiDocumentTxnDeleteNode(t, first_paragraph) == XUI_OK);
    REQUIRE(xuiDocumentTxnCommit(t, NULL) == XUI_OK);
    xuiDocumentTxnRelease(t);
}

static uint64_t first_child(xui_document model)
{
    xui_document_snapshot snapshot;
    uint64_t child;
    REQUIRE(xuiDocumentAcquireSnapshot(model, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotGetChild(snapshot, XUI_DOCUMENT_ROOT, 0, &child) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    return child;
}

static void replace_document(void)
{
    static const char text[] = "Replacement paragraph\n";
    xui_doc_desc_t desc = {.iSize = sizeof(desc), .iProfile = XUI_DOCUMENT_MARKDOWN};
    xui_document next;
    REQUIRE(xuiDocumentCreate(&desc, &next) == XUI_OK);
    REQUIRE(xuiDocumentLoadMarkdown(next, text, sizeof(text) - 1) == XUI_OK);
    REQUIRE(first_child(document) == first_child(next));
    REQUIRE(xuiDocumentViewSetDocument(source, next) == XUI_OK);
    xuiDocumentRelease(next);
    REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
}
#endif

static double wall_ms(void)
{
    LARGE_INTEGER counter, freq;
    REQUIRE(QueryPerformanceCounter(&counter) && QueryPerformanceFrequency(&freq));
    return 1000.0 * (double)counter.QuadPart / (double)freq.QuadPart;
}

static double cpu_ms(HANDLE process)
{
    FILETIME creation, exit_time, kernel, user;
    REQUIRE(GetProcessTimes(process, &creation, &exit_time, &kernel, &user));
    return (((uint64_t)kernel.dwHighDateTime << 32) + kernel.dwLowDateTime +
        ((uint64_t)user.dwHighDateTime << 32) + user.dwLowDateTime) / 10000.0;
}

static int node_count(xui_widget widget, void* user)
{
    (void)widget; (void)user;
    return 1 + 2 * branches;
}

static int get_node(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
    (void)widget; (void)user;
    ++reads;
    if (index < 0 || index >= node_count(widget, user)) return XUI_ERROR_NOT_FOUND;
    node->tBounds = (xui_rect_t){0, 0, 100, 100};
    if (index == 0) {
        node->iId = 1; node->sName = "Virtual source"; node->iRole = XUI_ACCESSIBLE_ROLE_DOCUMENT;
    } else {
        int pair = (index - 1) / 2;
        if (mutation && pair < 2) pair = 1 - pair;
        int leaf = (index - 1) % 2;
        uint64_t id = 2 + 2 * (uint64_t)pair;
        if (mutation && pair == 0 && leaf) {
            node->iId = UINT64_C(0xf000000000000003);
            node->sName = "Replacement leaf";
        } else {
            node->iId = id + leaf;
            node->sName = pair == 0 ? (leaf ? "A leaf" : "A branch") :
                pair == 1 ? (leaf ? "B leaf" : "B branch") :
                pair == branches - 1 ? (leaf ? "Final leaf" : "Final branch") : (leaf ? "Leaf" : "Branch");
        }
        node->iParentId = leaf ? id : 1;
        node->iRole = leaf ? XUI_ACCESSIBLE_ROLE_TEXT : XUI_ACCESSIBLE_ROLE_GROUP;
    }
    return XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
    switch (message) {
    case GET_READS: { int result = reads; reads = 0; return result; }
    case MUTATE:
#if XUI_ENABLE_DOCUMENT_VIEW
        if (document) { mutate_document(); return 1; }
#endif
        mutation = 1; return 1; /* Exercise a custom provider which changes without a notification. */
#if XUI_ENABLE_DOCUMENT_VIEW
    case SET_DOCUMENT_MODE:
        REQUIRE(xuiDocumentViewSetMode(source, (uint32_t)wp) == XUI_OK);
        return 1;
    case SET_TEST_DPI:
        REQUIRE(xuiSetVirtualDpi(context, (float)wp / 100.0f) == XUI_OK);
        REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
        return 1;
    case ENABLE_DOCUMENT_ANCESTOR:
        REQUIRE(xuiWidgetSetEnabled(xuiWidgetGetParent(source), !!wp) == XUI_OK);
        return 1;
    case REBIND_FIXTURE: replace_document(); return 1;
#endif
    case REPLACE_PROVIDER:
        REQUIRE(xuiWidgetSetAccessibilityProvider(source, node_count, get_node, NULL,
            xuiWidgetGetTypeData(source)) == XUI_OK);
        return 1;
    case RESET: xuiInternalNativeAccessibilityResetWidget(source); return 1;
    case DESTROY: xuiWidgetDestroy(source); source = NULL; return 1;
    case BEGIN_CACHE_BUDGET:
        REQUIRE(!cache_budget && xrtAllocationBudgetCreate(1, &cache_budget));
        REQUIRE(xrtAllocationBudgetEnter(cache_budget, &cache_scope));
        return 1;
    case END_CACHE_BUDGET: {
        xallocationbudgetinfo info = {.Size = sizeof(info)};
        REQUIRE(cache_budget && xrtAllocationBudgetLeave(&cache_scope));
        REQUIRE(xrtAllocationBudgetInfo(cache_budget, &info) && !info.LiveCount && !info.LiveBytes);
        xrtAllocationBudgetFree(cache_budget);
        cache_budget = NULL;
        return (LRESULT)info.Rejections;
    }
    default: return DefWindowProcW(hwnd, message, wp, lp);
    }
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* root,
    enum TreeScope scope, const wchar_t* name)
{
    VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
    IUIAutomationCondition* condition = NULL;
    IUIAutomationElement* result = NULL;
    REQUIRE(value.bstrVal);
    HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
    HR(IUIAutomationElement_FindFirst(root, scope, condition, &result));
    IUIAutomationCondition_Release(condition);
    VariantClear(&value);
    REQUIRE(result);
    return result;
}

static void expect_name(IUIAutomationElement* node, const wchar_t* expected)
{
    BSTR name = NULL;
    REQUIRE(node);
    HR(IUIAutomationElement_get_CurrentName(node, &name));
    REQUIRE(name && !wcscmp(name, expected));
    SysFreeString(name);
}

static void expect_same(IUIAutomation* client, IUIAutomationElement* a, IUIAutomationElement* b, BOOL same)
{
    BOOL actual = FALSE;
    REQUIRE(a && b);
    HR(IUIAutomation_CompareElements(client, a, b, &actual));
    REQUIRE(!!actual == !!same);
}

static void expect_stale(IUIAutomationElement* node)
{
    BSTR name = NULL;
    HRESULT hr = IUIAutomationElement_get_CurrentName(node, &name);
    SysFreeString(name);
    REQUIRE(hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
}

static LONG serial(IUIAutomationElement* node)
{
    SAFEARRAY* id = NULL;
    LONG last, value;
    HR(IUIAutomationElement_GetRuntimeId(node, &id));
    REQUIRE(id);
    HR(SafeArrayGetUBound(id, 1, &last));
    HR(SafeArrayGetElement(id, &last, &value));
    HR(SafeArrayDestroy(id));
    return value;
}

static void report(HWND window, HANDLE provider, const char* operation, double wall, double cpu)
{
    printf("%s: wall=%.3f ms provider_cpu=%.3f ms", operation, wall_ms() - wall, cpu_ms(provider) - cpu);
    if (window) printf(" virtual_gets=%lld", (long long)SendMessageW(window, GET_READS, 0, 0));
    putchar('\n');
    fflush(stdout);
}

static void document_navigation(IUIAutomation* client, IUIAutomationTreeWalker* walker,
    IUIAutomationElement* tree, HWND window, int source_mode)
{
    IUIAutomationElement *first = NULL, *last = NULL, *leaf = NULL, *edge = NULL, *physical = NULL;
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &first));
    HR(IUIAutomationTreeWalker_GetLastChildElement(walker, tree, &physical));
    expect_name(physical, L"Physical child");
    HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, physical, &last));
    expect_same(client, first, last, FALSE);
    HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, last, &edge));
    expect_same(client, physical, edge, TRUE);
    IUIAutomationElement_Release(edge);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, last, &leaf));
    HR(IUIAutomationTreeWalker_GetLastChildElement(walker, last, &edge));
    expect_same(client, leaf, edge, TRUE);
    IUIAutomationElement_Release(edge);
    HR(IUIAutomationTreeWalker_GetParentElement(walker, leaf, &edge));
    expect_same(client, last, edge, TRUE);
    IUIAutomationElement_Release(edge);
    HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, leaf, &edge));
    REQUIRE(!edge);
    HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, leaf, &edge));
    REQUIRE(!edge);

    if (!source_mode) {
        REQUIRE(SendMessageW(window, MUTATE, 0, 0) == 1);
        HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &edge));
        expect_same(client, last, edge, TRUE);
        IUIAutomationElement_Release(edge);
        HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, last, &edge));
        REQUIRE(!edge);
        expect_stale(first);
        HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, last, &edge));
        expect_same(client, leaf, edge, TRUE);
        IUIAutomationElement_Release(edge);
    }

#if XUI_ENABLE_DOCUMENT_VIEW
    if (source_mode) {
        REQUIRE(SendMessageW(window, SET_DOCUMENT_MODE, XUI_DOC_SOURCE_TEXT, 0) == 1);
        CONTROLTYPEID type;
        HR(IUIAutomationElement_get_CurrentControlType(tree, &type));
        REQUIRE(type == UIA_EditControlTypeId);
        HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &edge));
        expect_same(client, physical, edge, TRUE);
        IUIAutomationElement_Release(edge);
        HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, physical, &edge));
        REQUIRE(!edge);
        expect_stale(leaf);
        REQUIRE(SendMessageW(window, SET_DOCUMENT_MODE, XUI_DOC_VISUAL, 0) == 1);
        HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &edge));
        expect_same(client, first, edge, TRUE);
        IUIAutomationElement_Release(edge);
    }
#endif

    REQUIRE(SendMessageW(window, REPLACE_PROVIDER, 0, 0) == 1);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &edge));
    expect_name(edge, L"A branch");
    IUIAutomationElement_Release(edge);
    IUIAutomationElement_Release(leaf);
    IUIAutomationElement_Release(last);
    IUIAutomationElement_Release(first);
    IUIAutomationElement_Release(physical);
}

static void check_cache_budget(IUIAutomation* client, IUIAutomationTreeWalker* walker,
    IUIAutomationElement* root, IUIAutomationElement* tree, HWND window)
{
    IUIAutomationElement *branch = NULL, *leaf = NULL, *again = NULL;
    IUIAutomationElement* peer = find_named(client, root, TreeScope_Children, L"Peer target");
    LONG original_peer = serial(peer), original_tree = serial(tree);
    REQUIRE(original_peer != original_tree);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &branch));
    expect_name(branch, L"A branch");
    LONG original_branch = serial(branch);
    REQUIRE(SendMessageW(window, MUTATE, 0, 0) == 1);
    REQUIRE(SendMessageW(window, BEGIN_CACHE_BUDGET, 0, 0) == 1);
    expect_name(branch, L"A branch");
    HRESULT failed = IUIAutomationTreeWalker_GetFirstChildElement(walker, branch, &leaf);
    LRESULT rejected = SendMessageW(window, END_CACHE_BUDGET, 0, 0);
    printf("native cache budget: query=0x%08lx rejected=%lld leaf=%d\n",
        (unsigned long)failed, (long long)rejected, !!leaf);
    REQUIRE(!leaf && rejected > 0);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, branch, &leaf));
    expect_name(leaf, L"Replacement leaf");
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, branch, &again));
    expect_same(client, leaf, again, TRUE);
    REQUIRE(serial(branch) == original_branch);
    REQUIRE(SendMessageW(window, RESET, 0, 0) == 1);
    expect_stale(leaf);
    expect_stale(tree);
    expect_name(peer, L"Peer target");
    REQUIRE(serial(peer) == original_peer);
    IUIAutomationElement_Release(again);
    IUIAutomationElement_Release(leaf);
    IUIAutomationElement_Release(branch);
    IUIAutomationElement_Release(peer);
}

static void expect_document_metadata(IUIAutomationElement* node, const wchar_t* name, CONTROLTYPEID type)
{
    BOOL control, content;
    CONTROLTYPEID actual;
    expect_name(node, name);
    HR(IUIAutomationElement_get_CurrentControlType(node, &actual));
    HR(IUIAutomationElement_get_CurrentIsControlElement(node, &control));
    HR(IUIAutomationElement_get_CurrentIsContentElement(node, &content));
    REQUIRE(actual == type && control && content);
}

static void check_document_metadata(IUIAutomation* client, IUIAutomationTreeWalker* walker,
    IUIAutomationElement* root, IUIAutomationElement* tree, HWND window)
{
    IUIAutomationElement *para = NULL, *word = NULL, *link = NULL, *image = NULL, *heading = NULL;
    RECT bounds;
    expect_document_metadata(tree, L"Virtual source", UIA_DocumentControlTypeId);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &para));
    expect_document_metadata(para, L"plain link \xfffc", UIA_TextControlTypeId);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, para, &word));
    expect_document_metadata(word, L"plain ", UIA_TextControlTypeId);
    HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, word, &link));
    expect_document_metadata(link, L"link", UIA_HyperlinkControlTypeId);
    HR(IUIAutomationTreeWalker_GetLastChildElement(walker, para, &image));
    expect_document_metadata(image, L"diagram", UIA_ImageControlTypeId);
    HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, para, &heading));
    expect_document_metadata(heading, L"Heading", UIA_TextControlTypeId);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(link, &bounds));
    REQUIRE(bounds.right > bounds.left && bounds.bottom > bounds.top);

    LONG link_id = serial(link), para_id = serial(para);
    static const WPARAM scales[] = {125, 200, 100};
    for (size_t i = 0; i < COUNT(scales); ++i) {
        REQUIRE(SendMessageW(window, SET_TEST_DPI, scales[i], 0) == 1);
        expect_document_metadata(link, L"link", UIA_HyperlinkControlTypeId);
        HR(IUIAutomationElement_get_CurrentBoundingRectangle(link, &bounds));
        REQUIRE(bounds.right > bounds.left && bounds.bottom > bounds.top && serial(link) == link_id);
    }
    for (WPARAM enabled = 0; enabled <= 1; ++enabled) {
        BOOL actual;
        REQUIRE(SendMessageW(window, ENABLE_DOCUMENT_ANCESTOR, enabled, 0) == 1);
        expect_name(link, L"link");
        HR(IUIAutomationElement_get_CurrentIsEnabled(link, &actual));
        REQUIRE(!!actual == !!enabled);
    }
    REQUIRE(SendMessageW(window, REBIND_FIXTURE, 0, 0) == 1);
    expect_stale(link);
    expect_stale(para);
    expect_stale(tree);
    IUIAutomationElement* replacement = find_named(client, root, TreeScope_Children, L"Virtual source");
    IUIAutomationElement* new_para = NULL;
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, replacement, &new_para));
    expect_document_metadata(new_para, L"Replacement paragraph", UIA_TextControlTypeId);
    REQUIRE(serial(new_para) != para_id);
    IUIAutomationElement_Release(new_para);
    IUIAutomationElement_Release(replacement);
    IUIAutomationElement_Release(heading);
    IUIAutomationElement_Release(image);
    IUIAutomationElement_Release(link);
    IUIAutomationElement_Release(word);
    IUIAutomationElement_Release(para);
}

static int run_client(HWND window, int width, int mode)
{
    IUIAutomation* client = NULL;
    IUIAutomationTreeWalker* walker = NULL;
    IUIAutomationElement *host = NULL, *root, *tree, *peer, *a = NULL, *leaf = NULL, *other = NULL, *edge = NULL;
    DWORD pid;
    REQUIRE(GetWindowThreadProcessId(window, &pid) && pid != GetCurrentProcessId());
    HANDLE provider = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    REQUIRE(provider);
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
    HR(IUIAutomation_get_RawViewWalker(client, &walker));
    HR(IUIAutomation_ElementFromHandle(client, window, &host));
    root = find_named(client, host, TreeScope_Descendants, L"Native navigation test");
    tree = find_named(client, root, TreeScope_Children, L"Virtual source");
    if (mode == NAV_CACHE_BUDGET) {
        check_cache_budget(client, walker, root, tree, window);
        goto release_client;
    }
    if (mode == NAV_METADATA) {
        check_document_metadata(client, walker, root, tree, window);
        goto release_client;
    }
    bool document_mode = mode == NAV_DOCUMENT || mode == NAV_SOURCE || mode == NAV_EDITOR;
    if (mode == NAV_EDITOR) {
        IUIAutomationTextPattern* text = NULL;
        IUIAutomationTextRange* range = NULL;
        BSTR value = NULL;
        HR(IUIAutomationElement_GetCurrentPatternAs(tree, UIA_TextPatternId, &IID_IUIAutomationTextPattern, (void**)&text));
        REQUIRE(text);
        HR(IUIAutomationTextPattern_get_DocumentRange(text, &range));
        REQUIRE(range);
        HR(IUIAutomationTextRange_GetText(range, 15, &value));
        REQUIRE(value && !wcscmp(value, L"Short paragraph"));
        SysFreeString(value);
        IUIAutomationTextRange_Release(range);
        IUIAutomationTextPattern_Release(text);
    }
    printf("branches=%d\n", width);
    for (int pass = 0; pass < 3; ++pass) {
        const char* label = pass == 0 ? "children" : pass == 1 ? "descendants first" : "descendants repeated";
        SendMessageW(window, GET_READS, 0, 0);
        double cpu = cpu_ms(provider), wall = wall_ms();
        peer = find_named(client, root, pass ? TreeScope_Descendants : TreeScope_Children, L"Peer target");
        report(document_mode ? NULL : window, provider, label, wall, cpu);
        IUIAutomationElement_Release(peer);
    }
    if (document_mode) {
        document_navigation(client, walker, tree, window, mode == NAV_SOURCE);
        goto release_client;
    }
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &a));
    expect_name(a, L"A branch");
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, a, &leaf));
    expect_name(leaf, L"A leaf");
    LONG leaf_serial = serial(leaf), tree_serial = serial(tree);
    SendMessageW(window, GET_READS, 0, 0);
    double cpu = cpu_ms(provider), wall = wall_ms();
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, leaf, &edge));
    REQUIRE(!edge);
    report(window, provider, "warmed leaf first-child", wall, cpu);
    SendMessageW(window, GET_READS, 0, 0);
    cpu = cpu_ms(provider); wall = wall_ms();
    HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, a, &other));
    report(window, provider, "warmed branch next-sibling", wall, cpu);
    expect_name(other, L"B branch");
    LONG other_serial = serial(other);
    HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, other, &edge));
    expect_same(client, a, edge, TRUE);
    IUIAutomationElement_Release(edge);
    HR(IUIAutomationTreeWalker_GetLastChildElement(walker, tree, &edge));
    expect_name(edge, L"Physical child");
    peer = edge;
    HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, peer, &edge));
    expect_name(edge, L"Final branch");
    IUIAutomationElement_Release(edge);
    IUIAutomationElement_Release(peer);

    REQUIRE(SendMessageW(window, MUTATE, 0, 0) == 1);
    SendMessageW(window, GET_READS, 0, 0);
    cpu = cpu_ms(provider); wall = wall_ms();
    expect_name(a, L"A branch");
    report(window, provider, "moved ID read", wall, cpu);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, tree, &edge));
    expect_same(client, other, edge, TRUE);
    IUIAutomationElement_Release(edge);
    HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, other, &edge));
    expect_same(client, a, edge, TRUE);
    IUIAutomationElement_Release(edge);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, a, &edge));
    expect_name(edge, L"Replacement leaf");
    REQUIRE(serial(edge) != leaf_serial);
    SendMessageW(window, GET_READS, 0, 0);
    cpu = cpu_ms(provider); wall = wall_ms();
    expect_stale(leaf);
    report(window, provider, "removed ID read", wall, cpu);
    REQUIRE(SendMessageW(window, RESET, 0, 0) == 1);
    expect_stale(a);
    expect_stale(edge);
    IUIAutomationElement_Release(edge);
    peer = find_named(client, root, TreeScope_Children, L"Virtual source");
    REQUIRE(serial(peer) != tree_serial);
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, peer, &edge));
    expect_name(edge, L"B branch");
    REQUIRE(serial(edge) != other_serial);
    REQUIRE(SendMessageW(window, DESTROY, 0, 0) == 1);
    expect_stale(edge);
    expect_stale(peer);
    IUIAutomationElement_Release(edge);
    IUIAutomationElement_Release(peer);
    IUIAutomationElement_Release(other);
    IUIAutomationElement_Release(leaf);
    IUIAutomationElement_Release(a);
release_client:
    IUIAutomationElement_Release(tree);
    IUIAutomationElement_Release(root);
    IUIAutomationElement_Release(host);
    IUIAutomationTreeWalker_Release(walker);
    IUIAutomation_Release(client);
    CoUninitialize();
    CloseHandle(provider);
    puts("cross-process navigation assertions passed");
    return 0;
}

typedef struct watchdog_args { HANDLE process, done; } watchdog_args;
static DWORD WINAPI bound_lookup(void* arg)
{
    watchdog_args* watch = arg;
    if (WaitForSingleObject(watch->done, 45000) == WAIT_TIMEOUT) {
        fputs("UIA lookup or teardown exceeded 45 seconds\n", stderr);
        TerminateProcess(watch->process, 124);
        TerminateProcess(GetCurrentProcess(), 124);
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc == 5 && !strcmp(argv[1], "--client"))
        return run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), atoi(argv[3]), atoi(argv[4]));
    int mode = argc == 3 && !strcmp(argv[1], "--measure") ? NAV_MEASURE :
        argc == 3 && !strcmp(argv[1], "--document") && XUI_ENABLE_DOCUMENT_VIEW ? NAV_DOCUMENT :
        argc == 3 && !strcmp(argv[1], "--document-editor") && XUI_ENABLE_DOCUMENT_EDITOR ? NAV_EDITOR :
        argc == 2 && !strcmp(argv[1], "--source-mode") && XUI_ENABLE_DOCUMENT_VIEW ? NAV_SOURCE :
        argc == 2 && !strcmp(argv[1], "--metadata") && XUI_ENABLE_DOCUMENT_VIEW ? NAV_METADATA :
        argc == 2 && !strcmp(argv[1], "--cache-budget") ? NAV_CACHE_BUDGET : NAV_DEFAULT;
    REQUIRE(argc == 1 || mode);
    branches = argc == 3 ? atoi(argv[2]) : 4;
    REQUIRE(branches >= 3 && branches <= 10000);
    wchar_t desktop_name[64], executable[MAX_PATH], command[MAX_PATH + 96];
    HDESK old_desktop = GetThreadDesktop(GetCurrentThreadId());
    REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-NativeNav-%lu", GetCurrentProcessId()) > 0);
    HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desktop && SetThreadDesktop(desktop));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
        .lpszClassName = L"XUI.NativeNavigation"};
    REQUIRE(RegisterClassW(&wc));
    HWND window = CreateWindowW(wc.lpszClassName, L"Native navigation fixture", WS_OVERLAPPEDWINDOW,
        0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
    REQUIRE(window);
    xui_widget root, physical, peer;
    REQUIRE(xuiCreate(&context) == XUI_OK);
    REQUIRE(xuiSetViewportSize(context, 620, 430) == XUI_OK);
    REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
    REQUIRE(xuiWidgetSetAccessibleName(root, "Native navigation test") == XUI_OK);
#if XUI_ENABLE_DOCUMENT_VIEW
    xui_test_proxy_state_t proxy;
    xui_font font = NULL;
    if (mode == NAV_DOCUMENT || mode == NAV_SOURCE || mode == NAV_METADATA || mode == NAV_EDITOR) {
        xui_document_transaction t;
        xuiTestProxyInit(&proxy);
        REQUIRE(xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
        REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0) == XUI_OK);
        REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK);
        xui_doc_desc_t create = {.iSize = sizeof(create), .iProfile = XUI_DOCUMENT_MARKDOWN};
        REQUIRE(xuiDocumentCreate((mode == NAV_DOCUMENT || mode == NAV_EDITOR) ? NULL : &create, &document) == XUI_OK);
        if (mode == NAV_SOURCE) {
            static const char markdown[] = "Alpha\n\nBravo\n\nCharlie\n\nDelta\n";
            REQUIRE(xuiDocumentLoadMarkdown(document, markdown, sizeof(markdown) - 1) == XUI_OK);
        } else if (mode == NAV_METADATA) {
            static const char markdown[] = "plain [link](/target) ![diagram](/preview.png)\n\n## Heading\n";
            REQUIRE(xuiDocumentLoadMarkdown(document, markdown, sizeof(markdown) - 1) == XUI_OK);
        } else {
            REQUIRE(xuiDocumentBeginTransaction(document, NULL, &t) == XUI_OK);
            for (int i = 0; i < branches; ++i) {
                last_paragraph = insert(t, XUI_DOCUMENT_ROOT, XUI_DOC_PARAGRAPH, NULL);
                if (!i) first_paragraph = last_paragraph;
                insert(t, last_paragraph, XUI_DOC_TEXT, "Short paragraph");
            }
            REQUIRE(xuiDocumentTxnCommit(t, NULL) == XUI_OK);
            xuiDocumentTxnRelease(t);
        }
        xui_doc_view_desc_t desc = {.iSize = sizeof(desc), .pDocument = document};
#if XUI_ENABLE_DOCUMENT_EDITOR
        if (mode == NAV_EDITOR) {
            xui_doc_editor_desc_t editor = {.iSize = sizeof(editor), .tView = desc};
            REQUIRE(xuiDocumentEditorCreate(context, &editor, &source) == XUI_OK);
            REQUIRE(!xuiDocumentEditorGetReadOnly(source));
        } else
#endif
        REQUIRE(xuiDocumentViewCreate(context, &desc, &source) == XUI_OK);
        REQUIRE(xuiWidgetSetAccessibleName(source, "Virtual source") == XUI_OK);
        REQUIRE(xuiWidgetSetRect(source, (xui_rect_t){0, 0, 300, 380}) == XUI_OK);
    } else
#endif
    {
        REQUIRE(xuiWidgetCreate(context, &source) == XUI_OK);
        REQUIRE(xuiWidgetSetAccessibilityProvider(source, node_count, get_node, NULL, NULL) == XUI_OK);
    }
    REQUIRE(xuiWidgetAddChild(root, source) == XUI_OK);
    REQUIRE(xuiWidgetCreate(context, &physical) == XUI_OK && xuiWidgetAddChild(source, physical) == XUI_OK);
    REQUIRE(xuiWidgetSetAccessibleName(physical, "Physical child") == XUI_OK);
    REQUIRE(xuiWidgetCreate(context, &peer) == XUI_OK && xuiWidgetAddChild(root, peer) == XUI_OK);
    REQUIRE(xuiWidgetSetAccessibleName(peer, "Peer target") == XUI_OK);
#if XUI_ENABLE_DOCUMENT_VIEW
    if (mode == NAV_DOCUMENT || mode == NAV_SOURCE || mode == NAV_METADATA || mode == NAV_EDITOR) {
        REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
        double started = wall_ms();
        xui_accessible_node_t node = {.iSize = sizeof(node)};
        REQUIRE(xuiWidgetGetAccessibleNode(source, 0, &node) == XUI_OK);
        printf("document root prewarm: %.3f ms\n", wall_ms() - started);
        fflush(stdout);
    }
#endif
    REQUIRE(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 620, 430}) == XUI_OK);
    ShowWindow(window, SW_SHOWNOACTIVATE);
    DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
    REQUIRE(length && length < COUNT(executable));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu %d %d", executable,
        (unsigned long long)(UINT_PTR)window, branches, mode) > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
    PROCESS_INFORMATION child;
    REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    watchdog_args watch = {child.hProcess, CreateEventW(NULL, TRUE, FALSE, NULL)};
    REQUIRE(watch.done);
    HANDLE watchdog = CreateThread(NULL, 0, bound_lookup, &watch, 0, NULL);
    REQUIRE(watchdog);
    DWORD wait, result;
    while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, INFINITE, QS_ALLINPUT)) != WAIT_OBJECT_0) {
        REQUIRE(wait == WAIT_OBJECT_0 + 1);
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    REQUIRE(GetExitCodeProcess(child.hProcess, &result));
    xuiDestroy(context);
#if XUI_ENABLE_DOCUMENT_VIEW
    if (document) {
        xuiDocumentRelease(document);
        proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    }
#endif
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    SetThreadDesktop(old_desktop);
    CloseDesktop(desktop);
    SetEvent(watch.done);
    WaitForSingleObject(watchdog, INFINITE);
    CloseHandle(watchdog);
    CloseHandle(watch.done);
    CloseHandle(child.hProcess);
    return (int)result;
}
#endif
