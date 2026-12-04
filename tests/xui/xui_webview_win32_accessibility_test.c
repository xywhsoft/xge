/* An independent UIA client for a real WebView2 hosted by XUI. */
#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "xge.h"
#include "xui.h"

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "WebView UIA line %d: %s\n", __LINE__, #expr); goto done; \
} } while (0)

enum { WIDTH = 420, HEIGHT = 220, AUDIT_STEP = WM_APP + 103 };
enum { MOVE_WEBVIEW = 1, HIDE_WEBVIEW, SHOW_WEBVIEW, CLOSE_WEBVIEW };
static const wchar_t desktop_prefix[] = L"XUI-WebView-UIA-";
static const wchar_t shell_name[] = L"XUI native fixture button";
static const wchar_t page_name[] = L"XUI browser fixture button";
static const wchar_t activated_name[] = L"XUI browser fixture activated";
static const wchar_t input_name[] = L"XUI browser fixture input";
static xui_context context;
static xui_widget webview;
static int navigated, page_failed, host_result = 2;
static HANDLE client;
static HWND window;

static HANDLE spawn(const wchar_t* mode, HWND parent, wchar_t* desktop)
{
    wchar_t path[MAX_PATH], command[MAX_PATH + 80];
    DWORD length = GetModuleFileNameW(NULL, path, COUNT(path));
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop};
    PROCESS_INFORMATION child;
    if (!length || length >= COUNT(path) || swprintf(command, COUNT(command), L"\"%ls\" %ls %llu",
            path, mode, (unsigned long long)(UINT_PTR)parent) < 0 ||
            !CreateProcessW(path, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child))
        return NULL;
    CloseHandle(child.hThread);
    return child.hProcess;
}

static int step(HWND parent, WPARAM action)
{
    DWORD_PTR accepted = 0;
    return SendMessageTimeoutW(parent, AUDIT_STEP, action, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK,
        3000, &accepted) && accepted == 1;
}

static IUIAutomationElement* find(IUIAutomation* ui, IUIAutomationElement* host, const wchar_t* name)
{
    VARIANT value;
    IUIAutomationCondition* condition = NULL;
    IUIAutomationElement* element = NULL;
    VariantInit(&value);
    value.vt = VT_BSTR;
    value.bstrVal = SysAllocString(name);
    if (value.bstrVal && SUCCEEDED(IUIAutomation_CreatePropertyCondition(ui, UIA_NamePropertyId, value, &condition))) {
        (void)IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element);
        IUIAutomationCondition_Release(condition);
    }
    VariantClear(&value);
    return element;
}

static IUIAutomationElement* wait_for(IUIAutomation* ui, IUIAutomationElement* host, const wchar_t* name)
{
    ULONGLONG deadline = GetTickCount64() + 5000;
    do {
        IUIAutomationElement* element = find(ui, host, name);
        if (element) return element;
        Sleep(30);
    } while (GetTickCount64() < deadline);
    return NULL;
}

static int set_and_read_value(IUIAutomationElement* element)
{
    IUIAutomationValuePattern* pattern = NULL;
    BSTR actual = NULL;
    BOOL read_only = TRUE;
    int changed = 0;
    if (SUCCEEDED(IUIAutomationElement_GetCurrentPattern(element, UIA_ValuePatternId, (IUnknown**)&pattern)) &&
        pattern && SUCCEEDED(IUIAutomationValuePattern_get_CurrentIsReadOnly(pattern, &read_only)) && !read_only &&
        SUCCEEDED(IUIAutomationValuePattern_SetValue(pattern, L"native UIA value"))) {
        ULONGLONG deadline = GetTickCount64() + 5000;
        do {
            if (SUCCEEDED(IUIAutomationValuePattern_get_CurrentValue(pattern, &actual)) && actual)
                changed = !wcscmp(actual, L"native UIA value");
            SysFreeString(actual);
            actual = NULL;
            if (!changed) Sleep(30);
        } while (!changed && GetTickCount64() < deadline);
    }
    if (pattern) IUIAutomationValuePattern_Release(pattern);
    return changed;
}

