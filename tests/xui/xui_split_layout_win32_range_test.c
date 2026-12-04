/* A private-desktop host and a separate native UIA client. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(e) do { if (!(e)) { \
    fprintf(stderr, "SplitLayout UIA setup line %d: %s\n", __LINE__, #e); ExitProcess(2); \
} } while (0)
#define OK(e) REQUIRE((e) == XUI_OK)
#define HR(e) do { HRESULT h_ = (e); if (FAILED(h_)) { \
    fprintf(stderr, "SplitLayout UIA line %d: %08lx (%s)\n", \
        __LINE__, (unsigned long)h_, #e); ExitProcess(2); \
} } while (0)
#define CHECK(e) do { ++checks; if (!(e)) { \
    ++failures; fprintf(stderr, "FAIL SplitLayout case %d line %d: %s\n", test_case, __LINE__, #e); \
} } while (0)

enum { CONFIGURE = WM_APP + 1, FLUSH, KEY_AT_LIMIT, ACTION_AT_LIMIT, LIFT_LIMIT, READ_STATE };
enum { PIXEL, CONFIG_QUARTERS, CHANGES, VALUE_EVENTS };
static xui_context context;
static xui_widget split, divider;
static int vertical, high, value_events, changes, test_case;
static unsigned checks, failures;

static void on_change(xui_widget sender, int index, void* unused)
{
    (void)unused;
    REQUIRE(sender == split && index == 0);
    ++changes;
}

static void on_accessible_event(xui_context sender, xui_widget widget, const xui_accessibility_event_t* event, void* unused)
{
    (void)unused;
    REQUIRE(sender == context);
    if (widget == divider && event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED) ++value_events;
}

static void flush(void)
{
    OK(xuiLayout(context));
    OK(xuiUpdate(context, 0));
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    switch (message) {
    case CONFIGURE:
        vertical = !!(wp & 1);
        high = !!(wp & 2);
        OK(xuiSplitLayoutSetOrientation(split, vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL));
        OK(xuiSplitLayoutSetPaneFixedSize(split, 0, high ? 176.25f : 70.25f));
        OK(xuiSplitLayoutSetPaneMinSize(split, 0, 90.25f));
        OK(xuiSplitLayoutSetPaneMaxSize(split, 0, 130.75f));
        divider = xuiWidgetGetLastChild(split);
        REQUIRE(divider);
        OK(xuiWidgetSetAccessibleName(divider, "Audit Splitter"));
        flush();
        changes = value_events = 0;
        return 1;
    case FLUSH:
        flush();
        return 1;
    case KEY_AT_LIMIT: {
        uint32_t result = 0;
        int key = vertical ? (high ? XUI_KEY_RIGHT : XUI_KEY_LEFT) : (high ? XUI_KEY_DOWN : XUI_KEY_UP);
        OK(xuiSetFocusWidget(context, divider));
        OK(xuiInputKeyDownEx(context, key, (uint32_t)wp, &result));
        OK(xuiInputKeyUp(context, key, (uint32_t)wp));
        flush();
        return (result & XUI_INPUT_RESULT_CONSUMED) != 0;
    }
    case ACTION_AT_LIMIT:
        OK(xuiWidgetPerformAccessibleAction(divider, 1,
            high ? XUI_ACCESSIBLE_ACTION_INCREMENT : XUI_ACCESSIBLE_ACTION_DECREMENT, NULL));
        flush();
        return 1;
    case LIFT_LIMIT:
        if (high) OK(xuiSplitLayoutSetPaneMaxSize(split, 0, 0));
        else OK(xuiSplitLayoutSetPaneMinSize(split, 0, 0));
        flush();
        return 1;
    case READ_STATE:
        if (wp == CONFIG_QUARTERS) return (LRESULT)llround(xuiSplitLayoutGetPaneFixedSize(split, 0) * 4.0);
        if (wp == CHANGES) return changes;
        if (wp == VALUE_EVENTS) return value_events;
        if (wp == PIXEL) {
            xui_rect_t rect = xuiSplitLayoutGetDividerLayoutRect(split, 0);
            return vertical ? rect.fX : rect.fY;
        }
        return -1;
    default:
        return DefWindowProcW(window, message, wp, lp);
    }
}

static IUIAutomationElement* find_splitter(IUIAutomation* client, IUIAutomationElement* host)
{
    IUIAutomationCondition* condition = NULL;
    IUIAutomationElement* element = NULL;
    VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"Audit Splitter")};
    REQUIRE(name.bstrVal);
    HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, name, &condition));
    VariantClear(&name);
    HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element));
    IUIAutomationCondition_Release(condition);
    REQUIRE(element);
    return element;
}

static long state(HWND window, int field)
{
    return (long)SendMessageW(window, READ_STATE, field, 0);
}

static int client(HWND window)
{
    IUIAutomation* automation = NULL;
    IUIAutomationElement* host = NULL;
    DWORD host_process;
    REQUIRE(GetWindowThreadProcessId(window, &host_process) && host_process != GetCurrentProcessId());
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&automation));
    HR(IUIAutomation_ElementFromHandle(automation, window, &host));
    REQUIRE(host);
    {
        const int at_max = !!(test_case & 2);
        const double edge = at_max ? 131 : 90;
        const double initial = at_max ? 176.25 : 70.25;
        double min, max, value, small, large;
        IUIAutomationRangeValuePattern* range = NULL;
        REQUIRE(SendMessageW(window, CONFIGURE, test_case, 0) == 1);
        IUIAutomationElement* element = find_splitter(automation, host);
        HR(IUIAutomationElement_GetCurrentPattern(element, UIA_RangeValuePatternId, (IUnknown**)&range));
        REQUIRE(range);
        HR(IUIAutomationRangeValuePattern_get_CurrentMinimum(range, &min));
        HR(IUIAutomationRangeValuePattern_get_CurrentMaximum(range, &max));
        HR(IUIAutomationRangeValuePattern_get_CurrentValue(range, &value));
        HR(IUIAutomationRangeValuePattern_get_CurrentSmallChange(range, &small));
        HR(IUIAutomationRangeValuePattern_get_CurrentLargeChange(range, &large));
        CHECK(min == 90 && max == 131);
        CHECK(value == edge && value >= min && value <= max && value == state(window, PIXEL));
        CHECK(small == 8 && large == 24);
        CHECK(IUIAutomationRangeValuePattern_SetValue(range, nextafter(90.0, -INFINITY)) == E_INVALIDARG);
        CHECK(IUIAutomationRangeValuePattern_SetValue(range, nextafter(131.0, INFINITY)) == E_INVALIDARG);
        HRESULT again = IUIAutomationRangeValuePattern_SetValue(range, value);
        CHECK(SUCCEEDED(again));
        CHECK(SUCCEEDED(IUIAutomationRangeValuePattern_SetValue(range, at_max ? 130.9 : 90.1)));
        REQUIRE(SendMessageW(window, FLUSH, 0, 0) == 1);
        CHECK(state(window, CONFIG_QUARTERS) == initial * 4 && state(window, CHANGES) == 0 &&
            state(window, VALUE_EVENTS) == 0);
        CHECK(SendMessageW(window, KEY_AT_LIMIT, 0, 0) == 1);
        CHECK(SendMessageW(window, KEY_AT_LIMIT, XUI_MOD_SHIFT, 0) == 1);
        CHECK(SendMessageW(window, ACTION_AT_LIMIT, 0, 0) == 1);
        CHECK(state(window, PIXEL) == edge && state(window, CONFIG_QUARTERS) == initial * 4);
        CHECK(state(window, CHANGES) == 0 && state(window, VALUE_EVENTS) == 0);
        printf("SplitLayout %s %s: range %.2f..%.2f, value %.2f, round trip %08lx, config %.2f, callbacks %ld/%ld\n",
            test_case & 1 ? "X" : "Y", at_max ? "max" : "min", min, max, value, (unsigned long)again,
            state(window, CONFIG_QUARTERS) / 4.0, state(window, CHANGES), state(window, VALUE_EVENTS));

        REQUIRE(SendMessageW(window, LIFT_LIMIT, 0, 0) == 1);
        CHECK(state(window, PIXEL) == floor(initial + .5));
        long before = state(window, CHANGES), before_events = state(window, VALUE_EVENTS);
        const double target = at_max ? 110 : 115;
        HR(IUIAutomationRangeValuePattern_SetValue(range, target));
        REQUIRE(SendMessageW(window, FLUSH, 0, 0) == 1);
        HR(IUIAutomationRangeValuePattern_get_CurrentValue(range, &value));
        CHECK(value == target && state(window, PIXEL) == target);
        CHECK(state(window, CHANGES) == before + 1 && state(window, VALUE_EVENTS) == before_events + 1);
        IUIAutomationRangeValuePattern_Release(range);
        IUIAutomationElement_Release(element);
    }
    IUIAutomationElement_Release(host);
    IUIAutomation_Release(automation);
    CoUninitialize();
    printf("SplitLayout native RangeValue: %u/%u checks passed\n", checks - failures, checks);
    return failures != 0;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 4 && !strcmp(argv[1], "--client")) {
        test_case = atoi(argv[3]);
        REQUIRE(test_case >= 0 && test_case < 4);
        return client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
    }
    REQUIRE(argc == 2 && strlen(argv[1]) == 1 && argv[1][0] >= '0' && argv[1][0] <= '3');
    test_case = argv[1][0] - '0';
    wchar_t desktop_name[64], executable[MAX_PATH], command[MAX_PATH + 80];
    REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-SplitRange-%lu", GetCurrentProcessId()) > 0);
    HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desktop && SetThreadDesktop(desktop));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
        .lpszClassName = L"XUI.SplitLayout.RangeProbe"};
    REQUIRE(RegisterClassW(&wc));
    HWND window = CreateWindowW(wc.lpszClassName, L"SplitLayout RangeValue",
        WS_OVERLAPPEDWINDOW, 0, 0, 400, 390, NULL, NULL, wc.hInstance, NULL);
    RECT rect;
    REQUIRE(window && GetClientRect(window, &rect));
    xui_test_proxy_state_t proxy;
    xuiTestProxyInit(&proxy);
    OK(xuiCreate(&context));
    OK(xuiSetProxy(context, &proxy.tProxy));
    OK(xuiSetViewportSize(context, rect.right, rect.bottom));
    xui_widget root;
    OK(xuiWidgetCreate(context, &root));
    OK(xuiSetRootWidget(context, root));
    OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
    xui_split_layout_desc_t desc = {.iSize = sizeof(desc), .iPaneCount = 2, .fDividerSize = 6.0f};
    OK(xuiSplitLayoutCreate(context, &split, &desc));
    OK(xuiWidgetAddChild(root, split));
    OK(xuiWidgetSetRect(split, (xui_rect_t){18, 22, 300, 260}));
    OK(xuiSplitLayoutSetPaneMode(split, 0, XUI_SPLIT_PANE_FIXED));
    OK(xuiSplitLayoutSetChange(split, on_change, NULL));
    OK(xuiSetAccessibilityEventCallback(context, on_accessible_event, NULL));
    flush();
    OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, rect.right, rect.bottom}));
    ShowWindow(window, SW_SHOWNOACTIVATE);
    DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
    REQUIRE(length > 0 && length < COUNT(executable));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu %d", executable,
        (unsigned long long)(UINT_PTR)window, test_case) > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
    PROCESS_INFORMATION child;
    REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    ULONGLONG start = GetTickCount64();
    DWORD wait, result;
    while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
        REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
        if (GetTickCount64() - start >= 20000) {
            TerminateProcess(child.hProcess, 2);
            REQUIRE(0 && "remote UIA client timed out");
        }
        MSG message;
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
    REQUIRE(GetExitCodeProcess(child.hProcess, &result));
    CloseHandle(child.hProcess);
    xuiDestroy(context);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    return (int)result;
}
