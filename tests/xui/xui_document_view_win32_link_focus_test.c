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
#define REQUIRE(e) do { if (!(e)) { fprintf(stderr, "Document link setup line %d: %s\n", __LINE__, #e); ExitProcess(2); } } while (0)
#define HR(e) do { HRESULT h = (e); if (FAILED(h)) { fprintf(stderr, "Document link HRESULT line %d: %08lx (%s)\n", __LINE__, (unsigned long)h, #e); ExitProcess(2); } } while (0)
#define OK(e) REQUIRE((e) == XUI_OK)

enum { SET_CONTROL = WM_APP + 1, SEND_KEY, REBIND, READ_ACTIVATIONS, PUMP };
enum { CONTROL, VIEW, ALPHA, BETA, FRESH, TARGETS };
static const wchar_t* const names[TARGETS] = {
    L"Document link positive control", L"Document link focus audit", L"Alpha-link", L"Beta-link", L"Fresh-link"
};
static xui_context context;
static xui_widget control, view;
static xui_document other;
static DWORD provider_pid;
static volatile LONG focus_events[TARGETS];
static unsigned activations, checks, failures;

static void check(const char* label, int passed)
{
    ++checks;
    failures += !passed;
    printf("%s: %s\n", label, passed ? "PASS" : "FAIL");
}

static void activate(xui_widget widget, xui_doc_node_id id, const char* destination, void* user)
{
    (void)destination;
    (void)user;
    REQUIRE(widget == view && id != 0);
    ++activations;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    switch (message) {
    case SET_CONTROL: OK(xuiSetFocusWidget(context, control)); break;
    case SEND_KEY:
        OK(xuiInputKeyDown(context, (int)wp, (uint32_t)lp));
        OK(xuiDispatchPendingEvents(context));
        OK(xuiInputKeyUp(context, (int)wp, (uint32_t)lp));
        break;
    case REBIND: OK(xuiDocumentViewSetDocument(view, other)); break;
    case READ_ACTIVATIONS: return activations;
    case PUMP: break;
    default: return DefWindowProcW(window, message, wp, lp);
    }
    OK(xuiDispatchPendingEvents(context));
    OK(xuiUpdate(context, 0.1f));
    return 1;
}

static ULONG STDMETHODCALLTYPE sink_ref(IUIAutomationFocusChangedEventHandler* self)
{ (void)self; return 1; }

static HRESULT STDMETHODCALLTYPE sink_query(IUIAutomationFocusChangedEventHandler* self, REFIID iid, void** out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationFocusChangedEventHandler))
        return E_NOINTERFACE;
    *out = self;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE sink_focus(IUIAutomationFocusChangedEventHandler* self, IUIAutomationElement* sender)
{
    int pid = 0;
    BSTR name = NULL;
    CONTROLTYPEID type = 0;
    (void)self;
    if (sender && SUCCEEDED(IUIAutomationElement_get_CachedProcessId(sender, &pid)) && (DWORD)pid == provider_pid &&
        SUCCEEDED(IUIAutomationElement_get_CachedControlType(sender, &type)) &&
        SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name) {
        for (int i = 0; i < TARGETS; ++i)
            if (!wcscmp(name, names[i]) && (i < ALPHA || type == UIA_HyperlinkControlTypeId))
                InterlockedIncrement(&focus_events[i]);
    }
    SysFreeString(name);
    return S_OK;
}

static IUIAutomationFocusChangedEventHandlerVtbl sink_vtbl = {sink_query, sink_ref, sink_ref, sink_focus};
static IUIAutomationFocusChangedEventHandler sink = {&sink_vtbl};

static LONG count(int target)
{ return InterlockedCompareExchange(&focus_events[target], 0, 0); }

static void snapshot(LONG* counts)
{ for (int i = 0; i < TARGETS; ++i) counts[i] = count(i); }

