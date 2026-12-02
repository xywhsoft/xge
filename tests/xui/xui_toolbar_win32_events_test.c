#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "toolbar events line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "toolbar events line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { CONTROL = WM_APP + 1, SET_CHECKED, SET_ENABLED, READ_CHECKED, PRESS_KEY, BATCH, SET_ROOT_ENABLED,
    READ_STATE_EVENTS, CLICK_ITEM, REPLACE_ON_INVOKE, READ_COMMAND, SHRINK, READ_MORE, FOCUS_TOOLBAR, READ_FOCUS_EVENTS };
enum { AUDIT_CONTROL, AUDIT_TOGGLE, AUDIT_COMMAND, AUDIT_NEIGHBOR, AUDIT_TOOLBAR, AUDIT_REPLACEMENT, AUDIT_MORE, AUDIT_TOTAL };
static const wchar_t* const names[] = {L"Toolbar audit baseline", L"Audit snap", L"Audit align", L"Audit rulers",
    L"Audit toolbar", L"Audit rotate", L"More commands"};
static xui_context context;
static xui_widget toolbar, control;
static int state_events, focus_events, replace_on_invoke, command_calls, last_value, more_calls;

static xui_toolbar_item_t command_items[] = {
    {.sText = "Audit snap", .iType = XUI_TOOLBAR_ITEM_TOGGLE, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 10},
    {.sText = "Audit align", .iType = XUI_TOOLBAR_ITEM_BUTTON, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 20},
    {.sText = "Audit rulers", .iType = XUI_TOOLBAR_ITEM_TOGGLE, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 30}
};

static void on_select(xui_widget widget, int index, int value, void* user)
{
    (void)user;
    CHECK(widget == toolbar);
    ++command_calls;
    last_value = value;
    if (replace_on_invoke) {
        CHECK(index == 1 && (value == 20 || value == 21));
        replace_on_invoke = 0;
        command_items[index].sText = value == 20 ? "Audit rotate" : "Audit align";
        command_items[index].iValue = value == 20 ? 21 : 20;
        OK(xuiToolbarSetItems(widget, command_items, COUNT(command_items)));
    }
}

static void on_more(xui_widget widget, int first, int count, void* user)
{
    (void)user;
    CHECK(widget == toolbar && first >= 0 && count > 0);
    ++more_calls;
}

