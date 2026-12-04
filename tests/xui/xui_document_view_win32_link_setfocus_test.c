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
#define REQUIRE(e) do { if (!(e)) { fprintf(stderr, "setup line %d: %s (Win32 %lu)\n", __LINE__, #e, GetLastError()); ExitProcess(2); } } while (0)
#define HR(e) do { HRESULT h = (e); if (FAILED(h)) { fprintf(stderr, "HRESULT %08lx at line %d: %s\n", (unsigned long)h, __LINE__, #e); ExitProcess(2); } } while (0)
#define OK(e) REQUIRE((e) == XUI_OK)

enum { CONTROL = WM_APP + 1, KEY, FLUSH, OBSERVE, DISABLE, REBIND, REENTER, NEST };
enum { BUTTON, DOC, FIRST, ALIAS, NEIGHBOR, DISTANT, PLAIN, FRESH, NESTED_DOC, NAMES };
static const wchar_t* const names[NAMES] = {
    L"SetFocus control", L"SetFocus document", L"First-", L"Alias", L"Neighbor", L"Far", L"Plain block", L"Fresh",
    L"SetFocus nested document"
};
static xui_context context;
static xui_widget button, view, root_widget, scroll_host;
static xui_document original, other;
static unsigned checks, failures, activations, focus_notifications;
static xui_doc_range_t selection;
static char last_destination[128];
static xui_text_measure_proc measure;
static xui_text_shape_proc shape;
static int reenter;
static DWORD provider_pid;
static volatile LONG focus_events[NAMES];

static void check(const char* label, int passed)
{
    ++checks;
    failures += !passed;
    printf("%s: %s\n", label, passed ? "PASS" : "FAIL");
}

static void activate(xui_widget widget, xui_doc_node_id id, const char* destination, void* user)
{
    (void)user;
    REQUIRE(widget == view && id && destination);
    snprintf(last_destination, sizeof(last_destination), "%s", destination);
    ++activations;
}

static void observe(xui_context c, xui_widget w, const xui_accessibility_event_t* event, void* user)
{
    (void)user;
    if (event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED && w == view && xuiGetFocusWidget(c) == w)
        ++focus_notifications;
}

static void change_focus_during_reveal(void)
{
    if (reenter == 1) {
        reenter = 2;
        OK(xuiSetFocusWidget(context, button));
    }
}

static int measure_reentry(xui_proxy proxy, const xui_text_item_t* item, xui_vec2_t* size)
{
    change_focus_during_reveal();
    return measure(proxy, item, size);
}

static int shape_reentry(xui_proxy proxy, const xui_text_item_t* item, xui_text_shape_t* out)
{
    change_focus_during_reveal();
    return shape(proxy, item, out);
}

static LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case CONTROL:
        OK(xuiSetFocusWidget(context, button));
        if (wp) return 1;
        break;
    case KEY:
        OK(xuiInputKeyDown(context, (int)wp, (uint32_t)lp));
        OK(xuiDispatchPendingEvents(context));
        OK(xuiInputKeyUp(context, (int)wp, (uint32_t)lp));
        break;
    case OBSERVE: {
        xui_doc_range_t current = {0};
        double x, y;
        OK(xuiDocumentViewGetSelection(view, &current));
        OK(xuiDocumentViewGetScroll(view, &x, &y));
        switch (wp) {
        case 0: return focus_notifications;
        case 1: return activations;
        case 2: return !memcmp(&current, &selection, sizeof(current));
        case 3: return y > 0;
        case 4: return !strcmp(last_destination, "https://example.invalid/far");
        case 5: case 6: case 7: {
            float host_x, host_y;
            OK(xuiScrollViewGetOffset(scroll_host, &host_x, &host_y));
            printf("  nested native focus: outer Y=%.1f, document Y=%.1f\n", host_y, y);
            if (wp == 7) return host_y < 80 && y < 80;
            return wp == 5 ? host_y > 800 && y == 0 : host_y > 0 && y > 0;
        }
        }
        return 0;
    }
    case DISABLE: OK(xuiWidgetSetEnabled(view, (int)wp)); break;
    case REBIND: OK(xuiDocumentViewSetDocument(view, other)); break;
    case NEST: {
        const xui_scroll_view_desc_t scroll = {.iSize = sizeof(scroll)};
        const xui_doc_view_desc_t doc = {.iSize = sizeof(doc), .pDocument = original,
            .onActivate = activate, .bAutoHeight = wp == 0, .bDisableSelection = 1};
        OK(xuiSetFocusWidget(context, button));
        xuiWidgetDestroy(view);
        if (scroll_host) xuiWidgetDestroy(scroll_host);
        OK(xuiScrollViewCreate(context, &scroll_host, &scroll));
        OK(xuiWidgetAddChild(root_widget, scroll_host));
        OK(xuiWidgetSetRect(scroll_host, (xui_rect_t){12, 48, 380, 160}));
        OK(xuiScrollViewSetContentSize(scroll_host, 340, 2500));
        xui_widget content = xuiScrollViewGetContentWidget(scroll_host);
        OK(xuiWidgetSetLayoutType(content, XUI_LAYOUT_MANUAL));
        OK(xuiDocumentViewCreate(context, &doc, &view));
        OK(xuiWidgetAddChild(content, view));
        OK(xuiWidgetSetAccessibleName(view, "SetFocus nested document"));
        OK(xuiWidgetSetRect(view, (xui_rect_t){0, 0, 340, wp == 0 ? 2500 : 240}));
        OK(xuiLayout(context));
        break;
    }
    case REENTER: {
        xui_document_snapshot snapshot;
        xui_doc_node_id far_block, far_link;
        xui_doc_node_info_t root = {.iSize = sizeof(root)};
        double x, y;
        OK(xuiDocumentViewSetDocument(view, original));
        OK(xuiSetFocusWidget(context, view));
        OK(xuiDispatchPendingEvents(context));
        OK(xuiUpdate(context, 0));
        OK(xuiDocumentAcquireSnapshot(original, &snapshot));
        OK(xuiDocumentSnapshotGetNode(snapshot, 1, &root));
        OK(xuiDocumentSnapshotGetChild(snapshot, 1, root.iChildCount - 1, &far_block));
        OK(xuiDocumentSnapshotGetChild(snapshot, far_block, 0, &far_link));
        xuiDocumentSnapshotRelease(snapshot);
        reenter = 1;
        int result = xuiWidgetPerformAccessibleAction(view, far_link, XUI_ACCESSIBLE_ACTION_FOCUS, NULL);
        int called = reenter == 2;
        reenter = 0;
        OK(xuiDocumentViewGetScroll(view, &x, &y));
        printf("  reveal reentry: called=%d result=%d scroll=%.1f\n", called, result, y);
        return called && result != XUI_OK && xuiGetFocusWidget(context) == button && y == 0;
    }
    case FLUSH: break;
    default: return DefWindowProcW(window, msg, wp, lp);
    }
    OK(xuiDispatchPendingEvents(context));
    OK(xuiUpdate(context, 0));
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
    (void)self;
    if (sender && SUCCEEDED(IUIAutomationElement_get_CachedProcessId(sender, &pid)) && (DWORD)pid == provider_pid &&
        SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name) {
        for (int i = 0; i < NAMES; ++i)
            if (!wcscmp(name, names[i])) InterlockedIncrement(&focus_events[i]);
    }
    SysFreeString(name);
    return S_OK;
}

static IUIAutomationFocusChangedEventHandlerVtbl sink_vtbl = {sink_query, sink_ref, sink_ref, sink_focus};
static IUIAutomationFocusChangedEventHandler sink = {&sink_vtbl};

static LONG event_count(int target)
{ return InterlockedCompareExchange(&focus_events[target], 0, 0); }

static void event_snapshot(LONG* out)
{
    for (int i = 0; i < NAMES; ++i) out[i] = event_count(i);
}

static int event_matches(const LONG* before, int target)
{
    ULONGLONG until = GetTickCount64() + 1000;
    while (target >= 0 && event_count(target) == before[target] && GetTickCount64() < until) Sleep(10);
    Sleep(80);
    for (int i = 0; i < NAMES; ++i)
        if (event_count(i) != before[i] + (i == target)) return 0;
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
    if ((target >= FIRST && target <= DISTANT) || target == FRESH) {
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
    if (!element) fprintf(stderr, "UIA element not found: %ls\n", names[target]);
    REQUIRE(element);
    return element;
}

static int focused(IUIAutomationElement* element)
{
    BOOL value = FALSE;
    HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &value));
    return !!value;
}

static int focusable(IUIAutomationElement* element)
{
    BOOL value = FALSE;
    HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(element, &value));
    return !!value;
}