static int event_matches(const LONG* before, int target)
{
    ULONGLONG until = GetTickCount64() + 1200;
    while (target >= 0 && count(target) == before[target] && GetTickCount64() < until) Sleep(10);
    Sleep(90);
    for (int i = 0; i < TARGETS; ++i)
        if (count(i) != before[i] + (target == i)) return 0;
    return 1;
}

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* within, int target)
{
    IUIAutomationCondition* condition = NULL;
    IUIAutomationElement* element = NULL;
    VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(names[target])};
    REQUIRE(value.bstrVal);
    HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
    VariantClear(&value);
    if (target >= ALPHA) {
        IUIAutomationCondition *role = NULL, *both = NULL;
        value.vt = VT_I4; value.lVal = UIA_HyperlinkControlTypeId;
        HR(IUIAutomation_CreatePropertyCondition(client, UIA_ControlTypePropertyId, value, &role));
        HR(IUIAutomation_CreateAndCondition(client, condition, role, &both));
        IUIAutomationCondition_Release(role);
        IUIAutomationCondition_Release(condition);
        condition = both;
    }
    HR(IUIAutomationElement_FindFirst(within, TreeScope_Descendants, condition, &element));
    IUIAutomationCondition_Release(condition);
    REQUIRE(element);
    return element;
}

static int focused(IUIAutomationElement* element)
{
    BOOL has = FALSE;
    HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &has));
    return !!has;
}

static int focus_matches(IUIAutomationElement* current, IUIAutomationElement* previous, IUIAutomationElement* parent)
{
    int a = focused(current), b = previous && focused(previous), c = parent && focused(parent);
    if (!a || b || c) printf("  native focus current=%d previous=%d container=%d\n", a, b, c);
    return a && !b && !c;
}