static void on_accessibility_event(xui_context owner, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
    (void)owner;
    (void)user;
    if (widget != toolbar) return;
    if (event->iType == XUI_ACCESSIBLE_EVENT_STATE_CHANGED) {
        CHECK(event->iNodeId == 1);
        ++state_events;
    } else if (event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED) ++focus_events;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case CONTROL:
        OK(xuiWidgetSetAccessibleName(control, "Toolbar audit listening"));
        break;
    case SET_CHECKED:
        OK(xuiToolbarSetItemChecked(toolbar, (int)wparam, (int)lparam));
        break;
    case SET_ENABLED:
        OK(xuiToolbarSetItemEnabled(toolbar, (int)wparam, (int)lparam));
        break;
    case READ_CHECKED:
        return xuiToolbarGetItemChecked(toolbar, (int)wparam);
    case PRESS_KEY: {
        const int key = wparam ? (int)wparam : XUI_KEY_SPACE;
        OK(xuiInputKeyDown(context, key, 0));
        OK(xuiDispatchPendingEvents(context));
        OK(xuiInputKeyUp(context, key, 0));
        OK(xuiDispatchPendingEvents(context));
        break;
    }
    case BATCH: {
        xui_call_scope_t scope = {0};
        OK(xuiCallScopeBegin(context, &scope));
        OK(xuiToolbarSetItemChecked(toolbar, 2, 0));
        OK(xuiWidgetSetEnabled(toolbar, 0));
        OK(xuiCallScopeEnd(&scope));
        break;
    }
    case SET_ROOT_ENABLED:
        OK(xuiWidgetSetEnabled(toolbar, wparam != 0));
        break;
    case READ_STATE_EVENTS:
        return state_events;
    case CLICK_ITEM: {
        xui_rect_t item = xuiToolbarGetItemRect(toolbar, (int)wparam);
        const xui_rect_t world = xuiWidgetGetWorldRect(toolbar);
        CHECK(item.fW > 0 && item.fH > 0);
        const int x = (int)(world.fX + item.fX + item.fW / 2);
        const int y = (int)(world.fY + item.fY + item.fH / 2);
        OK(xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
        OK(xuiDispatchPendingEvents(context));
        if (lparam) {
            OK(xuiInputPointerMove(context, x, y + 100, XUI_POINTER_BUTTON_LEFT));
            OK(xuiDispatchPendingEvents(context));
        }
        OK(xuiInputPointerUp(context, x, lparam ? y + 100 : y, XUI_POINTER_BUTTON_LEFT, 0));
        OK(xuiDispatchPendingEvents(context));
        break;
    }
    case REPLACE_ON_INVOKE:
        replace_on_invoke = 1;
        break;
    case READ_COMMAND:
        return wparam ? last_value : command_calls;
    case SHRINK:
        OK(xuiWidgetSetRect(toolbar, (xui_rect_t){12, 12, 100, 40}));
        OK(xuiLayout(context));
        break;
    case READ_MORE:
        return more_calls;
    case FOCUS_TOOLBAR:
        OK(xuiSetFocusWidget(context, toolbar));
        OK(xuiDispatchPendingEvents(context));
        break;
    case READ_FOCUS_EVENTS:
        return focus_events;
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
    OK(xuiUpdate(context, 0));
    return 1;
}

typedef struct property_sink {
    IUIAutomationPropertyChangedEventHandler iface;
    LONG refs;
} property_sink;

typedef struct invoke_sink {
    IUIAutomationEventHandler iface;
    LONG refs;
} invoke_sink;

typedef struct entry {
    PROPERTYID property;
    VARTYPE type;
    int value;
    int sender;
} entry;

static SRWLOCK journal_lock = SRWLOCK_INIT;
static entry journal[64];
static size_t journal_count;
static DWORD provider_pid;
static unsigned failures;

static ULONG STDMETHODCALLTYPE sink_addref(IUIAutomationPropertyChangedEventHandler* p)
{ return (ULONG)InterlockedIncrement(&((property_sink*)p)->refs); }

static ULONG STDMETHODCALLTYPE sink_release(IUIAutomationPropertyChangedEventHandler* p)
{ return (ULONG)InterlockedDecrement(&((property_sink*)p)->refs); }

static HRESULT STDMETHODCALLTYPE sink_query(IUIAutomationPropertyChangedEventHandler* p, REFIID iid, void** out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationPropertyChangedEventHandler)) return E_NOINTERFACE;
    *out = p;
    sink_addref(p);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE property_changed(IUIAutomationPropertyChangedEventHandler* p,
    IUIAutomationElement* sender, PROPERTYID id, VARIANT value)
{
    BSTR name = NULL;
    int pid = 0, source = -1;
    (void)p;
    if (FAILED(IUIAutomationElement_get_CachedProcessId(sender, &pid)) || (DWORD)pid != provider_pid)
        return S_OK;
    if (id == UIA_NamePropertyId) {
        if (value.vt != VT_BSTR || !value.bstrVal || wcscmp(value.bstrVal, L"Toolbar audit listening")) return S_OK;
        source = AUDIT_CONTROL;
    } else if (SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name) {
        for (int i = AUDIT_TOGGLE; i < AUDIT_TOTAL; ++i) {
            if (!wcscmp(name, names[i])) { source = i; break; }
        }
        SysFreeString(name);
    }
    int data = value.vt == VT_BOOL ? value.boolVal == VARIANT_TRUE : value.vt == VT_I4 ? value.lVal : 0;
    AcquireSRWLockExclusive(&journal_lock);
    CHECK(journal_count < COUNT(journal));
    journal[journal_count++] = (entry){id, value.vt, data, source};
    ReleaseSRWLockExclusive(&journal_lock);
    return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl sink_vtbl = {sink_query, sink_addref, sink_release, property_changed};
static property_sink sink = {{&sink_vtbl}, 1};

static ULONG STDMETHODCALLTYPE invoke_addref(IUIAutomationEventHandler* p)
{ return (ULONG)InterlockedIncrement(&((invoke_sink*)p)->refs); }

static ULONG STDMETHODCALLTYPE invoke_release(IUIAutomationEventHandler* p)
{ return (ULONG)InterlockedDecrement(&((invoke_sink*)p)->refs); }

static HRESULT STDMETHODCALLTYPE invoke_query(IUIAutomationEventHandler* p, REFIID iid, void** out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationEventHandler)) return E_NOINTERFACE;
    *out = p;
    invoke_addref(p);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE invoked(IUIAutomationEventHandler* p, IUIAutomationElement* sender, EVENTID id)
{
    static const VARIANT empty = {0};
    (void)p;
    return property_changed(&sink.iface, sender, id, empty);
}