static int from_other_process(HWND parent)
{
    IUIAutomation* ui = NULL;
    IUIAutomationElement *host = NULL, *shell = NULL, *button = NULL, *state = NULL, *input = NULL;
    IUIAutomationInvokePattern* invoke = NULL;
    DWORD provider_pid = 0;
    CONTROLTYPEID kind = 0;
    RECT first, moved, host_before, host_after;
    BOOL offscreen;
    int result = 2;
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    REQUIRE(SUCCEEDED(com));
    REQUIRE(GetWindowThreadProcessId(parent, &provider_pid) && provider_pid != GetCurrentProcessId());
    REQUIRE(SUCCEEDED(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&ui)));
    REQUIRE(SUCCEEDED(IUIAutomation_ElementFromHandle(ui, parent, &host)) && host);
    REQUIRE((shell = wait_for(ui, host, shell_name)) != NULL);
    HWND browser = FindWindowExW(parent, NULL, L"Static", NULL);
    REQUIRE(browser && GetWindowRect(browser, &host_before));
    button = wait_for(ui, host, page_name);
    if (!button) {
        IUIAutomationElement* native_child = NULL;
        if (SUCCEEDED(IUIAutomation_ElementFromHandle(ui, browser, &native_child)) && native_child) {
            IUIAutomationElement* direct = find(ui, native_child, page_name);
            fprintf(stderr, "Browser button discoverable from native child: %s\n", direct ? "yes" : "no");
            if (direct) IUIAutomationElement_Release(direct);
            IUIAutomationElement_Release(native_child);
        }
    }
    REQUIRE(button && SUCCEEDED(IUIAutomationElement_get_CurrentControlType(button, &kind)) && kind == UIA_ButtonControlTypeId);
    puts("PASS native XUI and HTML buttons are discoverable from the same application HWND");
    REQUIRE((input = wait_for(ui, host, input_name)) != NULL &&
        SUCCEEDED(IUIAutomationElement_get_CurrentControlType(input, &kind)) && kind == UIA_EditControlTypeId &&
        set_and_read_value(input));
    IUIAutomationElement_Release(input);
    input = NULL;
    puts("PASS out-of-process Value can write and read the real HTML input");
    REQUIRE(SUCCEEDED(IUIAutomationElement_get_CurrentBoundingRectangle(button, &first)) &&
        first.right > first.left && first.bottom > first.top);
    REQUIRE(SUCCEEDED(IUIAutomationElement_GetCurrentPattern(button, UIA_InvokePatternId, (IUnknown**)&invoke)) &&
        invoke && SUCCEEDED(IUIAutomationInvokePattern_Invoke(invoke)));
    REQUIRE((state = wait_for(ui, host, activated_name)) != NULL);
    puts("PASS out-of-process Invoke changes the real page");
    REQUIRE(step(parent, MOVE_WEBVIEW) && GetWindowRect(browser, &host_after));
    REQUIRE(host_after.left > host_before.left && host_after.top > host_before.top);
    ULONGLONG deadline = GetTickCount64() + 5000;
    do {
        REQUIRE(SUCCEEDED(IUIAutomationElement_get_CurrentBoundingRectangle(state, &moved)));
        if (moved.left - first.left == host_after.left - host_before.left &&
            moved.top - first.top == host_after.top - host_before.top) break;
        Sleep(30);
    } while (GetTickCount64() < deadline);
    REQUIRE(moved.left - first.left == host_after.left - host_before.left &&
        moved.top - first.top == host_after.top - host_before.top);
    puts("PASS retained browser element follows the native viewport move");
    REQUIRE(step(parent, HIDE_WEBVIEW) && !IsWindowVisible(browser));
    IUIAutomationElement* hidden = find(ui, host, activated_name);
    if (hidden) {
        HRESULT status = IUIAutomationElement_get_CurrentIsOffscreen(hidden, &offscreen);
        IUIAutomationElement_Release(hidden);
        REQUIRE(SUCCEEDED(status) && offscreen);
    }
    REQUIRE(step(parent, SHOW_WEBVIEW) && IsWindowVisible(browser));
    IUIAutomationElement_Release(state);
    state = wait_for(ui, host, activated_name);
    REQUIRE(state && SUCCEEDED(IUIAutomationElement_get_CurrentIsOffscreen(state, &offscreen)) && !offscreen);
    puts("PASS hidden browser content leaves the visible tree and returns on reshow");
    REQUIRE(step(parent, CLOSE_WEBVIEW) && !IsWindow(browser));
    REQUIRE(FAILED(IUIAutomationInvokePattern_Invoke(invoke)));
    IUIAutomationElement_Release(state);
    state = find(ui, host, activated_name);
    REQUIRE(!state);
    IUIAutomationElement_Release(shell);
    shell = find(ui, host, shell_name);
    REQUIRE(shell);
    puts("PASS closing the browser removes its page without retiring the XUI sibling");
    result = 0;
done:
    if (input) IUIAutomationElement_Release(input);
    if (invoke) IUIAutomationInvokePattern_Release(invoke);
    if (state) IUIAutomationElement_Release(state);
    if (button) IUIAutomationElement_Release(button);
    if (shell) IUIAutomationElement_Release(shell);
    if (host) IUIAutomationElement_Release(host);
    if (ui) IUIAutomation_Release(ui);
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}

static void on_webview(xui_widget widget, int event, int32_t error, void* user)
{
    static const char html[] = "<!doctype html><title>XUI UIA fixture</title>"
        "<button style='position:absolute;top:20px;left:18px;width:185px;height:30px' "
        "onclick=\"this.textContent='XUI browser fixture activated'\">XUI browser fixture button</button>"
        "<input aria-label='XUI browser fixture input' value='initial' "
        "style='position:absolute;top:65px;left:18px;width:175px'>";
    (void)user;
    if (event == XUI_WEBVIEW_EVENT_READY)
        page_failed = xuiWebViewLoadHtml(widget, html, sizeof(html) - 1) != XUI_OK;
    else if (event == XUI_WEBVIEW_EVENT_NAVIGATION_COMPLETE) navigated = 1;
    else if (event == XUI_WEBVIEW_EVENT_FAILED || event == XUI_WEBVIEW_EVENT_NAVIGATION_FAILED) {
        fprintf(stderr, "WebView UIA browser event failed: 0x%08lx\n", (unsigned long)(uint32_t)error);
        page_failed = 1;
    }
}