static HRESULT set_focus(IUIAutomationElement* element, int target)
{
    HRESULT result = IUIAutomationElement_SetFocus(element);
    printf("  SetFocus(%ls) = %08lx\n", names[target], (unsigned long)result);
    return result;
}

static int offscreen(IUIAutomationElement* element)
{
    BOOL value = FALSE;
    HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &value));
    return !!value;
}

static int run_client(HWND window)
{
    IUIAutomation* client = NULL;
    IUIAutomationCacheRequest* cache = NULL;
    IUIAutomationElement *host = NULL, *nodes[NAMES] = {0};
    LONG before[NAMES];
    wchar_t desktop[64];
    REQUIRE(GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof(desktop), NULL));
    REQUIRE(!wcsncmp(desktop, L"XUI-Document-SetFocus-", 22));
    REQUIRE(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
    HR(IUIAutomation_ElementFromHandle(client, window, &host));
    REQUIRE(host);
    for (int i = BUTTON; i <= PLAIN; ++i) nodes[i] = find(client, i <= DOC ? host : nodes[DOC], i);
    HR(IUIAutomation_CreateCacheRequest(client, &cache));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
    HR(IUIAutomation_AddFocusChangedEventHandler(client, cache, &sink));

    event_snapshot(before);
    REQUIRE(SendMessageW(window, CONTROL, 0, 0));
    int observable = event_matches(before, BUTTON);
    check("control has native focus before SetFocus", focused(nodes[BUTTON]));
    int canonical = 1;
    for (int i = FIRST; i <= PLAIN; ++i) {
        int actual = focusable(nodes[i]);
        if (actual != (i != ALIAS && i != PLAIN)) printf("  unexpected focusable(%ls) = %d\n", names[i], actual);
        canonical &= actual == (i != ALIAS && i != PLAIN);
    }
    check("only canonical active links advertise keyboard focus", canonical);
    check("far hyperlink starts outside the viewport", offscreen(nodes[DISTANT]));
    LONG_PTR notifications = SendMessageW(window, OBSERVE, 0, 0);
    event_snapshot(before);
    HRESULT result = set_focus(nodes[DISTANT], DISTANT);
    check("UIA SetFocus immediately focuses the requested hyperlink", SUCCEEDED(result) && focused(nodes[DISTANT]) &&
        !focused(nodes[FIRST]) && !focused(nodes[DOC]) && !focused(nodes[BUTTON]));
    REQUIRE(SendMessageW(window, FLUSH, 0, 0));
    check("focus entry reveals the hyperlink and does not replace it with the first link", focused(nodes[DISTANT]) &&
        !offscreen(nodes[DISTANT]) && SendMessageW(window, OBSERVE, 3, 0));
    check("focus entry publishes one DocumentView notification", SendMessageW(window, OBSERVE, 0, 0) == notifications + 1);
    if (observable) check("focus entry publishes only the requested native event", event_matches(before, DISTANT));
    check("SetFocus preserves selection and does not invoke", SendMessageW(window, OBSERVE, 2, 0) &&
        !SendMessageW(window, OBSERVE, 1, 0));

    notifications = SendMessageW(window, OBSERVE, 0, 0);
    event_snapshot(before);
    result = set_focus(nodes[DISTANT], DISTANT);
    REQUIRE(SendMessageW(window, FLUSH, 0, 0));
    check("repeated SetFocus does not duplicate notification or activation", SUCCEEDED(result) && focused(nodes[DISTANT]) &&
        SendMessageW(window, OBSERVE, 0, 0) == notifications && !SendMessageW(window, OBSERVE, 1, 0));
    if (observable) check("repeated SetFocus is silent in UIA", event_matches(before, -1));
    result = set_focus(nodes[ALIAS], ALIAS);
    HRESULT plain = set_focus(nodes[PLAIN], PLAIN);
    REQUIRE(SendMessageW(window, FLUSH, 0, 0));
    check("continuation and plain content cannot steal focus", FAILED(result) && FAILED(plain) && focused(nodes[DISTANT]));

    REQUIRE(SendMessageW(window, CONTROL, 1, 0));
    result = set_focus(nodes[DISTANT], DISTANT);
    REQUIRE(SendMessageW(window, FLUSH, 0, 0));
    check("an older queued blur cannot discard the exact new focus", SUCCEEDED(result) && focused(nodes[DISTANT]));

    REQUIRE(SendMessageW(window, KEY, XUI_KEY_ENTER, 0));
    check("Enter still activates the exact focused link once", SendMessageW(window, OBSERVE, 1, 0) == 1 &&
        SendMessageW(window, OBSERVE, 4, 0) && focused(nodes[DISTANT]));
    REQUIRE(SendMessageW(window, KEY, XUI_KEY_TAB, XUI_MOD_SHIFT));
    check("Shift+Tab resumes at the preceding link", focused(nodes[NEIGHBOR]));
    result = set_focus(nodes[FIRST], FIRST);
    REQUIRE(SendMessageW(window, FLUSH, 0, 0));
    check("UIA can move focus within the already focused view", SUCCEEDED(result) && focused(nodes[FIRST]));
    REQUIRE(SendMessageW(window, KEY, XUI_KEY_TAB, 0));
    check("Tab skips the continuation of the canonical label", focused(nodes[NEIGHBOR]) && !focused(nodes[ALIAS]));

    REQUIRE(SendMessageW(window, DISABLE, 0, 0));
    check("disabled link rejects native SetFocus", FAILED(IUIAutomationElement_SetFocus(nodes[DISTANT])) && !focused(nodes[DISTANT]));
    REQUIRE(SendMessageW(window, DISABLE, 1, 0));
    REQUIRE(SendMessageW(window, CONTROL, 0, 0));
    REQUIRE(SendMessageW(window, REBIND, 0, 0));
    check("retired link rejects native SetFocus", FAILED(IUIAutomationElement_SetFocus(nodes[DISTANT])) && focused(nodes[BUTTON]));
    nodes[FRESH] = find(client, host, FRESH);
    result = set_focus(nodes[FRESH], FRESH);
    REQUIRE(SendMessageW(window, FLUSH, 0, 0));
    check("replacement link can acquire native focus", SUCCEEDED(result) && focused(nodes[FRESH]));
    check("reentrant focus change during reveal keeps the newer focus and scroll", SendMessageW(window, REENTER, 0, 0));

    REQUIRE(SendMessageW(window, NEST, 0, 0));
    nodes[NESTED_DOC] = find(client, host, NESTED_DOC);
    IUIAutomationElement* nested = find(client, nodes[NESTED_DOC], DISTANT);
    result = set_focus(nested, DISTANT);
    REQUIRE(SendMessageW(window, FLUSH, 0, 0));
    check("auto-height focus reveals the link in its scroll host after the focus bubble", SUCCEEDED(result) &&
        focused(nested) && !offscreen(nested) && SendMessageW(window, OBSERVE, 5, 0));
    IUIAutomationElement_Release(nested);

    REQUIRE(SendMessageW(window, NEST, 1, 0));
    IUIAutomationElement* fixed_doc = find(client, host, NESTED_DOC);
    nested = find(client, fixed_doc, DISTANT);
    const LONG_PTR prior_activations = SendMessageW(window, OBSERVE, 1, 0);
    result = set_focus(nested, DISTANT);
    REQUIRE(SendMessageW(window, FLUSH, 0, 0));
    check("fixed-height SetFocus brings the exact link into both viewports without invoking it",
        SUCCEEDED(result) && focused(nested) && !offscreen(nested) &&
        SendMessageW(window, OBSERVE, 6, 0) && SendMessageW(window, OBSERVE, 1, 0) == prior_activations);
    IUIAutomationElement* upper = find(client, fixed_doc, NEIGHBOR);
    REQUIRE(offscreen(upper));
    result = set_focus(upper, NEIGHBOR);
    REQUIRE(SendMessageW(window, FLUSH, 0, 0));
    check("SetFocus within the fixed-height view scrolls its clipped ancestor to the new link",
        SUCCEEDED(result) && focused(upper) && !offscreen(upper) &&
        SendMessageW(window, OBSERVE, 7, 0) && SendMessageW(window, OBSERVE, 1, 0) == prior_activations);
    IUIAutomationElement_Release(upper);
    IUIAutomationElement_Release(nested);
    IUIAutomationElement_Release(fixed_doc);

    HR(IUIAutomation_RemoveFocusChangedEventHandler(client, &sink));
    IUIAutomationCacheRequest_Release(cache);
    for (int i = 0; i < NAMES; ++i) IUIAutomationElement_Release(nodes[i]);
    IUIAutomationElement_Release(host);
    IUIAutomation_Release(client);
    CoUninitialize();
    printf("DocumentView UIA SetFocus: %u checks, %u failures; private desktop native callbacks %s\n",
        checks, failures, observable ? "checked" : "unavailable (XUI notifications checked)");
    return failures != 0;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 3 && !strcmp(argv[1], "--client"))
        return run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
    REQUIRE(argc == 1);
    wchar_t desktop_name[64], executable[MAX_PATH], command[MAX_PATH + 80];
    REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-Document-SetFocus-%lu", GetCurrentProcessId()) > 0);
    HDESK previous = GetThreadDesktop(GetCurrentThreadId());
    HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desktop && SetThreadDesktop(desktop));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.DocumentView.SetFocus"};
    REQUIRE(RegisterClassW(&wc));
    HWND window = CreateWindowW(wc.lpszClassName, L"Private DocumentView SetFocus", WS_OVERLAPPEDWINDOW,
        0, 0, 500, 400, NULL, NULL, wc.hInstance, NULL);
    RECT bounds;
    REQUIRE(window && GetClientRect(window, &bounds));

    xui_test_proxy_state_t proxy;
    xui_font font;
    const xui_doc_desc_t model = {.iSize = sizeof(model), .iProfile = XUI_DOCUMENT_MARKDOWN};
    char source[4096] = "[First-**Alias**](https://example.invalid/first)\n\n[Neighbor](https://example.invalid/next)\n\nPlain block\n\n";
    for (int i = 0; i < 40; ++i) strcat(source, "Viewport padding.\n\n");
    strcat(source, "[Far](https://example.invalid/far)\n");
    const char replacement[] = "[Fresh](https://example.invalid/fresh)\n";
    xuiTestProxyInit(&proxy);
    measure = proxy.tProxy.textMeasure;
    proxy.tProxy.textMeasure = measure_reentry;
    shape = proxy.tProxy.textShape;
    proxy.tProxy.textShape = shape_reentry;
    OK(xuiCreate(&context)); OK(xuiSetProxy(context, &proxy.tProxy));
    OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0));
    OK(xuiSetDefaultFont(context, font)); OK(xuiSetViewportSize(context, bounds.right, bounds.bottom));
    OK(xuiDocumentCreate(&model, &original)); OK(xuiDocumentCreate(&model, &other));
    OK(xuiDocumentLoadMarkdown(original, source, strlen(source)));
    OK(xuiDocumentLoadMarkdown(other, replacement, sizeof(replacement) - 1));
    const xui_button_desc_t button_desc = {.iSize = sizeof(button_desc), .sText = "SetFocus control"};
    const xui_doc_view_desc_t view_desc = {.iSize = sizeof(view_desc), .pDocument = original, .onActivate = activate};
    OK(xuiWidgetCreate(context, &root_widget)); OK(xuiSetRootWidget(context, root_widget));
    OK(xuiButtonCreate(context, &button, &button_desc)); OK(xuiWidgetAddChild(root_widget, button));
    OK(xuiWidgetSetRect(button, (xui_rect_t){12, 8, 210, 28}));
    OK(xuiDocumentViewCreate(context, &view_desc, &view)); OK(xuiWidgetAddChild(root_widget, view));
    OK(xuiWidgetSetAccessibleName(view, "SetFocus document"));
    OK(xuiWidgetSetRect(view, (xui_rect_t){12, 48, 380, 160}));
    OK(xuiEditSetSelection(view, 1, 5)); OK(xuiDocumentViewGetSelection(view, &selection));
    OK(xuiSetAccessibilityEventCallback(context, observe, NULL));
    OK(xuiLayout(context)); OK(xuiUpdate(context, 0));
    OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, bounds.right, bounds.bottom}));
    ShowWindow(window, SW_SHOWNOACTIVATE);
    SetFocus(window);
    REQUIRE(GetFocus() == window);

    DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
    REQUIRE(length && length < COUNT(executable));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu", executable, (unsigned long long)(UINT_PTR)window) > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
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
    OK(xuiDestroyChecked(context));
    xuiDocumentRelease(other); xuiDocumentRelease(original);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    /* UIAutomationCore can leave a thread window alive until process exit. */
    if (SetThreadDesktop(previous)) CloseDesktop(desktop);
    return (int)result;
}