static IUIAutomationEventHandlerVtbl invoke_vtbl = {invoke_query, invoke_addref, invoke_release, invoked};
static invoke_sink invoke_handler = {{&invoke_vtbl}, 1};

static size_t cursor(void)
{
    AcquireSRWLockShared(&journal_lock);
    const size_t count = journal_count;
    ReleaseSRWLockShared(&journal_lock);
    return count;
}

static void expect_events(const char* label, size_t before, const entry* expected, size_t count)
{
    const ULONGLONG start = GetTickCount64();
    while (cursor() < before + count && GetTickCount64() - start < 900) Sleep(10);
    Sleep(120);
    AcquireSRWLockShared(&journal_lock);
    const size_t seen = journal_count - before;
    bool pass = seen == count;
    for (size_t i = 0; pass && i < count; ++i) {
        const entry* e = &expected[i];
        size_t matches = 0;
        for (size_t j = before; j < journal_count; ++j)
            if (journal[j].property == e->property && journal[j].type == e->type &&
                journal[j].value == e->value && journal[j].sender == e->sender) ++matches;
        pass = matches == 1;
    }
    printf("%s: received %zu expected %zu", label, seen, count);
    for (size_t i = before; i < journal_count; ++i)
        printf(" [property=%d type=%d value=%d sender=%d]", journal[i].property, journal[i].type, journal[i].value, journal[i].sender);
    printf(" %s\n", pass ? "PASS" : "FAIL");
    if (!pass) ++failures;
    ReleaseSRWLockShared(&journal_lock);
}

static void expect(const char* label, size_t before, PROPERTYID property, VARTYPE type, int value, int sender, size_t count)
{
    const entry expected = {property, type, value, sender};
    expect_events(label, before, &expected, count);
}

static DWORD_PTR send_audit(HWND wnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    DWORD_PTR reply = 0;
    CHECK(SendMessageTimeoutW(wnd, message, wparam, lparam, SMTO_ABORTIFHUNG, 5000, &reply));
    return reply;
}

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* root, int index)
{
    IUIAutomationCondition* condition = NULL;
    IUIAutomationElement* element = NULL;
    VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(names[index])};
    CHECK(name.bstrVal);
    HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, name, &condition));
    HR(IUIAutomationElement_FindFirst(root, TreeScope_Descendants, condition, &element));
    VariantClear(&name);
    IUIAutomationCondition_Release(condition);
    CHECK(element);
    return element;
}

static IUIAutomationInvokePattern* invoke_pattern(IUIAutomationElement* element)
{
    IUIAutomationInvokePattern* pattern = NULL;
    HR(IUIAutomationElement_GetCurrentPatternAs(element, UIA_InvokePatternId, &IID_IUIAutomationInvokePattern, (void**)&pattern));
    CHECK(pattern);
    return pattern;
}

static void expect_focus(HWND window, const char* label, IUIAutomationElement* from, IUIAutomationElement* to,
    DWORD_PTR before, DWORD_PTR expected)
{
    BOOL from_focused, to_focused;
    HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(from, &from_focused));
    HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(to, &to_focused));
    const DWORD_PTR delta = send_audit(window, READ_FOCUS_EVENTS, 0, 0) - before;
    const bool pass = !from_focused && to_focused && delta == expected;
    printf("%s: prior=%d current=%d application events=%llu (expected %llu) %s\n", label,
        !!from_focused, !!to_focused, (unsigned long long)delta, (unsigned long long)expected, pass ? "PASS" : "FAIL");
    if (!pass) ++failures;
}