static LRESULT CALLBACK observe(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    (void)data;
    if (message == AUDIT_STEP) {
        int status = XUI_ERROR_INVALID_ARGUMENT;
        if (wp == MOVE_WEBVIEW) status = xuiWidgetSetRect(webview, (xui_rect_t){72, 78, 240, 120});
        else if (wp == HIDE_WEBVIEW || wp == SHOW_WEBVIEW) status = xuiWidgetSetVisible(webview, wp == SHOW_WEBVIEW);
        else if (wp == CLOSE_WEBVIEW) status = xuiWebViewClose(webview);
        return status == XUI_OK && xuiLayout(context) == XUI_OK && xuiUpdate(context, 0) == XUI_OK;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(hwnd, observe, id);
    return DefSubclassProc(hwnd, message, wp, lp);
}

static int frame(void* argument)
{
    static unsigned frames;
    wchar_t* desktop = argument;
    if (!context) {
        xui_widget root, shell;
        const xui_context_desc_t create = {.iSize = sizeof(create), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
        const xui_button_desc_t action = {.iSize = sizeof(action), .sText = "XUI native fixture button"};
        const xui_webview_desc_t browser = {.iSize = sizeof(browser), .onEvent = on_webview};
        xui_proxy_t proxy = xuiProxyXge();
        window = (HWND)xgePlatformNativeHandle();
        REQUIRE(window && xuiCreateEx(&create, &context) == XUI_OK && xuiSetProxy(context, &proxy) == XUI_OK &&
            xuiSetViewportSize(context, WIDTH, HEIGHT) == XUI_OK &&
            xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
            xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
        REQUIRE(xuiButtonCreate(context, &shell, &action) == XUI_OK && xuiWidgetAddChild(root, shell) == XUI_OK &&
            xuiWidgetSetRect(shell, (xui_rect_t){10, 10, 180, 30}) == XUI_OK &&
            xuiWebViewCreate(context, &webview, &browser) == XUI_OK && xuiWidgetAddChild(root, webview) == XUI_OK &&
            xuiWidgetSetRect(webview, (xui_rect_t){32, 54, 240, 120}) == XUI_OK &&
            SetWindowSubclass(window, observe, 1, 0) && xuiWebViewInitializeAsync(webview) == XUI_OK);
    }
    REQUIRE(++frames <= 2400 && !page_failed && xuiProxyXgePumpInput(context) == XUI_OK &&
        xuiLayout(context) == XUI_OK && xuiUpdate(context, .016f) == XUI_OK);
    if (!client && navigated) REQUIRE((client = spawn(L"--client", window, desktop)) != NULL);
    if (client && WaitForSingleObject(client, 0) == WAIT_OBJECT_0) {
        DWORD code;
        if (GetExitCodeProcess(client, &code)) host_result = (int)code;
        xgeQuit();
    }
    REQUIRE(xgeBegin() == XGE_OK);
    xgeClear(0xffffffff);
    REQUIRE(xgeEnd() == XGE_OK);
    return XGE_OK;
done:
    xgeQuit();
    return XGE_ERROR;
}

int main(int argc, char** argv)
{
    wchar_t desktop[64];
    if (argc == 3 && !strcmp(argv[1], "--client"))
        return from_other_process((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
    if (argc == 3 && !strcmp(argv[1], "--host")) {
        if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
                desktop, sizeof(desktop), NULL) ||
                wcsncmp(desktop, desktop_prefix, COUNT(desktop_prefix) - 1) != 0) return 2;
        const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .sTitle = "XUI WebView accessibility",
            .iRunMode = XGE_RUN_GAME_LOOP, .iTargetFPS = 60};
        if (xgeInit(&desc) != XGE_OK) return 2;
        if (xgeRun(frame, desktop) != XGE_OK) host_result = 2;
        if (client) {
            if (WaitForSingleObject(client, 0) != WAIT_OBJECT_0) TerminateProcess(client, 2);
            CloseHandle(client);
        }
        if (context) xuiDestroy(context);
        xgeUnit();
        return host_result;
    }
    if (argc != 1 || swprintf(desktop, COUNT(desktop), L"%ls%lu", desktop_prefix, GetCurrentProcessId()) < 0)
        return 2;
    HDESK area = CreateDesktopW(desktop, NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!area) return 2;
    HANDLE host = spawn(L"--host", NULL, desktop);
    DWORD status = 2;
    if (host) {
        if (WaitForSingleObject(host, 60000) == WAIT_OBJECT_0) (void)GetExitCodeProcess(host, &status);
        else TerminateProcess(host, 2);
        CloseHandle(host);
    }
    CloseDesktop(area);
    return (int)status;
}