static int run_client(HWND window)
{
    IUIAutomation* client = NULL;
    IUIAutomationCacheRequest* cache = NULL;
    IUIAutomationElement *host = NULL, *doc, *alpha, *beta, *fresh, *button;
    LONG before[TARGETS];
    REQUIRE(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
    HR(IUIAutomation_ElementFromHandle(client, window, &host));
    REQUIRE(host);
    button = find(client, host, CONTROL);
    doc = find(client, host, VIEW);
    alpha = find(client, doc, ALPHA);
    beta = find(client, doc, BETA);
    HR(IUIAutomation_CreateCacheRequest(client, &cache));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ControlTypePropertyId));
    HR(IUIAutomation_AddFocusChangedEventHandler(client, cache, &sink));

    snapshot(before);
    REQUIRE(SendMessageW(window, SET_CONTROL, 0, 0));
    int observable = event_matches(before, CONTROL);
    check("positive control receives one native focus event", observable && focused(button));

    snapshot(before);
    REQUIRE(SendMessageW(window, SEND_KEY, XUI_KEY_TAB, 0));
    check("Tab enters on the first link, not the document container", focus_matches(alpha, beta, doc));
    if (observable) check("Tab enters with one native link focus event", event_matches(before, ALPHA));

    snapshot(before);
    REQUIRE(SendMessageW(window, SEND_KEY, XUI_KEY_ENTER, 0));
    check("Enter activates once and retains focus on the first link", SendMessageW(window, READ_ACTIVATIONS, 0, 0) == 1 && focused(alpha));
    if (observable) check("Enter does not publish focus", event_matches(before, -1));

    snapshot(before);
    REQUIRE(SendMessageW(window, SEND_KEY, XUI_KEY_TAB, 0));
    check("Tab transfers focus to the second link", focus_matches(beta, alpha, doc));
    if (observable) check("Tab publishes exactly one event for the second link", event_matches(before, BETA));

    snapshot(before);
    REQUIRE(SendMessageW(window, SEND_KEY, XUI_KEY_TAB, XUI_MOD_SHIFT));
    check("Shift+Tab transfers focus back", focus_matches(alpha, beta, doc));
    if (observable) check("Shift+Tab publishes exactly one event for the first link", event_matches(before, ALPHA));

    snapshot(before);
    REQUIRE(SendMessageW(window, REBIND, 0, 0));
    IUIAutomationElement_Release(doc);
    doc = find(client, host, VIEW);
    fresh = find(client, doc, FRESH);
    check("rebinding clears link focus and keeps document widget focus", focused(doc) && !focused(fresh));
    if (observable) check("rebinding publishes one fallback focus event", event_matches(before, VIEW));

    snapshot(before);
    REQUIRE(SendMessageW(window, SEND_KEY, XUI_KEY_TAB, 0));
    check("Tab after rebinding focuses the replacement link", focus_matches(fresh, NULL, doc));
    if (observable) check("replacement link publishes one focus event", event_matches(before, FRESH));

    snapshot(before);
    REQUIRE(SendMessageW(window, SEND_KEY, XUI_KEY_TAB, XUI_MOD_SHIFT));
    check("Shift+Tab leaves the first link for the sibling", focused(button) && !focused(doc) && !focused(fresh));
    if (observable) check("leaving the link reports only the sibling", event_matches(before, CONTROL));
    snapshot(before);
    REQUIRE(SendMessageW(window, PUMP, 0, 0));
    if (observable) check("idle frame emits no duplicate focus event", event_matches(before, -1));

    HR(IUIAutomation_RemoveFocusChangedEventHandler(client, &sink));
    IUIAutomationCacheRequest_Release(cache);
    IUIAutomationElement_Release(fresh); IUIAutomationElement_Release(beta); IUIAutomationElement_Release(alpha);
    IUIAutomationElement_Release(doc); IUIAutomationElement_Release(button); IUIAutomationElement_Release(host);
    IUIAutomation_Release(client);
    CoUninitialize();
    printf("DocumentView Win32 link focus: %u checks, %u failures; native callbacks %s\n",
        checks, failures, observable ? "checked" : "unavailable");
    return observable ? failures != 0 : 3;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 3 && !strcmp(argv[1], "--client"))
        return run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
    REQUIRE(argc == 1);
    wchar_t executable[MAX_PATH], command[MAX_PATH + 80];
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.DocumentView.LinkFocus"};
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    REQUIRE(RegisterClassW(&wc));
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Document link focus probe",
        WS_OVERLAPPEDWINDOW, x, y, 520, 420, NULL, NULL, wc.hInstance, NULL);
    RECT bounds;
    REQUIRE(window && GetClientRect(window, &bounds));
    xui_test_proxy_state_t proxy;
    xui_font font;
    xui_document document;
    xui_widget root;
    const xui_doc_desc_t model = {.iSize = sizeof(model), .iProfile = XUI_DOCUMENT_MARKDOWN};
    const char first[] = "[Alpha-link](https://example.invalid/a)\n\n[Beta-link](https://example.invalid/b)\n";
    const char second[] = "[Fresh-link](https://example.invalid/c)\n";
    xuiTestProxyInit(&proxy);
    OK(xuiCreate(&context)); OK(xuiSetProxy(context, &proxy.tProxy));
    OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0));
    OK(xuiSetDefaultFont(context, font)); OK(xuiSetViewportSize(context, bounds.right, bounds.bottom));
    OK(xuiDocumentCreate(&model, &document)); OK(xuiDocumentCreate(&model, &other));
    OK(xuiDocumentLoadMarkdown(document, first, sizeof(first) - 1));
    OK(xuiDocumentLoadMarkdown(other, second, sizeof(second) - 1));
    const xui_button_desc_t button_desc = {.iSize = sizeof(button_desc), .sText = "Document link positive control"};
    const xui_doc_view_desc_t view_desc = {.iSize = sizeof(view_desc), .pDocument = document, .onActivate = activate};
    OK(xuiWidgetCreate(context, &root)); OK(xuiSetRootWidget(context, root));
    OK(xuiButtonCreate(context, &control, &button_desc)); OK(xuiWidgetAddChild(root, control));
    OK(xuiWidgetSetRect(control, (xui_rect_t){12, 8, 210, 28}));
    OK(xuiDocumentViewCreate(context, &view_desc, &view)); OK(xuiWidgetAddChild(root, view));
    OK(xuiWidgetSetAccessibleName(view, "Document link focus audit"));
    OK(xuiWidgetSetRect(view, (xui_rect_t){12, 48, 400, 270}));
    OK(xuiLayout(context)); OK(xuiUpdate(context, 0.1f));
    OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, bounds.right, bounds.bottom}));
    REQUIRE(SetWindowPos(window, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_SHOWWINDOW | SWP_NOACTIVATE));
    REQUIRE(GetWindowRect(window, &bounds) && bounds.left >= x && GetForegroundWindow() != window);
    DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
    REQUIRE(length && length < COUNT(executable));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu", executable, (unsigned long long)(UINT_PTR)window) > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION child;
    REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    ULONGLONG start = GetTickCount64();
    DWORD wait, result;
    while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
        REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
        if (GetTickCount64() - start >= 30000) {
            TerminateProcess(child.hProcess, 2);
            REQUIRE(0 && "remote UIA client timed out");
        }
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    REQUIRE(GetExitCodeProcess(child.hProcess, &result));
    CloseHandle(child.hProcess);
    REQUIRE(GetForegroundWindow() != window);
    OK(xuiDestroyChecked(context));
    xuiDocumentRelease(other); xuiDocumentRelease(document);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    return (int)result;
}