static void check_focus(HWND window, IUIAutomationElement* first, IUIAutomationElement* command)
{
    CHECK(send_audit(window, SET_ENABLED, 1, 1) == 1);
    CHECK(send_audit(window, FOCUS_TOOLBAR, 0, 0) == 1);
    CHECK(send_audit(window, PRESS_KEY, XUI_KEY_HOME, 0) == 1);
    DWORD_PTR before = send_audit(window, READ_FOCUS_EVENTS, 0, 0);
    CHECK(send_audit(window, PRESS_KEY, XUI_KEY_RIGHT, 0) == 1);
    expect_focus(window, "arrow moves virtual focus", first, command, before, 1);
    before = send_audit(window, READ_FOCUS_EVENTS, 0, 0);
    CHECK(send_audit(window, SET_ENABLED, 1, 0) == 1);
    expect_focus(window, "disabled target moves virtual focus", command, first, before, 1);
    before = send_audit(window, READ_FOCUS_EVENTS, 0, 0);
    CHECK(send_audit(window, SET_ENABLED, 1, 1) == 1);
    expect_focus(window, "enabling another command keeps focus", command, first, before, 0);
}

static void check_invokes(HWND window, IUIAutomation* client, IUIAutomationElement* root, IUIAutomationElement* command,
    IUIAutomationCacheRequest* cache)
{
    CHECK(send_audit(window, SET_ENABLED, 1, 1) == 1);
    HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Invoke_InvokedEventId, root, TreeScope_Subtree, cache, &invoke_handler.iface));
    IUIAutomationInvokePattern* native = invoke_pattern(command);
    const DWORD_PTR initial = send_audit(window, READ_COMMAND, 0, 0);
    size_t before = cursor();
    HR(IUIAutomationInvokePattern_Invoke(native));
    expect("native Invoke", before, UIA_Invoke_InvokedEventId, VT_EMPTY, 0, AUDIT_COMMAND, 1);
    CHECK(send_audit(window, READ_COMMAND, 0, 0) == initial + 1);

    before = cursor();
    CHECK(send_audit(window, CLICK_ITEM, 1, 0) == 1);
    expect("mouse Invoke", before, UIA_Invoke_InvokedEventId, VT_EMPTY, 0, AUDIT_COMMAND, 1);
    CHECK(send_audit(window, READ_COMMAND, 0, 0) == initial + 2);
    before = cursor();
    CHECK(send_audit(window, PRESS_KEY, XUI_KEY_ENTER, 0) == 1);
    expect("keyboard Invoke", before, UIA_Invoke_InvokedEventId, VT_EMPTY, 0, AUDIT_COMMAND, 1);
    CHECK(send_audit(window, READ_COMMAND, 0, 0) == initial + 3);
    before = cursor();
    CHECK(send_audit(window, CLICK_ITEM, 1, 1) == 1);
    expect("mouse cancellation", before, 0, 0, 0, 0, 0);
    CHECK(send_audit(window, READ_COMMAND, 0, 0) == initial + 3);
    before = cursor();
    CHECK(send_audit(window, CLICK_ITEM, 0, 0) == 1);
    expect("toggle is not Invoke", before, 0, 0, 0, 0, 0);
    CHECK(send_audit(window, READ_COMMAND, 0, 0) == initial + 4);

    before = cursor();
    CHECK(send_audit(window, REPLACE_ON_INVOKE, 0, 0) == 1);
    CHECK(send_audit(window, CLICK_ITEM, 1, 0) == 1);
    expect("mouse Invoke replaces its own item", before, UIA_Invoke_InvokedEventId, VT_EMPTY, 0, AUDIT_COMMAND, 1);
    CHECK(send_audit(window, READ_COMMAND, 0, 0) == initial + 5 && send_audit(window, READ_COMMAND, 1, 0) == 20);
    IUIAutomationInvokePattern_Release(native);
    IUIAutomationElement* replacement = find(client, root, AUDIT_REPLACEMENT);
    native = invoke_pattern(replacement);
    before = cursor();
    CHECK(send_audit(window, REPLACE_ON_INVOKE, 0, 0) == 1);
    HR(IUIAutomationInvokePattern_Invoke(native));
    expect("native Invoke replaces its own item", before, UIA_Invoke_InvokedEventId, VT_EMPTY, 0, AUDIT_REPLACEMENT, 1);
    CHECK(send_audit(window, READ_COMMAND, 0, 0) == initial + 6 && send_audit(window, READ_COMMAND, 1, 0) == 21);
    IUIAutomationInvokePattern_Release(native);
    IUIAutomationElement_Release(replacement);

    CHECK(send_audit(window, SHRINK, 0, 0) == 1);
    IUIAutomationElement* more = find(client, root, AUDIT_MORE);
    native = invoke_pattern(more);
    before = cursor();
    HR(IUIAutomationInvokePattern_Invoke(native));
    expect("native More", before, UIA_Invoke_InvokedEventId, VT_EMPTY, 0, AUDIT_MORE, 1);
    CHECK(send_audit(window, READ_MORE, 0, 0) == 1);
    before = cursor();
    CHECK(send_audit(window, PRESS_KEY, XUI_KEY_END, 0) == 1);
    CHECK(send_audit(window, PRESS_KEY, XUI_KEY_ENTER, 0) == 1);
    expect("keyboard More", before, UIA_Invoke_InvokedEventId, VT_EMPTY, 0, AUDIT_MORE, 1);
    CHECK(send_audit(window, READ_MORE, 0, 0) == 2);
    IUIAutomationInvokePattern_Release(native);
    IUIAutomationElement_Release(more);
    HR(IUIAutomation_RemoveAllEventHandlers(client));
}

