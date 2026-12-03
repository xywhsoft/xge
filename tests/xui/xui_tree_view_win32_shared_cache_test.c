/* Two TreeViews with overlapping row IDs under one HWND, driven by an out-of-process UIA client. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"
#include "xui_tree_view_cache_probe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { printf("ERROR line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { printf("ERROR line %d: %08lx %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { POPULATE = WM_APP + 1, REORDER, MASK, CLEAR_REPOPULATE, REBIND, SIBLING_CHECKED, ROW_POINT, SCALE_DPI, SCALE_VIEWPORT };
enum { SIBLING_ROWS = 2048 };
static const xui_rect_t client_rect = {0, 0, 480, 200};
static const xui_tree_view_node_t rows[] = {
    {.iId = 0, .iParent = -1, .sText = "Active zero", .bEnabled = 1, .bCheckReserved = 1},
    {.iId = 1, .iParent = -1, .sText = "Active one", .bEnabled = 1, .bCheckReserved = 1}
};

typedef struct fixture {
    xui_context context;
    xui_widget group, active, sibling;
    HWND replacement;
    const xui_tree_cache_probe* cache;
    int failures, scoped_budget;
} fixture;

static void audit(int* failures, const char* label, int pass)
{
    printf("%s: %s\n", label, pass ? "PASS" : "FAIL");
    *failures += !pass;
}

static void cache_step(fixture* f, UINT message, xui_tree_cache_probe before)
{
    xui_tree_cache_probe after = *f->cache;
    const unsigned long long publication = after.publicationVisits - before.publicationVisits;
    const unsigned long long retired = after.retired - before.retired;
    const unsigned long long disconnected = after.disconnected - before.disconnected;
    const unsigned long long state = after.stateVisits - before.stateVisits;
    const char* label = message == POPULATE ? "populate" : message == REORDER ? "reorder" :
        message == MASK ? "mask" : message == CLEAR_REPOPULATE ? "clear+repopulate" : "rebind";
    printf("Cache %s publication=%llu state=%llu retired=%llu disconnected=%llu\n",
        label, publication, state, retired, disconnected);
    if (message == POPULATE)
        audit(&f->failures, "Initial population skips publication scan", publication == 0);
    else if (message == REORDER)
        audit(&f->failures, "Nonempty refresh retains providers", !retired &&
            (f->scoped_budget ? publication == 2 : publication >= 2));
    else if (message == MASK)
        audit(&f->failures, "Inherited state walk exercised", !retired &&
            (f->scoped_budget ? state == 2 : state >= 2));
    else
        audit(&f->failures, message == CLEAR_REPOPULATE ? "Update disconnects only the two retired rows" :
            "Rebind drains its two pending retired rows", retired == 2 && disconnected == 2 &&
            (!f->scoped_budget || publication == 2));
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    fixture* f = (fixture*)GetWindowLongPtrW(window, GWLP_USERDATA);
    if (message == SIBLING_CHECKED) return xuiTreeViewGetNodeChecked(f->sibling, 0);
    if (message == ROW_POINT) {
        xui_accessible_node_t row = {.iSize = sizeof(row)};
        OK(xuiWidgetGetAccessibleNode(f->active, 1, &row));
        const xui_size_t viewport = xuiGetViewportSize(f->context);
        CHECK(viewport.iW > 0 && viewport.iH > 0 && row.tBounds.fW > 0 && row.tBounds.fH > 0);
        return MAKELRESULT((int)((row.tBounds.fX + row.tBounds.fW / 2) * client_rect.fW / viewport.iW),
            (int)((row.tBounds.fY + row.tBounds.fH / 2) * client_rect.fH / viewport.iH));
    }
    if (message == SCALE_DPI || message == SCALE_VIEWPORT) {
        if (message == SCALE_DPI) OK(xuiSetVirtualDpi(f->context, 1.5f));
        else OK(xuiSetViewportSize(f->context, (int)client_rect.fW * 2 / 3, (int)client_rect.fH * 2 / 3));
        OK(xuiLayout(f->context));
        OK(xuiUpdate(f->context, 0));
        return 1;
    }
    if (message < POPULATE || message > REBIND) return DefWindowProcW(window, message, wp, lp);
    const xui_tree_cache_probe before = f->cache ? *f->cache : (xui_tree_cache_probe){0};
    switch (message) {
    case POPULATE:
        OK(xuiTreeViewSetNodes(f->active, rows, ARRAYSIZE(rows)));
        break;
    case REORDER: {
        xui_tree_view_node_t reordered[] = {rows[1], rows[0]};
        reordered[1].bChecked = 1;
        OK(xuiTreeViewSetNodes(f->active, reordered, ARRAYSIZE(reordered)));
        break;
    }
    case MASK:
        OK(xuiWidgetSetEnabled(f->group, !wp));
        break;
    case CLEAR_REPOPULATE: {
        OK(xuiTreeViewClear(f->active));
        if (f->cache) CHECK(f->cache->disconnected == before.disconnected);
        const unsigned long long after_clear = f->cache ? f->cache->publicationVisits : 0;
        OK(xuiTreeViewSetNodes(f->active, rows, ARRAYSIZE(rows)));
        if (f->cache) {
            printf("Cache repopulate publication=%llu\n", f->cache->publicationVisits - after_clear);
            audit(&f->failures, "Repopulation before update skips publication scan",
                f->cache->publicationVisits == after_clear);
        }
        break;
    }
    case REBIND:
        OK(xuiTreeViewSetNodeChecked(f->active, 0, 1));
        OK(xuiTreeViewClear(f->active));
        OK(xuiTreeViewSetNodes(f->active, rows, ARRAYSIZE(rows)));
        if (f->cache) CHECK(f->cache->disconnected == before.disconnected);
        OK(xuiInternalNativeAccessibilityBind(f->context, f->replacement, client_rect));
        ShowWindow(f->replacement, SW_SHOWNOACTIVATE);
        break;
    }
    OK(xuiUpdate(f->context, 0));
    OK(xuiLayout(f->context));
    if (f->cache && !(message == MASK && !wp)) cache_step(f, message, before);
    return message == REBIND ? (LRESULT)f->replacement : 0;
}

static ULONG STDMETHODCALLTYPE listener_ref(IUIAutomationPropertyChangedEventHandler* self)
{
    (void)self;
    return 1;
}

static HRESULT STDMETHODCALLTYPE listener_query(IUIAutomationPropertyChangedEventHandler* self, REFIID iid, void** out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationPropertyChangedEventHandler))
        return E_NOINTERFACE;
    *out = self;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE listener_property(IUIAutomationPropertyChangedEventHandler* self,
    IUIAutomationElement* sender, PROPERTYID property, VARIANT value)
{
    (void)self; (void)sender; (void)property; (void)value;
    return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl listener_vtable = {
    listener_query, listener_ref, listener_ref, listener_property
};
static IUIAutomationPropertyChangedEventHandler listener = {&listener_vtable};

static IUIAutomationElement* find(IUIAutomation* ui, IUIAutomationElement* parent, enum TreeScope scope,
    PROPERTYID property, VARIANT value)
{
    IUIAutomationCondition* cond = NULL;
    IUIAutomationElement* item = NULL;
    HR(IUIAutomation_CreatePropertyCondition(ui, property, value, &cond));
    HR(IUIAutomationElement_FindFirst(parent, scope, cond, &item));
    IUIAutomationCondition_Release(cond);
    CHECK(item);
    return item;
}

static IUIAutomationElement* named(IUIAutomation* ui, IUIAutomationElement* parent, enum TreeScope scope, const wchar_t* name)
{
    VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
    CHECK(value.bstrVal);
    IUIAutomationElement* item = find(ui, parent, scope, UIA_NamePropertyId, value);
    VariantClear(&value);
    return item;
}

static IUIAutomationElement* warm_sibling(IUIAutomation* ui, IUIAutomationElement* sibling, int dense)
{
    VARIANT type = {.vt = VT_I4, .lVal = UIA_TreeItemControlTypeId};
    if (!dense) return find(ui, sibling, TreeScope_Children, UIA_ControlTypePropertyId, type);
    IUIAutomationCondition* cond = NULL;
    IUIAutomationElementArray* items = NULL;
    IUIAutomationElement* first = NULL;
    int count = 0;
    HR(IUIAutomation_CreatePropertyCondition(ui, UIA_ControlTypePropertyId, type, &cond));
    HR(IUIAutomationElement_FindAll(sibling, TreeScope_Children, cond, &items));
    IUIAutomationCondition_Release(cond);
    HR(IUIAutomationElementArray_get_Length(items, &count));
    CHECK(count == SIBLING_ROWS);
    HR(IUIAutomationElementArray_GetElement(items, 0, &first));
    IUIAutomationElementArray_Release(items);
    CHECK(first);
    return first;
}

static IUIAutomationTogglePattern* toggle(IUIAutomationElement* item)
{
    IUIAutomationTogglePattern* pattern = NULL;
    HR(IUIAutomationElement_GetCurrentPattern(item, UIA_TogglePatternId, (IUnknown**)&pattern));
    CHECK(pattern);
    return pattern;
}

static int has_state(IUIAutomationElement* item, IUIAutomationTogglePattern* pattern, int enabled, enum ToggleState checked)
{
    BOOL actual_enabled = FALSE;
    enum ToggleState actual_checked = ToggleState_Indeterminate;
    HR(IUIAutomationElement_get_CurrentIsEnabled(item, &actual_enabled));
    HR(IUIAutomationTogglePattern_get_CurrentToggleState(pattern, &actual_checked));
    return !!actual_enabled == enabled && actual_checked == checked;
}

static int stale(IUIAutomationElement* item, IUIAutomationTogglePattern* pattern)
{
    const HRESULT unavailable = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    BSTR name = NULL;
    HRESULT status = IUIAutomationElement_get_CurrentName(item, &name);
    SysFreeString(name);
    return status == unavailable && IUIAutomationTogglePattern_Toggle(pattern) == unavailable;
}

static int same_id(IUIAutomation* ui, SAFEARRAY* prior, IUIAutomationElement* item)
{
    BOOL same = FALSE;
    SAFEARRAY* current = NULL;
    HR(IUIAutomationElement_GetRuntimeId(item, &current));
    CHECK(current);
    HR(IUIAutomation_CompareRuntimeIds(ui, prior, current, &same));
    SafeArrayDestroy(current);
    return !!same;
}

static IUIAutomationElement* row_at_point(IUIAutomation* ui, HWND window, POINT* screen, RECT* bounds)
{
    const LRESULT packed = SendMessageW(window, ROW_POINT, 0, 0);
    *screen = (POINT){LOWORD(packed), HIWORD(packed)};
    CHECK(ClientToScreen(window, screen));
    IUIAutomationElement* hit = NULL;
    HR(IUIAutomation_ElementFromPoint(ui, *screen, &hit));
    CHECK(hit);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(hit, bounds));
    return hit;
}

static int geometry_client(IUIAutomation* ui, HWND window)
{
    CHECK(SendMessageW(window, POPULATE, 0, 0) == 0);
    int failures = 0;
    POINT point;
    RECT bounds, scaled_bounds;
    IUIAutomationElement* hit = row_at_point(ui, window, &point, &bounds);
    BSTR name = NULL;
    HR(IUIAutomationElement_get_CurrentName(hit, &name));
    audit(&failures, "Cold screen point hits the row before the tree is walked",
        name && !wcscmp(name, L"Active zero") && PtInRect(&bounds, point));
    SysFreeString(name);
    SAFEARRAY* before_id = NULL;
    HR(IUIAutomationElement_GetRuntimeId(hit, &before_id));
    IUIAutomationElement* host = NULL;
    HR(IUIAutomation_ElementFromHandle(ui, window, &host));
    IUIAutomationElement* parent = named(ui, host, TreeScope_Descendants, L"Active tree");
    IUIAutomationElement* walked = named(ui, parent, TreeScope_Children, L"Active zero");
    audit(&failures, "Walking the tree reuses the point hit provider", same_id(ui, before_id, walked));
    CHECK(SendMessageW(window, SCALE_DPI, 0, 0) == 1);
    IUIAutomationElement* scaled = row_at_point(ui, window, &point, &scaled_bounds);
    audit(&failures, "The retained row and scaled screen point agree at 150 percent virtual DPI",
        same_id(ui, before_id, scaled) && PtInRect(&scaled_bounds, point));
    IUIAutomationElement_Release(scaled);
    CHECK(SendMessageW(window, SCALE_VIEWPORT, 0, 0) == 1);
    RECT viewport_bounds;
    IUIAutomationElement* resized = row_at_point(ui, window, &point, &viewport_bounds);
    audit(&failures, "A changed host-to-viewport scale transforms bounds and hit testing together",
        same_id(ui, before_id, resized) && PtInRect(&viewport_bounds, point) &&
        viewport_bounds.right - viewport_bounds.left > scaled_bounds.right - scaled_bounds.left &&
        viewport_bounds.bottom - viewport_bounds.top > scaled_bounds.bottom - scaled_bounds.top);
    IUIAutomationElement_Release(resized);
    IUIAutomationElement_Release(walked);
    IUIAutomationElement_Release(parent);
    IUIAutomationElement_Release(host);
    SafeArrayDestroy(before_id);
    IUIAutomationElement_Release(hit);
    printf("Shared cache geometry assertions: %d/4\n", 4 - failures);
    return failures ? 1 : 0;
}

static int client(HWND window, int dense, int geometry)
{
    DWORD provider_pid = 0;
    CHECK(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
    printf("Shared HWND: provider PID=%lu client PID=%lu sibling model=%d warm=%s\n",
        provider_pid, GetCurrentProcessId(), SIBLING_ROWS, dense ? "all" : "first");
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    IUIAutomation* ui = NULL;
    IUIAutomationElement *host = NULL, *new_host = NULL;
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&ui));
    if (geometry) {
        int result = geometry_client(ui, window);
        IUIAutomation_Release(ui);
        CoUninitialize();
        return result;
    }
    HR(IUIAutomation_ElementFromHandle(ui, window, &host));
    IUIAutomationElement* active = named(ui, host, TreeScope_Descendants, L"Active tree");
    IUIAutomationElement* sibling = named(ui, host, TreeScope_Descendants, L"Sibling tree");
    IUIAutomationElement* other = warm_sibling(ui, sibling, dense);
    IUIAutomationTogglePattern* other_toggle = toggle(other);
    SAFEARRAY *other_id = NULL, *old_id = NULL, *fresh_id = NULL;
    HR(IUIAutomationElement_GetRuntimeId(other, &other_id));
    PROPERTYID property = UIA_IsEnabledPropertyId;
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(ui, other, TreeScope_Element, NULL, &listener, &property, 1));
    int failures = 0;

    CHECK(SendMessageW(window, POPULATE, 0, 0) == 0);
    IUIAutomationElement* old = named(ui, active, TreeScope_Children, L"Active zero");
    IUIAutomationElement* second = named(ui, active, TreeScope_Children, L"Active one");
    IUIAutomationElement_Release(second);
    IUIAutomationTogglePattern* old_toggle = toggle(old);
    HR(IUIAutomationElement_GetRuntimeId(old, &old_id));
    audit(&failures, "The same row ID in different trees has distinct provider identity", !same_id(ui, other_id, old));
    CHECK(SendMessageW(window, REORDER, 0, 0) == 0);
    IUIAutomationElement* reordered = named(ui, active, TreeScope_Children, L"Active zero");
    audit(&failures, "Reorder retains active row and changes only its Toggle state",
        same_id(ui, old_id, reordered) && has_state(old, old_toggle, 1, ToggleState_On) &&
        has_state(other, other_toggle, 1, ToggleState_Off));
    CHECK(SendMessageW(window, MASK, 1, 0) == 0);
    audit(&failures, "Inherited disable is isolated to the active tree",
        has_state(old, old_toggle, 0, ToggleState_On) && has_state(other, other_toggle, 1, ToggleState_Off));
    CHECK(SendMessageW(window, MASK, 0, 0) == 0);
    CHECK(SendMessageW(window, CLEAR_REPOPULATE, 0, 0) == 0);
    IUIAutomationElement* fresh = named(ui, active, TreeScope_Children, L"Active zero");
    second = named(ui, active, TreeScope_Children, L"Active one");
    IUIAutomationElement_Release(second);
    IUIAutomationTogglePattern* fresh_toggle = toggle(fresh);
    HR(IUIAutomationElement_GetRuntimeId(fresh, &fresh_id));
    audit(&failures, "Clear and repopulate retires old row and does not reuse its identity",
        stale(old, old_toggle) && !same_id(ui, old_id, fresh) && has_state(fresh, fresh_toggle, 1, ToggleState_Off));
    HR(IUIAutomationTogglePattern_Toggle(other_toggle));
    audit(&failures, "Sibling handle and action survive the active tree update",
        same_id(ui, other_id, other) && SendMessageW(window, SIBLING_CHECKED, 0, 0) == 1 &&
        has_state(fresh, fresh_toggle, 1, ToggleState_Off));
    HWND replacement = (HWND)SendMessageW(window, REBIND, 0, 0);
    CHECK(replacement && replacement != window);
    HR(IUIAutomation_ElementFromHandle(ui, replacement, &new_host));
    IUIAutomationElement* new_active = named(ui, new_host, TreeScope_Descendants, L"Active tree");
    IUIAutomationElement* new_row = named(ui, new_active, TreeScope_Children, L"Active zero");
    IUIAutomationTogglePattern* new_toggle = toggle(new_row);
    audit(&failures, "Rebind invalidates old active and sibling properties and actions",
        stale(fresh, fresh_toggle) && stale(other, other_toggle));
    audit(&failures, "Rebound row has new identity and no stale Toggle state",
        !same_id(ui, fresh_id, new_row) && has_state(new_row, new_toggle, 1, ToggleState_Off));
    HR(IUIAutomationTogglePattern_Toggle(new_toggle));
    audit(&failures, "Rebound action targets only the active tree",
        has_state(new_row, new_toggle, 1, ToggleState_On) && SendMessageW(replacement, SIBLING_CHECKED, 0, 0) == 1);

    HR(IUIAutomation_RemoveAllEventHandlers(ui));
    SafeArrayDestroy(fresh_id);
    SafeArrayDestroy(old_id);
    SafeArrayDestroy(other_id);
    IUIAutomationTogglePattern_Release(new_toggle);
    IUIAutomationTogglePattern_Release(fresh_toggle);
    IUIAutomationTogglePattern_Release(old_toggle);
    IUIAutomationTogglePattern_Release(other_toggle);
    IUIAutomationElement_Release(new_row);
    IUIAutomationElement_Release(new_active);
    IUIAutomationElement_Release(new_host);
    IUIAutomationElement_Release(fresh);
    IUIAutomationElement_Release(reordered);
    IUIAutomationElement_Release(old);
    IUIAutomationElement_Release(other);
    IUIAutomationElement_Release(sibling);
    IUIAutomationElement_Release(active);
    IUIAutomationElement_Release(host);
    IUIAutomation_Release(ui);
    CoUninitialize();
    printf("Shared cache native assertions: %d/8\n", 8 - failures);
    return failures ? 1 : 0;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 5 && !strcmp(argv[1], "--client"))
        return client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), atoi(argv[3]), atoi(argv[4]));
    const int geometry = argc == 2 && !strcmp(argv[1], "--geometry");
    CHECK(geometry || (argc >= 2 && argc <= 3 && (!strcmp(argv[1], "--sparse") || !strcmp(argv[1], "--dense"))));
    const int scoped_budget = argc == 3 && !strcmp(argv[2], "--scoped-budget");
    CHECK(argc != 3 || scoped_budget || !strcmp(argv[2], "--counters"));
    const int dense = !strcmp(argv[1], "--dense");
    wchar_t desktop_name[80];
    swprintf(desktop_name, ARRAYSIZE(desktop_name), L"XUI.TreeView.SharedCache.%lu", GetCurrentProcessId());
    HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    CHECK(desktop && SetThreadDesktop(desktop));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    fixture f = {.scoped_budget = scoped_budget};
    HANDLE mapping = NULL;
    if (argc == 3) {
        wchar_t name[80];
        xui_tree_cache_probe_name(name);
        mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*f.cache), name);
        CHECK(mapping && GetLastError() != ERROR_ALREADY_EXISTS);
        f.cache = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(*f.cache));
        CHECK(f.cache);
    }
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
        .lpszClassName = L"XUI.TreeView.SharedCache"};
    CHECK(RegisterClassW(&wc));
    HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Shared cache",
        WS_OVERLAPPEDWINDOW, 20, 20, 520, 240, NULL, NULL, wc.hInstance, NULL);
    f.replacement = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Rebound cache",
        WS_OVERLAPPEDWINDOW, 20, 280, 520, 240, NULL, NULL, wc.hInstance, NULL);
    CHECK(window && f.replacement);
    SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)&f);
    SetWindowLongPtrW(f.replacement, GWLP_USERDATA, (LONG_PTR)&f);
    xui_test_proxy_state_t proxy;
    xuiTestProxyInit(&proxy);
    OK(xuiCreate(&f.context));
    OK(xuiSetProxy(f.context, &proxy.tProxy));
    OK(xuiSetViewportSize(f.context, client_rect.fW, client_rect.fH));
    xui_widget root;
    OK(xuiWidgetCreate(f.context, &root));
    OK(xuiSetRootWidget(f.context, root));
    OK(xuiWidgetCreate(f.context, &f.group));
    OK(xuiWidgetAddChild(root, f.group));
    OK(xuiWidgetSetRect(f.group, (xui_rect_t){5, 5, 220, 180}));
    OK(xuiTreeViewCreate(f.context, &f.active, NULL));
    OK(xuiWidgetAddChild(f.group, f.active));
    OK(xuiWidgetSetRect(f.active, (xui_rect_t){0, 0, 215, 175}));
    OK(xuiWidgetSetAccessibleName(f.active, "Active tree"));
    OK(xuiTreeViewCreate(f.context, &f.sibling, NULL));
    OK(xuiWidgetAddChild(root, f.sibling));
    OK(xuiWidgetSetRect(f.sibling, (xui_rect_t){235, 5, 220, 180}));
    OK(xuiWidgetSetAccessibleName(f.sibling, "Sibling tree"));
    xui_tree_view_node_t* sibling_rows = calloc(SIBLING_ROWS, sizeof(*sibling_rows));
    CHECK(sibling_rows);
    for (int i = 0; i < SIBLING_ROWS; ++i)
        sibling_rows[i] = (xui_tree_view_node_t){.iId = i, .iParent = -1,
            .sText = "Sibling row", .bEnabled = 1, .bCheckReserved = 1};
    OK(xuiTreeViewSetNodes(f.sibling, sibling_rows, SIBLING_ROWS));
    free(sibling_rows);
    OK(xuiLayout(f.context));
    OK(xuiUpdate(f.context, 0));
    OK(xuiInternalNativeAccessibilityBind(f.context, window, client_rect));
    ShowWindow(window, SW_SHOWNOACTIVATE);
    CHECK(GetForegroundWindow() != window);

    wchar_t exe[MAX_PATH], command[MAX_PATH + 64];
    DWORD length = GetModuleFileNameW(NULL, exe, ARRAYSIZE(exe));
    CHECK(length && length < ARRAYSIZE(exe));
    CHECK(swprintf(command, ARRAYSIZE(command), L"\"%ls\" --client %llu %d %d", exe,
        (unsigned long long)(UINT_PTR)window, dense, geometry) > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
    PROCESS_INFORMATION child;
    CHECK(CreateProcessW(exe, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    DWORD started = GetTickCount(), result;
    while (WaitForSingleObject(child.hProcess, 0) == WAIT_TIMEOUT) {
        if (GetTickCount() - started >= 60000u) {
            TerminateProcess(child.hProcess, 2);
            WaitForSingleObject(child.hProcess, 5000);
            CHECK(0 && "UIA client timed out");
        }
        CHECK(MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
        MSG message;
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
    CHECK(GetExitCodeProcess(child.hProcess, &result));
    CloseHandle(child.hProcess);
    OK(xuiDestroyChecked(f.context));
    DestroyWindow(f.replacement);
    DestroyWindow(window);
    CoUninitialize();
    if (f.cache) {
        printf("Shared cache counter assertions: %d/6\n", 6 - f.failures);
        UnmapViewOfFile(f.cache);
        CloseHandle(mapping);
    }
    return result ? (int)result : f.failures ? 1 : 0;
}