static int run_client(HWND window)
{
    IUIAutomation* client = NULL;
    IUIAutomationElement *root = NULL, *toggle = NULL, *command = NULL, *neighbor = NULL;
    IUIAutomationCacheRequest* cache = NULL;
    IUIAutomationTogglePattern* pattern = NULL;
    BOOL enabled;
    enum ToggleState checked;
    PROPERTYID properties[] = {UIA_NamePropertyId, UIA_ToggleToggleStatePropertyId, UIA_IsEnabledPropertyId};
    CHECK(GetWindowThreadProcessId(window, &provider_pid) && provider_pid && provider_pid != GetCurrentProcessId());
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
    HR(IUIAutomation_ElementFromHandle(client, window, &root));
    CHECK(root);
    toggle = find(client, root, AUDIT_TOGGLE);
    command = find(client, root, AUDIT_COMMAND);
    neighbor = find(client, root, AUDIT_NEIGHBOR);
    HR(IUIAutomationElement_GetCurrentPatternAs(toggle, UIA_TogglePatternId, &IID_IUIAutomationTogglePattern, (void**)&pattern));
    CHECK(pattern);
    HR(IUIAutomationTogglePattern_get_CurrentToggleState(pattern, &checked));
    CHECK(checked == ToggleState_Off);
    HR(IUIAutomation_CreateCacheRequest(client, &cache));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, root, TreeScope_Subtree, cache, &sink.iface, properties, COUNT(properties)));

    size_t before = cursor();
    CHECK(send_audit(window, CONTROL, 0, 0) == 1);
    expect("control event", before, UIA_NamePropertyId, VT_BSTR, 0, AUDIT_CONTROL, 1);
    if (failures) return 3;
    before = cursor();
    CHECK(send_audit(window, SET_CHECKED, 0, 1) == 1);
    expect("programmatic check", before, UIA_ToggleToggleStatePropertyId, VT_I4, ToggleState_On, AUDIT_TOGGLE, 1);
    HR(IUIAutomationTogglePattern_get_CurrentToggleState(pattern, &checked));
    CHECK(checked == ToggleState_On);
    before = cursor();
    CHECK(send_audit(window, SET_CHECKED, 0, 1) == 1);
    expect("same check", before, 0, 0, 0, 0, 0);

    before = cursor();
    HR(IUIAutomationTogglePattern_Toggle(pattern));
    expect("native Toggle", before, UIA_ToggleToggleStatePropertyId, VT_I4, ToggleState_Off, AUDIT_TOGGLE, 1);
    CHECK(send_audit(window, READ_CHECKED, 0, 0) == 0);
    before = cursor();
    CHECK(send_audit(window, SET_CHECKED, 2, 1) == 1);
    expect("neighbor check", before, UIA_ToggleToggleStatePropertyId, VT_I4, ToggleState_On, AUDIT_NEIGHBOR, 1);
    before = cursor();
    CHECK(send_audit(window, PRESS_KEY, 0, 0) == 1);
    expect("keyboard toggle", before, UIA_ToggleToggleStatePropertyId, VT_I4, ToggleState_On, AUDIT_TOGGLE, 1);
    CHECK(send_audit(window, READ_CHECKED, 0, 0) == 1);

    before = cursor();
    CHECK(send_audit(window, SET_ENABLED, 1, 0) == 1);
    expect("disable", before, UIA_IsEnabledPropertyId, VT_BOOL, 0, AUDIT_COMMAND, 1);
    HR(IUIAutomationElement_get_CurrentIsEnabled(command, &enabled));
    CHECK(!enabled);
    before = cursor();
    CHECK(send_audit(window, SET_ENABLED, 1, 0) == 1);
    expect("same disable", before, 0, 0, 0, 0, 0);
    before = cursor();
    CHECK(send_audit(window, SET_ENABLED, 1, 1) == 1);
    expect("enable", before, UIA_IsEnabledPropertyId, VT_BOOL, 1, AUDIT_COMMAND, 1);
    HR(IUIAutomationElement_get_CurrentIsEnabled(command, &enabled));
    CHECK(enabled);

    const DWORD_PTR app_events = send_audit(window, READ_STATE_EVENTS, 0, 0);
    const entry batch[] = {{UIA_ToggleToggleStatePropertyId, VT_I4, ToggleState_Off, AUDIT_NEIGHBOR},
        {UIA_IsEnabledPropertyId, VT_BOOL, 0, AUDIT_TOOLBAR}};
    before = cursor();
    CHECK(send_audit(window, BATCH, 0, 0) == 1);
    expect_events("same-scope item and root change", before, batch, COUNT(batch));
    CHECK(send_audit(window, READ_STATE_EVENTS, 0, 0) == app_events + 1);
    HR(IUIAutomationElement_get_CurrentIsEnabled(command, &enabled));
    CHECK(!enabled);
    before = cursor();
    CHECK(send_audit(window, SET_ENABLED, 1, 0) == 1);
    expect("item remains effectively disabled", before, 0, 0, 0, 0, 0);
    before = cursor();
    CHECK(send_audit(window, SET_ROOT_ENABLED, 1, 0) == 1);
    expect("root re-enabled", before, UIA_IsEnabledPropertyId, VT_BOOL, 1, AUDIT_TOOLBAR, 1);
    HR(IUIAutomationElement_get_CurrentIsEnabled(command, &enabled));
    CHECK(!enabled);

    HR(IUIAutomation_RemoveAllEventHandlers(client));
    check_focus(window, toggle, command);
    check_invokes(window, client, root, command, cache);
    IUIAutomationTogglePattern_Release(pattern);
    IUIAutomationCacheRequest_Release(cache);
    IUIAutomationElement_Release(neighbor);
    IUIAutomationElement_Release(command);
    IUIAutomationElement_Release(toggle);
    IUIAutomationElement_Release(root);
    IUIAutomation_Release(client);
    CoUninitialize();
    printf("Toolbar cross-process UIA events: %u failures\n", failures);
    return failures != 0;
}

typedef struct fixture {
    HDESK desktop;
    wchar_t name[64];
} fixture;

static DWORD WINAPI run_provider(void* raw)
{
    fixture* f = raw;
    CHECK(SetThreadDesktop(f->desktop));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    const WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.Toolbar.Events"};
    CHECK(RegisterClassW(&wc));
    HWND window = CreateWindowW(wc.lpszClassName, L"Toolbar event provider", WS_OVERLAPPEDWINDOW,
        0, 0, 500, 250, NULL, NULL, wc.hInstance, NULL);
    RECT bounds;
    CHECK(window && GetClientRect(window, &bounds));
    const xui_toolbar_desc_t desc = {.iSize = sizeof(desc), .pItems = command_items, .iItemCount = COUNT(command_items)};
    xui_test_proxy_state_t proxy;
    xui_font font = NULL;
    xui_widget root = NULL;
    xuiTestProxyInit(&proxy);
    OK(xuiCreate(&context));
    OK(xuiSetProxy(context, &proxy.tProxy));
    OK(proxy.tProxy.fontLoadMemory(&proxy.tProxy, &font, NULL, 0, 14, 0));
    OK(xuiSetDefaultFont(context, font));
    OK(xuiSetViewportSize(context, bounds.right, bounds.bottom));
    OK(xuiWidgetCreate(context, &root));
    OK(xuiSetRootWidget(context, root));
    OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
    OK(xuiToolbarCreate(context, &toolbar, &desc));
    OK(xuiWidgetAddChild(root, toolbar));
    OK(xuiWidgetSetRect(toolbar, (xui_rect_t){12, 12, 400, 40}));
    OK(xuiWidgetSetAccessibleName(toolbar, "Audit toolbar"));
    OK(xuiToolbarSetSelect(toolbar, on_select, NULL));
    OK(xuiToolbarSetOverflow(toolbar, 1, 24, on_more, NULL));
    OK(xuiButtonCreate(context, &control, NULL));
    OK(xuiWidgetAddChild(root, control));
    OK(xuiWidgetSetRect(control, (xui_rect_t){12, 65, 140, 35}));
    OK(xuiWidgetSetAccessibleName(control, "Toolbar audit baseline"));
    OK(xuiLayout(context));
    OK(xuiSetFocusWidget(context, toolbar));
    OK(xuiDispatchPendingEvents(context));
    OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, bounds.right, bounds.bottom}));
    ShowWindow(window, SW_SHOWNOACTIVATE);
    OK(xuiUpdate(context, 0));
    OK(xuiSetAccessibilityEventCallback(context, on_accessibility_event, NULL));

    wchar_t exe[MAX_PATH], command_line[MAX_PATH + 80];
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = f->name};
    PROCESS_INFORMATION child;
    const DWORD length = GetModuleFileNameW(NULL, exe, COUNT(exe));
    CHECK(length && length < COUNT(exe));
    CHECK(swprintf(command_line, COUNT(command_line), L"\"%ls\" --client %llu", exe, (unsigned long long)(UINT_PTR)window) > 0);
    CHECK(CreateProcessW(exe, command_line, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    const ULONGLONG started = GetTickCount64();
    DWORD result = 2;
    for (;;) {
        DWORD wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 25, QS_ALLINPUT);
        if (wait == WAIT_OBJECT_0) { CHECK(GetExitCodeProcess(child.hProcess, &result)); break; }
        if (wait == WAIT_FAILED || GetTickCount64() - started > 20000) {
            fprintf(stderr, "Toolbar client failed to finish\n");
            TerminateProcess(child.hProcess, 2);
            WaitForSingleObject(child.hProcess, 1000);
            break;
        }
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    CloseHandle(child.hProcess);
    xuiInternalNativeAccessibilityDetach(context);
    OK(xuiDestroyChecked(context));
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    return result;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 3 && !strcmp(argv[1], "--client")) return run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
    CHECK(argc == 1);
    fixture f;
    HDESK original = GetThreadDesktop(GetCurrentThreadId());
    CHECK(original && swprintf(f.name, COUNT(f.name), L"XUI-Toolbar-Events-%lu", GetCurrentProcessId()) > 0);
    f.desktop = CreateDesktopW(f.name, NULL, NULL, 0, GENERIC_ALL, NULL);
    CHECK(f.desktop && SetThreadDesktop(original));
    HANDLE thread = CreateThread(NULL, 0, run_provider, &f, 0, NULL);
    DWORD result;
    CHECK(thread && WaitForSingleObject(thread, 25000) == WAIT_OBJECT_0 && GetExitCodeThread(thread, &result));
    CloseHandle(thread);
    CHECK(CloseDesktop(f.desktop));
    return (int)result;
}
